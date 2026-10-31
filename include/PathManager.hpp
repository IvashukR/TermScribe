#pragma once

#include <filesystem>

class PathManager
{
public:
    // Returns XDG-compliant data directory (~/.local/share/termscribe)
    static std::filesystem::path getDataDir();

    // Returns path to SQLite database (~/.local/share/termscribe/history.db)
    static std::filesystem::path getDatabasePath();

    // Returns absolute path to active shell configuration (~/.bashrc or ~/.zshrc)
    static std::filesystem::path getShellConfigFile();
};