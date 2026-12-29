#include "engine/GlRenderer.h"
#include "engine/Particles.h"
#include "ShadowMath.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <type_traits>
#include <unordered_map>
#include <cstring>
#include <vector>

// OpenGL via GLX or an offscreen EGL/OpenGL ES 3 context. Locally declared ABI.
// See GlRenderer.h for the honesty contract (renderer string verbatim).

#if defined(ENGINE_HAS_X11) && !defined(_WIN32)
#define TRIFORGE_GLX 1
#include <X11/Xlib.h>
#else
#define TRIFORGE_GLX 0
#endif
#if !TRIFORGE_GLX && !defined(_WIN32) && (defined(__ANDROID__) || defined(TRIFORGE_EGL_PREVIEW))
#define TRIFORGE_GLES 1
#else
#define TRIFORGE_GLES 0
#endif
#if defined(_WIN32)
#define TRIFORGE_WGL 1
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#define TRIFORGE_WGL 0
#endif
#if TRIFORGE_GLX || TRIFORGE_GLES
#include <dlfcn.h>
#endif
#define TRIFORGE_DESKTOP_GL (TRIFORGE_GLX || TRIFORGE_WGL)

namespace engine {

#if !TRIFORGE_GLX && !TRIFORGE_GLES && !TRIFORGE_WGL
struct GlRenderer::Impl {};
GlRenderer::GlRenderer() = default;
GlRenderer::~GlRenderer() = default;
namespace {
const char* kNoGlx = "OpenGL/GLX renderer not compiled in this build "
                     "(needs Linux + X11 found at configure time)";
}
GlRenderResult GlRenderer::render(IWindow&, const Scene&, Entity, int, int,
                                  const RenderSettings&) const {
    GlRenderResult r; r.error = kNoGlx; return r;
}
GlRenderResult GlRenderer::presentFrame(IWindow&, const Scene&, Entity,
                                        const RenderSettings&) const {
    GlRenderResult r; r.error = kNoGlx; return r;
}
bool GlRenderer::present(IWindow&, std::string* error) const {
    if (error) *error = kNoGlx;
    return false;
}
bool GlRenderer::presentImage(IWindow&, const Image&, std::string* error) const {
    if (error) *error = kNoGlx;
    return false;
}
GlTextureResult GlRenderer::renderToTexture(IWindow&, const Scene&, Entity, int,
                                            int, const RenderSettings&) const {
    GlTextureResult r; r.error = kNoGlx; return r;
}
GlTextureResult GlRenderer::uploadRgbaTexture(IWindow&, const std::uint8_t*, int,
                                              int) const {
    GlTextureResult r; r.error = kNoGlx; return r;
}
bool GlRenderer::readTexturePixels(IWindow&, std::uint64_t, int, int,
                                   std::vector<std::uint8_t>&,
                                   std::string* error) const {
    if (error) *error = kNoGlx;
    return false;
}
GlCacheStats GlRenderer::cacheStats() const { return {}; }
void GlRenderer::clearCache() const {}
#else

namespace {

// ---- Minimal GL/GLX ABI ---------------------------------------------------
using GLenum = std::uint32_t;
using GLuint = std::uint32_t;
using GLint = std::int32_t;
using GLsizei = std::int32_t;
using GLfloat = float;
using GLboolean = unsigned char;
using GLbitfield = std::uint32_t;
#if TRIFORGE_GLX
using GLXContext = void*;
using GLXFBConfig = void*;
using GLXDrawable = unsigned long;
#elif TRIFORGE_GLES
using EglDisplay = void*;
using EglContext = void*;
using EglSurface = void*;
using EglConfig = void*;
using EglInt = std::int32_t;
using EglBoolean = unsigned int;
constexpr EglInt kEglNone=0x3038,kEglSurfaceType=0x3033,kEglPbufferBit=1,
    kEglRenderableType=0x3040,kEglEs3Bit=0x40,kEglRedSize=0x3024,kEglGreenSize=0x3023,
    kEglBlueSize=0x3022,kEglAlphaSize=0x3021,kEglWidth=0x3057,kEglHeight=0x3056,
    kEglContextClientVersion=0x3098;
constexpr unsigned kEglOpenGlesApi=0x30A0;
#endif

constexpr GLenum kGlFalse = 0;
constexpr GLenum kGlNone = 0;
constexpr GLenum kGlTriangles = 0x0004;
constexpr GLenum kGlUnsignedByte = 0x1401;
constexpr GLenum kGlUnsignedInt = 0x1405;
constexpr GLenum kGlFloat = 0x1406;
constexpr GLenum kGlDepthBufferBit = 0x00000100;
constexpr GLenum kGlColorBufferBit = 0x00004000;
constexpr GLenum kGlDepthTest = 0x0B71;
constexpr GLenum kGlCullFace = 0x0B44;
constexpr GLenum kGlBack = 0x0405;
constexpr GLenum kGlCcw = 0x0901;
constexpr GLenum kGlLess = 0x0201;
constexpr GLenum kGlRgb = 0x1907;
constexpr GLenum kGlRgba = 0x1908;
constexpr GLenum kGlRgba8 = 0x8058;
constexpr GLenum kGlRgba16f = 0x881A;
constexpr GLenum kGlHalfFloat = 0x140B;
constexpr GLenum kGlDepthComponent = 0x1902;
constexpr GLenum kGlDepthComponent24 = 0x81A6;
constexpr GLenum kGlVendor = 0x1F00;
constexpr GLenum kGlRendererStr = 0x1F01;
constexpr GLenum kGlVersion = 0x1F02;
constexpr GLenum kGlShadingLanguageVersion = 0x8B8C;
constexpr GLenum kGlArrayBuffer = 0x8892;
constexpr GLenum kGlElementArrayBuffer = 0x8893;
constexpr GLenum kGlStaticDraw = 0x88E4;
constexpr GLenum kGlVertexShader = 0x8B31;
constexpr GLenum kGlFragmentShader = 0x8B30;
constexpr GLenum kGlCompileStatus = 0x8B81;
constexpr GLenum kGlLinkStatus = 0x8B82;
constexpr GLenum kGlInfoLogLength = 0x8B84;
constexpr GLenum kGlPackAlignment = 0x0D05;
constexpr GLenum kGlUnpackAlignment = 0x0CF5;
constexpr GLenum kGlTexture2D = 0x0DE1;
constexpr GLenum kGlTexture0 = 0x84C0;
constexpr GLenum kGlTexture1 = 0x84C1;
constexpr GLint kGlRepeat = 0x2901;
constexpr GLint kGlLinearMipmapLinear = 0x2703;
constexpr GLenum kGlTextureMaxLevel = 0x813D;
constexpr GLenum kGlNumExtensions = 0x821D;
constexpr GLenum kGlMaxAnisotropyExt = 0x84FF;
constexpr GLenum kGlTextureMaxAnisotropyExt = 0x84FE;
constexpr GLenum kGlTextureMagFilter = 0x2800;
constexpr GLenum kGlTextureMinFilter = 0x2801;
constexpr GLenum kGlTextureWrapS = 0x2802;
constexpr GLenum kGlTextureWrapT = 0x2803;
constexpr GLint kGlNearest = 0x2600;
constexpr GLint kGlLinear = 0x2601;
constexpr GLint kGlClampToEdge = 0x812F;
constexpr GLenum kGlFramebuffer = 0x8D40;
constexpr GLenum kGlRenderbuffer = 0x8D41;
constexpr GLenum kGlColorAttachment0 = 0x8CE0;
constexpr GLenum kGlDepthAttachment = 0x8D00;
constexpr GLenum kGlFramebufferComplete = 0x8CD5;
constexpr GLenum kGlPolygonOffsetFill = 0x8037;
constexpr GLenum kGlPoints = 0x0000;
constexpr GLenum kGlBlend = 0x0BE2;
constexpr GLenum kGlSrcAlpha = 0x0302;
constexpr GLenum kGlOneMinusSrcAlpha = 0x0303;
constexpr GLenum kGlProgramPointSize = 0x8642;
constexpr GLenum kGlDynamicDraw = 0x88E8;

#if TRIFORGE_GLX
constexpr int kGlxRgbaType = 0x8014;
constexpr int kGlxContextMajorVersionArb = 0x2091;
constexpr int kGlxContextMinorVersionArb = 0x2092;
constexpr int kGlxContextProfileMaskArb = 0x9126;
constexpr int kGlxContextCoreProfileBitArb = 0x00000001;
#endif

struct GlApi {
    void* lib = nullptr;
#if TRIFORGE_GLX
    GLXContext (*glXCreateContextAttribsARB)(Display*, GLXFBConfig, GLXContext, int,
                                             const int*) = nullptr;
    GLXContext (*glXCreateNewContext)(Display*, GLXFBConfig, int, GLXContext, int) = nullptr;
    int (*glXMakeCurrent)(Display*, GLXDrawable, GLXContext) = nullptr;
    void (*glXDestroyContext)(Display*, GLXContext) = nullptr;
    void (*glXSwapBuffers)(Display*, GLXDrawable) = nullptr;
#elif TRIFORGE_GLES
    void* eglLib=nullptr;
    EglDisplay (*eglGetDisplay)(void*)=nullptr;
    EglBoolean (*eglInitialize)(EglDisplay,EglInt*,EglInt*)=nullptr;
    EglBoolean (*eglBindAPI)(unsigned)=nullptr;
    EglBoolean (*eglChooseConfig)(EglDisplay,const EglInt*,EglConfig*,EglInt,EglInt*)=nullptr;
    EglSurface (*eglCreatePbufferSurface)(EglDisplay,EglConfig,const EglInt*)=nullptr;
    EglContext (*eglCreateContext)(EglDisplay,EglConfig,EglContext,const EglInt*)=nullptr;
    EglBoolean (*eglMakeCurrent)(EglDisplay,EglSurface,EglSurface,EglContext)=nullptr;
    EglBoolean (*eglDestroyContext)(EglDisplay,EglContext)=nullptr;
    EglBoolean (*eglDestroySurface)(EglDisplay,EglSurface)=nullptr;
    EglBoolean (*eglTerminate)(EglDisplay)=nullptr;
    EglInt (*eglGetError)()=nullptr;
    void* (*eglGetProcAddress)(const char*)=nullptr;
#endif
    void (*glViewport)(GLint, GLint, GLsizei, GLsizei) = nullptr;
    void (*glClearColor)(GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
    void (*glClear)(GLbitfield) = nullptr;
    void (*glEnable)(GLenum) = nullptr;
    void (*glDisable)(GLenum) = nullptr;
    void (*glDepthFunc)(GLenum) = nullptr;
    void (*glCullFace)(GLenum) = nullptr;
    void (*glFrontFace)(GLenum) = nullptr;
    void (*glDrawElements)(GLenum, GLsizei, GLenum, const void*) = nullptr;
    void (*glDrawArrays)(GLenum, GLint, GLsizei) = nullptr;
#if TRIFORGE_DESKTOP_GL
    void (*glDrawBuffer)(GLenum) = nullptr;
#else
    void (*glDrawBuffers)(GLsizei,const GLenum*)=nullptr;
#endif
    void (*glReadBuffer)(GLenum) = nullptr;
    void (*glReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*) = nullptr;
    void (*glPixelStorei)(GLenum, GLint) = nullptr;
    void (*glFinish)() = nullptr;
    GLenum (*glGetError)() = nullptr;
    const unsigned char* (*glGetString)(GLenum) = nullptr;
    void (*glPolygonOffset)(GLfloat, GLfloat) = nullptr;
    void (*glBlendFunc)(GLenum, GLenum) = nullptr;
    void (*glDepthMask)(GLboolean) = nullptr;
    void (*glGenVertexArrays)(GLsizei, GLuint*) = nullptr;
    void (*glBindVertexArray)(GLuint) = nullptr;
    void (*glDeleteVertexArrays)(GLsizei, const GLuint*) = nullptr;
    void (*glGenBuffers)(GLsizei, GLuint*) = nullptr;
    void (*glBindBuffer)(GLenum, GLuint) = nullptr;
    void (*glBufferData)(GLenum, std::ptrdiff_t, const void*, GLenum) = nullptr;
    void (*glDeleteBuffers)(GLsizei, const GLuint*) = nullptr;
    void (*glVertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei,
                                  const void*) = nullptr;
    void (*glEnableVertexAttribArray)(GLuint) = nullptr;
    // Instancing (GL 3.3 core). Loaded optionally: when absent the main
    // pass falls back to regular per-entity draws.
    void (*glDrawElementsInstanced)(GLenum, GLsizei, GLenum, const void*,
                                    GLsizei) = nullptr;
    void (*glVertexAttribDivisor)(GLuint, GLuint) = nullptr;
    void (*glDisableVertexAttribArray)(GLuint) = nullptr;
    GLuint (*glCreateShader)(GLenum) = nullptr;
    void (*glShaderSource)(GLuint, GLsizei, const char* const*, const GLint*) = nullptr;
    void (*glCompileShader)(GLuint) = nullptr;
    void (*glGetShaderiv)(GLuint, GLenum, GLint*) = nullptr;
    void (*glGetShaderInfoLog)(GLuint, GLsizei, GLsizei*, char*) = nullptr;
    void (*glDeleteShader)(GLuint) = nullptr;
    GLuint (*glCreateProgram)() = nullptr;
    void (*glAttachShader)(GLuint, GLuint) = nullptr;
    void (*glLinkProgram)(GLuint) = nullptr;
    void (*glGetProgramiv)(GLuint, GLenum, GLint*) = nullptr;
    void (*glGetProgramInfoLog)(GLuint, GLsizei, GLsizei*, char*) = nullptr;
    void (*glDeleteProgram)(GLuint) = nullptr;
    void (*glUseProgram)(GLuint) = nullptr;
    GLint (*glGetUniformLocation)(GLuint, const char*) = nullptr;
    void (*glUniform1i)(GLint, GLint) = nullptr;
    void (*glUniform1f)(GLint, GLfloat) = nullptr;
    void (*glUniform2f)(GLint, GLfloat, GLfloat) = nullptr;
    void (*glUniform3f)(GLint, GLfloat, GLfloat, GLfloat) = nullptr;
    void (*glUniform3fv)(GLint, GLsizei, const GLfloat*) = nullptr;
    void (*glUniform1fv)(GLint, GLsizei, const GLfloat*) = nullptr;
    void (*glUniformMatrix4fv)(GLint, GLsizei, GLboolean, const GLfloat*) = nullptr;
    void (*glUniformMatrix3fv)(GLint, GLsizei, GLboolean, const GLfloat*) = nullptr;
    void (*glGenTextures)(GLsizei, GLuint*) = nullptr;
    void (*glBindTexture)(GLenum, GLuint) = nullptr;
    void (*glTexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum,
                         GLenum, const void*) = nullptr;
    void (*glTexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum,
                            GLenum, const void*) = nullptr;
    void (*glTexParameteri)(GLenum, GLenum, GLint) = nullptr;
    void (*glTexParameterf)(GLenum, GLenum, GLfloat) = nullptr;
    void (*glGetFloatv)(GLenum, GLfloat*) = nullptr;
    void (*glGetIntegerv)(GLenum, GLint*) = nullptr;
    const unsigned char* (*glGetStringi)(GLenum, GLuint) = nullptr;
    void (*glDeleteTextures)(GLsizei, const GLuint*) = nullptr;
    void (*glActiveTexture)(GLenum) = nullptr;
    void (*glGenFramebuffers)(GLsizei, GLuint*) = nullptr;
    void (*glBindFramebuffer)(GLenum, GLuint) = nullptr;
    void (*glFramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint) = nullptr;
    void (*glDeleteFramebuffers)(GLsizei, const GLuint*) = nullptr;
    void (*glGenRenderbuffers)(GLsizei, GLuint*) = nullptr;
    void (*glBindRenderbuffer)(GLenum, GLuint) = nullptr;
    void (*glRenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei) = nullptr;
    void (*glFramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint) = nullptr;
    void (*glDeleteRenderbuffers)(GLsizei, const GLuint*) = nullptr;
    GLenum (*glCheckFramebufferStatus)(GLenum) = nullptr;

    ~GlApi() {
#if !TRIFORGE_WGL
        if (lib) dlclose(lib);
#endif
#if TRIFORGE_GLES
        if (eglLib) dlclose(eglLib);
#endif
    }

    void* resolve(const char* name) {
#if TRIFORGE_WGL
        auto proc=wglGetProcAddress(name);
        auto value=reinterpret_cast<std::uintptr_t>(proc);
        if(proc&&value>3&&value!=static_cast<std::uintptr_t>(-1))return reinterpret_cast<void*>(proc);
        return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(lib),name));
#else
        void* ptr=dlsym(lib,name);
#if TRIFORGE_GLES
        if(!ptr)ptr=eglGetProcAddress(name);
#endif
        return ptr;
#endif
    }
    bool load(std::string& error) {
#if TRIFORGE_GLX
        lib = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!lib) lib = dlopen("libGL.so", RTLD_NOW | RTLD_LOCAL);
        if (!lib) {error="libGL not found";return false;}
#elif TRIFORGE_WGL
        lib=GetModuleHandleW(L"opengl32.dll");
        if(!lib){error="System opengl32.dll unavailable";return false;}
#else
        eglLib=dlopen("libEGL.so",RTLD_NOW|RTLD_LOCAL);
        if(!eglLib)eglLib=dlopen("libEGL.so.1",RTLD_NOW|RTLD_LOCAL);
        lib=dlopen("libGLESv3.so",RTLD_NOW|RTLD_LOCAL);
        if(!lib)lib=dlopen("libGLESv2.so",RTLD_NOW|RTLD_LOCAL);
        if(!lib)lib=dlopen("libGLESv2.so.2",RTLD_NOW|RTLD_LOCAL);
        if(!lib||!eglLib){error="EGL/OpenGL ES runtime libraries unavailable";return false;}
        bool eglOk=true;
        auto eglSym=[&](const char* name,auto& fn){
            fn=reinterpret_cast<std::remove_reference_t<decltype(fn)>>(dlsym(eglLib,name));
            if(!fn){if(eglOk)error=std::string("EGL missing symbol ")+name;eglOk=false;}
        };
#define TF_EGL_SYM(name) eglSym(#name,name)
        TF_EGL_SYM(eglGetDisplay); TF_EGL_SYM(eglInitialize); TF_EGL_SYM(eglBindAPI);
        TF_EGL_SYM(eglChooseConfig); TF_EGL_SYM(eglCreatePbufferSurface); TF_EGL_SYM(eglCreateContext);
        TF_EGL_SYM(eglMakeCurrent); TF_EGL_SYM(eglDestroyContext); TF_EGL_SYM(eglDestroySurface);
        TF_EGL_SYM(eglTerminate); TF_EGL_SYM(eglGetError); TF_EGL_SYM(eglGetProcAddress);
#undef TF_EGL_SYM
        if(!eglOk)return false;
#endif
        bool ok = true;
        auto sym = [&](const char* name, auto& fn) {
            void* ptr=resolve(name);
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(ptr);
            if (!fn) {
                if (ok) error = std::string("GL missing symbol ") + name;
                ok = false;
            }
        };
#if TRIFORGE_GLX
        glXCreateContextAttribsARB =
            reinterpret_cast<decltype(glXCreateContextAttribsARB)>(
                dlsym(lib, "glXCreateContextAttribsARB"));
        sym("glXCreateNewContext", glXCreateNewContext);
        sym("glXMakeCurrent", glXMakeCurrent);
        sym("glXDestroyContext", glXDestroyContext);
        sym("glXSwapBuffers", glXSwapBuffers);
#endif
        sym("glViewport", glViewport);
        sym("glClearColor", glClearColor);
        sym("glClear", glClear);
        sym("glEnable", glEnable);
        sym("glDisable", glDisable);
        sym("glDepthFunc", glDepthFunc);
        sym("glCullFace", glCullFace);
        sym("glFrontFace", glFrontFace);
        sym("glDrawElements", glDrawElements);
        sym("glDrawArrays", glDrawArrays);
#if TRIFORGE_DESKTOP_GL
        sym("glDrawBuffer", glDrawBuffer);
#else
        sym("glDrawBuffers", glDrawBuffers);
#endif
        sym("glReadBuffer", glReadBuffer);
        sym("glReadPixels", glReadPixels);
        sym("glPixelStorei", glPixelStorei);
        sym("glFinish", glFinish);
        sym("glGetError", glGetError);
        sym("glGetString", glGetString);
        sym("glPolygonOffset", glPolygonOffset);
        sym("glBlendFunc", glBlendFunc);
        sym("glDepthMask", glDepthMask);
        sym("glGenVertexArrays", glGenVertexArrays);
        sym("glBindVertexArray", glBindVertexArray);
        sym("glDeleteVertexArrays", glDeleteVertexArrays);
        sym("glGenBuffers", glGenBuffers);
        sym("glBindBuffer", glBindBuffer);
        sym("glBufferData", glBufferData);
        sym("glDeleteBuffers", glDeleteBuffers);
        sym("glVertexAttribPointer", glVertexAttribPointer);
        sym("glEnableVertexAttribArray", glEnableVertexAttribArray);
        glDrawElementsInstanced =
            reinterpret_cast<decltype(glDrawElementsInstanced)>(
                resolve("glDrawElementsInstanced"));
        glVertexAttribDivisor = reinterpret_cast<decltype(glVertexAttribDivisor)>(
            resolve("glVertexAttribDivisor"));
        glDisableVertexAttribArray =
            reinterpret_cast<decltype(glDisableVertexAttribArray)>(
                resolve("glDisableVertexAttribArray"));
        sym("glCreateShader", glCreateShader);
        sym("glShaderSource", glShaderSource);
        sym("glCompileShader", glCompileShader);
        sym("glGetShaderiv", glGetShaderiv);
        sym("glGetShaderInfoLog", glGetShaderInfoLog);
        sym("glDeleteShader", glDeleteShader);
        sym("glCreateProgram", glCreateProgram);
        sym("glAttachShader", glAttachShader);
        sym("glLinkProgram", glLinkProgram);
        sym("glGetProgramiv", glGetProgramiv);
        sym("glGetProgramInfoLog", glGetProgramInfoLog);
        sym("glDeleteProgram", glDeleteProgram);
        sym("glUseProgram", glUseProgram);
        sym("glGetUniformLocation", glGetUniformLocation);
        sym("glUniform1i", glUniform1i);
        sym("glUniform1f", glUniform1f);
        sym("glUniform2f", glUniform2f);
        sym("glUniform3f", glUniform3f);
        sym("glUniform3fv", glUniform3fv);
        sym("glUniform1fv", glUniform1fv);
        sym("glUniformMatrix4fv", glUniformMatrix4fv);
        sym("glUniformMatrix3fv", glUniformMatrix3fv);
        sym("glGenTextures", glGenTextures);
        sym("glBindTexture", glBindTexture);
        sym("glTexImage2D", glTexImage2D);
        sym("glTexSubImage2D", glTexSubImage2D);
        sym("glTexParameteri", glTexParameteri);
        sym("glTexParameterf", glTexParameterf);
        sym("glGetFloatv", glGetFloatv);
        sym("glGetIntegerv", glGetIntegerv);
        sym("glGetStringi", glGetStringi);
        sym("glDeleteTextures", glDeleteTextures);
        sym("glActiveTexture", glActiveTexture);
        sym("glGenFramebuffers", glGenFramebuffers);
        sym("glBindFramebuffer", glBindFramebuffer);
        sym("glFramebufferTexture2D", glFramebufferTexture2D);
        sym("glDeleteFramebuffers", glDeleteFramebuffers);
        sym("glGenRenderbuffers", glGenRenderbuffers);
        sym("glBindRenderbuffer", glBindRenderbuffer);
        sym("glRenderbufferStorage", glRenderbufferStorage);
        sym("glFramebufferRenderbuffer", glFramebufferRenderbuffer);
        sym("glDeleteRenderbuffers", glDeleteRenderbuffers);
        sym("glCheckFramebufferStatus", glCheckFramebufferStatus);
        return ok;
    }
};

