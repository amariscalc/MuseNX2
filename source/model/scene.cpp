// MuseNX2 — SPDX-License-Identifier: MIT
#include "model/scene.h"

#include <algorithm>
#include <cstring>
#include <map>

#include "core/log.h"
#include "model/gl.h"

namespace mnx::model {
Mat4 Camera::matrix(float aspect) const {
    Mat4 p = perspective(fov, aspect, .15f, 60);
    p.m[8] = -shift;  // x += shift * w
    return p * lookAt(at, look);
}
bool Camera::project(Vec3 p, float aspect, float& u, float& v, float& far) const {
    const Mat4 m = matrix(aspect);
    const float w = m.m[3] * p.x + m.m[7] * p.y + m.m[11] * p.z + m.m[15];
    far = w;
    if (w < .05f) return false;
    const Vec3 c = m.point(p);
    u = .5f + .5f * c.x / w, v = .5f - .5f * c.y / w;
    return true;
}
void Camera::ray(float u, float v, float aspect, Vec3& from, Vec3& way) const {
    const Vec3 z = unit(at - look), x = unit(cross({0, 1, 0}, z)), y = cross(z, x);
    const float t = std::tan(fov / 2);
    from = at;
    way = unit(x * ((2 * u - 1 - shift) * t * aspect) + y * ((1 - 2 * v) * t) - z);
}
bool Camera::ground(float u, float v, float aspect, float height, Vec3& out) const {
    Vec3 from, way;
    ray(u, v, aspect, from, way);
    if (std::fabs(way.y) < 1e-4f) return false;
    const float k = (height - from.y) / way.y;
    if (k <= 0 || k > 60) return false;
    return out = from + way * k, true;
}

SDL_BlendMode Scene::over() {
    static const SDL_BlendMode m = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD, SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    return m;
}

namespace {
constexpr int kShadow = 1024, kGrains = 700;

// What follows a skeleton: up to four joints for each point, whose matrices come as three rows each.
const char kSkin[] = R"(
attribute vec4 a_joints; attribute vec4 a_weights; uniform vec4 u_bones[BONES];
void bend(inout vec4 at, inout vec3 n) {
  vec4 a = vec4(0.0), b = vec4(0.0), c = vec4(0.0);
  for (int i = 0; i < 4; i++) { float w = i == 0 ? a_weights.x : i == 1 ? a_weights.y : i == 2 ? a_weights.z : a_weights.w; int j = int((i == 0 ? a_joints.x : i == 1 ? a_joints.y : i == 2 ? a_joints.z : a_joints.w) + 0.5) * 3; a += u_bones[j] * w; b += u_bones[j + 1] * w; c += u_bones[j + 2] * w; }
  at = vec4(dot(a, at), dot(b, at), dot(c, at), 1.0); n = vec3(dot(a.xyz, n), dot(b.xyz, n), dot(c.xyz, n));
}
)";
const char kStiff[] = "void bend(inout vec4 at, inout vec3 n) {}\n";
const char kRoomVertex[] = R"(
attribute vec3 a_at; attribute vec3 a_normal; attribute vec2 a_uv; attribute vec2 a_light; attribute float a_shade;
uniform mat4 u_all; uniform mat4 u_place; uniform mat4 u_sunAll;
varying vec3 v_at; varying vec3 v_normal; varying vec2 v_uv; varying vec2 v_light; varying float v_shade; varying vec4 v_sun; varying float v_far;
void main() {
  vec4 own = vec4(a_at, 1.0); vec3 side = a_normal; bend(own, side);
  vec4 p = u_place * own; v_at = p.xyz; v_normal = (u_place * vec4(side, 0.0)).xyz; v_uv = a_uv; v_light = a_light; v_shade = a_shade;
  v_sun = u_sunAll * p; gl_Position = u_all * p; v_far = gl_Position.w;
}
)";
// The same for the room and for what is in it: `u_baked` says whether its light comes from the pictures or is worked out.
const char kRoomFragment[] = R"(
precision highp float;
varying vec3 v_at; varying vec3 v_normal; varying vec2 v_uv; varying vec2 v_light; varying float v_shade; varying vec4 v_sun; varying float v_far;
uniform float u_baked; uniform vec4 u_base; uniform vec4 u_kind; uniform vec3 u_glow; uniform vec3 u_eye; uniform float u_scale; uniform float u_cut; uniform float u_under;
uniform vec3 u_dayTint; uniform vec3 u_lampTint; uniform vec3 u_ambient; uniform vec3 u_sunWay; uniform vec3 u_day; uniform vec3 u_lamp; uniform vec4 u_bulbs[12]; uniform vec4 u_blobs[10]; uniform vec4 u_window; uniform vec3 u_chosen;
uniform sampler2D u_picture; uniform sampler2D u_dayMap; uniform sampler2D u_lampMap; uniform sampler2D u_shadow; uniform sampler2D u_mirror; uniform vec2 u_screen; uniform float u_hasShadow; uniform float u_exposure;
float depthAt(vec2 p) { return dot(texture2D(u_shadow, p), vec4(1.0, 1.0 / 255.0, 1.0 / 65025.0, 0.0)); }
float sunlit() {
  if (u_hasShadow < 0.5) return 1.0;
  vec3 s = v_sun.xyz * 0.5 + 0.5; if (s.x < 0.0 || s.x > 1.0 || s.y < 0.0 || s.y > 1.0) return 1.0;
  float sum = 0.0, e = 1.4 / 1024.0;
  for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) sum += step(s.z - 0.004, depthAt(s.xy + vec2(float(i) - 1.0, float(j) - 1.0) * e));
  return sum / 9.0;
}
void main() {
  if (v_far > u_cut) discard;
  if (u_under > 0.5 && v_at.y < 0.012) discard;
  vec3 base = u_base.rgb;
  if (u_kind.z > 0.5) { vec4 t = texture2D(u_picture, v_uv); if (t.a < 0.35) discard; base *= t.rgb * t.rgb; }
  vec3 n = normalize(v_normal), v = normalize(u_eye - v_at); if (dot(n, v) < 0.0) n = -n;
  float rough = u_kind.y, metal = u_kind.x, nv = max(dot(n, v), 0.001), fresnel = pow(1.0 - nv, 5.0);
  float shade = sunlit(), blob = 1.0;
  if (n.y > 0.4) for (int i = 0; i < 10; i++) { vec4 b = u_blobs[i]; vec2 q = (v_at.xz - b.xy) / max(abs(b.z), 0.01); blob *= 1.0 - b.w * exp(-dot(q, q) * 1.6) * step(0.001, b.z); }
  vec3 light;
  if (u_baked > 0.5) {
    vec3 d = texture2D(u_dayMap, v_light).rgb, l = texture2D(u_lampMap, v_light).rgb;
    light = d * d * u_scale * u_dayTint * mix(0.42, 1.0, shade) + l * l * u_scale * u_lampTint * mix(0.72, 1.0, shade) + u_ambient;
  } else {
    float side = dot(n, normalize(vec3(0.0, 0.25, -1.0))) * 0.5 + 0.5, up = n.y * 0.5 + 0.5;
    light = u_day * (0.45 + 0.55 * up + 0.55 * side * side) * mix(0.55, 1.0, shade) + u_lamp * (0.55 + 0.45 * up) + u_ambient;
    for (int i = 0; i < 6; i++) { vec3 to = u_bulbs[i * 2].xyz - v_at; float r2 = dot(to, to) + 0.05; light += u_bulbs[i * 2 + 1].rgb * max(dot(n, to) / sqrt(r2) * 0.8 + 0.2, 0.0) * u_bulbs[i * 2].w / r2 * mix(0.6, 1.0, shade); }
    light *= v_shade;
  }
  light *= blob;
  vec3 lit = base * (1.0 - metal) * light, f0 = mix(vec3(0.04), base, metal), r = reflect(-v, n), shine = vec3(0.0);
  // What gives light is seen in what is smooth: the window as a plate, and the bulbs.
  if (r.z < -0.05 && u_window.z > u_window.x) {
    vec3 h = v_at + r * ((u_window.w - v_at.z) / r.z); vec2 mid = vec2((u_window.x + u_window.z) * 0.5, 1.55), half_ = vec2((u_window.z - u_window.x) * 0.5, 0.9); float soft = 0.12 + rough * 1.6;
    vec2 out_ = max(abs(h.xy - mid) - half_, 0.0); shine += u_day * 1.6 * (1.0 - smoothstep(0.0, soft, length(out_))) * (1.0 - rough);
  }
  for (int i = 0; i < 6; i++) { vec3 to = u_bulbs[i * 2].xyz - v_at; float r2 = dot(to, to) + 0.02; vec3 h = normalize(to / sqrt(r2) + v); float a = rough * rough, nh = max(dot(n, h), 0.0), d = nh * nh * (a * a - 1.0) + 1.0; shine += u_bulbs[i * 2 + 1].rgb * u_bulbs[i * 2].w * min(a * a / (3.1416 * d * d), 30.0) * 0.22 / r2 * max(dot(n, to), 0.0) / sqrt(r2); }
  lit += (f0 + (1.0 - f0) * fresnel * (1.0 - rough)) * (shine * blob + light * mix(0.5, 0.05, rough));
  if (u_kind.w > 0.0 && n.y > 0.9) {
    vec2 p = gl_FragCoord.xy / u_screen; vec3 m = vec3(0.0); float s = 0.004 + 0.018 * rough;
    m += texture2D(u_mirror, vec2(p.x, p.y)).rgb * 0.28 + texture2D(u_mirror, p + vec2(s, 0.0)).rgb * 0.18 + texture2D(u_mirror, p - vec2(s, 0.0)).rgb * 0.18 + texture2D(u_mirror, p + vec2(0.0, s * 2.0)).rgb * 0.18 + texture2D(u_mirror, p - vec2(0.0, s * 2.0)).rgb * 0.18;
    lit += m * m * u_kind.w * (0.22 + 0.9 * fresnel) * blob;
  }
  lit += u_glow + u_chosen * (0.16 + 0.8 * pow(1.0 - nv, 2.0));
  lit *= u_exposure; lit = lit * (1.0 + lit * 0.06) / (1.0 + lit * 0.42);
  gl_FragColor = vec4(sqrt(clamp(lit, 0.0, 1.0)), 1.0);
}
)";
const char kDepthVertex[] = R"(
attribute vec3 a_at; uniform mat4 u_all; uniform mat4 u_place; varying float v_z;
void main() { vec4 own = vec4(a_at, 1.0); vec3 side = vec3(0.0); bend(own, side); gl_Position = u_all * u_place * own; v_z = gl_Position.z * 0.5 + 0.5; }
)";
const char kDepthFragment[] = R"(
precision highp float; varying float v_z;
void main() { vec3 e = fract(v_z * vec3(1.0, 255.0, 65025.0)); gl_FragColor = vec4(e - e.yzz * vec3(1.0 / 255.0, 1.0 / 255.0, 0.0), 1.0); }
)";
// What is outside, by the way that it is looked at: a sky with its hour, and a city, hills or the sea before it.
const char kOutsideVertex[] = R"(
attribute vec3 a_at; uniform mat4 u_all; varying vec3 v_at; varying float v_far;
void main() { v_at = a_at; gl_Position = u_all * vec4(a_at, 1.0); v_far = gl_Position.w; }
)";
const char kOutsideFragment[] = R"(
precision highp float; varying vec3 v_at; varying float v_far;
uniform vec3 u_eye; uniform float u_time; uniform float u_hour; uniform float u_view; uniform vec4 u_air; uniform float u_glass; uniform float u_exposure; uniform float u_cut;
float hash(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
float noise(vec2 p) { vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f); return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y); }
float clouds(vec2 p) { return noise(p) * 0.5 + noise(p * 2.1 + 3.7) * 0.28 + noise(p * 4.3 + 9.1) * 0.15; }
void main() {
  if (v_far > u_cut) discard;
  vec3 way = normalize(v_at - u_eye); vec2 drop = vec2(0.0); float wet = 0.0;
  if (u_air.x > 0.01) for (int k = 0; k < 2; k++) {
    float size = k == 0 ? 9.0 : 17.0; vec2 g = v_at.xy * vec2(size, size * 0.55); float col = floor(g.x), fall = u_time * (0.12 + 0.25 * hash(vec2(col, 3.0))) * (k == 0 ? 1.0 : 0.35) + hash(vec2(col, 7.0)) * 9.0; g.y += fall;
    vec2 cell = floor(g), q = fract(g) - 0.5; float h = hash(cell + float(k) * 17.0); q.x += (h - 0.5) * 0.6; float live = step(1.0 - 0.75 * u_air.x, hash(cell + 5.1)), r = 0.10 + 0.13 * h, d = length(q * vec2(1.0, 0.62)); float in_ = live * smoothstep(r, r * 0.55, d);
    drop += -q * in_ * 0.9; wet = max(wet, in_); wet = max(wet, live * smoothstep(0.05, 0.0, abs(q.x)) * smoothstep(0.0, 0.5, q.y) * 0.16);
  }
  way.xy += drop * 0.35;
  float az = way.x / max(-way.z, 0.15) * 1.7, el = way.y / max(-way.z, 0.15) * 2.3 + 0.115;
  float day = smoothstep(5.6, 8.2, u_hour) * (1.0 - smoothstep(18.2, 20.8, u_hour)), dusk = max(1.0 - abs(u_hour - 19.4) / 1.7, 1.0 - abs(u_hour - 6.9) / 1.4); dusk = clamp(dusk, 0.0, 1.0);
  float grey = max(u_air.x, max(u_air.y * 0.8, u_air.z));
  vec3 top = mix(vec3(0.012, 0.018, 0.055), vec3(0.17, 0.40, 0.78), day), low = mix(vec3(0.045, 0.055, 0.13), vec3(0.62, 0.78, 0.92), day);
  top = mix(top, vec3(0.20, 0.17, 0.40), dusk * 0.7); low = mix(low, vec3(1.05, 0.46, 0.22), dusk * 0.85);
  top = mix(top, mix(vec3(0.03, 0.035, 0.055), vec3(0.42, 0.47, 0.54), day), grey * 0.85); low = mix(low, mix(vec3(0.06, 0.065, 0.10), vec3(0.62, 0.66, 0.70), day), grey * 0.85);
  vec3 c = mix(low, top, smoothstep(-0.02, 0.55, el));
  float night = 1.0 - max(day, dusk * 0.6);
  vec2 s = vec2(az, el) * 46.0; float star = hash(floor(s)); vec2 sq = fract(s) - 0.5; c += vec3(0.85, 0.9, 1.0) * step(0.965, star) * smoothstep(0.16, 0.0, length(sq + (star - 0.98) * 9.0)) * (0.55 + 0.45 * sin(u_time * (1.0 + 3.0 * star) + star * 90.0)) * night * (1.0 - grey) * smoothstep(0.05, 0.25, el);
  vec2 body = vec2(0.30, 0.395); float md = length((vec2(az, el) - body) * vec2(1.35, 1.0)); vec3 moon = vec3(0.95, 0.96, 1.0) * (smoothstep(0.052, 0.048, md) * (0.80 + 0.2 * noise(vec2(az, el) * 70.0)) + 0.16 * exp(-md * 9.0)); c += moon * night * (1.0 - grey);
  float cl = smoothstep(0.42, 0.78, clouds(vec2(az * 2.6 + u_time * 0.006, el * 6.5))); c = mix(c, mix(low * 1.05, vec3(1.0), day * 0.65), cl * (0.30 + 0.4 * grey) * smoothstep(0.0, 0.2, el));
  if (u_view < 0.5) {
    for (int k = 0; k < 3; k++) {
      float f = float(k), wide = 0.105 - 0.028 * f, x = az / wide + f * 7.3, id = floor(x), q = fract(x), tall = (0.055 + 0.23 * hash(vec2(id, f * 3.1 + 1.0)) * (1.0 - 0.22 * f)) * (0.72 + 0.4 * noise(vec2(id * 0.3, f)));
      if (k != 0) tall *= 0.72; float far = (2.0 - f) / 2.0; vec3 wall = mix(mix(vec3(0.030, 0.036, 0.062), vec3(0.36, 0.42, 0.50), day), low, 0.30 + 0.42 * far); wall *= 0.86 + 0.2 * step(0.5, q);
      if (el < tall && q > 0.03 && q < 0.97) { c = wall; vec2 w = vec2(q * (7.0 - f), el * (74.0 + 24.0 * f)); vec2 wi = floor(w), wf = fract(w); float on = step(0.52 + 0.30 * day, hash(wi + id * 13.7 + f * 31.0)) * smoothstep(0.12, 0.2, wf.x) * smoothstep(0.88, 0.8, wf.x) * smoothstep(0.2, 0.3, wf.y) * smoothstep(0.85, 0.75, wf.y);
        vec3 tone = mix(vec3(1.0, 0.72, 0.38), vec3(0.65, 0.82, 1.0), step(0.78, hash(wi + 3.3 + id))); c += tone * on * (0.85 - 0.72 * day) * (0.55 + 0.45 * hash(wi + 9.0)) * (1.0 - 0.45 * far); c = mix(c, low * 1.15, on * day * 0.10); }
    }
  } else if (u_view < 1.5) {
    for (int k = 0; k < 4; k++) { float f = float(k), h = 0.15 - 0.05 * f + 0.075 * noise(vec2(az * (3.0 + f * 2.2) + f * 11.0, 2.0)) + (k == 3 ? 0.028 * abs(fract(az * 26.0) - 0.5) * (0.6 + noise(vec2(az * 26.0, 1.0))) : 0.0); vec3 hill = mix(mix(vec3(0.018, 0.032, 0.055), vec3(0.13, 0.30, 0.15), day), low * mix(0.8, 1.0, day), 0.72 - 0.22 * f); if (el < h) c = hill * (0.9 + 0.1 * noise(vec2(az * 40.0, el * 60.0))); }
  } else if (u_view < 2.5) { if (el < 0.02) { float w = noise(vec2(az * 30.0 / (0.05 - el), 1.0 / (0.045 - el) + u_time * 0.35)); c = mix(low * 0.55 + top * 0.3, c * 0.5, 0.4) + vec3(0.6, 0.65, 0.7) * smoothstep(0.80, 0.95, w) * (0.10 + 0.4 * day); } }
  c = mix(c, low * 0.9 + 0.03, u_air.z * 0.75); c += u_air.w * vec3(0.7, 0.75, 1.0);
  c += wet * mix(vec3(0.05, 0.06, 0.09), vec3(0.20), day); c = mix(c, vec3(dot(c, vec3(0.33))), 0.12);
  c *= u_exposure; c = c * (1.0 + c * 0.06) / (1.0 + c * 0.42); gl_FragColor = vec4(sqrt(clamp(c, 0.0, 1.0)), 1.0);
}
)";
// Grains in the air, worked out whole by the GPU: a grain is four random numbers, and the rest is the clock.
const char kGrainVertex[] = R"(
attribute vec4 a_seed; uniform mat4 u_all; uniform float u_time; uniform float u_what; uniform vec4 u_box; uniform vec3 u_deep; uniform float u_much; uniform float u_high; varying float v_a; varying float v_what; varying float v_far;
void main() {
  vec3 p; float t = u_time, size; v_what = u_what; v_a = step(a_seed.w, u_much);
  if (u_what < 0.5) { p = vec3(mix(u_box.x, u_box.z, a_seed.x), mix(0.1, 2.6, fract(a_seed.y + t * 0.006 * (0.4 + a_seed.w))), mix(u_deep.x, u_deep.y, a_seed.z)) + vec3(sin(t * 0.21 + a_seed.w * 40.0), sin(t * 0.33 + a_seed.x * 30.0) * 0.4, cos(t * 0.17 + a_seed.y * 50.0)) * 0.16; size = 0.006 + 0.007 * a_seed.x; v_a *= (0.25 + 0.75 * a_seed.y) * (0.6 + 0.4 * sin(t * 0.9 + a_seed.z * 60.0)); }
  else if (u_what < 1.5) { float d = a_seed.z * 5.0; p = vec3(mix(u_box.x - 1.5, u_box.z + 1.5, a_seed.x) + 0.25 * d * (a_seed.x - 0.5), mix(3.6, -0.6, fract(a_seed.y + t * (1.5 + 0.5 * a_seed.w))), u_deep.z - 0.35 - d); size = 0.11; v_a *= 0.30; }
  else if (u_what < 2.5) { float d = a_seed.z * 4.0; p = vec3(mix(u_box.x - 1.5, u_box.z + 1.5, a_seed.x) + 0.2 * sin(t * 0.8 + a_seed.w * 30.0), mix(3.6, -0.6, fract(a_seed.y + t * (0.10 + 0.07 * a_seed.w))), u_deep.z - 0.25 - d); size = 0.022 + 0.022 * a_seed.w; v_a *= 0.85; }
  else { p = vec3(mix(u_box.x, u_box.z, a_seed.x), 0.4 + 1.8 * a_seed.y, mix(u_deep.x, u_deep.y, a_seed.z)) + vec3(sin(t * 0.5 + a_seed.w * 40.0), sin(t * 0.7 + a_seed.x * 30.0) * 0.5, cos(t * 0.43 + a_seed.y * 50.0)) * 0.4; size = 0.030; v_a *= pow(0.5 + 0.5 * sin(t * (0.8 + a_seed.w) + a_seed.z * 60.0), 3.0); }
  gl_Position = u_all * vec4(p, 1.0); v_far = gl_Position.w; gl_PointSize = clamp(size * u_high / gl_Position.w, 1.0, 64.0);
}
)";
const char kGrainFragment[] = R"(
precision highp float; varying float v_a; varying float v_what; varying float v_far; uniform vec3 u_tone; uniform float u_cut;
void main() { if (v_a < 0.004 || v_far > u_cut) discard; vec2 q = gl_PointCoord - 0.5; float a = v_what > 0.5 && v_what < 1.5 ? smoothstep(0.07, 0.0, abs(q.x)) * smoothstep(0.5, 0.2, abs(q.y)) : smoothstep(0.5, v_what > 2.5 ? 0.0 : 0.12, length(q)); gl_FragColor = vec4(u_tone * a * v_a, 0.0); }
)";
const char kPlateVertex[] = "attribute vec2 a_at; varying vec2 v_uv; void main() { v_uv = a_at * 0.5 + 0.5; gl_Position = vec4(a_at, 0.0, 1.0); }";
const char kBlurFragment[] = R"(
precision mediump float; varying vec2 v_uv; uniform sampler2D u_from; uniform vec2 u_step; uniform float u_first;
void main() { vec3 c = vec3(0.0); float w = 0.0; for (int i = -4; i <= 4; i++) { float k = exp(-float(i * i) * 0.11); vec3 s = texture2D(u_from, v_uv + u_step * float(i)).rgb; if (u_first > 0.5) { s *= s; s *= smoothstep(0.55, 1.0, max(s.r, max(s.g, s.b))); } c += s * k; w += k; } gl_FragColor = vec4(c / w, 1.0); }
)";
// The last step: smooth edges (after FXAA's idea), the glow round what is bright, and a little of dark in the corners.
const char kLastFragment[] = R"(
precision highp float; varying vec2 v_uv; uniform sampler2D u_from; uniform sampler2D u_glowMap; uniform vec2 u_px; uniform float u_bloom; uniform float u_whole;
float l(vec3 c) { return dot(c, vec3(0.30, 0.59, 0.11)); }
void main() {
  vec2 uv = vec2(v_uv.x, 1.0 - v_uv.y);  // SDL keeps the first row at the top
  vec4 m4 = texture2D(u_from, uv); vec3 m = m4.rgb; vec4 a4 = texture2D(u_from, uv + vec2(-0.5, -0.5) * u_px), b4 = texture2D(u_from, uv + vec2(0.5, -0.5) * u_px), c4 = texture2D(u_from, uv + vec2(-0.5, 0.5) * u_px), d4 = texture2D(u_from, uv + vec2(0.5, 0.5) * u_px);
  float a = l(a4.rgb) + a4.a, b = l(b4.rgb) + b4.a, c = l(c4.rgb) + c4.a, d = l(d4.rgb) + d4.a, me = l(m) + m4.a, lo = min(me, min(min(a, b), min(c, d))), hi = max(me, max(max(a, b), max(c, d))); vec4 out_ = m4;
  if (hi - lo > max(0.035, hi * 0.09)) {
    vec2 way = vec2(-((a + b) - (c + d)), (a + c) - (b + d)); float small = 1.0 / (min(abs(way.x), abs(way.y)) + max((a + b + c + d) * 0.03125, 0.0078)); way = clamp(way * small, -6.0, 6.0) * u_px;
    vec4 p = 0.5 * (texture2D(u_from, uv - way * 0.1667) + texture2D(u_from, uv + way * 0.1667)), q = p * 0.5 + 0.25 * (texture2D(u_from, uv - way * 0.5) + texture2D(u_from, uv + way * 0.5)); float lq = l(q.rgb) + q.a; out_ = lq < lo || lq > hi ? p : q;
  }
  if (u_whole > 0.5) { out_.rgb += texture2D(u_glowMap, uv).rgb * u_bloom; vec2 e = uv - 0.5; out_.rgb *= 1.0 - 0.34 * smoothstep(0.30, 0.80, length(e)); out_.a = 1.0; }
  gl_FragColor = out_;
}
)";

