#pragma once

#include "Data/DataBase.hpp"
#include "Logic/DateTime.hpp"
#include "Logic/HandlerResult.hpp"
#include "Logic/LogicTypes.hpp"
#include "Logic/PasswordSecurity.hpp"
#include "Utils/DataBaseRobber.hpp"
#include "Utils/Logger.hpp"
#include "Utils/GenericFormatter.hpp"
#include <Data/DataTypes.hpp>
#include <algorithm>
#include <cstdint>
#include <rfl.hpp>
#include <rfl/Generic.hpp>
#include <rfl/from_generic.hpp>
#include <rfl/msgpack.hpp>
#include <rfl/msgpack/write.hpp>
#include <sqlgen.hpp>
#include <sqlgen/PrimaryKey.hpp>
#include <sqlgen/write.hpp>
#include <variant>
#include <vector>

using namespace sqlgen::literals;

namespace Logic {

class Callbacks {
public:
  Callbacks(::Data::DataBase &database) : db(database) {
    log(info, "Initializing request routes...");
    initialize_routes();
    log(info, "Request routes initialized.");
  }

  // 解析并路由请求，返回强类型响应与效果，由传输层编码/执行。
  auto route(uint64_t user_id, const rfl::Generic::Object &object)
      -> std::pair<AnyResponse, std::vector<Effect>> {
    const auto method_it = object.get("method");
    if (!method_it) {
      log(warning, "Request is missing 'method' field.");
      return {Response::Echo{.id = "", .message = ""}, {}}; // 返回空响应占位
    }
    const auto method = method_it->to_string();
    if (!method) {
      log(warning, "Method field is not a string.");
      return {Response::Echo{.id = "", .message = ""}, {}};
    }

    log(debug, "Routing request for method: {} from user {}", *method,
        user_id);
    log(trace, "Request object: {}", object);
    if (const auto it = routes_.find(*method); it != routes_.end()) {
      log(trace, "Handler found for method '{}'.", *method);
      return it->second(user_id, object);
    } else {
      log(warning, "Unknown method: {}. Payload: {}", *method, object);
      return {Response::Echo{.id = "", .message = ""}, {}};
    }
  }

  auto logIn(const Request::SignIn &signin) -> HandlerResult<Request::SignIn> {
    log(debug, "Login attempt for email: {}", signin.email);
    auto conn = db.getConnection();
    const auto query = sqlgen::read<std::vector<::Data::DataType::User>> |
                       sqlgen::where("email"_c == signin.email);

    const auto user_result = query(conn);
    log(trace, "Login query result rows: {}", user_result ? user_result->size() : 0);
    if (!user_result || user_result->empty()) {
      log(info, "Login failed for {}: User not found.", signin.email);
      return {{.id = signin.id, .status = LoginStatus::UserNotFound}};
    }

    const auto &user = user_result->front();
    if (!PasswordSecurity::verify_password(signin.password,
                                           user.password_hash.value())) {
      log(warning, "Login failed for {}: Invalid password.", signin.email);
      return {{.id = signin.id, .status = LoginStatus::InvalidPassword}};
    }

    log(trace, "Updating status to online for user {}", user.id.value());
    const auto update_query =
        sqlgen::update<::Data::DataType::User>("status"_c.set(1)) |
        sqlgen::where("id"_c == user.id.value());
    update_query(conn);

    log(info, "User {} logged in successfully.", user.email.value().value());

    // 计算好友列表用于状态广播
    std::vector<uint64_t> friend_ids;
    const auto friends_query =
        sqlgen::read<std::vector<::Data::DataType::Friendship>> |
        sqlgen::where(("requester_id"_c == user.id.value() ||
                       "addressee_id"_c == user.id.value()) &&
                      "status"_c ==
                          static_cast<uint8_t>(FriendshipStatus::Accepted));
    if (const auto friends = friends_query(conn); friends) {
      for (const auto &friendship : *friends) {
        if (friendship.requester_id.value() == user.id.value()) {
          friend_ids.emplace_back(friendship.addressee_id.value());
        } else {
          friend_ids.emplace_back(friendship.requester_id.value());
        }
      }
    }
    log(debug, "Computed friend list size: {}", friend_ids.size());

    // 登录成功：
    // - 通知好友上线
    // - 下发替换订阅（用户所在会话）
    std::vector<Effect> effects;
    effects.push_back(ToUsers{.user_ids = friend_ids,
                              .payload = Message::SignIn{.user_id =
                                                             user.id.value(),
                                                         .status =
                                                             UserStatus::Online}});

    // 查询用户所在会话并替换订阅
    const auto conversation_query =
        sqlgen::read<std::vector<::Data::DataType::ConversationMember>> |
        sqlgen::where("user_id"_c == user.id.value());
    std::vector<uint64_t> conv_ids;
    if (const auto convs = conversation_query(conn); convs) {
      conv_ids.reserve(convs->size());
      for (const auto &m : *convs) conv_ids.push_back(m.conversation_id.value());
      // 去重（防止脏数据）
      std::sort(conv_ids.begin(), conv_ids.end());
      conv_ids.erase(std::unique(conv_ids.begin(), conv_ids.end()),
                     conv_ids.end());
    }
    log(debug, "User {} conversation memberships: {}", user.id.value(),
        conv_ids.size());
    effects.push_back(
        ReplaceSubscriptions{.user_id = user.id.value(), .conversation_ids = conv_ids});

    Request::SignIn::Response response{
        .id = signin.id,
        .status = LoginStatus::Success,
        .user_id = user.id.value(),
    };

    log(debug, "Login produced {} effect(s) for user {}", effects.size(),
        user.id.value());
    return {response, std::move(effects)};
  }

