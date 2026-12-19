#include "isl/one_euro_filter.hpp"

#include <cmath>

namespace signspeak::isl {
namespace {

constexpr float kTwoPi = 6.283185307f;

}  // namespace

OneEuroFilter::OneEuroFilter(float min_cutoff, float beta, float d_cutoff)
    : min_cutoff_(min_cutoff), beta_(beta), d_cutoff_(d_cutoff) {}

float OneEuroFilter::SmoothingFactor(float dt_seconds, float cutoff_hz) {
  const float r = kTwoPi * cutoff_hz * dt_seconds;
  return r / (r + 1.0f);
}

float OneEuroFilter::Filter(float value, float dt_seconds) {
  if (!initialized_ || dt_seconds <= 0.0f) {
    initialized_ = true;
    prev_x_ = value;
    prev_dx_ = 0.0f;
    return value;
  }

  const float dx = (value - prev_x_) / dt_seconds;
  const float a_d = SmoothingFactor(dt_seconds, d_cutoff_);
  const float dx_hat = a_d * dx + (1.0f - a_d) * prev_dx_;

  const float cutoff = min_cutoff_ + beta_ * std::fabs(dx_hat);
  const float a = SmoothingFactor(dt_seconds, cutoff);
  const float x_hat = a * value + (1.0f - a) * prev_x_;

  prev_x_ = x_hat;
  prev_dx_ = dx_hat;
  return x_hat;
}

void OneEuroFilter::Reset() {
  initialized_ = false;
  prev_x_ = 0.0f;
  prev_dx_ = 0.0f;
}

}  // namespace signspeak::isl