const char* kSkyVertex = R"GLSL(
#version 330 core
out float vT;
out vec2 vNdc;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vT = 1.0 - p.y; // 0 at top of screen, 1 at bottom
    vNdc = p * 2.0 - 1.0;
    gl_Position = vec4(vNdc, 0.999, 1.0);
}
)GLSL";

const char* kSkyFragment = R"GLSL(
#version 330 core
in float vT;
in vec2 vNdc;
out vec4 fragColor;
uniform vec3 uSkyTop;
uniform vec3 uSkyBottom;
uniform int uToneMap;
uniform int uDeferToneMap; // post on: output linear HDR, composite tone maps
uniform float uExposure;
uniform int uProceduralSky;
uniform vec3 uCamForward;
uniform vec3 uCamRight;
uniform vec3 uCamUp;
uniform float uTanHalfFov;
uniform float uAspect;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
vec3 aces(vec3 c) {
    c = max(c * uExposure, vec3(0.0));
    vec3 mapped = clamp((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14),
                        0.0, 1.0);
    return pow(mapped, vec3(1.0 / 2.2));
}
// Mirrors engine::skyRadiance exactly.
vec3 skyRadiance(vec3 dir, vec3 sunDir, vec3 sunColor) {
    vec3 d = normalize(dir);
    vec3 zenith = vec3(0.03, 0.12, 0.50);
    vec3 horizon = vec3(0.55, 0.68, 0.88);
    vec3 ground = vec3(0.23, 0.20, 0.16);
    vec3 sky;
    if (d.y >= 0.0) {
        float tt = pow(1.0 - d.y, 3.0);
        sky = mix(zenith, horizon, tt);
    } else {
        float tt = pow(min(-d.y * 3.0, 1.0), 0.7);
        sky = mix(horizon, ground, tt);
    }
    float cosSun = max(dot(d, normalize(sunDir)), 0.0);
    float disc = smoothstep(0.9993, 0.9999, cosSun);
    float glow = pow(cosSun, 180.0) * 0.55 + pow(cosSun, 8.0) * 0.08;
    return sky + sunColor * (disc * 9.0 + glow);
}
void main() {
    vec3 c;
    if (uProceduralSky != 0) {
        vec3 dir = uCamForward + uCamRight * (vNdc.x * uTanHalfFov * uAspect) +
                   uCamUp * (vNdc.y * uTanHalfFov);
        c = skyRadiance(dir, uSunDir, uSunColor);
        if (uToneMap == 0 && uDeferToneMap == 0) c = clamp(c, 0.0, 1.0);
    } else {
        c = mix(uSkyTop, uSkyBottom, clamp(vT, 0.0, 1.0));
    }
    if (uToneMap != 0 && uDeferToneMap == 0) c = aces(c);
    fragColor = vec4(c, 1.0);
}
)GLSL";

const char* kMeshVertex = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 aColor;
// Per-instance model matrix columns + normal matrix columns (divisor 1),
// used only when uInstanced != 0; otherwise the uniforms below apply.
layout(location = 4) in vec4 aInstanceModel0;
layout(location = 5) in vec4 aInstanceModel1;
layout(location = 6) in vec4 aInstanceModel2;
layout(location = 7) in vec4 aInstanceModel3;
layout(location = 8) in vec3 aInstanceNormal0;
layout(location = 9) in vec3 aInstanceNormal1;
layout(location = 10) in vec3 aInstanceNormal2;
uniform mat4 uMvp;
uniform mat4 uModel;
uniform mat3 uNormalMatrix;
uniform mat4 uViewProj;
uniform int uInstanced;
out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUv;
out vec3 vColor;
void main() {
    mat4 model = uModel;
    mat3 normalMatrix = uNormalMatrix;
    if (uInstanced != 0) {
        model = mat4(aInstanceModel0, aInstanceModel1, aInstanceModel2,
                     aInstanceModel3);
        normalMatrix = mat3(aInstanceNormal0, aInstanceNormal1,
                            aInstanceNormal2);
    }
    vec4 world = model * vec4(aPos, 1.0);
    vWorldPos = world.xyz;
    vNormal = normalMatrix * aNormal;
    vUv = aUv;
    vColor = aColor;
    gl_Position = (uInstanced != 0 ? uViewProj * world
                                   : uMvp * vec4(aPos, 1.0));
}
)GLSL";

// Fullscreen textured quad for presentImage (CPU Image blit). The image
// uploads top row first, so v=0 is the top row: uv.y flips vs NDC.
#if TRIFORGE_DESKTOP_GL
const char* kImageVertex = R"GLSL(
#version 330 core
out vec2 vUv;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vec2 ndc = p * 2.0 - 1.0;
    vUv = vec2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    gl_Position = vec4(ndc, 0.0, 1.0);
}
)GLSL";

const char* kImageFragment = R"GLSL(
#version 330 core
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D uImage;
void main() { fragColor = texture(uImage, vUv); }
)GLSL";

#endif
const char* kDepthVertex = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPos;
uniform mat4 uMvp;
void main() { gl_Position = uMvp * vec4(aPos, 1.0); }
)GLSL";

const char* kDepthFragment = R"GLSL(
#version 330 core
void main() {}
)GLSL";

// Particle billboards as point sprites: CPU computes pixel size per
// particle (world size, focal length, distance), fragment applies the
// same soft disc falloff as the software renderer.
const char* kParticleVertex = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aColor;
layout(location = 2) in float aSizePx;
uniform mat4 uViewProj;
out vec4 vColor;
void main() {
    vColor = aColor;
    gl_PointSize = aSizePx;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)GLSL";

const char* kParticleFragment = R"GLSL(
#version 330 core
in vec4 vColor;
out vec4 fragColor;
void main() {
    vec2 d = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(d, d);
    if (r2 > 1.0) discard;
    float falloff = 1.0 - r2;
    fragColor = vec4(vColor.rgb, vColor.a * falloff * falloff);
}
)GLSL";

