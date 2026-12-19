#include "storage/database.hpp"

#include <sqlite3.h>

#include <memory>

namespace signspeak {
namespace {

struct StmtDeleter {
  void operator()(sqlite3_stmt* s) const {
    if (s) sqlite3_finalize(s);
  }
};
using StmtPtr = std::unique_ptr<sqlite3_stmt, StmtDeleter>;

std::string ColText(sqlite3_stmt* stmt, int col) {
  const unsigned char* raw = sqlite3_column_text(stmt, col);
  return raw ? reinterpret_cast<const char*>(raw) : "";
}

StmtPtr Prepare(sqlite3* db, const char* sql) {
  sqlite3_stmt* raw = nullptr;
  if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK) return nullptr;
  return StmtPtr(raw);
}

}  // namespace

Database::~Database() { Close(); }

void Database::Close() {
  if (db_) {
    sqlite3_close(db_);
    db_ = nullptr;
  }
}

Result<void> Database::Exec(const char* sql) {
  char* err = nullptr;
  const int rc = sqlite3_exec(db_, sql, nullptr, nullptr, &err);
  if (rc != SQLITE_OK) {
    std::string msg = err ? err : sqlite3_errmsg(db_);
    if (err) sqlite3_free(err);
    return Result<void>::Fail(ErrorCode::kStorageError, std::move(msg));
  }
  return Result<void>::Ok();
}

Result<void> Database::Open(const std::string& path, int busy_timeout_ms) {
  Close();
  if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
    std::string msg = db_ ? sqlite3_errmsg(db_) : "sqlite3_open failed";
    Close();
    return Result<void>::Fail(ErrorCode::kStorageError, std::move(msg));
  }
  sqlite3_busy_timeout(db_, busy_timeout_ms);
  if (auto r = Exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON;");
      !r) {
    Close();
    return r;
  }
  return RunMigrations();
}

Result<void> Database::RunMigrations() {
  constexpr const char* kSchema = R"SQL(
    CREATE TABLE IF NOT EXISTS users (
      id INTEGER PRIMARY KEY AUTOINCREMENT,
      username TEXT NOT NULL UNIQUE COLLATE NOCASE,
      email TEXT NOT NULL UNIQUE COLLATE NOCASE,
      password_hash TEXT NOT NULL,
      failed_attempts INTEGER NOT NULL DEFAULT 0,
      locked_until INTEGER NOT NULL DEFAULT 0,
      created_at INTEGER NOT NULL
    );
    CREATE TABLE IF NOT EXISTS sessions (
      token_hash TEXT PRIMARY KEY,
      user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
      expires_at INTEGER NOT NULL,
      created_at INTEGER NOT NULL
    );
    CREATE INDEX IF NOT EXISTS idx_sessions_user ON sessions(user_id);
    CREATE TABLE IF NOT EXISTS preferences (
      user_id INTEGER PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE,
      primary_language TEXT NOT NULL,
      secondary_language TEXT NOT NULL,
      theme_mode TEXT NOT NULL,
      speech_speed REAL NOT NULL,
      dominant_hand TEXT NOT NULL,
      auto_speak INTEGER NOT NULL,
      haptics INTEGER NOT NULL,
      show_bilingual_subtitle INTEGER NOT NULL,
      onboarding_complete INTEGER NOT NULL,
      help_hold_ms INTEGER NOT NULL DEFAULT 3000
    );
    CREATE TABLE IF NOT EXISTS translations (
      id INTEGER PRIMARY KEY AUTOINCREMENT,
      user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
      gloss_csv TEXT NOT NULL,
      primary_text TEXT NOT NULL,
      secondary_text TEXT NOT NULL,
      primary_lang TEXT NOT NULL,
      confidence REAL NOT NULL,
      saved INTEGER NOT NULL DEFAULT 0,
      category TEXT NOT NULL DEFAULT 'daily',
      created_at INTEGER NOT NULL
    );
    CREATE INDEX IF NOT EXISTS idx_trans_user_time ON translations(user_id, created_at DESC);
    CREATE TABLE IF NOT EXISTS guardians (
      id INTEGER PRIMARY KEY AUTOINCREMENT,
      user_id INTEGER NOT NULL UNIQUE REFERENCES users(id) ON DELETE CASCADE,
      name TEXT NOT NULL,
      phone TEXT NOT NULL,
      is_primary INTEGER NOT NULL DEFAULT 1,
      created_at INTEGER NOT NULL
    );
    CREATE INDEX IF NOT EXISTS idx_guardians_user ON guardians(user_id);
    CREATE TABLE IF NOT EXISTS emergency_alerts (
      id INTEGER PRIMARY KEY AUTOINCREMENT,
      user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
      guardian_id INTEGER REFERENCES guardians(id) ON DELETE SET NULL,
      channel TEXT NOT NULL,
      status TEXT NOT NULL,
      guardian_phone TEXT NOT NULL,
      message_ta TEXT NOT NULL,
      message_en TEXT NOT NULL,
      location_text TEXT NOT NULL DEFAULT '',
      created_at INTEGER NOT NULL
    );
    CREATE INDEX IF NOT EXISTS idx_alerts_user_time ON emergency_alerts(user_id, created_at DESC);
  )SQL";
  if (auto r = Exec(kSchema); !r) return r;
  // Safe additive migrations for pre-existing local databases.
  if (!ColumnExists("preferences", "help_hold_ms")) {
    if (auto r = Exec("ALTER TABLE preferences ADD COLUMN help_hold_ms INTEGER NOT NULL DEFAULT 3000;"); !r) {
      return r;
    }
  }
  if (!ColumnExists("emergency_alerts", "location_text")) {
    return Exec("ALTER TABLE emergency_alerts ADD COLUMN location_text TEXT NOT NULL DEFAULT '';");
  }
  return Result<void>::Ok();
}

