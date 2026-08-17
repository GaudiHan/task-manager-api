#include <catch2/catch_test_macros.hpp>
#include <httplib.h>
#include <nlohmann/json.hpp>
#include <thread>
#include <chrono>
#include "Database.h"
#include "AuthService.h"
#include "TaskService.h"
#include "Server.h"

using nlohmann::json;

namespace {

// Spins up the *real* server (real routes, real SQLite db, real auth) on an
// OS-assigned local port, and tears it down when the fixture goes out of
// scope. Each test gets an isolated in-memory database.
class TestServerFixture {
public:
    TestServerFixture()
        : db_(":memory:"), auth_(db_), tasks_(db_), server_(db_, auth_, tasks_) {
        db_.migrate();
        port_ = server_.raw().bind_to_any_port("127.0.0.1");
        thread_ = std::thread([this] { server_.raw().listen_after_bind(); });
        // Give the listener a moment to actually start accepting connections.
        for (int i = 0; i < 50 && !server_.raw().is_running(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    ~TestServerFixture() {
        server_.raw().stop();
        if (thread_.joinable()) thread_.join();
    }

    httplib::Client client() {
        httplib::Client cli("127.0.0.1", port_);
        cli.set_connection_timeout(2, 0);
        return cli;
    }

private:
    Database db_;
    AuthService auth_;
    TaskService tasks_;
    Server server_;
    int port_;
    std::thread thread_;
};

// Registers + logs in a fresh user, returns the bearer token.
std::string registerAndLogin(httplib::Client& cli, const std::string& username) {
    json regBody = {{"username", username}, {"password", "correcthorsebattery"}};
    cli.Post("/api/auth/register", regBody.dump(), "application/json");

    json loginBody = {{"username", username}, {"password", "correcthorsebattery"}};
    auto res = cli.Post("/api/auth/login", loginBody.dump(), "application/json");
    return json::parse(res->body)["token"];
}

} // namespace

TEST_CASE("Health check responds 200", "[api][integration]") {
    TestServerFixture fixture;
    auto cli = fixture.client();
    auto res = cli.Get("/api/health");
    REQUIRE(res);
    CHECK(res->status == 200);
    CHECK(json::parse(res->body)["status"] == "ok");
}

TEST_CASE("Register then login returns a usable token", "[api][integration][auth]") {
    TestServerFixture fixture;
    auto cli = fixture.client();

    json regBody = {{"username", "alice"}, {"password", "correcthorsebattery"}};
    auto regRes = cli.Post("/api/auth/register", regBody.dump(), "application/json");
    REQUIRE(regRes);
    CHECK(regRes->status == 201);

    auto dupRes = cli.Post("/api/auth/register", regBody.dump(), "application/json");
    CHECK(dupRes->status == 409);

    json loginBody = {{"username", "alice"}, {"password", "correcthorsebattery"}};
    auto loginRes = cli.Post("/api/auth/login", loginBody.dump(), "application/json");
    REQUIRE(loginRes);
    CHECK(loginRes->status == 200);
    std::string token = json::parse(loginRes->body)["token"];
    CHECK_FALSE(token.empty());

    json badLoginBody = {{"username", "alice"}, {"password", "wrongpassword"}};
    auto badLoginRes = cli.Post("/api/auth/login", badLoginBody.dump(), "application/json");
    CHECK(badLoginRes->status == 401);
}

TEST_CASE("Task endpoints require authentication", "[api][integration][auth]") {
    TestServerFixture fixture;
    auto cli = fixture.client();

    auto res = cli.Get("/api/tasks");
    REQUIRE(res);
    CHECK(res->status == 401);

    json body = {{"title", "Should fail"}};
    auto postRes = cli.Post("/api/tasks", body.dump(), "application/json");
    CHECK(postRes->status == 401);
}

TEST_CASE("Full task CRUD lifecycle over real HTTP", "[api][integration][crud]") {
    TestServerFixture fixture;
    auto cli = fixture.client();
    std::string token = registerAndLogin(cli, "carol");
    httplib::Headers authHeader = {{"Authorization", "Bearer " + token}};

    // CREATE
    json createBody = {{"title", "Write CRUD tests"}, {"description", "for the resume"}, {"priority", 4}};
    auto createRes = cli.Post("/api/tasks", authHeader, createBody.dump(), "application/json");
    REQUIRE(createRes);
    CHECK(createRes->status == 201);
    json created = json::parse(createRes->body);
    CHECK(created["title"] == "Write CRUD tests");
    CHECK(created["status"] == "pending");
    int64_t taskId = created["id"];

    // READ (single)
    auto getRes = cli.Get(("/api/tasks/" + std::to_string(taskId)).c_str(), authHeader);
    REQUIRE(getRes);
    CHECK(getRes->status == 200);
    CHECK(json::parse(getRes->body)["priority"] == 4);

    // READ (list)
    auto listRes = cli.Get("/api/tasks", authHeader);
    REQUIRE(listRes);
    CHECK(listRes->status == 200);
    json list = json::parse(listRes->body);
    CHECK(list["total"] == 1);
    CHECK(list["items"].size() == 1);

    // UPDATE
    json updateBody = {{"status", "in_progress"}};
    auto updateRes = cli.Put(("/api/tasks/" + std::to_string(taskId)).c_str(), authHeader, updateBody.dump(), "application/json");
    REQUIRE(updateRes);
    CHECK(updateRes->status == 200);
    CHECK(json::parse(updateRes->body)["status"] == "in_progress");

    // DELETE
    auto deleteRes = cli.Delete(("/api/tasks/" + std::to_string(taskId)).c_str(), authHeader);
    REQUIRE(deleteRes);
    CHECK(deleteRes->status == 204);

    // Subsequent GET is 404
    auto getAfterDelete = cli.Get(("/api/tasks/" + std::to_string(taskId)).c_str(), authHeader);
    REQUIRE(getAfterDelete);
    CHECK(getAfterDelete->status == 404);
}

TEST_CASE("Validation errors return 400 with a message", "[api][integration][validation]") {
    TestServerFixture fixture;
    auto cli = fixture.client();
    std::string token = registerAndLogin(cli, "dave");
    httplib::Headers authHeader = {{"Authorization", "Bearer " + token}};

    json missingTitle = {{"description", "no title here"}};
    auto res1 = cli.Post("/api/tasks", authHeader, missingTitle.dump(), "application/json");
    CHECK(res1->status == 400);

    json badStatus = {{"title", "ok title"}, {"status", "not_a_real_status"}};
    auto res2 = cli.Post("/api/tasks", authHeader, badStatus.dump(), "application/json");
    CHECK(res2->status == 400);
    CHECK(json::parse(res2->body)["error"]["code"] == "VALIDATION_ERROR");

    auto res3 = cli.Post("/api/tasks", authHeader, "not json", "application/json");
    CHECK(res3->status == 400);
}

TEST_CASE("A user cannot read or modify another user's task", "[api][integration][authorization]") {
    TestServerFixture fixture;
    auto cli = fixture.client();
    std::string tokenA = registerAndLogin(cli, "alice2");
    std::string tokenB = registerAndLogin(cli, "eve2");

    json createBody = {{"title", "Alice's secret task"}};
    auto createRes = cli.Post("/api/tasks", {{"Authorization", "Bearer " + tokenA}}, createBody.dump(), "application/json");
    int64_t taskId = json::parse(createRes->body)["id"];

    httplib::Headers eveHeader = {{"Authorization", "Bearer " + tokenB}};
    auto getRes = cli.Get(("/api/tasks/" + std::to_string(taskId)).c_str(), eveHeader);
    CHECK(getRes->status == 404);

    json updateBody = {{"title", "hacked"}};
    auto updateRes = cli.Put(("/api/tasks/" + std::to_string(taskId)).c_str(), eveHeader, updateBody.dump(), "application/json");
    CHECK(updateRes->status == 404);

    auto deleteRes = cli.Delete(("/api/tasks/" + std::to_string(taskId)).c_str(), eveHeader);
    CHECK(deleteRes->status == 404);
}
