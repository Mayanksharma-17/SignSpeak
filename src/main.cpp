#include <iostream>
#include <string>

#include "app/signspeak_app.hpp"

int main(int argc, char* argv[]) {
  const std::string config_path = argc > 1 ? argv[1] : "config/app_config.json";
  auto app_res = signspeak::SignSpeakApp::Create(config_path);
  if (!app_res) {
    std::cerr << "[ERROR] Startup failed: " << app_res.error().message << "\n";
    return 1;
  }
  auto& app = *app_res.value();

  std::cout << app.config().app_name << " v" << app.config().app_version << " backend ready.\n";
  std::cout << "Tagline (TA): " << app.Label("app_tagline", "ta") << "\n";
  std::cout << "Tagline (EN): " << app.Label("app_tagline", "en") << "\n";
  std::cout << "Commands: signup | login | onboard | theme | sign | history | reset | quit\n";

  std::string token;
  std::string cmd;
  while (std::cout << "\nsignspeak> " && std::cin >> cmd) {
    if (cmd == "quit") break;

    if (cmd == "signup") {
      std::string user, email, pass;
      std::cout << "username email password: ";
      std::cin >> user >> email >> pass;
      auto r = app.Signup(user, email, std::move(pass));
      std::cout << (r ? "Account created. user_id=" + std::to_string(r.value())
                      : "Error: " + r.error().message)
                << "\n";
    } else if (cmd == "login") {
      std::string login, pass;
      std::cout << "username_or_email password: ";
      std::cin >> login >> pass;
      auto r = app.Login(login, std::move(pass));
      if (!r) {
        std::cout << "Error: " << r.error().message << "\n";
        continue;
      }
      token = r.value().token;
      std::cout << "Logged in as " << r.value().username
                << " | onboarding_required=" << (r.value().onboarding_required ? "true" : "false")
                << "\n";
      if (r.value().onboarding_required) {
        std::cout << "Prompt: " << app.Label("choose_primary_language", "ta") << " / "
                  << app.Label("choose_primary_language", "en") << " (run 'onboard')\n";
      }
    } else if (cmd == "onboard") {
      std::string lang;
      std::cout << "primary_language (ta/en): ";
      std::cin >> lang;
      auto r = app.CompleteOnboarding(token, lang);
      std::cout << (r ? "Saved: primary=" + r.value().primary_language +
                            " secondary=" + r.value().secondary_language
                      : "Error: " + r.error().message)
                << "\n";
    } else if (cmd == "theme") {
      std::string mode;
      std::cout << "theme_mode (dark/light): ";
      std::cin >> mode;
      auto cur = app.GetPreferences(token);
      if (!cur) {
        std::cout << "Error: " << cur.error().message << "\n";
        continue;
      }
      cur.value().theme_mode = mode;
      auto r = app.UpdatePreferences(token, cur.value());
      std::cout << (r ? "Theme set to " + r.value().theme_mode : "Error: " + r.error().message)
                << "\n";
    } else if (cmd == "sign") {
      std::string gloss;
      float conf = 0.92f;
      std::cout << "gloss confidence: ";
      std::cin >> gloss >> conf;
      signspeak::Result<signspeak::isl::TranslationSnapshot> last =
          signspeak::Result<signspeak::isl::TranslationSnapshot>::Fail(
              signspeak::ErrorCode::kUnauthorized, "No frames");
      for (int i = 0; i < app.config().isl.debounce_frames; ++i) {
        last = app.SubmitGlossCandidate(token, gloss, conf, true, true, 16.5f);
      }
      if (!last) {
        std::cout << "Error: " << last.error().message << "\n";
      } else {
        std::cout << "Primary  (" << last.value().primary_lang << "): " << last.value().primary_text
                  << "\n";
        std::cout << "Secondary: " << last.value().secondary_text << "\n";
      }
    } else if (cmd == "history") {
      auto r = app.GetHistory(token, false, 20);
      if (!r) {
        std::cout << "Error: " << r.error().message << "\n";
      } else {
        for (const auto& row : r.value()) {
          std::cout << "#" << row.id << " [" << row.primary_lang << "] " << row.primary_text
                    << " | " << row.secondary_text << " (" << row.gloss_csv << ")\n";
        }
      }
    } else if (cmd == "reset") {
      auto r = app.ResetActiveSentence(token);
      std::cout << (r ? "Sentence cleared." : "Error: " + r.error().message) << "\n";
    } else {
      std::cout << "Unknown command.\n";
    }
  }
  return 0;
}
