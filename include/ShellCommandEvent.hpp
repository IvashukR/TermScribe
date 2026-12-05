#pragma once

#include <string>

struct ShellCommandEvent
{
    std::string command;
    int status = 0;
    std::string startedAt;
    std::string finishedAt;
    std::string cwdBefore;
    std::string cwdAfter;
};
