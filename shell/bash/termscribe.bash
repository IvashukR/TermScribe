if [[ $- != *i* ]]; then
    return 0
fi

_termscribe_bind_history_search()
{
    bind -m emacs-standard -x '"\C-r": _termscribe_history_search' &&
        bind -m emacs-meta -x '"\C-r": _termscribe_history_search' &&
        bind -m emacs-ctlx -x '"\C-r": _termscribe_history_search' &&
        bind -m vi-insert -x '"\C-r": _termscribe_history_search' &&
        bind -m vi-command -x '"\C-r": _termscribe_history_search' &&
        bind -m vi-move -x '"\C-r": _termscribe_history_search' &&
        bind -x '"\C-r": _termscribe_history_search'
}

if [[ ${_termscribe_loaded:-0} == 1 ]]; then
    if declare -F _termscribe_history_search >/dev/null; then
        _termscribe_bind_history_search
    fi
    return 0
fi

if [[ -z ${TERMSCRIBE_BIN:-} ]]; then
    TERMSCRIBE_BIN=$(type -P termscribe 2>/dev/null) || TERMSCRIBE_BIN=""
fi

if [[ -z ${TERMSCRIBE_BIN:-} ]]; then
    _termscribe_script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P) || _termscribe_script_dir=""
    if [[ -n $_termscribe_script_dir ]]; then
        if [[ -x $_termscribe_script_dir/../../bin/termscribe ]]; then
            TERMSCRIBE_BIN="$_termscribe_script_dir/../../bin/termscribe"
        fi
    fi
    if [[ -z ${TERMSCRIBE_BIN:-} && -n $_termscribe_script_dir ]]; then
        _termscribe_repo_root=$(cd -- "$_termscribe_script_dir/../.." && pwd -P) || _termscribe_repo_root=""
        if [[ -n $_termscribe_repo_root && -x $_termscribe_repo_root/build/termscribe ]]; then
            TERMSCRIBE_BIN="$_termscribe_repo_root/build/termscribe"
        fi
        unset _termscribe_repo_root
    fi
    unset _termscribe_script_dir
fi

if [[ -z ${TERMSCRIBE_BIN:-} || ! -x $TERMSCRIBE_BIN ]]; then
    printf '[TermScribe] Executable termscribe not found. Build it or set TERMSCRIBE_BIN.\n' >&2
    return 1
fi

set -o history 2>/dev/null || true

_termscribe_loaded=1

_termscribe_cmd_active=0
_termscribe_can_capture=0
_termscribe_in_hook=0

_termscribe_last_hist_num=""
_termscribe_cmd=""
_termscribe_started_at=""
_termscribe_cwd_before=""
_termscribe_skipped_command=0

_termscribe_now()
{
    if [[ -n ${EPOCHREALTIME:-} ]]; then
        printf '%s' "$EPOCHREALTIME"
    else
        date +%s
    fi
}

_termscribe_get_hist_num()
{
    local raw_entry=""
    local trimmed=""
    raw_entry=$(HISTTIMEFORMAT= builtin history 1 2>/dev/null) || raw_entry=""
    trimmed="${raw_entry#"${raw_entry%%[![:space:]]*}"}"
    if [[ -n $trimmed ]]; then
        printf '%s' "${trimmed%%[[:space:]]*}"
    fi
}

