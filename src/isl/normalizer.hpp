#pragma once

#include <array>

#include "isl/isl_types.hpp"

namespace signspeak::isl {

/// Signer-invariant normalized frame (origin = shoulder midpoint, scale = shoulder width).
struct NormalizedFrame {
  bool left_mask = false;
  bool right_mask = false;
  std::array<Point3, kHandLandmarkCount> left{};
  std::array<Point3, kHandLandmarkCount> right{};
};

/// Stateless single-frame hand normalizer (used directly by unit tests).
NormalizedFrame NormalizeFrame(const LandmarkFrame& frame, float min_visibility);

/// Converts up to 2 detected MediaPipe hands into the exact (42, 3) normalized tensor
/// required by models/normalization.json:
/// 1. Pixel coords: X = x * width, Y = y * height, Z = z * width
/// 2. Sort hands by wrist X (landmark 0), smallest first; missing hand stays exact 0.0f
/// 3. Subtract mean of detected points, divide by max(abs(detected - centre)) + 1e-6f
class FeatureExtractor {
 public:
  explicit FeatureExtractor(float min_visibility);

  bool Extract(const LandmarkFrame& frame, bool mirror_selfie,
               std::array<float, kModelFeatureDim>& out_features);

  void Reset() {}

 private:
  float min_visibility_;
};

}  // namespace signspeak::isl
