#pragma once
// Result<T>: success value or a protocol-grade Error. No exceptions cross layer boundaries.
#include <string>
#include <utility>
#include <variant>

namespace kc {

struct Error {
  std::string code;
  std::string message;
  int retryAfterMs = 0;
};

struct Unit {};

template <class T>
class Result {
 public:
  Result(T value) : v_(std::move(value)) {}
  Result(Error error) : v_(std::move(error)) {}
  bool ok() const { return v_.index() == 0; }
  explicit operator bool() const { return ok(); }
  T& value() { return std::get<0>(v_); }
  const T& value() const { return std::get<0>(v_); }
  const Error& error() const { return std::get<1>(v_); }

 private:
  std::variant<T, Error> v_;
};

using Status = Result<Unit>;
inline Status okStatus() { return Status(Unit{}); }
inline Error makeError(std::string code, std::string message, int retryAfterMs = 0) {
  return Error{std::move(code), std::move(message), retryAfterMs};
}

}  // namespace kc
