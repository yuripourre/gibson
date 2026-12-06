#include "PeerLog.h"

#include "Names.h"

namespace Gibson
{
    namespace
    {
        constexpr size_t LoggedFingerprint = 12;

        std::string Who(const PeerView& peer)
        {
            const std::string name = SanitizeText(peer.name, MaxPeerNameBytes);
            return "“" + (name.empty() ? std::string("unnamed") : name) + "” (" + peer.fingerprint.substr(0, LoggedFingerprint) + ")";
        }

        std::string Where(const PeerView& peer)
        {
            return peer.address.empty() ? std::string() : " at " + peer.address + ":" + std::to_string(peer.port);
        }
    }

    std::string PeerStateWord(PeerState state)
    {
        switch (state)
        {
        case PeerState::Unpaired:
            return "not paired";
        case PeerState::Looking:
            return "connecting";
        case PeerState::Online:
            return "online";
        case PeerState::Asleep:
            return "asleep";
        case PeerState::Off:
            return "off";
        case PeerState::Unreachable:
            return "unreachable";
        case PeerState::CannotConnect:
            return "cannot connect (heard, but ssh cannot log in: no key, host key, a firewall or sshd off)";
        }
        return "unknown";
    }

    std::vector<std::string> PeerChanges(PeerMarks& before, const std::vector<PeerView>& peers)
    {
        std::vector<std::string> lines;
        PeerMarks after;
        for (const PeerView& peer : peers)
        {
            if (peer.self)
            {
                continue;
            }
            const PeerMark mark{peer.name, peer.paired, peer.state};
            after[peer.fingerprint] = mark;
            const auto old = before.find(peer.fingerprint);
            if (old == before.end())
            {
                lines.push_back(Who(peer) + (peer.paired ? " is paired, " + PeerStateWord(peer.state) : " heard on the network, not paired") +
                                Where(peer));
                continue;
            }
            if (old->second == mark)
            {
                continue;
            }
            if (peer.paired != old->second.paired)
            {
                lines.push_back(Who(peer) + (peer.paired ? " is now paired" : " was forgotten (not paired any more)"));
            }
            // A stranger's beacon coming and going is not worth a line.
            if (peer.paired && peer.state != old->second.state && peer.state != PeerState::Looking)
            {
                lines.push_back(Who(peer) + " is " + PeerStateWord(peer.state) + (peer.state == PeerState::Online ? Where(peer) : ""));
            }
        }
        before = std::move(after);
        return lines;
    }
}
