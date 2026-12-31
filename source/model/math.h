// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cmath>

namespace mnx::model {
struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float k) const { return {x * k, y * k, z * k}; }
};
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vec3 unit(Vec3 a) {
    const float n = std::sqrt(dot(a, a));
    return n > 1e-12f ? a * (1 / n) : Vec3{0, 1, 0};
}
inline Vec3 blend(Vec3 a, Vec3 b, float k) { return a + (b - a) * k; }
struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};
inline Quat unit(Quat q) {
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return n > 1e-12f ? Quat{q.x / n, q.y / n, q.z / n, q.w / n} : Quat{};
}
inline Quat operator*(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat turn(Vec3 axis, float radians) {
    const float s = std::sin(radians / 2);
    axis = unit(axis);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(radians / 2)};
}
// The short way round; between near ones, a straight line is enough.
inline Quat slerp(Quat a, Quat b, float t) {
    float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (d < 0) b = {-b.x, -b.y, -b.z, -b.w}, d = -d;
    float u = 1 - t, v = t;
    if (d < .9995f) {
        const float o = std::acos(d), s = std::sin(o);
        u = std::sin(u * o) / s, v = std::sin(v * o) / s;
    }
    return unit(Quat{a.x * u + b.x * v, a.y * u + b.y * v, a.z * u + b.z * v, a.w * u + b.w * v});
}
inline Quat back(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }  // of a unit one
inline Vec3 operator*(Quat q, Vec3 v) {
    const Vec3 u{q.x, q.y, q.z}, t = cross(u, v) * 2;
    return v + t * q.w + cross(u, t);
}
// The turn whose sides are these.
inline Quat quatOf(Vec3 x, Vec3 y, Vec3 z) {
    const float t = x.x + y.y + z.z;
    if (t > 0) return unit(Quat{y.z - z.y, z.x - x.z, x.y - y.x, t + 1});
    if (x.x > y.y && x.x > z.z) return unit(Quat{1 + x.x - y.y - z.z, y.x + x.y, z.x + x.z, y.z - z.y});
    if (y.y > z.z) return unit(Quat{y.x + x.y, 1 + y.y - x.x - z.z, z.y + y.z, z.x - x.z});
    return unit(Quat{z.x + x.z, z.y + y.z, 1 + z.z - x.x - y.y, x.y - y.x});
}
// The shortest one that takes a to b.
inline Quat between(Vec3 a, Vec3 b) {
    a = unit(a), b = unit(b);
    const float d = dot(a, b);
    if (d < -.99999f) return turn(std::fabs(a.x) < .8f ? cross(a, {1, 0, 0}) : cross(a, {0, 1, 0}), 3.14159265f);
    const Vec3 c = cross(a, b);
    return unit(Quat{c.x, c.y, c.z, 1 + d});
}
struct Mat4 {  // columns, as OpenGL and glTF
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    Vec3 point(Vec3 p) const { return {m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13], m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]}; }
    Vec3 way(Vec3 p) const { return {m[0] * p.x + m[4] * p.y + m[8] * p.z, m[1] * p.x + m[5] * p.y + m[9] * p.z, m[2] * p.x + m[6] * p.y + m[10] * p.z}; }
};
inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int c = 0; c < 4; c++)
        for (int k = 0; k < 4; k++) r.m[c * 4 + k] = a.m[k] * b.m[c * 4] + a.m[4 + k] * b.m[c * 4 + 1] + a.m[8 + k] * b.m[c * 4 + 2] + a.m[12 + k] * b.m[c * 4 + 3];
    return r;
}
inline Mat4 compose(Vec3 t, Quat q, Vec3 s) {
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    Mat4 r;
    const float v[16] = {(1 - 2 * (y * y + z * z)) * s.x, 2 * (x * y + z * w) * s.x, 2 * (x * z - y * w) * s.x, 0, 2 * (x * y - z * w) * s.y, (1 - 2 * (x * x + z * z)) * s.y, 2 * (y * z + x * w) * s.y, 0,
                         2 * (x * z + y * w) * s.z, 2 * (y * z - x * w) * s.z, (1 - 2 * (x * x + y * y)) * s.z, 0, t.x, t.y, t.z, 1};
    for (int i = 0; i < 16; i++) r.m[i] = v[i];
    return r;
}
inline Mat4 perspective(float fovY, float aspect, float near, float far) {
    const float f = 1 / std::tan(fovY / 2);
    Mat4 r;
    for (float& v : r.m) v = 0;
    r.m[0] = f / aspect, r.m[5] = f, r.m[10] = (far + near) / (near - far), r.m[11] = -1, r.m[14] = 2 * far * near / (near - far);
    return r;
}
inline Mat4 lookAt(Vec3 eye, Vec3 at) {
    const Vec3 z = unit(eye - at), x = unit(cross({0, 1, 0}, z)), y = cross(z, x);
    Mat4 r;
    const float v[16] = {x.x, y.x, z.x, 0, x.y, y.y, z.y, 0, x.z, y.z, z.z, 0, -dot(x, eye), -dot(y, eye), -dot(z, eye), 1};
    for (int i = 0; i < 16; i++) r.m[i] = v[i];
    return r;
}
}  // namespace mnx::model
