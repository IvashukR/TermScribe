#include "Storage.hpp"

#include <sqlite3.h>

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>
#include <ctime>

namespace
{
constexpr const char* kSchemaSql = R"SQL(
CREATE TABLE IF NOT EXISTS commands (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    command     TEXT    NOT NULL,
    status      INTEGER NOT NULL,
    started_at  INTEGER NOT NULL,
    finished_at INTEGER NOT NULL,
    timezone    TEXT    NOT NULL,
    utc_offset  INTEGER NOT NULL,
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
    timezone,
    utc_offset,
    cwd_before,
    cwd_after
) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8);
)SQL";

std::int64_t epochMilliseconds(const std::string& value)
{
    if (value.empty()) {
        throw std::runtime_error("Empty event timestamp");
    }

    char* end = nullptr;
    errno = 0;
    const double parsed = std::strtod(value.c_str(), &end);
    if (errno == ERANGE || end == value.c_str() || *end != '\0') {
        throw std::runtime_error("Invalid event timestamp: '" + value + "'");
    }

    const double milliseconds = parsed < 100000000000.0
        ? parsed * 1000.0
        : parsed;
    if (!std::isfinite(milliseconds)) {
        throw std::runtime_error("Invalid event timestamp: '" + value + "'");
    }

    return static_cast<std::int64_t>(std::llround(milliseconds));
}

std::string timezoneName()
{
    const char* tz = std::getenv("TZ");
    if (tz && *tz && tz[0] != ':') {
        std::string value(tz);
        if (value == "UTC" || value == "GMT") {
            return value;
        }
        if (value.rfind(":", 0) != 0 && value.find('/') != std::string::npos) {
            return value;
        }
    }

    std::ifstream timezoneFile("/etc/timezone");
    if (timezoneFile) {
        std::string value;
        std::getline(timezoneFile, value);
        if (!value.empty()) {
            return value;
        }
    }

    std::error_code ec;
    const std::filesystem::path zone = std::filesystem::read_symlink("/etc/localtime", ec);
    if (!ec) {
        const std::string target = zone.string();
        const std::string marker = "zoneinfo/";
        const std::size_t pos = target.find(marker);
        if (pos != std::string::npos) {
            return target.substr(pos + marker.size());
        }
    }

    return "UTC";
}

std::int64_t utcOffsetSeconds(std::int64_t milliseconds)
{
    const std::time_t seconds = milliseconds / 1000;
    std::tm local{};
    if (!localtime_r(&seconds, &local)) {
        throw std::runtime_error("Failed to determine local timezone offset");
    }
    return local.tm_gmtoff;
}

std::string columnType(sqlite3* db, const char* column)
{
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, "PRAGMA table_info(commands);", -1, &stmt, nullptr) != SQLITE_OK) {
        throw std::runtime_error("Failed to inspect commands table");
    }

    std::string result;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        if (name && column && std::string(name) == column) {
            const char* type = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
            result = type ? type : "";
            break;
        }
    }
    sqlite3_finalize(stmt);
    return result;
}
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

void Storage::migrateLegacySchema()
{
    const std::string startedType = columnType(db_, "started_at");
    const std::string finishedType = columnType(db_, "finished_at");
    const std::string timezoneType = columnType(db_, "timezone");
    if (!startedType.empty() &&
        (startedType != "INTEGER" || finishedType != "INTEGER" || timezoneType.empty())) {
        execSql("DROP INDEX IF EXISTS idx_commands_id;");
        execSql("ALTER TABLE commands RENAME TO commands_legacy;");
        execSql(kSchemaSql);

        execSql(R"SQL(
INSERT INTO commands (command, status, started_at, finished_at, timezone, utc_offset, cwd_before, cwd_after)
SELECT
    command,
    status,
    CASE
        WHEN CAST(started_at AS REAL) < 100000000000.0
        THEN CAST(ROUND(CAST(started_at AS REAL) * 1000.0) AS INTEGER)
        ELSE CAST(ROUND(CAST(started_at AS REAL)) AS INTEGER)
    END,
    CASE
        WHEN CAST(finished_at AS REAL) < 100000000000.0
        THEN CAST(ROUND(CAST(finished_at AS REAL) * 1000.0) AS INTEGER)
        ELSE CAST(ROUND(CAST(finished_at AS REAL)) AS INTEGER)
    END,
    'UTC',
    0,
    cwd_before,
    cwd_after
FROM commands_legacy;
)SQL");
        execSql("DROP TABLE commands_legacy;");
    }
}

