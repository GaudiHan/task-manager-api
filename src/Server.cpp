#include "Server.h"
#include "HttpUtil.h"
#include <charconv>

using nlohmann::json;
using httputil::sendJson;
using httputil::sendError;
using httputil::parseJsonBody;
using httputil::extractBearerToken;

namespace {

std::optional<int64_t> parseId(const std::string& s) {
    if (s.empty()) return std::nullopt;
    int64_t value = 0;
    auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc() || ptr != s.data() + s.size() || value < 1) return std::nullopt;
    return value;
}

int parseIntOr(const std::string& s, int fallback) {
    if (s.empty()) return fallback;
    try { return std::stoi(s); } catch (...) { return fallback; }
}

} // namespace

Server::Server(Database& db, AuthService& auth, TaskService& tasks)
    : db_(db), auth_(auth), tasks_(tasks) {
    registerRoutes();
}

int64_t Server::requireAuth(const httplib::Request& req, httplib::Response& res) {
    std::string token = extractBearerToken(req);
    auto userId = auth_.authenticate(token);
    if (!userId) {
        sendError(res, 401, "UNAUTHORIZED", "missing or invalid bearer token");
        return -1;
    }
    return *userId;
}

void Server::registerRoutes() {
    svr_.set_exception_handler([](const httplib::Request&, httplib::Response& res, const std::exception_ptr& ep) {
        std::string message = "internal server error";
        try { if (ep) std::rethrow_exception(ep); }
        catch (const std::exception& e) { message = e.what(); }
        sendError(res, 500, "INTERNAL_ERROR", message);
    });

    svr_.Get("/api/health", [](const httplib::Request&, httplib::Response& res) {
        sendJson(res, 200, {{"status", "ok"}});
    });

    // ---- Auth ----

    svr_.Post("/api/auth/register", [this](const httplib::Request& req, httplib::Response& res) {
        json body;
        if (!parseJsonBody(req, res, body)) return;

        if (!body.contains("username") || !body["username"].is_string() ||
            !body.contains("password") || !body["password"].is_string()) {
            sendError(res, 400, "VALIDATION_ERROR", "username and password (strings) are required");
            return;
        }

        auto result = auth_.registerUser(body["username"], body["password"]);
        if (!result.ok) {
            int status = (result.error == "username already exists") ? 409 : 400;
            sendError(res, status, status == 409 ? "CONFLICT" : "VALIDATION_ERROR", result.error);
            return;
        }
        sendJson(res, 201, {{"id", result.userId}, {"username", body["username"]}});
    });

    svr_.Post("/api/auth/login", [this](const httplib::Request& req, httplib::Response& res) {
        json body;
        if (!parseJsonBody(req, res, body)) return;

        if (!body.contains("username") || !body["username"].is_string() ||
            !body.contains("password") || !body["password"].is_string()) {
            sendError(res, 400, "VALIDATION_ERROR", "username and password (strings) are required");
            return;
        }

        auto result = auth_.login(body["username"], body["password"]);
        if (!result.ok) {
            sendError(res, 401, "UNAUTHORIZED", result.error);
            return;
        }
        sendJson(res, 200, {{"token", result.token}, {"token_type", "Bearer"}, {"expires_in", 86400}});
    });

    svr_.Post("/api/auth/logout", [this](const httplib::Request& req, httplib::Response& res) {
        if (requireAuth(req, res) < 0) return;
        auth_.logout(extractBearerToken(req));
        sendJson(res, 200, {{"status", "logged_out"}});
    });

    // ---- Tasks ----

    svr_.Post("/api/tasks", [this](const httplib::Request& req, httplib::Response& res) {
        int64_t userId = requireAuth(req, res);
        if (userId < 0) return;

        json body;
        if (!parseJsonBody(req, res, body)) return;

        if (!body.contains("title") || !body["title"].is_string()) {
            sendError(res, 400, "VALIDATION_ERROR", "title (string) is required");
            return;
        }
        std::string title = body["title"];
        std::string description = body.value("description", "");
        std::string status = body.value("status", "pending");
        int priority = body.value("priority", 3);

        auto result = tasks_.createTask(userId, title, description, status, priority);
        if (result.status == ServiceStatus::ValidationError) {
            sendError(res, 400, "VALIDATION_ERROR", result.error);
            return;
        }
        sendJson(res, 201, to_json(result.value));
    });

    svr_.Get("/api/tasks", [this](const httplib::Request& req, httplib::Response& res) {
        int64_t userId = requireAuth(req, res);
        if (userId < 0) return;

        std::optional<std::string> statusFilter;
        if (req.has_param("status")) statusFilter = req.get_param_value("status");
        int page = parseIntOr(req.get_param_value("page"), 1);
        int limit = parseIntOr(req.get_param_value("limit"), 20);

        auto result = tasks_.listTasks(userId, statusFilter, page, limit);
        if (result.status == ServiceStatus::ValidationError) {
            sendError(res, 400, "VALIDATION_ERROR", result.error);
            return;
        }

        json items = json::array();
        for (const auto& t : result.value.tasks) items.push_back(to_json(t));
        sendJson(res, 200, {
            {"items", items},
            {"total", result.value.total},
            {"page", page},
            {"limit", limit}
        });
    });

    svr_.Get(R"(/api/tasks/(\d+))", [this](const httplib::Request& req, httplib::Response& res) {
        int64_t userId = requireAuth(req, res);
        if (userId < 0) return;

        auto id = parseId(req.matches[1]);
        if (!id) { sendError(res, 400, "VALIDATION_ERROR", "invalid task id"); return; }

        auto result = tasks_.getTaskForUser(userId, *id);
        if (result.status == ServiceStatus::NotFound) {
            sendError(res, 404, "NOT_FOUND", result.error);
            return;
        }
        sendJson(res, 200, to_json(result.value));
    });

    svr_.Put(R"(/api/tasks/(\d+))", [this](const httplib::Request& req, httplib::Response& res) {
        int64_t userId = requireAuth(req, res);
        if (userId < 0) return;

        auto id = parseId(req.matches[1]);
        if (!id) { sendError(res, 400, "VALIDATION_ERROR", "invalid task id"); return; }

        json body;
        if (!parseJsonBody(req, res, body)) return;

        std::optional<std::string> title, description, status;
        std::optional<int> priority;
        if (body.contains("title")) {
            if (!body["title"].is_string()) { sendError(res, 400, "VALIDATION_ERROR", "title must be a string"); return; }
            title = body["title"];
        }
        if (body.contains("description")) {
            if (!body["description"].is_string()) { sendError(res, 400, "VALIDATION_ERROR", "description must be a string"); return; }
            description = body["description"];
        }
        if (body.contains("status")) {
            if (!body["status"].is_string()) { sendError(res, 400, "VALIDATION_ERROR", "status must be a string"); return; }
            status = body["status"];
        }
        if (body.contains("priority")) {
            if (!body["priority"].is_number_integer()) { sendError(res, 400, "VALIDATION_ERROR", "priority must be an integer"); return; }
            priority = body["priority"].get<int>();
        }
        if (!title && !description && !status && !priority) {
            sendError(res, 400, "VALIDATION_ERROR", "at least one field must be provided");
            return;
        }

        auto result = tasks_.updateTask(userId, *id, title, description, status, priority);
        if (result.status == ServiceStatus::NotFound) {
            sendError(res, 404, "NOT_FOUND", result.error);
            return;
        }
        if (result.status == ServiceStatus::ValidationError) {
            sendError(res, 400, "VALIDATION_ERROR", result.error);
            return;
        }
        sendJson(res, 200, to_json(result.value));
    });

    svr_.Delete(R"(/api/tasks/(\d+))", [this](const httplib::Request& req, httplib::Response& res) {
        int64_t userId = requireAuth(req, res);
        if (userId < 0) return;

        auto id = parseId(req.matches[1]);
        if (!id) { sendError(res, 400, "VALIDATION_ERROR", "invalid task id"); return; }

        auto result = tasks_.deleteTask(userId, *id);
        if (result.status == ServiceStatus::NotFound) {
            sendError(res, 404, "NOT_FOUND", result.error);
            return;
        }
        res.status = 204;
    });
}
