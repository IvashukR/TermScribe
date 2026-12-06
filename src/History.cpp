#include "History.hpp"

#include <algorithm>
#include <cerrno>
#include <clocale>
#include <cctype>
#include <ctime>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <termios.h>
#include <utility>
#include <vector>

#include <tabulate/table.hpp>

#include "TimeUtils.hpp"

#include <fcntl.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace
{
std::string safeText(const std::string& value);

class TerminalMode
{
public:
    explicit TerminalMode(int descriptor) : descriptor_(descriptor)
    {
        if (tcgetattr(descriptor_, &original_) != 0) {
            throw std::runtime_error("Cannot read terminal settings");
        }

        termios raw = original_;
        raw.c_lflag &= static_cast<tcflag_t>(~(ECHO | ICANON | IEXTEN));
        raw.c_iflag &= static_cast<tcflag_t>(~(IXON | ICRNL | INLCR));
        raw.c_oflag &= static_cast<tcflag_t>(~OPOST);
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        if (tcsetattr(descriptor_, TCSAFLUSH, &raw) != 0) {
            throw std::runtime_error("Cannot enable interactive terminal input");
        }
        active_ = true;
    }

    ~TerminalMode()
    {
        restore();
    }

    TerminalMode(const TerminalMode&) = delete;
    TerminalMode& operator=(const TerminalMode&) = delete;

    void restore()
    {
        if (active_) {
            tcsetattr(descriptor_, TCSAFLUSH, &original_);
            active_ = false;
        }
    }

private:
    int descriptor_;
    termios original_{};
    bool active_ = false;
};

class TerminalDescriptor
{
public:
    explicit TerminalDescriptor(int descriptor) : descriptor_(descriptor) {}
    ~TerminalDescriptor()
    {
        if (descriptor_ >= 0) {
            close(descriptor_);
        }
    }

    TerminalDescriptor(const TerminalDescriptor&) = delete;
    TerminalDescriptor& operator=(const TerminalDescriptor&) = delete;

    int get() const { return descriptor_; }

private:
    int descriptor_;
};

struct ScoredMatch
{
    CommandMatch match;
    int score = 0;
    bool sameDirectory = false;
};

std::string lowercase(const std::string& value)
{
    std::string result = value;
    std::transform(result.begin(), result.end(), result.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return result;
}

int fuzzyScore(const std::string& value, const std::string& query)
{
    const std::string command = lowercase(value);
    const std::string needle = lowercase(query);
    if (needle.empty()) {
        return 0;
    }

    const std::size_t position = command.find(needle);
    if (position == 0) {
        return 300000;
    }
    if (position != std::string::npos) {
        const bool atWordStart = position > 0 &&
            (command[position - 1] == ' ' || command[position - 1] == '/' ||
             command[position - 1] == '_' || command[position - 1] == '-' ||
             command[position - 1] == '.');
        return 200000 - static_cast<int>(std::min<std::size_t>(position, 100000)) +
            (atWordStart ? 1000 : 0);
    }

    std::size_t commandPosition = 0;
    std::size_t previousPosition = std::string::npos;
    int score = 100000;
    for (const char character : needle) {
        commandPosition = command.find(character, commandPosition);
        if (commandPosition == std::string::npos) {
            return -1;
        }

        score += 10;
        if (commandPosition == 0 ||
            command[commandPosition - 1] == ' ' ||
            command[commandPosition - 1] == '/' ||
            command[commandPosition - 1] == '_' ||
            command[commandPosition - 1] == '-' ||
            command[commandPosition - 1] == '.') {
            score += 20;
        }
        if (previousPosition != std::string::npos) {
            const std::size_t gap = commandPosition - previousPosition - 1;
            score += gap == 0 ? 15 : -static_cast<int>(std::min<std::size_t>(gap, 1000));
        } else {
            score -= static_cast<int>(std::min<std::size_t>(commandPosition, 1000));
        }
        previousPosition = commandPosition;
        ++commandPosition;
    }
    return score;
}

std::string displayCommand(const std::string& command, std::size_t width)
{
    const std::string safe = safeText(command);
    if (safe.size() <= width) {
        return safe;
    }
    if (width <= 3) {
        return safe.substr(0, width);
    }
    return safe.substr(0, width - 3) + "...";
}

std::vector<ScoredMatch> matchingCommands(
    const std::vector<CommandMatch>& commands,
    const std::string& query,
    const std::string& currentDirectory)
{
    std::vector<ScoredMatch> results;
    for (const CommandMatch& command : commands) {
        const int score = fuzzyScore(command.command, query);
        if (score >= 0) {
            results.push_back({
                command,
                score,
                !currentDirectory.empty() && command.cwdBefore == currentDirectory});
        }
    }
    if (!query.empty()) {
        std::stable_sort(results.begin(), results.end(),
            [](const ScoredMatch& left, const ScoredMatch& right) {
                if (left.score != right.score) {
                    return left.score > right.score;
                }
                if (left.sameDirectory != right.sameDirectory) {
                    return left.sameDirectory;
                }
                return left.match.runCount > right.match.runCount;
            });
    }
    return results;
}

void drawHistoryPicker(
    int terminalFd,
    const std::string& query,
    const std::vector<ScoredMatch>& matches,
    std::size_t selected,
    std::size_t scrollOffset,
    unsigned int rows,
    unsigned int columns,
    bool colors)
{
    std::ostringstream screen;
    const std::string cyan = colors ? "\033[1;36m" : "";
    const std::string blue = colors ? "\033[1;34m" : "";
    const std::string green = colors ? "\033[1;32m" : "";
    const std::string red = colors ? "\033[1;31m" : "";
    const std::string yellow = colors ? "\033[1;33m" : "";
    const std::string selectedStyle = colors ? "\033[1;30;46m" : "";
    const std::string reset = colors ? "\033[0m" : "";
    const std::size_t visibleRows = rows > 7 ? rows - 7 : 1;
    const std::size_t commandWidth = columns > 48 ? columns - 48 : 12;

    screen << "\033[H\033[2J"
           << cyan << "  TERMSCRIBE  /  COMMAND HISTORY" << reset
           << "\n  Find a command and insert it into your prompt."
           << "\n\n  " << blue << "Search:" << reset << "  "
           << (query.empty() ? "type a command or part of it" : query)
           << (colors ? "\033[5m \033[0m" : "_")
           << "\n  " << cyan
           << "------------------------------------------------------------"
           << reset << "\n\n  "
           << blue << "COMMANDS" << reset << "  "
           << matches.size() << (matches.size() == 1 ? " match" : " matches")
           << (query.empty()
                ? "  |  Recent first"
                : "  |  Best match, current folder, then most used")
           << "\n\n";

    if (matches.empty()) {
        screen << (query.empty()
            ? "  No commands recorded yet. Run a command in this shell first.\n"
            : "  No matches. Try a shorter search.\n");
    } else {
        const std::size_t end = std::min(matches.size(), scrollOffset + visibleRows);
        for (std::size_t index = scrollOffset; index < end; ++index) {
            const ScoredMatch& item = matches[index];
            const std::string status = item.match.status == kUnknownCommandStatus
                ? "N/A"
                : (item.match.status == 0 ? "OK" : "FAIL");
            const std::string statusColor = item.match.status == kUnknownCommandStatus
                ? yellow
                : (item.match.status == 0 ? green : red);
            const std::string marker = index == selected ? "  > " : "    ";
            std::ostringstream row;
            row << marker << std::left << std::setw(5) << status
                << ' ' << std::right << std::setw(4) << item.match.runCount << "x"
                << "   " << displayCommand(item.match.command, commandWidth);
            if (index == selected) {
                screen << selectedStyle << row.str() << reset << '\n';
            } else {
                screen << marker << statusColor << std::left << std::setw(5) << status
                       << reset << ' ' << yellow << std::right << std::setw(4)
                       << item.match.runCount << "x" << reset
                       << "   " << displayCommand(item.match.command, commandWidth)
                       << '\n';
            }
        }
    }

    if (matches.size() > visibleRows) {
        screen << "\n  Showing " << scrollOffset + 1 << '-'
               << std::min(matches.size(), scrollOffset + visibleRows)
               << " of " << matches.size() << " commands";
    }
    screen << "\n\n"
           << cyan << "  ↑ / ↓" << reset << " move   "
           << cyan << "Enter" << reset << " insert   "
           << cyan << "Esc" << reset << " cancel   "
           << cyan << "Ctrl+U" << reset << " clear, then type a new search\n";

    std::string output;
    const std::string frame = screen.str();
    output.reserve(frame.size() + rows);
    for (const char character : frame) {
        if (character == '\n') {
            output += "\r\n";
        } else {
            output += character;
        }
    }
    std::size_t offset = 0;
    while (offset < output.size()) {
        const ssize_t written = write(
            terminalFd, output.data() + offset, output.size() - offset);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            throw std::runtime_error("Failed to render the interactive history search");
        }
        offset += static_cast<std::size_t>(written);
    }
}

bool readByte(int descriptor, char& value)
{
    while (true) {
        const ssize_t result = read(descriptor, &value, 1);
        if (result == 1) {
            return true;
        }
        if (result < 0 && errno == EINTR) {
            continue;
        }
        return false;
    }
}

bool readArrowKey(int descriptor, char& direction)
{
    fd_set readSet;
    FD_ZERO(&readSet);
    FD_SET(descriptor, &readSet);
    timeval timeout{0, 50000};
    if (select(descriptor + 1, &readSet, nullptr, nullptr, &timeout) <= 0) {
        return false;
    }

    char second = 0;
    char third = 0;
    if (!readByte(descriptor, second) || second != '[' ||
        !readByte(descriptor, third)) {
        return false;
    }
    direction = third;
    return true;
}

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
    if (std::getenv("NO_COLOR") != nullptr) {
        return false;
    }
    return ::isatty(STDOUT_FILENO) ||
        (std::getenv("TERMSCRIBE_FORCE_COLOR") != nullptr &&
         std::string(std::getenv("TERMSCRIBE_FORCE_COLOR")) == "1");
}

