#include "GlRenderer.h"

#include "Geometry.h"

#include <cairo.h>
#include <glib.h>

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <string>

namespace Gibson
{
    namespace
    {
        constexpr int MaxSamples = 4;
        const Vec3 SkyDirection = Normalize({-0.2f, 1.0f, 0.35f});

        const char* BlockVertex = R"(
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 iPosition;
layout(location = 3) in vec3 iScale;
layout(location = 4) in vec3 iColor;
uniform mat4 uViewProj;
out vec3 vWorld;
out vec3 vNormal;
out vec3 vColor;
void main() {
    vWorld = iPosition + aPosition * iScale;
    vNormal = aNormal;
    vColor = iColor;
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";

        const char* BlockFragment = R"(
in vec3 vWorld;
in vec3 vNormal;
in vec3 vColor;
uniform vec3 uEye;
uniform vec3 uSunDir;
uniform vec3 uSkyDir;
uniform vec3 uGround;
uniform vec3 uFogColor;
uniform vec2 uFog;
out vec4 fragColor;
void main() {
    vec3 n = normalize(vNormal);
    vec3 ambient = mix(uGround, vec3(1.0), 0.5 + 0.5 * dot(n, uSkyDir)) * 0.7;
    float sun = max(dot(n, uSunDir), 0.0) * 0.4;
    vec3 toEye = normalize(uEye - vWorld);
    float spec = pow(max(dot(n, normalize(uSunDir + toEye)), 0.0), 32.0) * 0.05;
    // Cheap contact darkening where blocks meet the floor.
    float ao = mix(0.78, 1.0, clamp(vWorld.y * 3.0, 0.0, 1.0));
    vec3 color = vColor * (ambient + sun) * ao + spec;
    float fog = clamp((distance(uEye, vWorld) - uFog.x) / (uFog.y - uFog.x), 0.0, 1.0);
    fragColor = vec4(mix(color, uFogColor, fog), 1.0);
}
)";

        const char* FloorVertex = R"(
uniform mat4 uViewProj;
out vec3 vWorld;
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;
    vWorld = vec3(corner.x * 400.0, 0.0, corner.y * 400.0);
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";

        const char* FloorFragment = R"(
in vec3 vWorld;
uniform vec3 uEye;
uniform vec3 uFloor;
uniform vec3 uFogColor;
uniform vec2 uFog;
out vec4 fragColor;
void main() {
    float fog = clamp((distance(uEye, vWorld) - uFog.x) / (uFog.y - uFog.x), 0.0, 1.0);
    fragColor = vec4(mix(uFloor, uFogColor, fog), 1.0);
}
)";

        const char* ShadowVertex = R"(
layout(location = 0) in vec2 iCenter;
layout(location = 1) in vec2 iHalf;
layout(location = 2) in float iRadius;
layout(location = 3) in float iOpacity;
layout(location = 4) in float iBlur;
uniform mat4 uViewProj;
out vec2 vLocal;
out vec3 vWorld;
flat out vec2 vHalf;
flat out float vRadius;
flat out float vOpacity;
flat out float vBlur;
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;
    vLocal = corner * (iHalf + iBlur);
    vWorld = vec3(iCenter.x + vLocal.x, 0.003, iCenter.y + vLocal.y);
    vHalf = iHalf;
    vRadius = iRadius;
    vOpacity = iOpacity;
    vBlur = iBlur;
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";

        const char* ShadowFragment = R"(
in vec2 vLocal;
in vec3 vWorld;
flat in vec2 vHalf;
flat in float vRadius;
flat in float vOpacity;
flat in float vBlur;
uniform vec3 uEye;
uniform vec2 uFog;
uniform float uStrength;
out vec4 fragColor;
void main() {
    // Signed distance to a rounded rectangle, softened by the blur radius.
    vec2 q = abs(vLocal) - (vHalf - vRadius);
    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - vRadius;
    float alpha = vOpacity * (1.0 - smoothstep(-vBlur * 0.5, vBlur, d));
    float fog = clamp((distance(uEye, vWorld) - uFog.x) / (uFog.y - uFog.x), 0.0, 1.0);
    fragColor = vec4(0.0, 0.0, 0.0, alpha * uStrength * (1.0 - fog));
}
)";

        const char* QuadVertex = R"(
