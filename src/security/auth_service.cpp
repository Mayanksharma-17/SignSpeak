#include "security/auth_service.hpp"

#include <cctype>

#include "security/crypto_utils.hpp"

namespace signspeak {
namespace {

bool IsAllowedUsernameChar(char c) {
  return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '-';
}

UserPreferences DefaultPrefsForUser(int64_t user_id, const DefaultsConfig& d) {
  UserPreferences p;
  p.user_id = user_id;
  p.primary_language = d.primary_language;
  p.secondary_language = d.secondary_language;
  p.theme_mode = d.theme_mode;
  p.speech_speed = d.speech_speed;
  p.dominant_hand = d.dominant_hand;
  p.auto_speak = d.auto_speak;
  p.haptics = d.haptics;
  p.show_bilingual_subtitle = d.show_bilingual_subtitle;
  p.onboarding_complete = false;  // Prompt user for primary language right after first login.
  return p;
}

}  // namespace

AuthService::AuthService(Database& db, const AppConfig& cfg) : db_(db), cfg_(cfg) {}

Result<void> AuthService::ValidateUsername(const std::string& username) const {
  const auto& s = cfg_.security;
  if (username.size() < s.min_username_length || username.size() > s.max_username_length) {
    return Result<void>::Fail(ErrorCode::kValidationError, "Username length out of range.");
  }
  for (char c : username) {
    if (!IsAllowedUsernameChar(c)) {
      return Result<void>::Fail(ErrorCode::kValidationError,
                                "Username allows letters, digits, '_', '.', '-'.");
    }
  }
  return Result<void>::Ok();
}

Result<void> AuthService::ValidateEmail(const std::string& email) const {
  if (email.size() < 5 || email.size() > 120) {
    return Result<void>::Fail(ErrorCode::kValidationError, "Email length out of range.");
  }
  const auto at = email.find('@');
  const auto dot = email.find('.', at == std::string::npos ? 0 : at + 1);
  if (at == std::string::npos || at == 0 || dot == std::string::npos || dot == email.size() - 1 ||
      email.find(' ') != std::string::npos) {
    return Result<void>::Fail(ErrorCode::kValidationError, "Invalid email format.");
  }
  return Result<void>::Ok();
}

Result<void> AuthService::ValidatePassword(const std::string& password) const {
  const auto& s = cfg_.security;
  if (password.size() < s.min_password_length || password.size() > s.max_password_length) {
    return Result<void>::Fail(ErrorCode::kValidationError, "Password length out of range.");
  }
  bool has_letter = false;
  bool has_digit = false;
  for (char c : password) {
    has_letter |= std::isalpha(static_cast<unsigned char>(c)) != 0;
    has_digit |= std::isdigit(static_cast<unsigned char>(c)) != 0;
  }
  if (!has_letter || !has_digit) {
    return Result<void>::Fail(ErrorCode::kValidationError,
                              "Password must include at least one letter and one digit.");
  }
  return Result<void>::Ok();
}

Result<int64_t> AuthService::Signup(const std::string& username, const std::string& email,
                                    std::string password) {
  auto cleanup = [&]() { security::SecureClear(password); };

  if (auto r = ValidateUsername(username); !r) {
    cleanup();
    return Result<int64_t>::Fail(r.error().code, r.error().message);
  }
  if (auto r = ValidateEmail(email); !r) {
    cleanup();
    return Result<int64_t>::Fail(r.error().code, r.error().message);
  }
  if (auto r = ValidatePassword(password); !r) {
    cleanup();
    return Result<int64_t>::Fail(r.error().code, r.error().message);
  }

  auto hash_res = security::HashPassword(password, cfg_.security);
  cleanup();
  if (!hash_res) return Result<int64_t>::Fail(hash_res.error().code, hash_res.error().message);

  auto user_id = db_.CreateUser(username, email, hash_res.value(), security::NowEpochSeconds());
  if (!user_id) return user_id;

  // Seed default preferences (Tamil primary + English secondary, onboarding pending).
  auto prefs_res = db_.UpsertPreferences(DefaultPrefsForUser(user_id.value(), cfg_.defaults));
  if (!prefs_res) {
    return Result<int64_t>::Fail(prefs_res.error().code, prefs_res.error().message);
  }
  return user_id;
}

Result<AuthSession> AuthService::Login(const std::string& login, std::string password) {
  auto cleanup = [&]() { security::SecureClear(password); };
  const int64_t now = security::NowEpochSeconds();
  db_.DeleteExpiredSessions(now);

  if (login.empty() || password.empty() || login.size() > 120 ||
      password.size() > cfg_.security.max_password_length) {
    cleanup();
    return Result<AuthSession>::Fail(ErrorCode::kUnauthorized, "Invalid credentials.");
  }

  auto user_res = db_.FindUserByLogin(login);
  if (!user_res) {
    cleanup();
    return Result<AuthSession>::Fail(ErrorCode::kUnauthorized, "Invalid credentials.");
  }

  const auto& user = user_res.value();
  if (user.locked_until > now) {
    cleanup();
    return Result<AuthSession>::Fail(ErrorCode::kLockedOut,
                                     "Account temporarily locked due to failed attempts.");
  }

  const bool match = security::VerifyPassword(user.password_hash, password);
  cleanup();
  if (!match) {
    const int next_fails = user.failed_attempts + 1;
    const int64_t lock_until =
        next_fails >= cfg_.security.max_failed_attempts ? now + cfg_.security.lockout_seconds : 0;
    db_.UpdateLoginFailure(user.id, next_fails, lock_until);
    if (lock_until > 0) {
      return Result<AuthSession>::Fail(ErrorCode::kLockedOut,
                                       "Too many failed attempts. Account temporarily locked.");
    }
    return Result<AuthSession>::Fail(ErrorCode::kUnauthorized, "Invalid credentials.");
  }

  db_.ResetLoginFailures(user.id);

  std::string raw_token = security::GenerateSessionToken(cfg_.security.session_token_bytes);
  SessionRecord s;
  s.token_hash = security::Sha256Hex(raw_token);
  s.user_id = user.id;
  s.created_at = now;
  s.expires_at = now + cfg_.security.session_ttl_seconds;
  if (auto r = db_.CreateSession(s); !r) {
    security::SecureClear(raw_token);
    return Result<AuthSession>::Fail(r.error().code, r.error().message);
  }

  auto prefs_res = db_.GetPreferences(user.id);
  const bool needs_onboarding = !prefs_res || !prefs_res.value().onboarding_complete;

  return Result<AuthSession>::Ok(
      AuthSession{user.id, user.username, std::move(raw_token), s.expires_at, needs_onboarding});
}

Result<int64_t> AuthService::ValidateSession(const std::string& token) {
  if (token.empty()) {
    return Result<int64_t>::Fail(ErrorCode::kUnauthorized, "Missing session token.");
  }
  auto res = db_.FindSessionByHash(security::Sha256Hex(token));
  if (!res) return Result<int64_t>::Fail(ErrorCode::kUnauthorized, "Invalid session.");
  if (res.value().expires_at <= security::NowEpochSeconds()) {
    db_.DeleteSessionByHash(res.value().token_hash);
    return Result<int64_t>::Fail(ErrorCode::kUnauthorized, "Session expired.");
  }
  return Result<int64_t>::Ok(res.value().user_id);
}

Result<void> AuthService::Logout(const std::string& token) {
  if (token.empty()) return Result<void>::Ok();
  return db_.DeleteSessionByHash(security::Sha256Hex(token));
}

}  // namespace signspeak
