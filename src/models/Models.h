#pragma once
#include <string>
#include <cstdint>
#include <nlohmann/json.hpp>

// A user account.
struct User {
    int64_t id = 0;
    std::string username;
    // password_hash / salt are intentionally omitted from JSON serialization.
};

// A single task belonging to a user.
struct Task {
    int64_t id = 0;
    int64_t user_id = 0;
    std::string title;
    std::string description;
    std::string status;      // "pending" | "in_progress" | "done"
    int priority = 3;        // 1 (low) .. 5 (urgent)
    std::string created_at;  // ISO-8601 UTC
    std::string updated_at;  // ISO-8601 UTC
};

inline nlohmann::json to_json(const Task& t) {
    return nlohmann::json{
        {"id", t.id},
        {"title", t.title},
        {"description", t.description},
        {"status", t.status},
        {"priority", t.priority},
        {"created_at", t.created_at},
        {"updated_at", t.updated_at}
    };
}

inline nlohmann::json to_json(const User& u) {
    return nlohmann::json{
        {"id", u.id},
        {"username", u.username}
    };
}
