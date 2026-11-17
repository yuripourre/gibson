#pragma once

// The address of a place on another computer: gibson://<fingerprint>/<path>.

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

    // A computer's generation worker, as its figure is known: gibson-worker://<fingerprint>/<worker>.
    struct WorkerRef
    {
        std::string fingerprint;
        std::string worker;
    };
    bool IsWorkerUri(const std::string& uri);
    std::optional<WorkerRef> ParseWorkerUri(const std::string& uri);

    // The path's segments, decoded.
    std::vector<std::string> ShareSegments(const std::string& path);
}
