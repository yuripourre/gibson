#pragma once

// The address of a place on another computer: gibson://<fingerprint>/<path>.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    struct ShareRef
    {
        std::string fingerprint;
        // Folders and a file name, joined by slashes, no leading slash; empty at the share's top.
        std::string path;
    };

    // Nullopt for anything else, and for a path that climbs (".." or ".").
    std::optional<ShareRef> ParseShareUri(const std::string& uri);
    bool IsShareUri(const std::string& uri);
    // Segments are percent-encoded.
    std::string MakeShareUri(const std::string& fingerprint, const std::string& path);
    std::string ShareChildUri(const std::string& parentUri, const std::string& name);
    // The folder one step up, or the same address at the top.
    std::string ShareParentUri(const std::string& uri);
    // A command another computer shares: gibson-run://<fingerprint>/<id>.
    struct RunRef
    {
        std::string fingerprint;
        std::string id;
    };
    bool IsRunUri(const std::string& uri);
    std::optional<RunRef> ParseRunUri(const std::string& uri);
    std::string MakeRunUri(const std::string& fingerprint, const std::string& id);

    // A figure on a computer's pad, as it is known:
    // gibson-worker://<fingerprint>/<worker>[/<figure>], the figure telling one
    // job (or free slot) from another (WorkersBuilder: MakeWorkerUri).
    struct WorkerRef
    {
        std::string fingerprint;
        std::string worker;
        // 1-40 of [a-z0-9-]; empty when the uri names the worker alone.
        std::string figure;
    };
    bool IsWorkerUri(const std::string& uri);
    std::optional<WorkerRef> ParseWorkerUri(const std::string& uri);

    // A detached job: gibson-job://<fingerprint>/<id>.
    struct JobRef
    {
        std::string fingerprint;
        std::string id;
    };
    bool IsJobUri(const std::string& uri);
    std::optional<JobRef> ParseJobUri(const std::string& uri);
    std::string MakeJobUri(const std::string& fingerprint, const std::string& id);

    // The screen on a computer that shows pictures: gibson-show://<fingerprint>.
    bool IsShowUri(const std::string& uri);
    std::optional<std::string> ParseShowUri(const std::string& uri);
    std::string MakeShowUri(const std::string& fingerprint);

    // The root of a computer in the file manager over SFTP: sftp://[user@]host[:port]/.
    // Empty when the address or port is missing. Port 22 is left out; an address
    // with a colon is wrapped in []. A missing user lets ssh pick its own.
    std::string SftpRootUri(const std::string& address, uint16_t port, const std::string& user);

    // The path's segments, decoded.
    std::vector<std::string> ShareSegments(const std::string& path);
}
