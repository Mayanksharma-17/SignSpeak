#include "isl/lstm_classifier.hpp"

#include <json/json.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <numeric>

namespace signspeak::isl {
namespace {

float Sigmoid(float x) {
  if (x >= 0.0f) return 1.0f / (1.0f + std::exp(-x));
  const float e = std::exp(x);
  return e / (1.0f + e);
}

void ReadFloats(std::ifstream& in, std::vector<float>& dst, std::size_t count) {
  dst.resize(count);
  in.read(reinterpret_cast<char*>(dst.data()), static_cast<std::streamsize>(count * sizeof(float)));
}

}  // namespace

LstmClassifier::LstmClassifier(const IslConfig& cfg) : cfg_(cfg) {}

Result<void> LstmClassifier::Load(const std::string& weights_path, const std::string& labels_path) {
  std::ifstream lf(labels_path);
  if (!lf.is_open()) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Cannot open labels JSON: " + labels_path);
  }
  Json::Value root;
  Json::CharReaderBuilder rb;
  std::string errs;
  if (!Json::parseFromStream(rb, lf, &root, &errs)) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Invalid labels JSON: " + errs);
  }

  labels_.clear();
  if (root.isArray()) {
    labels_.reserve(root.size());
    for (const auto& item : root) labels_.push_back(item.asString());
  } else if (root.isObject()) {
    std::vector<std::pair<int, std::string>> indexed;
    for (const auto& k : root.getMemberNames()) {
      indexed.emplace_back(std::stoi(k), root[k].asString());
    }
    std::sort(indexed.begin(), indexed.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& kv : indexed) labels_.push_back(kv.second);
  } else {
    return Result<void>::Fail(ErrorCode::kConfigError, "Labels JSON must be array or object.");
  }

  std::ifstream wf(weights_path, std::ios::binary);
  if (!wf.is_open()) {
    return Result<void>::Fail(ErrorCode::kConfigError,
                              "Cannot open LSTM weights binary: " + weights_path);
  }

  char magic[4]{};
  wf.read(magic, 4);
  wf.read(reinterpret_cast<char*>(&seq_len_), sizeof(seq_len_));
  wf.read(reinterpret_cast<char*>(&feat_dim_), sizeof(feat_dim_));
  wf.read(reinterpret_cast<char*>(&bi_units_), sizeof(bi_units_));
  wf.read(reinterpret_cast<char*>(&lstm2_units_), sizeof(lstm2_units_));
  wf.read(reinterpret_cast<char*>(&d1_units_), sizeof(d1_units_));
  wf.read(reinterpret_cast<char*>(&num_classes_), sizeof(num_classes_));

  if (!wf || std::memcmp(magic, "SSL1", 4) != 0 ||
      seq_len_ != kModelNumLandmarks || feat_dim_ != kModelCoordsPerPoint ||
      num_classes_ != labels_.size()) {
    return Result<void>::Fail(ErrorCode::kConfigError,
                              "Invalid LSTM weights header or label count.");
  }

  const std::size_t bi_gates = 4 * bi_units_;
  ReadFloats(wf, fwd_k_, static_cast<std::size_t>(feat_dim_) * bi_gates);
  ReadFloats(wf, fwd_rk_, static_cast<std::size_t>(bi_units_) * bi_gates);
  ReadFloats(wf, fwd_b_, bi_gates);

  ReadFloats(wf, bwd_k_, static_cast<std::size_t>(feat_dim_) * bi_gates);
  ReadFloats(wf, bwd_rk_, static_cast<std::size_t>(bi_units_) * bi_gates);
  ReadFloats(wf, bwd_b_, bi_gates);

  const std::size_t l2_in = 2 * bi_units_;
  const std::size_t l2_gates = 4 * lstm2_units_;
  ReadFloats(wf, l2_k_, l2_in * l2_gates);
  ReadFloats(wf, l2_rk_, static_cast<std::size_t>(lstm2_units_) * l2_gates);
  ReadFloats(wf, l2_b_, l2_gates);

  ReadFloats(wf, d1_k_, static_cast<std::size_t>(lstm2_units_) * d1_units_);
  ReadFloats(wf, d1_b_, d1_units_);

  ReadFloats(wf, d2_k_, static_cast<std::size_t>(d1_units_) * num_classes_);
  ReadFloats(wf, d2_b_, num_classes_);

  if (!wf) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Truncated LSTM weights file.");
  }

  loaded_ = true;
  return Result<void>::Ok();
}

void LstmClassifier::RunLstmStep(const float* x, std::size_t input_dim, const float* kernel,
                                 const float* recurrent_kernel, const float* bias,
                                 std::size_t units, float* h_state, float* c_state, float* gates) {
  const std::size_t gates_dim = 4 * units;
  std::memcpy(gates, bias, gates_dim * sizeof(float));

  for (std::size_t i = 0; i < input_dim; ++i) {
    const float xi = x[i];
    if (xi == 0.0f) continue;
    const float* row = kernel + i * gates_dim;
    for (std::size_t j = 0; j < gates_dim; ++j) gates[j] += xi * row[j];
  }

  for (std::size_t i = 0; i < units; ++i) {
    const float hi = h_state[i];
    if (hi == 0.0f) continue;
    const float* row = recurrent_kernel + i * gates_dim;
    for (std::size_t j = 0; j < gates_dim; ++j) gates[j] += hi * row[j];
  }

  // Keras LSTM gate ordering: [i, f, c, o].
  for (std::size_t j = 0; j < units; ++j) {
    const float ig = Sigmoid(gates[j]);
    const float fg = Sigmoid(gates[units + j]);
    const float cg = std::tanh(gates[2 * units + j]);
    const float og = Sigmoid(gates[3 * units + j]);
    c_state[j] = fg * c_state[j] + ig * cg;
    h_state[j] = og * std::tanh(c_state[j]);
  }
}

