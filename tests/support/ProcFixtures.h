#pragma once

// What /proc files look like, for the parser and probe tests.

namespace Gibson::ProcFixtures
{
    inline constexpr const char* Meminfo = "MemTotal:       16000000 kB\n"
                                    "MemFree:         1000000 kB\n"
                                    "MemAvailable:    6000000 kB\n"
                                    "SwapTotal:       8000000 kB\n"
                                    "SwapFree:        7000000 kB\n";

    inline constexpr const char* Stat = "cpu  100 0 50 800 50 0 0 0 0 0\n"
                                 "cpu0 60 0 20 400 20 0 0 0 0 0\n"
                                 "cpu1 40 0 30 400 30 0 0 0 0 0\n"
                                 "intr 12345\n";

    inline constexpr const char* NetDev =
        "Inter-|   Receive                                                |  Transmit\n"
        " face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets errs drop fifo colls carrier compressed\n"
        "    lo:  858343    8856    0    0    0     0          0         0   858343    8856    0    0    0     0       0          0\n"
        "  eth0: 1000 10 2 1 0 0 0 0 2000 20 3 4 0 0 0 0\n"
        " wlan0: 300 3 0 0 0 0 0 0 400 4 0 0 0 0 0 0\n";

    inline constexpr const char* Snmp =
        "Ip: Forwarding DefaultTTL\n"
        "Ip: 1 64\n"
        "Tcp: RtoAlgorithm RtoMin RtoMax MaxConn ActiveOpens PassiveOpens AttemptFails EstabResets CurrEstab InSegs OutSegs RetransSegs\n"
        "Tcp: 1 200 120000 -1 1201 214 44 71 13 5000 4000 120\n";

    // Header, then: listening on 127.0.0.53:53 and 0.0.0.0:8123; established
    // 192.168.1.10:41000 → 93.184.216.34:443; connecting to 10.0.0.2:22;
    // a connection in to :8123; one to loopback; one in TIME_WAIT (06).
    inline constexpr const char* Tcp =
        "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n"
        "   0: 3500007F:0035 00000000:0000 0A 00000000:00000000 00:00000000 00000000   193        0 11146 1\n"
        "   1: 00000000:1FBB 00000000:0000 0A 00000000:00000000 00:00000000 00000000  1000        0 22222 1\n"
        "   2: 0A01A8C0:A028 22D8B85D:01BB 01 00000000:00000000 00:00000000 00000000  1000        0 33333 1\n"
        "   3: 0A01A8C0:A029 0200000A:0016 02 00000000:00000000 00:00000000 00000000  1000        0 44444 1\n"
        "   4: 0A01A8C0:1FBB 0300000A:C350 01 00000000:00000000 00:00000000 00000000  1000        0 55555 1\n"
        "   5: 0100007F:A02A 0100007F:1F90 01 00000000:00000000 00:00000000 00000000  1000        0 66666 1\n"
        "   6: 0A01A8C0:A02B 22D8B85D:01BB 06 00000000:00000000 00:00000000 00000000  1000        0 77777 1\n";

    inline constexpr const char* Mounts = "/dev/nvme0n1p8 / btrfs rw,relatime 0 0\n"
                                   "/dev/nvme0n1p8 /home btrfs rw,relatime 0 0\n"
                                   "proc /proc proc rw 0 0\n"
                                   "/dev/sda1 /media/My\\040Disk vfat rw 0 0\n";

    inline constexpr const char* Diskstats = " 259       0 nvme0n1 163568 14169 14481779 101739 430953 3738 16865050 1375712 0 88583\n"
                                      " 259       8 nvme0n1p8 100 0 500 0 200 0 700 0 0 0\n"
                                      "   7       0 loop0 1 2\n";
    
}
