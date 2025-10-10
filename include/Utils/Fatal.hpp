#pragma once

#include "spdlog/spdlog.h"
#include <format>
#include <source_location>
#include <cstdlib> // For std::abort

template <typename... Args>
[[noreturn]] void fatal_internal(const std::source_location &location,
                                 std::format_string<Args...> fmt,
                                 Args &&...args) {
  auto msg = std::format(fmt, std::forward<Args>(args)...);
  auto location_info =
      std::format("file: {}({}:{}) `{}`: ", location.file_name(),
                  location.line(), location.column(), location.function_name());
  // Log as critical
  spdlog::critical("{}{}", location_info, msg);
  // Flush logs to ensure the message is written
  if (spdlog::default_logger()) {
    spdlog::default_logger()->flush();
  }
  // Abort program
  std::abort();
}

#define LOG_FATAL(...) fatal_internal(std::source_location::current(), __VA_ARGS__)
