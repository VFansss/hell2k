// SPDX-License-Identifier: MIT
// Minimal Desktop OpenGL 3.3 Core function loader for ge_gl.cpp (Windows / macOS / Linux).
#pragma once

#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>

#define HELL2K_GL_FUNCS(X) \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture) \
    X(PFNGLATTACHSHADERPROC, glAttachShader) \
    X(PFNGLBINDBUFFERPROC, glBindBuffer) \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) \
    X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer) \
    X(PFNGLBINDSAMPLERPROC, glBindSampler) \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) \
    X(PFNGLBLENDCOLORPROC, glBlendColor) \
    X(PFNGLBLENDEQUATIONPROC, glBlendEquation) \
    X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer) \
    X(PFNGLBUFFERDATAPROC, glBufferData) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus) \
    X(PFNGLCLEARDEPTHFPROC, glClearDepthf) \
    X(PFNGLCOMPILESHADERPROC, glCompileShader) \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram) \
    X(PFNGLCREATESHADERPROC, glCreateShader) \
    X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers) \
    X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers) \
    X(PFNGLDELETESHADERPROC, glDeleteShader) \
    X(PFNGLDRAWBUFFERSPROC, glDrawBuffers) \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D) \
    X(PFNGLGENBUFFERSPROC, glGenBuffers) \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) \
    X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers) \
    X(PFNGLGENSAMPLERSPROC, glGenSamplers) \
    X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) \
    X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv) \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram) \
    X(PFNGLRENDERBUFFERSTORAGEPROC, glRenderbufferStorage) \
    X(PFNGLSAMPLERPARAMETERIPROC, glSamplerParameteri) \
    X(PFNGLSHADERSOURCEPROC, glShaderSource) \
    X(PFNGLUNIFORM1FPROC, glUniform1f) \
    X(PFNGLUNIFORM1IPROC, glUniform1i) \
    X(PFNGLUNIFORM2FPROC, glUniform2f) \
    X(PFNGLUNIFORM2IPROC, glUniform2i) \
    X(PFNGLUNIFORM3FPROC, glUniform3f) \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer)

#define HELL2K_GL_DECL(type, name) extern type hell2k_##name;
HELL2K_GL_FUNCS(HELL2K_GL_DECL)
#undef HELL2K_GL_DECL

#define glActiveTexture hell2k_glActiveTexture
#define glAttachShader hell2k_glAttachShader
#define glBindBuffer hell2k_glBindBuffer
#define glBindFramebuffer hell2k_glBindFramebuffer
#define glBindRenderbuffer hell2k_glBindRenderbuffer
#define glBindSampler hell2k_glBindSampler
#define glBindVertexArray hell2k_glBindVertexArray
#define glBlendColor hell2k_glBlendColor
#define glBlendEquation hell2k_glBlendEquation
#define glBlitFramebuffer hell2k_glBlitFramebuffer
#define glBufferData hell2k_glBufferData
#define glCheckFramebufferStatus hell2k_glCheckFramebufferStatus
#define glClearDepthf hell2k_glClearDepthf
#define glCompileShader hell2k_glCompileShader
#define glCreateProgram hell2k_glCreateProgram
#define glCreateShader hell2k_glCreateShader
#define glDeleteFramebuffers hell2k_glDeleteFramebuffers
#define glDeleteRenderbuffers hell2k_glDeleteRenderbuffers
#define glDeleteShader hell2k_glDeleteShader
#define glDrawBuffers hell2k_glDrawBuffers
#define glEnableVertexAttribArray hell2k_glEnableVertexAttribArray
#define glFramebufferRenderbuffer hell2k_glFramebufferRenderbuffer
#define glFramebufferTexture2D hell2k_glFramebufferTexture2D
#define glGenBuffers hell2k_glGenBuffers
#define glGenFramebuffers hell2k_glGenFramebuffers
#define glGenRenderbuffers hell2k_glGenRenderbuffers
#define glGenSamplers hell2k_glGenSamplers
#define glGenVertexArrays hell2k_glGenVertexArrays
#define glGetProgramInfoLog hell2k_glGetProgramInfoLog
#define glGetProgramiv hell2k_glGetProgramiv
#define glGetShaderInfoLog hell2k_glGetShaderInfoLog
#define glGetShaderiv hell2k_glGetShaderiv
#define glGetUniformLocation hell2k_glGetUniformLocation
#define glLinkProgram hell2k_glLinkProgram
#define glRenderbufferStorage hell2k_glRenderbufferStorage
#define glSamplerParameteri hell2k_glSamplerParameteri
#define glShaderSource hell2k_glShaderSource
#define glUniform1f hell2k_glUniform1f
#define glUniform1i hell2k_glUniform1i
#define glUniform2f hell2k_glUniform2f
#define glUniform2i hell2k_glUniform2i
#define glUniform3f hell2k_glUniform3f
#define glUseProgram hell2k_glUseProgram
#define glVertexAttribPointer hell2k_glVertexAttribPointer

bool hell2k_load_desktop_gl(void *(*loader)(const char *)) noexcept;
