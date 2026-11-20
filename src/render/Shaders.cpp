#include "Shaders.h"

#include <iostream>
#include <string>

namespace Gibson
{
    namespace
    {
        const char* BlockVertex = R"(
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 iPosition;
layout(location = 3) in vec3 iScale;
layout(location = 4) in vec3 iColor;
layout(location = 5) in float iEmissive;
uniform mat4 uViewProj;
out vec3 vWorld;
out vec3 vNormal;
out vec3 vColor;
out float vEmissive;
void main() {
    vWorld = iPosition + aPosition * iScale;
    vNormal = aNormal;
    vColor = iColor;
    vEmissive = iEmissive;
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";

        const char* BlockFragment = R"(
in vec3 vWorld;
in vec3 vNormal;
in vec3 vColor;
in float vEmissive;
uniform vec3 uEye;
uniform vec3 uSunDir;
uniform vec3 uSkyDir;
uniform vec3 uGround;
uniform vec3 uFogColor;
uniform vec2 uFog;
uniform float uAdditive;
uniform vec3 uRimLight;
uniform float uRimStrength;
out vec4 fragColor;
void main() {
    vec3 n = normalize(vNormal);
    vec3 ambient = mix(uGround, vec3(1.0), 0.5 + 0.5 * dot(n, uSkyDir)) * 0.7;
    float sun = max(dot(n, uSunDir), 0.0) * 0.4;
    vec3 toEye = normalize(uEye - vWorld);
    float spec = pow(max(dot(n, normalize(uSunDir + toEye)), 0.0), 32.0) * 0.05;
    float ao = mix(0.78, 1.0, clamp(vWorld.y * 3.0, 0.0, 1.0));
    // Where lights add up, what shines by its own light shines a little past its color.
    vec3 glow = vColor * (1.0 + 0.45 * uAdditive * vEmissive);
    vec3 color = mix(vColor * (ambient + sun) * ao + spec, glow, vEmissive);
    // A light around the silhouette, from behind.
    float rim = pow(1.0 - max(dot(n, toEye), 0.0), 3.0);
    color += uRimLight * (rim * uRimStrength * (1.0 - vEmissive));
    float fog = clamp((distance(uEye, vWorld) - uFog.x) / (uFog.y - uFog.x), 0.0, 1.0);
    fragColor = vec4(mix(color, uFogColor, fog), 1.0);
}
)";

        const char* ModelVertex = R"(
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
layout(location = 3) in vec3 iPosition;
layout(location = 4) in float iScale;
layout(location = 5) in vec3 iTint;
layout(location = 6) in float iGlow;
layout(location = 7) in float iYaw;
uniform mat4 uViewProj;
out vec3 vWorld;
out vec3 vNormal;
out vec3 vColor;
out float vEmissive;
void main() {
    vEmissive = 0.0;
    float s = sin(iYaw);
    float c = cos(iYaw);
    vec3 local = vec3(aPosition.x * c + aPosition.z * s, aPosition.y, aPosition.z * c - aPosition.x * s);
    vec3 pos = iPosition + local * iScale;
    vWorld = pos;
    vNormal = vec3(aNormal.x * c + aNormal.z * s, aNormal.y, aNormal.z * c - aNormal.x * s);
    vec3 base = aColor * iTint;
    vColor = mix(base, vec3(1.0), iGlow);
    gl_Position = uViewProj * vec4(pos, 1.0);
}
)";

