cmake_minimum_required(VERSION 3.16)
project(task_manager_api CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)

# --- cpp-httplib (header-only HTTP server/client) ---
FetchContent_Declare(
    httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.15.3
)

# --- nlohmann/json (header-only JSON) ---
FetchContent_Declare(
    json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
)

FetchContent_MakeAvailable(httplib json)

# --- System dependencies ---
find_package(SQLite3 REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

# --- Core library shared by the server binary and the test binary ---
add_library(taskmanager_core
    src/Database.cpp
    src/AuthService.cpp
    src/Crypto.cpp
    src/TaskService.cpp
    src/Server.cpp
)

target_include_directories(taskmanager_core PUBLIC src ${SQLite3_INCLUDE_DIRS})
target_link_libraries(taskmanager_core PUBLIC
    httplib::httplib
    nlohmann_json::nlohmann_json
    ${SQLite3_LIBRARIES}
    OpenSSL::Crypto
    Threads::Threads
)

# --- Main server executable ---
add_executable(task_manager_api src/main.cpp)
target_link_libraries(task_manager_api PRIVATE taskmanager_core)

# --- Tests (optional; enabled by default) ---
option(BUILD_TESTS "Build unit/integration tests" ON)
if(BUILD_TESTS)
    FetchContent_Declare(
        catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.5.4
    )
    FetchContent_MakeAvailable(catch2)

    add_executable(taskmanager_tests
        tests/test_database.cpp
        tests/test_auth_and_validation.cpp
        tests/test_api_integration.cpp
    )
    target_link_libraries(taskmanager_tests PRIVATE taskmanager_core Catch2::Catch2WithMain)

    include(CTest)
    include(${catch2_SOURCE_DIR}/extras/Catch.cmake)
    catch_discover_tests(taskmanager_tests)
endif()
