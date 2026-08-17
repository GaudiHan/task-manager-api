#include "Database.h"
#include <stdexcept>
#include <cstring>

namespace {

// RAII wrapper around sqlite3_stmt so every early return still finalizes it.
class Statement {
public:
    Statement(sqlite3* db, const std::string& sql) {
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt_, nullptr) != SQLITE_OK) {
            throw std::runtime_error(std::string("sqlite3_prepare_v2 failed: ") + sqlite3_errmsg(db));
        }
    }
    ~Statement() { if (stmt_) sqlite3_finalize(stmt_); }

    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    void bind(int idx, int64_t v) { sqlite3_bind_int64(stmt_, idx, v); }
    void bind(int idx, int v) { sqlite3_bind_int(stmt_, idx, v); }
    void bind(int idx, const std::string& v) { sqlite3_bind_text(stmt_, idx, v.c_str(), -1, SQLITE_TRANSIENT); }
    void bindNull(int idx) { sqlite3_bind_null(stmt_, idx); }

    int step() { return sqlite3_step(stmt_); }

    int64_t colInt64(int idx) { return sqlite3_column_int64(stmt_, idx); }
    int colInt(int idx) { return sqlite3_column_int(stmt_, idx); }
    std::string colText(int idx) {
        const unsigned char* txt = sqlite3_column_text(stmt_, idx);
        return txt ? reinterpret_cast<const char*>(txt) : "";
    }

    sqlite3_stmt* raw() { return stmt_; }

private:
    sqlite3_stmt* stmt_ = nullptr;
};

Task rowToTask(Statement& st) {
    Task t;
    t.id = st.colInt64(0);
    t.user_id = st.colInt64(1);
    t.title = st.colText(2);
    t.description = st.colText(3);
    t.status = st.colText(4);
    t.priority = st.colInt(5);
    t.created_at = st.colText(6);
    t.updated_at = st.colText(7);
    return t;
}

} // namespace

Database::Database(const std::string& path) {
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_close(db_);
        throw std::runtime_error("Failed to open database: " + err);
    }
    // Reasonable defaults for a small single-file API service.
    exec("PRAGMA foreign_keys = ON;");
    exec("PRAGMA journal_mode = WAL;");
}

Database::~Database() {
    if (db_) sqlite3_close(db_);
}

void Database::exec(const std::string& sql) {
    char* errMsg = nullptr;
    if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &errMsg) != SQLITE_OK) {
        std::string err = errMsg ? errMsg : "unknown error";
        sqlite3_free(errMsg);
        throw std::runtime_error("SQL error: " + err);
    }
}

void Database::migrate() {
    std::lock_guard<std::mutex> lock(mutex_);
    exec(R"SQL(
        CREATE TABLE IF NOT EXISTS users (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            username TEXT NOT NULL UNIQUE,
            password_hash TEXT NOT NULL,
            salt TEXT NOT NULL,
            created_at TEXT NOT NULL
        );
    )SQL");

    exec(R"SQL(
        CREATE TABLE IF NOT EXISTS tokens (
            token TEXT PRIMARY KEY,
            user_id INTEGER NOT NULL,
            expires_at INTEGER NOT NULL,
            created_at INTEGER NOT NULL,
            FOREIGN KEY(user_id) REFERENCES users(id) ON DELETE CASCADE
        );
    )SQL");

    exec(R"SQL(
        CREATE TABLE IF NOT EXISTS tasks (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            user_id INTEGER NOT NULL,
            title TEXT NOT NULL,
            description TEXT NOT NULL DEFAULT '',
            status TEXT NOT NULL DEFAULT 'pending',
            priority INTEGER NOT NULL DEFAULT 3,
            created_at TEXT NOT NULL,
            updated_at TEXT NOT NULL,
            FOREIGN KEY(user_id) REFERENCES users(id) ON DELETE CASCADE
        );
    )SQL");

    exec("CREATE INDEX IF NOT EXISTS idx_tasks_user_id ON tasks(user_id);");
    exec("CREATE INDEX IF NOT EXISTS idx_tokens_user_id ON tokens(user_id);");
}

std::optional<int64_t> Database::createUser(const std::string& username,
                                             const std::string& passwordHash,
                                             const std::string& salt) {
    std::lock_guard<std::mutex> lock(mutex_);
    Statement st(db_, "INSERT INTO users (username, password_hash, salt, created_at) "
                       "VALUES (?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ','now'));");
    st.bind(1, username);
    st.bind(2, passwordHash);
    st.bind(3, salt);
    int rc = st.step();
    if (rc == SQLITE_CONSTRAINT) {
        return std::nullopt; // UNIQUE violation -> username already exists
    }
    if (rc != SQLITE_DONE) {
        throw std::runtime_error(std::string("Failed to insert user: ") + sqlite3_errmsg(db_));
    }
    return sqlite3_last_insert_rowid(db_);
}

std::optional<Database::UserRecord> Database::findUserByUsername(const std::string& username) {
    std::lock_guard<std::mutex> lock(mutex_);
    Statement st(db_, "SELECT id, username, password_hash, salt FROM users WHERE username = ?;");
    st.bind(1, username);
    if (st.step() != SQLITE_ROW) return std::nullopt;
    UserRecord u;
    u.id = st.colInt64(0);
    u.username = st.colText(1);
    u.passwordHash = st.colText(2);
    u.salt = st.colText(3);
    return u;
}