class GpuScene final : public Scene {
public:
    static std::unique_ptr<Scene> open(SDL_Renderer* renderer, std::string& why) {
        SDL_RendererInfo info;
        SDL_Window* window = SDL_RenderGetWindow(renderer);
        if (!window || SDL_GetRendererInfo(renderer, &info) || std::strcmp(info.name, "opengles2")) return why = "SDL does not draw with OpenGL ES 2", nullptr;
        SDL_RenderFlush(renderer);
        SDL_GLContext sdl = SDL_GL_GetCurrentContext();
        if (!sdl) return why = "SDL has no context", nullptr;
        SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
        auto g = std::unique_ptr<GpuScene>(new GpuScene);
        g->renderer_ = renderer, g->window_ = window, g->own_ = SDL_GL_CreateContext(window);
        SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
        const bool good = g->own_ && SDL_GL_MakeCurrent(window, g->own_) == 0 && g->begin();
        SDL_GL_MakeCurrent(window, sdl);
        if (good) return g;
        why = g->why_.empty() ? SDL_GetError() : g->why_;
        return nullptr;
    }
    ~GpuScene() override {
        for (Target& t : shown_)
            if (t.sdl) SDL_DestroyTexture(t.sdl);
        if (!own_) return;
        SDL_GLContext sdl = SDL_GL_GetCurrentContext();
        if (sdl && gl.DeleteProgram && !SDL_GL_MakeCurrent(window_, own_)) {
            for (auto& [m, k] : kept_) drop(k);
            for (auto& [p, t] : lights_) gl.DeleteTextures(1, &t);
            for (Buffer* b : {&main_, &mirror_, &shadow_, &glow_[0], &glow_[1]}) free(*b);
            gl.DeleteBuffers(1, &plate_), gl.DeleteBuffers(1, &grains_), gl.DeleteBuffers(1, &pane_), gl.DeleteFramebuffers(1, &frame_);
            gl.DeleteBuffers(1, &soft_);
            for (GLuint p : {room_.id, depth_.id, skin_.id, skinDepth_.id, outside_.id, grain_.id, blur_.id, last_.id}) gl.DeleteProgram(p);
            SDL_GL_MakeCurrent(window_, sdl);
        }
        SDL_GL_DeleteContext(own_);
    }

