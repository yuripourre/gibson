#pragma once

// The verbs on detached jobs (GenJobs; frames in Generation.h): GENSTART puts
// a job in line, GENJOBS lists them, GENATTACH follows one's log, GENFETCH
// takes its files, GENCANCEL and GENREMOVE end and drop it. Any paired
// computer may act on any job.

#include "BulkRouter.h"

namespace Gibson
{
    // GENSTART with four fields, five (<needs>) or six (<needs> <requires>).
    class GenStartHandler : public BulkHandler
    {
    public:
        explicit GenStartHandler(size_t fields = 4)
            : m_fields{fields}
        {
        }
        std::string_view Verb() const override { return "GENSTART"; }
        size_t FieldCount() const override { return m_fields; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;

    private:
        size_t m_fields;
    };

    class GenJobsHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "GENJOBS"; }
        size_t FieldCount() const override { return 1; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    class GenAttachHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "GENATTACH"; }
        size_t FieldCount() const override { return 3; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    class GenFetchHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "GENFETCH"; }
        size_t FieldCount() const override { return 3; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    class GenCancelHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "GENCANCEL"; }
        size_t FieldCount() const override { return 2; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    class GenRemoveHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "GENREMOVE"; }
        size_t FieldCount() const override { return 2; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };
}
