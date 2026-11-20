#pragma once

#include <epoxy/gl.h>

namespace Gibson
{
    // The multisampled image a frame is drawn into, then resolved into the
    // GLArea's own framebuffer.
    class MsaaTarget
    {
    public:
        // Binds it, (re)made at `width` x `height` when the size changed.
        void Begin(int width, int height);
        // Copies the frame into `framebuffer` and binds that again.
        void Resolve(GLuint framebuffer, int width, int height) const;
        void Unrealize();
        // A weak computer (software GL): no multisampling, and drawn smaller than the window, then stretched.
        void SetLowPower(bool lowPower);

    private:
        GLuint m_fbo{}, m_color{}, m_depth{};
        int m_width{}, m_height{};
        bool m_lowPower{};
        int DrawWidth(int width) const;
        int DrawHeight(int height) const;
    };
}
