#pragma once

#include <cstddef>
#include <string>

#include "Storage.hpp"

void printHistory(
    Storage& storage,
    std::size_t limit,
    const std::string& at,
    const std::string& from,
    const std::string& to);

void printSearch(
    Storage& storage,
    const std::string& text,
    std::size_t limit,
    const std::string& from,
    const std::string& to,
    bool failedOnly);

void printStats(Storage& storage);

void printFailures(
    Storage& storage,
    std::size_t limit,
    const std::string& from,
    const std::string& to);

void printActivity(Storage& storage, std::size_t days);

std::string interactiveHistorySearch(Storage& storage, std::string query);
