#include "AuthService.h"
#include "Crypto.h"

ValidationResult AuthService::validateCredentials(const std::string& username, const std::string& password) const {
    if (username.empty() || username.size() > 64) {
        return ValidationResult::failure("username must be between 1 and 64 characters");
    }
    for (char c : username) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '.' && c != '-') {
            return ValidationResult::failure("username may only contain letters, digits, '_', '.', '-'");
        }
    }
    if (password.size() < 8 || password.size() > 128) {
        return ValidationResult::failure("password must be between 8 and 128 characters");
    }
    return ValidationResult::success();
}

AuthService::RegisterResult AuthService::registerUser(const std::string& username, const std::string& password) {
    auto validation = validateCredentials(username, password);
    if (!validation.ok) {
        return {false, validation.error, 0};
    }

    std::string salt = crypto::generateSalt();
    std::string hash = crypto::hashPassword(password, salt);

    auto userId = db_.createUser(username, hash, salt);
    if (!userId) {
        return {false, "username already exists", 0};
    }
    return {true, "", *userId};
}

AuthService::LoginResult AuthService::login(const std::string& username, const std::string& password) {
    auto user = db_.findUserByUsername(username);
    if (!user) {
        return {false, "invalid username or password", ""};
    }

    std::string computed = crypto::hashPassword(password, user->salt);
    if (!crypto::constantTimeEquals(computed, user->passwordHash)) {
        return {false, "invalid username or password", ""};
    }

    std::string token = crypto::generateToken();
    int64_t expiresAt = crypto::nowUnix() + kTokenLifetimeSeconds;
    db_.createToken(token, user->id, expiresAt);
    return {true, "", token};
}

std::optional<int64_t> AuthService::authenticate(const std::string& bearerToken) const {
    if (bearerToken.empty()) return std::nullopt;
    return db_.findUserIdByValidToken(bearerToken, crypto::nowUnix());
}

void AuthService::logout(const std::string& token) {
    db_.deleteToken(token);
}
