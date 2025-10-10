#include "Utils/DataBaseRobber.hpp"

namespace sqlgen {
namespace sqlite {

auto lastInsertRowid(Result<Ref<Connection>> conn) -> uint64_t {
  // 使用 get 函数访问私有成员
  auto private_member_ptr = get(sqlgen::sqlite::Connection_conn_tag{});
  auto &conn_member = (*conn).get()->*private_member_ptr;
  sqlite3 *raw_conn = conn_member.get();
  int64_t last_id = sqlite3_last_insert_rowid(raw_conn);
  return static_cast<uint64_t>(last_id);
}
}; // namespace sqlite
}; // namespace sqlgen