// Mirrors SoftwareRenderer shading: Lambert fallback, or Cook-Torrance GGX
// PBR with ACES tone mapping; directional shadow map with 3x3 PCF.
const char* kMeshFragment = R"GLSL(
#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUv;
in vec3 vColor;
out vec4 fragColor;
uniform vec3 uBaseColor;
uniform sampler2D uAlbedoTexture;
uniform int uHasAlbedoTexture;
uniform int uTextureSrgb;
uniform vec2 uUvScale;
uniform float uRoughness;
uniform float uMetallic;
uniform vec3 uEmissive;
uniform float uEmissiveIntensity;
uniform vec3 uCameraPos;
uniform int uShadingMode; // 0 = Lambert, 1 = PBR
uniform int uDeferToneMap; // post on: output linear HDR, composite tone maps
uniform float uExposure;
uniform vec3 uLightDir;      // toward the directional light
uniform vec3 uLightColor;
uniform float uLightIntensity;
uniform int uPointCount;
uniform vec3 uPointPos[4];
uniform vec3 uPointColor[4];
uniform float uPointIntensity[4];
uniform float uPointRange[4];
uniform int uShadowEnabled;
uniform sampler2D uShadowMap;
uniform mat4 uLightViewProj;
uniform float uShadowNormalBias;
uniform float uShadowDepthBias;
uniform float uShadowTexel;

float shadowFactor(vec3 worldPos, vec3 n) {
    if (uShadowEnabled == 0) return 1.0;
    // Slope-scaled bias, mirrors detail::shadow*BiasFor in ShadowMath.h.
    float nDotL = clamp(dot(n, uLightDir), 0.0, 1.0);
    float nb = uShadowNormalBias * (0.5 + (1.0 - nDotL));
    float c = max(nDotL, 0.05);
    float slope = sqrt(max(0.0, 1.0 - c * c)) / c;
    float db = uShadowDepthBias * (0.35 + 0.65 * min(slope, 4.0)); // uShadowDepthBias = texelWorld/depthRange
    vec4 clip = uLightViewProj * vec4(worldPos + n * nb, 1.0);
    vec3 ndc = clip.xyz / clip.w;
    if (ndc.x < -1.0 || ndc.x > 1.0 || ndc.y < -1.0 || ndc.y > 1.0 || ndc.z > 1.0)
        return 1.0;
    vec2 uv = ndc.xy * 0.5 + 0.5;
    float currentDepth = ndc.z * 0.5 + 0.5;
    float lit = 0.0;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            vec2 suv = clamp(uv + vec2(float(dx), float(dy)) * uShadowTexel,
                             vec2(0.0), vec2(1.0));
            float stored = texture(uShadowMap, suv).r;
            lit += (currentDepth - db <= stored) ? 1.0 : 0.0;
        }
    }
    return lit / 9.0;
}

vec3 pbrDirect(vec3 albedo, vec3 n, vec3 v, vec3 l, vec3 radiance) {
    float nDotL = max(dot(n, l), 0.0);
    if (nDotL <= 0.0) return vec3(0.0);
    float nDotV = max(dot(n, v), 0.0);
    vec3 h = normalize(v + l);
    float nDotH = max(dot(n, h), 0.0);
    float vDotH = max(dot(v, h), 0.0);
    float rough = clamp(uRoughness, 0.04, 1.0);
    float alpha = rough * rough;
    float alpha2 = alpha * alpha;
    float denomD = nDotH * nDotH * (alpha2 - 1.0) + 1.0;
    float distribution = alpha2 / max(3.14159265 * denomD * denomD, 1e-6);
    float k = (rough + 1.0) * (rough + 1.0) / 8.0;
    float gV = nDotV / (nDotV * (1.0 - k) + k);
    float gL = nDotL / (nDotL * (1.0 - k) + k);
    vec3 f0 = mix(vec3(0.04), albedo, uMetallic);
    vec3 fresnel = f0 + (vec3(1.0) - f0) * pow(1.0 - vDotH, 5.0);
    vec3 specular = fresnel * (distribution * gV * gL /
                               max(4.0 * nDotV * nDotL, 1e-4));
    vec3 diffuse = albedo * (1.0 - uMetallic);
    return (diffuse + specular * 3.14159265) * radiance * nDotL;
}

vec3 aces(vec3 c) {
    c = max(c * uExposure, vec3(0.0));
    vec3 mapped = clamp((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14),
                        0.0, 1.0);
    return pow(mapped, vec3(1.0 / 2.2));
}

vec3 srgbToLinear(vec3 c) {
    vec3 lo = c / 12.92;
    vec3 hi = pow((c + 0.055) / 1.055, vec3(2.4));
    return mix(hi, lo, lessThanEqual(c, vec3(0.04045)));
}
vec3 hemisphereAmbient(vec3 n) {
    float tt = 0.5 + 0.5 * clamp(n.y, -1.0, 1.0);
    return mix(vec3(0.08, 0.07, 0.06), vec3(0.15, 0.17, 0.20), tt);
}

void main() {
    vec3 n = normalize(vNormal);
    float shadow = shadowFactor(vWorldPos, n);
    vec3 albedo = uBaseColor * vColor;
    if (uHasAlbedoTexture != 0) {
        vec3 texel = texture(uAlbedoTexture, vUv * uUvScale).rgb;
        if (uShadingMode == 1 && uTextureSrgb != 0) texel = srgbToLinear(texel);
        albedo *= texel;
    }
    vec3 lit;
    if (uShadingMode == 1) {
        vec3 v = normalize(uCameraPos - vWorldPos);
        vec3 f0 = mix(vec3(0.04), albedo, uMetallic);
        vec3 hemi = hemisphereAmbient(n);
        lit = albedo * hemi * (1.0 - uMetallic) + f0 * hemi * 1.1;
        lit += pbrDirect(albedo, n, v, uLightDir,
                         uLightColor * (uLightIntensity * shadow));
        for (int i = 0; i < 4; ++i) {
            if (i >= uPointCount) break;
            vec3 toLight = uPointPos[i] - vWorldPos;
            float dist = length(toLight);
            if (dist > uPointRange[i] || dist <= 0.0) continue;
            float atten = 1.0 - dist / uPointRange[i];
            lit += pbrDirect(albedo, n, v, toLight / dist,
                             uPointColor[i] * (uPointIntensity[i] * atten * atten));
        }
    } else {
        float diffuse = max(dot(n, uLightDir), 0.0) * uLightIntensity * shadow;
        lit = albedo * uLightColor * (0.25 + diffuse);
        for (int i = 0; i < 4; ++i) {
            if (i >= uPointCount) break;
            vec3 toLight = uPointPos[i] - vWorldPos;
            float dist = length(toLight);
            if (dist > uPointRange[i] || dist <= 0.0) continue;
            float atten = 1.0 - dist / uPointRange[i];
            float d = max(dot(n, toLight / dist), 0.0) *
                      uPointIntensity[i] * atten * atten;
            lit += albedo * uPointColor[i] * d;
        }
    }
    // Emissive adds in linear space before tone mapping / clamping
    // (deferred to the post composite when post is on, so bright
    // emissive can bloom). Default black = unchanged.
    lit += uEmissive * uEmissiveIntensity;
    if (uDeferToneMap == 0) {
        lit = (uShadingMode == 1) ? aces(lit) : clamp(lit, 0.0, 1.0);
    }
    fragColor = vec4(lit, 1.0);
}
)GLSL";

// ---- Post-processing shaders (mirror applyPostProcessing in Renderer.cpp) -
// Fullscreen triangle; vUv (0,0) is the bottom-left texel of the HDR
// target, matching FBO texture storage, so the composite preserves the
// scene orientation in the destination framebuffer.
const char* kPostVertex = R"GLSL(
#version 330 core
out vec2 vUv;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vec2 ndc = p * 2.0 - 1.0;
    vUv = ndc * 0.5 + 0.5;
    gl_Position = vec4(ndc, 0.0, 1.0);
}
)GLSL";

// Bloom bright pass: soft-knee threshold, same curve as the CPU version.
const char* kPostBrightFragment = R"GLSL(
#version 330 core
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D uScene;
uniform float uThreshold;
void main() {
    vec3 c = texture(uScene, vUv).rgb;
    float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float knee = max(uThreshold * 0.5, 0.0001);
    float soft = clamp(lum - uThreshold + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee);
    float contrib = max(soft, lum - uThreshold) / max(lum, 0.00001);
    fragColor = vec4(c * contrib, 1.0);
}
)GLSL";

// One separable 9-tap Gaussian blur pass; uDirection is the texel step
// along the blur axis. Ping-ponged 4 rounds (H+V) at half resolution.
const char* kPostBlurFragment = R"GLSL(
#version 330 core
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D uSource;
uniform vec2 uDirection;
void main() {
    float w0 = 0.227027;
    float w1 = 0.1945946;
    float w2 = 0.1216216;
    float w3 = 0.054054;
    float w4 = 0.016216;
    vec3 sum = texture(uSource, vUv).rgb * w0;
    sum += texture(uSource, vUv + uDirection).rgb * w1;
    sum += texture(uSource, vUv - uDirection).rgb * w1;
    sum += texture(uSource, vUv + uDirection * 2.0).rgb * w2;
    sum += texture(uSource, vUv - uDirection * 2.0).rgb * w2;
    sum += texture(uSource, vUv + uDirection * 3.0).rgb * w3;
    sum += texture(uSource, vUv - uDirection * 3.0).rgb * w3;
    sum += texture(uSource, vUv + uDirection * 4.0).rgb * w4;
    sum += texture(uSource, vUv - uDirection * 4.0).rgb * w4;
    fragColor = vec4(sum, 1.0);
}
)GLSL";

// Composite: bloom add (linear) -> ACES if PBR -> saturation/contrast
// grading -> vignette -> clamp -> optional FXAA. FXAA re-evaluates the
// composite at the 4 neighbor texels, mirroring the CPU edge blend.
const char* kPostCompositeFragment = R"GLSL(
#version 330 core
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform int uBloomEnabled;
uniform float uBloomIntensity;
uniform int uToneMap; // 1 = PBR (ACES), 0 = Lambert (clamp in grading)
uniform float uExposure;
uniform float uSaturation;
uniform float uContrast;
uniform float uVignette;
uniform int uFxaa;
uniform vec2 uTexelSize;
vec3 aces(vec3 c) {
    c = max(c * uExposure, vec3(0.0));
    vec3 mapped = clamp((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14),
                        0.0, 1.0);
    return pow(mapped, vec3(1.0 / 2.2));
}
float luminance(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
vec3 compositeAt(vec2 uv) {
    uv = clamp(uv, vec2(0.0), vec2(1.0));
    vec3 c = texture(uScene, uv).rgb;
    if (uBloomEnabled != 0) c += texture(uBloom, uv).rgb * uBloomIntensity;
    if (uToneMap != 0) c = aces(c);
    float lum = luminance(c);
    c = mix(vec3(lum), c, uSaturation);
    c = (c - 0.5) * uContrast + 0.5;
    if (uVignette > 0.0) {
        vec2 ndc = uv * 2.0 - 1.0;
        float r2 = dot(ndc, ndc) * 0.5; // 0 center, 1 corners
        float t = clamp((r2 - 0.25) / 0.75, 0.0, 1.0);
        float falloff = t * t * (3.0 - 2.0 * t);
        c *= 1.0 - uVignette * falloff;
    }
    return clamp(c, 0.0, 1.0);
}
void main() {
    vec3 center = compositeAt(vUv);
    if (uFxaa != 0) {
        vec3 n = compositeAt(vUv + vec2(0.0, uTexelSize.y));
        vec3 s = compositeAt(vUv - vec2(0.0, uTexelSize.y));
        vec3 e = compositeAt(vUv + vec2(uTexelSize.x, 0.0));
        vec3 w = compositeAt(vUv - vec2(uTexelSize.x, 0.0));
        float lC = luminance(center);
        float lN = luminance(n);
        float lS = luminance(s);
        float lE = luminance(e);
        float lW = luminance(w);
        float range = max(max(max(lC, lN), max(lS, lE)), lW) -
                      min(min(min(lC, lN), min(lS, lE)), lW);
        if (range > 0.08) {
            vec3 across = abs(lN - lS) > abs(lE - lW) ? (n + s) * 0.5
                                                       : (e + w) * 0.5;
            float amount = min(0.5, (range - 0.08) * 1.5);
            center = mix(center, across, amount);
        }
    }
    fragColor = vec4(center, 1.0);
}
)GLSL";

GLuint compileShader(GlApi& gl, GLenum type, const char* source, std::string& error) {
#if TRIFORGE_GLES
    std::string esSource(source);
    const auto version=esSource.find("#version 330 core");
    if(version==std::string::npos){error="Missing shader version";return 0;}
    // Some mobile drivers (including SwiftShader/ANGLE) require the version
    // directive at byte zero, unlike Mesa which accepted the raw-string newline.
    if(esSource.find_first_not_of(" \t\r\n")!=version){error="Unexpected shader prefix";return 0;}
    esSource.erase(0,version);
    esSource.replace(0,std::strlen("#version 330 core"),
        "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;");
    source=esSource.c_str();
#endif
    GLuint shader = gl.glCreateShader(type);
    gl.glShaderSource(shader, 1, &source, nullptr);
    gl.glCompileShader(shader);
    GLint ok = 0;
    gl.glGetShaderiv(shader, kGlCompileStatus, &ok);
    if (!ok) {
        GLint len = 0;
        gl.glGetShaderiv(shader, kGlInfoLogLength, &len);
        std::string log(static_cast<std::size_t>(len > 1 ? len : 1), '\0');
        gl.glGetShaderInfoLog(shader, len, nullptr, log.data());
        error = "GLSL shader compile failed: " + log;
        gl.glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint linkProgram(GlApi& gl, const char* vs, const char* fs, std::string& error) {
    GLuint v = compileShader(gl, kGlVertexShader, vs, error);
    if (!v) return 0;
    GLuint f = compileShader(gl, kGlFragmentShader, fs, error);
    if (!f) { gl.glDeleteShader(v); return 0; }
    GLuint program = gl.glCreateProgram();
    gl.glAttachShader(program, v);
    gl.glAttachShader(program, f);
    gl.glLinkProgram(program);
    gl.glDeleteShader(v);
    gl.glDeleteShader(f);
    GLint ok = 0;
    gl.glGetProgramiv(program, kGlLinkStatus, &ok);
    if (!ok) {
        GLint len = 0;
        gl.glGetProgramiv(program, kGlInfoLogLength, &len);
        std::string log(static_cast<std::size_t>(len > 1 ? len : 1), '\0');
        gl.glGetProgramInfoLog(program, len, nullptr, log.data());
        error = "GLSL program link failed: " + log;
        gl.glDeleteProgram(program);
        return 0;
    }
    return program;
}

std::string glString(GlApi& gl, GLenum name) {
    const unsigned char* s = gl.glGetString(name);
    return s ? reinterpret_cast<const char*>(s) : std::string();
}

void toColumnMajor(const Mat4& m, float out[16]) {
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row) out[col * 4 + row] = m.at(row, col);
}

double elapsedMs(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(
               std::chrono::steady_clock::now() - start).count();
}

} // namespace