void Storage::initSchema()
{
    migrateLegacySchema();
    execSql(kSchemaSql);
}

void Storage::insertEvent(const ShellCommandEvent& event)
{
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(db_, kInsertSql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        throw std::runtime_error(
            std::string("Failed to prepare insert statement: ") + sqlite3_errmsg(db_));
    }

    const std::int64_t startedAt = epochMilliseconds(event.startedAt);
    const std::int64_t finishedAt = epochMilliseconds(event.finishedAt);
    const std::string timezone = timezoneName();
    const std::int64_t utcOffset = utcOffsetSeconds(startedAt);

    sqlite3_bind_text(stmt, 1, event.command.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, event.status);
    sqlite3_bind_int64(stmt, 3, startedAt);
    sqlite3_bind_int64(stmt, 4, finishedAt);
    sqlite3_bind_text(stmt, 5, timezone.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 6, utcOffset);
    sqlite3_bind_text(stmt, 7, event.cwdBefore.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 8, event.cwdAfter.c_str(), -1, SQLITE_TRANSIENT);

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE) {
        throw std::runtime_error(
            std::string("Failed to insert command event: ") + sqlite3_errmsg(db_));
    }
}

std::vector<CommandRecord> Storage::eventsBetween(
    std::int64_t fromMs,
    std::int64_t toMs,
    std::size_t limit) const
{
    sqlite3_stmt* stmt = nullptr;
    constexpr const char* sql = R"SQL(
SELECT id, command, status, started_at, finished_at, timezone, utc_offset, cwd_before, cwd_after
FROM commands
WHERE started_at >= ?1 AND started_at < ?2
ORDER BY started_at DESC, id DESC
LIMIT ?3;
)SQL";

    int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        throw std::runtime_error(
            std::string("Failed to prepare time search: ") + sqlite3_errmsg(db_));
    }

    sqlite3_bind_int64(stmt, 1, fromMs);
    sqlite3_bind_int64(stmt, 2, toMs);
    sqlite3_bind_int64(stmt, 3, static_cast<sqlite3_int64>(limit));

    std::vector<CommandRecord> records;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const auto text = [](sqlite3_stmt* row, int column) {
            const unsigned char* value = sqlite3_column_text(row, column);
            return value ? std::string(reinterpret_cast<const char*>(value)) : std::string();
        };

        CommandRecord record;
        record.id = sqlite3_column_int64(stmt, 0);
        record.command = text(stmt, 1);
        record.status = sqlite3_column_int(stmt, 2);
        record.startedAtMs = sqlite3_column_int64(stmt, 3);
        record.finishedAtMs = sqlite3_column_int64(stmt, 4);
        record.timezone = text(stmt, 5);
        record.utcOffsetSeconds = sqlite3_column_int64(stmt, 6);
        record.cwdBefore = text(stmt, 7);
        record.cwdAfter = text(stmt, 8);
        records.push_back(std::move(record));
    }

    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        throw std::runtime_error(
            std::string("Failed to search command history: ") + sqlite3_errmsg(db_));
    }

    return records;
}

std::vector<CommandRecord> Storage::recentEvents(std::size_t limit) const
{
    sqlite3_stmt* stmt = nullptr;
    constexpr const char* sql = R"SQL(
SELECT id, command, status, started_at, finished_at, timezone, utc_offset, cwd_before, cwd_after
FROM commands
ORDER BY id DESC
LIMIT ?1;
)SQL";

    int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        throw std::runtime_error(
            std::string("Failed to prepare history query: ") + sqlite3_errmsg(db_));
    }

    sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(limit));

    std::vector<CommandRecord> records;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const auto text = [](sqlite3_stmt* row, int column) {
            const unsigned char* value = sqlite3_column_text(row, column);
            return value ? std::string(reinterpret_cast<const char*>(value)) : std::string();
        };

        CommandRecord record;
        record.id = sqlite3_column_int64(stmt, 0);
        record.command = text(stmt, 1);
        record.status = sqlite3_column_int(stmt, 2);
        record.startedAtMs = sqlite3_column_int64(stmt, 3);
        record.finishedAtMs = sqlite3_column_int64(stmt, 4);
        record.timezone = text(stmt, 5);
        record.utcOffsetSeconds = sqlite3_column_int64(stmt, 6);
        record.cwdBefore = text(stmt, 7);
        record.cwdAfter = text(stmt, 8);
        records.push_back(std::move(record));
    }

    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        throw std::runtime_error(
            std::string("Failed to read command history: ") + sqlite3_errmsg(db_));
    }

    return records;
}