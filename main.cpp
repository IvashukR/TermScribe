#include <algorithm>
#include <exception>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <unistd.h>

#include "ShellCommandEvent.hpp"
#include "History.hpp"
#include "PathManager.hpp"
#include "Storage.hpp"
#include "CLI11.hpp"

namespace
{
class TermScribeFormatter final : public CLI::Formatter
{
public:
    explicit TermScribeFormatter(bool useColors) : useColors_(useColors) {}

    std::string make_help(
        const CLI::App* app,
        std::string name,
        CLI::AppFormatMode mode) const override
    {
        std::string output = CLI::Formatter::make_help(app, std::move(name), mode);
        if (!useColors_) return output;

        std::string styled;
        std::size_t lineStart = 0;
        while (lineStart < output.size()) {
            const std::size_t lineEnd = output.find('\n', lineStart);
            const std::size_t length = lineEnd == std::string::npos
                ? output.size() - lineStart
                : lineEnd - lineStart;
            const std::string line = output.substr(lineStart, length);
            const bool heading = line.rfind("TermScribe - shell command history", 0) == 0 ||
                line.rfind("Usage:", 0) == 0 || line == "SUBCOMMANDS:" ||
                line == "OPTIONS:" || line == "POSITIONALS:" ||
                line == "Examples:";
            if (heading) styled += "\033[1;36m" + line + "\033[0m";
            else styled += line;
            if (lineEnd == std::string::npos) break;
            styled += '\n';
            lineStart = lineEnd + 1;
        }
        return styled;
    }

    std::string make_subcommand(const CLI::App* subcommand) const override
    {
        std::string output = CLI::Formatter::make_subcommand(subcommand);
        if (!useColors_) return output;

        const std::string name = subcommand->get_display_name(true);
        const std::size_t namePosition = output.find(name);
        if (namePosition != std::string::npos) {
            const std::string color = "\033[1;32m";
            output.insert(namePosition, color);
            output.insert(namePosition + name.size() + color.size(), "\033[0m");
        }
        return output;
    }

private:
    bool useColors_;
};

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

int clearHistory(bool skipConfirmation)
{
    if (!skipConfirmation) {
        std::cout << "This will permanently delete all commands saved by TermScribe. Continue? [y/N]: "
                  << std::flush;
        std::string answer;
        if (!std::getline(std::cin, answer) || (answer != "y" && answer != "Y" &&
            answer != "yes" && answer != "YES")) {
            std::cout << "Nothing was deleted.\n";
            return 0;
        }
    }

    Storage storage(PathManager::getDatabasePath());
    const std::int64_t deleted = storage.clearHistory();
    std::cout << "Cleared " << deleted << " recorded command"
              << (deleted == 1 ? "" : "s") << ".\n";
    return 0;
}

std::filesystem::path defaultBashHistoryPath()
{
    const char* historyFile = std::getenv("HISTFILE");
    if (historyFile && *historyFile) {
        return historyFile;
    }

    const char* home = std::getenv("HOME");
    if (!home || !*home) {
        throw std::runtime_error(
            "Cannot locate Bash history: set HISTFILE or HOME, or pass --file");
    }
    return std::filesystem::path(home) / ".bash_history";
}

int importBashHistory(
    const std::filesystem::path& historyPath,
    bool skipConfirmation)
{
    const std::filesystem::path sourcePath = std::filesystem::canonical(historyPath);
    const std::vector<BashHistoryEntry> entries = readBashHistory(sourcePath);
    if (entries.empty()) {
        std::cout << "No commands found in " << sourcePath << ".\n";
        return 0;
    }

    const std::size_t untimed = static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(),
        [](const BashHistoryEntry& entry) { return entry.timestampMs == 0; }));

    std::cout << "Bash history file: " << sourcePath << '\n'
              << "Commands found: " << entries.size() << '\n'
              << "Commands without timestamps: " << untimed << '\n'
              << "Bash history does not contain exit status or working directory; "
                 "those fields will be marked unknown.\n";
    if (untimed > 0) {
        std::cout << "Commands without timestamps will not appear in date-filtered "
                     "reports or daily activity.\n";
    }

    if (!skipConfirmation) {
        if (!isatty(STDIN_FILENO)) {
            throw std::runtime_error(
                "Import requires confirmation in a terminal; use --yes to confirm explicitly");
        }
        std::cout << "Import these commands? [y/N]: " << std::flush;
        std::string answer;
        if (!std::getline(std::cin, answer) ||
            (answer != "y" && answer != "Y" && answer != "yes" && answer != "YES")) {
            std::cout << "Nothing was imported.\n";
            return 0;
        }
    }

    Storage storage(PathManager::getDatabasePath());
    const std::size_t imported = storage.importBashHistory(sourcePath, entries);
    std::cout << "Imported " << imported << " command"
              << (imported == 1 ? "" : "s") << ".";
    if (imported < entries.size()) {
        std::cout << " Skipped " << entries.size() - imported
                  << " already imported command"
                  << (entries.size() - imported == 1 ? "" : "s") << ".";
    }
    std::cout << '\n';
    return 0;
}
} // namespace

