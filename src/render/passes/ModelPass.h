#pragma once

#include "Culling.h"
#include "GlBatch.h"
#include "Instances.h"
#include "ModelMesh.h"
#include "RenderPass.h"
#include "Shaders.h"

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Gibson
{
    struct ModelDrawBatch
    {
        std::shared_ptr<const ModelMesh> mesh;
        std::vector<ModelInstance> instances;
    };

    // Custom 3D icons: one draw call per distinct mesh, instanced.
    class ModelPass : public RenderPass
    {
    public:
        void SetBatches(std::vector<ModelDrawBatch> batches);

        void Realize(bool useEs) override;
        void Unrealize() override;
        void Upload() override;
        void Draw(const FrameParams& frame) override;

        void UpdateInstance(size_t batch, size_t index, const ModelInstance& instance);

    private:
        struct GpuMesh
        {
            GLuint meshVbo{};
            GLuint meshIbo{};
            GLsizei indexCount{};
            InstanceBuffer<ModelInstance> instances;
        };

        // Deletes its buffers and vertex array (the context must be current).
        static void Free(GpuMesh& gpu);

        GlProgram m_program;
        bool m_realized{};
        std::vector<ModelDrawBatch> m_batches;
        std::unordered_map<const ModelMesh*, GpuMesh> m_gpu;
        // Meshes no batch uses any more, freed at the next Upload().
        std::vector<GpuMesh> m_retired;
    };
}