  auto signUp(const Request::SignUp &signup) -> HandlerResult<Request::SignUp> {
    log(debug, "Sign-up attempt for email: {}", signup.email);
    auto conn = db.getConnection();
    const auto check_query = sqlgen::read<std::vector<::Data::DataType::User>> |
                             sqlgen::where("email"_c == signup.email);

    if (const auto existing_user = check_query(conn); !existing_user->empty())
        [[unlikely]] {
      log(warning, "Sign-up failed: Email {} already in use.", signup.email);
      return {{.id = signup.id, .success = false}};
    }

    if (signup.invite_code != "perdixky") {
      log(warning, "Sign-up failed: Invalid invite code '{}'.",
          signup.invite_code);
      return {{.id = signup.id, .success = false}};
    }

    // 已经确保用户邮箱不存在才可发送
    const auto hashed_password =
        PasswordSecurity::hash_password(signup.password);
    log(trace, "Hashed password length for {}: {}", signup.email,
        hashed_password.size());
    const auto new_user =
        ::Data::DataType::User{.username = signup.username,
                               .email = signup.email,
                               .password_hash = hashed_password,
                               .created_at = getCurrentTm()};

    const auto insert_query = sqlgen::write(std::ref(new_user));
    if (const auto result = insert_query(conn); !result) [[unlikely]] {
      log(error, "Failed to create user '{}': {}", signup.email,
          result.error().what());
      return {{.id = signup.id, .success = false}};
    }
    log(info, "User '{}' signed up successfully (id={}).", signup.email,
        sqlgen::sqlite::lastInsertRowid(conn));
    return {{.id = signup.id, .success = true}};
  }

private:
  ::Data::DataBase &db;
  std::unordered_map<
      std::string,
      std::function<std::pair<AnyResponse, std::vector<Effect>>(
          uint64_t, const rfl::Generic::Object &)>>
      routes_;