ModelPrediction LstmClassifier::PredictFrame(
    const std::array<float, kModelFeatureDim>& frame_42x3) const {
  ModelPrediction out;
  if (!loaded_) return out;

  const auto t0 = std::chrono::steady_clock::now();
  const std::size_t T = seq_len_;
  const std::size_t bi_dim = 2 * bi_units_;

  std::vector<float> bi_seq(T * bi_dim, 0.0f);
  std::vector<float> h_fwd(bi_units_, 0.0f), c_fwd(bi_units_, 0.0f);
  std::vector<float> h_bwd(bi_units_, 0.0f), c_bwd(bi_units_, 0.0f);
  std::vector<float> gates_bi(4 * bi_units_);

  // Forward pass over timesteps 0..41
  for (std::size_t t = 0; t < T; ++t) {
    RunLstmStep(&frame_42x3[t * feat_dim_], feat_dim_, fwd_k_.data(), fwd_rk_.data(), fwd_b_.data(),
                bi_units_, h_fwd.data(), c_fwd.data(), gates_bi.data());
    std::memcpy(&bi_seq[t * bi_dim], h_fwd.data(), bi_units_ * sizeof(float));
  }

  // Backward pass over timesteps 41..0 (aligned back onto index t for concat merge_mode)
  for (std::size_t step = 0; step < T; ++step) {
    const std::size_t t = T - 1 - step;
    RunLstmStep(&frame_42x3[t * feat_dim_], feat_dim_, bwd_k_.data(), bwd_rk_.data(), bwd_b_.data(),
                bi_units_, h_bwd.data(), c_bwd.data(), gates_bi.data());
    std::memcpy(&bi_seq[t * bi_dim + bi_units_], h_bwd.data(), bi_units_ * sizeof(float));
  }

  // Second LSTM layer -> final timestep hidden state [lstm2_units_]
  std::vector<float> h2(lstm2_units_, 0.0f), c2(lstm2_units_, 0.0f);
  std::vector<float> gates_l2(4 * lstm2_units_);
  for (std::size_t t = 0; t < T; ++t) {
    RunLstmStep(&bi_seq[t * bi_dim], bi_dim, l2_k_.data(), l2_rk_.data(), l2_b_.data(),
                lstm2_units_, h2.data(), c2.data(), gates_l2.data());
  }

  // Dense(64 -> 128, ReLU)
  std::vector<float> d1(d1_units_, 0.0f);
  std::memcpy(d1.data(), d1_b_.data(), d1_units_ * sizeof(float));
  for (std::size_t i = 0; i < lstm2_units_; ++i) {
    const float hi = h2[i];
    if (hi == 0.0f) continue;
    const float* row = d1_k_.data() + i * d1_units_;
    for (std::size_t j = 0; j < d1_units_; ++j) d1[j] += hi * row[j];
  }
  for (float& v : d1) v = std::max(0.0f, v);

  // Dense(128 -> 35, Softmax)
  std::vector<float> logits(num_classes_, 0.0f);
  std::memcpy(logits.data(), d2_b_.data(), num_classes_ * sizeof(float));
  for (std::size_t i = 0; i < d1_units_; ++i) {
    const float ai = d1[i];
    if (ai == 0.0f) continue;
    const float* row = d2_k_.data() + i * num_classes_;
    for (std::size_t c = 0; c < num_classes_; ++c) logits[c] += ai * row[c];
  }

  const float max_logit = *std::max_element(logits.begin(), logits.end());
  float sum_exp = 0.0f;
  for (float& v : logits) {
    v = std::exp(v - max_logit);
    sum_exp += v;
  }
  for (float& v : logits) v /= sum_exp;

  std::vector<std::size_t> idx(num_classes_);
  std::iota(idx.begin(), idx.end(), 0);
  const std::size_t top_n = std::min<std::size_t>(3, num_classes_);
  std::partial_sort(idx.begin(), idx.begin() + static_cast<std::ptrdiff_t>(top_n), idx.end(),
                    [&](std::size_t a, std::size_t b) { return logits[a] > logits[b]; });

  const auto t1 = std::chrono::steady_clock::now();
  out.ready = true;
  out.frames_buffered = 1;
  out.inference_ms = std::chrono::duration<float, std::milli>(t1 - t0).count();
  out.top_label = labels_[idx[0]];
  out.top_confidence = logits[idx[0]];
  for (std::size_t k = 0; k < top_n; ++k) {
    out.top_k.push_back(ModelCandidate{labels_[idx[k]], logits[idx[k]]});
  }
  return out;
}

}  // namespace signspeak::isl
