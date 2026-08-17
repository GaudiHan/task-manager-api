# Task Manager API (C++)

Small REST API service with user accounts, bearer-token auth, and full CRUD on tasks, and backed by SQLite. 
Built to demonstrate API design, backend service development, database integration, and automated testing.

## Stack

| Concern         | Choice                                                                                                                                                                          |
|------------------|---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| HTTP server      | [cpp-httplib](https://github.com/yhirose/cpp-httplib) (header-only)                                                                                                             |
| JSON             | [nlohmann/json](https://github.com/nlohmann/json)                                                                                                                               |
| Database         | SQLite3 (via `libsqlite3`), accessed through RAII wrapper (no ORM), so the SQL and the injection-prevention (bound parameters) are visible                                      |
| Password hashing | PBKDF2-HMAC-SHA256 (OpenSSL), random salt per user                                                                                                                              |
| Auth             | Random 256-bit bearer tokens, stored server-side with expiry (a minimal session-token scheme, not JWT)                                                                          |
| Tests            | [Catch2](https://github.com/catchorg/Catch2), unit tests for the DB/auth/validation layers, plus integration tests that boot the real HTTP server and hit it with a real client |
| Build            | CMake + `FetchContent` (dependencies are pulled automatically, nothing to install manuall aside from CMake/SQLite/OpenSSL dev headers)                                          |
| Containerization | Multi-stage `Dockerfile` + `docker-compose.yml`, non-root runtime user, healthcheck, persistent volume                                                                          |

## Architecture

```
HTTP request
   │
   ▼
Server (Server.h/.cpp)          ← routing, JSON parsing, HTTP status codes
   │
   ▼
AuthService / TaskService       ← validation + business rules, no HTTP or SQL knowledge
   │
   ▼
Database (Database.h/.cpp)      ← the only file that touches SQLite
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

| Method | Path                | Auth? | Description                                                   |
|--------|----------------------|-------|---------------------------------------------------------------|
| GET    | `/api/health`         | No    | Liveness check                                                |
| POST   | `/api/auth/register`  | No    | `{ "username", "password" }` → `201`                          |
| POST   | `/api/auth/login`     | No    | `{ "username", "password" }` → `{ "token", "expires_in" }`    |
| POST   | `/api/auth/logout`    | Yes   | Invalidates the current token                                 |
| POST   | `/api/tasks`          | Yes   | `{ "title", "description"?, "status"?, "priority"? }` → `201` |
| GET    | `/api/tasks`          | Yes   | Query params: `status`, `page`, `limit` → paginated list      |
| GET    | `/api/tasks/{id}`     | Yes   | Fetch one task (only if it belongs to you)                    |
| PUT    | `/api/tasks/{id}`     | Yes   | Partial update -- any subset of the create fields             |
| DELETE | `/api/tasks/{id}`     | Yes   | → `204`                                                       |

Auth is `Authorization: Bearer <token>`. Task rows are scoped by `user_id`;
requesting someone else's task returns `404`, not `403`, so existence isn't
leaked.

Validation rules: `title` 1-200 chars; `description` within 2000 chars; 
`status`: `{pending, in_progress, done}`, `priority`: `[1,5]`, 
`username` 1-64 of alphanumeric and these symbols (`_`,`.`,`-`), 
`password` 8-128 chars.

## Building on Windows (via WSL2)

CLion's native Windows toolchains (MSVC/MinGW) work too, but WSL2 is the is more 
straight forward since it includes Ubuntu environment, which the project targets.

1. **Install WSL2**: PowerShell (as Administrator) → `wsl --install`.
   Reboot when prompted; Ubuntu installs by default. Set a Linux
   username/password when it first launches (separate from your Windows
   login -- this is what `sudo` will ask for).
2. **Install build tools inside Ubuntu**:
   ```bash
   sudo apt update && sudo apt install -y build-essential cmake gdb libsqlite3-dev libssl-dev git
   ```
3. **Keep the project inside the WSL filesystem**, not on a `C:\`/`/mnt/c/`
   path -- building from a Windows-mounted path works but is noticeably
   slower. Copy it in if needed:
   ```bash
   cp -r /mnt/c/Users/<you>/Downloads/task-manager-api ~/task-manager-api
   cd ~/task-manager-api
   ```
4. **Point CLion at WSL**: `File → Settings → Build, Execution, Deployment →
   Toolchains → + → WSL`. CLion auto-detects your distro's gcc/cmake/gdb.
   Drag it to the top of the list to make it the default.
5. **Open the project from its WSL path**, not the Windows copy:
   `File → Open` → `\\wsl$\Ubuntu\home\<you>\task-manager-api`.
6. **Let CMake configure**, then run `task_manager_api` or
   `taskmanager_tests` from the target dropdown, same as on Linux.

### Windows/WSL gotchas we actually hit

- **`wsl` commands vs. Linux commands** -- anything where `wsl` *is* the
  command (`wsl --install`, `wsl --shutdown`) runs in **PowerShell**, on
  the Windows side. Everything else (`git`, `cmake`, `docker`, `curl`)
  runs in the **Ubuntu terminal**. If a command says "not found" and
  suggests installing an unrelated package, it's usually in the wrong
  terminal.
- **"CMake step for httplib failed" / cache path mismatch** -- happens if
  a `cmake-build-debug/` folder gets copied over from a Windows path (it
  bakes in the old path). Fix: delete it (`rm -rf cmake-build-debug`)
  and reload the CMake project in CLion.
- **`fatal: not a git repository`** -- if `.git` didn't survive the copy
  into WSL, just `git init && git branch -M main` before your first
  commit.
- **`localhost:8080` from Windows** -- recent WSL2 forwards `localhost`
  automatically, so curl/browser on the Windows side usually just works
  once the server (native or Docker) is running in WSL. If it doesn't,
  run `curl` from inside the WSL terminal instead.

## Running with Docker

No compiler or SQLite/OpenSSL headers needed on the host -- only Docker.
The image is a multi-stage build: a throwaway `builder` stage compiles the
binary, and the final `runtime` stage ships only the binary plus the
shared libraries it needs (SQLite, OpenSSL), running as a non-root user.

```bash
docker compose up --build
```

First build compiles everything from scratch inside the container (several
minutes -- this is normal, not stuck); later builds reuse cached layers and
are much faster. Once you see:
```
task_manager_api listening on http://0.0.0.0:8080 (db: /app/data/tasks.db)
```
the API is reachable at `localhost:8080`, identical to the native build:
```bash
curl localhost:8080/api/health
```

The SQLite file lives on a named Docker volume (`task_data`), so
`docker compose down && docker compose up` keeps your data; add `-v` to
`down` if you want a clean slate. Stop the server with `Ctrl+C`, or
`docker compose down` from another terminal.

### Getting Docker w/o Docker Desktop ()

Docker Desktop is free for individual use, but if you'd rather not install
it at all, Docker Engine can run directly inside WSL2's Ubuntu with no
Windows-side app:
```bash
sudo apt install -y docker.io docker-compose-v2
sudo service docker start          # daemon doesn't auto-start in WSL
sudo usermod -aG docker $USER      # run docker without sudo
# then fully restart WSL for the group change to apply:
#   PowerShell: wsl --shutdown, then reopen Ubuntu
docker run hello-world             # verify
```
`sudo service docker start` needs to be re-run after every fresh WSL
session unless you set it up to start automatically.

### Docker troubleshooting we actually hit

- **`useradd: UID 1000 is not unique`** -- Ubuntu 24.04's base image now
  ships a built-in `ubuntu` user at UID 1000. The Dockerfile creates
  `appuser` without pinning a UID for exactly this reason; if you changed
  it back, remove `--uid 1000` from the `useradd` line.
- **No "listening on..." line in `docker compose` logs** -- C++'s
  `std::cout` fully buffers output when stdout isn't an interactive
  terminal (true for anything Docker captures), so a `"\n"`-terminated
  line can sit in the buffer instead of showing up immediately. Fixed in
  `main.cpp` by using `std::endl` (which flushes) for the startup log line.
  The server was actually running the whole time -- just not logging yet.

## Testing

- `tests/test_database.cpp` -- unit tests against the `Database` class using
  an in-memory SQLite DB (`:memory:`), covering users, tokens (including
  expiry), and task CRUD/pagination.
- `tests/test_auth_and_validation.cpp` -- unit tests for password hashing
  determinism/randomness, credential validation, login/authenticate flows,
  and `TaskService` validation + cross-user access control.
- `tests/test_api_integration.cpp` -- boots the *real* `Server` on a random
  local port in a background thread and drives it with `httplib::Client`:
  full register → login → CRUD → delete lifecycle, auth-required checks,
  validation error codes, and "can't touch another user's task" checks
  over actual HTTP.