        const char* ModelFragment = BlockFragment;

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
uniform vec3 uFocus;
uniform float uFloorGlow;
uniform vec3 uFloorLine;
uniform float uFloorPattern;
out vec4 fragColor;
// Slow, uneven waves across the floor, about 0..1: cheaper than noise and,
// this large, just as irregular to the eye.
float Patches(vec2 p) {
    return 0.5 + 0.25 * (sin(p.x * 0.37 + sin(p.y * 0.23) * 2.0) + sin(p.y * 0.31 + sin(p.x * 0.19) * 1.7));
}
// Hexagons `size` across their flats: how far `p` is from the nearest edge.
float Hexagons(vec2 p, float size) {
    const vec2 r = vec2(1.0, 1.7320508);
    p /= size;
    vec2 a = mod(p, r) - r * 0.5;
    vec2 b = mod(p - r * 0.5, r) - r * 0.5;
    vec2 g = dot(a, a) < dot(b, b) ? a : b;
    g = abs(g);
    float d = max(dot(g, vec2(0.5, 0.8660254)), g.x);
    return (0.5 - d) * size;
}
void main() {
    // A pool of light around what the camera is looking at.
    float pool = 1.0 - smoothstep(0.0, uFog.x * 0.6, distance(uFocus.xz, vWorld.xz));
    vec3 floorColor = uFloor * (1.0 + uFloorGlow * pool);
    float fog = clamp((distance(uEye, vWorld) - uFog.x) / (uFog.y - uFog.x), 0.0, 1.0);
    if (uFloorPattern > 0.0) {
        // Patterns fade out before they are too fine to draw cleanly.
        float pixel = fwidth(vWorld.x) + fwidth(vWorld.z);
        // Traced in patches that fade in and out across the board; the
        // hexagons are only worked out where they show.
        float shown = uFloorPattern * smoothstep(0.55, 0.85, Patches(vWorld.xz * 0.5)) * (1.0 - smoothstep(0.1, 0.5, pixel)) * (1.0 - fog);
        if (shown > 0.0) {
            float edge = Hexagons(vWorld.xz, 6.0);
            float line = 1.0 - smoothstep(0.025, 0.025 + pixel, edge);
            // A soft light inside the edge, as if the line were lit.
            line += 0.3 * (1.0 - smoothstep(0.0, 0.4, edge));
            floorColor = mix(floorColor, uFloorLine, 0.25 * line * shown);
        }
    }
    // Dithered: this gradient spans only a few 8-bit levels, and would band.
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    fragColor = vec4(mix(floorColor, uFogColor, fog) + (noise - 0.5) / 255.0, 1.0);
}
)";

        const char* ShadowVertex = R"(
layout(location = 0) in vec2 iCenter;
layout(location = 1) in vec2 iHalf;
layout(location = 2) in float iRadius;
layout(location = 3) in float iOpacity;
layout(location = 4) in float iBlur;
layout(location = 5) in float iY;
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
    vWorld = vec3(iCenter.x + vLocal.x, iY + 0.003, iCenter.y + vLocal.y);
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

        const char* GlowVertex = R"(
layout(location = 0) in vec2 iCenter;
layout(location = 1) in vec2 iHalf;
layout(location = 2) in float iRadius;
layout(location = 3) in float iBlur;
layout(location = 4) in vec4 iColor;
layout(location = 5) in float iY;
uniform mat4 uViewProj;
out vec2 vLocal;
out vec3 vWorld;
flat out vec2 vHalf;
flat out float vRadius;
flat out float vBlur;
flat out vec4 vColor;
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;
    vLocal = corner * (iHalf + iBlur);
    vWorld = vec3(iCenter.x + vLocal.x, iY + 0.004, iCenter.y + vLocal.y);
    vHalf = iHalf;
    vRadius = iRadius;
    vBlur = iBlur;
    vColor = iColor;
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";

        const char* GlowFragment = R"(
in vec2 vLocal;
in vec3 vWorld;
flat in vec2 vHalf;
flat in float vRadius;
flat in float vBlur;
flat in vec4 vColor;
uniform vec3 uEye;
uniform vec2 uFog;
out vec4 fragColor;
void main() {
    vec2 q = abs(vLocal) - (vHalf - vRadius);
    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - vRadius;
    float alpha = vColor.a * (1.0 - smoothstep(-vBlur * 0.5, vBlur, d));
    float fog = clamp((distance(uEye, vWorld) - uFog.x) / (uFog.y - uFog.x), 0.0, 1.0);
    fragColor = vec4(vColor.rgb, alpha * (1.0 - fog));
}
)";

        const char* QuadVertex = R"(
layout(location = 0) in vec3 iCenter;
layout(location = 1) in vec3 iAxisU;
layout(location = 2) in vec3 iAxisV;
layout(location = 3) in vec4 iUv;
layout(location = 4) in vec4 iColor;
layout(location = 5) in float iBillboard;
uniform mat4 uViewProj;
uniform vec3 uEye;
out vec2 vUv;
out vec4 vColor;
out vec3 vWorld;
flat out float vBillboard;
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;
    vec3 axisU = iAxisU;
    vec3 axisV = iAxisV;
    // Same basis as FrameFacing: face the eye, world up keeps text upright.
    if (iBillboard > 0.5) {
        float halfW = length(iAxisU);
        float halfH = length(iAxisV);
        vec3 toEye = uEye - iCenter;
        float toLen = length(toEye);
        vec3 forward = toLen > 1e-4 ? toEye / toLen : vec3(0.0, 0.0, 1.0);
        vec3 right = cross(vec3(0.0, 1.0, 0.0), forward);
        float rightLen = length(right);
        right = rightLen < 1e-4 ? vec3(1.0, 0.0, 0.0) : right / rightLen;
        vec3 up = cross(forward, right);
        axisU = right * halfW;
        axisV = up * halfH;
    }
    vWorld = iCenter + axisU * corner.x + axisV * corner.y;
    // Texture rows run top-down; +axisV is the top edge.
    vUv = vec2(mix(iUv.x, iUv.z, corner.x * 0.5 + 0.5), mix(iUv.w, iUv.y, corner.y * 0.5 + 0.5));
    vColor = iColor;
    vBillboard = iBillboard;
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";

        const char* QuadFragment = R"(
