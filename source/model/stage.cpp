// MuseNX2 — SPDX-License-Identifier: MIT
#include "model/stage.h"

#include <algorithm>
#include <cstring>
#include <map>

#include "core/log.h"

#ifdef __SWITCH__
#define GLAPI_CALL
#else
#define GLAPI_CALL SDLCALL
#endif

namespace mnx::model {
namespace {
double since(Uint64 t) { return double(SDL_GetPerformanceCounter() - t) * 1000 / double(SDL_GetPerformanceFrequency()); }
Mat4 viewOf(const Eye& e) { return lookAt(e.at, e.to); }
Mat4 lensOf(const Eye& e, float aspect) {
    const Vec3 d = e.at - e.to;
    const float far = std::sqrt(dot(d, d));
    return perspective(2 * std::atan(e.height / 2 / far), aspect, far * .1f, far * 4);
}

// ---- In the processor -----------------------------------------------------------------------------------------------
// Triangles with a depth for each point, and the light at each corner. It is what tests see, and who has no OpenGL ES.
class Soft final : public Stage {
public:
    ~Soft() override {
        if (texture_) SDL_DestroyTexture(texture_);
    }
    const char* name() const override { return "processor"; }
    SDL_Texture* draw(SDL_Renderer* renderer, const Model& m, const Pose& pose, const Light& light, const Eye& eye, int width, int height) override {
        const Uint64 t0 = SDL_GetPerformanceCounter();
        const float k = std::min(1.f, 420.f / float(std::max(width, height)));
        const int w = std::max(8, int(float(width) * k)), h = std::max(8, int(float(height) * k));
        if (!texture_ || w != w_ || h != h_) {
            if (texture_) SDL_DestroyTexture(texture_);
            texture_ = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, w, h);
            if (!texture_) return nullptr;
            SDL_SetTextureScaleMode(texture_, SDL_ScaleModeLinear);
            w_ = w, h_ = h;
        }
        px_.assign(size_t(w) * size_t(h) * 4, 0), depth_.assign(size_t(w) * size_t(h), 1e9f);
        const Mat4 all = lensOf(eye, float(w) / float(h)) * viewOf(eye);
        const Vec3 sun = unit(light.from);
        for (size_t i = 0; i < m.nodes.size(); i++) {
            if (m.nodes[i].mesh < 0) continue;
            for (const Part& p : m.meshes[size_t(m.nodes[i].mesh)].parts) {
                pose.bend(int(i), p, v_);
                const Material mat = p.material >= 0 ? m.materials[size_t(p.material)] : Material();
                const media::Picture* pic = mat.picture >= 0 ? &m.pictures[size_t(mat.picture)] : nullptr;
                s_.resize(v_.size());
                for (size_t n = 0; n < v_.size(); n++) {
                    const Vertex& q = v_[n];
                    const float cw = all.m[3] * q.at.x + all.m[7] * q.at.y + all.m[11] * q.at.z + all.m[15];
                    const Vec3 c = all.point(q.at), eyeWay = unit(eye.at - q.at);
                    const float z = std::max(cw, 1e-4f), d = std::max(0.f, dot(q.normal, sun) * .75f + .25f), up = q.normal.y * .5f + .5f, edge = std::pow(1 - std::clamp(dot(q.normal, eyeWay), 0.f, 1.f), 3.f);
                    const Vec3 a = light.sky * up + light.floor * (1 - up) + light.key * (d * .55f) + light.rim * (edge * .35f);
                    s_[n] = {(c.x / z * .5f + .5f) * float(w), (.5f - c.y / z * .5f) * float(h), z, a};
                }
                for (size_t t = 0; t + 2 < p.indices.size(); t += 3) {
                    const Shown &a = s_[p.indices[t]], &b = s_[p.indices[t + 1]], &c = s_[p.indices[t + 2]];
                    const Vertex &va = v_[p.indices[t]], &vb = v_[p.indices[t + 1]], &vc = v_[p.indices[t + 2]];
                    const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                    if (std::fabs(area) < 1e-6f || (area > 0 && !mat.bothSides)) continue;  // on the screen, down is up
                    const int x0 = std::max(0, int(std::min({a.x, b.x, c.x}))), x1 = std::min(w - 1, int(std::max({a.x, b.x, c.x}))), y0 = std::max(0, int(std::min({a.y, b.y, c.y}))), y1 = std::min(h - 1, int(std::max({a.y, b.y, c.y})));
                    for (int y = y0; y <= y1; y++)
                        for (int x = x0; x <= x1; x++) {
                            const float px = float(x) + .5f, py = float(y) + .5f, u = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / area, v = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / area, r = 1 - u - v;
                            if (u < 0 || v < 0 || r < 0) continue;
                            const float z = a.z * u + b.z * v + c.z * r;
                            float& there = depth_[size_t(y * w + x)];
                            if (z >= there) continue;
                            float col[3] = {mat.r, mat.g, mat.b};
                            if (pic) {
                                const float tu = va.u * u + vb.u * v + vc.u * r, tv = va.v * u + vb.v * v + vc.v * r;
                                const int ix = int((tu - std::floor(tu)) * float(pic->width)) % pic->width, iy = int((tv - std::floor(tv)) * float(pic->height)) % pic->height;
                                const uint8_t* q = &pic->rgba[size_t(iy * pic->width + ix) * 4];
                                if (mat.blend && q[3] < 100) continue;
                                for (int n = 0; n < 3; n++) col[n] *= std::pow(float(q[n]) / 255, 2.2f);
                            }
                            there = z;
                            const Vec3 l = a.light * u + b.light * v + c.light * r;
                            const float lit[3] = {col[0] * l.x + mat.glowR, col[1] * l.y + mat.glowG, col[2] * l.z + mat.glowB};
                            uint8_t* o = &px_[size_t(y * w + x) * 4];
                            for (int n = 0; n < 3; n++) o[n] = uint8_t(std::clamp(std::pow(lit[n], 1 / 2.2f) * 255, 0.f, 255.f));
                            o[3] = 255;
                        }
                }
            }
        }
        SDL_UpdateTexture(texture_, nullptr, px_.data(), w * 4);
        ms_ = since(t0);
        return texture_;
    }

private:
    struct Shown {
        float x, y, z;
        Vec3 light;
    };
    SDL_Texture* texture_ = nullptr;
    int w_ = 0, h_ = 0;
    std::vector<uint8_t> px_;
    std::vector<float> depth_;
    std::vector<Vertex> v_;
    std::vector<Shown> s_;
};

// ---- With OpenGL ES 2 -----------------------------------------------------------------------------------------------
using GLuint = unsigned;
using GLint = int;
using GLenum = unsigned;
using GLsizei = int;
enum : GLenum {
    TEXTURE_2D = 0x0DE1, TEXTURE_BINDING_2D = 0x8069, FRAMEBUFFER = 0x8D40, RENDERBUFFER = 0x8D41, COLOR0 = 0x8CE0, DEPTH_AT = 0x8D00, DEPTH16 = 0x81A5, COMPLETE = 0x8CD5, ARRAY = 0x8892, ELEMENTS = 0x8893,
    STATIC = 0x88E4, STREAM = 0x88E0, FLOAT = 0x1406, UINT = 0x1405, USHORT = 0x1403, UBYTE = 0x1401, RGBA = 0x1908, TRIANGLES = 4, DEPTH_TEST = 0x0B71, CULL = 0x0B44, BLEND = 0x0BE2, FRAGMENT = 0x8B30, VERTEX = 0x8B31, OK = 0x8B81, LINKED = 0x8B82,
    LINEAR = 0x2601, MIPS = 0x2703, MIN = 0x2801, MAG = 0x2800, WRAP_S = 0x2802, WRAP_T = 0x2803, CLAMP = 0x812F, REPEAT = 0x2901, TEXTURE0 = 0x84C0, SRC_ALPHA = 0x0302, LESS_SRC_ALPHA = 0x0303, ONE = 1, CW = 0x0900, CLEAR_ALL = 0x4100, EXTENSIONS = 0x1F03
};
#define GL_CALLS(X)                                                                                                                                                                                                  \
    X(GLuint, CreateShader, (GLenum)) X(void, ShaderSource, (GLuint, GLsizei, const char* const*, const GLint*)) X(void, CompileShader, (GLuint)) X(void, GetShaderiv, (GLuint, GLenum, GLint*))                     \
    X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei*, char*)) X(GLuint, CreateProgram, ()) X(void, AttachShader, (GLuint, GLuint)) X(void, LinkProgram, (GLuint)) X(void, GetProgramiv, (GLuint, GLenum, GLint*)) \
    X(void, UseProgram, (GLuint)) X(GLint, GetUniformLocation, (GLuint, const char*)) X(void, BindAttribLocation, (GLuint, GLuint, const char*)) X(void, UniformMatrix4fv, (GLint, GLsizei, unsigned char, const float*)) \
    X(void, Uniform4f, (GLint, float, float, float, float)) X(void, Uniform3f, (GLint, float, float, float)) X(void, Uniform1i, (GLint, GLint)) X(void, GenBuffers, (GLsizei, GLuint*)) X(void, BindBuffer, (GLenum, GLuint))  \
    X(void, BufferData, (GLenum, ptrdiff_t, const void*, GLenum)) X(void, DeleteBuffers, (GLsizei, const GLuint*)) X(void, EnableVertexAttribArray, (GLuint)) X(void, DisableVertexAttribArray, (GLuint)) X(void, Uniform1f, (GLint, float)) X(void, DeleteTextures, (GLsizei, const GLuint*)) X(void, DeleteProgram, (GLuint)) X(void, DeleteFramebuffers, (GLsizei, const GLuint*)) X(void, DeleteRenderbuffers, (GLsizei, const GLuint*)) X(void, VertexAttribPointer, (GLuint, GLint, GLenum, unsigned char, GLsizei, const void*)) \
    X(void, DrawElements, (GLenum, GLsizei, GLenum, const void*)) X(void, GenFramebuffers, (GLsizei, GLuint*)) X(void, BindFramebuffer, (GLenum, GLuint)) X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
    X(void, GenRenderbuffers, (GLsizei, GLuint*)) X(void, BindRenderbuffer, (GLenum, GLuint)) X(void, RenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei)) X(void, FramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint)) \
    X(GLenum, CheckFramebufferStatus, (GLenum)) X(void, GenTextures, (GLsizei, GLuint*)) X(void, BindTexture, (GLenum, GLuint)) X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)) \
    X(void, TexParameteri, (GLenum, GLenum, GLint)) X(void, GenerateMipmap, (GLenum)) X(void, ActiveTexture, (GLenum)) X(void, Enable, (GLenum)) X(void, Disable, (GLenum)) X(void, DepthMask, (unsigned char))        \
    X(void, FrontFace, (GLenum)) X(void, BlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum)) X(void, Viewport, (GLint, GLint, GLsizei, GLsizei)) X(void, ClearColor, (float, float, float, float)) X(void, Clear, (GLenum)) X(void, Flush, ()) \
    X(void, GetIntegerv, (GLenum, GLint*)) X(GLenum, GetError, ()) X(const unsigned char*, GetString, (GLenum))