    SDL_Texture* draw(const Shot& s, int w, int h) override {
        const Uint64 t0 = SDL_GetPerformanceCounter();
        SDL_Texture* out = into(0, w, h, [&](GLuint id) {
            triangles_ = 0, calls_ = 0;
            sun(s);
            const float aspect = float(w) / float(h);
            const Mat4 all = s.camera.matrix(aspect);
            if (s.mirror > 0) {  // the room under the floor, small: what the floor gives back
                const int mw = std::max(64, w * 2 / 5), mh = std::max(36, h * 2 / 5);
                if (!ready(mirror_, mw, mh, true)) return false;
                bind(mirror_, mw, mh), gl.ClearColor(0, 0, 0, 1), gl.Clear(CLEAR_ALL);
                Mat4 flip;
                flip.m[5] = -1;
                Shot under = s;
                under.shadows = false;
                gl.FrontFace(CW);
                paint(under, all * flip, {s.camera.at.x, -s.camera.at.y, s.camera.at.z}, mw, mh, 1e9f, true);
                gl.FrontFace(0x0901);
            }
            if (!ready(main_, w, h, true)) return false;
            bind(main_, w, h), gl.ClearColor(0, 0, 0, 1), gl.Clear(CLEAR_ALL);
            paint(s, all, s.camera.at, w, h, 1e9f, false);
            grainsOf(s, all, h, 1e9f);
            float power = 0;
            if (s.bloom > 0) {
                const int gw = std::max(32, w / 5), gh = std::max(18, h / 5);
                if (!ready(glow_[0], gw, gh, false) || !ready(glow_[1], gw, gh, false)) return false;
                gl.Disable(DEPTH_TEST);
                for (int k = 0; k < 4; k++) {
                    const Buffer& from = k == 0 ? main_ : glow_[(k + 1) & 1];
                    bind(glow_[k & 1], gw, gh);
                    use(blur_), texture(0, from.color), gl.Uniform1i(blur_("u_from"), 0), gl.Uniform1f(blur_("u_first"), k == 0);
                    gl.Uniform2f(blur_("u_step"), k & 1 ? 0 : (k ? 2.f : 1.3f) / float(gw), k & 1 ? (k > 1 ? 2.f : 1.3f) / float(gh) : 0);
                    plate();
                }
                power = .55f * s.bloom;
            }
            last(id, w, h, power, true);
            return gl.GetError() == 0;
        });
        ms_ = double(SDL_GetPerformanceCounter() - t0) * 1000 / double(SDL_GetPerformanceFrequency());
        return out;
    }

