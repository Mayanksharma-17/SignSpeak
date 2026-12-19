#pragma once

namespace signspeak::isl {

/// Allocation-free 1-Euro low-pass filter (Casiez et al., CHI 2012).
/// Smooths jitter when hands hold steady while preserving fast motion responsiveness.
class OneEuroFilter {
 public:
  OneEuroFilter(float min_cutoff, float beta, float d_cutoff);

  float Filter(float value, float dt_seconds);
  void Reset();

 private:
  static float SmoothingFactor(float dt_seconds, float cutoff_hz);

  float min_cutoff_;
  float beta_;
  float d_cutoff_;
  bool initialized_ = false;
  float prev_x_ = 0.0f;
  float prev_dx_ = 0.0f;
};

}  // namespace signspeak::isl
