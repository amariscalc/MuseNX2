// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
// What the 3D engine uses of OpenGL ES 2, asked to SDL by name: neither a header of its own nor a library to link.
#include <SDL2/SDL.h>

#include <cstddef>

#ifdef __SWITCH__
#define GLAPI_CALL
#else
#define GLAPI_CALL SDLCALL
#endif

namespace mnx::model {
using GLuint = unsigned;
using GLint = int;
using GLenum = unsigned;
using GLsizei = int;
enum : GLenum {
    TEXTURE_2D = 0x0DE1, TEXTURE_BINDING_2D = 0x8069, FRAMEBUFFER = 0x8D40, RENDERBUFFER = 0x8D41, COLOR0 = 0x8CE0, DEPTH_AT = 0x8D00, DEPTH16 = 0x81A5, COMPLETE = 0x8CD5, ARRAY = 0x8892, ELEMENTS = 0x8893,
    STATIC = 0x88E4, STREAM = 0x88E0, FLOAT = 0x1406, UINT = 0x1405, USHORT = 0x1403, UBYTE = 0x1401, RGBA = 0x1908, TRIANGLES = 4, DEPTH_TEST = 0x0B71, CULL = 0x0B44, BLEND = 0x0BE2, FRAGMENT = 0x8B30, VERTEX = 0x8B31, OK = 0x8B81, LINKED = 0x8B82,
    LINEAR = 0x2601, MIPS = 0x2703, MIN = 0x2801, MAG = 0x2800, WRAP_S = 0x2802, WRAP_T = 0x2803, CLAMP = 0x812F, REPEAT = 0x2901, TEXTURE0 = 0x84C0, SRC_ALPHA = 0x0302, LESS_SRC_ALPHA = 0x0303, ONE = 1, CW = 0x0900, CLEAR_ALL = 0x4100, EXTENSIONS = 0x1F03, POINTS = 0, SCISSOR = 0x0C11, POLYGON_OFFSET = 0x8037, NEAREST = 0x2600, STRIP = 5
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
    X(void, GetIntegerv, (GLenum, GLint*)) X(GLenum, GetError, ()) X(const unsigned char*, GetString, (GLenum)) \
    X(void, Uniform4fv, (GLint, GLsizei, const float*)) X(void, Uniform3fv, (GLint, GLsizei, const float*)) X(void, Uniform2f, (GLint, float, float)) X(void, DrawArrays, (GLenum, GLint, GLsizei)) X(void, Scissor, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, ColorMask, (unsigned char, unsigned char, unsigned char, unsigned char)) X(void, DepthFunc, (GLenum)) X(void, PolygonOffset, (float, float)) X(void, DeleteShader, (GLuint))

struct Gl {
#define X(ret, name, args) ret(GLAPI_CALL* name) args = nullptr;
    GL_CALLS(X)
#undef X
    bool find() {
        bool all = true;
#define X(ret, name, args) all = (name = reinterpret_cast<ret(GLAPI_CALL*) args>(SDL_GL_GetProcAddress("gl" #name))) != nullptr && all;
        GL_CALLS(X)
#undef X
        return all;
    }
};
}  // namespace mnx::model