struct GlRenderer::Impl {
    GlApi gl;
#if TRIFORGE_GLX
    Display* display = nullptr;
    GLXDrawable drawable = 0;
    GLXFBConfig config = nullptr;
    GLXContext context = nullptr;
#elif TRIFORGE_WGL
    HWND drawable=nullptr;
    HDC dc=nullptr;
    HGLRC context=nullptr;
#else
    EglDisplay display=nullptr;
    EglSurface surface=nullptr;
    EglContext context=nullptr;
    EglConfig config=nullptr;
    bool initialized=false;
#endif
    bool glReady=false;
    bool makeCurrent() {
#if TRIFORGE_GLX
        return gl.glXMakeCurrent(display,drawable,context)!=0;
#elif TRIFORGE_WGL
        return dc&&context&&wglMakeCurrent(dc,context)!=FALSE;
#else
        return gl.eglMakeCurrent(display,surface,surface,context)!=0;
#endif
    }
    void swapBuffers() {
#if TRIFORGE_GLX
        gl.glXSwapBuffers(display,drawable);
#elif TRIFORGE_WGL
        SwapBuffers(dc);
#endif
    }
    GLuint skyProgram = 0;
    GLuint meshProgram = 0;
    GLuint depthProgram = 0;
    GLuint particleProgram = 0;
    GLuint particleVao = 0;
    GLuint particleVbo = 0;
    // Instanced main-pass draws: dynamic per-instance attribute buffer
    // (model matrix 16 floats + normal matrix 9 floats per instance).
    GLuint instanceVbo = 0;
    // presentImage blit resources (lazily created, cached).
    GLuint imageProgram = 0;
    GLuint imageVao = 0;
    GLuint imageTex = 0;
    int imageTexWidth = 0;
    int imageTexHeight = 0;
    // Shadow map resources (cached, resized on demand).
    GLuint shadowFbo = 0;
    GLuint shadowTex = 0;
    int shadowSize = 0;
    // Editor FBO render target (cached, resized on demand).
    GLuint fbo = 0;
    GLuint fboTex = 0;
    GLuint fboDepth = 0;
    int fboWidth = 0;
    int fboHeight = 0;
    // CPU RGBA upload texture (cached, resized on demand).
    GLuint uploadTex = 0;
    int uploadWidth = 0;
    int uploadHeight = 0;
    // Scratch FBO for texture readback.
    GLuint readFbo = 0;
    // Post-processing resources (lazily created on first post frame,
    // cached, reallocated on size change; see ensurePost).
    GLuint postBrightProgram = 0;
    GLuint postBlurProgram = 0;
    GLuint postCompositeProgram = 0;
    GLuint postVao = 0;
    // Linear HDR scene target: RGBA16F when the driver allows it,
    // RGBA8 fallback (hdrIsFloat records which one is actually live).
    GLuint hdrFbo = 0;
    GLuint hdrTex = 0;
    GLuint hdrDepth = 0;
    int hdrWidth = 0;
    int hdrHeight = 0;
    bool hdrIsFloat = false;
    int hdrFailWidth = 0; // size at which both formats failed (no retry)
    int hdrFailHeight = 0;
    // Half-resolution bloom ping-pong pair, same format as the HDR target.
    GLuint bloomFbo[2] = {0, 0};
    GLuint bloomTex[2] = {0, 0};
    int bloomWidth = 0;
    int bloomHeight = 0;
    bool bloomIsFloat = false;
    int bloomFailWidth = 0;
    int bloomFailHeight = 0;
    bool bloomFailFloat = false;
    std::string vendor, renderer, version, glslVersion;
    // GPU mesh/texture caches keyed by uid, validated by version+size.
    struct CachedMesh {
        GLuint vao = 0, vbo = 0, ebo = 0;
        std::uint64_t version = 0;
        std::size_t vertexCount = 0, indexCount = 0;
    };
    struct CachedTexture {
        GLuint tex = 0;
        std::uint64_t version = 0;
        int width = 0, height = 0, mipCount = 0;
    };
    std::unordered_map<std::uint64_t, CachedMesh> meshCache;
    std::unordered_map<std::uint64_t, CachedTexture> textureCache;
    GlCacheStats cacheStats;
    // Local mesh bounds for frustum culling, keyed by uid and validated
    // by version+vertex count like the GPU mesh cache.
    struct CachedBounds {
        Aabb bounds;
        std::uint64_t version = 0;
        std::size_t vertexCount = 0;
    };
    std::unordered_map<std::uint64_t, CachedBounds> boundsCache;
    const Aabb& meshBounds(const Mesh& mesh);
    // Bind cached VAO for mesh (uploading on miss/invalidation).
    // Returns index count to draw.
    GLsizei bindMesh(const Mesh& mesh);
    // Bind albedo texture to unit 1; false when texture invalid.
    bool bindAlbedoTexture(const Texture& texture);
    void destroyCaches();
    static Impl* ensure(std::unique_ptr<Impl>& slot, IWindow& window,
                        std::string& error, GlRenderResult* result);
    bool ensureShadow(int size, std::string& error);
    // Prepare post resources for a width x height frame. On success the
    // scene should render into hdrFbo with tone mapping deferred;
    // hdrFloat reports RGBA16F (true) vs RGBA8 fallback (false), and
    // bloomOk whether the half-res bloom pair is usable (only checked
    // when wantBloom). Returns false when post cannot run at all
    // (program compile failure or no usable scene target); the caller
    // then falls back to a direct non-post draw.
    bool ensurePost(int width, int height, bool wantBloom, std::string& error,
                    bool& hdrFloat, bool& bloomOk);
    bool draw(const Scene& scene, Entity cameraEntity, int width, int height,
              const RenderSettings& settings, GLuint targetFbo,
              RenderStats& stats, std::string& error);
    ~Impl() {
        if (glReady && context && makeCurrent()) {
            auto delTex = [&](GLuint t) { if (t) gl.glDeleteTextures(1, &t); };
            auto delFbo = [&](GLuint f) { if (f) gl.glDeleteFramebuffers(1, &f); };
            delTex(shadowTex); delTex(fboTex); delTex(uploadTex);
            delTex(imageTex); delTex(hdrTex);
            delTex(bloomTex[0]); delTex(bloomTex[1]);
            delFbo(shadowFbo); delFbo(fbo); delFbo(readFbo);
            delFbo(hdrFbo); delFbo(bloomFbo[0]); delFbo(bloomFbo[1]);
            if (fboDepth) gl.glDeleteRenderbuffers(1, &fboDepth);
            if (hdrDepth) gl.glDeleteRenderbuffers(1, &hdrDepth);
            destroyCaches();
            if (meshProgram) gl.glDeleteProgram(meshProgram);
            if (skyProgram) gl.glDeleteProgram(skyProgram);
            if (depthProgram) gl.glDeleteProgram(depthProgram);
            if (particleProgram) gl.glDeleteProgram(particleProgram);
            if (imageProgram) gl.glDeleteProgram(imageProgram);
            if (postBrightProgram) gl.glDeleteProgram(postBrightProgram);
            if (postBlurProgram) gl.glDeleteProgram(postBlurProgram);
            if (postCompositeProgram) gl.glDeleteProgram(postCompositeProgram);
            if (postVao) gl.glDeleteVertexArrays(1, &postVao);
            if (particleVbo) gl.glDeleteBuffers(1, &particleVbo);
            if (particleVao) gl.glDeleteVertexArrays(1, &particleVao);
            if (instanceVbo) gl.glDeleteBuffers(1, &instanceVbo);
            if (imageVao) gl.glDeleteVertexArrays(1, &imageVao);
        }
#if TRIFORGE_GLX
        if(display&&context){gl.glXMakeCurrent(display,0,nullptr);gl.glXDestroyContext(display,context);}
#elif TRIFORGE_WGL
        if(context){if(wglGetCurrentContext()==context)wglMakeCurrent(nullptr,nullptr);wglDeleteContext(context);}
        if(dc&&drawable)ReleaseDC(drawable,dc);
#else
        if(display&&initialized) {
            gl.eglMakeCurrent(display,nullptr,nullptr,nullptr);
            if(context)gl.eglDestroyContext(display,context);
            if(surface)gl.eglDestroySurface(display,surface);
            // The default EGLDisplay is process-wide and may be shared
            // with other editor instances or Android Java UI. Dispose our
            // context/surface, not the global display.
        }
#endif
    }
};
GlRenderer::GlRenderer() = default;
GlRenderer::~GlRenderer() = default;



