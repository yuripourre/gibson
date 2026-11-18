// The local API and the attach bridge, on a named pipe in place of a unix socket.
// A slot id stands in for the fd: a HANDLE does not fit in an int.

#include "LocalApi.h"

#include <winsock2.h>
#include <windows.h>
#include <sddl.h>

#include <glib.h>
#include <glib/gstdio.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace Gibson
{
    namespace
    {
        constexpr int SlotCount = 64;
        constexpr DWORD PipeBufferBytes = 64 * 1024;
        constexpr int PeekStepMs = 20;
        constexpr unsigned long long FnvOffset = 14695981039346656037ull;
        constexpr unsigned long long FnvPrime = 1099511628211ull;
        constexpr int PrivateFolderMode = 0700;
        constexpr DWORD ReadWaitMs = 1000;

#ifndef PIPE_REJECT_REMOTE_CLIENTS
        constexpr DWORD PipeRejectRemote = 0x8;
#else
        constexpr DWORD PipeRejectRemote = PIPE_REJECT_REMOTE_CLIENTS;
#endif

        struct Slot
        {
            HANDLE handle{INVALID_HANDLE_VALUE};
            OVERLAPPED over{};
            bool listener{};
            bool overlapped{};
            bool connectPending{};
            std::wstring name;
        };

        std::mutex g_mutex;
        std::array<Slot, SlotCount> g_slots;

        Slot* Find(int id)
        {
            if (id < 0 || id >= SlotCount || g_slots[static_cast<size_t>(id)].handle == INVALID_HANDLE_VALUE)
            {
                return nullptr;
            }
            return &g_slots[static_cast<size_t>(id)];
        }

        int Take()
        {
            for (int i = 0; i < SlotCount; ++i)
            {
                if (g_slots[static_cast<size_t>(i)].handle == INVALID_HANDLE_VALUE && !g_slots[static_cast<size_t>(i)].connectPending)
                {
                    g_slots[static_cast<size_t>(i)] = {};
                    g_slots[static_cast<size_t>(i)].handle = nullptr;
                    return i;
                }
            }
            return -1;
        }

        std::wstring PipeName(const std::string& path)
        {
            unsigned long long hash = FnvOffset;
            for (const unsigned char c : path)
            {
                hash ^= c;
                hash *= FnvPrime;
            }
            wchar_t text[64];
            swprintf(text, 64, L"\\\\.\\pipe\\gibson-%016llx", hash);
            return text;
        }

        class UserSecurity
        {
        public:
            UserSecurity()
            {
                HANDLE token = nullptr;
                if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
                {
                    return;
                }
                DWORD bytes = 0;
                GetTokenInformation(token, TokenUser, nullptr, 0, &bytes);
                std::vector<char> buffer(bytes);
                if (bytes > 0 && GetTokenInformation(token, TokenUser, buffer.data(), bytes, &bytes))
                {
                    LPWSTR sid = nullptr;
                    if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &sid))
                    {
                        const std::wstring sddl = L"D:(A;;GA;;;" + std::wstring(sid) + L")";
                        LocalFree(sid);
                        ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &m_descriptor, nullptr);
                    }
                }
                CloseHandle(token);
                if (m_descriptor != nullptr)
                {
                    m_attributes.nLength = sizeof(m_attributes);
                    m_attributes.lpSecurityDescriptor = m_descriptor;
                }
            }

            ~UserSecurity()
            {
                if (m_descriptor != nullptr)
                {
                    LocalFree(m_descriptor);
                }
            }

            SECURITY_ATTRIBUTES* get() { return m_descriptor ? &m_attributes : nullptr; }

        private:
            PSECURITY_DESCRIPTOR m_descriptor{};
            SECURITY_ATTRIBUTES m_attributes{};
        };

        HANDLE MakePipe(const std::wstring& name)
        {
            UserSecurity security;
            return CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PipeRejectRemote, PIPE_UNLIMITED_INSTANCES, PipeBufferBytes, PipeBufferBytes, 0,
                security.get());
        }

        void Release(int id)
        {
            Slot& slot = g_slots[static_cast<size_t>(id)];
            if (slot.over.hEvent != nullptr)
            {
                CloseHandle(slot.over.hEvent);
            }
            if (slot.handle != nullptr && slot.handle != INVALID_HANDLE_VALUE)
            {
                CloseHandle(slot.handle);
            }
            slot = {};
            slot.handle = INVALID_HANDLE_VALUE;
        }

        bool WriteHandle(HANDLE handle, bool overlapped, std::string_view bytes)
        {
            size_t done = 0;
            while (done < bytes.size())
            {
                DWORD wrote = 0;
                OVERLAPPED over{};
                over.hEvent = overlapped ? CreateEventW(nullptr, TRUE, FALSE, nullptr) : nullptr;
                const BOOL ok = WriteFile(handle, bytes.data() + done, static_cast<DWORD>(bytes.size() - done), &wrote, overlapped ? &over : nullptr);
                if (!ok && overlapped && GetLastError() == ERROR_IO_PENDING)
                {
                    if (WaitForSingleObject(over.hEvent, INFINITE) == WAIT_OBJECT_0)
                    {
                        GetOverlappedResult(handle, &over, &wrote, FALSE);
                    }
                }
                if (over.hEvent != nullptr)
                {
                    CloseHandle(over.hEvent);
                }
                if (wrote == 0)
                {
                    return false;
                }
                done += wrote;
            }
            return true;
        }
    }

    int ListenPrivate(const std::string& path)
    {
        g_autofree char* folder = g_path_get_dirname(path.c_str());
        g_mkdir_with_parents(folder, PrivateFolderMode);
        const std::wstring name = PipeName(path);
        const HANDLE pipe = MakePipe(name);
        if (pipe == INVALID_HANDLE_VALUE)
        {
            return -1;
        }
        std::lock_guard lock(g_mutex);
        const int id = Take();
        if (id < 0)
        {
            CloseHandle(pipe);
            return -1;
        }
        Slot& slot = g_slots[static_cast<size_t>(id)];
        slot.handle = pipe;
        slot.listener = true;
        slot.overlapped = true;
        slot.name = name;
        return id;
    }

    int ConnectLocal(const std::string& path)
    {
        const HANDLE pipe = CreateFileW(PipeName(path).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE)
        {
            return -1;
        }
        std::lock_guard lock(g_mutex);
        const int id = Take();
        if (id < 0)
        {
            CloseHandle(pipe);
            return -1;
        }
        g_slots[static_cast<size_t>(id)].handle = pipe;
        return id;
    }

    bool FromThisUser(int fd)
    {
        std::lock_guard lock(g_mutex);
        Slot* slot = Find(fd);
        if (slot == nullptr || !ImpersonateNamedPipeClient(slot->handle))
        {
            return false;
        }
        HANDLE token = nullptr;
        const BOOL opened = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token);
        RevertToSelf();
        if (!opened)
        {
            return false;
        }
        DWORD bytes = 0;
        GetTokenInformation(token, TokenUser, nullptr, 0, &bytes);
        std::vector<char> theirs(bytes);
        const BOOL got = bytes > 0 && GetTokenInformation(token, TokenUser, theirs.data(), bytes, &bytes);
        CloseHandle(token);
        HANDLE self = nullptr;
        if (!got || !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &self))
        {
            return false;
        }
        DWORD selfBytes = 0;
        GetTokenInformation(self, TokenUser, nullptr, 0, &selfBytes);
        std::vector<char> mine(selfBytes);
        const BOOL gotSelf = selfBytes > 0 && GetTokenInformation(self, TokenUser, mine.data(), selfBytes, &selfBytes);
        CloseHandle(self);
        if (!gotSelf)
        {
            return false;
        }
        return EqualSid(reinterpret_cast<TOKEN_USER*>(theirs.data())->User.Sid, reinterpret_cast<TOKEN_USER*>(mine.data())->User.Sid) != FALSE;
    }

    bool SendAllFd(int fd, std::string_view bytes)
    {
        HANDLE handle = INVALID_HANDLE_VALUE;
        bool overlapped = false;
        {
            std::lock_guard lock(g_mutex);
            Slot* slot = Find(fd);
            if (slot == nullptr)
            {
                return false;
            }
            handle = slot->handle;
            overlapped = slot->overlapped;
        }
        return WriteHandle(handle, overlapped, bytes);
    }

    int WaitLocal(int fd, int timeoutMs)
    {
        std::unique_lock lock(g_mutex);
        Slot* slot = Find(fd);
        if (slot == nullptr)
        {
            return -1;
        }
        if (slot->listener)
        {
            if (!slot->connectPending)
            {
                slot->over.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                const BOOL connected = ConnectNamedPipe(slot->handle, &slot->over);
                if (connected || GetLastError() == ERROR_PIPE_CONNECTED)
                {
                    SetEvent(slot->over.hEvent);
                }
                slot->connectPending = true;
            }
            const HANDLE event = slot->over.hEvent;
            lock.unlock();
            return WaitForSingleObject(event, static_cast<DWORD>(std::max(timeoutMs, 0))) == WAIT_OBJECT_0 ? 1 : 0;
        }
        const HANDLE handle = slot->handle;
        lock.unlock();
        const int step = PeekStepMs;
        for (int waited = 0; waited <= timeoutMs; waited += step)
        {
            DWORD available = 0;
            if (!PeekNamedPipe(handle, nullptr, 0, nullptr, &available, nullptr))
            {
                return 1;
            }
            if (available > 0)
            {
                return 1;
            }
            if (waited + step > timeoutMs)
            {
                break;
            }
            Sleep(static_cast<DWORD>(step));
        }
        return 0;
    }

    int AcceptLocal(int listener)
    {
        std::lock_guard lock(g_mutex);
        Slot* slot = Find(listener);
        if (slot == nullptr || !slot->listener || !slot->connectPending)
        {
            return -1;
        }
        const HANDLE client = slot->handle;
        if (slot->over.hEvent != nullptr)
        {
            CloseHandle(slot->over.hEvent);
            slot->over.hEvent = nullptr;
        }
        slot->connectPending = false;
        slot->handle = MakePipe(slot->name);
        if (slot->handle == INVALID_HANDLE_VALUE)
        {
            slot->handle = client;
            return -1;
        }
        const int id = Take();
        if (id < 0)
        {
            CloseHandle(client);
            return -1;
        }
        Slot& accepted = g_slots[static_cast<size_t>(id)];
        accepted.handle = client;
        accepted.overlapped = true;
        return id;
    }

    int ReadLocal(int fd, char* buffer, size_t length)
    {
        HANDLE handle = INVALID_HANDLE_VALUE;
        bool overlapped = false;
        {
            std::lock_guard lock(g_mutex);
            Slot* slot = Find(fd);
            if (slot == nullptr)
            {
                return -1;
            }
            handle = slot->handle;
            overlapped = slot->overlapped;
        }
        DWORD got = 0;
        OVERLAPPED over{};
        over.hEvent = overlapped ? CreateEventW(nullptr, TRUE, FALSE, nullptr) : nullptr;
        const BOOL ok = ReadFile(handle, buffer, static_cast<DWORD>(length), &got, overlapped ? &over : nullptr);
        if (!ok && overlapped && GetLastError() == ERROR_IO_PENDING)
        {
            if (WaitForSingleObject(over.hEvent, ReadWaitMs) == WAIT_OBJECT_0)
            {
                GetOverlappedResult(handle, &over, &got, FALSE);
            }
            else
            {
                CancelIoEx(handle, &over);
                CloseHandle(over.hEvent);
                return -1;
            }
        }
        if (over.hEvent != nullptr)
        {
            CloseHandle(over.hEvent);
        }
        if (!ok && got == 0)
        {
            const DWORD error = GetLastError();
            return error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED ? 0 : -1;
        }
        return static_cast<int>(got);
    }

    void CloseLocal(int fd)
    {
        std::lock_guard lock(g_mutex);
        if (Find(fd) != nullptr)
        {
            Release(fd);
        }
    }

    void ShutdownLocal(int fd)
    {
        std::lock_guard lock(g_mutex);
        Slot* slot = Find(fd);
        if (slot == nullptr)
        {
            return;
        }
        CancelIoEx(slot->handle, nullptr);
        if (slot->listener || slot->overlapped)
        {
            DisconnectNamedPipe(slot->handle);
        }
    }

    void UnlinkLocal(const std::string&)
    {
    }
}
