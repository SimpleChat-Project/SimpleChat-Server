#pragma once
#include <Data/DataTypes.hpp>
#include <Utils/Fatal.hpp>
#include <Utils/Logger.hpp>
#include <sqlgen.hpp>
#include <sqlgen/sqlite.hpp>
#include <sqlgen/sqlite/Connection.hpp>

using namespace sqlgen::literals;

namespace Data {

class DataBase {
public:
  // 在成员初始化列表中调用辅助函数来初始化 conn_
  DataBase(const std::string &database)
      : conn_(initialize_connection(database)) {}

  auto getConnection() -> sqlgen::Ref<sqlgen::sqlite::Connection> const {
    return conn_;
  }

private:
  // 将初始化逻辑封装到一个私有静态函数中
  static sqlgen::Ref<sqlgen::sqlite::Connection>
  initialize_connection(const std::string &database) {
    log(trace, "Ensuring table '{}' exists...", "User");
    const auto gen_user =
        sqlgen::create_table<DataType::User> | sqlgen::if_not_exists;
    log(trace, "Ensuring table '{}' exists...", "Conversation");
    const auto gen_conversation =
        sqlgen::create_table<DataType::Conversation> | sqlgen::if_not_exists;
    log(trace, "Ensuring table '{}' exists...", "ConversationMember");
    const auto gen_conversation_member =
        sqlgen::create_table<DataType::ConversationMember> |
        sqlgen::if_not_exists;
    log(trace, "Ensuring table '{}' exists...", "Message");
    const auto gen_message =
        sqlgen::create_table<DataType::Message> | sqlgen::if_not_exists;

    log(trace, "Connecting to database '{}' and creating tables...", database);
    auto result = sqlgen::sqlite::connect(database)
                      .and_then(gen_user)
                      .and_then(gen_conversation)
                      .and_then(gen_conversation_member)
                      .and_then(gen_message);

    if (!result) {
      std::string error_msg = "Failed to initialize database: " +
                              std::string(result.error().what());
      LOG_FATAL("{}", error_msg);
    } else {
      log(debug, "Database tables checked/created successfully.");
    }
    return result.value();
  }

  const sqlgen::Ref<sqlgen::sqlite::Connection> conn_;
};

}; // namespace Data
