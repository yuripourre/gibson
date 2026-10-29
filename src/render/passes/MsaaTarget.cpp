#include "MsaaTarget.h"

#include <algorithm>
#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr int MaxSamples = 4;
    }

    void MsaaTarget::Begin(int width, int height)
    {
        if (width != m_width || height != m_height || !m_fbo)
        {
            m_width = width;
            m_height = height;
            GLint maxSamples = 0;
            glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
            const GLsizei samples = std::min(MaxSamples, static_cast<int>(maxSamples));
            if (!m_fbo)
            {
                glGenFramebuffers(1, &m_fbo);
                glGenRenderbuffers(1, &m_color);
                glGenRenderbuffers(1, &m_depth);
            }
            glBindRenderbuffer(GL_RENDERBUFFER, m_color);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, width, height);
            glBindRenderbuffer(GL_RENDERBUFFER, m_depth);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, width, height);
            glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_color);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_depth);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                std::cerr << "MSAA framebuffer incomplete" << std::endl;
            }
        }
        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glViewport(0, 0, width, height);
    }

    void MsaaTarget::Resolve(GLuint framebuffer, int width, int height) const
    {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
        glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    }

    void MsaaTarget::Unrealize()
    {
        glDeleteFramebuffers(1, &m_fbo);
        const GLuint renderbuffers[] = {m_color, m_depth};
        glDeleteRenderbuffers(2, renderbuffers);
        m_fbo = m_color = m_depth = 0;
        m_width = m_height = 0;
    }
}