    SDL_Texture* front(const Shot& s, float far, int w, int h, const SDL_Rect& part) override {
        SDL_Texture* out = into(1, w, h, [&](GLuint id) {
            if (!ready(main_, w, h, true)) return false;
            bind(main_, w, h);
            const SDL_Rect all{0, 0, w, h};
            SDL_Rect in;
            if (!SDL_IntersectRect(&part, &all, &in)) in = {0, 0, 1, 1};
            gl.ClearColor(0, 0, 0, 0), gl.Clear(CLEAR_ALL);
            gl.Enable(SCISSOR), gl.Scissor(in.x, h - in.y - in.h, in.w, in.h);
            const Mat4 m = s.camera.matrix(float(w) / float(h));
            paint(s, m, s.camera.at, w, h, far, false);
            gl.Disable(SCISSOR);
            last(id, w, h, 0, false);
            return gl.GetError() == 0;
        });
        if (out) SDL_SetTextureBlendMode(out, over());
        return out;
    }

private:
    struct Program {
        GLuint id = 0;
        Gl* gl = nullptr;
        mutable std::map<std::string, GLint> at;
        GLint operator()(const char* name) const {
            auto i = at.find(name);
            if (i == at.end()) i = at.emplace(name, gl->GetUniformLocation(id, name)).first;
            return i->second;
        }
    };
    struct Buffer {
        GLuint color = 0, depth = 0;
        int w = 0, h = 0;
    };
    struct Target {
        SDL_Texture* sdl = nullptr;
        GLuint id = 0;
        int w = 0, h = 0;
    };
    struct Piece {
        GLuint points = 0, list = 0, few = 0;
        size_t light = 0, shade = 0, joints = 0;  // where they begin in `points`
        bool hasLight = false, hasShade = false, big = false;
        GLsizei count = 0, fewCount = 0;
        size_t count4 = 0;  // of its points, four bytes each
    };
    struct Kept {
        unsigned long long serial = 0;
        std::map<const Part*, Piece> pieces;
        std::map<int, GLuint> pictures;
    };
    Gl gl;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Window* window_ = nullptr;
    SDL_GLContext own_ = nullptr;
    std::string why_;
    Program room_, depth_, skin_, skinDepth_, outside_, grain_, blur_, last_;
    GLuint plate_ = 0, grains_ = 0, pane_ = 0, frame_ = 0;
    Buffer main_, mirror_, shadow_, glow_[2];
    Target shown_[2];
    std::map<const Model*, Kept> kept_;
    std::map<const media::Picture*, GLuint> lights_;
    Mat4 sunAll_;
    bool shaded_ = false, wide_ = false;