bool Database::ColumnExists(const char* table, const char* column) {
  std::string sql = std::string("PRAGMA table_info(") + table + ");";
  auto stmt = Prepare(db_, sql.c_str());
  if (!stmt) return false;
  while (sqlite3_step(stmt.get()) == SQLITE_ROW) {
    if (ColText(stmt.get(), 1) == column) return true;
  }
  return false;
}

Result<int64_t> Database::CreateUser(const std::string& username, const std::string& email,
                                     const std::string& password_hash, int64_t created_at) {
  auto stmt = Prepare(db_,
                      "INSERT INTO users(username, email, password_hash, created_at) "
                      "VALUES(?, ?, ?, ?);");
  if (!stmt) return Result<int64_t>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));

  sqlite3_bind_text(stmt.get(), 1, username.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 2, email.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 3, password_hash.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(stmt.get(), 4, created_at);

  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_CONSTRAINT) {
    return Result<int64_t>::Fail(ErrorCode::kConflict, "Username or email already exists.");
  }
  if (rc != SQLITE_DONE) {
    return Result<int64_t>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }
  return Result<int64_t>::Ok(sqlite3_last_insert_rowid(db_));
}

Result<UserRecord> Database::FindUserByLogin(const std::string& login) {
  auto stmt = Prepare(db_,
                      "SELECT id, username, email, password_hash, failed_attempts, locked_until, "
                      "created_at FROM users WHERE username = ? OR email = ? LIMIT 1;");
  if (!stmt) return Result<UserRecord>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));

  sqlite3_bind_text(stmt.get(), 1, login.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 2, login.c_str(), -1, SQLITE_TRANSIENT);

  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_DONE) {
    return Result<UserRecord>::Fail(ErrorCode::kNotFound, "User not found.");
  }
  if (rc != SQLITE_ROW) {
    return Result<UserRecord>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }

  UserRecord u;
  u.id = sqlite3_column_int64(stmt.get(), 0);
  u.username = ColText(stmt.get(), 1);
  u.email = ColText(stmt.get(), 2);
  u.password_hash = ColText(stmt.get(), 3);
  u.failed_attempts = sqlite3_column_int(stmt.get(), 4);
  u.locked_until = sqlite3_column_int64(stmt.get(), 5);
  u.created_at = sqlite3_column_int64(stmt.get(), 6);
  return Result<UserRecord>::Ok(std::move(u));
}

