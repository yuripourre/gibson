#pragma once

// Just enough linear algebra for an orbit camera and picking. Matrices are
// column-major, matching OpenGL.

#include <cmath>
#include <utility>

namespace Gibson
{
    constexpr float Pi = 3.14159265358979f;

    struct Vec3
    {
        float x{}, y{}, z{};

        Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
        Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
        Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
        Vec3& operator+=(Vec3 o) { return *this = *this + o; }
    };

    inline float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    inline Vec3 Cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
    inline float Length(Vec3 v) { return std::sqrt(Dot(v, v)); }
    inline Vec3 Normalize(Vec3 v) { return v * (1.0f / Length(v)); }
    inline Vec3 Lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }

    struct Mat4
    {
        float m[16]{};

        static Mat4 Identity()
        {
            Mat4 r;
            r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1;
            return r;
        }

        Mat4 operator*(const Mat4& b) const
        {
            Mat4 r;
            for (int c = 0; c < 4; ++c)
            {
                for (int row = 0; row < 4; ++row)
                {
                    float sum = 0;
                    for (int k = 0; k < 4; ++k)
                    {
                        sum += m[k * 4 + row] * b.m[c * 4 + k];
                    }
                    r.m[c * 4 + row] = sum;
                }
            }
            return r;
        }

        // Transforms a point and divides by w.
        Vec3 Project(Vec3 p) const
        {
            const float x = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12];
            const float y = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13];
            const float z = m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14];
            const float w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
            return {x / w, y / w, z / w};
        }
    };

    inline Mat4 Perspective(float fovY, float aspect, float zNear, float zFar)
    {
        const float f = 1.0f / std::tan(fovY / 2);
        Mat4 r;
        r.m[0] = f / aspect;
        r.m[5] = f;
        r.m[10] = (zFar + zNear) / (zNear - zFar);
        r.m[11] = -1;
        r.m[14] = 2 * zFar * zNear / (zNear - zFar);
        return r;
    }

    inline Mat4 LookAt(Vec3 eye, Vec3 target, Vec3 up)
    {
        const Vec3 f = Normalize(target - eye);
        const Vec3 s = Normalize(Cross(f, up));
        const Vec3 u = Cross(s, f);
        Mat4 r = Mat4::Identity();
        r.m[0] = s.x;
        r.m[4] = s.y;
        r.m[8] = s.z;
        r.m[1] = u.x;
        r.m[5] = u.y;
        r.m[9] = u.z;
        r.m[2] = -f.x;
        r.m[6] = -f.y;
        r.m[10] = -f.z;
        r.m[12] = -Dot(s, eye);
        r.m[13] = -Dot(u, eye);
        r.m[14] = Dot(f, eye);
        return r;
    }

    inline Mat4 Inverse(const Mat4& a)
    {
        const float* m = a.m;
        Mat4 r;
        float* inv = r.m;
        inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
        inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
        inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
        inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
        inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
        inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
        inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
        inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
        inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
        inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
        inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
        inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
        inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
        inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
        inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
        inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
        const float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
        const float scale = det != 0 ? 1.0f / det : 0;
        for (float& v : r.m)
        {
            v *= scale;
        }
        return r;
    }

    struct Ray
    {
        Vec3 origin;
        Vec3 direction;
    };

    // Distance along the ray to an axis-aligned box, or a negative value on a miss.
    inline float IntersectBox(const Ray& ray, Vec3 min, Vec3 max)
    {
        float t0 = -1e30f, t1 = 1e30f;
        const float o[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
        const float d[3] = {ray.direction.x, ray.direction.y, ray.direction.z};
        const float lo[3] = {min.x, min.y, min.z};
        const float hi[3] = {max.x, max.y, max.z};
        for (int i = 0; i < 3; ++i)
        {
            if (std::fabs(d[i]) < 1e-9f)
            {
                if (o[i] < lo[i] || o[i] > hi[i])
                {
                    return -1;
                }
                continue;
            }
            float a = (lo[i] - o[i]) / d[i];
            float b = (hi[i] - o[i]) / d[i];
            if (a > b)
            {
                std::swap(a, b);
            }
            t0 = std::fmax(t0, a);
            t1 = std::fmin(t1, b);
            if (t0 > t1)
            {
                return -1;
            }
        }
        return t0 >= 0 ? t0 : (t1 >= 0 ? 0 : -1);
    }
}
