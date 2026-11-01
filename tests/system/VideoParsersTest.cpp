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
