#pragma once

#include "spdlog/spdlog.h"
#include "boost/asio/ip/tcp.hpp"
#include <format>

template <>
struct std::formatter<boost::asio::ip::tcp::endpoint>
    : std::formatter<std::string> {
  auto format(const boost::asio::ip::tcp::endpoint &endpoint,
              std::format_context &ctx) const {
    std::string s =
        endpoint.address().to_string() + ":" + std::to_string(endpoint.port());
    return std::formatter<std::string>::format(s, ctx);
  }
};

// Forward declaration for the initialization function
void initLogging();

// The old severity levels, for compatibility at call sites
enum SeverityLevel { trace, debug, info, warning, error, fatal };

// Mapping from old severity to spdlog level
inline spdlog::level::level_enum to_spdlog_level(SeverityLevel level) {
  switch (level) {
  case trace:
    return spdlog::level::trace;
  case debug:
    return spdlog::level::debug;
  case info:
    return spdlog::level::info;
  case warning:
    return spdlog::level::warn;
  case error:
    return spdlog::level::err;
  case fatal:
    return spdlog::level::critical;
  }
  return spdlog::level::off;
}

template <typename... Args>
void log(SeverityLevel level, std::format_string<Args...> fmt, Args &&...args) {
  spdlog::log(to_spdlog_level(level),
              std::format(fmt, std::forward<Args>(args)...));
}
