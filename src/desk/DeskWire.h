#pragma once

// The desk link: how the desktop (a shell on screen) talks to the Gibson service
// on the same computer, over a private socket, $XDG_RUNTIME_DIR/gibson/desk.sock.
// The service owns the peers, the jobs and the updates; the desktop draws them and
// asks for what its user does.
//
// A message is one frame of the share Wire (Wire.h: a length, then fields), then,
// when it says so, a body of raw bytes (a prism's mesh):
//
//   <kind> <body bytes> <id> <verb> <arguments>...
//
//   HELLO   both ways, first: the desktop says the protocol; the service answers with
//           the protocol, its fingerprint, its shared folder, remote commands, watched.
//   REQ     the desktop asks (id 0: nothing comes back).
//   PROG    the service tells how a request goes (pairing, sending); RES ends it.
//   RES     the service's answer to request <id>.
//   EV      the service tells what happened (id 0): peers, received, a job's progress...
//
// A terminal goes over a connection of its own: EXEC <fingerprint> <request>, then the
// share's exec stream frames (RemoteExec.h) both ways, relayed by the service.
//
// Text fields start with '=' (so none is empty), with backslash and newline escaped.
// Every struct is written and read by one Visit function, so the two cannot drift.

#include "Peer.h"
#include "RemoteExec.h"
#include "ShareTypes.h"
#include "Wire.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace Gibson::Desk
{
    // A desktop and a service of another protocol do not talk: the desktop restarts the service.
    constexpr int Protocol = 1;
    // A body this long at most (a prism's mesh).
    constexpr size_t MaxBodyBytes = 64u * 1024u * 1024u;
    // Fields of a message before its arguments: kind, body bytes, id, verb.
    constexpr size_t HeaderFields = 4;

    // $XDG_RUNTIME_DIR/gibson/desk.sock.
    std::string SocketPath();

    std::string EscapeText(std::string_view text);
    std::optional<std::string> UnescapeText(std::string_view field);

    struct Message
    {
        std::string kind;
        uint64_t id{};
        std::string verb;
        Fields args;
        std::string body;
    };

    // The frame of a message (the body goes after it, raw).
    Fields EncodeHeader(const Message& message);
    // A message from its frame, without its body (`bodyBytes` says how long it is); nullopt when it is not one.
    std::optional<Message> ParseHeader(const Fields& fields, size_t& bodyBytes);
    // The frame and the body, as bytes to write.
    std::string EncodeMessage(const Message& message);

    // Writes fields.
    struct FieldWriter
    {
        Fields out;

        void operator()(std::string& text) { out.push_back(EscapeText(text)); }
        void operator()(bool& on) { out.push_back(on ? "1" : "0"); }
        void operator()(double& value);
        void operator()(float& value)
        {
            double wide = value;
            (*this)(wide);
        }
        template <class T>
            requires(std::is_integral_v<T> || std::is_enum_v<T>)
        void operator()(T& value)
        {
            out.push_back(std::to_string(static_cast<long long>(value)));
        }
        template <class T, class Each>
        void Seq(std::vector<T>& items, size_t most, Each each)
        {
            const size_t count = std::min(items.size(), most);
            out.push_back(std::to_string(count));
            for (size_t i = 0; i < count; ++i)
            {
                each(*this, items[i]);
            }
        }
    };

    // Reads them back; `ok` turns false at the first one that does not fit, and stays so.
    struct FieldReader
    {
        const Fields& in;
        size_t at{};
        bool ok{true};

        void operator()(std::string& text);
        void operator()(bool& on);
        void operator()(double& value);
        void operator()(float& value)
        {
            double wide = 0;
            (*this)(wide);
            value = static_cast<float>(wide);
        }
        template <class T>
            requires(std::is_integral_v<T> || std::is_enum_v<T>)
        void operator()(T& value)
        {
            long long wide = 0;
            if (!Integer(wide))
            {
                return;
            }
            if constexpr (std::is_enum_v<T>)
            {
                value = static_cast<T>(wide);
            }
            else
            {
                if (wide < static_cast<long long>(std::numeric_limits<T>::min()) ||
                    (wide > 0 && static_cast<unsigned long long>(wide) > static_cast<unsigned long long>(std::numeric_limits<T>::max())))
                {
                    ok = false;
                    return;
                }
                value = static_cast<T>(wide);
            }
        }
        template <class T, class Each>
        void Seq(std::vector<T>& items, size_t most, Each each)
        {
            long long count = 0;
            if (!Integer(count) || count < 0 || static_cast<unsigned long long>(count) > most)
            {
                ok = false;
                return;
            }
            items.assign(static_cast<size_t>(count), T{});
            for (T& item : items)
            {
                if (!ok)
                {
                    return;
                }
                each(*this, item);
            }
        }

    private:
        const std::string* Next();
        bool Integer(long long& value);
    };

    template <class Io>
    void Visit(Io& io, std::string& text)
    {
        io(text);
    }

    // A list of what Visit writes, each at most `most`.
    template <class Io, class T>
    void VisitAll(Io& io, std::vector<T>& items, size_t most)
    {
        io.Seq(items, most, [](auto& inner, T& item) { Visit(inner, item); });
    }

    template <class Io>
    void Visit(Io& io, VideoMemory& gpu)
    {
        io(gpu.name), io(gpu.used), io(gpu.total), io(gpu.shared);
    }

    template <class Io>
    void Visit(Io& io, PeerDisk& disk)
    {
        io(disk.name), io(disk.used), io(disk.total);
    }

    template <class Io>
    void Visit(Io& io, PeerPort& port)
    {
        io(port.port), io(port.flags);
    }

    template <class Io>
    void Visit(Io& io, PeerStats& stats)
    {
        io(stats.cpuPercent), io(stats.cores), io(stats.memUsed), io(stats.memTotal);
        VisitAll(io, stats.gpus, 16);
        VisitAll(io, stats.disks, 64);
        io(stats.known);
        VisitAll(io, stats.ports, 1024);
    }

    template <class Io>
    void Visit(Io& io, PeerPortName& name)
    {
        io(name.port), io(name.service), io(name.process);
    }

    template <class Io>
    void Visit(Io& io, PeerCommand& command)
    {
        io(command.id), io(command.name), io(command.command), io(command.cwd);
    }

    template <class Io>
    void Visit(Io& io, PeerQueuedJob& job)
    {
        io(job.label), io(job.id), io(job.gpu), io(job.core);
    }

    template <class Io>
    void Visit(Io& io, PeerGenJob& job)
    {
        io(job.running), io(job.label), io(job.progress), io(job.message), io(job.elapsed), io(job.worker);
        VisitAll(io, job.lines, 2000);
        io(job.key), io(job.queued), io(job.limit), io(job.gpu), io(job.gpuSlots), io(job.id);
        VisitAll(io, job.line, 1000);
    }

    template <class Io>
    void Visit(Io& io, PeerWorker& worker)
    {
        io(worker.name), io(worker.ready), io(worker.reason), io(worker.kinds);
    }

    template <class Io>
    void Visit(Io& io, PeerLink& link)
    {
        io(link.name), io(link.address), io(link.kind), io(link.up);
    }

    template <class Io>
    void Visit(Io& io, PeerView& peer)
    {
        io(peer.fingerprint), io(peer.name), io(peer.address), io(peer.port), io(peer.user), io(peer.state), io(peer.self), io(peer.paired);
        io(peer.lastSeen);
        Visit(io, peer.stats);
        io(peer.progress), io(peer.progressNote), io(peer.filesDone), io(peer.filesTotal), io(peer.queued);
        VisitAll(io, peer.waiting, 1000);
        VisitAll(io, peer.commands, 256);
        Visit(io, peer.gen);
        VisitAll(io, peer.otherGen, 256);
        VisitAll(io, peer.workers, 256);
        VisitAll(io, peer.portNames, 1024);
        io(peer.webPort), io(peer.prismModel), io(peer.celsius);
        VisitAll(io, peer.llmModels, 1024);
        VisitAll(io, peer.links, 64);
        io(peer.host), io(peer.show);
        Visit(io, peer.transfer);
        io(peer.updateSending), io(peer.hasIsland), io(peer.islandX), io(peer.islandZ), io(peer.locked);
    }

    template <class Io>
    void Visit(Io& io, RemoteItem& item)
    {
        io(item.name), io(item.directory), io(item.size), io(item.mtime);
    }

    template <class Io>
    void Visit(Io& io, RemoteListing& listing)
    {
        io(listing.ok), io(listing.error);
        VisitAll(io, listing.items, MaxListItems);
    }

    template <class Io>
    void Visit(Io& io, PairProgress& progress)
    {
        io(progress.finished), io(progress.accepted), io(progress.error);
    }

    template <class Io>
    void Visit(Io& io, SendProgress& progress)
    {
        io(progress.fraction), io(progress.current), io(progress.filesDone), io(progress.filesTotal), io(progress.finished), io(progress.ok);
        io(progress.error), io(progress.queueDone), io(progress.queueFiles), io(progress.queueFailures);
    }

    template <class Io>
    void Visit(Io& io, ExecRequest& request)
    {
        io(request.name), io(request.command), io(request.cwd), io(request.cols), io(request.rows), io(request.pipes);
    }

    // `value` as fields, and back from fields[from...] (nullopt unless every field fits and none is left over).
    template <class T>
    Fields Pack(T value)
    {
        FieldWriter writer;
        Visit(writer, value);
        return std::move(writer.out);
    }

    template <class T>
    std::optional<T> Unpack(const Fields& fields, size_t from = 0)
    {
        T value{};
        FieldReader reader{fields, from};
        Visit(reader, value);
        if (!reader.ok || reader.at != fields.size())
        {
            return std::nullopt;
        }
        return value;
    }

    // Plain values as fields, in order, and back (false unless each fits and none is left over).
    template <class... T>
    Fields PackArgs(T... values)
    {
        FieldWriter writer;
        (writer(values), ...);
        return std::move(writer.out);
    }

    template <class... T>
    bool ReadArgs(const Fields& fields, T&... values)
    {
        FieldReader reader{fields, 0};
        (reader(values), ...);
        return reader.ok && reader.at == fields.size();
    }

    // A list of plain strings (paths), each escaped.
    Fields PackTexts(std::vector<std::string> texts);
    std::optional<std::vector<std::string>> UnpackTexts(const Fields& fields, size_t from = 0);
}
