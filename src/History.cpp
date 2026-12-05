#include "History.hpp"

#include <clocale>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <tabulate/table.hpp>

#include "TimeUtils.hpp"

namespace
{
std::string shortenPath(const std::string& path)
{
    const char* home = std::getenv("HOME");
    if (home && *home) {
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

std::string safeText(const std::string& value)
{
    std::string result;
    for (unsigned char character : value) {
        switch (character) {
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default:
            result += character < 0x20 || character == 0x7f
                ? '?'
                : static_cast<char>(character);
        }
    }
    return result;
}

bool useColors()
{
    return ::isatty(STDOUT_FILENO) && std::getenv("NO_COLOR") == nullptr;
}

std::string formatResult(const CommandRecord& record)
{
    return std::string(record.status == 0 ? "Success" : "Failed") +
        " (exit code " + std::to_string(record.status) + ")";
}

std::string formatDuration(std::int64_t duration)
{
    if (duration < 0) {
        return "Unknown";
    }
    if (duration < 1000) {
        return std::to_string(duration) + " ms";
    }

    std::ostringstream output;
    output << std::fixed << std::setprecision(duration < 10000 ? 2 : 1)
           << duration / 1000.0 << " s";
    return output.str();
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

    std::setlocale(LC_CTYPE, "");
    const bool colors = useColors();
    const char* titleColor = colors ? "\033[1;36m" : "";
    const char* successColor = colors ? "\033[1;32m" : "";
    const char* errorColor = colors ? "\033[1;31m" : "";
    const char* reset = colors ? "\033[0m" : "";
    std::cout << titleColor << "Recent commands" << reset
              << "  " << records.size() << " shown\n\n";

    for (const CommandRecord& record : records) {
        tabulate::Table details;
        details.add_row({"FIELD", "DETAILS"});
        details.add_row({"Started", formatLocalTime(record.startedAtMs, record.utcOffsetSeconds)});
        details.add_row({"Time zone", record.timezone + " " + formatUtcOffset(record.utcOffsetSeconds)});
        details.add_row({"Result", formatResult(record)});
        details.add_row({"Duration", formatDuration(record.finishedAtMs - record.startedAtMs)});
        details.add_row({"Directory before", safeText(shortenPath(record.cwdBefore))});
        details.add_row({"Directory after", safeText(shortenPath(record.cwdAfter))});
        details.add_row({"Command", "$ " + safeText(record.command)});
        details.format().multi_byte_characters(true).locale("");
        details.column(0).format().width(20);
        details.column(1).format().width(56);

        if (colors) {
            details.format().border_color(tabulate::Color::cyan);
            for (std::size_t column = 0; column < 2; ++column) {
                details[0][column].format()
                    .font_color(tabulate::Color::blue)
                    .font_style({tabulate::FontStyle::bold});
            }
            for (std::size_t row = 1; row < details.size(); ++row) {
                details[row][0].format()
                    .font_color(tabulate::Color::grey)
                    .font_style({tabulate::FontStyle::bold});
            }
            details[3][1].format()
                .font_color(record.status == 0
                    ? tabulate::Color::green
                    : tabulate::Color::red)
                .font_style({tabulate::FontStyle::bold});
            details[7][1].format()
                .font_color(tabulate::Color::cyan)
                    .font_style({tabulate::FontStyle::bold});
        }

        const char* statusColor = record.status == 0 ? successColor : errorColor;
        const char* status = record.status == 0 ? "SUCCESS" : "FAILED";
        std::cout << titleColor << '#' << record.id << reset << "  "
                  << statusColor << status << reset << '\n'
                  << details << "\n\n";
    }
}
