#include "ModelPass.h"

#include "GlCommon.h"
#include "Theme.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        void ModelAttributes(GLuint meshVbo, GLuint meshIbo, GLuint instVbo, size_t base)
        {
            glBindBuffer(GL_ARRAY_BUFFER, meshVbo);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ModelVertex), reinterpret_cast<const void*>(offsetof(ModelVertex, position)));
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(ModelVertex), reinterpret_cast<const void*>(offsetof(ModelVertex, normal)));
            glEnableVertexAttribArray(2);
            glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(ModelVertex), reinterpret_cast<const void*>(offsetof(ModelVertex, color)));
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, meshIbo);
            glBindBuffer(GL_ARRAY_BUFFER, instVbo);
            constexpr GLsizei stride = sizeof(ModelInstance);
            InstanceAttribute(3, 3, stride, base + offsetof(ModelInstance, position));
            InstanceAttribute(4, 1, stride, base + offsetof(ModelInstance, scale));
            InstanceAttribute(5, 3, stride, base + offsetof(ModelInstance, tint));
            InstanceAttribute(6, 1, stride, base + offsetof(ModelInstance, glow));
        }
    }

    void ModelPass::SetBatches(std::vector<ModelDrawBatch> batches)
    {
        m_batches = std::move(batches);
        std::unordered_map<const ModelMesh*, GpuMesh> next;
        for (const ModelDrawBatch& batch : m_batches)
        {
            if (!batch.mesh)
            {
                continue;
            }
            const ModelMesh* key = batch.mesh.get();
            if (next.find(key) != next.end())
            {
                continue;
            }
            if (const auto it = m_gpu.find(key); it != m_gpu.end())
            {
                next.emplace(key, std::move(it->second));
            }
        }
        for (auto& [mesh, gpu] : m_gpu)
        {
            if (next.find(mesh) == next.end())
            {
                // No GL context is current here (setters only stage): freed in Upload().
                m_retired.push_back(std::move(gpu));
            }
        }
        m_gpu = std::move(next);
    }

    void ModelPass::Free(GpuMesh& gpu)
    {
        gpu.instances.Unrealize();
        const GLuint buffers[] = {gpu.meshVbo, gpu.meshIbo};
        glDeleteBuffers(2, buffers);
        gpu.meshVbo = gpu.meshIbo = 0;
    }

    void ModelPass::UpdateInstance(size_t batch, size_t index, const ModelInstance& instance)
    {
        if (batch >= m_batches.size())
        {
            return;
        }
        if (index >= m_batches[batch].instances.size())
        {
            return;
        }
        m_batches[batch].instances[index] = instance;
        if (const ModelMesh* mesh = m_batches[batch].mesh.get())
        {
            if (const auto it = m_gpu.find(mesh); it != m_gpu.end())
            {
                it->second.instances.Update(index, instance);
            }
        }
    }

    void ModelPass::Realize(bool useEs)
    {
        m_program = Link(ModelShader, useEs);
        m_realized = true;
    }

    void ModelPass::Unrealize()
    {
        if (!m_realized)
        {
            return;
        }
        glDeleteProgram(m_program.id);
        m_program.id = 0;
        for (auto& [mesh, gpu] : m_gpu)
        {
            (void)mesh;
            Free(gpu);
        }
        m_gpu.clear();
        for (GpuMesh& gpu : m_retired)
        {
            Free(gpu);
        }
        m_retired.clear();
        m_realized = false;
    }

    void ModelPass::Upload()
    {
        if (!m_realized)
        {
            return;
        }
        for (GpuMesh& gpu : m_retired)
        {
            Free(gpu);
        }
        m_retired.clear();
        for (ModelDrawBatch& batch : m_batches)
        {
            if (!batch.mesh || batch.instances.empty())
            {
                continue;
            }
            GpuMesh& gpu = m_gpu[batch.mesh.get()];
            if (gpu.meshVbo == 0)
            {
                glGenBuffers(1, &gpu.meshVbo);
                glGenBuffers(1, &gpu.meshIbo);
                glBindBuffer(GL_ARRAY_BUFFER, gpu.meshVbo);
                glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(batch.mesh->vertices.size() * sizeof(ModelVertex)), batch.mesh->vertices.data(),
                    GL_STATIC_DRAW);
                glBindBuffer(GL_ARRAY_BUFFER, gpu.meshIbo);
                glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(batch.mesh->indices.size() * sizeof(uint32_t)), batch.mesh->indices.data(),
                    GL_STATIC_DRAW);
                gpu.indexCount = static_cast<GLsizei>(batch.mesh->indices.size());
                // By value: the GpuMesh moves between map nodes when the batches change, and this
                // runs again later (BindFrom), when a draw starts past the first instance.
                gpu.instances.Realize([meshVbo = gpu.meshVbo, meshIbo = gpu.meshIbo](GLuint vbo, size_t base) {
                    ModelAttributes(meshVbo, meshIbo, vbo, base);
                });
            }
            gpu.instances.Set(batch.instances);
            gpu.instances.Upload();
        }
    }

    void ModelPass::Draw(const FrameParams& frame)
    {
        if (m_batches.empty() || !m_realized)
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
        for (const ModelDrawBatch& batch : m_batches)
        {
            if (!batch.mesh || batch.instances.empty())
            {
                continue;
            }
            const auto it = m_gpu.find(batch.mesh.get());
            if (it == m_gpu.end())
            {
                continue;
            }
            GpuMesh& gpu = m_gpu[batch.mesh.get()];
            const float maxDist = frame.fogEnd + 2;
            uint32_t first = 0;
            uint32_t run = 0;
            auto flush = [&] {
                if (run > 0)
                {
                    gpu.instances.BindFrom(first);
                    glDrawElementsInstanced(GL_TRIANGLES, gpu.indexCount, GL_UNSIGNED_INT, nullptr, static_cast<GLsizei>(run));
                    run = 0;
                }
            };
            for (size_t i = 0; i < batch.instances.size(); ++i)
            {
                const ModelInstance& inst = batch.instances[i];
                const float half = std::max(batch.mesh->size.x, batch.mesh->size.z) * 0.5f * inst.scale;
                const Vec3 min{inst.position[0] - half, inst.position[1], inst.position[2] - half};
                const Vec3 max{inst.position[0] + half, inst.position[1] + batch.mesh->size.y * inst.scale, inst.position[2] + half};
                if (BoxVisible(frustum, min, max, frame.eye, maxDist))
                {
                    if (run == 0)
                    {
                        first = static_cast<uint32_t>(i);
                    }
                    ++run;
                }
                else
                {
                    flush();
                }
            }
            flush();
        }
        glDisable(GL_CULL_FACE);
    }
}
