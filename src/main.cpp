#include <iostream>
#include <cstdlib>
#include "Database.h"
#include "AuthService.h"
#include "TaskService.h"
#include "Server.h"

int main(int argc, char** argv) {
    std::string dbPath = "tasks.db";
    int port = 8080;

    if (const char* envPath = std::getenv("TASKMANAGER_DB_PATH")) dbPath = envPath;
    if (const char* envPort = std::getenv("TASKMANAGER_PORT")) port = std::atoi(envPort);
    if (argc > 1) dbPath = argv[1];
    if (argc > 2) port = std::atoi(argv[2]);

    try {
        Database db(dbPath);
        db.migrate();

        AuthService auth(db);
        TaskService tasks(db);
        Server server(db, auth, tasks);

        std::cout << "task_manager_api listening on http://0.0.0.0:" << port
                  << " (db: " << dbPath << ")" << std::endl;
        if (!server.raw().listen("0.0.0.0", port)) {
            std::cerr << "Failed to bind to port " << port << "\n";
            return 1;
        }
    } catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