layout(location = 0) in vec3 iCenter;
layout(location = 1) in vec3 iAxisU;
layout(location = 2) in vec3 iAxisV;
layout(location = 3) in vec4 iUv;
layout(location = 4) in vec4 iColor;
uniform mat4 uViewProj;
out vec2 vUv;
out vec4 vColor;
out vec3 vWorld;
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;
    vWorld = iCenter + iAxisU * corner.x + iAxisV * corner.y;
    // Texture rows run top-down; +axisV is the top edge.
    vUv = vec2(mix(iUv.x, iUv.z, corner.x * 0.5 + 0.5), mix(iUv.w, iUv.y, corner.y * 0.5 + 0.5));
    vColor = iColor;
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";

        const char* QuadFragment = R"(
in vec2 vUv;
in vec4 vColor;
in vec3 vWorld;
uniform sampler2D uTexture;
uniform int uMode;
uniform vec3 uEye;
uniform vec3 uFogColor;
uniform vec2 uFog;
out vec4 fragColor;
void main() {
    vec4 texel = texture(uTexture, vUv);
    // Mode 0: coverage-only text tinted by the instance color. Mode 1: image.
    vec4 color = uMode == 0 ? vec4(vColor.rgb, texel.r * vColor.a) : vec4(texel.rgb, texel.a * vColor.a);
    float fog = clamp((distance(uEye, vWorld) - uFog.x) / (uFog.y - uFog.x), 0.0, 1.0);
    fragColor = vec4(mix(color.rgb, uFogColor, fog), color.a);
}
)";

        // A triangle covering the screen at the far plane; each pixel looks up
        // its direction and shades a gradient from horizon to zenith.
        const char* SkyVertex = R"(
uniform mat4 uInvViewProj;
out vec3 vFar;
void main() {
    vec2 ndc = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)) * 2.0 - 1.0;
    vec4 far = uInvViewProj * vec4(ndc, 1.0, 1.0);
    vFar = far.xyz / far.w;
    gl_Position = vec4(ndc, 1.0, 1.0);
}
)";

        const char* SkyFragment = R"(
in vec3 vFar;
uniform vec3 uEye;
uniform vec3 uFogColor;
uniform vec3 uSkyTop;
out vec4 fragColor;
void main() {
    vec3 dir = normalize(vFar - uEye);
    float up = smoothstep(-0.02, 0.55, dir.y);
    fragColor = vec4(mix(uFogColor, uSkyTop, up), 1.0);
}
)";

        const char* FlowVertex = R"(
layout(location = 0) in vec4 iSegment;
layout(location = 1) in vec4 iParams;
layout(location = 2) in vec4 iColor;
uniform mat4 uViewProj;
out vec2 vCoord;
out vec3 vWorld;
flat out vec4 vParams;
flat out vec4 vColor;
flat out float vLength;
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    vec2 a = iSegment.xy;
    vec2 d = iSegment.zw - a;
    float len = max(length(d), 1e-4);
    vec2 dir = d / len;
    vec2 n = vec2(-dir.y, dir.x);
    float across = corner.y * 2.0 - 1.0;
    vec2 p = a + dir * (corner.x * len) + n * (across * iParams.x * 0.5);
    // Pulses ride just above the line they travel.
    float lift = iParams.y > 1.5 && iParams.y < 2.5 ? 0.012 : 0.006;
    vWorld = vec3(p.x, lift, p.y);
    vCoord = vec2(corner.x * len, across);
    vParams = iParams;
    vColor = iColor;
    vLength = len;
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";

        const char* FlowFragment = R"(