in vec2 vUv;
in vec4 vColor;
in vec3 vWorld;
flat in float vBillboard;
uniform sampler2D uTexture;
uniform int uMode;
uniform vec3 uEye;
uniform vec3 uFogColor;
uniform vec2 uFog;
out vec4 fragColor;
void main() {
    vec4 texel = texture(uTexture, vUv);
    // Mode 0: coverage-only text tinted by the instance color. Mode 1: image,
    // or a silhouette (billboard 2, or -2 lying flat) painted from the texture's alpha.
    vec4 image = abs(vBillboard) > 1.5 ? vec4(vColor.rgb, texel.a * vColor.a) : vec4(texel.rgb, texel.a * vColor.a);
    vec4 color = uMode == 0 ? vec4(vColor.rgb, texel.r * vColor.a) : image;
    if (uMode == 0) {
        // Text too small to read fades away: how many texels of the atlas land
        // on one pixel says how small it is, whatever the camera is doing.
        vec2 texels = vUv * vec2(textureSize(uTexture, 0));
        float footprint = max(length(dFdx(texels)), length(dFdy(texels)));
        color.a *= 1.0 - smoothstep(4.5, 7.0, footprint);
    }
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
    // Dithered: this gradient spans only a few 8-bit levels, and would band.
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    fragColor = vec4(mix(uFogColor, uSkyTop, up) + (noise - 0.5) / 255.0, 1.0);
}
)";

        const char* FlowVertex = R"(
layout(location = 0) in vec4 iSegment;
layout(location = 1) in vec4 iParams;
layout(location = 2) in vec4 iColor;
uniform mat4 uViewProj;
uniform float uAdditive;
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
    // A pulse carries a halo around it; lines stay as thin as they are.
    bool pulse = iParams.y > 1.5 && iParams.y < 2.5;
    float spread = pulse ? 4.0 : 1.0;
    float across = (corner.y * 2.0 - 1.0) * spread;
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
uniform float uAdditive;
out vec4 fragColor;
void main() {
    float s = vCoord.x;
    float t = vCoord.y;
    float edge = 1.0 - smoothstep(0.7, 1.0, abs(t));
    vec3 color = vColor.rgb;
    float alpha = vColor.a * edge;
    bool line = vParams.y > 0.5 && vParams.y < 3.5;
    bool pulse = vParams.y > 1.5 && vParams.y < 2.5;
    if (line) {
        // Where lights add up, lines run hot toward white.
        color = mix(color, vec3(1.0), 0.25 * uAdditive);
    }
    if (pulse) {
        // A core, in a soft halo of its color.
        float core = 1.0 - smoothstep(0.8, 1.4, abs(t));
        float halo = exp(-t * t * 0.4) * mix(0.3, 0.6, uAdditive);
        alpha = vColor.a * (core + halo);
    }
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
    } else if (vParams.y > 2.5 && vParams.y < 3.5) {
        // Antialiased dashes that settle to their average when too small to resolve.
        float dashes = s * 2.2;
        float w = fwidth(dashes);
        float f = fract(dashes);
        float dash = smoothstep(0.45 - w, 0.45 + w, f) * (1.0 - smoothstep(1.0 - w, 1.0, f));
        alpha *= mix(dash, 0.55, smoothstep(0.3, 0.8, w));
    }
    float fog = clamp((distance(uEye, vWorld) - uFog.x) / (uFog.y - uFog.x), 0.0, 1.0);
    fragColor = vec4(mix(color, uFogColor, fog), alpha * (1.0 - fog * 0.6));
}
)";

        const char* PacketVertex = R"(