const char kVertex[] = R"(
attribute vec3 a_at; attribute vec3 a_normal; attribute vec2 a_uv; attribute vec4 a_joints; attribute vec4 a_weights;
uniform mat4 u_all; uniform vec3 u_eye; uniform float u_skin; uniform mat4 u_bones[BONES];
varying vec3 v_normal; varying vec3 v_way; varying vec2 v_uv;
void main() {
  vec4 at = vec4(a_at, 1.0); vec3 n = a_normal;
  if (u_skin > 0.5) {
    mat4 b = u_bones[int(a_joints.x)] * a_weights.x + u_bones[int(a_joints.y)] * a_weights.y + u_bones[int(a_joints.z)] * a_weights.z + u_bones[int(a_joints.w)] * a_weights.w;
    at = b * at; n = (b * vec4(n, 0.0)).xyz;
  }
  v_normal = n; v_way = u_eye - at.xyz; v_uv = a_uv; vec4 p = u_all * at; gl_Position = vec4(p.x, -p.y, p.z, p.w);
}
)";
// A main light that wraps round, a sky and a floor, a highlight as the roughness says, and an edge of light, that a rough
// thing such as wool shows wider.
const char kFragment[] = R"(
precision highp float;
varying vec3 v_normal; varying vec3 v_way; varying vec2 v_uv;
uniform vec4 u_base; uniform vec3 u_glow; uniform vec4 u_kind; uniform vec3 u_sun; uniform vec3 u_key; uniform vec3 u_sky; uniform vec3 u_floor; uniform vec3 u_rim; uniform sampler2D u_picture;
void main() {
  vec4 base = u_base;
  if (u_kind.z > 0.5) { vec4 t = texture2D(u_picture, v_uv); base *= vec4(pow(t.rgb, vec3(2.2)), t.a); }
  if (base.a < 0.02) discard;
  vec3 n = normalize(v_normal), v = normalize(v_way), l = normalize(u_sun), h = normalize(l + v);
  if (dot(n, v) < 0.0 && u_kind.w > 0.5) n = -n;
  float metal = u_kind.x, rough = u_kind.y, a = rough * rough, nl = dot(n, l), nv = max(dot(n, v), 0.001), nh = max(dot(n, h), 0.0);
  float wrap = max((nl + 0.35) / 1.35, 0.0); wrap *= wrap;
  float d = nh * nh * (a * a - 1.0) + 1.0; float shine = min(a * a / (3.1416 * d * d), 40.0) * max(nl, 0.0) * 0.25;
  float edge = pow(1.0 - nv, mix(4.5, 2.6, rough));
  vec3 f0 = mix(vec3(0.04), base.rgb, metal), round = mix(u_floor, u_sky, n.y * 0.5 + 0.5);
  vec3 lit = base.rgb * (1.0 - metal) * (round + u_key * wrap * 0.62) + f0 * (u_key * shine + round * mix(1.6, 0.3, rough)) + (u_rim * 0.5 + base.rgb * 0.5) * edge * (0.30 + 0.35 * max(n.y, 0.0)) + u_glow;
  lit = lit / (1.0 + max(lit - 0.75, 0.0) * 0.6);
  gl_FragColor = vec4(pow(clamp(lit, 0.0, 1.0), vec3(1.0 / 2.2)), base.a);
}
)";

