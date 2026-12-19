#include "security/crypto_utils.hpp"

#include <sodium.h>

#include <chrono>
#include <vector>

namespace signspeak::security {
namespace {

std::string BytesToHex(const unsigned char* data, std::size_t len) {
  std::string hex(len * 2 + 1, '\0');
  sodium_bin2hex(hex.data(), hex.size(), data, len);
  hex.resize(len * 2);
  return hex;
}

}  // namespace

Result<void> InitCrypto() {
  if (sodium_init() < 0) {
    return Result<void>::Fail(ErrorCode::kCryptoError, "Failed to initialize libsodium.");
  }
  return Result<void>::Ok();
}

Result<std::string> HashPassword(const std::string& password, const SecurityConfig& cfg) {
  std::string out(crypto_pwhash_STRBYTES, '\0');
  const std::size_t memlimit_bytes = cfg.argon2_memlimit_kib * 1024ULL;
  const int rc = crypto_pwhash_str(out.data(), password.c_str(), password.size(),
                                   static_cast<unsigned long long>(cfg.argon2_opslimit),
                                   memlimit_bytes);
  if (rc != 0) {
    return Result<std::string>::Fail(ErrorCode::kCryptoError,
                                     "Argon2id hashing failed (insufficient memory?).");
  }
  // Trim trailing NUL padding left by crypto_pwhash_str.
  out.resize(std::char_traits<char>::length(out.c_str()));
  return Result<std::string>::Ok(std::move(out));
}

bool VerifyPassword(const std::string& encoded_hash, const std::string& password) {
  if (encoded_hash.empty()) return false;
  return crypto_pwhash_str_verify(encoded_hash.c_str(), password.c_str(), password.size()) == 0;
}

std::string GenerateSessionToken(std::size_t num_bytes) {
  std::vector<unsigned char> buf(num_bytes);
  randombytes_buf(buf.data(), buf.size());
  std::string token = BytesToHex(buf.data(), buf.size());
  sodium_memzero(buf.data(), buf.size());
  return token;
}

std::string Sha256Hex(const std::string& input) {
  unsigned char hash[crypto_hash_sha256_BYTES];
  crypto_hash_sha256(hash, reinterpret_cast<const unsigned char*>(input.data()), input.size());
  std::string out = BytesToHex(hash, sizeof(hash));
  sodium_memzero(hash, sizeof(hash));
  return out;
}

void SecureClear(std::string& secret) {
  if (!secret.empty()) {
    sodium_memzero(secret.data(), secret.size());
    secret.clear();
  }
}

int64_t NowEpochSeconds() {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::seconds>(now).count();
}

}  // namespace signspeak::security