std::string formatResult(const CommandRecord& record)
{
    if (record.status == kUnknownCommandStatus) {
        return "Unknown (imported from Bash history)";
    }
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

std::pair<std::int64_t, std::int64_t> parseTimeRange(
    const std::string& from,
    const std::string& to)
{
    const std::int64_t start = from.empty()
        ? std::numeric_limits<std::int64_t>::lowest()
        : parseLocalTimestamp(from);
    const std::int64_t end = to.empty()
        ? std::numeric_limits<std::int64_t>::max()
        : parseLocalTimestamp(to) + (to.size() == 16 ? 60 * 1000 : 1000);
    if (end <= start) {
        throw std::runtime_error("The --to time must be after --from time");
    }
    return {start, end};
}

struct CalendarDay
{
    std::string key;
    std::string label;
};

std::vector<CalendarDay> calendarDays(
    std::size_t days,
    std::int64_t& fromMs,
    std::int64_t& toMs)
{
    const std::time_t now = std::time(nullptr);
    std::tm firstDay{};
    if (!localtime_r(&now, &firstDay)) {
        throw std::runtime_error("Failed to determine the local date for activity report");
    }

    firstDay.tm_hour = 0;
    firstDay.tm_min = 0;
    firstDay.tm_sec = 0;
    firstDay.tm_mday -= static_cast<int>(days - 1);
    firstDay.tm_isdst = -1;
    const std::time_t start = std::mktime(&firstDay);
    if (start == static_cast<std::time_t>(-1)) {
        throw std::runtime_error("Failed to calculate the activity date range");
    }

    fromMs = static_cast<std::int64_t>(start) * 1000;
    toMs = static_cast<std::int64_t>(now) * 1000 + 1000;

    std::vector<CalendarDay> result;
    result.reserve(days);
    std::time_t current = start;
    for (std::size_t i = 0; i < days; ++i) {
        std::tm local{};
        if (!localtime_r(&current, &local)) {
            throw std::runtime_error("Failed to format an activity date");
        }
        char key[16]{};
        char label[32]{};
        if (std::strftime(key, sizeof(key), "%Y-%m-%d", &local) == 0 ||
            std::strftime(label, sizeof(label), "%a %d %b", &local) == 0) {
            throw std::runtime_error("Failed to format an activity date");
        }
        result.push_back({key, label});

        local.tm_mday += 1;
        local.tm_hour = 0;
        local.tm_min = 0;
        local.tm_sec = 0;
        local.tm_isdst = -1;
        current = std::mktime(&local);
        if (current == static_cast<std::time_t>(-1) && i + 1 < days) {
            throw std::runtime_error("Failed to advance the activity date range");
        }
    }
    return result;
}

void printRecords(
    const std::vector<CommandRecord>& records,
    const std::string& title,
    const std::string& emptyMessage)
{
    if (records.empty()) {
        std::cout << emptyMessage << '\n';
        return;
    }

    std::setlocale(LC_CTYPE, "");
    const bool colors = useColors();
    const char* titleColor = colors ? "\033[1;36m" : "";
    const char* successColor = colors ? "\033[1;32m" : "";
    const char* errorColor = colors ? "\033[1;31m" : "";
    const char* reset = colors ? "\033[0m" : "";
    std::cout << titleColor << title << reset
              << "  " << records.size() << " shown\n\n";

    for (const CommandRecord& record : records) {
        tabulate::Table details;
        details.add_row({"FIELD", "DETAILS"});
        details.add_row({
            "Started",
            record.startedAtMs > 0
                ? formatLocalTime(record.startedAtMs, record.utcOffsetSeconds)
                : "Unknown (not in Bash history)"});
        details.add_row({
            "Time zone",
            record.startedAtMs > 0
                ? record.timezone + " " + formatUtcOffset(record.utcOffsetSeconds)
                : "Unknown"});
        details.add_row({"Result", formatResult(record)});
        details.add_row({
            "Duration",
            record.status == kUnknownCommandStatus
                ? "Unknown"
                : formatDuration(record.finishedAtMs - record.startedAtMs)});
        details.add_row({
            "Directory before",
            record.cwdBefore.empty()
                ? "Unknown (not in Bash history)"
                : safeText(shortenPath(record.cwdBefore))});
        details.add_row({
            "Directory after",
            record.cwdAfter.empty()
                ? "Unknown (not in Bash history)"
                : safeText(shortenPath(record.cwdAfter))});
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
            if (record.status == kUnknownCommandStatus) {
                details[3][1].format()
                    .font_color(tabulate::Color::yellow)
                    .font_style({tabulate::FontStyle::bold});
            } else {
                details[3][1].format()
                    .font_color(record.status == 0
                        ? tabulate::Color::green
                        : tabulate::Color::red)
                    .font_style({tabulate::FontStyle::bold});
            }
            details[7][1].format()
                .font_color(tabulate::Color::cyan)
                .font_style({tabulate::FontStyle::bold});
        }

        const char* statusColor = record.status == kUnknownCommandStatus
            ? (colors ? "\033[1;33m" : "")
            : (record.status == 0 ? successColor : errorColor);
        const char* status = record.status == kUnknownCommandStatus
            ? "IMPORTED"
            : (record.status == 0 ? "SUCCESS" : "FAILED");
        std::cout << titleColor << '#' << record.id << reset << "  "
                  << statusColor << status << reset << '\n'
                  << details << "\n\n";
    }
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
        const auto range = parseTimeRange(from, to);
        records = storage.eventsBetween(range.first, range.second, limit);
    } else {
        records = storage.recentEvents(limit);
    }

    printRecords(records, "Recent commands", "No recorded commands yet.");
}

