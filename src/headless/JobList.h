#pragma once

// What `gibson-headless jobs` says: the jobs this computer runs and those the paired computers
// online last told of, running and then waiting, one per line. The service answers lines of
// tab-separated fields (JobLine), which the command prints as they are with --tsv (for the
// top bar's menu) or as sentences for a person (DescribeJobs).

#include "Peer.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    struct JobRow
    {
        std::string computer;
        // On this computer.
        bool here{};
        // Running, or waiting its turn.
        bool running{};
        std::string label;
        // 0..1, negative when it has said nothing.
        float progress{-1};
        // Seconds it has been running.
        double elapsed{};
        std::string worker;
        // Its latest PROGRESS line.
        std::string message;
        // A detached job's id; empty for an attached one.
        std::string id;

        bool operator==(const JobRow&) const = default;
    };

    // This computer first, then the paired computers online, in their order.
    std::vector<JobRow> JobRows(const std::vector<PeerView>& peers);

    // computer, here|there, running|waiting, label, progress (0-100, or -), seconds, worker, message, id.
    std::string JobLine(const JobRow& row);
    std::optional<JobRow> ParseJobLine(std::string_view line);

    // One line each, for a person; a line saying so when there are none.
    std::vector<std::string> DescribeJobs(const std::vector<JobRow>& rows);
}
