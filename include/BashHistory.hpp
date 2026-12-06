#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct BashHistoryEntry
{
    std::string command;
    std::int64_t timestampMs = 0;
    std::string key;
};

std::vector<BashHistoryEntry> readBashHistory(const std::filesystem::path& path);
