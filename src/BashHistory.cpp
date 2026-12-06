#include "BashHistory.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <limits>
#include <map>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace
{
bool parseTimestamp(const std::string& line, std::int64_t& timestampMs)
{
    if (line.size() < 2 || line.front() != '#') {
        return false;
    }

    std::int64_t seconds = 0;
    const char* begin = line.data() + 1;
    const char* end = line.data() + line.size();
    const auto parsed = std::from_chars(begin, end, seconds);
    if (parsed.ec != std::errc{} || parsed.ptr != end || seconds < 0 ||
        seconds > std::numeric_limits<std::int64_t>::max() / 1000) {
        return false;
    }

    timestampMs = seconds * 1000;
    return true;
}

void appendEntry(
    std::vector<BashHistoryEntry>& entries,
    std::map<std::pair<std::int64_t, std::string>, std::size_t>& occurrences,
    std::string command,
    std::int64_t timestampMs)
{
    if (command.empty()) {
        return;
    }

    const auto identity = std::make_pair(timestampMs, command);
    const std::size_t occurrence = occurrences[identity]++;
    entries.push_back({
        std::move(command),
        timestampMs,
        std::to_string(timestampMs) + ":" + std::to_string(occurrence) + ":" +
            std::to_string(identity.second.size()) + ":" + identity.second});
}
} // namespace

std::vector<BashHistoryEntry> readBashHistory(const std::filesystem::path& path)
{
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("Cannot open Bash history file: '" + path.string() + "'");
    }

    std::vector<std::string> lines;
    std::string line;
    while (std::getline(input, line)) {
        lines.push_back(std::move(line));
    }
    if (input.bad()) {
        throw std::runtime_error("Failed while reading Bash history file: '" + path.string() + "'");
    }

    std::vector<BashHistoryEntry> entries;
    std::map<std::pair<std::int64_t, std::string>, std::size_t> occurrences;
    const bool hasTimestamps = std::any_of(lines.begin(), lines.end(),
        [](const std::string& value) {
            std::int64_t timestamp = 0;
            return parseTimestamp(value, timestamp);
        });

    if (!hasTimestamps) {
        for (std::string& value : lines) {
            appendEntry(entries, occurrences, std::move(value), 0);
        }
        return entries;
    }

    std::string command;
    std::size_t commandLineCount = 0;
    std::int64_t timestampMs = 0;
    bool hasCommandTimestamp = false;
    for (const std::string& value : lines) {
        std::int64_t nextTimestampMs = 0;
        if (parseTimestamp(value, nextTimestampMs)) {
            if (commandLineCount > 0) {
                appendEntry(entries, occurrences, std::move(command),
                    hasCommandTimestamp ? timestampMs : 0);
                command.clear();
                commandLineCount = 0;
            }
            timestampMs = nextTimestampMs;
            hasCommandTimestamp = true;
        } else {
            if (commandLineCount > 0) {
                command.push_back('\n');
            }
            command += value;
            ++commandLineCount;
        }
    }
    if (commandLineCount > 0) {
        appendEntry(entries, occurrences, std::move(command),
            hasCommandTimestamp ? timestampMs : 0);
    }
    return entries;
}
