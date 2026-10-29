#pragma once

#include "Instances.h"

namespace Gibson
{
    // One layer of the frame: its program, its instance buffers and the GL
    // state it needs. Setters only stage data; Upload sends it, Draw draws,
    // both inside GlRenderer::Render where the context is current.
    class RenderPass
    {
    public:
        virtual ~RenderPass() = default;
        // Makes the GL objects for a new context (`useEs`: GLSL ES 3.00).
        virtual void Realize(bool useEs) = 0;
        // Deletes them while the context is still current.
        virtual void Unrealize() = 0;
        // Sends whatever was staged since the last frame.
        virtual void Upload() {}
        virtual void Draw(const FrameParams& frame) = 0;
    };
}