Result<UserRecord> Database::FindUserById(int64_t user_id) {
  auto stmt = Prepare(db_,
                      "SELECT id, username, email, password_hash, failed_attempts, locked_until, "
                      "created_at FROM users WHERE id = ? LIMIT 1;");
  if (!stmt) return Result<UserRecord>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_int64(stmt.get(), 1, user_id);
  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_DONE) return Result<UserRecord>::Fail(ErrorCode::kNotFound, "User not found.");
  if (rc != SQLITE_ROW) return Result<UserRecord>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  UserRecord u;
  u.id = sqlite3_column_int64(stmt.get(), 0);
  u.username = ColText(stmt.get(), 1);
  u.email = ColText(stmt.get(), 2);
  u.password_hash = ColText(stmt.get(), 3);
  u.failed_attempts = sqlite3_column_int(stmt.get(), 4);
  u.locked_until = sqlite3_column_int64(stmt.get(), 5);
  u.created_at = sqlite3_column_int64(stmt.get(), 6);
  return Result<UserRecord>::Ok(std::move(u));
}

Result<void> Database::UpdateLoginFailure(int64_t user_id, int failed_attempts,
                                          int64_t locked_until) {
  auto stmt = Prepare(db_, "UPDATE users SET failed_attempts = ?, locked_until = ? WHERE id = ?;");
  if (!stmt) return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_int(stmt.get(), 1, failed_attempts);
  sqlite3_bind_int64(stmt.get(), 2, locked_until);
  sqlite3_bind_int64(stmt.get(), 3, user_id);
  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }
  return Result<void>::Ok();
}

Result<void> Database::ResetLoginFailures(int64_t user_id) {
  return UpdateLoginFailure(user_id, 0, 0);
}

Result<void> Database::CreateSession(const SessionRecord& s) {
  auto stmt = Prepare(db_,
                      "INSERT INTO sessions(token_hash, user_id, expires_at, created_at) "
                      "VALUES(?, ?, ?, ?);");
  if (!stmt) return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_text(stmt.get(), 1, s.token_hash.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(stmt.get(), 2, s.user_id);
  sqlite3_bind_int64(stmt.get(), 3, s.expires_at);
  sqlite3_bind_int64(stmt.get(), 4, s.created_at);
  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }
  return Result<void>::Ok();
}

Result<SessionRecord> Database::FindSessionByHash(const std::string& token_hash) {
  auto stmt = Prepare(db_,
                      "SELECT token_hash, user_id, expires_at, created_at "
                      "FROM sessions WHERE token_hash = ? LIMIT 1;");
  if (!stmt) return Result<SessionRecord>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_text(stmt.get(), 1, token_hash.c_str(), -1, SQLITE_TRANSIENT);
  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_DONE) return Result<SessionRecord>::Fail(ErrorCode::kUnauthorized, "Invalid session.");
  if (rc != SQLITE_ROW) return Result<SessionRecord>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));

  SessionRecord s;
  s.token_hash = ColText(stmt.get(), 0);
  s.user_id = sqlite3_column_int64(stmt.get(), 1);
  s.expires_at = sqlite3_column_int64(stmt.get(), 2);
  s.created_at = sqlite3_column_int64(stmt.get(), 3);
  return Result<SessionRecord>::Ok(std::move(s));
}

Result<void> Database::DeleteSessionByHash(const std::string& token_hash) {
  auto stmt = Prepare(db_, "DELETE FROM sessions WHERE token_hash = ?;");
  if (!stmt) return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_text(stmt.get(), 1, token_hash.c_str(), -1, SQLITE_TRANSIENT);
  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }
  return Result<void>::Ok();
}

Result<void> Database::DeleteExpiredSessions(int64_t now_epoch) {
  auto stmt = Prepare(db_, "DELETE FROM sessions WHERE expires_at <= ?;");
  if (!stmt) return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_int64(stmt.get(), 1, now_epoch);
  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }
  return Result<void>::Ok();
}