layout(location = 0) in vec4 iSegment;
layout(location = 1) in vec4 iParams;
layout(location = 2) in vec4 iColor;
uniform mat4 uViewProj;
uniform float uTime;
out vec3 vLocal;
out vec3 vWorld;
flat out vec4 vColor;
const vec3 Corners[8] = vec3[8](vec3(-0.5, -0.5, -0.5), vec3(0.5, -0.5, -0.5), vec3(0.5, 0.5, -0.5), vec3(-0.5, 0.5, -0.5),
    vec3(-0.5, -0.5, 0.5), vec3(0.5, -0.5, 0.5), vec3(0.5, 0.5, 0.5), vec3(-0.5, 0.5, 0.5));
const int Faces[36] = int[36](0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4, 3, 6, 2, 3, 7, 6, 0, 4, 7, 0, 7, 3, 1, 2, 6, 1, 6, 5);
void main() {
    // Where the pulse's head is: the same timing as the flow shader's.
    float progress = (uTime - iParams.w) / max(iParams.z, 0.01);
    float live = step(0.0, progress) * step(progress, 1.0);
    vec2 head = mix(iSegment.xy, iSegment.zw, clamp(progress, 0.0, 1.0));
    vec3 local = Corners[Faces[gl_VertexID]];
    // A cube not under way collapses to nothing.
    float size = 0.26 * live;
    vLocal = local;
    vWorld = vec3(head.x, 0.2, head.y) + local * size;
    vColor = iColor;
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";

        const char* PacketFragment = R"(
in vec3 vLocal;
in vec3 vWorld;
flat in vec4 vColor;
uniform vec3 uEye;
uniform vec2 uFog;
uniform float uAdditive;
out vec4 fragColor;
void main() {
    // Bright along the cube's edges, a faint glass between them.
    vec3 q = abs(vLocal) * 2.0;
    vec3 w = fwidth(q);
    vec3 near = smoothstep(vec3(0.84) - w, vec3(0.84), q);
    float edge = max(max(near.x * near.y, near.y * near.z), near.x * near.z);
    vec3 color = mix(vColor.rgb, vec3(1.0), 0.55 * edge * uAdditive);
    float fog = clamp((distance(uEye, vWorld) - uFog.x) / (uFog.y - uFog.x), 0.0, 1.0);
    fragColor = vec4(color, (0.12 + 0.88 * edge) * vColor.a * (1.0 - fog));
}
)";

        GLuint CompileStage(GLenum type, const std::string& header, const char* body)
        {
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
        }
    }

    const ShaderSource BlockShader{BlockVertex, BlockFragment};
    const ShaderSource FloorShader{FloorVertex, FloorFragment};
    const ShaderSource ShadowShader{ShadowVertex, ShadowFragment};
    const ShaderSource GlowShader{GlowVertex, GlowFragment};
    const ShaderSource QuadShader{QuadVertex, QuadFragment};
    const ShaderSource SkyShader{SkyVertex, SkyFragment};
    const ShaderSource FlowShader{FlowVertex, FlowFragment};
    const ShaderSource ModelShader{ModelVertex, ModelFragment};
    const ShaderSource PacketShader{PacketVertex, PacketFragment};

    GlProgram Link(const ShaderSource& source, bool useEs)
    {
        const std::string header = useEs ? "#version 300 es\nprecision highp float;\nprecision highp int;\n" : "#version 330 core\n";
        GLuint vs = CompileStage(GL_VERTEX_SHADER, header, source.vertex);
        GLuint fs = CompileStage(GL_FRAGMENT_SHADER, header, source.fragment);
        GlProgram p;
        p.id = glCreateProgram();
        glAttachShader(p.id, vs);
        glAttachShader(p.id, fs);
        glLinkProgram(p.id);
        glDeleteShader(vs);
        glDeleteShader(fs);
        GLint ok = 0;
        glGetProgramiv(p.id, GL_LINK_STATUS, &ok);
        if (!ok)
        {
            char log[2048];
            glGetProgramInfoLog(p.id, sizeof(log), nullptr, log);
            std::cerr << "program link failed: " << log << std::endl;
        }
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
        p.focus = glGetUniformLocation(p.id, "uFocus");
        p.floorGlow = glGetUniformLocation(p.id, "uFloorGlow");
        p.additive = glGetUniformLocation(p.id, "uAdditive");
        p.floorLine = glGetUniformLocation(p.id, "uFloorLine");
        p.floorPattern = glGetUniformLocation(p.id, "uFloorPattern");
        p.rimLight = glGetUniformLocation(p.id, "uRimLight");
        p.rimStrength = glGetUniformLocation(p.id, "uRimStrength");
        return p;
    }
}
