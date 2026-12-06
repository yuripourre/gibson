// The parsers take bytes from the network. None may crash, read past its input or accept
// what it should refuse, whatever arrives: random bytes, and good input cut or bent.

#include "Wire.h"

#include <gtest/gtest.h>

#include <random>

namespace Gibson
{
    namespace
    {
        constexpr int Rounds = 3000;

        std::string RandomBytes(std::mt19937& random, size_t length)
        {
            std::string bytes(length, '\0');
            for (char& c : bytes)
            {
                c = static_cast<char>(random() & 0xff);
            }
            return bytes;
        }

        // Cuts, flips and grows what was good.
        std::string Bent(std::mt19937& random, std::string good)
        {
            switch (random() % 4)
            {
            case 0:
                good.resize(random() % (good.size() + 1));
                break;
            case 1:
                if (!good.empty())
                {
                    good[random() % good.size()] = static_cast<char>(random() & 0xff);
                }
                break;
            case 2:
                good.insert(random() % (good.size() + 1), RandomBytes(random, 1 + random() % 8));
                break;
            default:
                good += std::string(random() % 400, '\n');
                break;
            }
            return good;
        }

        Fields Split(const std::string& bytes)
        {
            return ParseFields(bytes);
        }
    }

    TEST(WireFuzz, TheBeaconParserSurvivesAnything)
    {
        std::mt19937 random(1);
        Beacon good;
        good.fingerprint = std::string(FingerprintChars, 'a');
        good.port = 22;
        good.name = "desk";
        good.user = "me";
        const std::string encoded = EncodeBeacon(good);
        for (int i = 0; i < Rounds; ++i)
        {
            (void)ParseBeacon(RandomBytes(random, random() % (MaxBeaconBytes + 64)));
            if (const auto parsed = ParseBeacon(Bent(random, encoded)))
            {
                EXPECT_TRUE(ValidFingerprint(parsed->fingerprint));
                EXPECT_LE(parsed->name.size(), MaxBeaconBytes);
            }
        }
        EXPECT_TRUE(ParseBeacon(encoded).has_value());
        EXPECT_FALSE(ParseBeacon(std::string(MaxBeaconBytes + 1, 'x')).has_value());
        EXPECT_FALSE(ParseBeacon("").has_value());
    }

    TEST(WireFuzz, TheFieldParserAndTheLengthHeaderSurviveAnything)
    {
        std::mt19937 random(2);
        for (int i = 0; i < Rounds; ++i)
        {
            const std::string bytes = RandomBytes(random, random() % 600);
            (void)Split(bytes);
            unsigned char header[4];
            for (unsigned char& h : header)
            {
                h = static_cast<unsigned char>(random() & 0xff);
            }
            if (const auto length = FrameLength(header))
            {
                EXPECT_LE(*length, MaxFrameBytes);
            }
        }
        // The field cap is Channel's (it counts newlines before parsing); the parser itself must cope with many.
        EXPECT_NO_THROW((void)Split(std::string(MaxFrameBytes, '\n')));
    }

    TEST(WireFuzz, TheFrameParsersSurviveBentFramesAndRandomFields)
    {
        std::mt19937 random(3);
        PeerStats stats;
        stats.cpuPercent = 40;
        const std::vector<Fields> goods = {EncodeStats(stats), EncodePortNames({{22, "ssh", "sshd"}, {80, "web", "nginx"}}), EncodeWebPort(8080),
            EncodeShow(true), EncodeCpuTemp(55), EncodeNetLinks({{"eth0", "10.0.0.2", 'e', true}}),
            EncodePrismModel(std::string(64, 'a'))};
        for (int i = 0; i < Rounds; ++i)
        {
            for (const Fields& good : goods)
            {
                Fields fields = good;
                if (!fields.empty() && random() % 2 == 0)
                {
                    fields[random() % fields.size()] = RandomBytes(random, random() % 40);
                }
                if (random() % 3 == 0 && !fields.empty())
                {
                    fields.resize(random() % fields.size());
                }
                if (random() % 5 == 0)
                {
                    fields.insert(fields.end(), random() % 50, std::string("9"));
                }
                (void)ParseStats(fields);
                (void)ParsePortNames(fields);
                (void)ParseWebPort(fields);
                (void)ParseShow(fields);
                if (const auto temp = ParseCpuTemp(fields))
                {
                    EXPECT_LE(*temp, MaxCpuCelsius);
                }
                if (const auto links = ParseNetLinks(fields))
                {
                    EXPECT_LE(links->size(), static_cast<size_t>(MaxPeerLinks));
                }
                if (const auto key = ParsePrismModel(fields))
                {
                    EXPECT_TRUE(key->empty() || ValidMeshKey(*key));
                }
            }
        }
    }
}
