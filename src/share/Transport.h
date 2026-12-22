#pragma once

// The bytes under a Channel. There are two kinds, and neither is encrypted
// or authenticated here, because SSH does that:
//
//   LocalTransport   an accepted connection on this user's private socket. What
//                    sits behind it is `gibson-attach --stdio`, which sshd started
//                    for whoever logged in as this user.
//   SshTransport     an `ssh` child process whose standard input and output are the
//                    connection to the `gibson-attach --stdio` on the other computer.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    class Transport
    {
    public:
        virtual ~Transport() = default;
        // Blocks. Bytes read, 0 at the end, negative on failure.
        virtual long Read(char* buffer, size_t length) = 0;
        virtual bool Write(const char* data, size_t length) = 0;
        // Ends the connection and wakes a Read blocked in another thread.
        virtual void Shutdown() = 0;
    };

    std::unique_ptr<Transport> MakeLocalTransport(int fd);

    // What running `ssh` for one computer takes.
    struct SshPeer
    {
        std::string address;
        uint16_t port{};
        // Empty: the login name ssh would use.
        std::string user;
    };

    // The command ssh is run as (GIBSON_SSH, split at spaces; "ssh" when unset).
    std::vector<std::string> SshCommand();
    // The agent's socket to give ssh when `current` (SSH_AUTH_SOCK) names none: the
    // desktop keyring's in `runtimeDir`. Empty: leave the environment as it is. A service
    // started at login is up before the session says where the agent listens, and
    // without one ssh cannot use a key that has a passphrase.
    std::string SshAgentSocket(const char* current, const std::string& runtimeDir);
    // What runs on the other side: the bridge from ssh's input and output to Gibson's socket.
    std::string RemoteBridgeCommand();
    // ssh's whole command line for `target`.
    std::vector<std::string> SshArguments(const SshPeer& target);
    // Same options as SshArguments, but the remote end is the SFTP subsystem (`-s` … `sftp`),
    // not gibson-attach: for browsing a computer's whole filesystem.
    std::vector<std::string> SshSftpArguments(const SshPeer& target);

    // Starts ssh; null (and `error`) when it cannot be run. Reading the first bytes
    // tells whether it logged in: `Diagnose` gives ssh's own words after it failed.
    class SshTransport : public Transport
    {
    public:
        // `diagnose` is called by whoever sees the connection fail: ssh's last words.
        static std::unique_ptr<SshTransport> Start(const SshPeer& target, std::string& error);
        // Like Start, for the SFTP subsystem (SshSftpArguments).
        static std::unique_ptr<SshTransport> StartSftp(const SshPeer& target, std::string& error);
        // Ends the child and returns what it said on its error output (made fit to show).
        virtual std::string Diagnose() = 0;
    };

    // ssh's last words turned into something a person can act on.
    std::string DescribeSshFailure(const std::string& said, const SshPeer& target);
}
