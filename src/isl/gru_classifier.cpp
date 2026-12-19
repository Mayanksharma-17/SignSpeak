#include "isl/gru_classifier.hpp"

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
  if (x >= 0.0f) {
    return 1.0f / (1.0f + std::exp(-x));
  }
  const float e = std::exp(x);
  return e / (1.0f + e);
}

void ReadFloats(std::ifstream& in, std::vector<float>& dst, std::size_t count) {
  dst.resize(count);
  in.read(reinterpret_cast<char*>(dst.data()), static_cast<std::streamsize>(count * sizeof(float)));
}

}  // namespace

GruClassifier::GruClassifier(const IslConfig& cfg) : cfg_(cfg) {}

Result<void> GruClassifier::Load(const std::string& weights_path, const std::string& labels_path) {
  std::ifstream lf(labels_path);
  if (!lf.is_open()) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Cannot open labels JSON: " + labels_path);
  }
  Json::Value root;
  Json::CharReaderBuilder rb;
  std::string errs;
  if (!Json::parseFromStream(rb, lf, &root, &errs) || !root.isObject()) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Invalid labels JSON: " + errs);
  }

  std::vector<std::pair<int, std::string>> indexed;
  for (const auto& k : root.getMemberNames()) {
    indexed.emplace_back(std::stoi(k), root[k].asString());
  }
  std::sort(indexed.begin(), indexed.end(),
            [](const auto& a, const auto& b) { return a.first < b.first; });
  labels_.clear();
  labels_.reserve(indexed.size());
  for (const auto& kv : indexed) labels_.push_back(kv.second);

  std::ifstream wf(weights_path, std::ios::binary);
  if (!wf.is_open()) {
    return Result<void>::Fail(ErrorCode::kConfigError,
                              "Cannot open GRU weights binary: " + weights_path);
  }

  char magic[4]{};
  std::uint32_t ver = 0;
  wf.read(magic, 4);
  wf.read(reinterpret_cast<char*>(&ver), sizeof(ver));
  wf.read(reinterpret_cast<char*>(&seq_len_), sizeof(seq_len_));
  wf.read(reinterpret_cast<char*>(&feat_dim_), sizeof(feat_dim_));
  wf.read(reinterpret_cast<char*>(&h1_units_), sizeof(h1_units_));
  wf.read(reinterpret_cast<char*>(&h2_units_), sizeof(h2_units_));
  wf.read(reinterpret_cast<char*>(&d1_units_), sizeof(d1_units_));
  wf.read(reinterpret_cast<char*>(&num_classes_), sizeof(num_classes_));

  if (!wf || std::memcmp(magic, "SSW1", 4) != 0 || ver != 1 ||
      feat_dim_ != kModelFeatureDim || num_classes_ != labels_.size()) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Invalid GRU weights header or label count.");
  }

  ReadFloats(wf, gru1_k_, static_cast<std::size_t>(feat_dim_) * 3 * h1_units_);
  ReadFloats(wf, gru1_rk_, static_cast<std::size_t>(h1_units_) * 3 * h1_units_);
  ReadFloats(wf, gru1_ib_, 3 * h1_units_);
  ReadFloats(wf, gru1_rb_, 3 * h1_units_);

  ReadFloats(wf, gru2_k_, static_cast<std::size_t>(h1_units_) * 3 * h2_units_);
  ReadFloats(wf, gru2_rk_, static_cast<std::size_t>(h2_units_) * 3 * h2_units_);
  ReadFloats(wf, gru2_ib_, 3 * h2_units_);
  ReadFloats(wf, gru2_rb_, 3 * h2_units_);

  ReadFloats(wf, d1_k_, static_cast<std::size_t>(h2_units_) * d1_units_);
  ReadFloats(wf, d1_b_, d1_units_);

  ReadFloats(wf, d2_k_, static_cast<std::size_t>(d1_units_) * num_classes_);
  ReadFloats(wf, d2_b_, num_classes_);

  if (!wf) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Truncated GRU weights file.");
  }

  loaded_ = true;
  return Result<void>::Ok();
}

void GruClassifier::ResetClip() { clip_buffer_.clear(); }

