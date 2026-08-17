#include "Crypto.h"
#include <openssl/rand.h>
#include <openssl/evp.h>
#include <sstream>
#include <iomanip>
#include <ctime>
#include <vector>
#include <stdexcept>

namespace {

std::string bytesToHex(const unsigned char* data, size_t len) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (size_t i = 0; i < len; ++i) {
        oss << std::setw(2) << static_cast<int>(data[i]);
    }
    return oss.str();
}

std::vector<unsigned char> hexToBytes(const std::string& hex) {
    std::vector<unsigned char> out;
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        out.push_back(static_cast<unsigned char>(std::stoi(hex.substr(i, 2), nullptr, 16)));
    }
    return out;
}

} // namespace

namespace crypto {

std::string generateSalt(size_t numBytes) {
    std::vector<unsigned char> buf(numBytes);
    if (RAND_bytes(buf.data(), static_cast<int>(numBytes)) != 1) {
        throw std::runtime_error("RAND_bytes failed while generating salt");
    }
    return bytesToHex(buf.data(), buf.size());
}

std::string hashPassword(const std::string& password, const std::string& saltHex) {
    const auto salt = hexToBytes(saltHex);
    const int iterations = 200000; // OWASP-recommended ballpark for PBKDF2-HMAC-SHA256
    const int keyLen = 32;
    std::vector<unsigned char> out(keyLen);

    int ok = PKCS5_PBKDF2_HMAC(
        password.c_str(), static_cast<int>(password.size()),
        salt.data(), static_cast<int>(salt.size()),
        iterations, EVP_sha256(),
        keyLen, out.data());

    if (ok != 1) {
        throw std::runtime_error("PBKDF2 hashing failed");
    }
    return bytesToHex(out.data(), out.size());
}

bool constantTimeEquals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
    }
    return diff == 0;
}

std::string generateToken() {
    unsigned char buf[32];
    if (RAND_bytes(buf, sizeof(buf)) != 1) {
        throw std::runtime_error("RAND_bytes failed while generating token");
    }
    return bytesToHex(buf, sizeof(buf));
}

int64_t nowUnix() {
    return static_cast<int64_t>(std::time(nullptr));
}

std::string nowIso8601() {
    std::time_t t = std::time(nullptr);
    std::tm tmUtc{};
    gmtime_r(&t, &tmUtc);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tmUtc);
    return std::string(buf);
}

} // namespace crypto