    bool begin() {
        if (!gl.find()) return why_ = "functions are missing", false;
        const char* e = reinterpret_cast<const char*>(gl.GetString(EXTENSIONS));
        wide_ = e && std::strstr(e, "GL_OES_element_index_uint");
        const std::vector<const char*> room{"a_at", "a_normal", "a_uv", "a_light", "a_shade"};
        GLint most = 0;
        gl.GetIntegerv(0x8DFB, &most);  // MAX_VERTEX_UNIFORM_VECTORS
        bones_ = std::clamp((most - 24) / 3, 1, 160);
        std::string skin = kSkin;
        skin.replace(skin.find("BONES"), 5, std::to_string(bones_ * 3));
        const std::string stiff = kStiff, roomText = stiff + kRoomVertex, depthText = stiff + kDepthVertex, roomSkin = skin + kRoomVertex, depthSkin = skin + kDepthVertex;
        std::vector<const char*> bent = room;
        bent.push_back("a_joints"), bent.push_back("a_weights");
        gl.GenBuffers(1, &soft_);
        if (!program(room_, roomText.c_str(), kRoomFragment, room) || !program(depth_, depthText.c_str(), kDepthFragment, {"a_at"}) || !program(skin_, roomSkin.c_str(), kRoomFragment, bent) || !program(skinDepth_, depthSkin.c_str(), kDepthFragment, bent) || !program(outside_, kOutsideVertex, kOutsideFragment, {"a_at"}) ||
            !program(grain_, kGrainVertex, kGrainFragment, {"a_seed"}) || !program(blur_, kPlateVertex, kBlurFragment, {"a_at"}) || !program(last_, kPlateVertex, kLastFragment, {"a_at"}))
            return false;
        gl.GenFramebuffers(1, &frame_), gl.GenBuffers(1, &plate_), gl.GenBuffers(1, &grains_), gl.GenBuffers(1, &pane_);
        const float two[] = {-1, -1, 1, -1, -1, 1, 1, 1};
        gl.BindBuffer(ARRAY, plate_), gl.BufferData(ARRAY, sizeof two, two, STATIC);
        std::vector<float> seeds;
        unsigned r = 7;
        for (int i = 0; i < kGrains * 4; i++) r = r * 1664525u + 1013904223u, seeds.push_back(float(r >> 8) / float(1u << 24));
        gl.BindBuffer(ARRAY, grains_), gl.BufferData(ARRAY, ptrdiff_t(seeds.size() * 4), seeds.data(), STATIC);
        return gl.GetError() == 0;
    }
    bool program(Program& p, const char* v, const char* f, const std::vector<const char*>& names) {
        auto shader = [&](GLenum kind, const char* text) {
            const GLuint s = gl.CreateShader(kind);
            gl.ShaderSource(s, 1, &text, nullptr), gl.CompileShader(s);
            GLint ok = 0;
            gl.GetShaderiv(s, OK, &ok);
            if (ok) return s;
            char log[400] = "";
            gl.GetShaderInfoLog(s, sizeof log, nullptr, log);
            why_ = std::string("a shader does not compile: ") + log;
            return GLuint(0);
        };
        const GLuint a = shader(VERTEX, v), b = shader(FRAGMENT, f);
        if (!a || !b) return false;
        p.gl = &gl, p.id = gl.CreateProgram();
        gl.AttachShader(p.id, a), gl.AttachShader(p.id, b);
        for (size_t i = 0; i < names.size(); i++) gl.BindAttribLocation(p.id, GLuint(i), names[i]);
        gl.LinkProgram(p.id), gl.DeleteShader(a), gl.DeleteShader(b);
        GLint ok = 0;
        gl.GetProgramiv(p.id, LINKED, &ok);
        if (!ok) why_ = "a program does not link";
        return ok != 0;
    }
    void free(Buffer& b) {
        if (b.color) gl.DeleteTextures(1, &b.color);
        if (b.depth) gl.DeleteRenderbuffers(1, &b.depth);
        b = {};
    }
    void drop(Kept& k) {
        for (auto& [part, p] : k.pieces) gl.DeleteBuffers(1, &p.points), gl.DeleteBuffers(1, &p.list), p.few ? gl.DeleteBuffers(1, &p.few) : void();
        for (auto& [n, t] : k.pictures) gl.DeleteTextures(1, &t);
    }
    bool ready(Buffer& b, int w, int h, bool deep) {
        if (b.color && b.w == w && b.h == h) return true;
        free(b);
        gl.GenTextures(1, &b.color), gl.BindTexture(TEXTURE_2D, b.color);
        gl.TexImage2D(TEXTURE_2D, 0, RGBA, w, h, 0, RGBA, UBYTE, nullptr);
        for (GLenum f : {MIN, MAG}) gl.TexParameteri(TEXTURE_2D, f, &b == &shadow_ ? NEAREST : LINEAR);
        for (GLenum f : {WRAP_S, WRAP_T}) gl.TexParameteri(TEXTURE_2D, f, CLAMP);
        if (deep) gl.GenRenderbuffers(1, &b.depth), gl.BindRenderbuffer(RENDERBUFFER, b.depth), gl.RenderbufferStorage(RENDERBUFFER, deep24() ? GLenum(0x81A6) : GLenum(DEPTH16), w, h);
        b.w = w, b.h = h;
        bind(b, w, h);
        return gl.CheckFramebufferStatus(FRAMEBUFFER) == COMPLETE;
    }
    bool deep24() {
        const char* e = reinterpret_cast<const char*>(gl.GetString(EXTENSIONS));
        return e && std::strstr(e, "GL_OES_depth24");
    }
    void bind(const Buffer& b, int w, int h) { bindTo(b.color, b.depth, w, h); }
    void bindTo(GLuint color, GLuint depth, int w, int h) {
        gl.BindFramebuffer(FRAMEBUFFER, frame_);
        gl.FramebufferTexture2D(FRAMEBUFFER, COLOR0, TEXTURE_2D, color, 0);
        gl.FramebufferRenderbuffer(FRAMEBUFFER, DEPTH_AT, RENDERBUFFER, depth);
        gl.Viewport(0, 0, w, h);
    }
    void use(const Program& p) { gl.UseProgram(p.id); }
    void texture(int unit, GLuint id) { gl.ActiveTexture(TEXTURE0 + GLenum(unit)), gl.BindTexture(TEXTURE_2D, id); }
    void only(int n) {  // the first n of what a vertex has
        for (GLuint i = 0; i < 7; i++) i < GLuint(n) ? gl.EnableVertexAttribArray(i) : gl.DisableVertexAttribArray(i);
    }
    void plate() {
        only(1), gl.BindBuffer(ARRAY, plate_), gl.VertexAttribPointer(0, 2, FLOAT, 0, 0, nullptr);
        gl.Disable(CULL), gl.Disable(BLEND), gl.DrawArrays(STRIP, 0, 4), calls_++;
    }
    void last(GLuint to, int w, int h, float bloom, bool whole) {
        bindTo(to, 0, w, h);
        gl.Disable(DEPTH_TEST);
        use(last_), texture(1, glow_[1].color), texture(0, main_.color);
        gl.Uniform1i(last_("u_from"), 0), gl.Uniform1i(last_("u_glowMap"), 1), gl.Uniform2f(last_("u_px"), 1.f / float(w), 1.f / float(h));
        gl.Uniform1f(last_("u_bloom"), bloom), gl.Uniform1f(last_("u_whole"), whole);
        plate();
    }

