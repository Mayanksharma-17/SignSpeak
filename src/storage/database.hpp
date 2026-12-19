#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/result.hpp"
#include "preferences/prefs_types.hpp"

struct sqlite3;

namespace signspeak {

struct UserRecord {
  int64_t id = 0;
  std::string username;
  std::string email;
  std::string password_hash;
  int failed_attempts = 0;
  int64_t locked_until = 0;
  int64_t created_at = 0;
};

struct SessionRecord {
  std::string token_hash;
  int64_t user_id = 0;
  int64_t expires_at = 0;
  int64_t created_at = 0;
};

struct TranslationRecord {
  int64_t id = 0;
  int64_t user_id = 0;
  std::string gloss_csv;
  std::string primary_text;
  std::string secondary_text;
  std::string primary_lang;
  float confidence = 0.0f;
  bool saved = false;
  std::string category;
  int64_t created_at = 0;
};

struct GuardianRecord {
  int64_t id = 0;
  int64_t user_id = 0;
  std::string name;
  std::string phone;
  bool is_primary = true;
  int64_t created_at = 0;
};

struct EmergencyAlertRecord {
  int64_t id = 0;
  int64_t user_id = 0;
  int64_t guardian_id = 0;
  std::string channel;  // "sms"
  std::string status;   // "queued_sms" | "sent" | "failed"
  std::string guardian_phone;
  std::string message_ta;
  std::string message_en;
  std::string location_text;  // Optional Maps URL / coordinates when location is permitted.
  int64_t created_at = 0;
};

/// Embedded SQLite3 repository using WAL mode and strictly parameterized queries.
class Database {
 public:
  Database() = default;
  ~Database();

  Database(const Database&) = delete;
  Database& operator=(const Database&) = delete;

  /// Opens the database file, enables WAL/foreign keys, and runs idempotent migrations.
  Result<void> Open(const std::string& path, int busy_timeout_ms);
  void Close();

  // --- Users ---
  Result<int64_t> CreateUser(const std::string& username, const std::string& email,
                             const std::string& password_hash, int64_t created_at);
  Result<UserRecord> FindUserByLogin(const std::string& login);
  Result<UserRecord> FindUserById(int64_t user_id);
  Result<void> UpdateLoginFailure(int64_t user_id, int failed_attempts, int64_t locked_until);
  Result<void> ResetLoginFailures(int64_t user_id);

  // --- Sessions (hashed tokens only) ---
  Result<void> CreateSession(const SessionRecord& session);
  Result<SessionRecord> FindSessionByHash(const std::string& token_hash);
  Result<void> DeleteSessionByHash(const std::string& token_hash);
  Result<void> DeleteExpiredSessions(int64_t now_epoch);

  // --- Preferences ---
  Result<void> UpsertPreferences(const UserPreferences& prefs);
  Result<UserPreferences> GetPreferences(int64_t user_id);

  // --- Translation History (always scoped by user_id) ---
  Result<int64_t> InsertTranslation(const TranslationRecord& rec);
  Result<std::vector<TranslationRecord>> ListTranslations(int64_t user_id, bool saved_only,
                                                          int limit);
  Result<void> SetTranslationSaved(int64_t user_id, int64_t id, bool saved);
  Result<void> DeleteTranslation(int64_t user_id, int64_t id);

  // --- Guardians & Emergency Alerts (always scoped by user_id) ---
  Result<int64_t> UpsertPrimaryGuardian(int64_t user_id, const std::string& name,
                                        const std::string& phone, int64_t created_at);
  Result<GuardianRecord> GetPrimaryGuardian(int64_t user_id);
  Result<int64_t> InsertEmergencyAlert(const EmergencyAlertRecord& alert);
  Result<int64_t> GetLastAlertTimestamp(int64_t user_id);
  Result<std::vector<EmergencyAlertRecord>> ListEmergencyAlerts(int64_t user_id, int limit);

 private:
  Result<void> Exec(const char* sql);
  Result<void> RunMigrations();
  bool ColumnExists(const char* table, const char* column);

  sqlite3* db_ = nullptr;
};

}  // namespace signspeak
