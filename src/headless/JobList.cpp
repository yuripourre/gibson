#include "JobList.h"

#include "Generation.h"
#include "Names.h"

#include <cmath>
#include <cstdio>

namespace Gibson
{
    namespace
    {
        constexpr size_t JobFields = 9;
        constexpr size_t MaxMessageBytes = 160;
        constexpr size_t MaxIdBytes = 64;
        constexpr size_t MaxWorkerBytes = 64;

        // One field: no tab or line break, and short.
        std::string Field(std::string_view text, size_t maxBytes)
        {
            // A break between words stays a space; empty stays empty (SanitizeText says "?" for it).
            std::string spaced(text);
            for (char& c : spaced)
            {
                if (c == '\t' || c == '\n' || c == '\r')
                {
                    c = ' ';
                }
            }
            return spaced.empty() ? spaced : SanitizeText(spaced, maxBytes);
        }

        void Add(std::vector<JobRow>& rows, const PeerView& peer, const PeerGenJob& job)
        {
            if (!job.running)
            {
                return;
            }
            // A computer that has said nothing of it sends "?" (its stats never carry an empty text).
            const std::string message = job.message == "?" ? std::string() : Field(job.message, MaxMessageBytes);
            rows.push_back({Field(peer.name, MaxPeerNameBytes), peer.self, true, Field(job.label, MaxGenLabelBytes), job.progress, job.elapsed,
                Field(job.worker, MaxWorkerBytes), message, Field(job.id, MaxIdBytes)});
        }

        std::vector<std::string_view> Split(std::string_view line)
        {
            std::vector<std::string_view> parts;
            size_t start = 0;
            while (true)
            {
                const size_t tab = line.find('\t', start);
                parts.push_back(line.substr(start, tab == std::string_view::npos ? std::string_view::npos : tab - start));
                if (tab == std::string_view::npos)
                {
                    return parts;
                }
                start = tab + 1;
            }
        }

        std::string Duration(double seconds)
        {
            const long total = std::lround(std::max(0.0, seconds));
            if (total < 60)
            {
                return std::to_string(total) + " s";
            }
            if (total < 3600)
            {
                return std::to_string(total / 60) + " min";
            }
            const long minutes = (total % 3600) / 60;
            return std::to_string(total / 3600) + " h" + (minutes ? " " + std::to_string(minutes) + " min" : "");
        }
    }

    std::vector<JobRow> JobRows(const std::vector<PeerView>& peers)
    {
        std::vector<JobRow> rows;
        std::vector<const PeerView*> order;
        for (const PeerView& peer : peers)
        {
            if (peer.self)
            {
                order.insert(order.begin(), &peer);
            }
            else if (peer.paired && peer.state == PeerState::Online)
            {
                order.push_back(&peer);
            }
        }
        for (const PeerView* peer : order)
        {
            Add(rows, *peer, peer->gen);
            for (const PeerGenJob& other : peer->otherGen)
            {
                Add(rows, *peer, other);
            }
            for (const PeerQueuedJob& waiting : peer->gen.line)
            {
                rows.push_back({Field(peer->name, MaxPeerNameBytes), peer->self, false, Field(waiting.label, MaxGenLabelBytes), -1, 0, {}, {},
                    Field(waiting.id, MaxIdBytes)});
            }
        }
        return rows;
    }

    std::string JobLine(const JobRow& row)
    {
        const std::string progress = row.progress < 0 ? "-" : std::to_string(std::lround(std::min(1.0F, row.progress) * 100));
        return row.computer + "\t" + (row.here ? "here" : "there") + "\t" + (row.running ? "running" : "waiting") + "\t" + row.label + "\t" + progress + "\t" +
               std::to_string(std::lround(std::max(0.0, row.elapsed))) + "\t" + row.worker + "\t" + row.message + "\t" + row.id;
    }

    std::optional<JobRow> ParseJobLine(std::string_view line)
    {
        const std::vector<std::string_view> parts = Split(line);
        if (parts.size() != JobFields || parts[0].empty() || (parts[1] != "here" && parts[1] != "there") || (parts[2] != "running" && parts[2] != "waiting"))
        {
            return std::nullopt;
        }
        JobRow row;
        row.computer = std::string(parts[0]);
        row.here = parts[1] == "here";
        row.running = parts[2] == "running";
        row.label = std::string(parts[3]);
        if (parts[4] != "-")
        {
            int percent = 0;
            if (std::sscanf(std::string(parts[4]).c_str(), "%d", &percent) != 1 || percent < 0 || percent > 100)
            {
                return std::nullopt;
            }
            row.progress = static_cast<float>(percent) / 100.0F;
        }
        long seconds = 0;
        if (std::sscanf(std::string(parts[5]).c_str(), "%ld", &seconds) != 1 || seconds < 0)
        {
            return std::nullopt;
        }
        row.elapsed = static_cast<double>(seconds);
        row.worker = std::string(parts[6]);
        row.message = std::string(parts[7]);
        row.id = std::string(parts[8]);
        return row;
    }

    std::vector<std::string> DescribeJobs(const std::vector<JobRow>& rows)
    {
        if (rows.empty())
        {
            return {"No jobs are running here or on the paired computers online."};
        }
        std::vector<std::string> lines;
        for (const JobRow& row : rows)
        {
            std::string line = row.computer + (row.here ? " (here)" : "") + ": " + (row.label.empty() ? std::string("a job") : row.label);
            if (!row.running)
            {
                line += ", waiting its turn";
            }
            else
            {
                if (row.progress >= 0)
                {
                    line += ", " + std::to_string(std::lround(row.progress * 100)) + "%";
                }
                line += ", " + Duration(row.elapsed);
                if (!row.worker.empty())
                {
                    line += ", on " + row.worker;
                }
                if (!row.message.empty())
                {
                    line += ": " + row.message;
                }
            }
            if (!row.id.empty())
            {
                line += " [" + row.id + "]";
            }
            lines.push_back(line);
        }
        return lines;
    }
}
