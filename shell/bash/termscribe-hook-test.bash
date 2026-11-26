_termscribe_test_prompt_hook()
{
    local previous_status=$?
    local history_entry
    local command=""
    local current_dir=$PWD

    if [[ ${_termscribe_test_initialized:-0} == 1 ]]; then
        history_entry=$(HISTTIMEFORMAT= builtin history 1 2>/dev/null) || history_entry=""
        if [[ $history_entry =~ ^[[:space:]]*[0-9]+[[:space:]]+(.*)$ ]]; then
            command=${BASH_REMATCH[1]}
        fi

        if [[ -n "$command" ]]; then
            printf '[TermScribe test] status=%d cwd_before=%q cwd_after=%q command=%q\n' \
                "$previous_status" \
                "$_termscribe_test_previous_dir" \
                "$current_dir" \
                "$command" >&2
        fi
    fi

    _termscribe_test_previous_dir=$current_dir
    _termscribe_test_initialized=1
    return "$previous_status"
}
