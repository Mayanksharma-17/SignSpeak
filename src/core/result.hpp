#pragma once

#include <optional>
#include <string>
#include <utility>

namespace signspeak {

/// Compact error codes shared across backend modules and future JNI bridges.
enum class ErrorCode {
  kOk = 0,
  kConfigError,
  kStorageError,
  kValidationError,
  kUnauthorized,
  kLockedOut,
  kConflict,
  kNotFound,
  kCryptoError,
};

struct Error {
  ErrorCode code = ErrorCode::kOk;
  std::string message;
};

/// No-throw value-or-error return type safe to cross C ABI / Android JNI.
template <typename T>
class Result {
 public:
  static Result Ok(T value) {
    Result r;
    r.value_ = std::move(value);
    return r;
  }

  static Result Fail(ErrorCode code, std::string message) {
    Result r;
    r.error_ = Error{code, std::move(message)};
    return r;
  }

  bool ok() const { return value_.has_value(); }
  explicit operator bool() const { return ok(); }
  const T& value() const { return *value_; }
  T& value() { return *value_; }
  const Error& error() const { return error_; }

 private:
  std::optional<T> value_;
  Error error_;
};

/// Specialization for operations that return no payload on success.
template <>
class Result<void> {
 public:
  static Result Ok() { return Result{true, {}}; }
  static Result Fail(ErrorCode code, std::string message) {
    return Result{false, Error{code, std::move(message)}};
  }

  bool ok() const { return ok_; }
  explicit operator bool() const { return ok_; }
  const Error& error() const { return error_; }

 private:
  Result(bool ok, Error err) : ok_(ok), error_(std::move(err)) {}
  bool ok_ = false;
  Error error_;
};

}  // namespace signspeak
