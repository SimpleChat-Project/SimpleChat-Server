#pragma once

#include "Logic/Callbacks.hpp"
#include "Logic/HandlerResult.hpp"
#include "Logic/LogicTypes.hpp"
#include "Server/ChannelManager.hpp"
#include "Utils/GenericFormatter.hpp"
#include "Utils/Logger.hpp"

#include <Async/Loop.hpp>
#include <algorithm>
#include <asioexec/use_sender.hpp>
#include <boost/asio.hpp>
#include <boost/asio/experimental/channel.hpp>
#include <boost/asio/experimental/parallel_group.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/ssl/context.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <cstdint>
#include <exec/repeat_effect_until.hpp>
#include <exec/task.hpp>
#include <exec/when_any.hpp>
#include <fstream>
#include <gtl/phmap.hpp>
#include <openssl/ssl.h>
#include <rfl.hpp>
#include <rfl/Generic.hpp>
#include <rfl/msgpack.hpp>
#include <rfl/msgpack/write.hpp>
#include <stdexec/__detail/__into_variant.hpp>
#include <stdexec/execution.hpp>
#include <vector>

// Type aliases for readability
using tcp = boost::asio::ip::tcp;
using websocket_stream =
    boost::beast::websocket::stream<boost::asio::ssl::stream<tcp::socket>>;
using GenericObject = rfl::Generic::Object;
using message_channel = boost::asio::experimental::channel<void(
    boost::system::error_code, std::vector<char>)>;

// Keylog callback
static std::ofstream keylog_file;
void keylog_callback(const SSL *ssl, const char *line) {
  if (keylog_file.is_open()) {
    keylog_file << line << std::endl;
  }
}

class Server {
public:
  Server(execpools::asio_thread_pool &ioc, unsigned short port,
         ::Data::DataBase &database)
      : acceptor_(ioc.get_executor(), {tcp::v4(), port}),
        ssl_ctx_(boost::asio::ssl::context::tlsv13_server), db_(database),
        callbacks(database) {
    const char certificate[] = {
#embed "../../security/server.crt"
    };

    const char private_key[] = {
#embed "../../security/server.key"
    };

    const char dh_params[] = {
#embed "../../security/dh2048.pem"
    };

    ssl_ctx_.use_certificate_chain(
        boost::asio::buffer(certificate, sizeof(certificate)));
    ssl_ctx_.use_private_key(
        boost::asio::buffer(private_key, sizeof(private_key)),
        boost::asio::ssl::context::file_format::pem);
    ssl_ctx_.use_tmp_dh(boost::asio::buffer(dh_params, sizeof(dh_params)));

    keylog_file.open("tls_keys.log", std::ios::app);
    if (!keylog_file.is_open()) {
      log(error, "Failed to open tls_keys.log");
    }
    SSL_CTX_set_keylog_callback(ssl_ctx_.native_handle(), keylog_callback);
  }

private:
  // Helper: join a list of ids for logging
  template <class T>
  static auto joinIds(const std::vector<T> &v) -> std::string {
    std::string out;
    out.reserve(v.size() * 4);
    for (size_t i = 0; i < v.size(); ++i) {
      if (i)
        out += ", ";
      out += std::to_string(v[i]);
    }
    return out;
  }