void printSearch(
    Storage& storage,
    const std::string& text,
    std::size_t limit,
    const std::string& from,
    const std::string& to,
    bool failedOnly)
{
    if (text.empty()) {
        throw std::runtime_error("Search text must not be empty");
    }
    const auto range = parseTimeRange(from, to);
    const auto records = storage.searchEvents(
        text, range.first, range.second, limit, failedOnly);
    printRecords(records, "Search results", "No matching commands found.");
}

void printStats(Storage& storage)
{
    const CommandStats stats = storage.commandStats();
    const bool colors = useColors();
    tabulate::Table summary;
    summary.add_row({"METRIC", "VALUE"});
    summary.add_row({"Total commands", std::to_string(stats.total)});
    summary.add_row({"Successful", std::to_string(stats.successful)});
    summary.add_row({"Failed", std::to_string(stats.failed)});
    summary.add_row({"Unknown result", std::to_string(stats.unknown)});
    summary.add_row({
        "Average duration",
        stats.successful + stats.failed == 0
            ? "N/A"
            : formatDuration(stats.averageDurationMs)});

    std::ostringstream successRate;
    if (stats.successful + stats.failed == 0) {
        successRate << "N/A";
    } else {
        successRate << std::fixed << std::setprecision(1)
                    << 100.0 * static_cast<double>(stats.successful) /
                        static_cast<double>(stats.successful + stats.failed)
                    << '%';
    }
    summary.add_row({"Success rate", successRate.str()});
    summary.format().multi_byte_characters(true).locale("");
    summary.column(0).format().width(22);
    summary.column(1).format().width(18);

    tabulate::Table popular;
    popular.add_row({"COMMAND", "RUNS"});
    for (const auto& entry : stats.mostUsedCommands) {
        popular.add_row({safeText(entry.first), std::to_string(entry.second)});
    }
    if (stats.mostUsedCommands.empty()) {
        popular.add_row({"No commands recorded", "0"});
    }
    popular.format().multi_byte_characters(true).locale("");
    popular.column(0).format().width(56);
    popular.column(1).format().width(8);

    if (colors) {
        for (tabulate::Table* table : {&summary, &popular}) {
            table->format().border_color(tabulate::Color::cyan);
            for (std::size_t column = 0; column < 2; ++column) {
                (*table)[0][column].format()
                    .font_color(tabulate::Color::blue)
                    .font_style({tabulate::FontStyle::bold});
            }
        }
        summary[2][1].format()
            .font_color(tabulate::Color::green)
            .font_style({tabulate::FontStyle::bold});
        summary[3][1].format()
            .font_color(tabulate::Color::red)
            .font_style({tabulate::FontStyle::bold});
    }

    std::cout << "Command statistics\n\n"
              << summary << "\n\nMost used commands\n"
              << popular << '\n';
}

