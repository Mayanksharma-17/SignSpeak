#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "config/app_config.hpp"
#include "core/result.hpp"
#include "isl/isl_types.hpp"

namespace signspeak::isl {

/// Pure C++20 inference runtime for the trained Keras 2-layer GRU ISL classifier
/// (T=30, F=147, GRU64 -> GRU64 -> Dense128(ReLU) -> Dense260(Softmax)).
/// Zero dynamic allocations during inference and zero external ML runtime dependencies.
class GruClassifier {
 public:
  explicit GruClassifier(const IslConfig& cfg);

  Result<void> Load(const std::string& weights_path, const std::string& labels_path);
  bool is_loaded() const { return loaded_; }

  /// Appends one active normalized frame, resamples active clip -> T=30, and runs forward pass.
  ModelPrediction PushAndPredict(const std::array<float, kModelFeatureDim>& features);

  /// Clears active temporal clip buffer (e.g., on idle timeout or Reset).
  void ResetClip();

  /// Runs stateless inference on an explicit T-frame sequence (used for unit verification).
  ModelPrediction PredictSequence(const std::vector<std::array<float, kModelFeatureDim>>& seq) const;

  const std::vector<std::string>& labels() const { return labels_; }

 private:
  static void RunGruStep(const float* x, std::size_t input_dim, const float* kernel,
                         const float* recurrent_kernel, const float* input_bias,
                         const float* recurrent_bias, std::size_t units, float* h_state,
                         float* tmp_x, float* tmp_r);

  IslConfig cfg_;
  bool loaded_ = false;
  std::uint32_t seq_len_ = 30;
  std::uint32_t feat_dim_ = 147;
  std::uint32_t h1_units_ = 64;
  std::uint32_t h2_units_ = 64;
  std::uint32_t d1_units_ = 128;
  std::uint32_t num_classes_ = 260;

  std::vector<std::string> labels_;
  std::vector<float> gru1_k_, gru1_rk_, gru1_ib_, gru1_rb_;
  std::vector<float> gru2_k_, gru2_rk_, gru2_ib_, gru2_rb_;
  std::vector<float> d1_k_, d1_b_;
  std::vector<float> d2_k_, d2_b_;

  std::deque<std::array<float, kModelFeatureDim>> clip_buffer_;
};

}  // namespace signspeak::isl