int main(int argc, char* argv[])
{
    try {
        ShellCommandEvent event;
        CLI::App app{"TermScribe - shell command history"};
        app.name("termscribe");
        const bool useHelpColors = std::getenv("NO_COLOR") == nullptr &&
            isatty(STDOUT_FILENO) != 0;
        app.formatter(std::make_shared<TermScribeFormatter>(useHelpColors));
        app.set_help_flag("--help,-h", "Show this help message and exit");

        CLI::App* record = app.add_subcommand("__record-event");
        record->group("");
        record->add_option("--status", event.status)->required()->check(CLI::Range(0, 255));
        record->add_option("--started-at", event.startedAt)->required();
        record->add_option("--finished-at", event.finishedAt)->required();
        record->add_option("--cwd-before", event.cwdBefore)->required();
        record->add_option("--cwd-after", event.cwdAfter)->required();
        record->add_option("command", event.command)->required();

        std::string pickerQuery;
        CLI::App* picker = app.add_subcommand("__interactive-history");
        picker->group("");
        picker->add_option("QUERY", pickerQuery)->required();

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

        std::string searchText;
        std::size_t searchLimit = 20;
        std::string searchFrom;
        std::string searchTo;
        bool failedOnly = false;
        CLI::App* search = app.add_subcommand(
            "search", "Search recorded commands by text");
        search->add_option("TEXT", searchText, "Text contained in the command")
            ->required();
        search->add_option("--limit,-n", searchLimit, "Maximum number of results")
            ->check(CLI::Range(std::size_t{1}, std::size_t{1000}))
            ->default_val(searchLimit);
        search->add_option("--from", searchFrom,
            "Search commands at or after this local time");
        search->add_option("--to", searchTo,
            "Search commands before or at this local time");
        search->add_flag("--failed", failedOnly,
            "Only show commands that exited with an error");

        CLI::App* stats = app.add_subcommand(
            "stats", "Show command history statistics");

        std::string importFile;
        bool skipImportConfirmation = false;
        CLI::App* import = app.add_subcommand(
            "import", "Import commands from Bash history");
        import->add_option("--file,-f", importFile,
            "Bash history file (defaults to exported HISTFILE or ~/.bash_history)");
        import->add_flag("--yes,-y", skipImportConfirmation,
            "Import without asking for confirmation");

        bool skipClearConfirmation = false;
        CLI::App* clear = app.add_subcommand(
            "clear", "Delete all commands recorded by TermScribe");
        clear->add_flag("--yes,-y", skipClearConfirmation,
            "Delete without asking for confirmation");

        std::size_t failureLimit = 20;
        std::string failureFrom;
        std::string failureTo;
        CLI::App* failures = app.add_subcommand(
            "failures", "Show recently failed commands");
        failures->add_option("--limit,-n", failureLimit, "Maximum number of failures")
            ->check(CLI::Range(std::size_t{1}, std::size_t{1000}))
            ->default_val(failureLimit);
        failures->add_option("--from", failureFrom,
            "Show failures at or after this local time");
        failures->add_option("--to", failureTo,
            "Show failures before or at this local time");

        std::size_t activityDays = 14;
        CLI::App* activity = app.add_subcommand(
            "activity", "Show a daily command-activity bar chart");
        activity->add_option("--days,-d", activityDays, "Number of days to include")
            ->check(CLI::Range(std::size_t{1}, std::size_t{90}))
            ->default_val(activityDays);

        std::string helpCommand;
        CLI::App* help = app.add_subcommand(
            "help", "Show help for TermScribe or one command");
        help->add_option("COMMAND", helpCommand, "Command to show help for")
            ->expected(0, 1);

        app.require_subcommand(0, 1);
        app.footer(
            "Examples:\n"
            "  termscribe history --limit 50\n"
            "  termscribe search \"git commit\" --failed\n"
            "  termscribe failures --limit 10\n"
            "  termscribe import\n"
            "  termscribe clear\n"
            "  TERMSCRIBE_SKIP_RECORD=1 <command>");

        const std::string rootHelp = app.help();
        CLI11_PARSE(app, argc, argv);

        if (*help) {
            if (helpCommand.empty()) {
                std::cout << rootHelp;
                return 0;
            }

            for (const CLI::App* subcommand : app.get_subcommands(
                     [](const CLI::App* command) {
                         return !command->get_group().empty();
                     })) {
                if (subcommand->get_name() == helpCommand) {
                    std::cout << subcommand->help("termscribe");
                    return 0;
                }
            }

            std::cerr << "Unknown command: " << helpCommand
                      << "\nRun 'termscribe help' to see available commands.\n";
            return 2;
        }

        if (*record) return recordEvent(event);
        if (*picker) {
            Storage storage(PathManager::getDatabasePath());
            std::cout << interactiveHistorySearch(storage, pickerQuery);
            return 0;
        }
        if (*history) {
            Storage storage(PathManager::getDatabasePath());
            printHistory(storage, historyLimit, at, from, to);
            return 0;
        }
        if (*search) {
            Storage storage(PathManager::getDatabasePath());
            printSearch(storage, searchText, searchLimit, searchFrom, searchTo, failedOnly);
            return 0;
        }
        if (*stats) {
            Storage storage(PathManager::getDatabasePath());
            printStats(storage);
            return 0;
        }
        if (*import) {
            return importBashHistory(
                importFile.empty() ? defaultBashHistoryPath()
                                   : std::filesystem::path(importFile),
                skipImportConfirmation);
        }
        if (*clear) return clearHistory(skipClearConfirmation);
        if (*failures) {
            Storage storage(PathManager::getDatabasePath());
            printFailures(storage, failureLimit, failureFrom, failureTo);
            return 0;
        }
        if (*activity) {
            Storage storage(PathManager::getDatabasePath());
            printActivity(storage, activityDays);
            return 0;
        }
        return argc == 1 ? printEnvironmentCheck() : 0;
    } catch (const std::exception& e) {
        std::cerr << "[Error] " << e.what() << '\n';
        return 1;
    }
}