// Ensure a current GL context for `window`, creating/caching as needed.
// Fills identity strings into `result` when non-null.
GlRenderer::Impl* GlRenderer::Impl::ensure(std::unique_ptr<Impl>& implSlot,
                                           IWindow& window, std::string& error,
                                           GlRenderResult* result) {
#if TRIFORGE_GLX
    Display* display = static_cast<Display*>(window.nativeDisplay());
    auto drawable = static_cast<GLXDrawable>(
        reinterpret_cast<std::uintptr_t>(window.nativeHandle()));
    GLXFBConfig config = window.nativeGraphicsConfig();
    if (window.backend() != WindowBackend::X11 || !display || !drawable) {
        error = "OpenGL renderer needs a native X11 window "
                "(headless/other backends have no GLX drawable)";
        return nullptr;
    }
    if (!config) {
        error = "X11 window has no GLX FBConfig (libGL was missing when "
                "the window was created)";
        return nullptr;
    }
    if (implSlot && (implSlot->display != display ||
                     implSlot->drawable != drawable || implSlot->config != config))
        implSlot.reset();
    if (!implSlot) {
        auto impl = std::make_unique<Impl>();
        impl->display = display;
        impl->drawable = drawable;
        impl->config = config;
        if (!impl->gl.load(error)) return nullptr;
        GlApi& gl = impl->gl;
        GLXContext context = nullptr;
        if (gl.glXCreateContextAttribsARB) {
            const int attribs[] = {kGlxContextMajorVersionArb, 3,
                                   kGlxContextMinorVersionArb, 3,
                                   kGlxContextProfileMaskArb,
                                   kGlxContextCoreProfileBitArb, 0};
            context = gl.glXCreateContextAttribsARB(display, config, nullptr, 1,
                                                    attribs);
        }
        if (!context)
            context = gl.glXCreateNewContext(display, config, kGlxRgbaType, nullptr, 1);
        if (!context) {
            error = "glXCreateContext failed (no usable GL context on this display)";
            return nullptr;
        }
        impl->context = context;
        if (!gl.glXMakeCurrent(display, drawable, context)) {
            error = "glXMakeCurrent failed";
            return nullptr;
        }
#elif TRIFORGE_WGL
    auto drawable = static_cast<HWND>(window.nativeHandle());
    if (window.backend() != WindowBackend::Win32 || !drawable || !IsWindow(drawable)) {
        error = "WGL renderer needs a real Win32 window";
        return nullptr;
    }
    if (implSlot && implSlot->drawable != drawable) implSlot.reset();
    if (!implSlot) {
        auto impl = std::make_unique<Impl>();
        impl->drawable = drawable;
        impl->dc = GetDC(drawable);
        if (!impl->dc) { error = "WGL could not obtain a window DC"; return nullptr; }
        PIXELFORMATDESCRIPTOR request{};
        request.nSize = sizeof(request);
        request.nVersion = 1;
        request.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        request.iPixelType = PFD_TYPE_RGBA;
        request.cColorBits = 32;
        request.cAlphaBits = 8;
        request.cDepthBits = 24;
        request.cStencilBits = 8;
        request.iLayerType = PFD_MAIN_PLANE;
        int format = GetPixelFormat(impl->dc);
        if (!format) {
            format = ChoosePixelFormat(impl->dc, &request);
            if (!format || !SetPixelFormat(impl->dc, format, &request)) {
                error = "WGL no compatible double-buffered pixel format"; return nullptr;
            }
        }
        PIXELFORMATDESCRIPTOR actual{};
        if (!DescribePixelFormat(impl->dc, format, sizeof(actual), &actual) ||
            (actual.dwFlags & request.dwFlags) != request.dwFlags || actual.iPixelType != PFD_TYPE_RGBA) {
            error = "Win32 window pixel format does not support OpenGL"; return nullptr;
        }
        // Bootstrap legacy WGL, then prefer a core 3.3 context. Drivers
        // without modern GLSL/entry points will fail honestly at load/compile.
        impl->context = wglCreateContext(impl->dc);
        if (!impl->context || !impl->makeCurrent()) {
            error = "Could not create or activate WGL context"; return nullptr;
        }
        using CreateContextAttribs = HGLRC (WINAPI*)(HDC, HGLRC, const int*);
        const auto entry = wglGetProcAddress("wglCreateContextAttribsARB");
        const auto entryValue = reinterpret_cast<std::uintptr_t>(entry);
        if (entry && entryValue > 3 && entryValue != static_cast<std::uintptr_t>(-1)) {
            const auto create = reinterpret_cast<CreateContextAttribs>(entry);
            const int attributes[] = {0x2091, 3, 0x2092, 3, 0x9126, 1, 0};
            if (auto modern = create(impl->dc, nullptr, attributes)) {
                if (wglMakeCurrent(impl->dc, modern)) {
                    wglDeleteContext(impl->context);
                    impl->context = modern;
                } else {
                    wglDeleteContext(modern);
                    if (!impl->makeCurrent()) { error = "WGL context activation failed"; return nullptr; }
                }
            }
        }
        GlApi& gl = impl->gl;
        if (!gl.load(error)) return nullptr;
#else
    if(window.backend()!=WindowBackend::Headless){
        error="EGL preview uses an offscreen headless window, not a native presenter";return nullptr;
    }
    if(!implSlot) {
        auto impl=std::make_unique<Impl>();
        if(!impl->gl.load(error))return nullptr;
        GlApi& gl=impl->gl;
        impl->display=gl.eglGetDisplay(nullptr);
        EglInt major=0,minor=0;
        auto fail=[&](const char* what){
            char details[96];std::snprintf(details,sizeof(details),"%s (EGL 0x%04x)",what,
                                          static_cast<unsigned>(gl.eglGetError()));error=details;
        };
        if(!impl->display||!gl.eglInitialize(impl->display,&major,&minor)){fail("EGL initialization failed");return nullptr;}
        impl->initialized=true;
        if(!gl.eglBindAPI(kEglOpenGlesApi)){fail("EGL ES API unavailable");return nullptr;}
        const EglInt attribs[]={kEglSurfaceType,kEglPbufferBit,kEglRenderableType,kEglEs3Bit,
            kEglRedSize,8,kEglGreenSize,8,kEglBlueSize,8,kEglAlphaSize,8,kEglNone};
        EglInt count=0;
        if(!gl.eglChooseConfig(impl->display,attribs,&impl->config,1,&count)||count<1){
            fail("No EGL ES3 pbuffer configuration");return nullptr;
        }
        const EglInt surfaceAttrs[]={kEglWidth,1,kEglHeight,1,kEglNone};
        impl->surface=gl.eglCreatePbufferSurface(impl->display,impl->config,surfaceAttrs);
        if(!impl->surface){fail("EGL pbuffer creation failed");return nullptr;}
        const EglInt contextAttrs[]={kEglContextClientVersion,3,kEglNone};
        impl->context=gl.eglCreateContext(impl->display,impl->config,nullptr,contextAttrs);
        if(!impl->context||!impl->makeCurrent()){fail("EGL ES3 context creation/current failed");return nullptr;}
#endif
        impl->glReady=true;
        impl->vendor = glString(gl, kGlVendor);
        impl->renderer = glString(gl, kGlRendererStr);
        impl->version = glString(gl, kGlVersion);
        impl->glslVersion = glString(gl, kGlShadingLanguageVersion);
        impl->skyProgram = linkProgram(gl, kSkyVertex, kSkyFragment, error);
        if (!impl->skyProgram) return nullptr;
        impl->meshProgram = linkProgram(gl, kMeshVertex, kMeshFragment, error);
        if (!impl->meshProgram) return nullptr;
        impl->depthProgram = linkProgram(gl, kDepthVertex, kDepthFragment, error);
        if (!impl->depthProgram) return nullptr;
        impl->particleProgram =
            linkProgram(gl, kParticleVertex, kParticleFragment, error);
        if (!impl->particleProgram) return nullptr;
        implSlot = std::move(impl);
    } else if (!implSlot->makeCurrent()) {
        error = "GL make-current failed (cached context)";
        implSlot.reset();
        return nullptr;
    }
    if (result) {
        result->vendor = implSlot->vendor;
        result->renderer = implSlot->renderer;
        result->version = implSlot->version;
        result->glslVersion = implSlot->glslVersion;
    }
    return implSlot.get();
}

// Bind the cached VAO for `mesh`, uploading on first use or when its
// version/size changed (Scene::meshMutable/touchMesh bump the version).
GLsizei GlRenderer::Impl::bindMesh(const Mesh& mesh) {
    GlApi& gl = this->gl;
    auto it = meshCache.find(mesh.uid);
    if (it != meshCache.end() && it->second.version == mesh.version &&
        it->second.vertexCount == mesh.vertices.size() &&
        it->second.indexCount == mesh.indices.size()) {
        ++cacheStats.meshHits;
        gl.glBindVertexArray(it->second.vao);
        return static_cast<GLsizei>(mesh.indices.size());
    }
    if (it != meshCache.end()) { // stale entry: invalidate
        gl.glDeleteBuffers(1, &it->second.ebo);
        gl.glDeleteBuffers(1, &it->second.vbo);
        gl.glDeleteVertexArrays(1, &it->second.vao);
        meshCache.erase(it);
    }
    std::vector<float> interleaved;
    interleaved.reserve(mesh.vertices.size() * 11);
    for (const Vertex& v : mesh.vertices) {
        interleaved.insert(interleaved.end(),
                           {v.position.x, v.position.y, v.position.z,
                            v.normal.x, v.normal.y, v.normal.z, v.uv.x, v.uv.y,
                            v.color.x, v.color.y, v.color.z});
    }
    CachedMesh entry;
    entry.version = mesh.version;
    entry.vertexCount = mesh.vertices.size();
    entry.indexCount = mesh.indices.size();
    gl.glGenVertexArrays(1, &entry.vao);
    gl.glBindVertexArray(entry.vao);
    gl.glGenBuffers(1, &entry.vbo);
    gl.glBindBuffer(kGlArrayBuffer, entry.vbo);
    gl.glBufferData(kGlArrayBuffer,
                    static_cast<std::ptrdiff_t>(interleaved.size() * sizeof(float)),
                    interleaved.data(), kGlStaticDraw);
    gl.glGenBuffers(1, &entry.ebo);
    gl.glBindBuffer(kGlElementArrayBuffer, entry.ebo);
    gl.glBufferData(kGlElementArrayBuffer,
                    static_cast<std::ptrdiff_t>(mesh.indices.size() *
                                                sizeof(std::uint32_t)),
                    mesh.indices.data(), kGlStaticDraw);
    const GLsizei stride = 11 * static_cast<GLsizei>(sizeof(float));
    gl.glVertexAttribPointer(0, 3, kGlFloat, kGlFalse, stride, nullptr);
    gl.glEnableVertexAttribArray(0);
    gl.glVertexAttribPointer(1, 3, kGlFloat, kGlFalse, stride,
                             reinterpret_cast<const void*>(3 * sizeof(float)));
    gl.glEnableVertexAttribArray(1);
    gl.glVertexAttribPointer(2, 2, kGlFloat, kGlFalse, stride,
                             reinterpret_cast<const void*>(6 * sizeof(float)));
    gl.glEnableVertexAttribArray(2);
    gl.glVertexAttribPointer(3, 3, kGlFloat, kGlFalse, stride,
                             reinterpret_cast<const void*>(8 * sizeof(float)));
    gl.glEnableVertexAttribArray(3);
    meshCache.emplace(mesh.uid, entry);
    ++cacheStats.meshUploads;
    cacheStats.meshesCached = meshCache.size();
    return static_cast<GLsizei>(mesh.indices.size());
}

// Upload (once per uid+version) and bind an albedo texture to unit 1.
// Rows upload top-first so sampling v=0 reads the image top row,
// matching the software renderer and glTF TEXCOORD_0.
bool GlRenderer::Impl::bindAlbedoTexture(const Texture& texture) {
    if (!texture.valid()) return false;
    GlApi& gl = this->gl;
    gl.glActiveTexture(kGlTexture1);
    auto it = textureCache.find(texture.uid);
    if (it != textureCache.end() && it->second.version == texture.version &&
        it->second.width == texture.width() &&
        it->second.height == texture.height() &&
        it->second.mipCount == texture.mipCount()) {
        ++cacheStats.textureHits;
        gl.glBindTexture(kGlTexture2D, it->second.tex);
        return true;
    }
    if (it != textureCache.end()) {
        gl.glDeleteTextures(1, &it->second.tex);
        textureCache.erase(it);
    }
    CachedTexture entry;
    entry.version = texture.version;
    entry.width = texture.width();
    entry.height = texture.height();
    entry.mipCount = texture.mipCount();
    gl.glGenTextures(1, &entry.tex);
    gl.glBindTexture(kGlTexture2D, entry.tex);
    gl.glPixelStorei(kGlUnpackAlignment, 1);
    for (int level = 0; level < texture.mipCount(); ++level) {
        const TextureImage& img = texture.mips[static_cast<std::size_t>(level)];
        gl.glTexImage2D(kGlTexture2D, level, static_cast<GLint>(kGlRgba8),
                        img.width, img.height, 0, kGlRgba, kGlUnsignedByte,
                        img.rgba.data());
    }
    gl.glTexParameteri(kGlTexture2D, kGlTextureMinFilter, kGlLinearMipmapLinear);
    gl.glTexParameteri(kGlTexture2D, kGlTextureMagFilter, kGlLinear);
    gl.glTexParameteri(kGlTexture2D, kGlTextureWrapS, kGlRepeat);
    gl.glTexParameteri(kGlTexture2D, kGlTextureWrapT, kGlRepeat);
    gl.glTexParameteri(kGlTexture2D, kGlTextureMaxLevel, texture.mipCount() - 1);
    // Anisotropic filtering when the driver exposes it (grazing-angle
    // ground textures); silently skipped otherwise.
    bool hasAniso = false;
    GLint numExtensions = 0;
    gl.glGetIntegerv(kGlNumExtensions, &numExtensions);
    for (GLint i = 0; i < numExtensions && !hasAniso; ++i) {
        const unsigned char* name = gl.glGetStringi(0x1F03, static_cast<GLuint>(i));
        hasAniso = name && std::string(reinterpret_cast<const char*>(name)) ==
                               "GL_EXT_texture_filter_anisotropic";
    }
    if (hasAniso) {
        GLfloat maxAniso = 1.0f;
        gl.glGetFloatv(kGlMaxAnisotropyExt, &maxAniso);
        gl.glTexParameterf(kGlTexture2D, kGlTextureMaxAnisotropyExt,
                           std::min(8.0f, maxAniso));
    }
    textureCache.emplace(texture.uid, entry);
    ++cacheStats.textureUploads;
    cacheStats.texturesCached = textureCache.size();
    return true;
}

void GlRenderer::Impl::destroyCaches() {
    for (auto& [uid, entry] : meshCache) {
        gl.glDeleteBuffers(1, &entry.ebo);
        gl.glDeleteBuffers(1, &entry.vbo);
        gl.glDeleteVertexArrays(1, &entry.vao);
    }
    meshCache.clear();
    for (auto& [uid, entry] : textureCache) gl.glDeleteTextures(1, &entry.tex);
    textureCache.clear();
    boundsCache.clear();
    cacheStats.meshesCached = 0;
    cacheStats.texturesCached = 0;
}

const Aabb& GlRenderer::Impl::meshBounds(const Mesh& mesh) {
    auto it = boundsCache.find(mesh.uid);
    if (it != boundsCache.end() && it->second.version == mesh.version &&
        it->second.vertexCount == mesh.vertices.size())
        return it->second.bounds;
    CachedBounds entry;
    entry.bounds = meshLocalBounds(mesh);
    entry.version = mesh.version;
    entry.vertexCount = mesh.vertices.size();
    return boundsCache.insert_or_assign(mesh.uid, entry).first->second.bounds;
}

bool GlRenderer::Impl::ensureShadow(int size, std::string& error) {
    GlApi& gl = this->gl;
    if (this->shadowFbo && this->shadowSize == size) return true;
    if (this->shadowTex) gl.glDeleteTextures(1, &this->shadowTex);
    if (this->shadowFbo) gl.glDeleteFramebuffers(1, &this->shadowFbo);
    this->shadowTex = 0;
    this->shadowFbo = 0;
    gl.glGenTextures(1, &this->shadowTex);
    gl.glBindTexture(kGlTexture2D, this->shadowTex);
    gl.glTexImage2D(kGlTexture2D, 0, static_cast<GLint>(kGlDepthComponent24),
                    size, size, 0, kGlDepthComponent,
#if TRIFORGE_GLES
                    kGlUnsignedInt,
#else
                    kGlFloat,
#endif
                    nullptr);
    gl.glTexParameteri(kGlTexture2D, kGlTextureMinFilter, kGlNearest);
    gl.glTexParameteri(kGlTexture2D, kGlTextureMagFilter, kGlNearest);
    gl.glTexParameteri(kGlTexture2D, kGlTextureWrapS, kGlClampToEdge);
    gl.glTexParameteri(kGlTexture2D, kGlTextureWrapT, kGlClampToEdge);
    gl.glGenFramebuffers(1, &this->shadowFbo);
    gl.glBindFramebuffer(kGlFramebuffer, this->shadowFbo);
    gl.glFramebufferTexture2D(kGlFramebuffer, kGlDepthAttachment, kGlTexture2D,
                              this->shadowTex, 0);
#if TRIFORGE_DESKTOP_GL
    gl.glDrawBuffer(kGlNone);
#else
    const GLenum none=kGlNone;gl.glDrawBuffers(1,&none);
#endif
    gl.glReadBuffer(kGlNone);
    bool complete =
        gl.glCheckFramebufferStatus(kGlFramebuffer) == kGlFramebufferComplete;
    gl.glBindFramebuffer(kGlFramebuffer, 0);
    if (!complete) {
        error = "shadow framebuffer incomplete on this GL implementation";
        return false;
    }
    this->shadowSize = size;
    return true;
}

bool GlRenderer::Impl::ensurePost(int width, int height, bool wantBloom,
                                  std::string& error, bool& hdrFloat,
                                  bool& bloomOk) {
    GlApi& gl = this->gl;
    hdrFloat = false;
    bloomOk = false;
    if (!postBrightProgram) {
        postBrightProgram = linkProgram(gl, kPostVertex, kPostBrightFragment,
                                        error);
        if (!postBrightProgram) return false;
    }
    if (!postBlurProgram) {
        postBlurProgram = linkProgram(gl, kPostVertex, kPostBlurFragment, error);
        if (!postBlurProgram) return false;
    }
    if (!postCompositeProgram) {
        postCompositeProgram =
            linkProgram(gl, kPostVertex, kPostCompositeFragment, error);
        if (!postCompositeProgram) return false;
    }
    if (!postVao) gl.glGenVertexArrays(1, &postVao);

    auto drainErrors = [&]() {
        // A rejected internal format leaves a pending GL error; clear it
        // so the caller's post-draw error check only sees real failures.
        while (gl.glGetError() != 0) {
        }
    };
    auto makeColorTexture = [&](int w, int h, bool asFloat) {
        GLuint tex = 0;
        gl.glGenTextures(1, &tex);
        gl.glActiveTexture(kGlTexture0);
        gl.glBindTexture(kGlTexture2D, tex);
        gl.glTexImage2D(kGlTexture2D, 0,
                        static_cast<GLint>(asFloat ? kGlRgba16f : kGlRgba8), w,
                        h, 0, kGlRgba,
                        asFloat ? kGlHalfFloat : kGlUnsignedByte, nullptr);
        gl.glTexParameteri(kGlTexture2D, kGlTextureMinFilter, kGlLinear);
        gl.glTexParameteri(kGlTexture2D, kGlTextureMagFilter, kGlLinear);
        gl.glTexParameteri(kGlTexture2D, kGlTextureWrapS, kGlClampToEdge);
        gl.glTexParameteri(kGlTexture2D, kGlTextureWrapT, kGlClampToEdge);
        return tex;
    };

    // HDR scene target, reallocated on size change. RGBA16F first
    // (linear radiance above 1 survives for bloom); RGBA8 fallback when
    // the float FBO is incomplete on this implementation.
    if (!hdrFbo || hdrWidth != width || hdrHeight != height) {
        if (hdrFailWidth == width && hdrFailHeight == height) {
            error = "post HDR framebuffer incomplete on this GL implementation";
            return false;
        }
        if (hdrTex) gl.glDeleteTextures(1, &hdrTex);
        if (hdrDepth) gl.glDeleteRenderbuffers(1, &hdrDepth);
        if (hdrFbo) gl.glDeleteFramebuffers(1, &hdrFbo);
        hdrTex = hdrDepth = hdrFbo = 0;
        hdrWidth = hdrHeight = 0;
        gl.glGenRenderbuffers(1, &hdrDepth);
        gl.glBindRenderbuffer(kGlRenderbuffer, hdrDepth);
        gl.glRenderbufferStorage(kGlRenderbuffer, kGlDepthComponent24, width,
                                 height);
        gl.glGenFramebuffers(1, &hdrFbo);
        bool complete = false;
        for (int attempt = 0; attempt < 2 && !complete; ++attempt) {
            bool asFloat = attempt == 0;
            hdrTex = makeColorTexture(width, height, asFloat);
            gl.glBindFramebuffer(kGlFramebuffer, hdrFbo);
            gl.glFramebufferTexture2D(kGlFramebuffer, kGlColorAttachment0,
                                      kGlTexture2D, hdrTex, 0);
            gl.glFramebufferRenderbuffer(kGlFramebuffer, kGlDepthAttachment,
                                         kGlRenderbuffer, hdrDepth);
            complete = gl.glCheckFramebufferStatus(kGlFramebuffer) ==
                       kGlFramebufferComplete;
            drainErrors();
            if (complete) {
                hdrIsFloat = asFloat;
            } else {
                gl.glDeleteTextures(1, &hdrTex);
                hdrTex = 0;
            }
        }
        gl.glBindFramebuffer(kGlFramebuffer, 0);
        if (!complete) {
            gl.glDeleteRenderbuffers(1, &hdrDepth);
            gl.glDeleteFramebuffers(1, &hdrFbo);
            hdrDepth = hdrFbo = 0;
            hdrFailWidth = width;
            hdrFailHeight = height;
            error = "post HDR framebuffer incomplete on this GL implementation";
            return false;
        }
        hdrWidth = width;
        hdrHeight = height;
        hdrFailWidth = hdrFailHeight = 0;
    }
    hdrFloat = hdrIsFloat;

    // Half-resolution bloom ping-pong pair in the HDR target's format.
    // Failure here only disables bloom for the frame; the rest of the
    // post chain still runs.
    if (wantBloom) {
        int bw = std::max(1, (width + 1) / 2);
        int bh = std::max(1, (height + 1) / 2);
        bool cached = bloomFbo[0] && bloomFbo[1] && bloomWidth == bw &&
                      bloomHeight == bh && bloomIsFloat == hdrIsFloat;
        if (cached) {
            bloomOk = true;
        } else if (bloomFailWidth == bw && bloomFailHeight == bh &&
                   bloomFailFloat == hdrIsFloat) {
            bloomOk = false;
        } else {
            for (int i = 0; i < 2; ++i) {
                if (bloomTex[i]) gl.glDeleteTextures(1, &bloomTex[i]);
                if (bloomFbo[i]) gl.glDeleteFramebuffers(1, &bloomFbo[i]);
                bloomTex[i] = bloomFbo[i] = 0;
            }
            bloomWidth = bloomHeight = 0;
            bool complete = true;
            for (int i = 0; i < 2 && complete; ++i) {
                bloomTex[i] = makeColorTexture(bw, bh, hdrIsFloat);
                gl.glGenFramebuffers(1, &bloomFbo[i]);
                gl.glBindFramebuffer(kGlFramebuffer, bloomFbo[i]);
                gl.glFramebufferTexture2D(kGlFramebuffer, kGlColorAttachment0,
                                          kGlTexture2D, bloomTex[i], 0);
                complete = gl.glCheckFramebufferStatus(kGlFramebuffer) ==
                           kGlFramebufferComplete;
                drainErrors();
            }
            gl.glBindFramebuffer(kGlFramebuffer, 0);
            if (complete) {
                bloomWidth = bw;
                bloomHeight = bh;
                bloomIsFloat = hdrIsFloat;
                bloomFailWidth = bloomFailHeight = 0;
                bloomOk = true;
            } else {
                for (int i = 0; i < 2; ++i) {
                    if (bloomTex[i]) gl.glDeleteTextures(1, &bloomTex[i]);
                    if (bloomFbo[i]) gl.glDeleteFramebuffers(1, &bloomFbo[i]);
                    bloomTex[i] = bloomFbo[i] = 0;
                }
                bloomFailWidth = bw;
                bloomFailHeight = bh;
                bloomFailFloat = hdrIsFloat;
                bloomOk = false;
            }
        }
    }
    return true;
}

// Draw the whole scene into the currently bound framebuffer `targetFbo`
// (0 = window). Context must be current. Returns false + error on failure.
bool GlRenderer::Impl::draw(const Scene& scene, Entity cameraEntity, int width,
                            int height, const RenderSettings& settings,
                            GLuint targetFbo, RenderStats& stats,
                            std::string& error) {
    GlApi& gl = this->gl;
    const bool pbr = settings.shading == ShadingModel::Pbr;
    const Registry& reg = scene.registry();

    // Post on: scene (sky, meshes, particles) renders into the cached
    // HDR target with tone mapping deferred, then bloom/composite write
    // to targetFbo. If post resources cannot be allocated, fall back to
    // the direct non-post draw (stats keep postApplied/hdrTarget false)
    // rather than failing the frame. All entry points (render,
    // presentFrame, renderToTexture) share this path via targetFbo.
    bool post = false;
    bool bloomOk = false;
    GLuint sceneFbo = targetFbo;
    if (settings.postEnabled() && width > 0 && height > 0) {
        bool hdrFloat = false;
        std::string postError;
        if (ensurePost(width, height, settings.bloom, postError, hdrFloat,
                       bloomOk)) {
            post = true;
            sceneFbo = hdrFbo;
            stats.postApplied = true;
            stats.hdrTarget = hdrFloat;
        }
    }

    DirectionalLight light;
    reg.each<DirectionalLight>([&](Entity, const DirectionalLight& l) { light = l; });
    Vec3 lightDir = (-light.direction).normalized(); // toward the light

    // ---- Directional shadow pass ----
    Mat4 lightViewProj = Mat4::identity();
    float shadowNormalBias = 0.03f;
    float shadowDepthBiasScale = 0.001f;
    bool shadowsOn = false;
    if (settings.shadows) {
        int size = std::max(64, settings.shadowMapSize);
        if (!ensureShadow(size, error)) return false;
        Vec3 center;
        float radius;
        detail::shadowBounds(scene, center, radius);
        lightViewProj = detail::shadowViewProj(center, radius, lightDir);
        shadowNormalBias = detail::shadowNormalBias(radius, size);
        shadowDepthBiasScale = detail::shadowDepthBiasScale(radius, size);
        gl.glBindFramebuffer(kGlFramebuffer, this->shadowFbo);
        gl.glViewport(0, 0, size, size);
        gl.glClear(kGlDepthBufferBit);
        gl.glEnable(kGlDepthTest);
        gl.glDepthFunc(kGlLess);
        gl.glDisable(kGlCullFace); // solid casters, bias handles acne
        gl.glEnable(kGlPolygonOffsetFill);
        gl.glPolygonOffset(1.1f, 4.0f);
        gl.glUseProgram(this->depthProgram);
        GLint mvpLoc = gl.glGetUniformLocation(this->depthProgram, "uMvp");
        reg.each<MeshRenderer>([&](Entity e, const MeshRenderer& mr) {
            const Mesh* mesh = scene.mesh(mr.meshId);
            if (!mesh || mesh->vertices.empty() || mesh->indices.empty()) return;
            float mvpCol[16];
            toColumnMajor(lightViewProj * scene.worldMatrix(e), mvpCol);
            GLsizei indexCount = bindMesh(*mesh);
            gl.glUniformMatrix4fv(mvpLoc, 1, kGlFalse, mvpCol);
            gl.glDrawElements(kGlTriangles, indexCount, kGlUnsignedInt, nullptr);
        });
        gl.glDisable(kGlPolygonOffsetFill);
        gl.glBindFramebuffer(kGlFramebuffer, sceneFbo);
        shadowsOn = true;
        stats.shadowMapRendered = true;
    }

    // ---- Main pass ----
    gl.glBindFramebuffer(kGlFramebuffer, sceneFbo);
    gl.glViewport(0, 0, width, height);
    gl.glClearColor(0.25f, 0.45f, 0.85f, 1.0f);
    gl.glClear(kGlColorBufferBit | kGlDepthBufferBit);

    GLuint skyVao = 0;
    gl.glGenVertexArrays(1, &skyVao);
    gl.glBindVertexArray(skyVao);
    gl.glDisable(kGlDepthTest);
    gl.glUseProgram(this->skyProgram);
    auto skyUniform = [&](const char* name) {
        return gl.glGetUniformLocation(this->skyProgram, name);
    };
    Vec3 skyTop = pbr ? Vec3{0.05f, 0.17f, 0.65f} : Vec3{0.25f, 0.45f, 0.85f};
    Vec3 skyBottom = pbr ? Vec3{0.65f, 0.75f, 0.93f} : Vec3{0.85f, 0.90f, 0.98f};
    gl.glUniform3f(skyUniform("uSkyTop"), skyTop.x, skyTop.y, skyTop.z);
    gl.glUniform3f(skyUniform("uSkyBottom"), skyBottom.x, skyBottom.y, skyBottom.z);
    gl.glUniform1i(skyUniform("uToneMap"), pbr ? 1 : 0);
    gl.glUniform1i(skyUniform("uDeferToneMap"), post ? 1 : 0);
    gl.glUniform1f(skyUniform("uExposure"), settings.exposure);
    gl.glUniform1i(skyUniform("uProceduralSky"), settings.proceduralSky ? 1 : 0);
    {
        const Camera* skyCam = reg.get<Camera>(cameraEntity);
        Camera fallback;
        const Camera& sc = skyCam ? *skyCam : fallback;
        Vec3 eye{0, 2, 6};
        if (reg.get<Transform>(cameraEntity))
            eye = scene.worldMatrix(cameraEntity).transformPoint(Vec3{});
        Vec3 forward = (sc.target - eye).normalized();
        Vec3 right = forward.cross(Vec3{0, 1, 0}).normalized();
        Vec3 up = right.cross(forward);
        gl.glUniform3f(skyUniform("uCamForward"), forward.x, forward.y, forward.z);
        gl.glUniform3f(skyUniform("uCamRight"), right.x, right.y, right.z);
        gl.glUniform3f(skyUniform("uCamUp"), up.x, up.y, up.z);
        gl.glUniform1f(skyUniform("uTanHalfFov"),
                       std::tan(radians(sc.fovYDegrees) * 0.5f));
        gl.glUniform1f(skyUniform("uAspect"),
                       static_cast<float>(width) / static_cast<float>(height));
        gl.glUniform3f(skyUniform("uSunDir"), lightDir.x, lightDir.y, lightDir.z);
        gl.glUniform3f(skyUniform("uSunColor"), light.color.x, light.color.y,
                       light.color.z);
    }
    gl.glDrawArrays(kGlTriangles, 0, 3);
    gl.glDeleteVertexArrays(1, &skyVao);

    const Camera* cam = reg.get<Camera>(cameraEntity);
    Camera fallbackCam;
    const Camera& camera = cam ? *cam : fallbackCam;
    Vec3 eye{0, 2, 6};
    if (reg.get<Transform>(cameraEntity))
        eye = scene.worldMatrix(cameraEntity).transformPoint(Vec3{});
    float aspect = static_cast<float>(width) / static_cast<float>(height);
    Mat4 view = Mat4::lookAt(eye, camera.target, Vec3{0, 1, 0});
    Mat4 proj = Mat4::perspective(radians(camera.fovYDegrees), aspect,
                                  camera.nearPlane, camera.farPlane);
    Mat4 viewProj = proj * view;

    struct ResolvedPoint { Vec3 pos; Vec3 color; float intensity; float range; };
    std::vector<ResolvedPoint> points;
    reg.each<PointLight>([&](Entity e, const PointLight& p) {
        if (points.size() < 4)
            points.push_back({scene.worldMatrix(e).transformPoint(Vec3{}),
                              p.color, p.intensity, p.range});
    });

    gl.glEnable(kGlDepthTest);
    gl.glDepthFunc(kGlLess);
    gl.glEnable(kGlCullFace);
    gl.glCullFace(kGlBack);
    gl.glFrontFace(kGlCcw);
    gl.glUseProgram(this->meshProgram);
    auto uniform = [&](const char* name) {
        return gl.glGetUniformLocation(this->meshProgram, name);
    };
    gl.glUniform1i(uniform("uShadingMode"), pbr ? 1 : 0);
    gl.glUniform1i(uniform("uDeferToneMap"), post ? 1 : 0);
    gl.glUniform1f(uniform("uExposure"), settings.exposure);
    gl.glUniform3f(uniform("uCameraPos"), eye.x, eye.y, eye.z);
    gl.glUniform3f(uniform("uLightDir"), lightDir.x, lightDir.y, lightDir.z);
    gl.glUniform3f(uniform("uLightColor"), light.color.x, light.color.y, light.color.z);
    gl.glUniform1f(uniform("uLightIntensity"), light.intensity);
    gl.glUniform1i(uniform("uPointCount"), static_cast<GLint>(points.size()));
    if (!points.empty()) {
        float pos[12] = {}, color[12] = {}, inten[4] = {}, range[4] = {};
        for (std::size_t i = 0; i < points.size(); ++i) {
            pos[i * 3] = points[i].pos.x; pos[i * 3 + 1] = points[i].pos.y;
            pos[i * 3 + 2] = points[i].pos.z;
            color[i * 3] = points[i].color.x; color[i * 3 + 1] = points[i].color.y;
            color[i * 3 + 2] = points[i].color.z;
            inten[i] = points[i].intensity;
            range[i] = points[i].range;
        }
        gl.glUniform3fv(uniform("uPointPos"), static_cast<GLsizei>(points.size()), pos);
        gl.glUniform3fv(uniform("uPointColor"), static_cast<GLsizei>(points.size()), color);
        gl.glUniform1fv(uniform("uPointIntensity"), static_cast<GLsizei>(points.size()), inten);
        gl.glUniform1fv(uniform("uPointRange"), static_cast<GLsizei>(points.size()), range);
    }
    gl.glUniform1i(uniform("uShadowEnabled"), shadowsOn ? 1 : 0);
    if (shadowsOn) {
        gl.glActiveTexture(kGlTexture0);
        gl.glBindTexture(kGlTexture2D, this->shadowTex);
        gl.glUniform1i(uniform("uShadowMap"), 0);
        float lightCol[16];
        toColumnMajor(lightViewProj, lightCol);
        gl.glUniformMatrix4fv(uniform("uLightViewProj"), 1, kGlFalse, lightCol);
        gl.glUniform1f(uniform("uShadowNormalBias"), shadowNormalBias);
        gl.glUniform1f(uniform("uShadowDepthBias"), shadowDepthBiasScale);
        gl.glUniform1f(uniform("uShadowTexel"),
                       1.0f / static_cast<float>(this->shadowSize));
    }

    // Collect main-pass draws: distance LOD selection, then conservative
    // frustum culling (world AABB of the selected mesh vs the camera
    // frustum). The shadow pass above drew every caster at full detail,
    // so casters outside the camera frustum still shadow correctly.
    struct DrawItem {
        const Mesh* mesh;
        const MeshRenderer* mr;
        Mat4 world;
    };
    std::vector<DrawItem> items;
    const Frustum frustum = Frustum::fromViewProjection(viewProj);
    reg.each<MeshRenderer>([&](Entity e, const MeshRenderer& mr) {
        Mat4 world = scene.worldMatrix(e);
        int meshId = detail::selectRenderMeshId(
            scene, mr, eye, world.transformPoint(Vec3{}),
            settings.lodDistanceScale);
        const Mesh* mesh = scene.mesh(meshId);
        if (!mesh || mesh->vertices.empty() || mesh->indices.empty()) return;
        if (settings.frustumCulling &&
            !frustum.intersects(transformAabb(meshBounds(*mesh), world))) {
            stats.entitiesCulled++;
            stats.trianglesCulled += mesh->triangleCount();
            return;
        }
        items.push_back({mesh, &mr, world});
    });

    // Group by (mesh uid+version, material, texture) for instancing.
    // Groups keep first-appearance order; with instancing off every item
    // is its own group, preserving the original draw order exactly.
    const bool canInstance = settings.instancing && gl.glDrawElementsInstanced &&
                             gl.glVertexAttribDivisor &&
                             gl.glDisableVertexAttribArray;
    auto sameGroup = [](const DrawItem& a, const DrawItem& b) {
        const MeshRenderer& x = *a.mr;
        const MeshRenderer& y = *b.mr;
        return a.mesh->uid == b.mesh->uid && a.mesh->version == b.mesh->version &&
               x.baseColor.x == y.baseColor.x && x.baseColor.y == y.baseColor.y &&
               x.baseColor.z == y.baseColor.z && x.roughness == y.roughness &&
               x.metallic == y.metallic &&
               x.emissive.x == y.emissive.x && x.emissive.y == y.emissive.y &&
               x.emissive.z == y.emissive.z &&
               x.emissiveIntensity == y.emissiveIntensity &&
               x.albedoTextureId == y.albedoTextureId &&
               x.uvScale.x == y.uvScale.x && x.uvScale.y == y.uvScale.y;
    };
    std::vector<std::vector<const DrawItem*>> groups;
    for (const DrawItem& item : items) {
        bool placed = false;
        if (canInstance) {
            for (auto& group : groups) {
                if (sameGroup(*group.front(), item)) {
                    group.push_back(&item);
                    placed = true;
                    break;
                }
            }
        }
        if (!placed) groups.push_back({&item});
    }

    {
        float viewProjCol[16];
        toColumnMajor(viewProj, viewProjCol);
        gl.glUniformMatrix4fv(uniform("uViewProj"), 1, kGlFalse, viewProjCol);
        gl.glUniform1i(uniform("uInstanced"), 0);
    }
    auto normalColumnMajor = [](const Mat4& world, float out[9]) {
        Mat4 normalMat = world.inverse().transposed();
        for (int col = 0; col < 3; ++col)
            for (int row = 0; row < 3; ++row)
                out[col * 3 + row] = normalMat.at(row, col);
    };
    for (const auto& group : groups) {
        const DrawItem& first = *group.front();
        const Mesh& mesh = *first.mesh;
        const MeshRenderer& mr = *first.mr;
        GLsizei indexCount = bindMesh(mesh);
        gl.glUniform3f(uniform("uBaseColor"), mr.baseColor.x, mr.baseColor.y,
                       mr.baseColor.z);
        gl.glUniform1f(uniform("uRoughness"), mr.roughness);
        gl.glUniform1f(uniform("uMetallic"), mr.metallic);
        gl.glUniform3f(uniform("uEmissive"), mr.emissive.x, mr.emissive.y,
                       mr.emissive.z);
        gl.glUniform1f(uniform("uEmissiveIntensity"), mr.emissiveIntensity);
        const Texture* albedoTex = scene.texture(mr.albedoTextureId);
        bool hasTex = albedoTex && bindAlbedoTexture(*albedoTex);
        gl.glUniform1i(uniform("uHasAlbedoTexture"), hasTex ? 1 : 0);
        if (hasTex) {
            gl.glUniform1i(uniform("uAlbedoTexture"), 1);
            gl.glUniform1i(uniform("uTextureSrgb"), albedoTex->srgb ? 1 : 0);
            gl.glUniform2f(uniform("uUvScale"), mr.uvScale.x, mr.uvScale.y);
        }
        const std::size_t count = group.size();
        if (canInstance && count > 1) {
            // Per-instance model + normal matrices (25 floats each), the
            // same matrices the single-draw path passes as uniforms, so
            // shading and shadow receiving are identical.
            std::vector<float> instanceData;
            instanceData.reserve(count * 25);
            for (const DrawItem* item : group) {
                float modelCol[16], normalCol[9];
                toColumnMajor(item->world, modelCol);
                normalColumnMajor(item->world, normalCol);
                instanceData.insert(instanceData.end(), modelCol, modelCol + 16);
                instanceData.insert(instanceData.end(), normalCol, normalCol + 9);
            }
            if (!this->instanceVbo) gl.glGenBuffers(1, &this->instanceVbo);
            gl.glBindBuffer(kGlArrayBuffer, this->instanceVbo);
            gl.glBufferData(
                kGlArrayBuffer,
                static_cast<std::ptrdiff_t>(instanceData.size() * sizeof(float)),
                instanceData.data(), kGlDynamicDraw);
            const GLsizei stride = 25 * static_cast<GLsizei>(sizeof(float));
            for (GLuint loc = 4; loc <= 10; ++loc) {
                GLint components = loc <= 7 ? 4 : 3;
                std::size_t offsetFloats =
                    loc <= 7 ? (loc - 4) * 4 : 16 + (loc - 8) * 3;
                gl.glVertexAttribPointer(
                    loc, components, kGlFloat, kGlFalse, stride,
                    reinterpret_cast<const void*>(offsetFloats * sizeof(float)));
                gl.glEnableVertexAttribArray(loc);
                gl.glVertexAttribDivisor(loc, 1);
            }
            gl.glUniform1i(uniform("uInstanced"), 1);
            gl.glDrawElementsInstanced(kGlTriangles, indexCount, kGlUnsignedInt,
                                       nullptr, static_cast<GLsizei>(count));
            gl.glUniform1i(uniform("uInstanced"), 0);
            // Restore the cached mesh VAO to its plain state so later
            // single/shadow draws of this mesh are unaffected.
            for (GLuint loc = 4; loc <= 10; ++loc) {
                gl.glVertexAttribDivisor(loc, 0);
                gl.glDisableVertexAttribArray(loc);
            }
            gl.glBindBuffer(kGlArrayBuffer, 0);
            stats.drawCalls++;
            stats.instancedDrawCalls++;
            stats.instancesDrawn += count;
        } else {
            for (const DrawItem* item : group) {
                float mvpCol[16], modelCol[16], normalCol[9];
                toColumnMajor(viewProj * item->world, mvpCol);
                toColumnMajor(item->world, modelCol);
                normalColumnMajor(item->world, normalCol);
                gl.glUniformMatrix4fv(uniform("uMvp"), 1, kGlFalse, mvpCol);
                gl.glUniformMatrix4fv(uniform("uModel"), 1, kGlFalse, modelCol);
                gl.glUniformMatrix3fv(uniform("uNormalMatrix"), 1, kGlFalse,
                                      normalCol);
                gl.glDrawElements(kGlTriangles, indexCount, kGlUnsignedInt,
                                  nullptr);
                stats.drawCalls++;
            }
        }
        stats.entitiesDrawn += count;
        stats.trianglesSubmitted += mesh.triangleCount() * count;
        // GPU culls/clips internally; submitted == drawn at entity level.
        stats.trianglesDrawn += mesh.triangleCount() * count;
    }

    // Particle billboards: point sprites, alpha blended, depth-tested,
    // no depth write, back-to-front (mirrors the software renderer).
    // With post on they draw into the HDR target, so their display-space
    // colors are tone mapped/graded with the scene and can bloom (the
    // software renderer blends them after post instead).
    if (settings.particles && settings.particles->aliveCount() > 0) {
        const auto& parts = settings.particles->particles();
        Vec3 forward = (camera.target - eye).normalized();
        std::vector<std::size_t> order(parts.size());
        for (std::size_t i = 0; i < parts.size(); ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            return (parts[a].position - eye).dot(forward) >
                   (parts[b].position - eye).dot(forward);
        });
        float focal = (height * 0.5f) /
                      std::tan(radians(camera.fovYDegrees) * 0.5f);
        std::vector<float> verts;
        verts.reserve(parts.size() * 8);
        for (std::size_t idx : order) {
            const Particle& pt = parts[idx];
            float alpha = clampf(pt.alpha(), 0.0f, 1.0f);
            if (alpha <= 0.001f) continue;
            float dist = (pt.position - eye).dot(forward);
            if (dist <= camera.nearPlane) continue;
            float sizePx = std::max(1.5f, pt.size() * focal / dist);
            Vec3 col = pt.color();
            verts.insert(verts.end(),
                         {pt.position.x, pt.position.y, pt.position.z, col.x,
                          col.y, col.z, alpha, sizePx});
        }
        if (!verts.empty()) {
            if (!this->particleVao) {
                gl.glGenVertexArrays(1, &this->particleVao);
                gl.glGenBuffers(1, &this->particleVbo);
            }
            gl.glBindVertexArray(this->particleVao);
            gl.glBindBuffer(kGlArrayBuffer, this->particleVbo);
            gl.glBufferData(kGlArrayBuffer,
                            static_cast<std::ptrdiff_t>(verts.size() *
                                                        sizeof(float)),
                            verts.data(), kGlDynamicDraw);
            const GLsizei stride = 8 * static_cast<GLsizei>(sizeof(float));
            gl.glVertexAttribPointer(0, 3, kGlFloat, kGlFalse, stride, nullptr);
            gl.glEnableVertexAttribArray(0);
            gl.glVertexAttribPointer(
                1, 4, kGlFloat, kGlFalse, stride,
                reinterpret_cast<const void*>(3 * sizeof(float)));
            gl.glEnableVertexAttribArray(1);
            gl.glVertexAttribPointer(
                2, 1, kGlFloat, kGlFalse, stride,
                reinterpret_cast<const void*>(7 * sizeof(float)));
            gl.glEnableVertexAttribArray(2);
            gl.glUseProgram(this->particleProgram);
            float vpCol[16];
            toColumnMajor(viewProj, vpCol);
            gl.glUniformMatrix4fv(
                gl.glGetUniformLocation(this->particleProgram, "uViewProj"), 1,
                kGlFalse, vpCol);
            gl.glEnable(kGlBlend);
            gl.glBlendFunc(kGlSrcAlpha, kGlOneMinusSrcAlpha);
#if TRIFORGE_DESKTOP_GL
            gl.glEnable(kGlProgramPointSize);
#endif
            gl.glDepthMask(kGlFalse);
            gl.glDisable(kGlCullFace);
            GLsizei count = static_cast<GLsizei>(verts.size() / 8);
            gl.glDrawArrays(kGlPoints, 0, count);
            stats.particlesDrawn += static_cast<std::size_t>(count);
            gl.glDepthMask(1);
#if TRIFORGE_DESKTOP_GL
            gl.glDisable(kGlProgramPointSize);
#endif
            gl.glDisable(kGlBlend);
            gl.glEnable(kGlCullFace);
        }
    }

    // ---- Post chain: bloom bright/blur, then composite to targetFbo ----
    if (post) {
        const float bloomIntensity = std::max(settings.bloomIntensity, 0.0f);
        const bool bloomOn = settings.bloom && bloomOk && bloomIntensity > 0.0f;
        gl.glDisable(kGlDepthTest);
        gl.glDisable(kGlCullFace);
        gl.glDisable(kGlBlend);
        gl.glBindVertexArray(postVao);
        if (bloomOn) {
            // Bright pass into bloom[0] at half resolution (linear
            // filtering downsamples, mirroring the CPU 2x2 box).
            gl.glBindFramebuffer(kGlFramebuffer, bloomFbo[0]);
            gl.glViewport(0, 0, bloomWidth, bloomHeight);
            gl.glUseProgram(postBrightProgram);
            gl.glActiveTexture(kGlTexture0);
            gl.glBindTexture(kGlTexture2D, hdrTex);
            gl.glUniform1i(gl.glGetUniformLocation(postBrightProgram, "uScene"),
                           0);
            gl.glUniform1f(
                gl.glGetUniformLocation(postBrightProgram, "uThreshold"),
                std::max(settings.bloomThreshold, 0.0f));
            gl.glDrawArrays(kGlTriangles, 0, 3);
            // 4 rounds of separable blur ping-pong; even pass count
            // leaves the blurred glow back in bloom[0].
            gl.glUseProgram(postBlurProgram);
            GLint sourceLoc =
                gl.glGetUniformLocation(postBlurProgram, "uSource");
            GLint dirLoc =
                gl.glGetUniformLocation(postBlurProgram, "uDirection");
            gl.glUniform1i(sourceLoc, 0);
            int src = 0;
            for (int i = 0; i < 4; ++i) {
                for (int axis = 0; axis < 2; ++axis) {
                    int dst = 1 - src;
                    gl.glBindFramebuffer(kGlFramebuffer, bloomFbo[dst]);
                    gl.glViewport(0, 0, bloomWidth, bloomHeight);
                    gl.glBindTexture(kGlTexture2D, bloomTex[src]);
                    gl.glUniform2f(dirLoc,
                                   axis == 0 ? 1.0f / bloomWidth : 0.0f,
                                   axis == 1 ? 1.0f / bloomHeight : 0.0f);
                    gl.glDrawArrays(kGlTriangles, 0, 3);
                    src = dst;
                }
            }
        }
        // Composite into the caller's original target (window back
        // buffer or editor FBO), full resolution.
        gl.glBindFramebuffer(kGlFramebuffer, targetFbo);
        gl.glViewport(0, 0, width, height);
        gl.glUseProgram(postCompositeProgram);
        auto postUniform = [&](const char* name) {
            return gl.glGetUniformLocation(postCompositeProgram, name);
        };
        gl.glActiveTexture(kGlTexture0);
        gl.glBindTexture(kGlTexture2D, hdrTex);
        gl.glUniform1i(postUniform("uScene"), 0);
        gl.glActiveTexture(kGlTexture1);
        // Bind a valid texture even when bloom is off (sampler unused).
        gl.glBindTexture(kGlTexture2D, bloomOn ? bloomTex[0] : hdrTex);
        gl.glUniform1i(postUniform("uBloom"), 1);
        gl.glUniform1i(postUniform("uBloomEnabled"), bloomOn ? 1 : 0);
        gl.glUniform1f(postUniform("uBloomIntensity"), bloomIntensity);
        gl.glUniform1i(postUniform("uToneMap"), pbr ? 1 : 0);
        gl.glUniform1f(postUniform("uExposure"), settings.exposure);
        gl.glUniform1f(postUniform("uSaturation"),
                       std::max(settings.saturation, 0.0f));
        gl.glUniform1f(postUniform("uContrast"),
                       std::max(settings.contrast, 0.0f));
        gl.glUniform1f(postUniform("uVignette"),
                       clampf(settings.vignette, 0.0f, 1.0f));
        gl.glUniform1i(postUniform("uFxaa"), settings.fxaa ? 1 : 0);
        gl.glUniform2f(postUniform("uTexelSize"), 1.0f / width, 1.0f / height);
        gl.glDrawArrays(kGlTriangles, 0, 3);
        gl.glBindVertexArray(0);
        gl.glActiveTexture(kGlTexture0);
    }
    return true;
}

bool checkGlError(GlApi& gl, std::string& error) {
    GLenum glError = gl.glGetError();
    if (glError == 0) return true;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "OpenGL error 0x%04x during render", glError);
    error = buf;
    return false;
}



