#include <catch2/catch_test_macros.hpp>
#include "Crypto.h"
#include "AuthService.h"
#include "TaskService.h"
#include "Database.h"

TEST_CASE("Crypto: same password + salt hashes deterministically", "[crypto]") {
    std::string salt = crypto::generateSalt();
    std::string h1 = crypto::hashPassword("correct horse battery staple", salt);
    std::string h2 = crypto::hashPassword("correct horse battery staple", salt);
    CHECK(h1 == h2);
}

TEST_CASE("Crypto: different passwords hash differently", "[crypto]") {
    std::string salt = crypto::generateSalt();
    std::string h1 = crypto::hashPassword("password_one", salt);
    std::string h2 = crypto::hashPassword("password_two", salt);
    CHECK(h1 != h2);
}

TEST_CASE("Crypto: salts and tokens are random", "[crypto]") {
    CHECK(crypto::generateSalt() != crypto::generateSalt());
    CHECK(crypto::generateToken() != crypto::generateToken());
}

TEST_CASE("AuthService: rejects weak credentials", "[auth]") {
    Database db(":memory:");
    db.migrate();
    AuthService auth(db);

    auto shortPassword = auth.registerUser("alice", "short");
    CHECK_FALSE(shortPassword.ok);

    auto badUsername = auth.registerUser("alice smith!", "longenoughpassword");
    CHECK_FALSE(badUsername.ok);

    auto ok = auth.registerUser("alice", "longenoughpassword");
    CHECK(ok.ok);
}

TEST_CASE("AuthService: login succeeds only with correct password", "[auth]") {
    Database db(":memory:");
    db.migrate();
    AuthService auth(db);

    auto reg = auth.registerUser("bob", "correcthorsebattery");
    REQUIRE(reg.ok);

    auto goodLogin = auth.login("bob", "correcthorsebattery");
    CHECK(goodLogin.ok);
    CHECK_FALSE(goodLogin.token.empty());

    auto badLogin = auth.login("bob", "wrongpassword");
    CHECK_FALSE(badLogin.ok);

    auto noSuchUser = auth.login("nobody", "correcthorsebattery");
    CHECK_FALSE(noSuchUser.ok);
}

TEST_CASE("AuthService: authenticate resolves a valid token to the user", "[auth]") {
    Database db(":memory:");
    db.migrate();
    AuthService auth(db);
    auto reg = auth.registerUser("carol", "correcthorsebattery");
    auto login = auth.login("carol", "correcthorsebattery");
    REQUIRE(login.ok);

    auto userId = auth.authenticate(login.token);
    REQUIRE(userId.has_value());
    CHECK(*userId == reg.userId);

    CHECK_FALSE(auth.authenticate("not-a-real-token").has_value());
    CHECK_FALSE(auth.authenticate("").has_value());
}

TEST_CASE("TaskService: validates title, status, and priority", "[tasks][validation]") {
    Database db(":memory:");
    db.migrate();
    TaskService tasks(db);
    auto userId = db.createUser("dave", "h", "s");

    auto emptyTitle = tasks.createTask(*userId, "", "", "pending", 3);
    CHECK(emptyTitle.status == ServiceStatus::ValidationError);

    auto badStatus = tasks.createTask(*userId, "Valid title", "", "not_a_status", 3);
    CHECK(badStatus.status == ServiceStatus::ValidationError);

    auto badPriority = tasks.createTask(*userId, "Valid title", "", "pending", 99);
    CHECK(badPriority.status == ServiceStatus::ValidationError);

    auto ok = tasks.createTask(*userId, "Valid title", "", "pending", 3);
    CHECK(ok.status == ServiceStatus::Ok);
}

TEST_CASE("TaskService: a user cannot access another user's task", "[tasks][authorization]") {
    Database db(":memory:");
    db.migrate();
    TaskService tasks(db);
    auto userA = db.createUser("alice", "h", "s");
    auto userB = db.createUser("eve", "h", "s");

    auto created = tasks.createTask(*userA, "Alice's task", "", "pending", 3);
    REQUIRE(created.status == ServiceStatus::Ok);

    auto stolen = tasks.getTaskForUser(*userB, created.value.id);
    CHECK(stolen.status == ServiceStatus::NotFound);

    auto owned = tasks.getTaskForUser(*userA, created.value.id);
    CHECK(owned.status == ServiceStatus::Ok);
}
