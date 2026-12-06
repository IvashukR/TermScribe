#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "BashHistory.hpp"
#include "ShellCommandEvent.hpp"

struct sqlite3;

constexpr int kUnknownCommandStatus = -1;

struct CommandRecord
{
    std::int64_t id = 0;
    std::string command;
    int status = 0;
    std::int64_t startedAtMs = 0;
    std::int64_t finishedAtMs = 0;
    std::string timezone;
    std::int64_t utcOffsetSeconds = 0;
    std::string cwdBefore;
    std::string cwdAfter;
};

struct CommandMatch
{
    std::string command;
    int status = 0;
    std::int64_t runCount = 0;
    std::string cwdBefore;
};

struct CommandStats
{
    std::int64_t total = 0;
    std::int64_t successful = 0;
    std::int64_t failed = 0;
    std::int64_t unknown = 0;
    std::int64_t averageDurationMs = 0;
    std::vector<std::pair<std::string, std::int64_t>> mostUsedCommands;
};

struct DailyActivity
{
    std::string date;
    std::int64_t total = 0;
    std::int64_t successful = 0;
    std::int64_t failed = 0;
    std::int64_t unknown = 0;
};

class Storage
{
public:
    explicit Storage(const std::filesystem::path& dbPath);
    ~Storage();

    Storage(const Storage&) = delete;
    Storage& operator=(const Storage&) = delete;

    Storage(Storage&& other) noexcept;
    Storage& operator=(Storage&& other) noexcept;

    void insertEvent(const ShellCommandEvent& event);
    std::size_t importBashHistory(
        const std::filesystem::path& sourcePath,
        const std::vector<BashHistoryEntry>& entries);
    std::int64_t clearHistory();
    std::vector<CommandRecord> recentEvents(std::size_t limit) const;
    std::vector<CommandRecord> searchEvents(
        const std::string& text,
        std::int64_t fromMs,
        std::int64_t toMs,
        std::size_t limit,
        bool failedOnly) const;
    std::vector<CommandMatch> uniqueCommands() const;
    std::vector<CommandRecord> eventsBetween(
        std::int64_t fromMs,
        std::int64_t toMs,
        std::size_t limit) const;
    CommandStats commandStats() const;
    std::vector<DailyActivity> dailyActivity(
        std::int64_t fromMs,
        std::int64_t toMs) const;

private:
    void initSchema();
    void migrateLegacySchema();
    void execSql(const char* sql);

    sqlite3* db_ = nullptr;
};