Result<void> Database::UpsertPreferences(const UserPreferences& p) {
  auto stmt = Prepare(db_, R"SQL(
    INSERT INTO preferences(
      user_id, primary_language, secondary_language, theme_mode, speech_speed,
      dominant_hand, auto_speak, haptics, show_bilingual_subtitle, onboarding_complete,
      help_hold_ms
    ) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    ON CONFLICT(user_id) DO UPDATE SET
      primary_language = excluded.primary_language,
      secondary_language = excluded.secondary_language,
      theme_mode = excluded.theme_mode,
      speech_speed = excluded.speech_speed,
      dominant_hand = excluded.dominant_hand,
      auto_speak = excluded.auto_speak,
      haptics = excluded.haptics,
      show_bilingual_subtitle = excluded.show_bilingual_subtitle,
      onboarding_complete = excluded.onboarding_complete,
      help_hold_ms = excluded.help_hold_ms;
  )SQL");
  if (!stmt) return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));

  sqlite3_bind_int64(stmt.get(), 1, p.user_id);
  sqlite3_bind_text(stmt.get(), 2, p.primary_language.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 3, p.secondary_language.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 4, p.theme_mode.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_double(stmt.get(), 5, p.speech_speed);
  sqlite3_bind_text(stmt.get(), 6, p.dominant_hand.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int(stmt.get(), 7, p.auto_speak ? 1 : 0);
  sqlite3_bind_int(stmt.get(), 8, p.haptics ? 1 : 0);
  sqlite3_bind_int(stmt.get(), 9, p.show_bilingual_subtitle ? 1 : 0);
  sqlite3_bind_int(stmt.get(), 10, p.onboarding_complete ? 1 : 0);
  sqlite3_bind_int(stmt.get(), 11, p.help_hold_ms);

  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }
  return Result<void>::Ok();
}

Result<UserPreferences> Database::GetPreferences(int64_t user_id) {
  auto stmt = Prepare(db_,
                      "SELECT user_id, primary_language, secondary_language, theme_mode, "
                      "speech_speed, dominant_hand, auto_speak, haptics, "
                      "show_bilingual_subtitle, onboarding_complete, help_hold_ms "
                      "FROM preferences WHERE user_id = ? LIMIT 1;");
  if (!stmt) return Result<UserPreferences>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_int64(stmt.get(), 1, user_id);
  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_DONE) return Result<UserPreferences>::Fail(ErrorCode::kNotFound, "No prefs.");
  if (rc != SQLITE_ROW) return Result<UserPreferences>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));

  UserPreferences p;
  p.user_id = sqlite3_column_int64(stmt.get(), 0);
  p.primary_language = ColText(stmt.get(), 1);
  p.secondary_language = ColText(stmt.get(), 2);
  p.theme_mode = ColText(stmt.get(), 3);
  p.speech_speed = sqlite3_column_double(stmt.get(), 4);
  p.dominant_hand = ColText(stmt.get(), 5);
  p.auto_speak = sqlite3_column_int(stmt.get(), 6) != 0;
  p.haptics = sqlite3_column_int(stmt.get(), 7) != 0;
  p.show_bilingual_subtitle = sqlite3_column_int(stmt.get(), 8) != 0;
  p.onboarding_complete = sqlite3_column_int(stmt.get(), 9) != 0;
  p.help_hold_ms = sqlite3_column_int(stmt.get(), 10);
  return Result<UserPreferences>::Ok(std::move(p));
}

