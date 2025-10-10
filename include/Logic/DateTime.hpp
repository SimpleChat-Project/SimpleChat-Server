#pragma once
#include <chrono>
#include <sqlgen.hpp>

namespace Logic {
// 这个函数是线程安全的，并且返回一个 std::tm 的值（拷贝）
auto getCurrentTm() -> sqlgen::DateTime {
  const auto now = std::chrono::system_clock::now();
  const std::time_t t_c = std::chrono::system_clock::to_time_t(now);
  std::tm local_tm{}; // 在栈上创建，保证安全

#ifdef _WIN32
  localtime_s(&local_tm, &t_c);
#else
  localtime_r(&t_c, &local_tm);
#endif

  return local_tm;
}
}; // namespace Logic