  void initialize_routes() {
    routes_["Echo"] = [this](uint64_t user_id, const auto &obj) {
      return handle_request<Request::Echo>(user_id, obj, &Callbacks::echo);
    };
    routes_["Heartbeat"] = [this](uint64_t user_id, const auto &obj) {
      return handle_request<Request::Heartbeat>(user_id, obj,
                                                &Callbacks::heartbeat);
    };
    routes_["AddFriend"] = [this](uint64_t user_id, const auto &obj) {
      return handle_request<Request::AddFriend>(user_id, obj,
                                                &Callbacks::addFriend);
    };
    routes_["FriendRequestResponse"] = [this](uint64_t user_id,
                                              const auto &obj) {
      return handle_request<Request::FriendRequestResponse>(
          user_id, obj, &Callbacks::respondToFriendRequest);
    };
    routes_["CreateGroup"] = [this](uint64_t user_id, const auto &obj) {
      return handle_request<Request::CreateGroup>(user_id, obj,
                                                  &Callbacks::createGroup);
    };
    routes_["InviteToGroup"] = [this](uint64_t user_id, const auto &obj) {
      return handle_request<Request::InviteToGroup>(user_id, obj,
                                                    &Callbacks::inviteToGroup);
    };
    routes_["SendMessage"] = [this](uint64_t user_id, const auto &obj) {
      return handle_request<Request::SendMessage>(user_id, obj,
                                                  &Callbacks::sendMessage);
    };
    routes_["GetConversationList"] = [this](uint64_t user_id, const auto &obj) {
      return handle_request<Request::GetConversationList>(
          user_id, obj, &Callbacks::getConversationList);
    };
    routes_["GetMessageHistory"] = [this](uint64_t user_id, const auto &obj) {
      return handle_request<Request::GetMessageHistory>(
          user_id, obj, &Callbacks::getMessageHistory);
    };
    routes_["GetConversationMemberList"] =
        [this](uint64_t user_id, const auto &obj) {
          return handle_request<Request::GetConversationMemberList>(
              user_id, obj, &Callbacks::getConversationMemberList);
        };
    routes_["FindUsers"] = [this](uint64_t user_id, const auto &obj) {
      return handle_request<Request::FindUsers>(user_id, obj,
                                                &Callbacks::findUsers);
    };
  }

  template <class T, class F>
  auto handle_request(uint64_t user_id, const rfl::Generic::Object &obj, F func)
      -> std::pair<AnyResponse, std::vector<Effect>> {
    log(trace, "Parsing request for method: {}", T::method_name);
    auto req = rfl::from_generic<T>(obj);
    if (!req) [[unlikely]] {
      log(error, "Failed to parse request for method {}: {}", T::method_name,
          req.error().what());
      return {typename T::Response{}, {}};
    }

    log(trace, "Successfully parsed request for method: {}. Invoking handler.",
        T::method_name);

    if constexpr (std::is_invocable_v<F, Callbacks, uint64_t, const T &>) {
      auto r = std::invoke(func, this, user_id, *req);
      return {r.response, std::move(r.effects)};
    } else {
      using ResultType = std::invoke_result_t<F, Callbacks, const T &>;
      if constexpr (std::is_same_v<ResultType, HandlerResult<T>>) {
        auto r = std::invoke(func, this, *req);
        return {r.response, std::move(r.effects)};
      } else {
        return {std::invoke(func, this, *req), {}};
      }
    }
  }

  auto echo(const Request::Echo &echo) -> HandlerResult<Request::Echo> {
    log(debug, "Echoing message: '{}'", echo.message);
    return {{.id = echo.id, .message = echo.message}};
  }

  auto heartbeat(const Request::Heartbeat &hb)
      -> HandlerResult<Request::Heartbeat> {
    log(trace, "Responding to heartbeat with timestamp: {}", hb.timestamp);
    return {{.id = hb.id, .timestamp = hb.timestamp}};
  }

  auto addFriend(uint64_t user_id, const Request::AddFriend &req)
      -> HandlerResult<Request::AddFriend> {
    log(info, "Processing AddFriend request from user {} to user {}", user_id,
        req.friend_id);
    auto conn = db.getConnection();
    const auto now = getCurrentTm();
    const auto friendship = ::Data::DataType::Friendship{
        .requester_id = user_id,
        .addressee_id = req.friend_id,
        .created_at = now,
        .updated_at = now,
        .status = static_cast<uint8_t>(FriendshipStatus::Pending)};
    const auto insert_query = sqlgen::write(std::ref(friendship));
    if (const auto result = insert_query(conn); !result) [[unlikely]] {
      log(error, "Failed to create friend request from {} to {}: {}", user_id,
          req.friend_id, result.error().what());
      return {{.id = req.id,
               .success = false,
               .message = "Failed to send friend request."}};
    }
    const auto fr_id = sqlgen::sqlite::lastInsertRowid(conn);
    log(info, "Successfully created friend request {} from {} to {}.", fr_id,
        user_id, req.friend_id);

    auto response = Request::AddFriend::Response{
        .id = req.id, .success = true, .message = "Friend request sent."};

    std::vector<Effect> effects;
    effects.push_back(ToUsers{.user_ids = std::vector<uint64_t>{req.friend_id},
                              .payload = Message::AddFriend{
                                  .id = fr_id,
                                  .requester_id = user_id,
                                  .addressee_id = req.friend_id,
                                  .created_at = now,
                                  .updated_at = now,
                                  .status = static_cast<uint8_t>(
                                      FriendshipStatus::Pending)}});
    log(debug, "AddFriend produced {} effect(s).", effects.size());

    return {response, std::move(effects)};
  }

