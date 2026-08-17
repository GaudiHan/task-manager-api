#pragma once
#include <httplib.h>
#include "Database.h"
#include "AuthService.h"
#include "TaskService.h"

// Builds and configures the httplib server: all routes, middleware, and
// error handling live here. Kept separate from main.cpp so tests can spin
// up a real server against a throwaway database file.
class Server {
public:
    Server(Database& db, AuthService& auth, TaskService& tasks);

    httplib::Server& raw() { return svr_; }

private:
    Database& db_;
    AuthService& auth_;
    TaskService& tasks_;
    httplib::Server svr_;

    void registerRoutes();

    // Returns the authenticated user id, or -1 and writes a 401 response.
    int64_t requireAuth(const httplib::Request& req, httplib::Response& res);
};
