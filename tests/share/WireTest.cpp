#include "Net.h"
#include "VideoParsers.h"
#include "Wire.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        const std::string FingerprintA(FingerprintChars, 'a');
        const std::string FingerprintB(FingerprintChars, 'b');
    }

    TEST(Beacon, RoundTrips)
    {
        Beacon beacon;
        beacon.fingerprint = FingerprintA;
        beacon.port = 4242;
        beacon.name = "Ana's laptop";
        beacon.query = true;
        const auto parsed = ParseBeacon(EncodeBeacon(beacon));
        ASSERT_TRUE(parsed);
        EXPECT_EQ(parsed->fingerprint, FingerprintA);
        EXPECT_EQ(parsed->port, 4242);
        EXPECT_EQ(parsed->name, "Ana's laptop");
        EXPECT_TRUE(parsed->query);
        EXPECT_FALSE(parsed->goodbye);
    }

    TEST(Beacon, CarriesGoodbyeAndSleep)
    {
        Beacon beacon;
        beacon.fingerprint = FingerprintB;
        beacon.port = 1;
        beacon.name = "x";
        beacon.goodbye = true;
        beacon.asleep = true;
        const auto parsed = ParseBeacon(EncodeBeacon(beacon));
        ASSERT_TRUE(parsed);
        EXPECT_TRUE(parsed->goodbye);
        EXPECT_TRUE(parsed->asleep);
    }

    TEST(Beacon, FitsInAHundredOrSoBytes)
    {
        Beacon beacon;
        beacon.fingerprint = FingerprintA;
        beacon.port = 65535;
        beacon.name = "fedora";
        EXPECT_LT(EncodeBeacon(beacon).size(), 120u);
    }

    TEST(Beacon, RejectsGarbage)
    {
        EXPECT_FALSE(ParseBeacon(""));
        EXPECT_FALSE(ParseBeacon("hello"));
        EXPECT_FALSE(ParseBeacon("GIBSON1\nnothex\n1\n---\nname"));
        EXPECT_FALSE(ParseBeacon("GIBSON1\n" + FingerprintA + "\n0\n---\nname"));
        EXPECT_FALSE(ParseBeacon("GIBSON1\n" + FingerprintA + "\n70000\n---\nname"));
        EXPECT_FALSE(ParseBeacon(std::string(MaxBeaconBytes + 1, 'x')));
    }

    TEST(Beacon, CleansTheName)
    {
        const auto parsed = ParseBeacon("GIBSON1\n" + FingerprintA + "\n9\n---\nev\xE2\x80\xAEil");
        // The newline split keeps it one field; the bidi override is removed.
        ASSERT_TRUE(parsed);
        EXPECT_EQ(parsed->name, "evil");
    }

    TEST(Frame, EncodesALengthAndFields)
    {
        const std::string frame = EncodeFrame({"LIST", "a/b"});
        ASSERT_EQ(frame.size(), 4u + 8u);
        const unsigned char* header = reinterpret_cast<const unsigned char*>(frame.data());
        EXPECT_EQ(FrameLength(header), 8u);
        EXPECT_EQ(ParseFields(frame.substr(4)), (Fields{"LIST", "a/b"}));
    }

    TEST(Frame, RefusesHugeFrames)
    {
        const unsigned char header[4] = {0xff, 0xff, 0xff, 0xff};
        EXPECT_FALSE(FrameLength(header));
    }

    TEST(Pairing, CodeDependsOnBothFingerprintsAndBothNonces)
    {
        const std::string n1 = PairingNonce();
        const std::string n2 = PairingNonce();
        ASSERT_TRUE(ValidPairingHex(n1));
        ASSERT_TRUE(ValidPairingHex(n2));
        EXPECT_NE(n1, n2);
        const std::string code = PairingCode(FingerprintA, FingerprintB, n1, n2);
        EXPECT_EQ(code.size(), 6u);
        EXPECT_EQ(code, PairingCode(FingerprintA, FingerprintB, n1, n2));
        // A different certificate, or either side's fresh nonce, gives another code
        // (by chance the same once in a million; these are fixed, so they differ).
        const std::string other(FingerprintChars, 'c');
        const std::string n3(PairingNonceChars, '1');
        EXPECT_NE(PairingCode(FingerprintA, FingerprintB, n3, n2), PairingCode(FingerprintA, other, n3, n2));
        EXPECT_NE(PairingCode(FingerprintA, FingerprintB, n3, n2), PairingCode(FingerprintA, FingerprintB, n3, std::string(PairingNonceChars, '2')));
        EXPECT_NE(PairingCode(FingerprintA, FingerprintB, n3, n2), PairingCode(FingerprintA, FingerprintB, std::string(PairingNonceChars, '3'), n2));
    }

    TEST(Pairing, ACommitmentHidesItsNonceAndOnlyFitsIt)
    {
        const std::string nonce = PairingNonce();
        const std::string commit = PairingCommit(nonce);
        EXPECT_TRUE(ValidPairingHex(commit));
        EXPECT_NE(commit, nonce);
        EXPECT_EQ(commit, PairingCommit(nonce));
        EXPECT_NE(commit, PairingCommit(PairingNonce()));
        EXPECT_FALSE(ValidPairingHex(""));
        EXPECT_FALSE(ValidPairingHex(std::string(PairingNonceChars, 'G')));
        EXPECT_FALSE(ValidPairingHex(std::string(PairingNonceChars - 1, 'a')));
    }

    TEST(OnLink, MatchesTheInterfaceNetwork)
    {
        const std::vector<Iface> ifaces{{"wlan0", ParseIpv4("192.168.1.20"), ParseIpv4("255.255.255.0"), ParseIpv4("192.168.1.255")}};
        EXPECT_TRUE(OnLink(ParseIpv4("192.168.1.99"), ifaces));
        EXPECT_FALSE(OnLink(ParseIpv4("192.168.2.99"), ifaces));
        EXPECT_FALSE(OnLink(ParseIpv4("8.8.8.8"), ifaces));
        EXPECT_TRUE(IsOwnAddress(ParseIpv4("192.168.1.20"), ifaces));
    }

    TEST(OnLink, WorksWithPublicAddressesOnTheSameNetwork)
    {
        const std::vector<Iface> ifaces{{"wlan0", ParseIpv4("130.15.4.7"), ParseIpv4("255.255.252.0"), ParseIpv4("130.15.7.255")}};
        EXPECT_TRUE(OnLink(ParseIpv4("130.15.5.9"), ifaces));
        EXPECT_FALSE(OnLink(ParseIpv4("130.15.8.9"), ifaces));
    }

    TEST(Stats, VramRidesAsTheLastDiskTriple)
    {
        PeerStats stats;
        stats.known = true;
        stats.cpuPercent = 10;
        stats.cores = 8;
        stats.memUsed = 4e9;
        stats.memTotal = 16e9;
        stats.disks = {{"/", 50e9, 100e9}};
        stats.gpus = {{"RTX", 2e9, 8e9}};
        const Fields encoded = EncodeStats(stats);
        const std::optional<PeerStats> parsed = ParseStats(encoded);
        ASSERT_TRUE(parsed.has_value());
        ASSERT_EQ(parsed->disks.size(), 1u);
        EXPECT_EQ(parsed->disks[0].name, "/");
        EXPECT_EQ(parsed->gpus, (std::vector<VideoMemory>{{"RTX", 2e9, 8e9}}));
    }

    TEST(Stats, EveryGpuTravelsWithTheBiggestLastForOlderGibsons)
    {
        PeerStats stats;
        stats.known = true;
        stats.memTotal = 16e9;
        stats.disks.assign(MaxPeerDisks, PeerDisk{"/", 1, 2});
        stats.gpus = {{"Radeon AI PRO R9700", 9e9, 32e9}, {"Radeon 610M", 3e8, 2e9}};
        const Fields encoded = EncodeStats(stats);
        // An older Gibson keeps the last vram triple it reads: the dedicated card.
        const auto last = std::find_if(encoded.rbegin(), encoded.rend(), [](const std::string& field) { return IsVramStatsDiskName(field); });
        ASSERT_NE(last, encoded.rend());
        EXPECT_EQ(*last, "vram Radeon AI PRO R9700");
        // Back in order, the biggest first, even after a full list of disks.
        const std::optional<PeerStats> parsed = ParseStats(encoded);
        ASSERT_TRUE(parsed.has_value());
        EXPECT_EQ(parsed->disks.size(), MaxPeerDisks);
        EXPECT_EQ(parsed->gpus, stats.gpus);
    }

    TEST(Stats, SharedMemoryTravelsAsSuchAndAfterTheCardsWithVram)
    {
        PeerStats stats;
        stats.known = true;
        stats.memTotal = 64e9;
        stats.gpus = {{"NVIDIA GeForce RTX 4090 Laptop GPU", 1e9, 16e9}, {"Intel Arc Graphics", 3e8, 32e9, true}};
        const Fields encoded = EncodeStats(stats);
        EXPECT_NE(std::find(encoded.begin(), encoded.end(), "vram shared Intel Arc Graphics"), encoded.end());
        // An older Gibson keeps the last: the card with VRAM, though the shared memory is bigger.
        const auto last = std::find_if(encoded.rbegin(), encoded.rend(), [](const std::string& field) { return IsVramStatsDiskName(field); });
        EXPECT_EQ(*last, "vram NVIDIA GeForce RTX 4090 Laptop GPU");
        const std::optional<PeerStats> parsed = ParseStats(encoded);
        ASSERT_TRUE(parsed.has_value());
        EXPECT_EQ(parsed->gpus, stats.gpus);
        EXPECT_EQ(VramModelFromStatsDiskName("vram shared"), "");
        EXPECT_TRUE(IsSharedVramStatsDiskName("vram shared"));
        EXPECT_FALSE(IsSharedVramStatsDiskName("vram sharedness"));
    }

    TEST(Stats, OldFramesStillParseWithoutVramFields)
    {
        const Fields fields{"STATS", "20", "4", "4000000000", "16000000000", "/", "50000000000", "100000000000"};
        const std::optional<PeerStats> parsed = ParseStats(fields);
        ASSERT_TRUE(parsed.has_value());
        EXPECT_TRUE(parsed->gpus.empty());
        EXPECT_EQ(parsed->disks.size(), 1u);
        EXPECT_TRUE(parsed->ports.empty());
    }

    TEST(PrismModel, RoundTripsAKeyOrNone)
    {
        const std::string key(64, 'c');
        EXPECT_EQ(ParsePrismModel(EncodePrismModel(key)), std::optional<std::string>{key});
        EXPECT_EQ(ParsePrismModel(EncodePrismModel("")), std::optional<std::string>{""});
        // Fields past the key are for later versions.
        EXPECT_EQ(ParsePrismModel({"PRISMMODEL", key, "later"}), std::optional<std::string>{key});
        // Not a key: refused, so nothing but 64 hex digits is ever looked up or fetched.
        EXPECT_FALSE(ParsePrismModel({"PRISMMODEL", "../../etc/passwd"}));
        EXPECT_FALSE(ParsePrismModel({"PRISMMODEL", std::string(64, 'C')}));
        EXPECT_FALSE(ParsePrismModel({"PRISMMODEL", std::string(63, 'c')}));
        EXPECT_FALSE(ParsePrismModel({"WEBPORT", key}));
    }

    TEST(NetLinks, RoundTripAndRefuseWhatIsMalformed)
    {
        const std::vector<PeerLink> links{{"enp2s0", "192.168.50.178", 'e', true}, {"wlp8s0", "192.168.50.141", 'w', true}, {"wg0", "", 'v', false}};
        const Fields frame = EncodeNetLinks(links);
        EXPECT_EQ(frame, (Fields{"NETLINKS", "3", "enp2s0", "192.168.50.178", "e", "1", "wlp8s0", "192.168.50.141", "w", "1", "wg0", "-", "v", "0"}));
        EXPECT_EQ(ParseNetLinks(frame), std::optional<std::vector<PeerLink>>{links});
        // At most MaxPeerLinks go.
        EXPECT_EQ(EncodeNetLinks(std::vector<PeerLink>(12, links[0])).size(), 2 + MaxPeerLinks * 4);
        EXPECT_EQ(ParseNetLinks({"NETLINKS", "0"}), std::optional<std::vector<PeerLink>>{std::vector<PeerLink>{}});
        EXPECT_FALSE(ParseNetLinks({"NETLINKS", "1", "eth0", "not-an-address", "e", "1"}));
        EXPECT_FALSE(ParseNetLinks({"NETLINKS", "1", "eth0", "-", "x", "1"}));
        EXPECT_FALSE(ParseNetLinks({"NETLINKS", "1", "eth0", "-", "e", "yes"}));
        EXPECT_FALSE(ParseNetLinks({"NETLINKS", "2", "eth0", "-", "e", "1"}));
        EXPECT_FALSE(ParseNetLinks({"NETLINKS", "9", "a", "-", "e", "1"}));
        EXPECT_FALSE(ParseNetLinks({"CPUTEMP", "60"}));
    }

    TEST(CpuTemp, RoundTripsAndClamps)
    {
        EXPECT_EQ(ParseCpuTemp(EncodeCpuTemp(65)), std::optional<int>{65});
        EXPECT_EQ(ParseCpuTemp(EncodeCpuTemp(0)), std::optional<int>{0});
        EXPECT_EQ(ParseCpuTemp(EncodeCpuTemp(900)), std::optional<int>{MaxCpuCelsius});
        EXPECT_FALSE(ParseCpuTemp({"CPUTEMP"}));
        EXPECT_FALSE(ParseCpuTemp({"CPUTEMP", "151"}));
        EXPECT_FALSE(ParseCpuTemp({"CPUTEMP", "-5"}));
        EXPECT_FALSE(ParseCpuTemp({"CPUTEMP", "hot"}));
        EXPECT_FALSE(ParseCpuTemp({"WEBPORT", "65"}));
    }

    TEST(ShowFlag, RoundTripsOnAndOff)
    {
        EXPECT_EQ(ParseShow(EncodeShow(true)), std::optional<bool>{true});
        EXPECT_EQ(ParseShow(EncodeShow(false)), std::optional<bool>{false});
        EXPECT_EQ(EncodeShow(true), (Fields{"SHOW", "1"}));
        EXPECT_EQ(EncodeShow(false), (Fields{"SHOW", "0"}));
        EXPECT_FALSE(ParseShow({"SHOW"}));
        EXPECT_FALSE(ParseShow({"SHOW", "2"}));
        EXPECT_FALSE(ParseShow({"SHOW", "1", "extra"}));
        EXPECT_FALSE(ParseShow({"WEBPORT", "1"}));
    }

    TEST(WebPort, RoundTripsIncludingOff)
    {
        EXPECT_EQ(ParseWebPort(EncodeWebPort(47616)), std::optional<uint16_t>{47616});
        EXPECT_EQ(ParseWebPort(EncodeWebPort(0)), std::optional<uint16_t>{0});
        EXPECT_FALSE(ParseWebPort({"WEBPORT"}));
        EXPECT_FALSE(ParseWebPort({"WEBPORT", "70000"}));
        EXPECT_FALSE(ParseWebPort({"WEBPORT", "abc"}));
        EXPECT_FALSE(ParseWebPort({"PORTNAMES", "80"}));
        EXPECT_FALSE(ParseWebPort({"WEBPORT", "80", "extra"}));
    }

    TEST(PortNames, RoundTripSortedByPort)
    {
        const std::vector<PeerPortName> names{{48577, "hermes", "hermes"}, {41389, "", "claude"}, {27500, "dns", ""}};
        const std::optional<std::vector<PeerPortName>> parsed = ParsePortNames(EncodePortNames(names));
        ASSERT_TRUE(parsed.has_value());
        ASSERT_EQ(parsed->size(), 3u);
        EXPECT_EQ((*parsed)[0], (PeerPortName{27500, "dns", ""}));
        EXPECT_EQ((*parsed)[1], (PeerPortName{41389, "", "claude"}));
        EXPECT_EQ((*parsed)[2], (PeerPortName{48577, "hermes", "hermes"}));
        EXPECT_TRUE(ParsePortNames(EncodePortNames({}))->empty());
    }

    TEST(PortNames, RefusesWhatDoesNotAddUp)
    {
        EXPECT_FALSE(ParsePortNames({"STATS", "1", "22", "", "sshd"}));
        EXPECT_FALSE(ParsePortNames({"PORTNAMES", "2", "22", "", "sshd"}));
        EXPECT_FALSE(ParsePortNames({"PORTNAMES", "1", "0", "", "sshd"}));
        EXPECT_FALSE(ParsePortNames({"PORTNAMES", "1", "70000", "", "sshd"}));
        EXPECT_FALSE(ParsePortNames({"PORTNAMES", "99", "22", "", "sshd"}));
        // Names are cut to size.
        const auto long_ = ParsePortNames({"PORTNAMES", "1", "22", "", std::string(200, 'a')});
        ASSERT_TRUE(long_.has_value());
        EXPECT_LE((*long_)[0].process.size(), 32u);
    }

    TEST(Stats, PortsTrailerRoundTrips)
    {
        PeerStats stats;
        stats.known = true;
        stats.cpuPercent = 5;
        stats.cores = 4;
        stats.memUsed = 1e9;
        stats.memTotal = 8e9;
        stats.disks.push_back({"/", 1e9, 2e9});
        stats.ports = {{22, PortListening}, {11434, PortListening | PortExposed}, {12000, PortInstalled}};
        const Fields encoded = EncodeStats(stats);
        const std::optional<PeerStats> parsed = ParseStats(encoded);
        ASSERT_TRUE(parsed.has_value());
        EXPECT_EQ(parsed->ports, stats.ports);
        ASSERT_EQ(parsed->disks.size(), 1u);
    }

    TEST(Stats, PortsTrailerWithoutDisks)
    {
        const Fields fields{"STATS", "0", "1", "0", "1000", "SVC", "1", "11434", "1"};
        const std::optional<PeerStats> parsed = ParseStats(fields);
        ASSERT_TRUE(parsed.has_value());
        ASSERT_EQ(parsed->ports.size(), 1u);
        EXPECT_EQ(parsed->ports[0], (PeerPort{11434, PortListening}));
    }

    TEST(Stats, PortsTrailerWithTheWrongCountIsNotATrailer)
    {
        // The count says two but one follows: it reads as a disk, and the fields do not fit.
        const Fields fields{"STATS", "0", "1", "0", "1000", "SVC", "2", "11434", "1"};
        EXPECT_FALSE(ParseStats(fields).has_value());
    }

    TEST(Stats, PortsTrailerRejectsJunk)
    {
        const Fields badPort{"STATS", "0", "1", "0", "1000", "SVC", "1", "99999", "1"};
        EXPECT_FALSE(ParseStats(badPort).has_value());
        const Fields badFlags{"STATS", "0", "1", "0", "1000", "SVC", "1", "80", "9"};
        EXPECT_FALSE(ParseStats(badFlags).has_value());
        const Fields negative{"STATS", "0", "1", "0", "1000", "SVC", "1", "-80", "1"};
        EXPECT_FALSE(ParseStats(negative).has_value());
    }

    TEST(Stats, TooManyPortsAreNotSent)
    {
        PeerStats stats;
        stats.known = true;
        for (int i = 0; i < 100; ++i)
        {
            stats.ports.push_back({static_cast<uint16_t>(1000 + i), PortListening});
        }
        const std::optional<PeerStats> parsed = ParseStats(EncodeStats(stats));
        ASSERT_TRUE(parsed.has_value());
        EXPECT_EQ(parsed->ports.size(), MaxPeerPorts);
    }

    TEST(Stats, LegacyOllamaTrailerBecomesAPort)
    {
        const Fields running{"STATS", "0", "1", "0", "1000", "OLLAMA", "2"};
        const std::optional<PeerStats> parsed = ParseStats(running);
        ASSERT_TRUE(parsed.has_value());
        ASSERT_EQ(parsed->ports.size(), 1u);
        EXPECT_EQ(parsed->ports[0], (PeerPort{11434, PortListening}));
        const Fields installed{"STATS", "0", "1", "0", "1000", "OLLAMA", "1"};
        EXPECT_EQ(ParseStats(installed)->ports[0], (PeerPort{11434, PortInstalled}));
        const Fields absent{"STATS", "0", "1", "0", "1000", "OLLAMA", "0"};
        EXPECT_TRUE(ParseStats(absent)->ports.empty());
    }
}