    // SDL's texture `n`, found by its number in OpenGL, and what `f` paints in it, in the other context.
    template <class F>
    SDL_Texture* into(int n, int w, int h, F f) {
        Target& t = shown_[n];
        if (!t.sdl || t.w != w || t.h != h) {
            if (t.sdl) SDL_DestroyTexture(t.sdl);
            t = {};
            t.sdl = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h);
            if (!t.sdl) return nullptr;
            SDL_SetTextureScaleMode(t.sdl, SDL_ScaleModeLinear);
            t.w = w, t.h = h;
        }
        SDL_RenderFlush(renderer_);
        if (!t.id) {
            float u, v;
            if (SDL_GL_BindTexture(t.sdl, &u, &v)) return nullptr;
            GLint id = 0;
            gl.GetIntegerv(TEXTURE_BINDING_2D, &id);
            SDL_GL_UnbindTexture(t.sdl);
            gl.Flush();
            t.id = GLuint(id);
        }
        SDL_GLContext sdl = SDL_GL_GetCurrentContext();
        if (!sdl || SDL_GL_MakeCurrent(window_, own_)) return nullptr;
        const bool good = f(t.id);
        gl.BindFramebuffer(FRAMEBUFFER, 0), gl.Flush();
        SDL_GL_MakeCurrent(window_, sdl);
        return good ? t.sdl : nullptr;
    }

    GLuint light(const media::Picture* p) {
        GLuint& t = lights_[p];
        if (!t && p) {
            gl.GenTextures(1, &t), gl.ActiveTexture(TEXTURE0), gl.BindTexture(TEXTURE_2D, t);
            gl.TexImage2D(TEXTURE_2D, 0, RGBA, p->width, p->height, 0, RGBA, UBYTE, p->rgba.data());
            for (GLenum f : {MIN, MAG}) gl.TexParameteri(TEXTURE_2D, f, LINEAR);
            for (GLenum f : {WRAP_S, WRAP_T}) gl.TexParameteri(TEXTURE_2D, f, CLAMP);
        }
        return t;
    }
    GLuint picture(Kept& k, const Model& m, int n) {
        GLuint& t = k.pictures[n];
        if (!t) {
            const media::Picture& p = m.pictures[size_t(n)];
            const bool power = !(p.width & (p.width - 1)) && !(p.height & (p.height - 1));
            gl.GenTextures(1, &t), gl.ActiveTexture(TEXTURE0), gl.BindTexture(TEXTURE_2D, t);
            gl.TexImage2D(TEXTURE_2D, 0, RGBA, p.width, p.height, 0, RGBA, UBYTE, p.rgba.data());
            if (power) gl.GenerateMipmap(TEXTURE_2D);
            gl.TexParameteri(TEXTURE_2D, MIN, power ? MIPS : LINEAR), gl.TexParameteri(TEXTURE_2D, MAG, LINEAR);
            for (GLenum f : {WRAP_S, WRAP_T}) gl.TexParameteri(TEXTURE_2D, f, power ? REPEAT : CLAMP);
        }
        return t;
    }
    Piece& piece(Kept& k, const Part& p) {
        Piece& q = k.pieces[&p];
        if (q.points) return q;
        const size_t n = p.vertices.size(), a = n * sizeof(Vertex);
        q.hasLight = p.light.size() == n * 2, q.hasShade = p.shade.size() == n, q.light = a, q.shade = a + n * 8, q.joints = (a + n * 9 + 3) / 4 * 4;
        const bool skinned = p.joints.size() == n * 4;
        std::vector<uint8_t> all(skinned ? q.joints + n * 20 : a + n * 9);
        if (skinned) std::memcpy(&all[q.joints], p.joints.data(), n * 4), std::memcpy(&all[q.joints + n * 4], p.weights.data(), n * 16);
        std::memcpy(all.data(), p.vertices.data(), a);
        if (q.hasLight) std::memcpy(&all[q.light], p.light.data(), n * 8);
        if (q.hasShade) std::memcpy(&all[q.shade], p.shade.data(), n);
        gl.GenBuffers(1, &q.points), gl.BindBuffer(ARRAY, q.points), gl.BufferData(ARRAY, ptrdiff_t(all.size()), all.data(), STATIC);
        q.big = n > 65535, q.count4 = n * 4;
        auto list = [&](const std::vector<uint32_t>& from, GLuint& to, GLsizei& count) {
            if (from.empty() || (q.big && !wide_)) return;
            count = GLsizei(from.size());
            gl.GenBuffers(1, &to), gl.BindBuffer(ELEMENTS, to);
            if (q.big) gl.BufferData(ELEMENTS, ptrdiff_t(from.size() * 4), from.data(), STATIC);
            else {
                const std::vector<uint16_t> small(from.begin(), from.end());
                gl.BufferData(ELEMENTS, ptrdiff_t(small.size() * 2), small.data(), STATIC);
            }
        };
        list(p.indices, q.list, q.count), list(p.few, q.few, q.fewCount);
        return q;
    }
    Kept& keptOf(const Model& m) {
        Kept& k = kept_[&m];
        if (k.serial && k.serial != m.serial) drop(k), k = {};  // another one has taken its place in memory
        k.serial = m.serial;
        return k;
    }
    // Every piece of a body: by the card where it can, and here what changes its shape, as a face, or has too many joints.
    // f(piece, material, there, points): `there` says that the card bends it; if not, `points` holds it bent already.
    template <class F>
    void eachOf(const Shot::Body& b, F f) {
        const Model& m = *b.model;
        Kept& k = keptOf(m);
        for (size_t i = 0; i < m.nodes.size(); i++) {
            const Node& n = m.nodes[i];
            if (n.mesh < 0) continue;
            for (const Part& p : m.meshes[size_t(n.mesh)].parts) {
                const bool there = n.skin >= 0 && !p.joints.empty() && p.shapes.empty() && int(m.skins[size_t(n.skin)].joints.size()) <= bones_;
                Piece& q = piece(k, p);
                if (there) b.pose->rows(m.skins[size_t(n.skin)], rows_);
                else b.pose->bend(int(i), p, soft), gl.BindBuffer(ARRAY, soft_), gl.BufferData(ARRAY, ptrdiff_t(soft.size() * sizeof(Vertex)), soft.data(), STREAM);
                f(k, q, p.material >= 0 ? m.materials[size_t(p.material)] : Material(), there, there ? q.points : soft_);
            }
        }
    }
    void skinned(const Program& p, const Piece& q) {
        for (GLuint a : {5u, 6u}) gl.EnableVertexAttribArray(a);
        const size_t n = q.joints;
        gl.VertexAttribPointer(5, 4, UBYTE, 0, 4, reinterpret_cast<const void*>(n)), gl.VertexAttribPointer(6, 4, FLOAT, 0, 16, reinterpret_cast<const void*>(n + q.count4));
        gl.Uniform4fv(p("u_bones"), GLsizei(rows_.size() / 4), rows_.data());
    }
    template <class F>  // every piece of a model as it stands, with its material
    void each(const Model& m, F f) {
        Kept& k = keptOf(m);
        std::vector<Mat4> at(m.nodes.size());
        for (int i : m.order) {
            const Node& n = m.nodes[size_t(i)];
            at[size_t(i)] = n.parent < 0 ? compose(n.move, n.turn, n.scale) : at[size_t(n.parent)] * compose(n.move, n.turn, n.scale);
            if (n.mesh >= 0)
                for (const Part& p : m.meshes[size_t(n.mesh)].parts) f(k, piece(k, p), p.material >= 0 ? m.materials[size_t(p.material)] : Material(), at[size_t(i)]);
        }
    }
    void go(const Piece& p, bool few) {
        few = few && p.few;
        if (!(few ? p.few : p.list)) return;
        gl.BindBuffer(ELEMENTS, few ? p.few : p.list);
        gl.DrawElements(TRIANGLES, few ? p.fewCount : p.count, p.big ? UINT : USHORT, nullptr);
        triangles_ += size_t(few ? p.fewCount : p.count) / 3, calls_++;
    }

    void sun(const Shot& s) {
        shaded_ = s.shadows && (!s.things.empty() || s.body.model) && ready(shadow_, kShadow, kShadow, true);
        if (!shaded_) return;
        const Vec3 way = unit(s.sunWay);
        Mat4 flat;  // a box of 8 x 8 x 14 metres, seen from the light
        flat.m[0] = flat.m[5] = 1 / 3.6f, flat.m[10] = -1 / 7.f;
        // lookAt() puts the middle 6 metres before the eye: it goes back to the middle of the box.
        Mat4 centre;
        centre.m[14] = 6;
        sunAll_ = flat * (centre * lookAt(way * 6 + Vec3{0, .9f, 0}, {0, .9f, 0}));
        bind(shadow_, kShadow, kShadow), gl.ClearColor(1, 1, 1, 1), gl.Enable(DEPTH_TEST), gl.DepthMask(1), gl.Disable(BLEND), gl.Disable(CULL), gl.Clear(CLEAR_ALL);
        use(depth_), only(1), gl.UniformMatrix4fv(depth_("u_all"), 1, 0, sunAll_.m);
        for (const Shot::Thing& t : s.things)
            if (t.model) each(*t.model, [&](Kept&, const Piece& p, const Material&, const Mat4& at) {
                    const Mat4 m = t.at * at;
                    gl.UniformMatrix4fv(depth_("u_place"), 1, 0, m.m);
                    gl.BindBuffer(ARRAY, p.points), gl.VertexAttribPointer(0, 3, FLOAT, 0, sizeof(Vertex), nullptr);
                    go(p, true);
                });
        if (s.body.model)
            for (const bool card : {true, false}) {
                const Program& p = card ? skinDepth_ : depth_;
                use(p), gl.UniformMatrix4fv(p("u_all"), 1, 0, sunAll_.m), gl.UniformMatrix4fv(p("u_place"), 1, 0, s.body.at.m);
                eachOf(s.body, [&](Kept&, const Piece& q, const Material& m, bool there, GLuint points) {
                    if (there != card || m.blend) return;
                    gl.BindBuffer(ARRAY, points), only(1), gl.VertexAttribPointer(0, 3, FLOAT, 0, sizeof(Vertex), nullptr);
                    if (there) skinned(p, q);
                    go(q, false);
                });
            }
        only(1);
    }

    void paint(const Shot& s, const Mat4& all, Vec3 eye, int w, int h, float cut, bool under) {
        gl.Enable(DEPTH_TEST), gl.DepthMask(1), gl.Disable(BLEND), gl.Disable(CULL);
        auto ready_ = [&](const Program& p) {
            use(p);
            gl.UniformMatrix4fv(p("u_all"), 1, 0, all.m), gl.UniformMatrix4fv(p("u_sunAll"), 1, 0, sunAll_.m);
            auto v3 = [&](const char* n, Vec3 v) { gl.Uniform3f(p(n), v.x, v.y, v.z); };
            v3("u_eye", eye), v3("u_dayTint", s.dayTint), v3("u_lampTint", s.lampTint), v3("u_ambient", s.ambient), v3("u_sunWay", unit(s.sunWay));
            gl.Uniform1f(p("u_scale"), s.scale), gl.Uniform1f(p("u_cut"), cut), gl.Uniform1f(p("u_under"), under), gl.Uniform1f(p("u_exposure"), s.exposure), gl.Uniform1f(p("u_hasShadow"), shaded_ && s.shadows);
            gl.Uniform2f(p("u_screen"), float(w), float(h)), gl.Uniform4f(p("u_window"), s.window[0], s.window[1], s.window[2], s.window[4]);
            float bulbs[Shot::kLamps * 8] = {}, blobs[Shot::kBlobs * 4] = {};
            for (int i = 0; i < std::min(Shot::kLamps, int(s.bulbs.size())); i++) {
                const Shot::Lamp& b = s.bulbs[size_t(i)];
                const float v[8] = {b.at.x, b.at.y, b.at.z, b.size, b.color.x, b.color.y, b.color.z, 0};
                std::copy(v, v + 8, bulbs + i * 8);
            }
            for (int i = 0; i < std::min(Shot::kBlobs, int(s.blobs.size())); i++) {
                const Shot::Blob& b = s.blobs[size_t(i)];
                const float v[4] = {b.at.x, b.at.z, b.radius, b.power};
                std::copy(v, v + 4, blobs + i * 4);
            }
            gl.Uniform4fv(p("u_bulbs"), Shot::kLamps * 2, bulbs), gl.Uniform4fv(p("u_blobs"), Shot::kBlobs, blobs);
            for (const auto& [n, unit_] : {std::pair<const char*, int>{"u_picture", 0}, {"u_dayMap", 1}, {"u_lampMap", 2}, {"u_shadow", 3}, {"u_mirror", 4}}) gl.Uniform1i(p(n), unit_);
        };
        const Program& p = room_;
        ready_(p);
        auto v3 = [&](const char* n, Vec3 v) { gl.Uniform3f(p(n), v.x, v.y, v.z); };
        const GLuint day = light(s.day), lamps = light(s.lamps);
        auto model = [&](const Model& m, const Mat4& place, const Shot::Thing* t) {
            each(m, [&](Kept& k, const Piece& q, const Material& c, const Mat4& at) {
                const Mat4 whole = place * at;
                // Far or small: the few triangles are enough.
                const Vec3 mid = whole.point((m.low + m.high) * .5f);
                const float far = std::sqrt(dot(mid - eye, mid - eye)), tall = (m.high.y - m.low.y) / std::max(.2f, far) * float(h);
                const GLuint pic = c.picture >= 0 ? picture(k, m, c.picture) : 0;
                texture(1, day), texture(2, lamps), texture(3, shadow_.color), texture(4, under ? 0 : mirror_.color), texture(0, pic);
                gl.UniformMatrix4fv(p("u_place"), 1, 0, whole.m);
                gl.BindBuffer(ARRAY, q.points), only(5);
                gl.VertexAttribPointer(0, 3, FLOAT, 0, sizeof(Vertex), nullptr), gl.VertexAttribPointer(1, 3, FLOAT, 0, sizeof(Vertex), reinterpret_cast<const void*>(12)), gl.VertexAttribPointer(2, 2, FLOAT, 0, sizeof(Vertex), reinterpret_cast<const void*>(24));
                gl.VertexAttribPointer(3, 2, FLOAT, 0, 8, reinterpret_cast<const void*>(q.light));
                q.hasShade ? gl.VertexAttribPointer(4, 1, UBYTE, 1, 1, reinterpret_cast<const void*>(q.shade)) : gl.DisableVertexAttribArray(4);
                if (!q.hasShade) one();
                gl.Uniform1f(p("u_baked"), !t && q.hasLight && s.day);
                const Vec3 tint = t ? t->tint : Vec3{1, 1, 1};
                gl.Uniform4f(p("u_base"), c.r * tint.x, c.g * tint.y, c.b * tint.z, c.a), gl.Uniform4f(p("u_kind"), c.metal, c.rough, c.picture >= 0, under ? 0 : c.mirror * s.mirror);
                const float on = t ? t->on : 1;
                const Vec3 glow = Vec3{c.glowR, c.glowG, c.glowB} * (t ? on : (s.lampTint.x + s.lampTint.y) * .19f);
                v3("u_glow", glow), v3("u_day", t ? t->day : s.dayTint), v3("u_lamp", t ? t->lamp : s.lampTint), v3("u_chosen", t && t->chosen ? Vec3{.10f, .85f, .72f} : Vec3{0, 0, 0});
                go(q, tall < 150 || (under && tall < 300));
            });
        };
        if (s.base) model(*s.base, Mat4(), nullptr);
        for (const Shot::Thing& t : s.things)
            if (t.model) model(*t.model, t.at, &t);
        if (s.body.model)
            for (const bool card : {true, false}) {
                const Program& b = card ? skin_ : room_;
                if (card) ready_(b);
                else use(b);
                gl.UniformMatrix4fv(b("u_place"), 1, 0, s.body.at.m), gl.Uniform1f(b("u_baked"), 0), gl.Uniform3f(b("u_chosen"), 0, 0, 0);
                gl.Uniform3f(b("u_day"), s.body.day.x, s.body.day.y, s.body.day.z), gl.Uniform3f(b("u_lamp"), s.body.lamp.x, s.body.lamp.y, s.body.lamp.z);
                texture(1, 0), texture(2, 0), texture(3, shadow_.color), texture(4, 0);
                eachOf(s.body, [&](Kept& k, const Piece& q, const Material& c, bool there, GLuint points) {
                    if (there != card || c.a < .02f) return;
                    const GLuint pic = c.picture >= 0 ? picture(k, *s.body.model, c.picture) : 0;
                    texture(0, pic), gl.BindBuffer(ARRAY, points), only(3), one();
                    gl.VertexAttribPointer(0, 3, FLOAT, 0, sizeof(Vertex), nullptr), gl.VertexAttribPointer(1, 3, FLOAT, 0, sizeof(Vertex), reinterpret_cast<const void*>(12)), gl.VertexAttribPointer(2, 2, FLOAT, 0, sizeof(Vertex), reinterpret_cast<const void*>(24));
                    if (there) skinned(b, q);
                    gl.Uniform4f(b("u_base"), c.r, c.g, c.b, c.a), gl.Uniform4f(b("u_kind"), c.metal, c.rough, c.picture >= 0, 0);
                    gl.Uniform3f(b("u_glow"), c.glowR, c.glowG, c.glowB);
                    go(q, false);
                });
            }
        only(1);
        if (s.window[2] > s.window[0]) {
            const float a = s.window[0], b = s.window[1], c = s.window[2], d = s.window[3], z = s.window[4], v[] = {a, b, z, c, b, z, a, d, z, c, d, z};
            const Program& o = outside_;
            use(o), only(1), gl.BindBuffer(ARRAY, pane_), gl.BufferData(ARRAY, sizeof v, v, STREAM), gl.VertexAttribPointer(0, 3, FLOAT, 0, 0, nullptr);
            gl.UniformMatrix4fv(o("u_all"), 1, 0, all.m), gl.Uniform3f(o("u_eye"), eye.x, eye.y, eye.z), gl.Uniform1f(o("u_time"), s.time), gl.Uniform1f(o("u_hour"), s.hour), gl.Uniform1f(o("u_view"), float(s.view));
            gl.Uniform4f(o("u_air"), s.rain, s.snow, s.fog, s.flash), gl.Uniform1f(o("u_glass"), s.glass), gl.Uniform1f(o("u_exposure"), s.exposure), gl.Uniform1f(o("u_cut"), cut);
            gl.DrawArrays(STRIP, 0, 4), calls_++;
        }
    }
    void one() {  // a vertex with no shade of its own has all the light
        if (!attrib_) attrib_ = reinterpret_cast<void(GLAPI_CALL*)(GLuint, float)>(SDL_GL_GetProcAddress("glVertexAttrib1f"));
        if (attrib_) attrib_(4, 1);
    }
    void(GLAPI_CALL* attrib_)(GLuint, float) = nullptr;
    int bones_ = 1;
    GLuint soft_ = 0;                  // what is bent here goes to the card by this one
    std::vector<Vertex> soft;
    std::vector<float> rows_;

    void grainsOf(const Shot& s, const Mat4& all, int h, float cut) {
        const Program& p = grain_;
        use(p), only(1), gl.BindBuffer(ARRAY, grains_), gl.VertexAttribPointer(0, 4, FLOAT, 0, 0, nullptr);
        gl.Enable(DEPTH_TEST), gl.DepthMask(0), gl.Enable(BLEND), gl.BlendFuncSeparate(ONE, ONE, 0, ONE);
        gl.UniformMatrix4fv(p("u_all"), 1, 0, all.m), gl.Uniform1f(p("u_time"), s.time), gl.Uniform1f(p("u_cut"), cut), gl.Uniform1f(p("u_high"), float(h) / std::tan(s.camera.fov / 2) * .5f);
        auto kind = [&](float what, float much, Vec3 tone, const float* box, float z0, float z1, float out) {
            if (much <= .01f) return;
            gl.Uniform1f(p("u_what"), what), gl.Uniform1f(p("u_much"), much), gl.Uniform3f(p("u_tone"), tone.x, tone.y, tone.z), gl.Uniform4f(p("u_box"), box[0], box[1], box[2], box[3]), gl.Uniform3f(p("u_deep"), z0, z1, out);
            gl.DrawArrays(POINTS, 0, kGrains), calls_++;
        };
        const float whole[4] = {-2.8f, 0, 2.8f, 2.6f};
        const Vec3 d = s.dayTint, l = s.lampTint;
        kind(0, s.dust * .35f, {.10f + .35f * d.x + .22f * l.x, .10f + .33f * d.y + .16f * l.y, .10f + .30f * d.z + .10f * l.z}, whole, -2, 2.2f, 0);
        kind(3, s.fireflies * .06f, {.9f, .8f, .3f}, whole, -2, 1.5f, 0);
        if (s.window[2] > s.window[0]) {
            const float grey = .10f + .45f * d.x;
            kind(1, s.rain, {.5f * grey + .08f, .55f * grey + .09f, .65f * grey + .12f}, s.window, 0, 0, s.window[4]);
            kind(2, s.snow, {.35f + grey, .37f + grey, .42f + grey}, s.window, 0, 0, s.window[4]);
        }
        gl.DepthMask(1), gl.Disable(BLEND);
    }
};
}  // namespace

std::unique_ptr<Scene> Scene::make(SDL_Renderer* renderer, std::string& why) { return GpuScene::open(renderer, why); }
}  // namespace mnx::model