class Gpu final : public Stage {
public:
    static std::unique_ptr<Gpu> open(SDL_Renderer* renderer) {
        SDL_RendererInfo info;
        SDL_Window* window = SDL_RenderGetWindow(renderer);
        if (!window || SDL_GetRendererInfo(renderer, &info) || std::strcmp(info.name, "opengles2")) return nullptr;
        SDL_RenderFlush(renderer);
        SDL_GLContext sdl = SDL_GL_GetCurrentContext();
        if (!sdl) return nullptr;
        SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
        auto g = std::unique_ptr<Gpu>(new Gpu);
        g->window_ = window, g->own_ = SDL_GL_CreateContext(window);
        SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
        const bool good = g->own_ && SDL_GL_MakeCurrent(window, g->own_) == 0 && g->begin();
        SDL_GL_MakeCurrent(window, sdl);
        if (good) return g;
        logf("3D: no context of its own (%s): the processor draws it", g->why_.empty() ? SDL_GetError() : g->why_.c_str());
        return nullptr;
    }
    ~Gpu() override {
        if (texture_) SDL_DestroyTexture(texture_);
        if (!own_) return;
        // What is shared outlives this context as long as SDL's is there, so it is given back by hand.
        SDL_GLContext sdl = SDL_GL_GetCurrentContext();
        if (sdl && DeleteRenderbuffers && !SDL_GL_MakeCurrent(window_, own_)) {
            for (auto& k : kept_) {
                for (auto* set : {&k.second.lists, &k.second.points})
                    for (auto& b : *set) DeleteBuffers(1, &b.second);
                for (auto& t : k.second.pictures) DeleteTextures(1, &t.second);
            }
            DeleteBuffers(1, &points_), DeleteFramebuffers(1, &frame_), DeleteRenderbuffers(1, &depth_), DeleteProgram(program_);
            SDL_GL_MakeCurrent(window_, sdl);
        }
        SDL_GL_DeleteContext(own_);
    }
    const char* name() const override { return "OpenGL ES 2"; }

