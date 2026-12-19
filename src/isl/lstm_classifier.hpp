#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "config/app_config.hpp"
#include "core/result.hpp"
#include "isl/isl_types.hpp"

namespace signspeak::isl {

/// Pure C++20 runtime for the 35-class ISL Bidirectional-LSTM + LSTM classifier
/// ([42, 3] -> BiLSTM(128) -> LSTM(64) -> Dense(128, ReLU) -> Dense(35, Softmax)).
class LstmClassifier {
 public:
  explicit LstmClassifier(const IslConfig& cfg);

  Result<void> Load(const std::string& weights_path, const std::string& labels_path);
  bool is_loaded() const { return loaded_; }

  /// Runs immediate single-frame (42 x 3) classification and returns Top-3 probabilities.
  ModelPrediction PredictFrame(const std::array<float, kModelFeatureDim>& frame_42x3) const;

  const std::vector<std::string>& labels() const { return labels_; }

 private:
  static void RunLstmStep(const float* x, std::size_t input_dim, const float* kernel,
                          const float* recurrent_kernel, const float* bias, std::size_t units,
                          float* h_state, float* c_state, float* gates);

  IslConfig cfg_;
  bool loaded_ = false;
  std::uint32_t seq_len_ = 42;
  std::uint32_t feat_dim_ = 3;
  std::uint32_t bi_units_ = 128;
  std::uint32_t lstm2_units_ = 64;
  std::uint32_t d1_units_ = 128;
  std::uint32_t num_classes_ = 35;

  std::vector<std::string> labels_;
  std::vector<float> fwd_k_, fwd_rk_, fwd_b_;
  std::vector<float> bwd_k_, bwd_rk_, bwd_b_;
  std::vector<float> l2_k_, l2_rk_, l2_b_;
  std::vector<float> d1_k_, d1_b_;
  std::vector<float> d2_k_, d2_b_;
};

}  // namespace signspeak::isl
