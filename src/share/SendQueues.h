#pragma once

// The line of sends to each computer: drops join it in the order they were
// made, and one worker drains it over one connection. Reports what the door
// shows (progress, what waits) and what each drop came to.

#include "BulkClient.h"
#include "SendPlan.h"
#include "ShareTypes.h"
#include "WorkerPool.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Gibson
{
    // What the door shows of the sends to one computer.
    struct SendStatus
    {
        float fraction{};
        std::string current;
        int filesDone{}, filesTotal{}, queued{};
        std::vector<std::string> waiting;
    };

    struct SendQueue;

    class SendQueues
    {
    public:
        // Runs on the main thread; `idle` when the line to `fingerprint` emptied.
        using StatusChanged = std::function<void(const std::string& fingerprint, const SendStatus& status, bool idle)>;

        SendQueues(WorkerPool& pool, const BulkClient& client, StatusChanged changed);
        ~SendQueues();
        SendQueues(const SendQueues&) = delete;
        SendQueues& operator=(const SendQueues&) = delete;

        // Plans `paths` and puts them in line for the computer at `address:port`.
        // `progress` runs on the main thread until the drop is finished.
        void Send(const std::string& fingerprint, const std::string& address, uint16_t port, std::vector<std::string> paths,
            std::function<void(const SendProgress&)> progress);
        // The computer left or was forgotten: what is queued for it will not go.
        void Cancel(const std::string& fingerprint);

    private:
        friend class SendQueueRunner;

        WorkerPool& m_pool;
        const BulkClient& m_client;
        StatusChanged m_changed;
        std::mutex m_mutex;
        std::map<std::string, std::shared_ptr<SendQueue>> m_queues;
    };
}
