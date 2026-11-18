#pragma once

// Pieces of POSIX that the shared sources use, filled in on Windows so those
// files still compile. Linux includes the real headers instead.

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <sys/stat.h>
#include <sys/types.h>

#include <cstdint>
#include <string>
#include <vector>

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif
#ifndef O_DIRECTORY
#define O_DIRECTORY 0
#endif
#ifndef O_NONBLOCK
#define O_NONBLOCK 0
#endif

struct FTW
{
    int base{};
    int level{};
};

constexpr int FTW_F = 0;
constexpr int FTW_D = 1;
constexpr int FTW_DP = 2;
constexpr int FTW_SL = 3;
constexpr int FTW_PHYS = 1;
constexpr int FTW_DEPTH = 2;

// Depth-first, without following links (FTW_PHYS | FTW_DEPTH). `fn` is the same shape glibc uses.
int nftw(const char* path, int (*fn)(const char*, const struct stat*, int, struct FTW*), int descriptors, int flags);

struct statvfs
{
    uint64_t f_bavail{};
    uint64_t f_bfree{};
    uint64_t f_blocks{};
    uint64_t f_frsize{1};
};

int statvfs(const char* path, struct statvfs* out);

// Does not follow a reparse point. A link leaves `st_mode` as neither file nor directory.
int lstat(const char* path, struct stat* out);

std::wstring Widen(const std::string& text);
std::string Narrow(const std::wstring& text);

// Ends `pid` and every process that still has it as an ancestor.
void KillProcessTree(unsigned long pid);
// One CreateProcess command line, with the quoting Windows expects.
std::wstring CommandLine(const std::vector<std::string>& args);

#endif
