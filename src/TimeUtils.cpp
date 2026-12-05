#include "TimeUtils.hpp"

#include <ctime>
#include <iomanip>
#include <regex>
#include <sstream>
#include <stdexcept>

std::int64_t parseLocalTimestamp(const std::string& text)
{
    static const std::regex pattern(
        R"(^([0-9]{4})-([0-9]{2})-([0-9]{2})[ T]([0-9]{2}):([0-9]{2})(:([0-9]{2}))?$)");
    std::smatch match;
    if (!std::regex_match(text, match, pattern)) {
        throw std::runtime_error(
            "Invalid time '" + text + "'. Use YYYY-MM-DD HH:MM[:SS]");
    }

    const int year = std::stoi(match[1].str());
    const int month = std::stoi(match[2].str());
    const int day = std::stoi(match[3].str());
    const int hour = std::stoi(match[4].str());
    const int minute = std::stoi(match[5].str());
    const int second = match[7].matched ? std::stoi(match[7].str()) : 0;

    if (month < 1 || month > 12 || day < 1 || hour > 23 || minute > 59 || second > 59) {
        throw std::runtime_error("Invalid calendar time '" + text + "'");
    }

    std::tm probe{};
    probe.tm_year = year - 1900;
    probe.tm_mon = month - 1;
    probe.tm_mday = day;
    probe.tm_hour = 12;
    probe.tm_isdst = -1;
    const std::time_t probeEpoch = std::mktime(&probe);
    if (probeEpoch == static_cast<std::time_t>(-1)) {
        throw std::runtime_error("Invalid calendar time '" + text + "'");
    }

    std::tm probeNormalized{};
    localtime_r(&probeEpoch, &probeNormalized);
    if (probeNormalized.tm_mon != month - 1 || probeNormalized.tm_mday != day) {
        throw std::runtime_error("Invalid calendar time '" + text + "'");
    }

    std::tm local{};
    local.tm_year = year - 1900;
    local.tm_mon = month - 1;
    local.tm_mday = day;
    local.tm_hour = hour;
    local.tm_min = minute;
    local.tm_sec = second;
    local.tm_isdst = -1;

    std::time_t epoch = std::mktime(&local);
    if (epoch == static_cast<std::time_t>(-1)) {
        throw std::runtime_error("Cannot convert time '" + text + "' for the local timezone");
    }

    std::tm normalized{};
    if (!localtime_r(&epoch, &normalized) ||
        normalized.tm_year != local.tm_year || normalized.tm_mon != local.tm_mon ||
        normalized.tm_mday != local.tm_mday || normalized.tm_hour != local.tm_hour ||
        normalized.tm_min != local.tm_min || normalized.tm_sec != local.tm_sec) {
        throw std::runtime_error("Invalid calendar time '" + text + "'");
    }

    return static_cast<std::int64_t>(epoch) * 1000;
}

std::string formatUtcOffset(std::int64_t offsetSeconds)
{
    const char sign = offsetSeconds >= 0 ? '+' : '-';
    const std::int64_t absolute = offsetSeconds >= 0 ? offsetSeconds : -offsetSeconds;

    std::ostringstream output;
    output << "UTC" << sign << std::setw(2) << std::setfill('0')
           << absolute / 3600 << ':' << std::setw(2) << (absolute % 3600) / 60
           << std::setfill(' ');
    return output.str();
}

std::string formatLocalTime(std::int64_t milliseconds, std::int64_t offsetSeconds)
{
    const std::time_t seconds = milliseconds / 1000 + offsetSeconds;
    std::tm local{};
    gmtime_r(&seconds, &local);

    char buffer[32];
    if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &local) == 0) {
        return "unknown time";
    }

    std::ostringstream output;
    output << buffer << '.' << std::setfill('0') << std::setw(3)
           << (milliseconds % 1000 + (milliseconds < 0 ? 1000 : 0))
           << std::setfill(' ');
    return output.str();
}
