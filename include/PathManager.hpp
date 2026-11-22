#pragma once

#include <filesystem>

class PathManager
{
public:
    // Creates the data directory if needed and returns its path:
    // XDG_DATA_HOME/termscribe or ~/.local/share/termscribe.
    static std::filesystem::path ensureDataDir();

    // Returns the SQLite database path, creating the data directory if needed.
    static std::filesystem::path getDatabasePath();
};