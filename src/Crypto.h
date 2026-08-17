#pragma once
#include <string>

// Thin wrapper around OpenSSL primitives used for auth.
// Real production systems should prefer a vetted library like libsodium
// or a maintained bcrypt/argon2 implementation; PBKDF2-HMAC-SHA256 here
// is used because it ships with OpenSSL and needs no extra dependency,
// while still being a legitimate, salted, iterated KDF (not raw SHA256).
namespace crypto {

// Returns a random hex-encoded salt of `numBytes` bytes.
std::string generateSalt(size_t numBytes = 16);

// Derives a hex-encoded PBKDF2-HMAC-SHA256 hash of `password` using `saltHex`.
std::string hashPassword(const std::string& password, const std::string& saltHex);

// Constant-time comparison of two hex strings to avoid timing side channels.
bool constantTimeEquals(const std::string& a, const std::string& b);

// Returns a random hex-encoded bearer token (32 bytes -> 64 hex chars).
std::string generateToken();

// Current Unix timestamp (seconds).
int64_t nowUnix();

// Current time formatted as ISO-8601 UTC, e.g. "2026-08-17T12:34:56Z".
std::string nowIso8601();

} // namespace crypto
