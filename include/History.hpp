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