  auto respondToFriendRequest(const Request::FriendRequestResponse &req)
      -> HandlerResult<Request::FriendRequestResponse> {
    log(info,
        "Processing FriendRequestResponse for request_id {} with accepted "
        "status: {}",
        req.request_id, req.accepted);
    auto conn = db.getConnection();
    const auto new_status =
        req.accepted ? FriendshipStatus::Accepted : FriendshipStatus::Rejected;
    const auto update_query =
        sqlgen::update<::Data::DataType::Friendship>(
            "status"_c.set(static_cast<uint8_t>(new_status)),
            "updated_at"_c.set(getCurrentTm())) |
        sqlgen::where("id"_c == req.request_id);
    if (const auto result = update_query(conn); !result) [[unlikely]] {
      log(error, "Failed to update friendship status for request {}: {}",
          req.request_id, result.error().what());
      return {{.id = req.id,
               .success = false,
               .message = "Failed to respond to friend request."}};
    }

    std::vector<Effect> effects;
    if (req.accepted) {
      log(info, "Friend request {} accepted. Creating private conversation.",
          req.request_id);
      const auto query =
          sqlgen::read<std::vector<::Data::DataType::Friendship>> |
          sqlgen::where("id"_c == req.request_id);
      if (const auto friendship = query(conn);
          friendship && !friendship->empty()) {
        const auto now = getCurrentTm();
        auto conversation = ::Data::DataType::Conversation{
            .type = static_cast<uint8_t>(ConversationType::Private),
            .created_at = now,
            .updated_at = now};
        const auto insert_conv_query = sqlgen::write(std::ref(conversation));
        if (const auto conv = insert_conv_query(conn); conv) {
          auto conv_id = sqlgen::sqlite::lastInsertRowid(conn);
          log(debug, "Created conversation {} for users {} and {}", conv_id,
              friendship->front().requester_id.value(),
              friendship->front().addressee_id.value());
          const auto member1 = ::Data::DataType::ConversationMember{
              .conversation_id = conv_id,
              .user_id = friendship->front().requester_id,
              .joined_at = now};
          const auto member2 = ::Data::DataType::ConversationMember{
              .conversation_id = conv_id,
              .user_id = friendship->front().addressee_id,
              .joined_at = now};
          sqlgen::write(std::ref(member1))(conn);
          sqlgen::write(std::ref(member2))(conn);
          log(trace, "Added members to conversation {}", conv_id);
          // 为双方增量订阅该私聊会话
          effects.push_back(JoinConversations{
              .user_id = friendship->front().requester_id.value(),
              .conversation_ids = std::vector<uint64_t>{
                  static_cast<uint64_t>(conv_id)}});
          effects.push_back(JoinConversations{
              .user_id = friendship->front().addressee_id.value(),
              .conversation_ids = std::vector<uint64_t>{
                  static_cast<uint64_t>(conv_id)}});
        } else {
          log(error, "Failed to create conversation for friend request {}",
              req.request_id);
        }
      } else {
        log(error,
            "Could not find friendship details for request {} after accepting.",
            req.request_id);
      }
    }

    log(info, "Successfully processed response for friend request {}",
        req.request_id);
    return {{.id = req.id,
             .success = true,
             .message = "Friend request responded."},
            std::move(effects)};
  }