    SDL_Texture* draw(SDL_Renderer* renderer, const Model& m, const Pose& pose, const Light& light, const Eye& eye, int width, int height) override {
        const Uint64 t0 = SDL_GetPerformanceCounter();
        if (!texture_ || width != w_ || height != h_) {
            if (texture_) SDL_DestroyTexture(texture_);
            texture_ = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height);
            if (!texture_) return nullptr;
            SDL_SetTextureScaleMode(texture_, SDL_ScaleModeLinear);
            w_ = width, h_ = height, id_ = 0;
        }
        SDL_RenderFlush(renderer);
        if (!id_) {
            float u, v;
            if (SDL_GL_BindTexture(texture_, &u, &v)) return nullptr;
            GLint id = 0;
            GetIntegerv(TEXTURE_BINDING_2D, &id);
            SDL_GL_UnbindTexture(texture_);
            Flush();
            id_ = GLuint(id), fresh_ = true;
        }
        SDL_GLContext sdl = SDL_GL_GetCurrentContext();
        if (!sdl || SDL_GL_MakeCurrent(window_, own_)) return nullptr;
        const bool good = paint(m, pose, light, eye);
        Flush();  // the other context reads it
        SDL_GL_MakeCurrent(window_, sdl);
        ms_ = since(t0);
        return good ? texture_ : nullptr;
    }

