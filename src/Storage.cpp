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

CREATE TABLE IF NOT EXISTS imported_history_entries (
    source_path TEXT NOT NULL,
    entry_key   TEXT NOT NULL,
    PRIMARY KEY (source_path, entry_key)
);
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

std::size_t Storage::importBashHistory(
    const std::filesystem::path& sourcePath,
    const std::vector<BashHistoryEntry>& entries)
{
    constexpr const char* ledgerSql = R"SQL(
INSERT OR IGNORE INTO imported_history_entries (source_path, entry_key)
VALUES (?1, ?2);
)SQL";
    sqlite3_stmt* ledger = nullptr;
    sqlite3_stmt* command = nullptr;
    int rc = sqlite3_prepare_v2(db_, ledgerSql, -1, &ledger, nullptr);
    if (rc != SQLITE_OK) {
        throw std::runtime_error(
            std::string("Failed to prepare Bash history import: ") + sqlite3_errmsg(db_));
    }

    rc = sqlite3_prepare_v2(db_, kInsertSql, -1, &command, nullptr);
    if (rc != SQLITE_OK) {
        sqlite3_finalize(ledger);
        throw std::runtime_error(
            std::string("Failed to prepare imported command insert: ") + sqlite3_errmsg(db_));
    }

    const std::string timezone = timezoneName();
    std::size_t imported = 0;
    bool transactionStarted = false;
    try {
        execSql("BEGIN IMMEDIATE;");
        transactionStarted = true;
        for (const BashHistoryEntry& entry : entries) {
            sqlite3_reset(ledger);
            sqlite3_clear_bindings(ledger);
            sqlite3_bind_text(
                ledger, 1, sourcePath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(
                ledger, 2, entry.key.c_str(), -1, SQLITE_TRANSIENT);
            rc = sqlite3_step(ledger);
            if (rc != SQLITE_DONE) {
                throw std::runtime_error(
                    std::string("Failed to track imported Bash history: ") +
                    sqlite3_errmsg(db_));
            }
            if (sqlite3_changes(db_) == 0) {
                continue;
            }

            sqlite3_reset(command);
            sqlite3_clear_bindings(command);
            sqlite3_bind_text(
                command, 1, entry.command.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(command, 2, kUnknownCommandStatus);
            sqlite3_bind_int64(command, 3, entry.timestampMs);
            sqlite3_bind_int64(command, 4, entry.timestampMs);
            const std::string entryTimezone = entry.timestampMs > 0
                ? timezone
                : "Unknown";
            sqlite3_bind_text(
                command, 5, entryTimezone.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(
                command, 6,
                entry.timestampMs > 0 ? utcOffsetSeconds(entry.timestampMs) : 0);
            sqlite3_bind_text(command, 7, "", 0, SQLITE_STATIC);
            sqlite3_bind_text(command, 8, "", 0, SQLITE_STATIC);
            rc = sqlite3_step(command);
            if (rc != SQLITE_DONE) {
                throw std::runtime_error(
                    std::string("Failed to insert imported Bash command: ") +
                    sqlite3_errmsg(db_));
            }
            ++imported;
        }
        execSql("COMMIT;");
    } catch (...) {
        sqlite3_finalize(ledger);
        sqlite3_finalize(command);
        if (transactionStarted) {
            execSql("ROLLBACK;");
        }
        throw;
    }

    sqlite3_finalize(ledger);
    sqlite3_finalize(command);
    return imported;
}

std::int64_t Storage::clearHistory()
{
    execSql("BEGIN IMMEDIATE;");
    try {
        execSql("DELETE FROM commands;");
        const std::int64_t deleted = sqlite3_changes(db_);
        execSql("DELETE FROM imported_history_entries;");
        execSql("COMMIT;");
        return deleted;
    } catch (...) {
        execSql("ROLLBACK;");
        throw;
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

std::vector<CommandRecord> Storage::searchEvents(
    const std::string& text,
    std::int64_t fromMs,
    std::int64_t toMs,
    std::size_t limit,
    bool failedOnly) const
{
    sqlite3_stmt* stmt = nullptr;
    constexpr const char* sql = R"SQL(
SELECT id, command, status, started_at, finished_at, timezone, utc_offset, cwd_before, cwd_after
FROM commands
WHERE command LIKE ?1 ESCAPE '\' COLLATE NOCASE
  AND started_at >= ?2 AND started_at < ?3
  AND (?4 = 0 OR status > 0)
ORDER BY started_at DESC, id DESC
LIMIT ?5;
)SQL";

    int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        throw std::runtime_error(
            std::string("Failed to prepare command search: ") + sqlite3_errmsg(db_));
    }

    std::string pattern = "%";
    for (const char character : text) {
        if (character == '\\' || character == '%' || character == '_') {
            pattern += '\\';
        }
        pattern += character;
    }
    pattern += '%';

    sqlite3_bind_text(stmt, 1, pattern.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 2, fromMs);
    sqlite3_bind_int64(stmt, 3, toMs);
    sqlite3_bind_int(stmt, 4, failedOnly ? 1 : 0);
    sqlite3_bind_int64(stmt, 5, static_cast<sqlite3_int64>(limit));

    std::vector<CommandRecord> records;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const auto columnText = [](sqlite3_stmt* row, int column) {
            const unsigned char* value = sqlite3_column_text(row, column);
            return value ? std::string(reinterpret_cast<const char*>(value)) : std::string();
        };

        CommandRecord record;
        record.id = sqlite3_column_int64(stmt, 0);
        record.command = columnText(stmt, 1);
        record.status = sqlite3_column_int(stmt, 2);
        record.startedAtMs = sqlite3_column_int64(stmt, 3);
        record.finishedAtMs = sqlite3_column_int64(stmt, 4);
        record.timezone = columnText(stmt, 5);
        record.utcOffsetSeconds = sqlite3_column_int64(stmt, 6);
        record.cwdBefore = columnText(stmt, 7);
        record.cwdAfter = columnText(stmt, 8);
        records.push_back(std::move(record));
    }

    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        throw std::runtime_error(
            std::string("Failed to search command history: ") + sqlite3_errmsg(db_));
    }

    return records;
}

