#!/usr/bin/env bash
set -euo pipefail

readonly INSTALL_MARKER_START='# >>> TermScribe >>>'
readonly INSTALL_MARKER_END='# <<< TermScribe <<<'
readonly INSTALL_DIR="${HOME}/.local"
readonly BIN_PATH="${INSTALL_DIR}/bin/termscribe"
readonly HOOK_DIR="${INSTALL_DIR}/share/termscribe"
readonly HOOK_PATH="${HOOK_DIR}/termscribe.bash"
readonly BASHRC="${HOME}/.bashrc"
readonly SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
readonly BUILD_DIR="${SCRIPT_DIR}/build"

usage()
{
    cat <<'EOF'
TermScribe user installer

Usage:
  ./install.sh             Build and install TermScribe for the current user
  ./install.sh --uninstall Remove the executable and Bash integration
  ./install.sh --help      Show this help

The install is user-local: ~/.local/bin and ~/.local/share/termscribe.
It does not require sudo and does not delete your recorded command history.
EOF
}

remove_bashrc_block()
{
    local output_file=$1
    if [[ -f $BASHRC ]]; then
        awk -v start="$INSTALL_MARKER_START" -v end="$INSTALL_MARKER_END" '
            $0 == start { skipping = 1; next }
            $0 == end { skipping = 0; next }
            !skipping { print }
        ' "$BASHRC" > "$output_file"
    else
        : > "$output_file"
    fi
}

update_bashrc()
{
    local mode=install
    [[ ${1:-} == remove ]] && mode=remove

    mkdir -p -- "$HOME"
    local output_file
    output_file=$(mktemp "${BASHRC}.termscribe.XXXXXX")
    remove_bashrc_block "$output_file"

    if [[ $mode == install ]]; then
        if [[ -s $output_file ]]; then
            printf '\n' >> "$output_file"
        fi
        cat >> "$output_file" <<'EOF'
# >>> TermScribe >>>
case ":$PATH:" in
    *":$HOME/.local/bin:"*) ;;
    *) export PATH="$HOME/.local/bin:$PATH" ;;
esac
if [[ -r "$HOME/.local/share/termscribe/termscribe.bash" ]]; then
    source "$HOME/.local/share/termscribe/termscribe.bash"
fi
# <<< TermScribe <<<
EOF
    fi

    if [[ -f $BASHRC ]]; then
        chmod --reference="$BASHRC" "$output_file"
    else
        chmod 644 "$output_file"
    fi
    mv -- "$output_file" "$BASHRC"
}

uninstall()
{
    update_bashrc remove
    rm -f -- "$BIN_PATH" "$HOOK_PATH"
    printf 'TermScribe was uninstalled. Your recorded history was kept.\n'
}

install_term_scribe()
{
    if ! command -v cmake >/dev/null 2>&1; then
        printf 'Error: CMake is required to build TermScribe.\n' >&2
        exit 1
    fi

    if ! command -v c++ >/dev/null 2>&1; then
        printf 'Error: a C++ compiler (c++) is required to build TermScribe.\n' >&2
        exit 1
    fi

    cmake -S "$SCRIPT_DIR" -B "$BUILD_DIR"
    cmake --build "$BUILD_DIR" --target termscribe

    if [[ ! -x $BUILD_DIR/termscribe ]]; then
        printf 'Error: build completed without producing build/termscribe.\n' >&2
        exit 1
    fi

    mkdir -p -- "$INSTALL_DIR/bin" "$HOOK_DIR"
    install -m 755 -- "$BUILD_DIR/termscribe" "$BIN_PATH"
    install -m 644 -- "$SCRIPT_DIR/shell/bash/termscribe.bash" "$HOOK_PATH"
    update_bashrc

    printf 'TermScribe installed successfully.\n'
    printf '  Command: %s\n' "$BIN_PATH"
    printf '  Bash hook: %s\n' "$HOOK_PATH"
    printf 'Open a new Bash session, or run: source %q\n' "$BASHRC"
    printf 'Try: termscribe --help\n'
}

case ${1:-} in
    '')
        install_term_scribe
        ;;
    --uninstall)
        uninstall
        ;;
    --help|-h)
        usage
        ;;
    *)
        usage >&2
        exit 2
        ;;
esac
