#pragma once

#include <array>
#include <deque>

#include "isl/isl_types.hpp"

namespace signspeak::isl {

/// Signer-invariant normalized frame (origin = shoulder midpoint, scale = shoulder width).
struct NormalizedFrame {
  bool left_mask = false;   // Explicit mask avoids treating missing hands as (0,0,0).
  bool right_mask = false;
  std::array<Point3, kHandLandmarkCount> left{};
  std::array<Point3, kHandLandmarkCount> right{};
};

/// Stateless single-frame hand normalizer (used directly by unit tests).
NormalizedFrame NormalizeFrame(const LandmarkFrame& frame, float min_visibility);

/// Stateful 147-dim feature extractor matching models/feature_spec.json:
/// - feature_order: left_hand(21x3), right_hand(21x3), pose_head[0,7,8,9,10](5x3),
///   pose_shoulders[11,12](2x3)
/// - running median shoulder center/width fallback when shoulders momentarily drop out
/// - missing landmarks stay exact 0.0f
class FeatureExtractor {
 public:
  explicit FeatureExtractor(float min_visibility);

  /// Extracts a normalized 147-float feature vector; returns false if neither hand is present
  /// or no shoulder baseline has ever been observed.
  bool Extract(const LandmarkFrame& frame, bool swap_hands,
               std::array<float, kModelFeatureDim>& out_features);

  void Reset();

 private:
  float min_visibility_;
  std::deque<Point3> center_history_;
  std::deque<float> width_history_;
};

}  // namespace signspeak::isl