std::vector<CommandMatch> Storage::uniqueCommands() const
{
    sqlite3_stmt* stmt = nullptr;
    constexpr const char* sql = R"SQL(
SELECT latest.command, latest.status, matches.run_count, latest.cwd_before
FROM (
    SELECT command, MAX(id) AS latest_id, COUNT(*) AS run_count
    FROM commands
    GROUP BY command
) AS matches
JOIN commands AS latest ON latest.id = matches.latest_id
ORDER BY latest.id DESC;
)SQL";

    int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        throw std::runtime_error(
            std::string("Failed to prepare unique command search: ") + sqlite3_errmsg(db_));
    }

    std::vector<CommandMatch> matches;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const unsigned char* command = sqlite3_column_text(stmt, 0);
        const unsigned char* cwdBefore = sqlite3_column_text(stmt, 3);
        matches.push_back({
            command ? reinterpret_cast<const char*>(command) : "",
            sqlite3_column_int(stmt, 1),
            sqlite3_column_int64(stmt, 2),
            cwdBefore ? reinterpret_cast<const char*>(cwdBefore) : ""});
    }

    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        throw std::runtime_error(
            std::string("Failed to search unique commands: ") + sqlite3_errmsg(db_));
    }

    return matches;
}

CommandStats Storage::commandStats() const
{
    CommandStats stats;
    sqlite3_stmt* stmt = nullptr;
    constexpr const char* summarySql = R"SQL(
SELECT COUNT(*),
       SUM(CASE WHEN status = 0 THEN 1 ELSE 0 END),
       SUM(CASE WHEN status > 0 THEN 1 ELSE 0 END),
       SUM(CASE WHEN status < 0 THEN 1 ELSE 0 END),
       AVG(CASE WHEN status >= 0 AND finished_at >= started_at
           THEN finished_at - started_at END)
FROM commands;
)SQL";

    int rc = sqlite3_prepare_v2(db_, summarySql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        throw std::runtime_error(
            std::string("Failed to prepare command statistics: ") + sqlite3_errmsg(db_));
    }
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        stats.total = sqlite3_column_int64(stmt, 0);
        stats.successful = sqlite3_column_int64(stmt, 1);
        stats.failed = sqlite3_column_int64(stmt, 2);
        stats.unknown = sqlite3_column_int64(stmt, 3);
        stats.averageDurationMs = sqlite3_column_type(stmt, 4) == SQLITE_NULL
            ? -1
            : sqlite3_column_int64(stmt, 4);
    }
    sqlite3_finalize(stmt);
    if (rc != SQLITE_ROW) {
        throw std::runtime_error(
            std::string("Failed to read command statistics: ") + sqlite3_errmsg(db_));
    }

    constexpr const char* popularSql = R"SQL(
SELECT command, COUNT(*) AS uses
FROM commands
GROUP BY command
ORDER BY uses DESC, command COLLATE NOCASE ASC
LIMIT 5;
)SQL";
    rc = sqlite3_prepare_v2(db_, popularSql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        throw std::runtime_error(
            std::string("Failed to prepare popular commands query: ") + sqlite3_errmsg(db_));
    }

    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const unsigned char* command = sqlite3_column_text(stmt, 0);
        stats.mostUsedCommands.emplace_back(
            command ? reinterpret_cast<const char*>(command) : "",
            sqlite3_column_int64(stmt, 1));
    }
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        throw std::runtime_error(
            std::string("Failed to read popular commands: ") + sqlite3_errmsg(db_));
    }
    return stats;
}

std::vector<DailyActivity> Storage::dailyActivity(
    std::int64_t fromMs,
    std::int64_t toMs) const
{
    sqlite3_stmt* stmt = nullptr;
    constexpr const char* sql = R"SQL(
SELECT date((started_at / 1000) + utc_offset, 'unixepoch') AS local_date,
       COUNT(*),
       SUM(CASE WHEN status = 0 THEN 1 ELSE 0 END),
       SUM(CASE WHEN status > 0 THEN 1 ELSE 0 END),
       SUM(CASE WHEN status < 0 THEN 1 ELSE 0 END)
FROM commands
WHERE started_at >= ?1 AND started_at < ?2
GROUP BY local_date
ORDER BY local_date ASC;
)SQL";

    int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        throw std::runtime_error(
            std::string("Failed to prepare daily activity query: ") + sqlite3_errmsg(db_));
    }

    sqlite3_bind_int64(stmt, 1, fromMs);
    sqlite3_bind_int64(stmt, 2, toMs);

    std::vector<DailyActivity> activity;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const unsigned char* date = sqlite3_column_text(stmt, 0);
        DailyActivity day;
        day.date = date ? reinterpret_cast<const char*>(date) : "";
        day.total = sqlite3_column_int64(stmt, 1);
        day.successful = sqlite3_column_int64(stmt, 2);
        day.failed = sqlite3_column_int64(stmt, 3);
        day.unknown = sqlite3_column_int64(stmt, 4);
        activity.push_back(std::move(day));
    }

    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        throw std::runtime_error(
            std::string("Failed to read daily activity: ") + sqlite3_errmsg(db_));
    }

    return activity;
}