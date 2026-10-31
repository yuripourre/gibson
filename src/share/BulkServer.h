#pragma once

// Serves one bulk connection from a paired computer: reads requests and
// hands each to the router until the connection ends, then reports what was
// received. Runs on the connection's worker thread.

#include "BulkRouter.h"
#include "WorkerPool.h"

#include <functional>

namespace Gibson
{
    // Files a computer sent over one connection.
    struct BulkReceipt
    {
        std::string peer;
        int count{};
        // The folder under the share they went to.
        std::string sender;
    };

    class BulkServer
    {
    public:
        BulkServer(const BulkRouter& router, BulkServices services, const WorkerPool& pool, std::function<void(const BulkReceipt&)> received)
            : m_router{router}
            , m_services{services}
            , m_pool{pool}
            , m_received{std::move(received)}
        {
        }

        // `first` is the request that was already read.
        void Serve(Channel& channel, Fields first);

    private:
        const BulkRouter& m_router;
        BulkServices m_services;
        const WorkerPool& m_pool;
        std::function<void(const BulkReceipt&)> m_received;
    };
}
