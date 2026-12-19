#include "isl/normalizer.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace signspeak::isl {
namespace {

constexpr float kMinShoulderWidth = 1e-4f;

void NormalizeHand(const HandLandmarks& src, const Point3& center, float inv_scale,
                   float min_visibility, bool& mask_out,
                   std::array<Point3, kHandLandmarkCount>& dst) {
  if (!src.present || src.visibility < min_visibility) {
    mask_out = false;
    return;
  }
  mask_out = true;
  for (std::size_t i = 0; i < kHandLandmarkCount; ++i) {
    dst[i] = Point3{
        (src.points[i].x - center.x) * inv_scale,
        (src.points[i].y - center.y) * inv_scale,
        (src.points[i].z - center.z) * inv_scale,
    };
  }
}

std::array<Point3, kHandLandmarkCount> ToPixelHand(const HandLandmarks& src, float w, float h,
                                                   bool mirror_x) {
  std::array<Point3, kHandLandmarkCount> out{};
  for (std::size_t i = 0; i < kHandLandmarkCount; ++i) {
    const float nx = mirror_x ? (1.0f - src.points[i].x) : src.points[i].x;
    out[i] = Point3{nx * w, src.points[i].y * h, src.points[i].z * w};
  }
  return out;
}

}  // namespace

NormalizedFrame NormalizeFrame(const LandmarkFrame& frame, float min_visibility) {
  NormalizedFrame out;
  if (!frame.shoulders_valid) return out;

  const float dx = frame.right_shoulder.x - frame.left_shoulder.x;
  const float dy = frame.right_shoulder.y - frame.left_shoulder.y;
  const float dz = frame.right_shoulder.z - frame.left_shoulder.z;
  const float width = std::sqrt(dx * dx + dy * dy + dz * dz);
  if (width < kMinShoulderWidth) return out;

  const Point3 center{
      0.5f * (frame.left_shoulder.x + frame.right_shoulder.x),
      0.5f * (frame.left_shoulder.y + frame.right_shoulder.y),
      0.5f * (frame.left_shoulder.z + frame.right_shoulder.z),
  };
  const float inv_scale = 1.0f / width;

  NormalizeHand(frame.left_hand, center, inv_scale, min_visibility, out.left_mask, out.left);
  NormalizeHand(frame.right_hand, center, inv_scale, min_visibility, out.right_mask, out.right);
  return out;
}

FeatureExtractor::FeatureExtractor(float min_visibility) : min_visibility_(min_visibility) {}

bool FeatureExtractor::Extract(const LandmarkFrame& frame, bool mirror_selfie,
                               std::array<float, kModelFeatureDim>& out) {
  out.fill(0.0f);

  const bool left_ok = frame.left_hand.present && frame.left_hand.visibility >= min_visibility_;
  const bool right_ok = frame.right_hand.present && frame.right_hand.visibility >= min_visibility_;
  if (!left_ok && !right_ok) return false;

  const float w = (frame.image_width > 1.0f) ? frame.image_width : 480.0f;
  const float h = (frame.image_height > 1.0f) ? frame.image_height : 360.0f;

  std::vector<std::array<Point3, kHandLandmarkCount>> hands;
  hands.reserve(2);
  if (left_ok) hands.push_back(ToPixelHand(frame.left_hand, w, h, mirror_selfie));
  if (right_ok) hands.push_back(ToPixelHand(frame.right_hand, w, h, mirror_selfie));

  // Sort detected hands by wrist X (landmark 0), smallest first per normalization.json.
  if (hands.size() == 2 && hands[1][0].x < hands[0][0].x) {
    std::swap(hands[0], hands[1]);
  }

  // Mean centre of detected points only (21 for 1 hand, 42 for 2 hands).
  double sx = 0.0, sy = 0.0, sz = 0.0;
  const std::size_t n_pts = hands.size() * kHandLandmarkCount;
  for (const auto& hand : hands) {
    for (const auto& pt : hand) {
      sx += pt.x;
      sy += pt.y;
      sz += pt.z;
    }
  }
  const float inv_n = 1.0f / static_cast<float>(n_pts);
  const float cx = static_cast<float>(sx) * inv_n;
  const float cy = static_cast<float>(sy) * inv_n;
  const float cz = static_cast<float>(sz) * inv_n;

  float max_abs = 0.0f;
  for (const auto& hand : hands) {
    for (const auto& pt : hand) {
      max_abs = std::max(max_abs, std::fabs(pt.x - cx));
      max_abs = std::max(max_abs, std::fabs(pt.y - cy));
      max_abs = std::max(max_abs, std::fabs(pt.z - cz));
    }
  }
  const float inv_scale = 1.0f / (max_abs + 1e-6f);

  for (std::size_t h_idx = 0; h_idx < hands.size(); ++h_idx) {
    const std::size_t base = h_idx * kHandLandmarkCount * kModelCoordsPerPoint;
    for (std::size_t i = 0; i < kHandLandmarkCount; ++i) {
      out[base + i * 3 + 0] = (hands[h_idx][i].x - cx) * inv_scale;
      out[base + i * 3 + 1] = (hands[h_idx][i].y - cy) * inv_scale;
      out[base + i * 3 + 2] = (hands[h_idx][i].z - cz) * inv_scale;
    }
  }
  return true;
}

}  // namespace signspeak::isl
