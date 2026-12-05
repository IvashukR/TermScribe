#pragma once

#include <cstdint>
#include <string>

std::int64_t parseLocalTimestamp(const std::string& text);
std::string formatUtcOffset(std::int64_t offsetSeconds);
std::string formatLocalTime(std::int64_t milliseconds, std::int64_t offsetSeconds);
