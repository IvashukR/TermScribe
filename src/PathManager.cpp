#include "PathManager.hpp"
#include <cstdlib>
#include <iostream>
#include <pwd.h>
#include <unistd.h>

std::filesystem::path PathManager::getDataDir()
{
    const char* stdHome = std::getenv("HOME");
    if (!stdHome) {
        std::cerr << "[Error] HOME environment variable is not set. TermScribe cannot initialize.\n";
        std::exit(1);
    }
    
    std::filesystem::path dir;
    const char* xdgDataHome = std::getenv("XDG_DATA_HOME");

    if (xdgDataHome) {
        dir = std::filesystem::path(xdgDataHome) / "termscribe";
    } 
    else {
        dir = std::filesystem::path(stdHome) / ".local" / "share" / "termscribe";
    }
    std::error_code ec;
    if (std::filesystem::exists(dir)) {
        std::filesystem::create_directories(dir, ec);
        if(ec){
            std::cerr << "[Error] Failed to create data directory at " << dir << ": " << ec.message() << "\n";
            std::exit(1);
        }
    }

    return dir;
}

std::filesystem::path PathManager::getDatabasePath()
{
    return getDataDir() / "history.db";
}

std::filesystem::path PathManager::getShellConfigFile()
{
    const char* stdHome = std::getenv("HOME");
    if (!stdHome) {
        std::cerr << "[Error] HOME environment variable is not set. Cannot locate shell config.\n";
        std::exit(1);
    }

    std::filesystem::path homePath(stdHome);

    struct passwd* pw = getpwuid(getuid());
    if (pw && pw->pw_shell) {
        std::string shellPath(pw->pw_shell);

        if (shellPath.find("zsh") != std::string::npos) {
            return homePath / ".zshrc";
        }
        if (shellPath.find("bash") != std::string::npos) {
            return homePath / ".bashrc";
        }
    }
    std::filesystem::path bashrc = std::filesystem::path(stdHome) / ".bashrc";
    std::filesystem::path zshrc  = std::filesystem::path(stdHome) / ".zshrc";

    if (std::filesystem::exists(zshrc)) return zshrc;
    if (std::filesystem::exists(bashrc)) return bashrc;
        
    
    std::cerr << "[Error] No supported shell configuration found (.bashrc or .zshrc).\n";
    std::exit(1);
}
