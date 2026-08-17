#pragma once
#include <string>
#include <optional>
#include "Database.h"

// Result of a validation check: either ok, or a human-readable reason.
struct ValidationResult {
    bool ok;
    std::string error;
    static ValidationResult success() { return {true, ""}; }
    static ValidationResult failure(std::string msg) { return {false, std::move(msg)}; }
};

// Handles registration, login, and token verification.
// Deliberately framework-agnostic: it knows nothing about HTTP.
class AuthService {
public:
    explicit AuthService(Database& db) : db_(db) {}

    ValidationResult validateCredentials(const std::string& username, const std::string& password) const;

    // Returns the new user's id, or an error message on failure
    // (invalid input or username already taken).
    struct RegisterResult {
        bool ok;
        std::string error;
        int64_t userId = 0;
    };
    RegisterResult registerUser(const std::string& username, const std::string& password);

    // Returns a bearer token on success, or an error message on failure.
    struct LoginResult {
        bool ok;
        std::string error;
        std::string token;
    };
    LoginResult login(const std::string& username, const std::string& password);

    // Returns the authenticated user id for a valid bearer token, if any.
    std::optional<int64_t> authenticate(const std::string& bearerToken) const;

    void logout(const std::string& token);

private:
    Database& db_;
    static constexpr int64_t kTokenLifetimeSeconds = 24 * 60 * 60; // 24h
};
