#pragma once
#include <Utils/Logger.hpp>
#include <boost/asio.hpp>
#include <boost/system/detail/error_code.hpp>
#include <concepts>
#include <exec/async_scope.hpp>
#include <execpools/asio/asio_thread_pool.hpp>
#include <stdexec/__detail/__sync_wait.hpp>
#include <stdexec/execution.hpp>

namespace Async {
class Loop {
public:
  template <std::invocable Func>
  static auto call_soon(const Func &&func) -> void {
    log(trace, "Posting a function to the io_context.");
    boost::asio::post(io_context_, std::forward<Func>(func));
  }

  template <stdexec::sender S> static auto submit(S &&sender) -> void {
    log(trace, "Spawning a sender to the async scope.");
    scope_.spawn(std::forward<S>(sender));
  }

  template <std::invocable Func, typename Duration>
  static auto startTimer(Func &&func, const Duration &interval) -> void {
    log(debug, "Starting a recurring timer.");
    std::function<void(const boost::system::error_code &)> handle_timeout;

    handle_timeout = [func = std::forward<Func>(func), interval,
                      &handle_timeout](const boost::system::error_code &ec) {
      if (ec) {
        log(error, "Timer error: {}", ec.message());
        return;
      }

      log(trace, "Executing timer callback.");
      func();

      timer_.expires_at(timer_.expiry() + interval);

      // 这里要想递归handle_timeout必须将定义与赋值分开
      timer_.async_wait(handle_timeout);
    };

    // 首次启动
    timer_.expires_after(interval);
    timer_.async_wait(handle_timeout);
  }

  static auto cancelTimer() -> void {
    log(debug, "Cancelling timer.");
    timer_.cancel();
  }

  static auto run() -> void {
    log(info, "Async Loop started.");
    // io_context_.get_executor().context().join();
    stdexec::sync_wait(scope_.on_empty());
    log(info, "Async Loop stopped.");
  }

  static auto stop() -> void {
    log(info, "Requesting stop for async scope and io_context.");
    scope_.request_stop();
    io_context_.get_executor().context().stop();
  }

  static auto getIOContext() -> auto & { return io_context_; }

private:
  static execpools::asio_thread_pool io_context_;
  static boost::asio::steady_timer timer_;
  static exec::async_scope scope_;
  static boost::asio::executor_work_guard<decltype(io_context_.get_executor())>
      work_guard_;
};

}; // namespace Async
