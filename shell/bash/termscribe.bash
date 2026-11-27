_termscribe_json_escape()
{
    local value=$1
    value=${value//\\/\\\\}
    value=${value//\"/\\\"}
    value=${value//$'\n'/\\n}
    value=${value//$'\r'/\\r}
    value=${value//$'\t'/\\t}
    printf '%s' "$value"
}

_termscribe_capture_start()
{
    if [[ ${_termscribe_started:-0} == 0 ]]; then
        _termscribe_started_at=$EPOCHREALTIME
        _termscribe_started_dir=$PWD
        _termscribe_started=1
    fi
}

_termscribe_prompt_hook()
{
    local status=$?
    local finished_at=$EPOCHREALTIME
    local history_entry=""
    local command=""

    if [[ ${_termscribe_started:-0} == 1 ]]; then
        history_entry=$(HISTTIMEFORMAT= builtin history 1 2>/dev/null) || history_entry=""

        if [[ $history_entry =~ ^[[:space:]]*[0-9]+[[:space:]]+(.*)$ ]]; then
            command=${BASH_REMATCH[1]}
        fi

        if [[ -n $command ]]; then
            printf '{"command":"%s","status":%d,"started_at":"%s","finished_at":"%s","cwd_before":"%s","cwd_after":"%s"}\n' \
                "$(_termscribe_json_escape "$command")" \
                "$status" \
                "$_termscribe_started_at" \
                "$finished_at" \
                "$(_termscribe_json_escape "$_termscribe_started_dir")" \
                "$(_termscribe_json_escape "$PWD")" >&2
        fi
    fi

    _termscribe_started=0
    return "$status"
}

_termscribe_install_prompt_hook()
{
    local existing_prompt
    existing_prompt=$(declare -p PROMPT_COMMAND 2>/dev/null)

    if [[ $existing_prompt == "declare -a"* ]]; then
        PROMPT_COMMAND+=("_termscribe_prompt_hook")
    elif [[ -n $PROMPT_COMMAND ]]; then
        PROMPT_COMMAND="_termscribe_prompt_hook;${PROMPT_COMMAND}"
    else
        PROMPT_COMMAND="_termscribe_prompt_hook"
    fi

    trap '_termscribe_capture_start' DEBUG
}

_termscribe_install_prompt_hook
