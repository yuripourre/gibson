#include "Describe.h"

#include "Format.h"

namespace Gibson
{
    std::string CommandStatus(const CommandState* state, double now)
    {
        if (state == nullptr)
        {
            return {};
        }
        switch (state->status)
        {
            case CommandState::Status::Starting:
                return "Starting in a terminal…";
            case CommandState::Status::Running:
                return "Running for " + FormatDuration(now - static_cast<double>(state->startedAt) / 1e6) + " · " + FormatSize(state->memoryBytes) +
                    " · " + std::to_string(static_cast<int>(state->cpuPercent)) + "% CPU · " + std::to_string(state->processes) +
                    (state->processes == 1 ? " process" : " processes");
            case CommandState::Status::Exited:
                return "Exited with " + std::to_string(state->exitCode) + ", " + FormatDuration(now - static_cast<double>(state->endedAt) / 1e6) +
                    " ago";
            case CommandState::Status::Closed:
                return "Terminal closed " + FormatDuration(now - static_cast<double>(state->endedAt) / 1e6) + " ago";
        }
        return {};
    }

    std::string DescribeEntry(const FormatRegistry& formats, const Entry& entry, const std::string& command, const CommandState* state,
        double now)
    {
        return formats.Of(entry).view->Describe(entry, {now, command, CommandStatus(state, now)});
    }
}
