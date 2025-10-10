#pragma once
#include <string>

namespace PasswordSecurity {

/**
 * @brief Hashes a password using Argon2id with recommended security parameters.
 *
 * This function takes a plain-text password and returns a secure hash string.
 * The returned string contains the algorithm, cost parameters, a unique salt,
 * and the resulting hash, all in a standard format.
 *
 * @param password The plain-text password to hash.
 * @return A string containing the secure password hash.
 * @throw std::runtime_error if libsodium fails to initialize or the hashing process fails.
 */
std::string hash_password(std::string_view password);

/**
 * @brief Verifies a plain-text password against a stored hash.
 *
 * This function securely compares a user-provided password with a previously
 * generated hash string. It extracts the salt and cost parameters from the hash
 * string automatically.
 *
 * @param password The plain-text password to verify.
 * @param stored_hash The hash string retrieved from the database.
 * @return true if the password matches the hash, false otherwise.
 * @throw std::runtime_error if libsodium fails to initialize.
 */
bool verify_password(std::string_view password, std::string_view stored_hash);

} // namespace PasswordSecurity
