#pragma once

#include <filesystem>

#include "CommandEvent.hpp"

struct sqlite3;

class Storage
{
public:
    explicit Storage(const std::filesystem::path& dbPath);
    ~Storage();

    Storage(const Storage&) = delete;
    Storage& operator=(const Storage&) = delete;

    Storage(Storage&& other) noexcept;
    Storage& operator=(Storage&& other) noexcept;

    void insertEvent(const CommandEvent& event);

private:
    void initSchema();
    void execSql(const char* sql);

    sqlite3* db_ = nullptr;
};