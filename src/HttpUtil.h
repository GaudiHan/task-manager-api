#pragma once
#include <httplib.h>
#include <nlohmann/json.hpp>
#include <string>

// Small collection of helpers so main.cpp's route handlers stay readable
// and every error response has the same shape:
//   { "error": { "code": "VALIDATION_ERROR", "message": "..." } }
namespace httputil {

inline void sendJson(httplib::Response& res, int status, const nlohmann::json& body) {
    res.status = status;
    res.set_content(body.dump(), "application/json");
}

inline void sendError(httplib::Response& res, int status, const std::string& code, const std::string& message) {
    sendJson(res, status, {
        {"error", {{"code", code}, {"message", message}}}
    });
}

// Parses the request body as JSON. On failure, writes a 400 response and
// returns false so the caller can early-return.
inline bool parseJsonBody(const httplib::Request& req, httplib::Response& res, nlohmann::json& out) {
    if (req.body.empty()) {
        sendError(res, 400, "INVALID_JSON", "request body must be valid JSON");
        return false;
    }
    try {
        out = nlohmann::json::parse(req.body);
    } catch (const nlohmann::json::parse_error&) {
        sendError(res, 400, "INVALID_JSON", "request body must be valid JSON");
        return false;
    }
    if (!out.is_object()) {
        sendError(res, 400, "INVALID_JSON", "request body must be a JSON object");
        return false;
    }
    return true;
}

// Extracts the bearer token from an Authorization header, or "" if absent/malformed.
inline std::string extractBearerToken(const httplib::Request& req) {
    auto it = req.headers.find("Authorization");
    if (it == req.headers.end()) return "";
    const std::string prefix = "Bearer ";
    if (it->second.rfind(prefix, 0) != 0) return "";
    return it->second.substr(prefix.size());
}

} // namespace httputil