GlRenderResult GlRenderer::render(IWindow& window, const Scene& scene,
                                  Entity cameraEntity, int width, int height,
                                  const RenderSettings& settings) const {
    auto start = std::chrono::steady_clock::now();
    GlRenderResult result;
#if TRIFORGE_GLES
    auto tex=renderToTexture(window,scene,cameraEntity,width,height,settings);
    result.error=tex.error;result.renderer=tex.renderer;result.stats=tex.stats;
    if(!tex.ok)return result;
    std::vector<std::uint8_t> rgba;
    if(!readTexturePixels(window,tex.textureId,width,height,rgba,&result.error))return result;
    result.image=Image(width,height);
    for(int y=0;y<height;++y)for(int x=0;x<width;++x){
        const auto i=(static_cast<std::size_t>(height-1-y)*width+x)*4;
        result.image.at(x,y)={rgba[i]/255.f,rgba[i+1]/255.f,rgba[i+2]/255.f};
    }
    result.vendor=impl_->vendor;result.version=impl_->version;result.glslVersion=impl_->glslVersion;
    result.stats.milliseconds=elapsedMs(start);result.ok=true;return result;
#else
    if (width <= 0 || height <= 0 || width > window.width() ||
        height > window.height()) {
        result.error = "render size must be positive and fit the window";
        return result;
    }
    Impl* impl = Impl::ensure(impl_, window, result.error, &result);
    if (!impl) return result;
    GlApi& gl = impl->gl;
    if (!impl->draw(scene, cameraEntity, width, height, settings, 0,
                   result.stats, result.error)) {
        result.stats.milliseconds = elapsedMs(start);
        return result;
    }
    gl.glFinish();
    if (!checkGlError(gl, result.error)) {
        result.stats.milliseconds = elapsedMs(start);
        return result;
    }
    std::vector<unsigned char> rgb(static_cast<std::size_t>(width) * height * 3);
    gl.glPixelStorei(kGlPackAlignment, 1);
    gl.glReadPixels(0, 0, width, height, kGlRgb, kGlUnsignedByte, rgb.data());
    result.image = Image(width, height);
    for (int y = 0; y < height; ++y) {
        int srcY = height - 1 - y;
        for (int x = 0; x < width; ++x) {
            const unsigned char* p =
                &rgb[(static_cast<std::size_t>(srcY) * width + x) * 3];
            result.image.at(x, y) = {p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f};
        }
    }
    impl->swapBuffers();
    result.stats.milliseconds = elapsedMs(start);
    result.ok = true;
    return result;
#endif
}