Result<int64_t> Database::InsertTranslation(const TranslationRecord& rec) {
  auto stmt = Prepare(db_,
                      "INSERT INTO translations(user_id, gloss_csv, primary_text, secondary_text, "
                      "primary_lang, confidence, saved, category, created_at) "
                      "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?);");
  if (!stmt) return Result<int64_t>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_int64(stmt.get(), 1, rec.user_id);
  sqlite3_bind_text(stmt.get(), 2, rec.gloss_csv.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 3, rec.primary_text.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 4, rec.secondary_text.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 5, rec.primary_lang.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_double(stmt.get(), 6, static_cast<double>(rec.confidence));
  sqlite3_bind_int(stmt.get(), 7, rec.saved ? 1 : 0);
  sqlite3_bind_text(stmt.get(), 8, rec.category.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(stmt.get(), 9, rec.created_at);
  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return Result<int64_t>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }
  return Result<int64_t>::Ok(sqlite3_last_insert_rowid(db_));
}

Result<std::vector<TranslationRecord>> Database::ListTranslations(int64_t user_id, bool saved_only,
                                                                  int limit) {
  const char* sql = saved_only
                        ? "SELECT id, user_id, gloss_csv, primary_text, secondary_text, "
                          "primary_lang, confidence, saved, category, created_at FROM translations "
                          "WHERE user_id = ? AND saved = 1 ORDER BY created_at DESC LIMIT ?;"
                        : "SELECT id, user_id, gloss_csv, primary_text, secondary_text, "
                          "primary_lang, confidence, saved, category, created_at FROM translations "
                          "WHERE user_id = ? ORDER BY created_at DESC LIMIT ?;";
  auto stmt = Prepare(db_, sql);
  if (!stmt) {
    return Result<std::vector<TranslationRecord>>::Fail(ErrorCode::kStorageError,
                                                        sqlite3_errmsg(db_));
  }
  sqlite3_bind_int64(stmt.get(), 1, user_id);
  sqlite3_bind_int(stmt.get(), 2, limit);

  std::vector<TranslationRecord> rows;
  while (true) {
    const int rc = sqlite3_step(stmt.get());
    if (rc == SQLITE_DONE) break;
    if (rc != SQLITE_ROW) {
      return Result<std::vector<TranslationRecord>>::Fail(ErrorCode::kStorageError,
                                                          sqlite3_errmsg(db_));
    }
    TranslationRecord r;
    r.id = sqlite3_column_int64(stmt.get(), 0);
    r.user_id = sqlite3_column_int64(stmt.get(), 1);
    r.gloss_csv = ColText(stmt.get(), 2);
    r.primary_text = ColText(stmt.get(), 3);
    r.secondary_text = ColText(stmt.get(), 4);
    r.primary_lang = ColText(stmt.get(), 5);
    r.confidence = static_cast<float>(sqlite3_column_double(stmt.get(), 6));
    r.saved = sqlite3_column_int(stmt.get(), 7) != 0;
    r.category = ColText(stmt.get(), 8);
    r.created_at = sqlite3_column_int64(stmt.get(), 9);
    rows.push_back(std::move(r));
  }
  return Result<std::vector<TranslationRecord>>::Ok(std::move(rows));
}

Result<void> Database::SetTranslationSaved(int64_t user_id, int64_t id, bool saved) {
  auto stmt = Prepare(db_, "UPDATE translations SET saved = ? WHERE id = ? AND user_id = ?;");
  if (!stmt) return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_int(stmt.get(), 1, saved ? 1 : 0);
  sqlite3_bind_int64(stmt.get(), 2, id);
  sqlite3_bind_int64(stmt.get(), 3, user_id);
  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }
  return sqlite3_changes(db_) > 0
             ? Result<void>::Ok()
             : Result<void>::Fail(ErrorCode::kNotFound, "Translation not found.");
}

Result<void> Database::DeleteTranslation(int64_t user_id, int64_t id) {
  auto stmt = Prepare(db_, "DELETE FROM translations WHERE id = ? AND user_id = ?;");
  if (!stmt) return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_int64(stmt.get(), 1, id);
  sqlite3_bind_int64(stmt.get(), 2, user_id);
  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return Result<void>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }
  return sqlite3_changes(db_) > 0
             ? Result<void>::Ok()
             : Result<void>::Fail(ErrorCode::kNotFound, "Translation not found.");
}

Result<int64_t> Database::UpsertPrimaryGuardian(int64_t user_id, const std::string& name,
                                                const std::string& phone, int64_t created_at) {
  auto stmt = Prepare(db_, R"SQL(
    INSERT INTO guardians(user_id, name, phone, is_primary, created_at)
    VALUES(?, ?, ?, 1, ?)
    ON CONFLICT(user_id) DO UPDATE SET
      name = excluded.name,
      phone = excluded.phone;
  )SQL");
  if (!stmt) return Result<int64_t>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_int64(stmt.get(), 1, user_id);
  sqlite3_bind_text(stmt.get(), 2, name.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 3, phone.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(stmt.get(), 4, created_at);
  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return Result<int64_t>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }
  auto cur = GetPrimaryGuardian(user_id);
  if (!cur) return Result<int64_t>::Fail(cur.error().code, cur.error().message);
  return Result<int64_t>::Ok(cur.value().id);
}