in vec2 vCoord;
in vec3 vWorld;
flat in vec4 vParams;
flat in vec4 vColor;
flat in float vLength;
uniform float uTime;
uniform vec3 uEye;
uniform vec3 uFogColor;
uniform vec2 uFog;
out vec4 fragColor;
void main() {
    float s = vCoord.x;
    float t = vCoord.y;
    float edge = 1.0 - smoothstep(0.7, 1.0, abs(t));
    vec3 color = vColor.rgb;
    float alpha = vColor.a * edge;
    if (vParams.y < 0.5) {
        // Water: two layers of ripples drifting downstream.
        float flow = s - uTime * vParams.z;
        float wave = 0.5 + 0.5 * sin(flow * 1.9 + sin(t * 2.6 + flow * 0.6) * 1.4);
        float wave2 = 0.5 + 0.5 * sin(flow * 3.7 - t * 1.3 + 1.7);
        float glint = smoothstep(0.78, 1.0, wave) * 0.6 + smoothstep(0.85, 1.0, wave2) * 0.4;
        color = mix(color, vec3(1.0), glint * 0.35);
        alpha *= 0.78 + 0.22 * wave;
    } else if (vParams.y > 1.5 && vParams.y < 2.5) {
        float progress = (uTime - vParams.w) / max(vParams.z, 0.01);
        float head = progress * vLength;
        float d = (s - head);
        float tail = d < 0.0 ? exp(d * 1.6) : exp(-d * d * 18.0);
        float live = step(0.0, progress) * step(progress, 1.0);
        alpha *= tail * live;
        color = mix(color, vec3(1.0), 0.35 * tail);
    } else if (vParams.y > 2.5) {
        alpha *= step(0.45, fract(s * 2.2));
    }
    float fog = clamp((distance(uEye, vWorld) - uFog.x) / (uFog.y - uFog.x), 0.0, 1.0);
    fragColor = vec4(mix(color, uFogColor, fog), alpha * (1.0 - fog * 0.6));
}
)";

        void InstanceAttribute(GLuint location, GLint size, GLsizei stride, size_t offset)
        {
            glEnableVertexAttribArray(location);
            glVertexAttribPointer(location, size, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offset));
            glVertexAttribDivisor(location, 1);
        }

        void SetupQuadVao(GLuint vao, GLuint vbo)
        {
            glBindVertexArray(vao);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            constexpr GLsizei stride = sizeof(QuadInstance);
            InstanceAttribute(0, 3, stride, offsetof(QuadInstance, center));
            InstanceAttribute(1, 3, stride, offsetof(QuadInstance, axisU));
            InstanceAttribute(2, 3, stride, offsetof(QuadInstance, axisV));
            InstanceAttribute(3, 4, stride, offsetof(QuadInstance, uv));
            InstanceAttribute(4, 4, stride, offsetof(QuadInstance, color));
        }

        template <typename T>
        void Upload(GLuint vbo, const std::vector<T>& data)
        {
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            // Orphan and refill so the driver never waits on a frame in flight.
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size() * sizeof(T)), data.empty() ? nullptr : data.data(), GL_DYNAMIC_DRAW);
        }
    }

    GLuint GlRenderer::Compile(const char* vertex, const char* fragment)
    {
        const std::string header = m_useEs ? "#version 300 es\nprecision highp float;\nprecision highp int;\n" : "#version 330 core\n";
        auto stage = [&](GLenum type, const char* body) {
            const std::string source = header + body;
            const char* text = source.c_str();
            GLuint shader = glCreateShader(type);
            glShaderSource(shader, 1, &text, nullptr);
            glCompileShader(shader);
            GLint ok = 0;
            glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
            if (!ok)
            {
                char log[2048];
                glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
                std::cerr << "shader compile failed: " << log << std::endl;
            }
            return shader;
        };

        GLuint vs = stage(GL_VERTEX_SHADER, vertex);
        GLuint fs = stage(GL_FRAGMENT_SHADER, fragment);
        GLuint program = glCreateProgram();
        glAttachShader(program, vs);
        glAttachShader(program, fs);
        glLinkProgram(program);
        glDeleteShader(vs);
        glDeleteShader(fs);
        GLint ok = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok)
        {
            char log[2048];
            glGetProgramInfoLog(program, sizeof(log), nullptr, log);
            std::cerr << "program link failed: " << log << std::endl;
        }
        return program;
    }

    GlRenderer::Program GlRenderer::MakeProgram(const char* vertex, const char* fragment)
    {
        Program p;
        p.id = Compile(vertex, fragment);
        p.viewProj = glGetUniformLocation(p.id, "uViewProj");
        p.eye = glGetUniformLocation(p.id, "uEye");
        p.sunDir = glGetUniformLocation(p.id, "uSunDir");
        p.skyDir = glGetUniformLocation(p.id, "uSkyDir");
        p.ground = glGetUniformLocation(p.id, "uGround");
        p.fogColor = glGetUniformLocation(p.id, "uFogColor");
        p.fog = glGetUniformLocation(p.id, "uFog");
        p.floorColor = glGetUniformLocation(p.id, "uFloor");
        p.strength = glGetUniformLocation(p.id, "uStrength");
        p.mode = glGetUniformLocation(p.id, "uMode");
        p.texture = glGetUniformLocation(p.id, "uTexture");
        p.invViewProj = glGetUniformLocation(p.id, "uInvViewProj");
        p.skyTop = glGetUniformLocation(p.id, "uSkyTop");
        p.time = glGetUniformLocation(p.id, "uTime");
        return p;
    }

    void GlRenderer::Realize(bool useEs, bool profile)
    {
        m_useEs = useEs;
        // GPU timing needs ARB_timer_query (core in GL 3.3) or, on GLES,
        // EXT_disjoint_timer_query.
        m_profile = profile && (!useEs || epoxy_has_gl_extension("GL_EXT_disjoint_timer_query"));

        m_blockProgram = MakeProgram(BlockVertex, BlockFragment);
        m_floorProgram = MakeProgram(FloorVertex, FloorFragment);
        m_shadowProgram = MakeProgram(ShadowVertex, ShadowFragment);
        m_quadProgram = MakeProgram(QuadVertex, QuadFragment);
        m_skyProgram = MakeProgram(SkyVertex, SkyFragment);
        m_flowProgram = MakeProgram(FlowVertex, FlowFragment);

        glGenVertexArrays(1, &m_emptyVao);

        // Blocks: the shared rounded-box mesh plus per-instance attributes.
        const Mesh mesh = RoundedBox();
        m_meshIndexCount = static_cast<GLsizei>(mesh.indices.size());
        glGenVertexArrays(1, &m_blockVao);
        glGenBuffers(1, &m_meshVbo);
        glGenBuffers(1, &m_meshIbo);
        glGenBuffers(1, &m_blockVbo);
        glBindVertexArray(m_blockVao);
        glBindBuffer(GL_ARRAY_BUFFER, m_meshVbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(MeshVertex)), mesh.vertices.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<const void*>(offsetof(MeshVertex, position)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<const void*>(offsetof(MeshVertex, normal)));
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_meshIbo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(uint16_t)), mesh.indices.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, m_blockVbo);
        constexpr GLsizei blockStride = sizeof(BlockInstance);
        InstanceAttribute(2, 3, blockStride, offsetof(BlockInstance, position));
        InstanceAttribute(3, 3, blockStride, offsetof(BlockInstance, scale));
        InstanceAttribute(4, 3, blockStride, offsetof(BlockInstance, color));

        // Landscape blocks share the mesh with their own instance buffer.
        glGenVertexArrays(1, &m_landVao);
        glGenBuffers(1, &m_landVbo);
        glBindVertexArray(m_landVao);
        glBindBuffer(GL_ARRAY_BUFFER, m_meshVbo);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<const void*>(offsetof(MeshVertex, position)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<const void*>(offsetof(MeshVertex, normal)));
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_meshIbo);
        glBindBuffer(GL_ARRAY_BUFFER, m_landVbo);
        InstanceAttribute(2, 3, blockStride, offsetof(BlockInstance, position));
        InstanceAttribute(3, 3, blockStride, offsetof(BlockInstance, scale));
        InstanceAttribute(4, 3, blockStride, offsetof(BlockInstance, color));

        glGenVertexArrays(1, &m_flowVao);
        glGenBuffers(1, &m_flowVbo);
        glBindVertexArray(m_flowVao);
        glBindBuffer(GL_ARRAY_BUFFER, m_flowVbo);
        constexpr GLsizei flowStride = sizeof(FlowInstance);
        InstanceAttribute(0, 4, flowStride, offsetof(FlowInstance, segment));
        InstanceAttribute(1, 4, flowStride, offsetof(FlowInstance, params));
        InstanceAttribute(2, 4, flowStride, offsetof(FlowInstance, color));

        glGenVertexArrays(1, &m_shadowVao);
        glGenBuffers(1, &m_shadowVbo);
        glBindVertexArray(m_shadowVao);
        glBindBuffer(GL_ARRAY_BUFFER, m_shadowVbo);
        constexpr GLsizei shadowStride = sizeof(ShadowInstance);
        InstanceAttribute(0, 2, shadowStride, offsetof(ShadowInstance, center));
        InstanceAttribute(1, 2, shadowStride, offsetof(ShadowInstance, halfSize));
        InstanceAttribute(2, 1, shadowStride, offsetof(ShadowInstance, radius));
        InstanceAttribute(3, 1, shadowStride, offsetof(ShadowInstance, opacity));
        InstanceAttribute(4, 1, shadowStride, offsetof(ShadowInstance, blur));

        glGenVertexArrays(1, &m_textVao);
        glGenBuffers(1, &m_textVbo);
        SetupQuadVao(m_textVao, m_textVbo);
        glGenVertexArrays(1, &m_thumbVao);
        glGenBuffers(1, &m_thumbVbo);
        SetupQuadVao(m_thumbVao, m_thumbVbo);
        glGenVertexArrays(1, &m_landTextVao);
        glGenBuffers(1, &m_landTextVbo);
        SetupQuadVao(m_landTextVao, m_landTextVbo);
        glGenVertexArrays(1, &m_landSignVao);
        glGenBuffers(1, &m_landSignVbo);
        SetupQuadVao(m_landSignVao, m_landSignVbo);
        glBindVertexArray(0);

        glGenTextures(1, &m_textTexture);
        glGenTextures(1, &m_thumbTexture);
        glGenTextures(1, &m_landTextTexture);
        if (!m_useEs ? epoxy_gl_version() >= 46 || epoxy_has_gl_extension("GL_ARB_texture_filter_anisotropic") ||
                           epoxy_has_gl_extension("GL_EXT_texture_filter_anisotropic")
                     : epoxy_has_gl_extension("GL_EXT_texture_filter_anisotropic"))
        {
            glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &m_anisotropy);
            m_anisotropy = std::min(m_anisotropy, 8.0f);
        }

        if (m_profile)
        {
            glGenQueries(1, &m_timer);
        }

        // Everything staged before realize (or after a context loss) goes up again.
        m_blocksDirty = m_shadowsDirty = m_textDirty = m_thumbsDirty = true;
        m_landDirty = m_flowsDirty = m_landTextDirty = m_landSignsDirty = true;
        m_hasText = m_hasThumbs = m_hasLandText = false;
        m_blockCapacity = 0;
        m_targetWidth = m_targetHeight = 0;
        m_realized = true;
    }

    void GlRenderer::Unrealize()
    {
        if (!m_realized)
        {
            return;
        }
        for (GLuint program : {m_blockProgram.id, m_floorProgram.id, m_shadowProgram.id, m_quadProgram.id, m_skyProgram.id, m_flowProgram.id})
        {
            glDeleteProgram(program);
        }
        const GLuint vaos[] = {m_emptyVao, m_blockVao, m_shadowVao, m_textVao, m_thumbVao, m_landVao, m_flowVao, m_landTextVao, m_landSignVao};
        glDeleteVertexArrays(G_N_ELEMENTS(vaos), vaos);
        const GLuint buffers[] = {m_meshVbo, m_meshIbo, m_blockVbo, m_shadowVbo, m_textVbo, m_thumbVbo, m_landVbo, m_flowVbo, m_landTextVbo,
            m_landSignVbo};
        glDeleteBuffers(G_N_ELEMENTS(buffers), buffers);
        const GLuint textures[] = {m_textTexture, m_thumbTexture, m_landTextTexture};
        glDeleteTextures(G_N_ELEMENTS(textures), textures);
        glDeleteFramebuffers(1, &m_msaaFbo);
        const GLuint renderbuffers[] = {m_msaaColor, m_msaaDepth};
        glDeleteRenderbuffers(2, renderbuffers);
        if (m_timer)
        {
            glDeleteQueries(1, &m_timer);
        }
        m_msaaFbo = m_msaaColor = m_msaaDepth = m_timer = 0;
        m_realized = false;
    }

    void GlRenderer::SetBlocks(std::vector<BlockInstance> blocks)
    {
        m_blocks = std::move(blocks);
        m_blocksDirty = true;
    }

    void GlRenderer::UpdateBlock(int index, const BlockInstance& block)
    {
        m_blocks[index] = block;
        m_blockDirtyFirst = m_blockDirtyFirst < 0 ? index : std::min(m_blockDirtyFirst, index);
        m_blockDirtyLast = std::max(m_blockDirtyLast, index);
    }

    void GlRenderer::SetShadows(std::vector<ShadowInstance> shadows)
    {
        m_shadows = std::move(shadows);
        m_shadowsDirty = true;
    }

    void GlRenderer::SetText(std::vector<QuadInstance> quads)
    {
        m_text = std::move(quads);
        m_textDirty = true;
    }

    void GlRenderer::SetThumbs(std::vector<QuadInstance> quads)
    {
        m_thumbs = std::move(quads);
        m_thumbsDirty = true;
    }

    void GlRenderer::SetTextAtlas(std::shared_ptr<TextImage> image)
    {
        m_textImage = std::move(image);
    }

    void GlRenderer::SetThumbAtlas(std::shared_ptr<ThumbImage> image)
    {
        m_thumbImage = std::move(image);
    }

    void GlRenderer::SetLandBlocks(std::vector<BlockInstance> blocks)
    {
        m_landBlocks = std::move(blocks);
        m_landDirty = true;
    }

    void GlRenderer::SetFlows(std::vector<FlowInstance> flows)
    {
        m_flows = std::move(flows);
        m_flowsDirty = true;
    }

    void GlRenderer::SetLandText(std::vector<QuadInstance> quads)
    {
        m_landText = std::move(quads);
        m_landTextDirty = true;
    }

    void GlRenderer::SetLandSigns(std::vector<QuadInstance> quads)
    {
        m_landSigns = std::move(quads);
        m_landSignsDirty = true;
    }

    void GlRenderer::SetLandAtlas(std::shared_ptr<TextImage> image)
    {
        m_landImage = std::move(image);
    }

    void GlRenderer::UploadTexture(GLuint texture, GLenum format, int width, int height, const void* pixels)
    {
        glBindTexture(GL_TEXTURE_2D, texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, format == GL_RED ? GL_R8 : GL_RGBA8, width, height, 0, format, GL_UNSIGNED_BYTE, pixels);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (m_anisotropy > 1)
        {
            glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, m_anisotropy);
        }
    }

    void GlRenderer::UploadPending()
    {
        if (m_blocksDirty)
        {
            glBindBuffer(GL_ARRAY_BUFFER, m_blockVbo);
            const auto bytes = static_cast<GLsizeiptr>(m_blocks.size() * sizeof(BlockInstance));
            glBufferData(GL_ARRAY_BUFFER, bytes, m_blocks.empty() ? nullptr : m_blocks.data(), GL_DYNAMIC_DRAW);
            m_blockCount = static_cast<GLsizei>(m_blocks.size());
            m_blocksDirty = false;
            m_blockDirtyFirst = m_blockDirtyLast = -1;
        }
        else if (m_blockDirtyFirst >= 0)
        {
            // Hover and animation only touch a few instances.
            glBindBuffer(GL_ARRAY_BUFFER, m_blockVbo);
            const auto offset = static_cast<GLintptr>(m_blockDirtyFirst * sizeof(BlockInstance));
            const auto bytes = static_cast<GLsizeiptr>((m_blockDirtyLast - m_blockDirtyFirst + 1) * sizeof(BlockInstance));
            glBufferSubData(GL_ARRAY_BUFFER, offset, bytes, &m_blocks[m_blockDirtyFirst]);
            m_blockDirtyFirst = m_blockDirtyLast = -1;
        }
        if (m_shadowsDirty)
        {
            Upload(m_shadowVbo, m_shadows);
            m_shadowCount = static_cast<GLsizei>(m_shadows.size());
            m_shadowsDirty = false;
        }
        if (m_textDirty)
        {
            Upload(m_textVbo, m_text);
            m_textCount = static_cast<GLsizei>(m_text.size());
            m_textDirty = false;
        }
        if (m_thumbsDirty)
        {
            Upload(m_thumbVbo, m_thumbs);
            m_thumbCount = static_cast<GLsizei>(m_thumbs.size());
            m_thumbsDirty = false;
        }
        if (m_landDirty)
        {
            Upload(m_landVbo, m_landBlocks);
            m_landCount = static_cast<GLsizei>(m_landBlocks.size());
            m_landDirty = false;
        }
        if (m_flowsDirty)
        {
            Upload(m_flowVbo, m_flows);
            m_flowCount = static_cast<GLsizei>(m_flows.size());
            m_flowsDirty = false;
        }
        if (m_landTextDirty)
        {
            Upload(m_landTextVbo, m_landText);
            m_landTextCount = static_cast<GLsizei>(m_landText.size());
            m_landTextDirty = false;
        }
        if (m_landSignsDirty)
        {
            Upload(m_landSignVbo, m_landSigns);
            m_landSignCount = static_cast<GLsizei>(m_landSigns.size());
            m_landSignsDirty = false;
        }
        if (m_landImage)
        {
            UploadTexture(m_landTextTexture, GL_RED, m_landImage->width, m_landImage->height, m_landImage->pixels.data());
            m_landImage.reset();
            m_hasLandText = true;
        }
        if (m_textImage)
        {
            UploadTexture(m_textTexture, GL_RED, m_textImage->width, m_textImage->height, m_textImage->pixels.data());
            m_textImage.reset();
            m_hasText = true;
        }
        if (m_thumbImage)
        {
            UploadTexture(m_thumbTexture, GL_RGBA, m_thumbImage->width, m_thumbImage->height, m_thumbImage->rgba.data());
            m_thumbImage.reset();
            m_hasThumbs = true;
        }
    }

    void GlRenderer::EnsureTargets(int width, int height)
    {
        if (width == m_targetWidth && height == m_targetHeight && m_msaaFbo)
        {
            return;
        }
        m_targetWidth = width;
        m_targetHeight = height;

        GLint maxSamples = 0;
        glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
        const GLsizei samples = std::min(MaxSamples, static_cast<int>(maxSamples));

        if (!m_msaaFbo)
        {
            glGenFramebuffers(1, &m_msaaFbo);
            glGenRenderbuffers(1, &m_msaaColor);
            glGenRenderbuffers(1, &m_msaaDepth);
        }
        glBindRenderbuffer(GL_RENDERBUFFER, m_msaaColor);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, width, height);
        glBindRenderbuffer(GL_RENDERBUFFER, m_msaaDepth);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, width, height);
        glBindFramebuffer(GL_FRAMEBUFFER, m_msaaFbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_msaaColor);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_msaaDepth);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            std::cerr << "MSAA framebuffer incomplete" << std::endl;
        }
    }

    void GlRenderer::SetCommonUniforms(const Program& p, const FrameParams& frame)
    {
        glUseProgram(p.id);
        glUniformMatrix4fv(p.viewProj, 1, GL_FALSE, frame.viewProj.m);
        glUniform3f(p.eye, frame.eye.x, frame.eye.y, frame.eye.z);
        const Vec3 fog = frame.fogColor;
        glUniform3f(p.fogColor, fog.x, fog.y, fog.z);
        glUniform2f(p.fog, frame.fogStart, frame.fogEnd);
    }

    void GlRenderer::ReadTimer()
    {
        if (!m_timerPending)
        {
            return;
        }
        GLint available = 0;
        glGetQueryObjectiv(m_timer, GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available)
        {
            return;
        }
        GLuint64 nanoseconds = 0;
        if (m_useEs)
        {
            glGetQueryObjectui64vEXT(m_timer, GL_QUERY_RESULT, &nanoseconds);
        }
        else
        {
            glGetQueryObjectui64v(m_timer, GL_QUERY_RESULT, &nanoseconds);
        }
        m_timerPending = false;
        m_gpuMsTotal += nanoseconds / 1e6;
        if (++m_gpuSamples == 30)
        {
            std::cout << "gpu frame " << m_gpuMsTotal / m_gpuSamples << " ms (avg of 30)" << std::endl;
            m_gpuMsTotal = 0;
            m_gpuSamples = 0;
        }
    }

    void GlRenderer::Render(const FrameParams& frame, int width, int height)
    {
        GLint areaFbo = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &areaFbo);

        if (m_profile)
        {
            ReadTimer();
            if (!m_timerPending)
            {
                glBeginQuery(GL_TIME_ELAPSED, m_timer);
            }
            // How often frames are drawn at all: idle should mean none.
            const gint64 now = g_get_monotonic_time();
            ++m_frames;
            if (now - m_framesSince >= 10 * G_USEC_PER_SEC)
            {
                if (m_framesSince)
                {
                    std::cout << m_frames << " frames in the last " << (now - m_framesSince) / G_USEC_PER_SEC << " s" << std::endl;
                }
                m_frames = 0;
                m_framesSince = now;
            }
        }

        UploadPending();
        EnsureTargets(width, height);

        glBindFramebuffer(GL_FRAMEBUFFER, m_msaaFbo);
        glViewport(0, 0, width, height);
        const Palette& palette = *frame.palette;
        glClearColor(frame.fogColor.x, frame.fogColor.y, frame.fogColor.z, 1);
        glDepthMask(GL_TRUE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);

        // Sky, behind everything.
        glDisable(GL_DEPTH_TEST);
        SetCommonUniforms(m_skyProgram, frame);
        const Mat4 inverse = Inverse(frame.viewProj);
        glUniformMatrix4fv(m_skyProgram.invViewProj, 1, GL_FALSE, inverse.m);
        glUniform3f(m_skyProgram.skyTop, frame.skyTop.x, frame.skyTop.y, frame.skyTop.z);
        glBindVertexArray(m_emptyVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glFrontFace(GL_CCW);

        // Floor (writes depth so text and shadows sit on it).
        const Vec3 sun = SunDirection();
        SetCommonUniforms(m_floorProgram, frame);
        glUniform3f(m_floorProgram.floorColor, palette.floor.x, palette.floor.y, palette.floor.z);
        glBindVertexArray(m_emptyVao);
        glDisable(GL_CULL_FACE);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

        // Blocks, then the landscape's.
        if (m_blockCount > 0 || m_landCount > 0)
        {
            glEnable(GL_CULL_FACE);
            SetCommonUniforms(m_blockProgram, frame);
            glUniform3f(m_blockProgram.sunDir, sun.x, sun.y, sun.z);
            glUniform3f(m_blockProgram.skyDir, SkyDirection.x, SkyDirection.y, SkyDirection.z);
            glUniform3f(m_blockProgram.ground, palette.hemiGround.x, palette.hemiGround.y, palette.hemiGround.z);
            if (m_blockCount > 0)
            {
                glBindVertexArray(m_blockVao);
                glDrawElementsInstanced(GL_TRIANGLES, m_meshIndexCount, GL_UNSIGNED_SHORT, nullptr, m_blockCount);
            }
            if (m_landCount > 0)
            {
                glBindVertexArray(m_landVao);
                glDrawElementsInstanced(GL_TRIANGLES, m_meshIndexCount, GL_UNSIGNED_SHORT, nullptr, m_landCount);
            }
            glDisable(GL_CULL_FACE);
        }

        // Everything below blends and leaves depth untouched. Destination alpha
        // stays 1 so GTK composites the area as opaque.
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        glDepthMask(GL_FALSE);

        if (m_shadowCount > 0)
        {
            SetCommonUniforms(m_shadowProgram, frame);
            glUniform1f(m_shadowProgram.strength, palette.shadowStrength);
            glBindVertexArray(m_shadowVao);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, m_shadowCount);
        }

        if (m_flowCount > 0)
        {
            SetCommonUniforms(m_flowProgram, frame);
            glUniform1f(m_flowProgram.time, frame.time);
            glBindVertexArray(m_flowVao);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, m_flowCount);
        }

        if ((m_thumbCount > 0 && m_hasThumbs) || (m_textCount > 0 && m_hasText) || ((m_landTextCount > 0 || m_landSignCount > 0) && m_hasLandText))
        {
            SetCommonUniforms(m_quadProgram, frame);
            glUniform1i(m_quadProgram.texture, 0);
            glActiveTexture(GL_TEXTURE0);
            if (m_thumbCount > 0 && m_hasThumbs)
            {
                glUniform1i(m_quadProgram.mode, 1);
                glBindTexture(GL_TEXTURE_2D, m_thumbTexture);
                glBindVertexArray(m_thumbVao);
                glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, m_thumbCount);
            }
            if (m_textCount > 0 && m_hasText)
            {
                glUniform1i(m_quadProgram.mode, 0);
                glBindTexture(GL_TEXTURE_2D, m_textTexture);
                glBindVertexArray(m_textVao);
                glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, m_textCount);
            }
            if (m_landTextCount > 0 && m_hasLandText)
            {
                glUniform1i(m_quadProgram.mode, 0);
                glBindTexture(GL_TEXTURE_2D, m_landTextTexture);
                glBindVertexArray(m_landTextVao);
                glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, m_landTextCount);
            }
            if (m_landSignCount > 0 && m_hasLandText)
            {
                // Signs read through whatever stands in front of them.
                glDisable(GL_DEPTH_TEST);
                glUniform1i(m_quadProgram.mode, 0);
                glBindTexture(GL_TEXTURE_2D, m_landTextTexture);
                glBindVertexArray(m_landSignVao);
                glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, m_landSignCount);
                glEnable(GL_DEPTH_TEST);
            }
        }

        glBindVertexArray(0);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);

        // Resolve the multisampled image into the GLArea's framebuffer.
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_msaaFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(areaFbo));
        glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(areaFbo));

        if (m_profile && !m_timerPending)
        {
            glEndQuery(GL_TIME_ELAPSED);
            m_timerPending = true;
        }
    }

    void GlRenderer::Capture(const std::string& path, int width, int height)
    {
        GLint areaFbo = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &areaFbo);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(areaFbo));
        std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());

        cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
        cairo_surface_flush(surface);
        unsigned char* out = cairo_image_surface_get_data(surface);
        const int stride = cairo_image_surface_get_stride(surface);
        for (int y = 0; y < height; ++y)
        {
            // GL rows are bottom-up.
            const uint8_t* src = &rgba[static_cast<size_t>(height - 1 - y) * width * 4];
            auto* dst = reinterpret_cast<uint32_t*>(out + static_cast<size_t>(y) * stride);
            for (int x = 0; x < width; ++x)
            {
                dst[x] = (uint32_t{src[x * 4]} << 16) | (uint32_t{src[x * 4 + 1]} << 8) | src[x * 4 + 2];
            }
        }
        cairo_surface_mark_dirty(surface);
        cairo_surface_write_to_png(surface, path.c_str());
        cairo_surface_destroy(surface);
        std::cout << "captured " << path << " (" << width << "x" << height << ")" << std::endl;
    }
}
