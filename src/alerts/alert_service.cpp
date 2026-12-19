#include "alerts/alert_service.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>

#include "security/crypto_utils.hpp"

namespace signspeak {

AlertService::AlertService(Database& db, const AlertsConfig& cfg,
                           const isl::GlossTranslator& translator)
    : db_(db),
      cfg_(cfg),
      translator_(translator),
      transport_(std::make_shared<QueueOnlyTransport>()) {}

void AlertService::SetTransport(std::shared_ptr<AlertTransport> transport) {
  transport_ = transport ? std::move(transport) : std::make_shared<QueueOnlyTransport>();
}

std::string AlertService::Trim(const std::string& s) {
  std::size_t start = 0;
  while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
  std::size_t end = s.size();
  while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
  return s.substr(start, end - start);
}

std::string AlertService::ReplaceAll(std::string text, const std::string& from,
                                     const std::string& to) {
  if (from.empty()) return text;
  std::size_t pos = 0;
  while ((pos = text.find(from, pos)) != std::string::npos) {
    text.replace(pos, from.size(), to);
    pos += to.size();
  }
  return text;
}

std::string AlertService::UrlEncode(const std::string& value) {
  std::string out;
  out.reserve(value.size() * 2);
  for (unsigned char c : value) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out.push_back(static_cast<char>(c));
    } else {
      char buf[4];
      std::snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned int>(c));
      out += buf;
    }
  }
  return out;
}

Result<std::string> AlertService::NormalizeAndValidate(const std::string& raw_name,
                                                       const std::string& raw_phone) const {
  const std::string name = Trim(raw_name);
  if (name.size() < cfg_.min_guardian_name_length || name.size() > cfg_.max_guardian_name_length) {
    return Result<std::string>::Fail(ErrorCode::kValidationError,
                                     "Enter a valid guardian name.");
  }

  // Strip spaces, dashes, and parentheses; keep leading '+' if present.
  std::string clean;
  for (std::size_t i = 0; i < raw_phone.size(); ++i) {
    const unsigned char ch = static_cast<unsigned char>(raw_phone[i]);
    if (std::isdigit(ch)) {
      clean.push_back(static_cast<char>(ch));
    } else if (raw_phone[i] == '+' && clean.empty()) {
      clean.push_back('+');
    } else if (raw_phone[i] == ' ' || raw_phone[i] == '-' || raw_phone[i] == '(' ||
               raw_phone[i] == ')') {
      continue;
    } else {
      return Result<std::string>::Fail(ErrorCode::kValidationError,
                                       "Guardian phone contains invalid characters.");
    }
  }

  if (clean.empty()) {
    return Result<std::string>::Fail(ErrorCode::kValidationError,
                                     "Guardian phone number is required.");
  }
  if (clean[0] != '+') {
    if (clean.size() != 10) {
      return Result<std::string>::Fail(ErrorCode::kValidationError,
                                       "Enter a 10-digit mobile number or +country format.");
    }
    clean = cfg_.default_country_code + clean;
  }

  const std::size_t digits = clean.size() - 1;
  if (digits < 10 || digits > 15) {
    return Result<std::string>::Fail(ErrorCode::kValidationError,
                                     "Guardian phone number length is invalid.");
  }
  return Result<std::string>::Ok(std::move(clean));
}

Result<GuardianRecord> AlertService::SetPrimaryGuardian(int64_t user_id, const std::string& name,
                                                        const std::string& phone) {
  auto norm_phone = NormalizeAndValidate(name, phone);
  if (!norm_phone) {
    return Result<GuardianRecord>::Fail(norm_phone.error().code, norm_phone.error().message);
  }
  const std::string clean_name = Trim(name);
  auto id_res = db_.UpsertPrimaryGuardian(user_id, clean_name, norm_phone.value(),
                                          security::NowEpochSeconds());
  if (!id_res) return Result<GuardianRecord>::Fail(id_res.error().code, id_res.error().message);
  return db_.GetPrimaryGuardian(user_id);
}

Result<GuardianRecord> AlertService::GetPrimaryGuardian(int64_t user_id) {
  return db_.GetPrimaryGuardian(user_id);
}

