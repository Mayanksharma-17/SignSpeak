#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "alerts/alert_transport.hpp"
#include "config/app_config.hpp"
#include "core/result.hpp"
#include "isl/translator.hpp"
#include "storage/database.hpp"

namespace signspeak {

struct LocationSnapshot {
  bool has_fix = false;
  double latitude = 0.0;
  double longitude = 0.0;
  float accuracy_m = 0.0f;
  bool is_stale = false;  // True when reusing a cached/last-known fix.
};

struct AlertDispatchResult {
  int64_t alert_id = 0;
  std::string guardian_name;
  std::string guardian_phone;
  std::string emergency_number;
  std::string channel;          // "sms"
  std::string status;           // "sent" | "queued_sms"
  std::string message_ta;
  std::string message_en;
  std::string location_text;    // Maps URL when available, empty otherwise.
  std::string location_status;  // "live" | "last_known" | "unavailable"
  std::string sms_preview;      // Exact UTF-8 body handed to AlertTransport.
  std::string sms_uri;          // Fallback URI for environments lacking background SmsManager.
};

/// Validates guardian contacts, enforces SOS cooldown, and dispatches bilingual SMS alerts.
class AlertService {
 public:
  AlertService(Database& db, const AlertsConfig& cfg, const isl::GlossTranslator& translator);

  /// Plugs in a platform SMS transport (e.g., Android SmsManager or gateway). Null resets default.
  void SetTransport(std::shared_ptr<AlertTransport> transport);

  /// Validates name & normalizes phone (10-digit Indian -> +91..., or valid E.164).
  Result<std::string> NormalizeAndValidate(const std::string& name, const std::string& phone) const;

  Result<GuardianRecord> SetPrimaryGuardian(int64_t user_id, const std::string& name,
                                            const std::string& phone);
  Result<GuardianRecord> GetPrimaryGuardian(int64_t user_id);

  /// Dispatches a bilingual Tamil + English SOS SMS immediately if cooldown has elapsed.
  Result<AlertDispatchResult> TriggerSmsAlert(int64_t user_id, const std::string& username,
                                              const LocationSnapshot& location = {},
                                              const std::string& fallback_location_text = "");

  Result<std::vector<EmergencyAlertRecord>> GetHistory(int64_t user_id, int limit);

 private:
  static std::string Trim(const std::string& s);
  static std::string ReplaceAll(std::string text, const std::string& from, const std::string& to);
  static std::string UrlEncode(const std::string& value);

  Database& db_;
  const AlertsConfig& cfg_;
  const isl::GlossTranslator& translator_;
  std::shared_ptr<AlertTransport> transport_;
};

}  // namespace signspeak
