#include <CLI/CLI.hpp>

#include <exception>
#include <iostream>

#include "CommandEvent.hpp"
#include "PathManager.hpp"

namespace
{
int recordEvent(const CommandEvent& event)
{
    std::cout << "command=" << event.command << '\n'
              << "status=" << event.status << '\n'
              << "started_at=" << event.startedAt << '\n'
              << "finished_at=" << event.finishedAt << '\n'
              << "cwd_before=" << event.cwdBefore << '\n'
              << "cwd_after=" << event.cwdAfter << '\n';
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
}

int main(int argc, char* argv[])
{
    try {
        CommandEvent event;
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
        app.require_subcommand(0, 1);

        CLI11_PARSE(app, argc, argv);

        if (*record) return recordEvent(event);
        return argc == 1 ? printEnvironmentCheck() : 0;
    } catch (const std::exception& e) {
        std::cerr << "[Error] " << e.what() << '\n';
        return 1;
    }
}