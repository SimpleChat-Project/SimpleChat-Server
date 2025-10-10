#pragma once
#include <sqlgen.hpp>
#include <sqlgen/sqlite.hpp>

namespace sqlgen {
namespace sqlite {

// 声明一个标签结构体
struct Connection_conn_tag {
  using type = Ref<sqlite3> Connection::*;
  friend type get(Connection_conn_tag);
};

// 模板，它将成为 Connection 的朋友
template <typename Tag, typename Tag::type M> struct Robber {
  friend typename Tag::type get(Tag) { return M; }
};

// 显式实例化模板，传入私有成员的指针
// 编译器在这里有权限访问 &Connection::conn_
template struct Robber<Connection_conn_tag, &Connection::conn_>;

auto lastInsertRowid(Result<Ref<Connection>> conn) -> uint64_t;

} // namespace sqlite
} // namespace sqlgen

// --- 黑魔法结束 ---
