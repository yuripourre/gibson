#pragma once

// The file verbs of a bulk connection: LIST, GET, MKDIR and PUT.

#include "BulkRouter.h"

namespace Gibson
{
    // LIST <folder>: the items of a folder in the share, and the share's generation.
    class ListHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "LIST"; }
        size_t FieldCount() const override { return 2; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    // GET <file>: its size, then its bytes.
    class GetHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "GET"; }
        size_t FieldCount() const override { return 2; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    // MKDIR <folder> <name>: a folder in what this computer sends.
    class MkdirHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "MKDIR"; }
        size_t FieldCount() const override { return 3; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    // PUT <folder> <name> <size>: a file, whose bytes follow.
    class PutHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "PUT"; }
        size_t FieldCount() const override { return 4; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };
}
