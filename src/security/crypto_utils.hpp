#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "config/app_config.hpp"
#include "core/result.hpp"

namespace signspeak::security {

/// Initializes libsodium once per process. Safe to call repeatedly.
Result<void> InitCrypto();

/// Hashes a password with Argon2id (random per-user salt, tunable low-RAM profile).
Result<std::string> HashPassword(const std::string& password, const SecurityConfig& cfg);

/// Verifies a password against an encoded Argon2id hash string (constant-time).
bool VerifyPassword(const std::string& encoded_hash, const std::string& password);

/// Generates a CSPRNG hex-encoded opaque session token.
std::string GenerateSessionToken(std::size_t num_bytes);

/// Returns lowercase hex SHA-256 digest (used so raw session tokens never touch disk).
std::string Sha256Hex(const std::string& input);

/// Overwrites sensitive string memory via sodium_memzero to limit RAM exposure.
void SecureClear(std::string& secret);

/// Current Unix epoch time in seconds.
int64_t NowEpochSeconds();

}  // namespace signspeak::security