Result<AlertDispatchResult> AlertService::TriggerSmsAlert(
    int64_t user_id, const std::string& username, const LocationSnapshot& location,
    const std::string& fallback_location_text) {
  auto guardian = db_.GetPrimaryGuardian(user_id);
  if (!guardian) {
    return Result<AlertDispatchResult>::Fail(ErrorCode::kNotFound,
                                             "Add a guardian phone number in Settings first.");
  }

  const int64_t now = security::NowEpochSeconds();
  auto last_ts = db_.GetLastAlertTimestamp(user_id);
  if (!last_ts) {
    return Result<AlertDispatchResult>::Fail(last_ts.error().code, last_ts.error().message);
  }
  if (cfg_.cooldown_seconds > 0 && last_ts.value() > 0 &&
      (now - last_ts.value()) < cfg_.cooldown_seconds) {
    const int64_t wait_s = cfg_.cooldown_seconds - (now - last_ts.value());
    return Result<AlertDispatchResult>::Fail(
        ErrorCode::kLockedOut,
        "Alert recently sent. Please wait " + std::to_string(wait_s) + "s before sending again.");
  }

  const std::string ta_tpl = translator_.LocalizedLabel("alert_sos_body", "ta");
  const std::string en_tpl = translator_.LocalizedLabel("alert_sos_body", "en");
  const std::string msg_ta = ReplaceAll(ta_tpl, "{user}", username);
  const std::string msg_en = ReplaceAll(en_tpl, "{user}", username);

  // Validate numeric GPS coords strictly; reject NaN/out-of-range without dropping the SOS.
  std::string loc_url;
  std::string loc_status = "unavailable";
  std::string loc_line;

  const bool valid_coords = location.has_fix && std::isfinite(location.latitude) &&
                            std::isfinite(location.longitude) && location.latitude >= -90.0 &&
                            location.latitude <= 90.0 && location.longitude >= -180.0 &&
                            location.longitude <= 180.0;
  if (valid_coords) {
    char url_buf[96];
    std::snprintf(url_buf, sizeof(url_buf), "https://maps.google.com/?q=%.5f,%.5f",
                  location.latitude, location.longitude);
    loc_url = url_buf;
    loc_status = location.is_stale ? "last_known" : "live";
    const char* key = location.is_stale ? "alert_location_last_known" : "alert_location_label";
    loc_line = translator_.LocalizedLabel(key, "ta") + " / " +
               translator_.LocalizedLabel(key, "en") + ": " + loc_url;
    if (std::isfinite(location.accuracy_m) && location.accuracy_m > 0.0f) {
      char acc_buf[32];
      std::snprintf(acc_buf, sizeof(acc_buf), " (+/-%.0fm)", location.accuracy_m);
      loc_line += acc_buf;
    }
  } else {
    std::string fallback = Trim(fallback_location_text);
    if (fallback.size() > 240) fallback.resize(240);
    if (!fallback.empty()) {
      loc_url = fallback;
      loc_status = "live";
      loc_line = translator_.LocalizedLabel("alert_location_label", "ta") + " / " +
                 translator_.LocalizedLabel("alert_location_label", "en") + ": " + loc_url;
    } else {
      loc_line = translator_.LocalizedLabel("alert_location_unavailable", "ta") + " / " +
                 translator_.LocalizedLabel("alert_location_unavailable", "en");
    }
  }

  const std::string combined = msg_ta + "\n" + msg_en + "\n" + loc_line;

  // Dispatch immediately through the active platform transport (zero confirmation gate).
  const std::string dispatch_status = transport_->SendSms(guardian.value().phone, combined);

  EmergencyAlertRecord rec;
  rec.user_id = user_id;
  rec.guardian_id = guardian.value().id;
  rec.channel = "sms";
  rec.status = dispatch_status;
  rec.guardian_phone = guardian.value().phone;
  rec.message_ta = msg_ta;
  rec.message_en = msg_en;
  rec.location_text = loc_url;
  rec.created_at = now;

  auto alert_id = db_.InsertEmergencyAlert(rec);
  if (!alert_id) {
    return Result<AlertDispatchResult>::Fail(alert_id.error().code, alert_id.error().message);
  }

  AlertDispatchResult out;
  out.alert_id = alert_id.value();
  out.guardian_name = guardian.value().name;
  out.guardian_phone = guardian.value().phone;
  out.emergency_number = cfg_.emergency_number;
  out.channel = rec.channel;
  out.status = rec.status;
  out.message_ta = msg_ta;
  out.message_en = msg_en;
  out.location_text = loc_url;
  out.location_status = loc_status;
  out.sms_preview = combined;
  out.sms_uri = "sms:" + out.guardian_phone + "?body=" + UrlEncode(combined);
  return Result<AlertDispatchResult>::Ok(std::move(out));
}

Result<std::vector<EmergencyAlertRecord>> AlertService::GetHistory(int64_t user_id, int limit) {
  return db_.ListEmergencyAlerts(user_id, limit);
}

}  // namespace signspeak