Result<GuardianRecord> Database::GetPrimaryGuardian(int64_t user_id) {
  auto stmt = Prepare(db_,
                      "SELECT id, user_id, name, phone, is_primary, created_at "
                      "FROM guardians WHERE user_id = ? LIMIT 1;");
  if (!stmt) return Result<GuardianRecord>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_int64(stmt.get(), 1, user_id);
  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_DONE) {
    return Result<GuardianRecord>::Fail(ErrorCode::kNotFound, "No guardian configured.");
  }
  if (rc != SQLITE_ROW) {
    return Result<GuardianRecord>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }
  GuardianRecord g;
  g.id = sqlite3_column_int64(stmt.get(), 0);
  g.user_id = sqlite3_column_int64(stmt.get(), 1);
  g.name = ColText(stmt.get(), 2);
  g.phone = ColText(stmt.get(), 3);
  g.is_primary = sqlite3_column_int(stmt.get(), 4) != 0;
  g.created_at = sqlite3_column_int64(stmt.get(), 5);
  return Result<GuardianRecord>::Ok(std::move(g));
}

Result<int64_t> Database::InsertEmergencyAlert(const EmergencyAlertRecord& a) {
  auto stmt = Prepare(db_,
                      "INSERT INTO emergency_alerts(user_id, guardian_id, channel, status, "
                      "guardian_phone, message_ta, message_en, location_text, created_at) "
                      "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?);");
  if (!stmt) return Result<int64_t>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_int64(stmt.get(), 1, a.user_id);
  if (a.guardian_id > 0) {
    sqlite3_bind_int64(stmt.get(), 2, a.guardian_id);
  } else {
    sqlite3_bind_null(stmt.get(), 2);
  }
  sqlite3_bind_text(stmt.get(), 3, a.channel.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 4, a.status.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 5, a.guardian_phone.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 6, a.message_ta.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 7, a.message_en.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt.get(), 8, a.location_text.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(stmt.get(), 9, a.created_at);
  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return Result<int64_t>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  }
  return Result<int64_t>::Ok(sqlite3_last_insert_rowid(db_));
}

Result<int64_t> Database::GetLastAlertTimestamp(int64_t user_id) {
  auto stmt = Prepare(db_,
                      "SELECT created_at FROM emergency_alerts WHERE user_id = ? "
                      "ORDER BY created_at DESC LIMIT 1;");
  if (!stmt) return Result<int64_t>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  sqlite3_bind_int64(stmt.get(), 1, user_id);
  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_DONE) return Result<int64_t>::Ok(0);
  if (rc != SQLITE_ROW) return Result<int64_t>::Fail(ErrorCode::kStorageError, sqlite3_errmsg(db_));
  return Result<int64_t>::Ok(sqlite3_column_int64(stmt.get(), 0));
}

Result<std::vector<EmergencyAlertRecord>> Database::ListEmergencyAlerts(int64_t user_id,
                                                                        int limit) {
  auto stmt = Prepare(db_,
                      "SELECT id, user_id, COALESCE(guardian_id, 0), channel, status, "
                      "guardian_phone, message_ta, message_en, location_text, created_at "
                      "FROM emergency_alerts WHERE user_id = ? ORDER BY created_at DESC LIMIT ?;");
  if (!stmt) {
    return Result<std::vector<EmergencyAlertRecord>>::Fail(ErrorCode::kStorageError,
                                                           sqlite3_errmsg(db_));
  }
  sqlite3_bind_int64(stmt.get(), 1, user_id);
  sqlite3_bind_int(stmt.get(), 2, limit);

  std::vector<EmergencyAlertRecord> out;
  while (true) {
    const int rc = sqlite3_step(stmt.get());
    if (rc == SQLITE_DONE) break;
    if (rc != SQLITE_ROW) {
      return Result<std::vector<EmergencyAlertRecord>>::Fail(ErrorCode::kStorageError,
                                                             sqlite3_errmsg(db_));
    }
    EmergencyAlertRecord a;
    a.id = sqlite3_column_int64(stmt.get(), 0);
    a.user_id = sqlite3_column_int64(stmt.get(), 1);
    a.guardian_id = sqlite3_column_int64(stmt.get(), 2);
    a.channel = ColText(stmt.get(), 3);
    a.status = ColText(stmt.get(), 4);
    a.guardian_phone = ColText(stmt.get(), 5);
    a.message_ta = ColText(stmt.get(), 6);
    a.message_en = ColText(stmt.get(), 7);
    a.location_text = ColText(stmt.get(), 8);
    a.created_at = sqlite3_column_int64(stmt.get(), 9);
    out.push_back(std::move(a));
  }
  return Result<std::vector<EmergencyAlertRecord>>::Ok(std::move(out));
}

}  // namespace signspeak
