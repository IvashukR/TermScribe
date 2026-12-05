# TermScribe

TermScribe records interactive Bash commands and provides a command-line
history browser.

## Install

The installer targets Linux/WSL with Bash, CMake, and a C++17 compiler.

From the project directory, run:

```bash
./install.sh
```

The installer builds TermScribe and installs it for the current user:

- executable: `~/.local/bin/termscribe`
- Bash integration: `~/.local/share/termscribe/termscribe.bash`
- Bash startup: adds a managed block to `~/.bashrc`

No `sudo` access is needed. Open a new Bash session, or load the configuration
in the current session:

```bash
source ~/.bashrc
```

Check the installation:

```bash
termscribe --help
termscribe history
```

Run `./install.sh` again to rebuild and update the installed files.

To run a command without saving that invocation to TermScribe:

```bash
TERMSCRIBE_SKIP_RECORD=1 <command>
```

For example:

```bash
TERMSCRIBE_SKIP_RECORD=1 curl https://example.com
```

To clear TermScribe's recorded history, run `termscribe clear`. The command
asks for confirmation before deleting entries.

## Uninstall

From the project directory, run:

```bash
./install.sh --uninstall
```

This removes the installed executable, Bash hook, and installer-managed block
from `~/.bashrc`. It does not delete the command history stored by TermScribe.
