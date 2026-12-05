#include "History.hpp"

#include <algorithm>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "TimeUtils.hpp"

namespace
{
std::string shortenPath(const std::string& path)
{
    const char* home = std::getenv("HOME");
    if (home && !path.empty()) {
        const std::string homePath(home);
        if (path == homePath) {
            return "~";
        }
        if (path.rfind(homePath + '/', 0) == 0) {
            return "~" + path.substr(homePath.size());
        }
    }
    return path;
}

std::string formatDuration(std::int64_t durationMs)
{
    if (durationMs < 0) {
        return "-";
    }
    if (durationMs < 1000) {
        return std::to_string(durationMs) + " ms";
    }

    std::ostringstream output;
    output << std::fixed << std::setprecision(durationMs < 10000 ? 2 : 1)
           << durationMs / 1000.0 << " s";
    return output.str();
}

std::string formatStatus(int status)
{
    return status == 0 ? "OK" : "ERR " + std::to_string(status);
}
} // namespace

void printHistory(
    Storage& storage,
    std::size_t limit,
    const std::string& at,
    const std::string& from,
    const std::string& to)
{
    std::vector<CommandRecord> records;

    if (!at.empty()) {
        if (!from.empty() || !to.empty()) {
            throw std::runtime_error("Use --at by itself or use --from/--to, not both");
        }
        const std::int64_t start = parseLocalTimestamp(at);
        const std::int64_t end = at.size() == 16 ? start + 60 * 1000 : start + 1000;
        records = storage.eventsBetween(start, end, limit);
    } else if (!from.empty() || !to.empty()) {
        const std::int64_t start = from.empty()
            ? std::numeric_limits<std::int64_t>::lowest()
            : parseLocalTimestamp(from);
        const std::int64_t end = to.empty()
            ? std::numeric_limits<std::int64_t>::max()
            : parseLocalTimestamp(to) + (to.size() == 16 ? 60 * 1000 : 1000);
        if (end <= start) {
            throw std::runtime_error("The --to time must be after --from time");
        }
        records = storage.eventsBetween(start, end, limit);
    } else {
        records = storage.recentEvents(limit);
    }

    if (records.empty()) {
        std::cout << "No recorded commands yet.\n";
        return;
    }

    std::vector<std::string> timezones;
    std::vector<std::string> directories;
    std::size_t timezoneWidth = 9;
    std::size_t directoryWidth = 3;
    for (const CommandRecord& record : records) {
        std::string cwd = shortenPath(record.cwdAfter);
        if (record.cwdAfter != record.cwdBefore) {
            cwd += " <- " + shortenPath(record.cwdBefore);
        }

        const std::string timezone = record.timezone + " " + formatUtcOffset(record.utcOffsetSeconds);
        timezones.push_back(timezone);
        directories.push_back(cwd);
        timezoneWidth = std::max(timezoneWidth, timezone.size());
        directoryWidth = std::max(directoryWidth, cwd.size());
    }

    constexpr std::size_t idWidth = 5;
    constexpr std::size_t timeWidth = 23;
    constexpr std::size_t statusWidth = 6;
    constexpr std::size_t durationWidth = 9;
    std::cout << std::right << std::setw(idWidth) << "ID" << "  "
              << std::left << std::setw(timeWidth) << "EVENT TIME" << "  "
              << std::setw(statusWidth) << "STATUS" << "  "
              << std::setw(durationWidth) << "DURATION" << "  "
              << std::setw(timezoneWidth) << "TIMEZONE" << "  "
              << std::setw(directoryWidth) << "CWD" << "  COMMAND\n";
    std::cout << std::string(idWidth, '-') << "  "
              << std::string(timeWidth, '-') << "  "
              << std::string(statusWidth, '-') << "  "
              << std::string(durationWidth, '-') << "  "
              << std::string(timezoneWidth, '-') << "  "
              << std::string(directoryWidth, '-') << "  -------\n";

    for (std::size_t i = 0; i < records.size(); ++i) {
        const CommandRecord& record = records[i];
        std::cout << std::setw(5) << record.id << "  "
                  << std::left << std::setw(23)
                  << formatLocalTime(record.startedAtMs, record.utcOffsetSeconds)
                  << "  " << std::setw(6) << formatStatus(record.status)
                  << "  " << std::setw(9)
                  << formatDuration(record.finishedAtMs - record.startedAtMs)
                  << "  " << std::setw(timezoneWidth) << timezones[i]
                  << "  " << std::setw(directoryWidth) << directories[i]
                  << "  " << record.command << '\n';
    }
}
