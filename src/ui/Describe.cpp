#include "Describe.h"

#include "Format.h"
#include "WorldEntries.h"

#include <gio/gio.h>

namespace Gibson
{
    namespace
    {
        std::string DescribeCommand(const std::string& command, const CommandState* state, double now)
        {
            if (state == nullptr)
            {
                return command + "\nDouble-click to run it in a terminal";
            }
            std::string text = command;
            switch (state->status)
            {
                case CommandState::Status::Starting:
                    text += "\nStarting in a terminal…";
                    break;
                case CommandState::Status::Running:
                    text += "\nRunning for " + FormatDuration(now - static_cast<double>(state->startedAt) / 1e6) + " · " +
                        FormatSize(state->memoryBytes) + " · " + std::to_string(static_cast<int>(state->cpuPercent)) + "% CPU · " +
                        std::to_string(state->processes) + (state->processes == 1 ? " process" : " processes");
                    break;
                case CommandState::Status::Exited:
                    text += "\nExited with " + std::to_string(state->exitCode) + ", " +
                        FormatDuration(now - static_cast<double>(state->endedAt) / 1e6) + " ago";
                    break;
                case CommandState::Status::Closed:
                    text += "\nTerminal closed " + FormatDuration(now - static_cast<double>(state->endedAt) / 1e6) + " ago";
                    break;
            }
            return text;
        }
    }

    std::string DescribeEntry(const Entry& entry, const std::string& command, const CommandState* state, double now)
    {
        if (entry.parentDoor)
        {
            if (entry.uri == WorldUri)
            {
                return "Back to the world";
            }
            g_autoptr(GFile) file = g_file_new_for_uri(entry.uri.c_str());
            g_autofree char* name = g_file_get_parse_name(file);
            return std::string("Up to ") + name;
        }
        if (entry.kind == Kind::Link)
        {
            return entry.uri;
        }
        if (entry.kind == Kind::Command)
        {
            return DescribeCommand(command, state, now);
        }
        if (entry.missing)
        {
            g_autoptr(GFile) file = g_file_new_for_uri(entry.uri.c_str());
            g_autofree char* path = g_file_get_path(file);
            return std::string("Missing: ") + (path ? path : entry.uri.c_str());
        }

        std::string head;
        if (entry.kind == Kind::Folder)
        {
            head = entry.childCount >= 100 ? "100+ items" : std::to_string(entry.childCount) + (entry.childCount == 1 ? " item" : " items");
        }
        else
        {
            head = FormatSize(entry.size);
        }
        const std::string when = entry.mtime > 0 ? FormatDate(entry.mtime, now) : "";
        std::string text = when.empty() ? head : head + "  ·  " + when;
        if (!entry.symlinkTarget.empty())
        {
            text += "\nLinks to " + entry.symlinkTarget;
        }
        return text;
    }
}