GlRenderResult GlRenderer::presentFrame(IWindow& window, const Scene& scene,
                                        Entity cameraEntity,
                                        const RenderSettings& settings) const {
    auto start = std::chrono::steady_clock::now();
    GlRenderResult result;
#if TRIFORGE_GLES
    (void)window;(void)scene;(void)cameraEntity;(void)settings;(void)start;
    result.error="Offscreen EGL preview has no native swapchain";return result;
#else
    Impl* impl = Impl::ensure(impl_, window, result.error, &result);
    if (!impl) return result;
    int width = window.width();
    int height = window.height();
    if (width <= 0 || height <= 0) {
        result.error = "window has no drawable size";
        return result;
    }
    if (!impl->draw(scene, cameraEntity, width, height, settings, 0,
                   result.stats, result.error)) {
        result.stats.milliseconds = elapsedMs(start);
        return result;
    }
    impl->swapBuffers();
    if (!checkGlError(impl->gl, result.error)) {
        result.stats.milliseconds = elapsedMs(start);
        return result;
    }
    result.stats.milliseconds = elapsedMs(start);
    result.ok = true;
    return result;
#endif
}

bool GlRenderer::present(IWindow& window, std::string* error) const {
#if TRIFORGE_GLES
    (void)window;if(error)*error="Offscreen EGL preview has no native swapchain";return false;
#else
    std::string localError;
    Impl* impl = Impl::ensure(impl_, window, localError, nullptr);
    if (!impl) {
        if (error) *error = localError;
        return false;
    }
    impl->swapBuffers();
    return true;
#endif
}

