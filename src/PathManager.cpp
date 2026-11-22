#include "PathManager.hpp"
#include <cstdlib>
#include <stdexcept>

std::filesystem::path PathManager::ensureDataDir()
{
    const char* xdgDataHome = std::getenv("XDG_DATA_HOME");
    std::filesystem::path baseDir;

    if (xdgDataHome && *xdgDataHome != '\0') {
        baseDir = std::filesystem::path(xdgDataHome);
        if (!baseDir.is_absolute()) {
            throw std::runtime_error(
                "XDG_DATA_HOME must be an absolute path, but is set to '" +
                baseDir.string() + "'");
        }
    } else {
        const char* home = std::getenv("HOME");
        if (!home || *home == '\0') {
            throw std::runtime_error(
                "HOME is not set, and XDG_DATA_HOME is not set; "
                "cannot determine the data directory");
        }

        const std::filesystem::path homeDir(home);
        if (!homeDir.is_absolute()) {
            throw std::runtime_error(
                "HOME must be an absolute path, but is set to '" +
                homeDir.string() + "'");
        }
        baseDir = homeDir / ".local" / "share";
    }

    const std::filesystem::path dir = baseDir / "termscribe";
    std::filesystem::create_directories(dir);
    if (!std::filesystem::is_directory(dir)) {
        throw std::runtime_error(
            "TermScribe data path exists but is not a directory: '" + dir.string() + "'");
    }

    return dir;
}

std::filesystem::path PathManager::getDatabasePath()
{
    return ensureDataDir() / "history.db";
}