  auto createGroup(uint64_t user_id, const Request::CreateGroup &req)
      -> HandlerResult<Request::CreateGroup> {
    log(info,
        "Processing CreateGroup request from user {} with group name '{}'",
        user_id, req.group_name);
    auto conn = db.getConnection();
    const auto now = getCurrentTm();
    auto conversation = ::Data::DataType::Conversation{
        .type = static_cast<uint8_t>(ConversationType::Group),
        .title = req.group_name,
        .created_at = now,
        .updated_at = now};
    const auto insert_conv_query = sqlgen::write(std::ref(conversation));
    if (const auto conv = insert_conv_query(conn); conv) {
      auto conv_id = sqlgen::sqlite::lastInsertRowid(conn);
      log(debug, "Created group conversation with id {}", conv_id);
      auto group = ::Data::DataType::Group{.id = conv_id,
                                           .owner_id = user_id,
                                           .name = req.group_name,
                                           .created_at = now};
      sqlgen::write(std::ref(group))(conn);

      const auto member = ::Data::DataType::ConversationMember{
          .conversation_id = conv_id,
          .user_id = user_id,
          .joined_at = now,
          .role = static_cast<uint8_t>(ConversationRole::Admin)};
      sqlgen::write(std::ref(member))(conn);
      log(trace, "Added owner {} as admin to group {}", user_id, conv_id);

      for (const auto member_id : req.member_ids) {
        const auto new_member = ::Data::DataType::ConversationMember{
            .conversation_id = conv_id,
            .user_id = member_id,
            .joined_at = now,
            .role = static_cast<uint8_t>(ConversationRole::Member)};
        sqlgen::write(std::ref(new_member))(conn);
        log(trace, "Added user {} as member to group {}", member_id, conv_id);
      }
      // 增量订阅：群主 + 成员
      std::vector<Effect> effects;
      effects.push_back(JoinConversations{
          .user_id = user_id,
          .conversation_ids = std::vector<uint64_t>{
              static_cast<uint64_t>(conv_id)}});
      for (const auto member_id : req.member_ids) {
        effects.push_back(JoinConversations{
            .user_id = member_id,
            .conversation_ids = std::vector<uint64_t>{
                static_cast<uint64_t>(conv_id)}});
      }

      log(info, "Successfully created group '{}' with id {}", req.group_name,
          conv_id);
      log(debug, "CreateGroup produced {} effect(s).", effects.size());
      return {{.id = req.id,
               .success = true,
               .group_id = static_cast<uint64_t>(conv_id),
               .message = "Group created."},
              std::move(effects)};
    }

    log(error, "Failed to create group conversation for user {}", user_id);
    return {{.id = req.id,
             .success = false,
             .group_id = 0,
             .message = "Failed to create group."}};
  }

  auto inviteToGroup(const Request::InviteToGroup &req)
      -> HandlerResult<Request::InviteToGroup> {
    log(info, "Processing InviteToGroup request from user {} to group {}",
        req.inviter_id, req.group_id);
    auto conn = db.getConnection();
    const auto now = getCurrentTm();
    for (const auto invitee_id : req.invitee_ids) {
      const auto new_member = ::Data::DataType::ConversationMember{
          .conversation_id = req.group_id,
          .user_id = invitee_id,
          .joined_at = now,
          .role = static_cast<uint8_t>(ConversationRole::Member)};
      if (auto res = sqlgen::write(std::ref(new_member))(conn); !res) {
        log(error, "Failed to add user {} to group {}: {}", invitee_id,
            req.group_id, res.error().what());
      } else {
        log(trace, "Added user {} to group {}", invitee_id, req.group_id);
      }
    }
    // 增量订阅新成员
    std::vector<Effect> effects;
    for (const auto invitee_id : req.invitee_ids) {
      effects.push_back(JoinConversations{
          .user_id = invitee_id,
          .conversation_ids = std::vector<uint64_t>{req.group_id}});
    }
    log(info, "Finished processing invitations for group {}", req.group_id);
    log(debug, "InviteToGroup produced {} effect(s).", effects.size());
    return {{.id = req.id, .success = true, .message = "Invitations sent."},
            std::move(effects)};
  }

