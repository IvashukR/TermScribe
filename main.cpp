#include <exception>
#include <iostream>
#include "PathManager.hpp"

int main()
{
    try {
        std::cout << "[TermScribe] Initializing PathManager checks...\n";
        std::filesystem::path dataDir = PathManager::ensureDataDir();
        std::cout << "  [OK] Data Directory:     " << dataDir << "\n";
        std::filesystem::path dbPath = PathManager::getDatabasePath();
        std::cout << "  [OK] Database Path:      " << dbPath << "\n";

        std::cout << "[TermScribe] Environment validated successfully!\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "[Error] " << e.what() << '\n';
        return 1;
    }
}