void GruClassifier::RunGruStep(const float* x, std::size_t input_dim, const float* kernel,
                               const float* recurrent_kernel, const float* input_bias,
                               const float* recurrent_bias, std::size_t units, float* h_state,
                               float* tmp_x, float* tmp_r) {
  const std::size_t gates_dim = 3 * units;
  for (std::size_t j = 0; j < gates_dim; ++j) {
    tmp_x[j] = input_bias[j];
    tmp_r[j] = recurrent_bias[j];
  }

  for (std::size_t i = 0; i < input_dim; ++i) {
    const float xi = x[i];
    if (xi == 0.0f) continue;  // Sparse skip for zero-padded missing landmarks!
    const float* row = kernel + i * gates_dim;
    for (std::size_t j = 0; j < gates_dim; ++j) tmp_x[j] += xi * row[j];
  }

  for (std::size_t i = 0; i < units; ++i) {
    const float hi = h_state[i];
    if (hi == 0.0f) continue;
    const float* row = recurrent_kernel + i * gates_dim;
    for (std::size_t j = 0; j < gates_dim; ++j) tmp_r[j] += hi * row[j];
  }

  // Keras GRU (reset_after=True): gate order [z, r, h].
  for (std::size_t j = 0; j < units; ++j) {
    const float z = Sigmoid(tmp_x[j] + tmp_r[j]);
    const float r = Sigmoid(tmp_x[units + j] + tmp_r[units + j]);
    const float hh = std::tanh(tmp_x[2 * units + j] + r * tmp_r[2 * units + j]);
    h_state[j] = z * h_state[j] + (1.0f - z) * hh;
  }
}

ModelPrediction GruClassifier::PredictSequence(
    const std::vector<std::array<float, kModelFeatureDim>>& seq) const {
  ModelPrediction out;
  if (!loaded_ || seq.empty()) return out;

  const auto t0 = std::chrono::steady_clock::now();
  const std::size_t M = seq.size();
  const std::size_t T = seq_len_;

  std::vector<float> h1(h1_units_, 0.0f);
  std::vector<float> h2(h2_units_, 0.0f);
  std::vector<float> tmp_x1(3 * h1_units_), tmp_r1(3 * h1_units_);
  std::vector<float> tmp_x2(3 * h2_units_), tmp_r2(3 * h2_units_);

  // Resample M active frames -> T=30 using nearest-index sampling per feature_spec.json.
  for (std::size_t t = 0; t < T; ++t) {
    const std::size_t src_idx = (M == 1 || T == 1) ? 0 : (t * (M - 1) + (T - 1) / 2) / (T - 1);
    RunGruStep(seq[src_idx].data(), feat_dim_, gru1_k_.data(), gru1_rk_.data(), gru1_ib_.data(),
               gru1_rb_.data(), h1_units_, h1.data(), tmp_x1.data(), tmp_r1.data());
    RunGruStep(h1.data(), h1_units_, gru2_k_.data(), gru2_rk_.data(), gru2_ib_.data(),
               gru2_rb_.data(), h2_units_, h2.data(), tmp_x2.data(), tmp_r2.data());
  }

  // Dense(64 -> 128, ReLU)
  std::vector<float> d1(d1_units_, 0.0f);
  for (std::size_t j = 0; j < d1_units_; ++j) d1[j] = d1_b_[j];
  for (std::size_t i = 0; i < h2_units_; ++i) {
    const float hi = h2[i];
    const float* row = d1_k_.data() + i * d1_units_;
    for (std::size_t j = 0; j < d1_units_; ++j) d1[j] += hi * row[j];
  }
  for (float& v : d1) v = std::max(0.0f, v);

  // Dense(128 -> 260, Softmax)
  std::vector<float> logits(num_classes_, 0.0f);
  for (std::size_t c = 0; c < num_classes_; ++c) logits[c] = d2_b_[c];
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
  std::partial_sort(idx.begin(), idx.begin() + 3, idx.end(),
                    [&](std::size_t a, std::size_t b) { return logits[a] > logits[b]; });

  const auto t1 = std::chrono::steady_clock::now();
  out.ready = true;
  out.frames_buffered = M;
  out.inference_ms = std::chrono::duration<float, std::milli>(t1 - t0).count();
  out.top_label = labels_[idx[0]];
  out.top_confidence = logits[idx[0]];
  for (std::size_t k = 0; k < 3 && k < idx.size(); ++k) {
    out.top_k.push_back(ModelCandidate{labels_[idx[k]], logits[idx[k]]});
  }
  return out;
}

ModelPrediction GruClassifier::PushAndPredict(const std::array<float, kModelFeatureDim>& features) {
  if (clip_buffer_.size() >= cfg_.max_clip_frames) clip_buffer_.pop_front();
  clip_buffer_.push_back(features);

  ModelPrediction res;
  res.frames_buffered = clip_buffer_.size();
  if (!loaded_ || clip_buffer_.size() < cfg_.min_clip_frames) {
    res.ready = false;
    return res;
  }

  std::vector<std::array<float, kModelFeatureDim>> seq(clip_buffer_.begin(), clip_buffer_.end());
  res = PredictSequence(seq);
  return res;
}

}  // namespace signspeak::isl
