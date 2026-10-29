#include "BlockPass.h"

#include "Geometry.h"
#include "GlCommon.h"
#include "Theme.h"

namespace Gibson
{
    namespace
    {
        // Past the fog's end everything is fog; a little slack for the blend.
        constexpr float CullSlack = 2;
    }

    void BlockPass::SetBlocks(std::vector<BlockInstance> blocks, std::vector<InstanceRange> ranges)
    {
        m_blocks.Set(std::move(blocks));
        m_blockRanges = std::move(ranges);
    }

    void BlockPass::SetBlockRange(size_t index, const InstanceRange& range)
    {
        if (index < m_blockRanges.size())
        {
            m_blockRanges[index] = range;
        }
    }

    void BlockPass::SetLandBlocks(std::vector<BlockInstance> blocks, std::vector<InstanceRange> ranges)
    {
        m_landBlocks.Set(std::move(blocks));
        m_landRanges = std::move(ranges);
    }

    void BlockPass::Realize(bool useEs)
    {
        m_program = Link(BlockShader, useEs);
        const Mesh mesh = RoundedBox();
        m_meshIndexCount = static_cast<GLsizei>(mesh.indices.size());
        glGenBuffers(1, &m_meshVbo);
        glGenBuffers(1, &m_meshIbo);
        glBindBuffer(GL_ARRAY_BUFFER, m_meshVbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(MeshVertex)), mesh.vertices.data(), GL_STATIC_DRAW);
        // Filled through the array target: the element binding belongs to a vertex array.
        glBindBuffer(GL_ARRAY_BUFFER, m_meshIbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(uint16_t)), mesh.indices.data(), GL_STATIC_DRAW);
        // Both sets of blocks share the mesh, each with its own instances.
        const auto attributes = [this](GLuint vbo, size_t base) { BlockAttributes(m_meshVbo, m_meshIbo, vbo, base); };
        m_blocks.Realize(attributes);
        m_landBlocks.Realize(attributes);
        glBindVertexArray(0);
    }

    void BlockPass::Unrealize()
    {
        glDeleteProgram(m_program.id);
        const GLuint buffers[] = {m_meshVbo, m_meshIbo};
        glDeleteBuffers(2, buffers);
        m_meshVbo = m_meshIbo = 0;
        m_blocks.Unrealize();
        m_landBlocks.Unrealize();
    }

    void BlockPass::Upload()
    {
        m_blocks.Upload();
        m_landBlocks.Upload();
    }

    void BlockPass::Draw(const FrameParams& frame)
    {
        m_drawn = m_total = 0;
        if (m_blocks.Count() == 0 && m_landBlocks.Count() == 0)
        {
            return;
        }
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glFrontFace(GL_CCW);
        SetCommonUniforms(m_program, frame);
        const Vec3 sun = SunDirection();
        const Vec3 ground = frame.palette->hemiGround;
        glUniform3f(m_program.sunDir, sun.x, sun.y, sun.z);
        glUniform3f(m_program.skyDir, SkyDirection.x, SkyDirection.y, SkyDirection.z);
        glUniform3f(m_program.ground, ground.x, ground.y, ground.z);
        const Frustum frustum = FrustumFrom(frame.viewProj);
        for (auto [blocks, ranges] : {std::pair{&m_blocks, &m_blockRanges}, std::pair{&m_landBlocks, &m_landRanges}})
        {
            const auto count = static_cast<uint32_t>(blocks->Count());
            m_total += count;
            for (const auto& [first, run] : VisibleRuns(*ranges, frustum, frame.eye, frame.fogEnd + CullSlack, count))
            {
                blocks->BindFrom(first);
                glDrawElementsInstanced(GL_TRIANGLES, m_meshIndexCount, GL_UNSIGNED_SHORT, nullptr, static_cast<GLsizei>(run));
                m_drawn += run;
            }
        }
        glDisable(GL_CULL_FACE);
    }
}