  auto sendMessage(uint64_t user_id, const Request::SendMessage &req)
      -> HandlerResult<Request::SendMessage> {
    const auto conn = db.getConnection();

    auto query =
        sqlgen::read<std::vector<::Data::DataType::ConversationMember>> |
        sqlgen::where(("conversation_id"_c == req.conversation_id) &&
                      ("user_id"_c == req.sender_id));
    if (const auto members = query(db.getConnection());
        !members || members->empty()) {
      log(warning,
          "User {} attempted to send message to conversation {} but is not a "
          "member.",
          req.sender_id, req.conversation_id);
      return {{.id = req.id,
               .success = false,
               .message = "Failed to send message."}};
    }

    if (req.conversation_id) {
      const auto now = getCurrentTm();
      const auto message =
          ::Data::DataType::Message{.conversation_id = req.conversation_id,
                                    .sender_id = req.sender_id,
                                    .content = req.content,
                                    .sent_at = now};
      if (auto res = sqlgen::write(std::ref(message))(conn); !res) {
        log(error, "Failed to save message to conversation {}: {}",
            req.conversation_id, res.error().what());
        return {{.id = req.id,
                 .success = false,
                 .message = "Failed to send message."}};
      }
      log(info, "Message from {} to conversation {} saved successfully. Content: '{}' ({} bytes)",
          req.sender_id, req.conversation_id, req.content, req.content.size());

      auto response = Request::SendMessage::Response{
          .id = req.id, .success = true, .message = "Message sent."};
      std::vector<Effect> effects;
      effects.push_back(ToConversations{
          .conversation_ids = std::vector<uint64_t>{req.conversation_id},
          .payload = Message::SendMessage{sqlgen::sqlite::lastInsertRowid(conn),
                                          req.sender_id, req.content, now}});
      log(debug, "SendMessage produced {} effect(s).", effects.size());

      return {response, std::move(effects)};
    }

    log(warning, "Could not find conversation for message from {} to {}",
        req.sender_id, req.conversation_id);
    return {
        {.id = req.id, .success = false, .message = "Failed to send message."}};
  }

  auto getConversationList(uint64_t user_id,
                           const Request::GetConversationList &req)
      -> HandlerResult<Request::GetConversationList> {
    log(info, "Processing GetConversationList request from user {}", user_id);
    const auto conn = db.getConnection();
    const auto conversation_query =
        sqlgen::select_from<::Data::DataType::ConversationMember, "t1">(
            "id"_t2 | sqlgen::as<"id">, "type"_t2 | sqlgen::as<"type">,
            "title"_t2 | sqlgen::as<"title">,
            "created_at"_t2 | sqlgen::as<"created_at">,
            "updated_at"_t2 | sqlgen::as<"updated_at">) |
        sqlgen::inner_join<::Data::DataType::Conversation, "t2">(
            "id"_t2 == "conversation_id"_t1) |
        sqlgen::where("user_id"_t1 == user_id) |
        sqlgen::order_by("updated_at"_t2) |
        sqlgen::to<std::vector<::Data::DataType::Conversation>>;

    auto result = conversation_query(conn);
    if (!result) {
      log(error, "Failed to query conversations for user {}: {}", user_id,
          result.error().what());
      return {{.id = req.id, .success = false, .conversations = {}}};
    }

    auto conversations = *result | std::views::transform([](const auto &conv) {
      return Logic::Data::Conversation{.id = conv.id.value(),
                                       .title = conv.title.value(),
                                       .type = conv.type,
                                       .updated_at = conv.updated_at};
    }) | std::ranges::to<std::vector<Logic::Data::Conversation>>();

    log(info, "Found {} conversations for user {}", conversations.size(),
        user_id);
    return {{.id = req.id, .success = true, .conversations = conversations}};
  }

  auto getMessageHistory(uint64_t user_id,
                         const Request::GetMessageHistory &req)
      -> HandlerResult<Request::GetMessageHistory> {
    log(info,
        "Processing GetMessageHistory request from user {} for conversation "
        "{}",
        user_id, req.conversation_id);
    auto conn = db.getConnection();
    const auto member_check_query =
        sqlgen::read<std::vector<::Data::DataType::ConversationMember>> |
        sqlgen::where(("conversation_id"_c == req.conversation_id) &&
                      ("user_id"_c == user_id));
    if (const auto member = member_check_query(conn);
        !member || member->empty()) {
      log(warning,
          "User {} requested message history for conversation {} but is not a "
          "member.",
          user_id, req.conversation_id);
      return {{.id = req.id, .messages = {}}};
    }

    const auto message_query =
        sqlgen::read<std::vector<::Data::DataType::Message>> |
        sqlgen::where("conversation_id"_c == req.conversation_id) |
        sqlgen::order_by("sent_at"_c);

    auto result = message_query(conn);
    if (!result) {
      log(error, "Failed to query messages for conversation {}: {}",
          req.conversation_id, result.error().what());
      return {{.id = req.id, .messages = {}}};
    }

    auto messages = *result | std::views::transform([](const auto &msg) {
      return Logic::Data::Message{.id = msg.id.value(),
                                  .sender_id = msg.sender_id.value(),
                                  .content = msg.content,
                                  .sent_at = msg.sent_at};
    }) | std::ranges::to<std::vector<Logic::Data::Message>>();

    log(info, "Found {} messages for conversation {}", messages.size(),
        req.conversation_id);
    return {{.id = req.id, .messages = messages}};
  }

