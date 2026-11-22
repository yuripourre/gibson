#pragma once

// The meshes of CPU prisms, as connections reach them: the one this computer
// shows, which PRISMMESH serves to whoever is paired, and one a paired
// computer sets here with SETPRISM. The app gives the reader (its model
// store) and the setter; connections call them on their own threads.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace Gibson
{
    // A mesh sent either way is no bigger: 8000 triangles take well under it.
    inline constexpr size_t MaxPrismMeshBytes = 2 * 1024 * 1024;

    class PrismMeshes
    {
    public:
        // The stored mesh named `key`, empty when it is not here; may run on any thread.
        using Reader = std::function<std::vector<uint8_t>(const std::string& key)>;
        // A paired computer (its fingerprint) set our prism to `bytes`, the mesh `key`
        // names (checked), or cleared it (both empty); from a connection's thread.
        using Setter = std::function<void(const std::string& peer, const std::string& key, std::vector<uint8_t> bytes)>;

        void SetShown(const std::string& key);
        std::string Shown() const;
        void SetReader(Reader reader);
        void SetSetter(Setter setter);

        // The shown mesh's bytes, and only its: empty for any other key.
        std::vector<uint8_t> Read(const std::string& key) const;
        // Hands a set on; false when the app takes none.
        bool Set(const std::string& peer, const std::string& key, std::vector<uint8_t> bytes) const;

    private:
        mutable std::mutex m_mutex;
        std::string m_shown;
        Reader m_reader;
        Setter m_setter;
    };
}
