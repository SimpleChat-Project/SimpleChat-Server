#pragma once
#include <cstdint>
#include <sqlgen.hpp>
#include <sqlgen/ForeignKey.hpp>
#include <sqlgen/Timestamp.hpp>

namespace Data {

namespace DataType {

struct User {
  sqlgen::PrimaryKey<uint64_t, sqlgen::auto_incr> id;
  sqlgen::Varchar<20> username;
  sqlgen::Unique<sqlgen::Varchar<50>> email;
  sqlgen::Varchar<100> password_hash;
  sqlgen::DateTime created_at;
  uint8_t status; // 0 = offline, 1 = online, 2 = away
};

struct Conversation {
  sqlgen::PrimaryKey<uint64_t, sqlgen::auto_incr> id;
  uint8_t type; // 0 = private, 1 = group
  sqlgen::Varchar<50> title;
  sqlgen::DateTime created_at;
  sqlgen::DateTime updated_at;
};

struct ConversationMember {
  sqlgen::PrimaryKey<uint64_t, sqlgen::auto_incr> id;
  sqlgen::ForeignKey<uint64_t, Conversation, "id"> conversation_id;
  sqlgen::ForeignKey<uint64_t, User, "id"> user_id;
  sqlgen::DateTime joined_at;
  uint8_t role; // 0 = member, 1 = admin
};

struct Message {
  sqlgen::PrimaryKey<uint64_t, sqlgen::auto_incr> id;
  sqlgen::ForeignKey<uint64_t, Conversation, "id"> conversation_id;
  sqlgen::ForeignKey<uint64_t, User, "id"> sender_id;
  std::string content;
  sqlgen::DateTime sent_at;
  sqlgen::DateTime edited_at;
};

struct Friendship {
  sqlgen::PrimaryKey<uint64_t, sqlgen::auto_incr> id;
  sqlgen::ForeignKey<uint64_t, User, "id"> requester_id;
  sqlgen::ForeignKey<uint64_t, User, "id"> addressee_id;
  sqlgen::DateTime created_at;
  sqlgen::DateTime updated_at;
  uint8_t status;
};

struct Group {
  sqlgen::PrimaryKey<uint64_t, sqlgen::auto_incr> id;
  sqlgen::ForeignKey<uint64_t, User, "id"> owner_id;
  sqlgen::Varchar<50> name;
  sqlgen::Varchar<255> description;
  sqlgen::Varchar<255> avatar_url;
  sqlgen::DateTime created_at;
};

}; // namespace DataType

template <typename T>
concept IsSqlgenDataType = std::same_as<T, DataType::User> ||
                           std::same_as<T, DataType::Conversation> ||
                           std::same_as<T, DataType::ConversationMember> ||
                           std::same_as<T, DataType::Message>;

}; // namespace Data
