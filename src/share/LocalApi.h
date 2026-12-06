#pragma once

// What programs of this user (gibson-gen) may ask the running Gibson, over a
// unix socket nobody else can open: $XDG_RUNTIME_DIR/gibson/api.sock.
//
//   PEERS\n   one JSON object per paired computer, one per line, then an empty line:
//             {"name":"studio","fingerprint":"<64 hex>","online":true,"address":"192.168.1.20","port":22,"user":"yuri"}
//
// That is all it answers; anything else closes the connection. The keys stay
// in their files: a program that wants to talk to a paired computer loads the
// identity itself, so the other computer sees the same fingerprint.

#include "Peer.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

namespace Gibson
{
    struct ApiPeer
    {
        std::string name;
        std::string fingerprint;
        bool online{};
        // Where it was last heard from; empty (and port 0) before that. The port is
        // where its ssh listens, and `user` the account Gibson runs as there.
        std::string address;
        uint16_t port{};
        std::string user;

        bool operator==(const ApiPeer&) const = default;
    };

    // The paired computers among the doors, without this one.
    std::vector<ApiPeer> ApiPeersOf(const std::vector<PeerView>& views);

    // One line of JSON, without the newline; and back (nullopt when it is not one of these).
    std::string EncodeApiPeer(const ApiPeer& peer);
    std::optional<ApiPeer> ParseApiPeer(std::string_view line);
    // The answer to a request line (without its newline); nullopt for anything but PEERS.
    std::optional<std::string> AnswerApi(std::string_view request, const std::vector<ApiPeer>& peers);
    // `text` as a JSON string, quotes included.
    std::string JsonString(std::string_view text);
    // The little JSON a peer line or a job's job.json is: one flat object of
    // strings, numbers and booleans; nullopt for anything else (null included).
    using JsonValue = std::variant<std::string, double, bool>;
    std::optional<std::map<std::string, JsonValue>> ParseFlatJson(std::string_view text);

    // $XDG_RUNTIME_DIR/gibson/api.sock.
    std::string ApiSocketPath();
    // $XDG_RUNTIME_DIR/gibson/share.sock: where `gibson-attach --stdio` reaches Gibson.
    std::string ShareSocketPath();

    // A unix socket only this user can open (mode 0600, in a 0700 folder made
    // when missing), listening; -1 when it cannot be made.
    int ListenPrivate(const std::string& path);
    int ConnectLocal(const std::string& path);
    // The other end runs as this user (peer credentials, or the pipe's client).
    bool FromThisUser(int fd);
    bool SendAllFd(int fd, std::string_view bytes);
    // >0 when `fd` can be read, 0 on timeout, <0 on error.
    int WaitLocal(int fd, int timeoutMs);
    int AcceptLocal(int listener);
    // Bytes, 0 at end of file, <0 when it would block or failed.
    int ReadLocal(int fd, char* buffer, size_t length);
    void CloseLocal(int fd);
    void ShutdownLocal(int fd);
    void UnlinkLocal(const std::string& path);

    // Serves the socket on a thread of its own.
    class LocalApi
    {
    public:
        // Asked on the socket's thread; may block a little (it asks the main loop).
        // Nullopt when there is no answer to give now: the client is told nothing.
        using PeersSource = std::function<std::optional<std::vector<ApiPeer>>()>;

        LocalApi() = default;
        ~LocalApi() { Stop(); }
        LocalApi(const LocalApi&) = delete;
        LocalApi& operator=(const LocalApi&) = delete;

        bool Start(const std::string& path, PeersSource peers);
        // Stops listening and removes the socket.
        void Stop();

    private:
        void Serve();
        void Answer(int fd) const;

        std::string m_path;
        PeersSource m_peers;
        int m_listener{-1};
        std::atomic<bool> m_stop{false};
        std::thread m_thread;
    };

    // Client side: the running Gibson's paired computers. False (and `error`) when it cannot be asked.
    bool AskPeers(const std::string& path, std::vector<ApiPeer>& peers, std::string& error);
}
