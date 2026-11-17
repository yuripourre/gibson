#pragma once

// A real OpenGL ES 3 context for tests, with no window: EGL on Mesa's
// surfaceless platform, drawing into an offscreen framebuffer that tests read
// back. It runs on the software renderer (llvmpipe), so it needs no GPU,
// draws the same everywhere and never wakes a discrete one.
//
//   HeadlessGl gl;
//   if (!gl.Ready()) GTEST_SKIP() << gl.Why();
//   ... draw ...
//   EXPECT_EQ(gl.Error(), GL_NO_ERROR);
//   const auto pixel = gl.Pixel(x, y);

#include <epoxy/egl.h>
#include <epoxy/gl.h>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>

namespace Gibson::TestSupport
{
    class HeadlessGl
    {
    public:
        static constexpr int Width = 160;
        static constexpr int Height = 120;

        HeadlessGl()
        {
            // Software, before EGL picks a driver: the same pixels on every machine, and no GPU woken.
            setenv("LIBGL_ALWAYS_SOFTWARE", "1", 0);
            // Through the extension: before a display exists, libepoxy cannot tell EGL 1.5's from it.
            const auto getPlatformDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
            if (getPlatformDisplay == nullptr || !epoxy_has_egl_extension(EGL_NO_DISPLAY, "EGL_MESA_platform_surfaceless"))
            {
                m_why = "EGL has no surfaceless platform (Mesa's EGL is needed)";
                return;
            }
            m_display = getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
            EGLint major = 0, minor = 0;
            if (m_display == EGL_NO_DISPLAY || !eglInitialize(m_display, &major, &minor))
            {
                m_why = "no surfaceless EGL display (Mesa's EGL is needed)";
                return;
            }
            if (!eglBindAPI(EGL_OPENGL_ES_API))
            {
                m_why = "EGL cannot bind OpenGL ES";
                return;
            }
            const EGLint configAttributes[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
            EGLConfig config = nullptr;
            EGLint configs = 0;
            if (!eglChooseConfig(m_display, configAttributes, &config, 1, &configs) || configs < 1)
            {
                config = EGL_NO_CONFIG_KHR;
            }
            const EGLint contextAttributes[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE};
            m_context = eglCreateContext(m_display, config, EGL_NO_CONTEXT, contextAttributes);
            if (m_context == EGL_NO_CONTEXT || !eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, m_context))
            {
                m_why = "cannot make a surfaceless OpenGL ES 3 context current";
                return;
            }
            glGenRenderbuffers(2, m_renderbuffers);
            glBindRenderbuffer(GL_RENDERBUFFER, m_renderbuffers[0]);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, Width, Height);
            glBindRenderbuffer(GL_RENDERBUFFER, m_renderbuffers[1]);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, Width, Height);
            glGenFramebuffers(1, &m_framebuffer);
            glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_renderbuffers[0]);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_renderbuffers[1]);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                m_why = "the offscreen framebuffer is incomplete";
                return;
            }
            glViewport(0, 0, Width, Height);
            m_ready = true;
        }

        ~HeadlessGl()
        {
            if (m_context != EGL_NO_CONTEXT)
            {
                if (m_framebuffer != 0)
                {
                    glDeleteFramebuffers(1, &m_framebuffer);
                    glDeleteRenderbuffers(2, m_renderbuffers);
                }
                eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
                eglDestroyContext(m_display, m_context);
            }
            if (m_display != EGL_NO_DISPLAY)
            {
                eglTerminate(m_display);
            }
        }

        HeadlessGl(const HeadlessGl&) = delete;
        HeadlessGl& operator=(const HeadlessGl&) = delete;

        bool Ready() const { return m_ready; }
        const std::string& Why() const { return m_why; }
        GLuint Framebuffer() const { return m_framebuffer; }

        // Makes the offscreen framebuffer the one drawn into (and read from).
        void Bind() const
        {
            glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
            glViewport(0, 0, Width, Height);
        }

        void Clear(float r, float g, float b) const
        {
            Bind();
            glClearColor(r, g, b, 1);
            glDepthMask(GL_TRUE);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        }

        // The first error since the last call, and clears the rest.
        GLenum Error() const
        {
            const GLenum first = glGetError();
            while (glGetError() != GL_NO_ERROR)
            {
            }
            return first;
        }

        // RGBA at (x, y), counted from the bottom left as GL does.
        std::array<uint8_t, 4> Pixel(int x, int y) const
        {
            glFinish();
            glBindFramebuffer(GL_READ_FRAMEBUFFER, m_framebuffer);
            std::array<uint8_t, 4> rgba{};
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
            return rgba;
        }

    private:
        EGLDisplay m_display{EGL_NO_DISPLAY};
        EGLContext m_context{EGL_NO_CONTEXT};
        GLuint m_framebuffer{};
        GLuint m_renderbuffers[2]{};
        bool m_ready{};
        std::string m_why;
    };
}