  // Helper: full hex dump for binary buffers (debug only)
  static auto toHex(std::string_view s) -> std::string {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
      out.push_back(kHex[c >> 4]);
      out.push_back(kHex[c & 0x0f]);
    }
    return out;
  }
  static auto toHex(const std::vector<char> &v) -> std::string {
    return toHex(std::string_view{v.data(), v.size()});
  }

  // 向指定在线用户的通道发送已编码的字节。
  void sendToUser(const uint64_t user_id, std::vector<char> message) {
    if (auto it = online_users_.find(user_id); it != online_users_.end()) {
      const auto channel = it->second;
      log(trace, "sendToUser: queue {} bytes to user {} (hex={})",
          message.size(), user_id, toHex(message));
      channel->async_send(
          boost::system::error_code{}, std::move(message),
          [](boost::system::error_code ec) {
            if (ec == boost::asio::experimental::error::channel_closed) {
              log(trace, "Attempted to send to a closed channel.");
            } else if (ec) {
              log(debug, "Channel async_send completed with error: {}",
                  ec.message());
            } else {
              log(trace, "Channel async_send completed successfully.");
            }
          });
    } else {
      log(debug, "sendToUser: user {} not online; drop message.", user_id);
    }
  }

  // 序列化响应/消息到 msgpack 字节。
  static std::vector<char> encodeResponse(const Logic::AnyResponse &resp) {
    std::vector<char> bytes;
    std::visit(
        [&](const auto &r) {
          using R = std::decay_t<decltype(r)>;
          bytes = rfl::msgpack::write(r);
          std::string_view name = "Response::<unknown>";
          if constexpr (std::is_same_v<R, Logic::Response::SignIn>)
            name = "Response::SignIn";
          else if constexpr (std::is_same_v<R, Logic::Response::Heartbeat>)
            name = "Response::Heartbeat";
          else if constexpr (std::is_same_v<R, Logic::Response::Echo>)
            name = "Response::Echo";
          else if constexpr (std::is_same_v<R, Logic::Response::SignUp>)
            name = "Response::SignUp";
          else if constexpr (std::is_same_v<R, Logic::Response::AddFriend>)
            name = "Response::AddFriend";
          else if constexpr (std::is_same_v<
                                 R, Logic::Response::FriendRequestResponse>)
            name = "Response::FriendRequestResponse";
          else if constexpr (std::is_same_v<R, Logic::Response::CreateGroup>)
            name = "Response::CreateGroup";
          else if constexpr (std::is_same_v<R, Logic::Response::InviteToGroup>)
            name = "Response::InviteToGroup";
          else if constexpr (std::is_same_v<R, Logic::Response::SendMessage>)
            name = "Response::SendMessage";
          else if constexpr (std::is_same_v<
                                 R, Logic::Response::GetConversationList>)
            name = "Response::GetConversationList";
          else if constexpr (std::is_same_v<R,
                                            Logic::Response::GetMessageHistory>)
            name = "Response::GetMessageHistory";
          else if constexpr (std::is_same_v<
                                 R, Logic::Response::GetConversationMemberList>)
            name = "Response::GetConversationMemberList";
          else if constexpr (std::is_same_v<R, Logic::Response::FindUsers>)
            name = "Response::FindUsers";

          log(trace, "encodeResponse: {} -> {} bytes (hex={})", name,
              bytes.size(), toHex(bytes));
        },
        resp);
    return bytes;
  }
  static std::vector<char> encodeMessage(const Logic::AnyMessage &msg) {
    std::vector<char> bytes;
    std::visit(
        [&](const auto &m) {
          using M = std::decay_t<decltype(m)>;
          bytes = rfl::msgpack::write(m);
          std::string_view name = "Message::<unknown>";
          if constexpr (std::is_same_v<M, Logic::Message::SendMessage>)
            name = "Message::SendMessage";
          else if constexpr (std::is_same_v<M, Logic::Message::AddFriend>)
            name = "Message::AddFriend";
          else if constexpr (std::is_same_v<M, Logic::Message::SignIn>)
            name = "Message::SignIn";
          log(trace, "encodeMessage: {} -> {} bytes (hex={})", name,
              bytes.size(), toHex(bytes));
        },
        msg);
    return bytes;
  }

  // 执行业务效果（广播、订阅更新）。
  void executeEffects(const std::vector<Logic::Effect> &effects) {
    for (const auto &eff : effects) {
      std::visit(
          [&](const auto &e) {
            using E = std::decay_t<decltype(e)>;
            if constexpr (std::is_same_v<E, Logic::ToUsers>) {
              log(debug, "Effect ToUsers: {} recipients [{}]",
                  e.user_ids.size(), joinIds(e.user_ids));
              const auto bytes = encodeMessage(e.payload);
              for (auto uid : e.user_ids)
                sendToUser(uid, bytes);
            } else if constexpr (std::is_same_v<E, Logic::ToConversations>) {
              log(debug, "Effect ToConversations: {} convs [{}]",
                  e.conversation_ids.size(), joinIds(e.conversation_ids));
              const auto bytes = encodeMessage(e.payload);
              std::vector<uint64_t> recipients;
              for (auto cid : e.conversation_ids) {
                const auto &subs = channel_manager_.get_subscribers(cid);
                recipients.insert(recipients.end(), subs.begin(), subs.end());
              }
              std::sort(recipients.begin(), recipients.end());
              recipients.erase(
                  std::unique(recipients.begin(), recipients.end()),
                  recipients.end());
              log(debug, "Effect ToConversations expanded recipients: {} [{}]",
                  recipients.size(), joinIds(recipients));
              for (auto uid : recipients)
                sendToUser(uid, bytes);
            } else if constexpr (std::is_same_v<E,
                                                Logic::ReplaceSubscriptions>) {
              log(debug, "Effect ReplaceSubscriptions: user={} convs=[{}]",
                  e.user_id, joinIds(e.conversation_ids));
              if (online_users_.contains(e.user_id)) {
                channel_manager_.replace_subscriptions(e.user_id,
                                                       e.conversation_ids);
              }
            } else if constexpr (std::is_same_v<E, Logic::JoinConversations>) {
              log(debug, "Effect JoinConversations: user={} convs=[{}]",
                  e.user_id, joinIds(e.conversation_ids));
              if (online_users_.contains(e.user_id)) {
                channel_manager_.join_conversations(e.user_id,
                                                    e.conversation_ids);
              }
            } else if constexpr (std::is_same_v<E, Logic::LeaveConversations>) {
              log(debug, "Effect LeaveConversations: user={} convs=[{}]",
                  e.user_id, joinIds(e.conversation_ids));
              if (online_users_.contains(e.user_id)) {
                channel_manager_.leave_conversations(e.user_id,
                                                     e.conversation_ids);
              }
            }
          },
          eff);
    }
  }

  auto handleUserDisconnect(const uint64_t user_id) -> void {
    channel_manager_.unsubscribe_all(user_id);
    online_users_.erase(user_id);
    log(info, "User {} disconnected. Online users now: {}", user_id,
        online_users_.size());
  }

  auto onReceive(const uint64_t user_id, const std::string_view message,
                 websocket_stream &ws) -> exec::task<void> {
    log(trace, "onReceive(user_id={}): {} bytes (hex={})", user_id,
        message.size(), toHex(message));
    auto result = rfl::msgpack::read<GenericObject>(message);
    if (!result) [[unlikely]] {
      log(error, "Failed to parse message: {}", result.error().what());
      co_return;
    }
    log(trace, "Parsed GenericObject: {}", *result);

    const auto [response, effects] = callbacks.route(user_id, *result);
    log(debug, "Route result: {} effect(s) to execute", effects.size());

    const auto bytes = encodeResponse(response);
    auto written = co_await ws.async_write(boost::asio::buffer(bytes),
                                           asioexec::use_sender);
    log(trace, "Wrote {} bytes response to user {}", written, user_id);

    if (!effects.empty()) {
      executeEffects(effects);
    }
  }

  auto listen(websocket_stream ws, std::shared_ptr<message_channel> channel,
              const uint64_t user_id) -> exec::task<void> {
    try {
      log(info, "Listening for incoming messages for user {}...", user_id);
      auto buffer = boost::beast::flat_buffer();

      while (ws.is_open()) {
        const auto result = co_await stdexec::into_variant(
            exec::when_any(channel->async_receive(asioexec::use_sender),
                           ws.async_read(buffer, asioexec::use_sender)));
        log(trace, "listen: when_any completed for user {}", user_id);
        co_await std::visit(
            [&](const auto &value) -> exec::task<void> {
              if constexpr (std::is_same_v<std::decay_t<decltype(value)>,
                                           std::tuple<std::vector<char>>>) {
                buffer.consume(buffer.size());
                const auto &[message] = value;
                log(trace, "Channel->listen: user={}, message:{}, {} bytes ",
                    user_id, message.size(), message);
                auto n = co_await ws.async_write(boost::asio::buffer(message),
                                                 asioexec::use_sender);
                log(trace, "Channel->WebSocket wrote {} bytes to user {}", n,
                    user_id);

              } else if constexpr (std::is_same_v<std::decay_t<decltype(value)>,
                                                  std::tuple<std::size_t>>) {
                const auto &[bytes_transferred] = value;
                // Handle message from WebSocket
                const auto message =
                    boost::beast::buffers_to_string(buffer.data());
                log(trace,
                    "WebSocket->listen: read {} bytes from user {} (hex={})",
                    bytes_transferred, user_id, toHex(message));
                co_await onReceive(user_id, message, ws);
                buffer.consume(buffer.size());
              }
            },
            result);
      }
    } catch (const std::exception &e) {
      log(error, "Terminating connection for user {} due to exception: {}",
          user_id, e.what());
    }
    handleUserDisconnect(user_id);
  }

  auto onLogin(websocket_stream ws) -> exec::task<void> {
    try {
      while (true) {
        auto buffer = boost::beast::flat_buffer();
        co_await ws.async_read(buffer, asioexec::use_sender);
        auto message = boost::beast::buffers_to_string(buffer.data());
        log(trace, "Login first message: {} bytes (hex={})", message.size(),
            toHex(message));
        if (auto result = rfl::msgpack::read<rfl::Generic::Object>(message);
            result) {
          log(trace, "Parsed login object: {}", *result);
          if (auto method_it = result->get("method"); method_it) {
            if (auto method = method_it->to_string();
                method && *method == "SignIn") {
              if (auto signin =
                      rfl::from_generic<Logic::Request::SignIn>(*result);
                  signin) {
                log(debug, "Handling SignIn for email: {}", signin->email);
                const auto login_result = callbacks.logIn(*signin);
                const auto response_msg =
                    rfl::msgpack::write(login_result.response);
                co_await ws.async_write(boost::asio::buffer(response_msg),
                                        asioexec::use_sender);
                log(trace, "SignIn response bytes: {} (hex={})",
                    response_msg.size(), toHex(response_msg));

                if (login_result.response.status ==
                    Logic::LoginStatus::Success) {
                  log(info, "User {} logged in successfully.",
                      login_result.response.user_id);
                  auto channel =
                      std::make_shared<message_channel>(ws.get_executor());
                  online_users_[login_result.response.user_id] = channel;
                  log(debug, "User {} channel created. Online users: {}",
                      login_result.response.user_id, online_users_.size());
                  executeEffects(login_result.effects);
                  co_return co_await listen(std::move(ws), channel,
                                            login_result.response.user_id);
                } else {
                  log(info, "Login failed for user: {}", signin->email);
                  co_return;
                }
              } else {
                log(error, "Failed to parse SignIn request: {}",
                    signin.error().what());
              }
            } else if (method && *method == "SignUp") {
              if (auto signup =
                      rfl::from_generic<Logic::Request::SignUp>(*result);
                  signup) {
                log(debug, "Handling SignUp for email: {}", signup->email);
                const auto response = callbacks.signUp(*signup);
                const auto response_msg =
                    rfl::msgpack::write(response.response);
                co_await ws.async_write(boost::asio::buffer(response_msg),
                                        asioexec::use_sender);
                log(info, "Processed SignUp request for email: {}",
                    signup->email);
                log(trace, "SignUp response bytes: {} (hex={})",
                    response_msg.size(), toHex(response_msg));
              } else {
                log(error, "Failed to parse SignUp request: {}",
                    signup.error().what());
              }
            } else {
              log(warning, "Unknown method in first message: {}", *method);
            }
          } else {
            log(error, "Method field missing in first message.");
          }
        } else {
          log(error, "Failed to parse login message: {}",
              result.error().what());
        }
      }
    } catch (const std::exception &e) {
      log(error, "Login failed due to exception: {}", e.what());
      co_return;
    }
  }

  auto onAccept(tcp::socket socket) -> exec::task<void> {
    try {
      websocket_stream ws(std::move(socket), ssl_ctx_);

      ws.set_option(boost::beast::websocket::stream_base::decorator(
          [](boost::beast::websocket::response_type &res) {
            res.set(boost::beast::http::field::server,
                    std::string(BOOST_BEAST_VERSION_STRING) +
                        " websocket-server-async");
          }));

      log(debug, "Starting TLS handshake for {}",
          ws.next_layer().next_layer().remote_endpoint());
      co_await ws.next_layer().async_handshake(
          boost::asio::ssl::stream_base::server, asioexec::use_sender);
      {
        // TLS session details
        auto *ssl = ws.next_layer().native_handle();
        const char *ver = SSL_get_version(ssl);
        const char *cipher = SSL_get_cipher(ssl);
        log(debug, "TLS established: version={} cipher={}", ver, cipher);
      }
      co_await ws.async_accept(asioexec::use_sender);
      ws.binary(true);

      log(info, "New WebSocket connection accepted. Address: {}",
          ws.next_layer().next_layer().remote_endpoint().address().to_string());
      co_await onLogin(std::move(ws));
    } catch (const boost::system::system_error &e) {
      log(error, "Error during connection setup: {}", e.what());
      co_return;
    }
  }

  tcp::acceptor acceptor_;
  boost::asio::ssl::context ssl_ctx_;
  Logic::Callbacks callbacks;
  ::Data::DataBase &db_;
  ChannelManager channel_manager_;

  // Each connection is managed by a dedicated 'listen' coroutine which has
  // exclusive ownership of the websocket_stream. This is a "Structured
  // Concurrency" or "Actor" model.
  //
  // To send a message to a user, we don't access the websocket_stream directly.
  // Instead, we send the message to a thread-safe `message_channel` owned by
  // the connection's coroutine. The coroutine listens on this channel and the
  // websocket simultaneously, writing any messages it receives from the channel
  // to the websocket.
  //
  // This map stores the "sender" endpoint for each authenticated user's
  // channel. When the 'listen' coroutine terminates, its channel is destroyed,
  // and any attempt to send to it will gracefully fail. This ensures there are
  // no dangling pointers or lifetime issues.
  gtl::parallel_flat_hash_map<
      uint64_t, std::shared_ptr<boost::asio::experimental::channel<void(
                    boost::system::error_code, std::vector<char>)>>>
      online_users_;

public:
  auto accept_loop() -> exec::task<void> {
    log(info, "Server listening on port {}", acceptor_.local_endpoint().port());
    while (true) {
      try {
        auto socket = co_await acceptor_.async_accept(asioexec::use_sender);
        try {
          log(debug, "Accepted TCP connection from {}",
              socket.remote_endpoint());
        } catch (...) {
          log(debug, "Accepted TCP connection (remote endpoint unavailable)");
        }
        Async::Loop::submit(this->onAccept(std::move(socket)));
      } catch (const boost::system::system_error &e) {
        log(error, "Error in accept loop: {}", e.what());
      }
    }
  }
};
