#include <catch2/catch_test_macros.hpp>
#include "Database.h"
#include <cstdio>

namespace {
// Database is non-copyable/non-movable (it owns a raw sqlite3*), so tests
// construct one directly rather than returning it from a factory function.
}

TEST_CASE("Users: create and lookup", "[database]") {
    Database db(":memory:");
    db.migrate();

    auto id = db.createUser("alice", "hash123", "salt123");
    REQUIRE(id.has_value());
    REQUIRE(*id > 0);

    auto found = db.findUserByUsername("alice");
    REQUIRE(found.has_value());
    CHECK(found->username == "alice");
    CHECK(found->passwordHash == "hash123");

    auto notFound = db.findUserByUsername("bob");
    CHECK_FALSE(notFound.has_value());
}

TEST_CASE("Users: duplicate username is rejected", "[database]") {
    Database db(":memory:");
    db.migrate();
    auto first = db.createUser("alice", "h1", "s1");
    auto second = db.createUser("alice", "h2", "s2");
    REQUIRE(first.has_value());
    CHECK_FALSE(second.has_value());
}

TEST_CASE("Tokens: create and validate", "[database]") {
    Database db(":memory:");
    db.migrate();
    auto userId = db.createUser("alice", "h", "s");
    REQUIRE(userId.has_value());

    db.createToken("tok123", *userId, 9999999999); // far future
    auto foundUser = db.findUserIdByValidToken("tok123", 1000);
    REQUIRE(foundUser.has_value());
    CHECK(*foundUser == *userId);

    // Expired token (expires_at in the past relative to "now")
    db.createToken("expired_tok", *userId, 100);
    auto expiredLookup = db.findUserIdByValidToken("expired_tok", 200);
    CHECK_FALSE(expiredLookup.has_value());
}

TEST_CASE("Tokens: delete removes access", "[database]") {
    Database db(":memory:");
    db.migrate();
    auto userId = db.createUser("alice", "h", "s");
    db.createToken("tok123", *userId, 9999999999);
    db.deleteToken("tok123");
    auto found = db.findUserIdByValidToken("tok123", 1000);
    CHECK_FALSE(found.has_value());
}

TEST_CASE("Tasks: create and get", "[database]") {
    Database db(":memory:");
    db.migrate();
    auto userId = db.createUser("alice", "h", "s");

    Task t = db.createTask(*userId, "Write tests", "cover the API", "pending", 4);
    CHECK(t.id > 0);
    CHECK(t.title == "Write tests");
    CHECK(t.status == "pending");
    CHECK(t.priority == 4);
    CHECK_FALSE(t.created_at.empty());

    auto fetched = db.getTask(t.id);
    REQUIRE(fetched.has_value());
    CHECK(fetched->title == "Write tests");
}

TEST_CASE("Tasks: list filters by status and paginates", "[database]") {
    Database db(":memory:");
    db.migrate();
    auto userId = db.createUser("alice", "h", "s");

    db.createTask(*userId, "Task 1", "", "pending", 1);
    db.createTask(*userId, "Task 2", "", "done", 2);
    db.createTask(*userId, "Task 3", "", "pending", 3);

    auto allTasks = db.listTasks(*userId, std::nullopt, 10, 0);
    CHECK(allTasks.size() == 3);

    auto pendingOnly = db.listTasks(*userId, std::string("pending"), 10, 0);
    CHECK(pendingOnly.size() == 2);

    auto firstPage = db.listTasks(*userId, std::nullopt, 2, 0);
    CHECK(firstPage.size() == 2);
    auto secondPage = db.listTasks(*userId, std::nullopt, 2, 2);
    CHECK(secondPage.size() == 1);

    CHECK(db.countTasks(*userId, std::nullopt) == 3);
    CHECK(db.countTasks(*userId, std::string("done")) == 1);
}

TEST_CASE("Tasks: update mutates only provided fields", "[database]") {
    Database db(":memory:");
    db.migrate();
    auto userId = db.createUser("alice", "h", "s");
    Task t = db.createTask(*userId, "Original", "desc", "pending", 2);

    bool updated = db.updateTask(t.id, std::string("New title"), std::nullopt, std::nullopt, std::nullopt);
    CHECK(updated);

    auto fetched = db.getTask(t.id);
    REQUIRE(fetched.has_value());
    CHECK(fetched->title == "New title");
    CHECK(fetched->description == "desc");   // unchanged
    CHECK(fetched->priority == 2);           // unchanged
}

TEST_CASE("Tasks: delete removes the row", "[database]") {
    Database db(":memory:");
    db.migrate();
    auto userId = db.createUser("alice", "h", "s");
    Task t = db.createTask(*userId, "Temp", "", "pending", 1);

    CHECK(db.deleteTask(t.id));
    CHECK_FALSE(db.getTask(t.id).has_value());
    CHECK_FALSE(db.deleteTask(t.id)); // second delete is a no-op, returns false
}
