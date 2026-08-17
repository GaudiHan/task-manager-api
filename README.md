# Task Manager API (C++)

A small but real REST API service: user accounts, bearer-token auth, and full
CRUD on tasks, backed by SQLite. Built to demonstrate API design, backend
service development, database integration, and automated testing.

## Stack

| Concern         | Choice                                   |
|------------------|-------------------------------------------|
| HTTP server      | [cpp-httplib](https://github.com/yhirose/cpp-httplib) (header-only) |
| JSON             | [nlohmann/json](https://github.com/nlohmann/json) |
| Database         | SQLite3 (via the system `libsqlite3`), accessed through a hand-written RAII wrapper — no ORM, so the SQL and the injection-prevention (bound parameters) are visible |
| Password hashing | PBKDF2-HMAC-SHA256 (OpenSSL), random salt per user |
| Auth             | Random 256-bit bearer tokens, stored server-side with expiry (a minimal session-token scheme, not JWT) |
| Tests            | [Catch2](https://github.com/catchorg/Catch2) — unit tests for the DB/auth/validation layers, plus integration tests that boot the real HTTP server and hit it with a real client |
| Build            | CMake + `FetchContent` (dependencies are pulled automatically, nothing to install by hand except CMake/SQLite/OpenSSL dev headers) |

## Architecture

```
HTTP request
   │
   ▼
Server (Server.h/.cpp)      ← routing, JSON parsing, HTTP status codes
   │
   ▼
AuthService / TaskService    ← validation + business rules, no HTTP or SQL knowledge
   │
   ▼
Database (Database.h/.cpp)   ← the only file that touches SQLite
   │
   ▼
SQLite file (tasks.db)
```

Each layer only knows about the layer below it. `TaskService` can be (and is)
unit-tested without an HTTP server; `Server` can be (and is) integration-tested
without mocking the database. This separation is the main "API design" talking
point for the project.

## Endpoints

All request/response bodies are JSON. All error responses look like:
```json
{ "error": { "code": "VALIDATION_ERROR", "message": "title must be between 1 and 200 characters" } }
```

| Method | Path                | Auth? | Description |
|--------|----------------------|-------|--------------|
| GET    | `/api/health`         | No    | Liveness check |
| POST   | `/api/auth/register`  | No    | `{ "username", "password" }` → `201` |
| POST   | `/api/auth/login`     | No    | `{ "username", "password" }` → `{ "token", "expires_in" }` |
| POST   | `/api/auth/logout`    | Yes   | Invalidates the current token |
| POST   | `/api/tasks`          | Yes   | `{ "title", "description"?, "status"?, "priority"? }` → `201` |
| GET    | `/api/tasks`          | Yes   | Query params: `status`, `page`, `limit` → paginated list |
| GET    | `/api/tasks/{id}`     | Yes   | Fetch one task (only if it belongs to you) |
| PUT    | `/api/tasks/{id}`     | Yes   | Partial update — any subset of the create fields |
| DELETE | `/api/tasks/{id}`     | Yes   | → `204` |

Auth is `Authorization: Bearer <token>`. Task rows are scoped by `user_id`;
requesting someone else's task returns `404`, not `403`, so existence isn't
leaked.

Validation rules: `title` 1–200 chars, `description` ≤ 2000 chars, `status`
∈ `{pending, in_progress, done}`, `priority` ∈ `[1,5]`, `username` 1–64
alnum/`_`/`.`/`-`, `password` 8–128 chars.

## Building (CLion)

1. **Open the project**: `File → Open`, select the `task-manager-api` folder
   (the one containing `CMakeLists.txt`). CLion will detect it as a CMake
   project automatically.
2. **Install prerequisites** the project needs on the system (everything else
   is fetched automatically by CMake):
   - Ubuntu/Debian: `sudo apt install cmake libsqlite3-dev libssl-dev build-essential`
   - macOS (Homebrew): `brew install cmake sqlite openssl@3`
   - Windows: easiest via WSL2 + the Ubuntu instructions above, or install
     SQLite/OpenSSL via vcpkg and point CLion's CMake settings at the vcpkg
     toolchain file.
3. **Let CMake configure**: CLion runs this automatically on open, or trigger
   it with the refresh icon in the CMake tool window. First configure will
   take a minute or two — it's cloning cpp-httplib, nlohmann/json, and
   Catch2 via `FetchContent`.
4. **Run configurations**: CLion will show two targets in the top-right
   dropdown:
   - `task_manager_api` — the server binary. Run it; it listens on
     `:8080` and creates `tasks.db` in the working directory.
   - `taskmanager_tests` — the Catch2 test binary. Run it directly, or
     use `Run → Edit Configurations → + → Catch2` / rely on CLion's
     auto-detected CTest targets for the green-checkmark test runner UI.
5. **Try it**: with the server running,
   ```bash
   curl -X POST localhost:8080/api/auth/register -d '{"username":"me","password":"correcthorsebattery"}'
   curl -X POST localhost:8080/api/auth/login    -d '{"username":"me","password":"correcthorsebattery"}'
   curl -H "Authorization: Bearer <token>" localhost:8080/api/tasks
   ```

### Building from the command line (what CLion does under the hood)
```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build . -j
./task_manager_api            # start the server on :8080
./taskmanager_tests           # run all tests
```

## Testing

- `tests/test_database.cpp` — unit tests against the `Database` class using
  an in-memory SQLite DB (`:memory:`), covering users, tokens (including
  expiry), and task CRUD/pagination.
- `tests/test_auth_and_validation.cpp` — unit tests for password hashing
  determinism/randomness, credential validation, login/authenticate flows,
  and `TaskService` validation + cross-user access control.
- `tests/test_api_integration.cpp` — boots the *real* `Server` on a random
  local port in a background thread and drives it with `httplib::Client`:
  full register → login → CRUD → delete lifecycle, auth-required checks,
  validation error codes, and "can't touch another user's task" checks
  over actual HTTP.

Run everything with `./taskmanager_tests`, or per-tag: `./taskmanager_tests "[database]"`.

## What to extend if you want more resume depth

- Swap the hand-rolled token store for signed JWTs (`jwt-cpp`) to talk about
  stateless auth trade-offs.
- Add a `docker-compose.yml` + Dockerfile to talk about containerized
  deployment.
- Add rate limiting (a token bucket keyed by IP) around `/api/auth/*`.
- Swap SQLite for Postgres via `libpqxx` to talk about a client/server DB.
- Add OpenAPI/Swagger docs (a static `openapi.yaml` is enough to reference).

## Suggested resume bullets

- *Designed and built a RESTful task-management API in C++ with token-based
  authentication, input validation, and a SQLite persistence layer accessed
  through hand-written parameterized queries.*
- *Wrote 20+ automated unit and HTTP integration tests (Catch2) covering
  auth, authorization boundaries, validation, and CRUD correctness, run via
  CTest.*
- *Implemented secure credential storage (salted PBKDF2-HMAC-SHA256) and
  bearer-token session auth with expiry.*
