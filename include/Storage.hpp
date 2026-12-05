#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "ShellCommandEvent.hpp"

struct sqlite3;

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
    std::vector<CommandRecord> recentEvents(std::size_t limit) const;
    std::vector<CommandRecord> eventsBetween(
        std::int64_t fromMs,
        std::int64_t toMs,
        std::size_t limit) const;

private:
    void initSchema();
    void migrateLegacySchema();
    void execSql(const char* sql);

    sqlite3* db_ = nullptr;
};