void printFailures(
    Storage& storage,
    std::size_t limit,
    const std::string& from,
    const std::string& to)
{
    const auto range = parseTimeRange(from, to);
    const auto records = storage.searchEvents("", range.first, range.second, limit, true);
    printRecords(records, "Failed commands", "No failed commands found.");
}

void printActivity(Storage& storage, std::size_t days)
{
    if (days < 1 || days > 90) {
        throw std::runtime_error("Activity range must be between 1 and 90 days");
    }

    std::int64_t fromMs = 0;
    std::int64_t toMs = 0;
    const std::vector<CalendarDay> dates = calendarDays(days, fromMs, toMs);
    const std::vector<DailyActivity> activity = storage.dailyActivity(fromMs, toMs);
    std::map<std::string, DailyActivity> byDate;
    std::int64_t total = 0;
    for (const DailyActivity& day : activity) {
        byDate.emplace(day.date, day);
        total += day.total;
    }

    std::int64_t maximum = 0;
    for (const DailyActivity& day : activity) {
        maximum = std::max(maximum, day.total);
    }
    const std::int64_t commandsPerBlock = std::max<std::int64_t>(
        1, (maximum + 19) / 20);

    tabulate::Table table;
    table.add_row({"DAY", "ACTIVITY", "COMMANDS", "SUCCESSFUL", "FAILED", "UNKNOWN"});
    for (const CalendarDay& date : dates) {
        const auto found = byDate.find(date.key);
        const DailyActivity day = found == byDate.end()
            ? DailyActivity{date.key, 0, 0, 0, 0}
            : found->second;
        const std::int64_t barLength = day.total == 0
            ? 0
            : (day.total + commandsPerBlock - 1) / commandsPerBlock;
        const std::string bar = barLength == 0
            ? "-"
            : std::string(static_cast<std::size_t>(barLength), '#');
        table.add_row({
            date.label,
            bar,
            std::to_string(day.total),
            std::to_string(day.successful),
            std::to_string(day.failed),
            std::to_string(day.unknown)});
    }

    table.format().multi_byte_characters(true).locale("");
    table.column(0).format().width(14);
    table.column(1).format().width(20);
    table.column(2).format().width(10);
    table.column(3).format().width(12);
    table.column(4).format().width(8);
    const bool colors = useColors();
    if (colors) {
        table.format().border_color(tabulate::Color::cyan);
        for (std::size_t column = 0; column < 5; ++column) {
            table[0][column].format()
                .font_color(tabulate::Color::blue)
                .font_style({tabulate::FontStyle::bold});
        }
        for (std::size_t row = 1; row < table.size(); ++row) {
            table[row][1].format()
                .font_color(tabulate::Color::green)
                .font_style({tabulate::FontStyle::bold});
            table[row][3].format()
                .font_color(tabulate::Color::green)
                .font_style({tabulate::FontStyle::bold});
            table[row][4].format()
                .font_color(tabulate::Color::red)
                .font_style({tabulate::FontStyle::bold});
        }
    }

    std::cout << "Command activity — last " << days << " days\n"
              << "Scale: 1 # ≈ " << commandsPerBlock
              << (commandsPerBlock == 1 ? " command" : " commands")
              << "; exact counts are shown in the table.\n\n";
    if (total == 0) {
        std::cout << "No command activity recorded in this period.\n\n";
    } else {
    }
    std::cout << table << "\nTotal commands: " << total << '\n';
}

