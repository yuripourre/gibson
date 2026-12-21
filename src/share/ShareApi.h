#pragma once

// What the desktop asks of the sharing service, apart from the service itself:
// ShareService answers it in the same process (Windows, the tests), and over the
// desk link the desktop's client of gibson-headless does (the desktop as a shell
// over the service that owns peers, jobs and updates).
//
// Every callback runs on the main thread. The getters answer at once: a client
// keeps what the service last told it.

#include "Peer.h"
#include "PrismMeshes.h"
#include "RemoteExec.h"
#include "ShareTypes.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    class ShareApi
    {
    public:
        virtual ~ShareApi() = default;

        // Who this computer is, and the folder it shares.
        virtual const std::string& Fingerprint() const = 0;
        virtual const std::string& ShareFolder() const = 0;
        // The doors: this machine first, then the others.
        virtual std::vector<PeerView> Peers() const = 0;
        virtual bool IsPaired(const std::string& fingerprint) const = 0;
        // Whether paired computers may run commands here, and whether any watches our stats.
        virtual bool RemoteCommands() const = 0;
        virtual bool BeingWatched() const = 0;

        // The computers added by address are asked who they are now.
        virtual void ProbeHostsNow() = 0;
        // Our world is on screen, so paired machines send their stats.
        virtual void SetWatching(bool watching) = 0;
        // What watchers see of this computer.
        virtual void SetLocalStats(const PeerStats& stats) = 0;
        virtual void SetLocalPortNames(const std::vector<PeerPortName>& names) = 0;
        virtual void SetLocalWebPort(uint16_t port) = 0;
        virtual void SetLocalCpuTemp(int celsius) = 0;
        virtual void SetLocalNetLinks(std::vector<PeerLink> links) = 0;
        virtual void SetLocalPrismModel(const std::string& key) = 0;
        virtual void SetPrismMeshReader(PrismMeshes::Reader reader) = 0;
        virtual void SetLocalUpdate(const std::string& label, const std::string& key = "update-install") = 0;
        virtual void SetRemoteCommands(bool on) = 0;
        virtual void SetSharedCommands(std::vector<PeerCommand> commands) = 0;

        // The doors.
        virtual void Pair(const std::string& fingerprint, std::function<void(const PairProgress&)> progress) = 0;
        virtual void Forget(const std::string& fingerprint) = 0;
        virtual void Block(const std::string& fingerprint) = 0;
        virtual void SetIslandPlace(const std::string& fingerprint, float x, float z) = 0;
        virtual void SetIslandLocked(const std::string& fingerprint, bool locked) = 0;

        // A paired computer's files.
        virtual void List(const std::string& fingerprint, const std::string& relative, std::function<void(RemoteListing)> done) = 0;
        virtual void Fetch(const std::string& fingerprint, const std::string& relative, std::function<void(bool ok, const std::string& pathOrError)> done) = 0;
        virtual void Send(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(const SendProgress&)> progress) = 0;
        virtual void SendUpdate(const std::string& fingerprint, const std::string& archive, std::function<void(bool ok, const std::string& error)> done) = 0;

        // Its CPU prism's model.
        virtual void FetchPrismMesh(const std::string& fingerprint, const std::string& key,
            std::function<void(bool ok, std::vector<uint8_t> mesh, const std::string& error)> done) = 0;
        virtual void SetPeerPrism(const std::string& fingerprint, const std::string& key, std::vector<uint8_t> mesh,
            std::function<void(bool ok, const std::string& error)> done) = 0;

        // Jobs: those running here (by worker, or by key), and one there.
        virtual bool StopLocalJob(const std::string& worker = {}) = 0;
        virtual bool StopLocalJobByKey(const std::string& key) = 0;
        virtual void CancelJob(const std::string& fingerprint, const std::string& id, std::function<void(bool ok, const std::string& error)> done) = 0;

        // A command there, and pictures or videos on its screen.
        virtual void OpenExec(const std::string& fingerprint, ExecRequest request,
            std::function<void(std::shared_ptr<ExecStream> stream, const std::string& error)> done) = 0;
        virtual void Show(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(bool ok, const std::string& error)> done) = 0;
        virtual void StopShow(const std::string& fingerprint, std::function<void(bool ok, const std::string& error)> done) = 0;
        virtual void ControlShow(const std::string& fingerprint, const std::string& command, std::function<void(bool ok, const std::string& error)> done) = 0;
    };
}
