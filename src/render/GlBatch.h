#pragma once

#include <epoxy/gl.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <functional>
#include <memory>
#include <type_traits>
#include <vector>

namespace Gibson
{
    // Instances waiting to be drawn, and what of them the GPU has not seen
    // yet: everything after Set, or just the range Update touched. Pure CPU.
    template <typename T>
    class StagedInstances
    {
    public:
        struct Pending
        {
            enum class What
            {
                Nothing,
                All,
                Range,
            };
            What what{What::Nothing};
            size_t first{};
            size_t count{};
        };

        // The same instances again (a beat that moved something else) owe the
        // GPU nothing: it already holds them.
        void Set(std::vector<T> items)
        {
            if constexpr (std::is_trivially_copyable_v<T>)
            {
                if (!m_all && items.size() == m_items.size() && (items.empty() || std::memcmp(items.data(), m_items.data(), items.size() * sizeof(T)) == 0))
                {
                    return;
                }
            }
            m_items = std::move(items);
            m_all = true;
            m_first = m_last = -1;
        }

        // Replaces one instance; one that is not there (the instances were
        // replaced meanwhile) is ignored.
        void Update(size_t index, const T& item)
        {
            if (index >= m_items.size())
            {
                return;
            }
            m_items[index] = item;
            const auto i = static_cast<long>(index);
            m_first = m_first < 0 ? i : std::min(m_first, i);
            m_last = std::max(m_last, i);
        }

        // A new context has nothing; send everything again.
        void Invalidate() { m_all = true; }

        // What to upload now; afterwards nothing is pending.
        Pending Take()
        {
            Pending pending;
            if (m_all)
            {
                pending = {Pending::What::All, 0, m_items.size()};
                m_drawn = m_items.size();
            }
            else if (m_first >= 0)
            {
                pending = {Pending::What::Range, static_cast<size_t>(m_first), static_cast<size_t>(m_last - m_first + 1)};
            }
            m_all = false;
            m_first = m_last = -1;
            return pending;
        }

        const std::vector<T>& Items() const { return m_items; }
        // How many instances the GPU holds (as of the last Take).
        size_t Drawn() const { return m_drawn; }

    private:
        std::vector<T> m_items;
        bool m_all{};
        long m_first{-1};
        long m_last{-1};
        size_t m_drawn{};
    };

    // StagedInstances in a vertex buffer, with the vertex array that reads them.
    template <typename T>
    class InstanceBuffer
    {
    public:
        // `attributes` binds the instance attributes with the buffer bound,
        // reading from byte `base` on; it may bind shared buffers (a mesh) first.
        using Attributes = std::function<void(GLuint vbo, size_t base)>;
        void Realize(Attributes attributes)
        {
            m_attributes = std::move(attributes);
            glGenVertexArrays(1, &m_vao);
            glGenBuffers(1, &m_vbo);
            glBindVertexArray(m_vao);
            m_attributes(m_vbo, 0);
            m_base = 0;
            m_staged.Invalidate();
        }

        void Unrealize()
        {
            glDeleteVertexArrays(1, &m_vao);
            glDeleteBuffers(1, &m_vbo);
            m_vao = m_vbo = 0;
        }

        void Set(std::vector<T> items) { m_staged.Set(std::move(items)); }
        void Update(size_t index, const T& item) { m_staged.Update(index, item); }

        void Upload()
        {
            const auto pending = m_staged.Take();
            const std::vector<T>& items = m_staged.Items();
            using What = typename StagedInstances<T>::Pending::What;
            if (pending.what == What::All)
            {
                glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
                // Orphan and refill so the driver never waits on a frame in flight.
                glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(items.size() * sizeof(T)), items.empty() ? nullptr : items.data(),
                    GL_DYNAMIC_DRAW);
            }
            else if (pending.what == What::Range)
            {
                // Hover and animation only touch a few instances.
                glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
                glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(pending.first * sizeof(T)),
                    static_cast<GLsizeiptr>(pending.count * sizeof(T)), &items[pending.first]);
            }
        }

        GLsizei Count() const { return static_cast<GLsizei>(m_staged.Drawn()); }
        // Binds the vertex array to draw from.
        void Bind() { BindFrom(0); }
        // Binds it so that instance 0 of a draw is instance `first` of the
        // buffer (GLES 3 has no base instance).
        void BindFrom(size_t first)
        {
            glBindVertexArray(m_vao);
            if (first * sizeof(T) != m_base)
            {
                m_base = first * sizeof(T);
                m_attributes(m_vbo, m_base);
            }
        }

    private:
        StagedInstances<T> m_staged;
        Attributes m_attributes;
        GLuint m_vao{};
        GLuint m_vbo{};
        // Where the vertex array's instance attributes start reading.
        size_t m_base{};
    };

    // A texture atlas: the image waits until the context is current, then
    // replaces the texture.
    template <typename Image>
    struct AtlasTexture
    {
        std::shared_ptr<Image> pending;
        GLuint texture{};
        // Whether an image has been uploaded since the context was made.
        bool ready{};
    };
}
