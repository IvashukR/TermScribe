#include "Storage.hpp"

#include <sqlite3.h>

#include <stdexcept>
#include <string>

namespace
{
constexpr const char* kSchemaSql = R"SQL(
CREATE TABLE IF NOT EXISTS commands (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    command     TEXT    NOT NULL,
    status      INTEGER NOT NULL,
    started_at  TEXT    NOT NULL,
    finished_at TEXT    NOT NULL,
    cwd_before  TEXT    NOT NULL,
    cwd_after   TEXT    NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_commands_id ON commands(id DESC);
)SQL";

constexpr const char* kInsertSql = R"SQL(
INSERT INTO commands (
    command,
    status,
    started_at,
    finished_at,
    cwd_before,
    cwd_after
) VALUES (?1, ?2, ?3, ?4, ?5, ?6);
)SQL";
} // namespace

Storage::Storage(const std::filesystem::path& dbPath)
{
    int rc = sqlite3_open_v2(
        dbPath.c_str(),
        &db_,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
        nullptr);

    if (rc != SQLITE_OK) {
        std::string msg = db_ ? sqlite3_errmsg(db_) : "unknown error";
        if (db_) {
            sqlite3_close_v2(db_);
            db_ = nullptr;
        }
        throw std::runtime_error("Failed to open SQLite database: " + msg);
    }

    execSql("PRAGMA busy_timeout = 3000;");
    execSql("PRAGMA journal_mode = WAL;");
    initSchema();
}

Storage::~Storage()
{
    if (db_) {
        sqlite3_close_v2(db_);
        db_ = nullptr;
    }
}

Storage::Storage(Storage&& other) noexcept : db_(other.db_)
{
    other.db_ = nullptr;
}

Storage& Storage::operator=(Storage&& other) noexcept
{
    if (this != &other) {
        if (db_) {
            sqlite3_close_v2(db_);
        }
        db_ = other.db_;
        other.db_ = nullptr;
    }
    return *this;
}

void Storage::execSql(const char* sql)
{
    char* errMsg = nullptr;
    int rc = sqlite3_exec(db_, sql, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        std::string msg = errMsg ? errMsg : sqlite3_errmsg(db_);
        sqlite3_free(errMsg);
        throw std::runtime_error("SQLite exec failed: " + msg);
    }
}

void Storage::initSchema()
{
    execSql(kSchemaSql);
}

void Storage::insertEvent(const CommandEvent& event)
{
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(db_, kInsertSql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        throw std::runtime_error(
            std::string("Failed to prepare insert statement: ") + sqlite3_errmsg(db_));
    }

    sqlite3_bind_text(stmt, 1, event.command.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, event.status);
    sqlite3_bind_text(stmt, 3, event.startedAt.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, event.finishedAt.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, event.cwdBefore.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, event.cwdAfter.c_str(), -1, SQLITE_TRANSIENT);

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE) {
        throw std::runtime_error(
            std::string("Failed to insert command event: ") + sqlite3_errmsg(db_));
    }
}