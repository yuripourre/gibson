#include "VideoParsers.h"

#include "FakeFiles.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using TestSupport::FakeFiles;

    TEST(VideoParsers, ReadsMemInfoBytes)
    {
        EXPECT_EQ(ParseVramBytes("17179869184\n"), 17179869184u);
        EXPECT_EQ(ParseVramBytes(""), 0u);
    }

    TEST(VideoParsers, LargestPciBarFromResource)
    {
        const char* resource =
            "0x0000000077000000 0x0000000077ffffff 0x0000000000040200\n"
            "0x0000004000000000 0x00000043ffffffff 0x000000000014220c\n";
        EXPECT_EQ(LargestPciBarBytes(resource), 17179869184u);
    }

    TEST(VideoParsers, SumsFdinfoVramByClient)
    {
        FakeFiles files;
        files.Add("/proc/100/fdinfo/3",
            "drm-pdev:\t0000:01:00.0\n"
            "drm-client-id:\t7\n"
            "drm-memory-vram:\t1048576 KiB\n");
        files.Add("/proc/100/fdinfo/4",
            "drm-pdev:\t0000:01:00.0\n"
            "drm-client-id:\t7\n"
            "drm-resident-vram:\t524288 KiB\n");
        files.Add("/proc/200/fdinfo/1",
            "drm-pdev:\t0000:01:00.0\n"
            "drm-client-id:\t9\n"
            "drm-memory-vram:\t1024 KiB\n");
        files.Add("/proc/200/fdinfo/2",
            "drm-pdev:\t0000:00:02.0\n"
            "drm-client-id:\t1\n"
            "drm-resident-system0:\t999999 KiB\n");
        files.Add("/proc/999/fdinfo/1", "drm-pdev:\t0000:01:00.0\n");
        EXPECT_EQ(SumFdinfoVramForPdev(files, "0000:01:00.0"), (1048576u + 1024u) * 1024u);
    }

    namespace
    {
        struct CountingFiles : FakeFiles
        {
            std::string Read(const std::string& path) const override
            {
                ++reads;
                return FakeFiles::Read(path);
            }
            mutable int reads{};
        };

        constexpr const char* Pdev = "0000:01:00.0";
        std::string Client(int id, int kib)
        {
            return "drm-pdev:\t0000:01:00.0\ndrm-client-id:\t" + std::to_string(id) + "\ndrm-memory-vram:\t" + std::to_string(kib) + " KiB\n";
        }
    }

    TEST(VideoParsers, FdinfoSamplesReadOnlyTheGpuFilesOnceKnown)
    {
        CountingFiles files;
        files.Add("/proc/100/fdinfo/3", Client(7, 1000));
        files.Add("/proc/100/fdinfo/0", "pos:\t0\n");
        files.Add("/proc/100/fdinfo/1", "pos:\t0\n");
        FdinfoVram vram;
        EXPECT_EQ(vram.Sum(files, Pdev), 1000u * 1024);
        files.reads = 0;
        files.Add("/proc/100/fdinfo/3", Client(7, 2000));
        EXPECT_EQ(vram.Sum(files, Pdev), 2000u * 1024);
        EXPECT_EQ(files.reads, 1);
    }

    TEST(VideoParsers, FdinfoSeesNewProcessesAndForgetsGoneOnes)
    {
        FakeFiles files;
        files.Add("/proc/100/fdinfo/3", Client(7, 1000));
        FdinfoVram vram;
        EXPECT_EQ(vram.Sum(files, Pdev), 1000u * 1024);
        files.Add("/proc/200/fdinfo/5", Client(8, 500));
        EXPECT_EQ(vram.Sum(files, Pdev), 1500u * 1024);
        files.Add("/proc/100/fdinfo/3", "");
        EXPECT_EQ(vram.Sum(files, Pdev), 500u * 1024);
    }

    TEST(VideoParsers, FdinfoFindsLateFdsOfKnownProcessesOnTheFullScan)
    {
        FakeFiles files;
        files.Add("/proc/100/fdinfo/0", "pos:\t0\n");
        FdinfoVram vram;
        EXPECT_EQ(vram.Sum(files, Pdev), 0u);
        files.Add("/proc/100/fdinfo/9", Client(7, 1000));
        for (unsigned i = 1; i < FdinfoVram::FullScanEvery; ++i)
        {
            EXPECT_EQ(vram.Sum(files, Pdev), 0u);
        }
        EXPECT_EQ(vram.Sum(files, Pdev), 1000u * 1024);
    }

    TEST(VideoParsers, ParsesNvidiaModel)
    {
        FakeFiles files;
        files.Add("/proc/driver/nvidia/gpus/0000:01:00.0/information", "Model: \t Test GPU\nIRQ: 1\n");
        EXPECT_EQ(NvidiaModelName(files), "Test GPU");
    }

    TEST(VideoParsers, VramStatsDiskNameRoundTrip)
    {
        EXPECT_TRUE(IsVramStatsDiskName("vram"));
        EXPECT_TRUE(IsVramStatsDiskName("vram RTX"));
        EXPECT_EQ(VramModelFromStatsDiskName("vram RTX"), "RTX");
        EXPECT_EQ(VramStatsDiskName("RTX"), "vram RTX");
    }
}
