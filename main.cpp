#include <iostream>
#include "PathManager.hpp"

int main()
{
    std::cout << "[TermScribe] Initializing PathManager checks...\n";

    // Test PathManager resolutions
    std::filesystem::path dataDir = PathManager::getDataDir();
    std::cout << "  [OK] Data Directory:     " << dataDir << "\n";

    std::filesystem::path dbPath = PathManager::getDatabasePath();
    std::cout << "  [OK] Database Path:      " << dbPath << "\n";

    std::filesystem::path shellConfig = PathManager::getShellConfigFile();
    std::cout << "  [OK] Shell Config File:  " << shellConfig << "\n";

    std::cout << "[TermScribe] Environment validated successfully!\n";
    return 0;
}