#include "isl/normalizer.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace signspeak::isl {
namespace {

constexpr float kMinShoulderWidth = 1e-4f;
constexpr std::size_t kMedianWindow = 15;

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

float MedianOf(std::vector<float> vals) {
  if (vals.empty()) return 0.0f;
  const std::size_t mid = vals.size() / 2;
  std::nth_element(vals.begin(), vals.begin() + static_cast<std::ptrdiff_t>(mid), vals.end());
  return vals[mid];
}

void WriteNormalizedPoint(const Point3& p, const Point3& center, float inv_scale, float* dst) {
  dst[0] = (p.x - center.x) * inv_scale;
  dst[1] = (p.y - center.y) * inv_scale;
  dst[2] = (p.z - center.z) * inv_scale;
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

void FeatureExtractor::Reset() {
  center_history_.clear();
  width_history_.clear();
}

bool FeatureExtractor::Extract(const LandmarkFrame& frame, bool swap_hands,
                               std::array<float, kModelFeatureDim>& out) {
  out.fill(0.0f);

  // Update running median shoulder center & width when shoulders are observed.
  if (frame.shoulders_valid) {
    const float dx = frame.right_shoulder.x - frame.left_shoulder.x;
    const float dy = frame.right_shoulder.y - frame.left_shoulder.y;
    const float dz = frame.right_shoulder.z - frame.left_shoulder.z;
    const float w = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (w >= kMinShoulderWidth) {
      Point3 c{
          0.5f * (frame.left_shoulder.x + frame.right_shoulder.x),
          0.5f * (frame.left_shoulder.y + frame.right_shoulder.y),
          0.5f * (frame.left_shoulder.z + frame.right_shoulder.z),
      };
      center_history_.push_back(c);
      width_history_.push_back(w);
      if (center_history_.size() > kMedianWindow) center_history_.pop_front();
      if (width_history_.size() > kMedianWindow) width_history_.pop_front();
    }
  }

  if (width_history_.empty()) return false;

  std::vector<float> xs, ys, zs;
  xs.reserve(center_history_.size());
  ys.reserve(center_history_.size());
  zs.reserve(center_history_.size());
  for (const auto& p : center_history_) {
    xs.push_back(p.x);
    ys.push_back(p.y);
    zs.push_back(p.z);
  }
  const Point3 center{MedianOf(xs), MedianOf(ys), MedianOf(zs)};
  const float width = MedianOf(std::vector<float>(width_history_.begin(), width_history_.end()));
  if (width < kMinShoulderWidth) return false;
  const float inv_scale = 1.0f / width;

  const HandLandmarks& left_src = swap_hands ? frame.right_hand : frame.left_hand;
  const HandLandmarks& right_src = swap_hands ? frame.left_hand : frame.right_hand;
  const bool left_ok = left_src.present && left_src.visibility >= min_visibility_;
  const bool right_ok = right_src.present && right_src.visibility >= min_visibility_;
  if (!left_ok && !right_ok) return false;

  // [0..62]: left_hand (21x3)
  if (left_ok) {
    for (std::size_t i = 0; i < kHandLandmarkCount; ++i) {
      WriteNormalizedPoint(left_src.points[i], center, inv_scale, &out[i * 3]);
    }
  }
  // [63..125]: right_hand (21x3)
  if (right_ok) {
    for (std::size_t i = 0; i < kHandLandmarkCount; ++i) {
      WriteNormalizedPoint(right_src.points[i], center, inv_scale, &out[63 + i * 3]);
    }
  }
  // [126..140]: pose_head_idx [0,7,8,9,10] (5x3)
  for (std::size_t i = 0; i < kPoseHeadLandmarkCount; ++i) {
    if (frame.pose_head_valid[i]) {
      WriteNormalizedPoint(frame.pose_head[i], center, inv_scale, &out[126 + i * 3]);
    }
  }
  // [141..146]: pose_shoulders [11,12] (2x3)
  if (frame.shoulders_valid) {
    WriteNormalizedPoint(frame.left_shoulder, center, inv_scale, &out[141]);
    WriteNormalizedPoint(frame.right_shoulder, center, inv_scale, &out[144]);
  }
  return true;
}

}  // namespace signspeak::isl