void Database::createToken(const std::string& token, int64_t userId, int64_t expiresAtUnix) {
    std::lock_guard<std::mutex> lock(mutex_);
    Statement st(db_, "INSERT INTO tokens (token, user_id, expires_at, created_at) VALUES (?, ?, ?, ?);");
    st.bind(1, token);
    st.bind(2, userId);
    st.bind(3, expiresAtUnix);
    st.bind(4, static_cast<int64_t>(std::time(nullptr)));
    if (st.step() != SQLITE_DONE) {
        throw std::runtime_error(std::string("Failed to insert token: ") + sqlite3_errmsg(db_));
    }
}

std::optional<int64_t> Database::findUserIdByValidToken(const std::string& token, int64_t nowUnix) {
    std::lock_guard<std::mutex> lock(mutex_);
    Statement st(db_, "SELECT user_id FROM tokens WHERE token = ? AND expires_at > ?;");
    st.bind(1, token);
    st.bind(2, nowUnix);
    if (st.step() != SQLITE_ROW) return std::nullopt;
    return st.colInt64(0);
}

void Database::deleteToken(const std::string& token) {
    std::lock_guard<std::mutex> lock(mutex_);
    Statement st(db_, "DELETE FROM tokens WHERE token = ?;");
    st.bind(1, token);
    st.step();
}

Task Database::createTask(int64_t userId, const std::string& title, const std::string& description,
                           const std::string& status, int priority) {
    std::lock_guard<std::mutex> lock(mutex_);
    Statement st(db_, "INSERT INTO tasks (user_id, title, description, status, priority, created_at, updated_at) "
                       "VALUES (?, ?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ','now'), strftime('%Y-%m-%dT%H:%M:%SZ','now'));");
    st.bind(1, userId);
    st.bind(2, title);
    st.bind(3, description);
    st.bind(4, status);
    st.bind(5, priority);
    if (st.step() != SQLITE_DONE) {
        throw std::runtime_error(std::string("Failed to insert task: ") + sqlite3_errmsg(db_));
    }
    int64_t id = sqlite3_last_insert_rowid(db_);

    Statement sel(db_, "SELECT id, user_id, title, description, status, priority, created_at, updated_at "
                        "FROM tasks WHERE id = ?;");
    sel.bind(1, id);
    sel.step();
    return rowToTask(sel);
}

std::vector<Task> Database::listTasks(int64_t userId, const std::optional<std::string>& statusFilter,
                                       int limit, int offset) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Task> results;

    std::string sql = "SELECT id, user_id, title, description, status, priority, created_at, updated_at "
                       "FROM tasks WHERE user_id = ?";
    if (statusFilter) sql += " AND status = ?";
    sql += " ORDER BY id DESC LIMIT ? OFFSET ?;";

    Statement st(db_, sql);
    int idx = 1;
    st.bind(idx++, userId);
    if (statusFilter) st.bind(idx++, *statusFilter);
    st.bind(idx++, limit);
    st.bind(idx++, offset);

    while (st.step() == SQLITE_ROW) {
        results.push_back(rowToTask(st));
    }
    return results;
}

int Database::countTasks(int64_t userId, const std::optional<std::string>& statusFilter) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string sql = "SELECT COUNT(*) FROM tasks WHERE user_id = ?";
    if (statusFilter) sql += " AND status = ?";
    sql += ";";

    Statement st(db_, sql);
    int idx = 1;
    st.bind(idx++, userId);
    if (statusFilter) st.bind(idx++, *statusFilter);
    st.step();
    return st.colInt(0);
}

std::optional<Task> Database::getTask(int64_t taskId) {
    std::lock_guard<std::mutex> lock(mutex_);
    Statement st(db_, "SELECT id, user_id, title, description, status, priority, created_at, updated_at "
                       "FROM tasks WHERE id = ?;");
    st.bind(1, taskId);
    if (st.step() != SQLITE_ROW) return std::nullopt;
    return rowToTask(st);
}

bool Database::updateTask(int64_t taskId, const std::optional<std::string>& title,
                           const std::optional<std::string>& description,
                           const std::optional<std::string>& status,
                           const std::optional<int>& priority) {
    std::lock_guard<std::mutex> lock(mutex_);

    std::vector<std::string> sets;
    if (title) sets.push_back("title = ?");
    if (description) sets.push_back("description = ?");
    if (status) sets.push_back("status = ?");
    if (priority) sets.push_back("priority = ?");
    if (sets.empty()) return false;
    sets.push_back("updated_at = strftime('%Y-%m-%dT%H:%M:%SZ','now')");

    std::string sql = "UPDATE tasks SET ";
    for (size_t i = 0; i < sets.size(); ++i) {
        sql += sets[i];
        if (i + 1 < sets.size()) sql += ", ";
    }
    sql += " WHERE id = ?;";

    Statement st(db_, sql);
    int idx = 1;
    if (title) st.bind(idx++, *title);
    if (description) st.bind(idx++, *description);
    if (status) st.bind(idx++, *status);
    if (priority) st.bind(idx++, *priority);
    st.bind(idx++, taskId);

    if (st.step() != SQLITE_DONE) {
        throw std::runtime_error(std::string("Failed to update task: ") + sqlite3_errmsg(db_));
    }
    return sqlite3_changes(db_) > 0;
}

bool Database::deleteTask(int64_t taskId) {
    std::lock_guard<std::mutex> lock(mutex_);
    Statement st(db_, "DELETE FROM tasks WHERE id = ?;");
    st.bind(1, taskId);
    if (st.step() != SQLITE_DONE) {
        throw std::runtime_error(std::string("Failed to delete task: ") + sqlite3_errmsg(db_));
    }
    return sqlite3_changes(db_) > 0;
}
