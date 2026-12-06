# TermScribe

**A searchable command history for interactive Bash.**

TermScribe records commands together with their exit status, timestamps, and
working directories. Browse recent commands, search past commands, or reopen a
match in your shell without executing it.

> TermScribe stores its own history database. It does not replace or clean
> Bash's native history.

## Features

- Record commands from interactive Bash sessions.
- Search recorded commands by text, time range, and success/failure status.
- Open a searchable history picker with **Ctrl+R**. Type to filter, use the
  arrow keys to select, press **Enter** to put a command on the prompt, or
  **Esc** to cancel. Search supports fuzzy matches and ranks equally relevant
  commands across the full recorded history by the current directory and how
  often they were run. The selected command is not run automatically.
- Clear the picker query with **Ctrl+U**.
- View recent failures, usage statistics, and daily activity.
- Import existing commands from a Bash history file, with confirmation and
  duplicate protection.
- Skip recording an individual command explicitly.
- Clear TermScribe's stored history with a confirmation prompt.

## Requirements

- Linux or WSL
- Bash
- CMake
- A C++17-compatible compiler

The installer builds from source and does not require `sudo`.

## Install

Clone the repository and run the installer:

```bash
git clone https://github.com/IvashukR/termscribe.git
cd termscribe
./install.sh
```

The installer builds TermScribe and installs it for the current user:

| Component | Location |
| --- | --- |
| CLI executable | `~/.local/bin/termscribe` |
| Bash integration | `~/.local/share/termscribe/termscribe.bash` |
| Recorded history | `$XDG_DATA_HOME/termscribe/history.db`, or `~/.local/share/termscribe/history.db` by default |

It adds a managed block to `~/.bashrc` to add `~/.local/bin` to `PATH` and
load the Bash integration. Open a new Bash session, or apply the configuration
now:

```bash
source ~/.bashrc
```

Check that the command is available:

```bash
termscribe --help
termscribe history
```

Running `./install.sh` again rebuilds and updates the installed files.

## Usage

Show available commands:

```bash
termscribe help
termscribe help search
```

Browse and search recorded commands:

```bash
termscribe history --limit 50
termscribe search "git commit"
termscribe search "cmake" --failed
termscribe failures --limit 10
```

Import commands from the default Bash history file (an exported `$HISTFILE`,
or `~/.bash_history`). If your shell uses a custom, non-exported `HISTFILE`,
pass it explicitly with `--file`. TermScribe shows a preview and asks before
importing:

```bash
termscribe import
```

Choose a different history file with `--file`. Use `--yes` only when you
intentionally want to skip the confirmation:

```bash
termscribe import --file ~/backups/bash_history
termscribe import --yes
```

Bash history contains command text and may contain private data. Review the
source file before importing. Imported commands are marked with unknown exit
status and working directory because Bash history does not store those values.
If the file has no timestamps, imported entries have unknown dates and are
excluded from date-filtered reports and daily activity. Re-importing the same
file skips entries already imported from it.

View activity and statistics:

```bash
termscribe stats
termscribe activity --days 14
```

Delete all commands stored by TermScribe. The command asks before deleting:

```bash
termscribe clear
```

### Skip one command

Prefix a command with `TERMSCRIBE_SKIP_RECORD=1` to keep that invocation out
of TermScribe's database:

```bash
TERMSCRIBE_SKIP_RECORD=1 curl https://example.com
```

This only affects TermScribe. Bash may still save the command in its own
history.

## Uninstall

From the cloned project directory, run:

```bash
./install.sh --uninstall
```

This removes the installed executable, Bash integration, and installer-managed
block from `~/.bashrc`. It intentionally keeps the recorded history database.

### Command history

![TermScribe command history](docs/images/history.png)

### Interactive search

![TermScribe Ctrl+R history search](docs/images/picker.png)

## Build manually

If you prefer not to use the installer:

```bash
cmake -S . -B build
cmake --build build --target termscribe
```

The executable will be at `build/termscribe`. To enable Bash recording for the
current session, source the hook:

```bash
source shell/bash/termscribe.bash
```

## Notes

- **Ctrl+R replaces Bash's default reverse history search** in the configured
  Bash keymaps while the TermScribe integration is loaded.
- TermScribe's database is separate from Bash history. Clearing or skipping
  commands in TermScribe does not clear or modify Bash's history.
- The project currently targets interactive Bash on Linux/WSL; other shells
  and operating systems are not supported by the installer.
