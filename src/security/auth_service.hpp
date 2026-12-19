#pragma once

#include <cstdint>
#include <string>

#include "config/app_config.hpp"
#include "core/result.hpp"
#include "storage/database.hpp"

namespace signspeak {

struct AuthSession {
  int64_t user_id = 0;
  std::string username;
  std::string token;       // Returned once to client; only its SHA-256 hash is stored.
  int64_t expires_at = 0;
  bool onboarding_required = false;
};

/// Handles account creation, Argon2id login verification, lockout, and hashed sessions.
class AuthService {
 public:
  AuthService(Database& db, const AppConfig& cfg);

  Result<int64_t> Signup(const std::string& username, const std::string& email,
                         std::string password);

  /// Authenticates by username or email. Uses generic errors to prevent user enumeration.
  Result<AuthSession> Login(const std::string& login, std::string password);

  /// Validates an opaque bearer token and returns the owning user_id.
  Result<int64_t> ValidateSession(const std::string& token);

  /// Revokes a session immediately.
  Result<void> Logout(const std::string& token);

 private:
  Result<void> ValidateUsername(const std::string& username) const;
  Result<void> ValidateEmail(const std::string& email) const;
  Result<void> ValidatePassword(const std::string& password) const;

  Database& db_;
  const AppConfig& cfg_;
};

}  // namespace signspeak
