#pragma once

#include <string>

namespace signspeak {

/// Pluggable outbound SMS transport so native Android SmsManager or an HTTP gateway
/// can dispatch alerts immediately without changing AlertService.
class AlertTransport {
 public:
  virtual ~AlertTransport() = default;

  /// Sends the SMS body immediately; returns "sent" on dispatch or "queued_sms" if offline/no SIM.
  virtual std::string SendSms(const std::string& phone_e164, const std::string& body_utf8) = 0;
};

/// Default transport for environments without a cellular modem (e.g., local Linux preview).
class QueueOnlyTransport final : public AlertTransport {
 public:
  std::string SendSms(const std::string& /*phone_e164*/,
                      const std::string& /*body_utf8*/) override {
    return "queued_sms";
  }
};

}  // namespace signspeak