private:
    Gpu() = default;
#define X(ret, name, args) ret(GLAPI_CALL* name) args = nullptr;
    GL_CALLS(X)
#undef X
    bool begin() {
        bool all = true;
#define X(ret, name, args) all = (name = reinterpret_cast<ret(GLAPI_CALL*) args>(SDL_GL_GetProcAddress("gl" #name))) != nullptr && all;
        GL_CALLS(X)
#undef X
        if (!all) return why_ = "functions are missing", false;
        GLint room = 0;
        GetIntegerv(0x8DFB, &room);  // MAX_VERTEX_UNIFORM_VECTORS: four for each joint, and some for the rest
        bones_ = std::clamp((room - 24) / 4, 1, 64);
        std::string text = kVertex;
        text.replace(text.find("BONES"), 5, std::to_string(bones_));
        const GLuint v = shader(VERTEX, text.c_str()), f = shader(FRAGMENT, kFragment);
        if (!v || !f) return false;
        program_ = CreateProgram();
        AttachShader(program_, v), AttachShader(program_, f);
        BindAttribLocation(program_, 0, "a_at"), BindAttribLocation(program_, 1, "a_normal"), BindAttribLocation(program_, 2, "a_uv"), BindAttribLocation(program_, 3, "a_joints"), BindAttribLocation(program_, 4, "a_weights");
        LinkProgram(program_);
        GLint ok = 0;
        GetProgramiv(program_, LINKED, &ok);
        if (!ok) return why_ = "its program does not link", false;
        const char* e = reinterpret_cast<const char*>(GetString(EXTENSIONS));
        wide_ = e && std::strstr(e, "GL_OES_element_index_uint");
        GenFramebuffers(1, &frame_), GenRenderbuffers(1, &depth_), GenBuffers(1, &points_);
        return GetError() == 0;
    }
    GLuint shader(GLenum kind, const char* text) {
        const GLuint s = CreateShader(kind);
        ShaderSource(s, 1, &text, nullptr), CompileShader(s);
        GLint ok = 0;
        GetShaderiv(s, OK, &ok);
        if (ok) return s;
        char log[300] = "";
        GetShaderInfoLog(s, sizeof log, nullptr, log);
        why_ = std::string("a shader does not compile: ") + log;
        return 0;
    }
    bool paint(const Model& m, const Pose& pose, const Light& light, const Eye& eye) {
        BindFramebuffer(FRAMEBUFFER, frame_);
        if (fresh_) {
            FramebufferTexture2D(FRAMEBUFFER, COLOR0, TEXTURE_2D, id_, 0);
            BindRenderbuffer(RENDERBUFFER, depth_), RenderbufferStorage(RENDERBUFFER, DEPTH16, w_, h_);
            FramebufferRenderbuffer(FRAMEBUFFER, DEPTH_AT, RENDERBUFFER, depth_);
            fresh_ = false;
        }
        if (CheckFramebufferStatus(FRAMEBUFFER) != COMPLETE) return false;
        // The empty part has the character's own tone, so that its edges do not go dark when they are mixed.
        float tone[3] = {.5f, .5f, .5f};
        if (!m.materials.empty()) tone[0] = std::pow(m.materials[0].r, .45f) * .7f, tone[1] = std::pow(m.materials[0].g, .45f) * .7f, tone[2] = std::pow(m.materials[0].b, .45f) * .7f;
        Viewport(0, 0, w_, h_), DepthMask(1), ClearColor(tone[0], tone[1], tone[2], 0), Clear(CLEAR_ALL);
        Enable(DEPTH_TEST), Enable(BLEND), BlendFuncSeparate(SRC_ALPHA, LESS_SRC_ALPHA, ONE, LESS_SRC_ALPHA), FrontFace(CW);  // it is drawn upside down, as SDL keeps its textures
        UseProgram(program_);
        const Mat4 all = lensOf(eye, float(w_) / float(h_)) * viewOf(eye);
        auto at = [&](const char* n) { return GetUniformLocation(program_, n); };
        auto three = [&](const char* n, Vec3 v) { Uniform3f(at(n), v.x, v.y, v.z); };
        UniformMatrix4fv(at("u_all"), 1, 0, all.m);
        three("u_eye", eye.at), three("u_sun", light.from), three("u_key", light.key), three("u_sky", light.sky), three("u_floor", light.floor), three("u_rim", light.rim);
        Uniform1i(at("u_picture"), 0), ActiveTexture(TEXTURE0);
        const GLint base = at("u_base"), glow = at("u_glow"), kind = at("u_kind");
        Kept& kept = kept_[&m];
        for (int pass = 0; pass < 2; pass++)  // what lets see through it, after all the rest
            for (size_t i = 0; i < m.nodes.size(); i++) {
                if (m.nodes[i].mesh < 0) continue;
                const Mesh& mesh = m.meshes[size_t(m.nodes[i].mesh)];
                for (const Part& p : mesh.parts) {
                    const Material mat = p.material >= 0 ? m.materials[size_t(p.material)] : Material();
                    if (int(mat.blend) != pass || p.indices.empty()) continue;
                    // A part with a skin and no shapes goes to the card once, and the card bends it. The face, which is small and
                    // changes, is bent here.
                    const int skin = m.nodes[i].skin;
                    const bool there = skin >= 0 && !p.joints.empty() && p.shapes.empty() && int(m.skins[size_t(skin)].joints.size()) <= bones_;
                    if (there) {
                        GLuint& points = kept.points[&p];
                        const size_t n = p.vertices.size(), from = n * sizeof(Vertex);
                        if (!points) {
                            GenBuffers(1, &points), BindBuffer(ARRAY, points);
                            std::vector<uint8_t> all_(from + n * 20);
                            std::memcpy(all_.data(), p.vertices.data(), from), std::memcpy(&all_[from], p.joints.data(), n * 4), std::memcpy(&all_[from + n * 4], p.weights.data(), n * 16);
                            BufferData(ARRAY, ptrdiff_t(all_.size()), all_.data(), STATIC);
                        } else BindBuffer(ARRAY, points);
                        EnableVertexAttribArray(3), VertexAttribPointer(3, 4, UBYTE, 0, 4, reinterpret_cast<const void*>(from));
                        EnableVertexAttribArray(4), VertexAttribPointer(4, 4, FLOAT, 0, 16, reinterpret_cast<const void*>(from + n * 4));
                        const Skin& k = m.skins[size_t(skin)];
                        std::vector<Mat4> bones(k.joints.size());
                        for (size_t b = 0; b < bones.size(); b++) bones[b] = pose.world(k.joints[b]) * k.inverse[b];
                        UniformMatrix4fv(at("u_bones"), GLsizei(bones.size()), 0, bones[0].m);
                    } else {
                        pose.bend(int(i), p, v_);
                        BindBuffer(ARRAY, points_), BufferData(ARRAY, ptrdiff_t(v_.size() * sizeof(Vertex)), v_.data(), STREAM);
                        DisableVertexAttribArray(3), DisableVertexAttribArray(4);
                    }
                    Uniform1f(at("u_skin"), there ? 1.f : 0.f);
                    for (GLuint a = 0; a < 3; a++) EnableVertexAttribArray(a), VertexAttribPointer(a, a == 2 ? 2 : 3, FLOAT, 0, sizeof(Vertex), reinterpret_cast<const void*>(size_t(a) * 12));
                    GLuint& list = kept.lists[&p];
                    const bool big = p.vertices.size() > 65535;
                    if (big && !wide_) continue;
                    if (!list) {
                        GenBuffers(1, &list), BindBuffer(ELEMENTS, list);
                        if (big) BufferData(ELEMENTS, ptrdiff_t(p.indices.size() * 4), p.indices.data(), STATIC);
                        else {
                            const std::vector<uint16_t> small(p.indices.begin(), p.indices.end());
                            BufferData(ELEMENTS, ptrdiff_t(small.size() * 2), small.data(), STATIC);
                        }
                    } else BindBuffer(ELEMENTS, list);
                    if (mat.picture >= 0) {
                        GLuint& t = kept.pictures[mat.picture];
                        if (!t) {
                            const media::Picture& pic = m.pictures[size_t(mat.picture)];
                            const bool power = !(pic.width & (pic.width - 1)) && !(pic.height & (pic.height - 1));
                            GenTextures(1, &t), BindTexture(TEXTURE_2D, t);
                            TexImage2D(TEXTURE_2D, 0, RGBA, pic.width, pic.height, 0, RGBA, UBYTE, pic.rgba.data());
                            if (power) GenerateMipmap(TEXTURE_2D);
                            TexParameteri(TEXTURE_2D, MIN, power ? MIPS : LINEAR), TexParameteri(TEXTURE_2D, MAG, LINEAR);
                            for (GLenum w : {WRAP_S, WRAP_T}) TexParameteri(TEXTURE_2D, w, power ? REPEAT : CLAMP);
                        } else BindTexture(TEXTURE_2D, t);
                    }
                    if (mat.bothSides) Disable(CULL);
                    else Enable(CULL);
                    Uniform4f(base, mat.r, mat.g, mat.b, mat.a), Uniform3f(glow, mat.glowR, mat.glowG, mat.glowB), Uniform4f(kind, mat.metal, mat.rough, mat.picture >= 0, mat.bothSides);
                    DrawElements(TRIANGLES, GLsizei(p.indices.size()), big ? UINT : USHORT, nullptr);
                }
            }
        return GetError() == 0;
    }

    struct Kept {
        std::map<const Part*, GLuint> lists, points;
        std::map<int, GLuint> pictures;
    };
    SDL_Window* window_ = nullptr;
    SDL_GLContext own_ = nullptr;
    SDL_Texture* texture_ = nullptr;
    std::string why_;
    GLuint program_ = 0, frame_ = 0, depth_ = 0, points_ = 0, id_ = 0;
    int w_ = 0, h_ = 0, bones_ = 1;
    bool fresh_ = true, wide_ = false;
    std::map<const Model*, Kept> kept_;  // a stage lives with its model
    std::vector<Vertex> v_;
};
}  // namespace

std::unique_ptr<Stage> Stage::make(SDL_Renderer* renderer, bool gpu) {
    if (gpu)
        if (auto g = Gpu::open(renderer)) return g;
    return std::make_unique<Soft>();
}
}  // namespace mnx::model