std::string interactiveHistorySearch(Storage& storage, std::string query)
{
    const std::vector<CommandMatch> commands = storage.uniqueCommands();
    TerminalDescriptor terminal(open("/dev/tty", O_RDWR));
    const int terminalFd = terminal.get();
    if (terminalFd < 0) {
        throw std::runtime_error("Interactive history search requires a terminal");
    }

    TerminalMode mode(terminalFd);
    const char* enterScreen = "\033[?1049h\033[?25l";
    if (write(terminalFd, enterScreen, std::char_traits<char>::length(enterScreen)) < 0) {
        throw std::runtime_error("Failed to open the interactive history screen");
    }

    struct ScreenGuard
    {
        int descriptor;
        ~ScreenGuard()
        {
            constexpr char exitScreen[] = "\033[?25h\033[?1049l";
            write(descriptor, exitScreen, sizeof(exitScreen) - 1);
        }
    } screenGuard{terminalFd};

    winsize size{};
    if (ioctl(terminalFd, TIOCGWINSZ, &size) != 0 || size.ws_col == 0 || size.ws_row == 0) {
        size.ws_col = 80;
        size.ws_row = 24;
    }
    const bool colors = std::getenv("NO_COLOR") == nullptr;
    const char* shellDirectory = std::getenv("PWD");
    char currentDirectoryBuffer[4096]{};
    const std::string currentDirectory =
        shellDirectory && shellDirectory[0] == '/'
            ? shellDirectory
            : (getcwd(currentDirectoryBuffer, sizeof(currentDirectoryBuffer))
                ? currentDirectoryBuffer
                : "");
    std::vector<ScoredMatch> matches =
        matchingCommands(commands, query, currentDirectory);
    std::size_t selected = 0;
    std::size_t scrollOffset = 0;
    bool done = false;
    std::string result;

    while (!done) {
        const std::size_t visibleRows = size.ws_row > 7 ? size.ws_row - 7 : 1;
        if (matches.empty()) {
            selected = 0;
            scrollOffset = 0;
        } else {
            selected = std::min(selected, matches.size() - 1);
            if (selected < scrollOffset) {
                scrollOffset = selected;
            } else if (selected >= scrollOffset + visibleRows) {
                scrollOffset = selected - visibleRows + 1;
            }
        }

        drawHistoryPicker(
            terminalFd, query, matches, selected, scrollOffset,
            size.ws_row, size.ws_col, colors);

        char key = 0;
        if (!readByte(terminalFd, key)) {
            throw std::runtime_error("Failed to read interactive history input");
        }

        if (key == '\r' || key == '\n') {
            if (!matches.empty()) {
                result = matches[selected].match.command;
            }
            done = true;
        } else if (key == 3 || key == 27) {
            if (key == 27) {
                char direction = 0;
                if (readArrowKey(terminalFd, direction)) {
                    if (direction == 'A' && selected > 0) {
                        --selected;
                    } else if (direction == 'B' && selected + 1 < matches.size()) {
                        ++selected;
                    }
                    continue;
                }
            }
            done = true;
        } else if (key == 4) {
            done = true;
        } else if (key == 21) {
            query.clear();
            selected = 0;
            matches = matchingCommands(commands, query, currentDirectory);
        } else if (key == 127 || key == 8) {
            if (!query.empty()) {
                query.pop_back();
                while (!query.empty() &&
                       (static_cast<unsigned char>(query.back()) & 0xC0) == 0x80) {
                    query.pop_back();
                }
                selected = 0;
                matches = matchingCommands(commands, query, currentDirectory);
            }
        } else if (key >= 0x20 && key != 0x7f) {
            query.push_back(key);
            selected = 0;
            matches = matchingCommands(commands, query, currentDirectory);
        }
    }

    mode.restore();
    return result;
}
