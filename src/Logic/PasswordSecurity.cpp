#include "Logic/PasswordSecurity.hpp"
#include "Utils/Logger.hpp"
#include <stdexcept>

// 引入 libsodium 的 C 头文件
#include <sodium.h>

namespace {
// 内部辅助函数，确保 libsodium 只被初始化一次
// 在 C++11及以后版本，静态局部变量的初始化是线程安全的
void ensure_initialized() {
  static bool initialized = false;
  if (!initialized) {
    log(debug, "Initializing libsodium...");
    if (sodium_init() < 0) {
      // 如果初始化失败，这是一个致命错误
      log(fatal, "Failed to initialize libsodium!");
      throw std::runtime_error("Failed to initialize libsodium!");
    }
    log(info, "Libsodium initialized successfully.");
    initialized = true;
  }
}
} // namespace

namespace PasswordSecurity {

std::string hash_password(std::string_view password) {
  ensure_initialized();

  log(trace, "Hashing a new password.");
  // 创建一个足够大的缓冲区来存储哈希字符串
  // crypto_pwhash_STRBYTES 保证了缓冲区大小足够
  char hashed_password[crypto_pwhash_STRBYTES];

  // 调用 libsodium 的核心函数来生成哈希
  // 我们使用推荐的交互式应用程序的计算成本参数
  if (crypto_pwhash_str(hashed_password, password.data(), password.length(),
                        crypto_pwhash_OPSLIMIT_INTERACTIVE,
                        crypto_pwhash_MEMLIMIT_INTERACTIVE) != 0) {
    // 如果函数返回值不为0，说明哈希失败
    log(error, "Failed to hash password. The password might be too long or "
             "memory might be insufficient.");
    throw std::runtime_error("Failed to hash password. The password might be "
                             "too long or memory might be insufficient.");
  }

  log(trace, "Password hashing successful.");
  // 将 C 风格的字符数组转换为 C++ string 并返回
  return std::string(hashed_password);
}

bool verify_password(std::string_view password, std::string_view stored_hash) {
  ensure_initialized();

  log(trace, "Verifying a password.");
  // 调用 libsodium 的验证函数
  // 这个函数是时间恒定的，可以防止侧信道时序攻击
  if (crypto_pwhash_str_verify(stored_hash.data(), password.data(),
                               password.length()) == 0) {
    // 返回值为 0 表示验证成功
    log(trace, "Password verification successful.");
    return true;
  }

  // 返回值不为 0 表示密码不匹配或哈希格式无效
  log(trace, "Password verification failed (password mismatch or invalid hash).");
  return false;
}

}; // namespace PasswordSecurity
