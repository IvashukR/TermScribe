#include <exception>
#include <iostream>
#include <string>

#include "ShellCommandEvent.hpp"
#include "History.hpp"
#include "PathManager.hpp"
#include "Storage.hpp"
#include "CLI11.hpp"

namespace
{
int recordEvent(const ShellCommandEvent& event)
{
    Storage storage(PathManager::getDatabasePath());
    storage.insertEvent(event);
    return 0;
}

int printEnvironmentCheck()
{
    std::cout << "[TermScribe] Initializing PathManager checks...\n";
    std::filesystem::path dataDir = PathManager::ensureDataDir();
    std::cout << "  [OK] Data Directory:     " << dataDir << "\n";
    std::filesystem::path dbPath = PathManager::getDatabasePath();
    std::cout << "  [OK] Database Path:      " << dbPath << "\n";
    std::cout << "[TermScribe] Environment validated successfully!\n";
    return 0;
}
} // namespace

int main(int argc, char* argv[])
{
    try {
        ShellCommandEvent event;
        CLI::App app{"TermScribe"};
        app.set_help_flag("--help,-h", "Print this help message");

        CLI::App* record = app.add_subcommand("__record-event");
        record->group("");
        record->add_option("--status", event.status)->required()->check(CLI::Range(0, 255));
        record->add_option("--started-at", event.startedAt)->required();
        record->add_option("--finished-at", event.finishedAt)->required();
        record->add_option("--cwd-before", event.cwdBefore)->required();
        record->add_option("--cwd-after", event.cwdAfter)->required();
        record->add_option("command", event.command)->required();

        std::size_t historyLimit = 20;
        std::string at;
        std::string from;
        std::string to;
        CLI::App* history = app.add_subcommand("history", "Show recently recorded commands");
        history->add_option("--limit,-n", historyLimit, "Maximum number of commands")
            ->check(CLI::Range(std::size_t{1}, std::size_t{1000}))
            ->default_val(historyLimit);
        history->add_option("--at", at,
            "Find commands starting at YYYY-MM-DD HH:MM[:SS]");
        history->add_option("--from", from,
            "Find commands at or after this local time");
        history->add_option("--to", to,
            "Find commands before or at this local time");
        app.require_subcommand(0, 1);

        CLI11_PARSE(app, argc, argv);

        if (*record) return recordEvent(event);
        if (*history) {
            Storage storage(PathManager::getDatabasePath());
            printHistory(storage, historyLimit, at, from, to);
            return 0;
        }
        return argc == 1 ? printEnvironmentCheck() : 0;
    } catch (const std::exception& e) {
        std::cerr << "[Error] " << e.what() << '\n';
        return 1;
    }
}