  auto getConversationMemberList(uint64_t user_id,
                                 const Request::GetConversationMemberList &req)
      -> HandlerResult<Request::GetConversationMemberList> {
    log(info,
        "Processing GetConversationMemberList request from user {} for "
        "conversation {}",
        user_id, req.conversation_id);
    const auto conn = db.getConnection();
    const auto member_check_query =
        sqlgen::read<std::vector<::Data::DataType::ConversationMember>> |
        sqlgen::where(("conversation_id"_c == req.conversation_id) &&
                      ("user_id"_c == user_id));
    if (const auto member = member_check_query(conn);
        !member || member->empty()) {
      log(warning,
          "User {} requested member list for conversation {} but is not a "
          "member.",
          user_id, req.conversation_id);
      return {{.id = req.id, .members = {}}};
    }

    struct Member {
      sqlgen::PrimaryKey<uint32_t, sqlgen::auto_incr> id;
      sqlgen::Varchar<20> username;
      sqlgen::Unique<sqlgen::Varchar<50>> email;
    };

    const auto member_query =
        sqlgen::select_from<::Data::DataType::ConversationMember, "t1">(
            "id"_t2 | sqlgen::as<"id">, "username"_t2 | sqlgen::as<"username">,
            "email"_t2 | sqlgen::as<"email">) |
        sqlgen::inner_join<::Data::DataType::User, "t2">("id"_t2 ==
                                                         "user_id"_t1) |
        sqlgen::where("conversation_id"_t1 == req.conversation_id) |
        sqlgen::to<std::vector<Member>>;

    auto result = member_query(conn);
    if (!result) {
      log(error, "Failed to query members for conversation {}: {}",
          req.conversation_id, result.error().what());
      return {{.id = req.id, .members = {}}};
    }

    auto members = *result | std::views::transform([](const auto &user) {
      return Logic::Data::User{.id = user.id.value(),
                               .name = user.username.value(),
                               .email = user.email.value().value()};
    }) | std::ranges::to<std::vector<Logic::Data::User>>();

    return {{.id = req.id, .members = members}};
  }

  auto findUsers(uint64_t user_id, const Request::FindUsers &req)
      -> HandlerResult<Request::FindUsers> {
    log(info, "Processing FindUsers request from user {} with query '{}'",
        user_id, req.query);
    const auto conn = db.getConnection();

    struct User {
      sqlgen::PrimaryKey<uint32_t, sqlgen::auto_incr> id;
      sqlgen::Varchar<20> username;
      sqlgen::Unique<sqlgen::Varchar<50>> email;
    };
    const auto user_query = sqlgen::select_from<::Data::DataType::User>(
                                "id"_c, "username"_c, "email"_c) |
                            sqlgen::where("username"_c.like(req.query + "%")) |
                            sqlgen::limit(20) | sqlgen::to<std::vector<User>>;
    auto result = user_query(conn);
    if (!result) {
      log(error, "Failed to search users with query '{}': {}", req.query,
          result.error().what());
      return {{.id = req.id, .users = {}}};
    }

    auto users = *result | std::views::transform([](const auto &user) {
      return Logic::Data::User{.id = user.id.value(),
                               .name = user.username.value(),
                               .email = user.email.value().value()};
    }) | std::ranges::to<std::vector<Logic::Data::User>>();

    log(info, "Found {} users matching query '{}'", users.size(), req.query);
    return {{.id = req.id, .users = users}};
  }
};
}; // namespace Logic
