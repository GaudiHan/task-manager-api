#pragma once
#include <sqlite3.h>
#include <string>
#include <mutex>
#include <optional>
#include <vector>
#include "models/Models.h"

// Thin, dependency-free database layer around SQLite.
//
// Design notes:
//  - All access goes through a single mutex. SQLite's default build is
//    thread-safe at the connection level, but serializing writes here keeps
//    the demo simple and avoids "database is locked" errors under load.
//  - All queries use bound parameters (never string concatenation), which
//    is what actually prevents SQL injection.
//  - Statement is a tiny RAII wrapper so we never leak a sqlite3_stmt*.
class Database {
public:
    explicit Database(const std::string& path);
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    // Creates tables if they do not already exist.
    void migrate();

    // ---- Users ----
    // Returns the new user's id, or std::nullopt if the username is taken.
    std::optional<int64_t> createUser(const std::string& username,
                                       const std::string& passwordHash,
                                       const std::string& salt);

    struct UserRecord {
        int64_t id;
        std::string username;
        std::string passwordHash;
        std::string salt;
    };
    std::optional<UserRecord> findUserByUsername(const std::string& username);

    // ---- Tokens ----
    void createToken(const std::string& token, int64_t userId, int64_t expiresAtUnix);
    // Returns the user id for a valid, non-expired token.
    std::optional<int64_t> findUserIdByValidToken(const std::string& token, int64_t nowUnix);
    void deleteToken(const std::string& token);

    // ---- Tasks ----
    Task createTask(int64_t userId, const std::string& title, const std::string& description,
                     const std::string& status, int priority);

    // Lists tasks for a user, optionally filtered by status, with pagination.
    std::vector<Task> listTasks(int64_t userId, const std::optional<std::string>& statusFilter,
                                 int limit, int offset);
    int countTasks(int64_t userId, const std::optional<std::string>& statusFilter);

    std::optional<Task> getTask(int64_t taskId);

    // Returns true if a row was updated.
    bool updateTask(int64_t taskId, const std::optional<std::string>& title,
                     const std::optional<std::string>& description,
                     const std::optional<std::string>& status,
                     const std::optional<int>& priority);

    bool deleteTask(int64_t taskId);

private:
    sqlite3* db_ = nullptr;
    std::mutex mutex_;

    void exec(const std::string& sql);
};
