#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace signspeak::isl {

constexpr std::size_t kHandLandmarkCount = 21;
constexpr std::size_t kModelNumLandmarks = 42;     // 2 hands x 21 landmarks
constexpr std::size_t kModelCoordsPerPoint = 3;   // (x, y, z)
constexpr std::size_t kModelFeatureDim = kModelNumLandmarks * kModelCoordsPerPoint;  // 126

struct Point3 {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
};

struct HandLandmarks {
  bool present = false;
  float visibility = 0.0f;
  std::array<Point3, kHandLandmarkCount> points{};
};

/// Single camera frame payload sent from MediaPipe Hand Landmarker into C++.
struct LandmarkFrame {
  int64_t timestamp_ms = 0;
  float image_width = 480.0f;
  float image_height = 360.0f;
  Point3 left_shoulder{};
  Point3 right_shoulder{};
  bool shoulders_valid = false;
  HandLandmarks left_hand{};
  HandLandmarks right_hand{};
};

enum class TrackingState {
  kIdle = 0,
  kTracking,
  kSignLocked,
  kLowConfidence,
};

struct ModelCandidate {
  std::string label;
  float confidence = 0.0f;
};

struct ModelPrediction {
  bool ready = false;
  std::string top_label;
  float top_confidence = 0.0f;
  float inference_ms = 0.0f;
  std::size_t frames_buffered = 0;
  std::vector<ModelCandidate> top_k;
};

struct PhraseEntry {
  std::string id;
  std::vector<std::string> gloss;
  std::string ta;
  std::string en;
  std::string category;
  bool quick_speak = false;
};

/// Flat, UI-agnostic state snapshot emitted to Kotlin / Android / preview UI.
struct TranslationSnapshot {
  bool left_hand_ok = false;
  bool right_hand_ok = false;
  float inference_ms = 0.0f;
  float confidence = 0.0f;
  std::size_t frames_buffered = 0;
  TrackingState state = TrackingState::kIdle;
  std::vector<std::string> gloss_tokens;
  std::vector<ModelCandidate> top_k;
  std::string primary_text;
  std::string secondary_text;
  std::string primary_lang = "ta";
  std::string category = "daily";
  bool sentence_complete = false;
};

}  // namespace signspeak::isl
