// 效果模型与传输层需用到的类型并集（简要注释）。
#pragma once

#include "Logic/LogicTypes.hpp"
#include <variant>
#include <vector>

namespace Logic {

// 传输层编码用：所有响应类型的并集
using AnyResponse = std::variant<
    Response::SignIn, Response::Heartbeat, Response::Echo, Response::SignUp,
    Response::AddFriend, Response::FriendRequestResponse, Response::CreateGroup,
    Response::InviteToGroup, Response::SendMessage, Response::GetConversationList,
    Response::GetMessageHistory, Response::GetConversationMemberList,
    Response::FindUsers>;

// 可被广播的消息类型并集
using AnyMessage =
    std::variant<Message::SendMessage, Message::AddFriend, Message::SignIn>;

// 效果：由应用层返回，服务端执行
struct ToUsers { // 发送消息给一组用户
  std::vector<uint64_t> user_ids;
  AnyMessage payload;
};

struct ToConversations { // 发送消息给若干会话（由订阅展开为用户）
  std::vector<uint64_t> conversation_ids;
  AnyMessage payload;
};

struct ReplaceSubscriptions { // 替换用户的会话订阅集合
  uint64_t user_id;
  std::vector<uint64_t> conversation_ids;
};

struct JoinConversations { // 为用户增量订阅若干会话
  uint64_t user_id;
  std::vector<uint64_t> conversation_ids;
};

struct LeaveConversations { // 为用户取消订阅若干会话
  uint64_t user_id;
  std::vector<uint64_t> conversation_ids;
};

using Effect = std::variant<ToUsers, ToConversations, ReplaceSubscriptions,
                            JoinConversations, LeaveConversations>;

// 处理结果：业务响应 + 需要由传输层执行的效果
template <typename Request> struct HandlerResult {
  typename Request::Response response;
  std::vector<Effect> effects;
};

} // namespace Logic