_termscribe_get_cmd()
{
    local raw_entry=""
    local trimmed=""
    local hist_num=""
    local cmd_text=""

    raw_entry=$(HISTTIMEFORMAT= builtin history 1 2>/dev/null) || raw_entry=""
    trimmed="${raw_entry#"${raw_entry%%[![:space:]]*}"}"

    if [[ -n $trimmed ]]; then
        hist_num="${trimmed%%[[:space:]]*}"
        cmd_text="${trimmed#*[[:space:]]}"
        cmd_text="${cmd_text# }"
    fi

    if [[ -z $hist_num || $hist_num == "$_termscribe_last_hist_num" ]]; then
        printf ''
        return 0
    fi

    if [[ -z ${cmd_text//[[:space:]]/} ]]; then
        _termscribe_last_hist_num=$hist_num
        printf ''
        return 0
    fi

    _termscribe_last_hist_num=$hist_num
    printf '%s' "$cmd_text"
}

_termscribe_send_event()
{
    local status=$1
    local finished_at=$2
    local cwd_after=$3

    _termscribe_in_hook=1

    if [[ ${TERMSCRIBE_DEBUG:-0} == 1 ]]; then
        printf '\n[TS DEBUG] cmd=%q | status=%s | start=%s | end=%s | before=%s | after=%s\n' \
            "$_termscribe_cmd" \
            "$status" \
            "$_termscribe_started_at" \
            "$finished_at" \
            "$_termscribe_cwd_before" \
            "$cwd_after" >&2
    fi

    if [[ ${TERMSCRIBE_PRINT_RECORD:-0} == 1 ]]; then
        "$TERMSCRIBE_BIN" __record-event \
            "--status=$status" \
            "--started-at=$_termscribe_started_at" \
            "--finished-at=$finished_at" \
            "--cwd-before=$_termscribe_cwd_before" \
            "--cwd-after=$cwd_after" \
            -- "$_termscribe_cmd"
    else
        "$TERMSCRIBE_BIN" __record-event \
            "--status=$status" \
            "--started-at=$_termscribe_started_at" \
            "--finished-at=$finished_at" \
            "--cwd-before=$_termscribe_cwd_before" \
            "--cwd-after=$cwd_after" \
            -- "$_termscribe_cmd" >/dev/null
    fi
    local rc=$?

    _termscribe_in_hook=0

    if (( rc != 0 )); then
        printf '[TermScribe] Failed to record event (exit=%d)\n' "$rc" >&2
    fi
}

_termscribe_on_debug()
{
    if (( _termscribe_in_hook == 1 || _termscribe_can_capture == 0 )); then
        return 0
    fi

    if [[ ${BASH_COMMAND:-} == *_termscribe_* ]]; then
        return 0
    fi

    if (( _termscribe_cmd_active == 0 )); then
        local raw_cmd
        raw_cmd=$(_termscribe_get_cmd)

        if [[ -z ${raw_cmd//[[:space:]]/} ]]; then
            return 0
        fi

        if [[ $raw_cmd =~ ^[[:space:]]*TERMSCRIBE_SKIP_RECORD=1[[:space:]] ]]; then
            _termscribe_skipped_command=1
            _termscribe_can_capture=0
            return 0
        fi

        _termscribe_cmd=$raw_cmd
        _termscribe_started_at=$(_termscribe_now)
        _termscribe_cwd_before=$PWD
        _termscribe_cmd_active=1
        _termscribe_can_capture=0
    fi
}

_termscribe_on_prompt()
{
    local last_status=$1
    local finished_at
    local cwd_after

    _termscribe_in_hook=1
    _termscribe_can_capture=0

    if (( _termscribe_cmd_active == 1 )); then
        finished_at=$(_termscribe_now)
        cwd_after=$PWD
        _termscribe_send_event "$last_status" "$finished_at" "$cwd_after"
    fi

    if (( _termscribe_skipped_command == 1 )); then
        printf '[TermScribe] Command was not saved to TermScribe.\n'
        _termscribe_skipped_command=0
    fi

    if [[ -z $_termscribe_last_hist_num ]]; then
        _termscribe_last_hist_num=$(_termscribe_get_hist_num)
    fi

    _termscribe_cmd_active=0
    _termscribe_cmd=""
    _termscribe_started_at=""
    _termscribe_cwd_before=""
    _termscribe_can_capture=1
    _termscribe_in_hook=0

    return "$last_status"
}

_termscribe_history_search()
{
    local original_line="$READLINE_LINE"
    local selected

    _termscribe_in_hook=1
    selected=$("$TERMSCRIBE_BIN" __interactive-history -- "$original_line")
    local picker_status=$?
    _termscribe_in_hook=0
    if (( picker_status != 0 )); then
        READLINE_LINE=$original_line
        READLINE_POINT=${#READLINE_LINE}
        printf '\n[TermScribe] History search failed; your input was kept.\n'
        return 0
    fi

    if [[ -n $selected ]]; then
        READLINE_LINE=$selected
        READLINE_POINT=${#READLINE_LINE}
    else
        READLINE_LINE=$original_line
        READLINE_POINT=${#READLINE_LINE}
    fi
}

if [[ -z $(builtin trap -p DEBUG) ]]; then
    trap '_termscribe_on_debug' DEBUG
else
    printf '[TermScribe] Warning: DEBUG trap already exists; hook not attached.\n' >&2
fi

if ! _termscribe_bind_history_search; then
    printf '[TermScribe] Warning: could not bind Ctrl+R for history search.\n' >&2
fi

_termscribe_prompt_prefix='_termscribe_on_prompt "$?"'
if [[ $(declare -p PROMPT_COMMAND 2>/dev/null) == "declare -a"* ]]; then
    PROMPT_COMMAND=("$_termscribe_prompt_prefix" "${PROMPT_COMMAND[@]}")
elif [[ -n ${PROMPT_COMMAND:-} ]]; then
    PROMPT_COMMAND="${_termscribe_prompt_prefix};${PROMPT_COMMAND}"
else
    PROMPT_COMMAND="$_termscribe_prompt_prefix"
fi
unset _termscribe_prompt_prefix