bool GlRenderer::presentImage(IWindow& window, const Image& image,
                              std::string* error) const {
#if TRIFORGE_GLES
    (void)window;(void)image;if(error)*error="Offscreen EGL preview has no native swapchain";return false;
#else
    std::string localError;
    auto fail = [&](const std::string& reason) {
        if (error) *error = reason;
        return false;
    };
    if (image.width <= 0 || image.height <= 0 ||
        image.pixels.size() !=
            static_cast<std::size_t>(image.width) * image.height)
        return fail("presentImage needs a non-empty image with matching pixels");
    if (window.width() <= 0 || window.height() <= 0)
        return fail("window has no drawable size");
    Impl* impl = Impl::ensure(impl_, window, localError, nullptr);
    if (!impl) return fail(localError);
    GlApi& gl = impl->gl;
    if (!impl->imageProgram) {
        impl->imageProgram = linkProgram(gl, kImageVertex, kImageFragment,
                                         localError);
        if (!impl->imageProgram) return fail(localError);
        gl.glGenVertexArrays(1, &impl->imageVao);
    }
    // Display-space Vec3 pixels -> RGBA8, row 0 = top (uploaded first,
    // sampled at v=0; the vertex shader flips v against NDC).
    std::vector<std::uint8_t> rgba(image.pixels.size() * 4);
    for (std::size_t i = 0; i < image.pixels.size(); ++i) {
        Vec3 p = image.pixels[i];
        rgba[i * 4 + 0] =
            static_cast<std::uint8_t>(clampf(p.x, 0, 1) * 255.0f + 0.5f);
        rgba[i * 4 + 1] =
            static_cast<std::uint8_t>(clampf(p.y, 0, 1) * 255.0f + 0.5f);
        rgba[i * 4 + 2] =
            static_cast<std::uint8_t>(clampf(p.z, 0, 1) * 255.0f + 0.5f);
        rgba[i * 4 + 3] = 255;
    }
    gl.glBindFramebuffer(kGlFramebuffer, 0);
    gl.glViewport(0, 0, window.width(), window.height());
    gl.glDisable(kGlDepthTest);
    gl.glDisable(kGlCullFace);
    gl.glDisable(kGlBlend);
    gl.glActiveTexture(kGlTexture0);
    if (!impl->imageTex) gl.glGenTextures(1, &impl->imageTex);
    gl.glBindTexture(kGlTexture2D, impl->imageTex);
    gl.glPixelStorei(kGlUnpackAlignment, 1);
    if (impl->imageTexWidth == image.width &&
        impl->imageTexHeight == image.height) {
        gl.glTexSubImage2D(kGlTexture2D, 0, 0, 0, image.width, image.height,
                           kGlRgba, kGlUnsignedByte, rgba.data());
    } else {
        gl.glTexParameteri(kGlTexture2D, kGlTextureMinFilter, kGlLinear);
        gl.glTexParameteri(kGlTexture2D, kGlTextureMagFilter, kGlLinear);
        gl.glTexParameteri(kGlTexture2D, kGlTextureWrapS, kGlClampToEdge);
        gl.glTexParameteri(kGlTexture2D, kGlTextureWrapT, kGlClampToEdge);
        gl.glTexImage2D(kGlTexture2D, 0, static_cast<GLint>(kGlRgba8),
                        image.width, image.height, 0, kGlRgba, kGlUnsignedByte,
                        rgba.data());
        impl->imageTexWidth = image.width;
        impl->imageTexHeight = image.height;
    }
    gl.glBindVertexArray(impl->imageVao);
    gl.glUseProgram(impl->imageProgram);
    gl.glUniform1i(gl.glGetUniformLocation(impl->imageProgram, "uImage"), 0);
    gl.glDrawArrays(kGlTriangles, 0, 3);
    gl.glBindVertexArray(0);
    if (!checkGlError(gl, localError)) return fail(localError);
    impl->swapBuffers();
    return true;
#endif
}

GlTextureResult GlRenderer::renderToTexture(IWindow& window, const Scene& scene,
                                            Entity cameraEntity, int width,
                                            int height,
                                            const RenderSettings& settings) const {
    auto start = std::chrono::steady_clock::now();
    GlTextureResult result;
    result.width = width;
    result.height = height;
    result.flipY = true;
    if (width <= 0 || height <= 0
#if TRIFORGE_GLES
        || width>4096 || height>4096
#endif
       ) {
        result.error = "texture size outside renderer limits";
        return result;
    }
    GlRenderResult identity;
    Impl* impl = Impl::ensure(impl_, window, result.error, &identity);
    if (!impl) return result;
    result.renderer = identity.renderer;
    GlApi& gl = impl->gl;
    if (!impl->fbo || impl->fboWidth != width || impl->fboHeight != height) {
        if (impl->fboTex) gl.glDeleteTextures(1, &impl->fboTex);
        if (impl->fboDepth) gl.glDeleteRenderbuffers(1, &impl->fboDepth);
        if (impl->fbo) gl.glDeleteFramebuffers(1, &impl->fbo);
        impl->fboTex = impl->fboDepth = impl->fbo = 0;
        gl.glGenTextures(1, &impl->fboTex);
        gl.glBindTexture(kGlTexture2D, impl->fboTex);
        gl.glTexImage2D(kGlTexture2D, 0, static_cast<GLint>(kGlRgba8), width,
                        height, 0, kGlRgba, kGlUnsignedByte, nullptr);
        gl.glTexParameteri(kGlTexture2D, kGlTextureMinFilter, kGlLinear);
        gl.glTexParameteri(kGlTexture2D, kGlTextureMagFilter, kGlLinear);
        gl.glTexParameteri(kGlTexture2D, kGlTextureWrapS, kGlClampToEdge);
        gl.glTexParameteri(kGlTexture2D, kGlTextureWrapT, kGlClampToEdge);
        gl.glGenRenderbuffers(1, &impl->fboDepth);
        gl.glBindRenderbuffer(kGlRenderbuffer, impl->fboDepth);
        gl.glRenderbufferStorage(kGlRenderbuffer, kGlDepthComponent24, width,
                                 height);
        gl.glGenFramebuffers(1, &impl->fbo);
        gl.glBindFramebuffer(kGlFramebuffer, impl->fbo);
        gl.glFramebufferTexture2D(kGlFramebuffer, kGlColorAttachment0,
                                  kGlTexture2D, impl->fboTex, 0);
        gl.glFramebufferRenderbuffer(kGlFramebuffer, kGlDepthAttachment,
                                     kGlRenderbuffer, impl->fboDepth);
        bool complete =
            gl.glCheckFramebufferStatus(kGlFramebuffer) == kGlFramebufferComplete;
        gl.glBindFramebuffer(kGlFramebuffer, 0);
        if (!complete) {
            result.error = "editor FBO incomplete on this GL implementation";
            return result;
        }
        impl->fboWidth = width;
        impl->fboHeight = height;
    }
    if (!impl->draw(scene, cameraEntity, width, height, settings, impl->fbo,
                   result.stats, result.error)) {
        gl.glBindFramebuffer(kGlFramebuffer, 0);
        result.stats.milliseconds = elapsedMs(start);
        return result;
    }
    gl.glBindFramebuffer(kGlFramebuffer, 0);
    if (!checkGlError(gl, result.error)) {
        result.stats.milliseconds = elapsedMs(start);
        return result;
    }
    result.textureId = impl->fboTex;
    result.stats.milliseconds = elapsedMs(start);
    result.ok = true;
    return result;
}

GlTextureResult GlRenderer::uploadRgbaTexture(IWindow& window,
                                              const std::uint8_t* rgba, int width,
                                              int height) const {
    auto start = std::chrono::steady_clock::now();
    GlTextureResult result;
    result.width = width;
    result.height = height;
    result.flipY = false;
    if (!rgba || width <= 0 || height <= 0) {
        result.error = "RGBA upload needs a non-null buffer and positive size";
        return result;
    }
    GlRenderResult identity;
    Impl* impl = Impl::ensure(impl_, window, result.error, &identity);
    if (!impl) return result;
    result.renderer = identity.renderer;
    GlApi& gl = impl->gl;
    gl.glActiveTexture(kGlTexture0);
    if (!impl->uploadTex) {
        gl.glGenTextures(1, &impl->uploadTex);
        impl->uploadWidth = impl->uploadHeight = 0;
    }
    gl.glBindTexture(kGlTexture2D, impl->uploadTex);
    gl.glPixelStorei(kGlUnpackAlignment, 1);
    if (impl->uploadWidth == width && impl->uploadHeight == height) {
        gl.glTexSubImage2D(kGlTexture2D, 0, 0, 0, width, height, kGlRgba,
                           kGlUnsignedByte, rgba);
    } else {
        gl.glTexParameteri(kGlTexture2D, kGlTextureMinFilter, kGlLinear);
        gl.glTexParameteri(kGlTexture2D, kGlTextureMagFilter, kGlLinear);
        gl.glTexParameteri(kGlTexture2D, kGlTextureWrapS, kGlClampToEdge);
        gl.glTexParameteri(kGlTexture2D, kGlTextureWrapT, kGlClampToEdge);
        gl.glTexImage2D(kGlTexture2D, 0, static_cast<GLint>(kGlRgba8), width,
                        height, 0, kGlRgba, kGlUnsignedByte, rgba);
        impl->uploadWidth = width;
        impl->uploadHeight = height;
    }
    if (!checkGlError(gl, result.error)) {
        result.stats.milliseconds = elapsedMs(start);
        return result;
    }
    result.textureId = impl->uploadTex;
    result.stats.milliseconds = elapsedMs(start);
    result.ok = true;
    return result;
}

bool GlRenderer::readTexturePixels(IWindow& window, std::uint64_t textureId,
                                   int width, int height,
                                   std::vector<std::uint8_t>& outRgba,
                                   std::string* error) const {
    std::string localError;
    Impl* impl = Impl::ensure(impl_, window, localError, nullptr);
    if (!impl) {
        if (error) *error = localError;
        return false;
    }
    if (textureId == 0 || width <= 0 || height <= 0) {
        if (error) *error = "readTexturePixels needs a texture id and positive size";
        return false;
    }
    GlApi& gl = impl->gl;
    if (!impl->readFbo) gl.glGenFramebuffers(1, &impl->readFbo);
    gl.glBindFramebuffer(kGlFramebuffer, impl->readFbo);
    gl.glFramebufferTexture2D(kGlFramebuffer, kGlColorAttachment0, kGlTexture2D,
                              static_cast<GLuint>(textureId), 0);
    bool complete =
        gl.glCheckFramebufferStatus(kGlFramebuffer) == kGlFramebufferComplete;
    if (!complete) {
        gl.glBindFramebuffer(kGlFramebuffer, 0);
        if (error) *error = "texture readback framebuffer incomplete";
        return false;
    }
    outRgba.assign(static_cast<std::size_t>(width) * height * 4, 0);
    gl.glPixelStorei(kGlPackAlignment, 1);
    gl.glReadPixels(0, 0, width, height, kGlRgba, kGlUnsignedByte, outRgba.data());
    gl.glBindFramebuffer(kGlFramebuffer, 0);
    return checkGlError(gl, localError) || (error && (*error = localError, false));
}

GlCacheStats GlRenderer::cacheStats() const {
    return impl_ ? impl_->cacheStats : GlCacheStats{};
}
void GlRenderer::clearCache() const {
    if (!impl_ || !impl_->context) return;
    if (impl_->makeCurrent())
        impl_->destroyCaches();
}

#endif // desktop GL / EGL renderer

} // namespace engine
