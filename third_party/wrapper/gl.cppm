module;
#include <SDL3/SDL_video.h>
#ifdef __EMSCRIPTEN__
#  include <GLES3/gl3.h>
#else
#  define GL_GLEXT_PROTOTYPES 1
#  include <GL/glcorearb.h>
#endif

export module dnc.vendor.gl;
#ifndef __EMSCRIPTEN__
// The pinned static SDL3 renderer also uses this hook to change the
// graphics API of a window without invalidating its SDL_Window pointer.
extern "C" bool SDL_ReconfigureWindow(SDL_Window*, SDL_WindowFlags);
#endif
export namespace gl {
inline auto prepare_window(SDL_Window* window) -> bool {
  auto const flags = SDL_GetWindowFlags(window);
  if (flags & SDL_WINDOW_OPENGL) return true;
#ifdef __EMSCRIPTEN__
  return false;
#else
  return SDL_ReconfigureWindow(window, (flags & ~SDL_WINDOW_VULKAN) | SDL_WINDOW_OPENGL);
#endif
}
#ifdef __EMSCRIPTEN__
inline constexpr bool es      = true;
inline constexpr auto version = "#version 300 es\nprecision highp float;\nprecision highp int;\n";

inline auto clear_depth(float value) -> void { glClearDepthf(value); }
#else
inline constexpr bool es      = false;
inline constexpr auto version = "#version 330 core\n";

inline auto clear_depth(float value) -> void { glClearDepth(value); }
#endif
inline constexpr unsigned k_linear_mipmap_linear   = GL_LINEAR_MIPMAP_LINEAR;
inline constexpr unsigned k_linear_mipmap_nearest  = GL_LINEAR_MIPMAP_NEAREST;
inline constexpr unsigned k_nearest_mipmap_linear  = GL_NEAREST_MIPMAP_LINEAR;
inline constexpr unsigned k_nearest_mipmap_nearest = GL_NEAREST_MIPMAP_NEAREST;
inline constexpr unsigned k_anisotropy             = 0x84fe;

inline auto anisotropy() -> int {
  if (!SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic")) return 0;
  int limit{};
  glGetIntegerv(0x84ff, &limit);
  return limit > 16 ? 16 : limit;
}

struct Completion {
  GLsync value{};
  auto release() noexcept -> void {
    if (value) glDeleteSync(value);
    value=nullptr;
  }
  auto submit() noexcept -> void {
    release();
    value=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
    glFlush();
  }
  [[nodiscard]] auto ready() const noexcept -> bool {
    if (!value) return false;
    auto const state=glClientWaitSync(value,0,0);
    return state==GL_ALREADY_SIGNALED || state==GL_CONDITION_SATISFIED;
  }
};

inline auto interval() -> int {
  int value{};
  return SDL_GL_GetSwapInterval(&value)?value:0;
}

// Timer queries are core in desktop GL 3.3. WebGL needs a separate disjoint extension.
struct Elapsed {
  unsigned id{};
  auto prepare() -> void {
#ifndef __EMSCRIPTEN__
    if(!id)glGenQueries(1,&id);
#endif
  }
  auto read(double& ns) const -> bool {
#ifndef __EMSCRIPTEN__
    GLint ready{};
    glGetQueryObjectiv(id,GL_QUERY_RESULT_AVAILABLE,&ready);
    if(ready){
      GLuint64 result{};
      glGetQueryObjectui64v(id,GL_QUERY_RESULT,&result);
      ns=static_cast<double>(result);
      return true;
    }
#else
    static_cast<void>(ns);
#endif
    return false;
  }
  auto begin() const -> void {
#ifndef __EMSCRIPTEN__
    glBeginQuery(GL_TIME_ELAPSED,id);
#endif
  }
  auto end() const -> void {
#ifndef __EMSCRIPTEN__
    glEndQuery(GL_TIME_ELAPSED);
#endif
  }
  auto release() -> void {
#ifndef __EMSCRIPTEN__
    if(id)glDeleteQueries(1,&id);
#endif
  }
};

using ::glActiveTexture;
using ::glBindSampler;
using ::glDeleteSamplers;
using ::glGenSamplers;
using ::glSamplerParameteri;
using ::glUniform1ui;
inline constexpr unsigned k_mirrored_repeat = GL_MIRRORED_REPEAT;
using ::glAttachShader;
using ::glBindBuffer;
using ::glBindBufferBase;
using ::glBindFramebuffer;
using ::glBindRenderbuffer;
using ::glBindTexture;
using ::glBindVertexArray;
using ::glBlendEquationSeparate;
using ::glBlendFuncSeparate;
using ::glBlitFramebuffer;
using ::glBufferData;
using ::glCheckFramebufferStatus;
using ::glClear;
using ::glClearColor;
using ::glCompileShader;
using ::glCreateProgram;
using ::glCreateShader;
using ::glCullFace;
using ::glDeleteBuffers;
using ::glDeleteFramebuffers;
using ::glDeleteProgram;
using ::glDeleteRenderbuffers;
using ::glDeleteShader;
using ::glDeleteTextures;
using ::glDeleteVertexArrays;
using ::glDepthFunc;
using ::glDepthMask;
using ::glDisable;
using ::glDisableVertexAttribArray;
using ::glDrawArrays;
using ::glDrawArraysInstanced;
using ::glDrawElements;
using ::glEnable;
using ::glEnableVertexAttribArray;
using ::glFinish;
using ::glFramebufferRenderbuffer;
using ::glFramebufferTexture2D;
using ::glFrontFace;
using ::glGenBuffers;
using ::glGenerateMipmap;
using ::glGenFramebuffers;
using ::glGenRenderbuffers;
using ::glGenTextures;
using ::glGenVertexArrays;
using ::glGetActiveUniformBlockiv;
using ::glGetError;
using ::glGetProgramInfoLog;
using ::glGetProgramiv;
using ::glGetShaderInfoLog;
using ::glGetShaderiv;
using ::glGetUniformBlockIndex;
using ::glGetUniformLocation;
using ::glLinkProgram;
using ::glPixelStorei;
using ::glReadPixels;
using ::glRenderbufferStorage;
using ::glRenderbufferStorageMultisample;
using ::glScissor;
using ::glShaderSource;
using ::glTexImage2D;
using ::glCompressedTexImage2D;
inline constexpr unsigned k_texture_max_level=GL_TEXTURE_MAX_LEVEL;
inline auto extension(char const* name)->bool {return SDL_GL_ExtensionSupported(name);}
using ::glTexParameteri;
using ::glUniform1f;
using ::glUniform1i;
using ::glUniformBlockBinding;
using ::glUseProgram;
using ::glVertexAttribDivisor;
using ::glVertexAttribPointer;
using ::glViewport;
inline constexpr unsigned k_always                      = GL_ALWAYS;
inline constexpr unsigned k_array_buffer                = GL_ARRAY_BUFFER;
inline constexpr unsigned k_back                        = GL_BACK;
inline constexpr unsigned k_blend                       = GL_BLEND;
inline constexpr unsigned k_ccw                         = GL_CCW;
inline constexpr unsigned k_clamp_to_edge               = GL_CLAMP_TO_EDGE;
inline constexpr unsigned k_color_attachment0           = GL_COLOR_ATTACHMENT0;
inline constexpr unsigned k_color_buffer_bit            = GL_COLOR_BUFFER_BIT;
inline constexpr unsigned k_compile_status              = GL_COMPILE_STATUS;
inline constexpr unsigned k_cull_face                   = GL_CULL_FACE;
inline constexpr unsigned k_cw                          = GL_CW;
inline constexpr unsigned k_depth24_stencil8            = GL_DEPTH24_STENCIL8;
inline constexpr unsigned k_depth_buffer_bit            = GL_DEPTH_BUFFER_BIT;
inline constexpr unsigned k_depth_stencil_attachment    = GL_DEPTH_STENCIL_ATTACHMENT;
inline constexpr unsigned k_depth_test                  = GL_DEPTH_TEST;
inline constexpr unsigned k_draw_framebuffer            = GL_DRAW_FRAMEBUFFER;
inline constexpr unsigned k_dst_alpha                   = GL_DST_ALPHA;
inline constexpr unsigned k_element_array_buffer        = GL_ELEMENT_ARRAY_BUFFER;
inline constexpr unsigned k_float                       = GL_FLOAT;
inline constexpr unsigned k_fragment_shader             = GL_FRAGMENT_SHADER;
inline constexpr unsigned k_framebuffer                 = GL_FRAMEBUFFER;
inline constexpr unsigned k_framebuffer_complete        = GL_FRAMEBUFFER_COMPLETE;
inline constexpr unsigned k_front                       = GL_FRONT;
inline constexpr unsigned k_func_add                    = GL_FUNC_ADD;
inline constexpr unsigned k_func_reverse_subtract       = GL_FUNC_REVERSE_SUBTRACT;
inline constexpr unsigned k_func_subtract               = GL_FUNC_SUBTRACT;
inline constexpr unsigned k_half_float                  = GL_HALF_FLOAT;
inline constexpr unsigned k_lequal                      = GL_LEQUAL;
inline constexpr unsigned k_linear                      = GL_LINEAR;
inline constexpr unsigned k_lines                       = GL_LINES;
inline constexpr unsigned k_link_status                 = GL_LINK_STATUS;
inline constexpr unsigned k_max                         = GL_MAX;
inline constexpr unsigned k_min                         = GL_MIN;
inline constexpr unsigned k_nearest                     = GL_NEAREST;
inline constexpr unsigned k_one                         = GL_ONE;
inline constexpr unsigned k_one_minus_dst_alpha         = GL_ONE_MINUS_DST_ALPHA;
inline constexpr unsigned k_one_minus_dst_color         = GL_ONE_MINUS_DST_COLOR;
inline constexpr unsigned k_one_minus_src_alpha         = GL_ONE_MINUS_SRC_ALPHA;
inline constexpr unsigned k_one_minus_src_color         = GL_ONE_MINUS_SRC_COLOR;
inline constexpr unsigned k_points                      = GL_POINTS;
inline constexpr unsigned k_r8                          = GL_R8;
inline constexpr unsigned k_read_framebuffer            = GL_READ_FRAMEBUFFER;
inline constexpr unsigned k_red                         = GL_RED;
inline constexpr unsigned k_renderbuffer                = GL_RENDERBUFFER;
inline constexpr unsigned k_repeat                      = GL_REPEAT;
inline constexpr unsigned k_rgb10_a2                    = GL_RGB10_A2;
inline constexpr unsigned k_rgba                        = GL_RGBA;
inline constexpr unsigned k_rgba16f                     = GL_RGBA16F;
inline constexpr unsigned k_rgba8                       = GL_RGBA8;
inline constexpr unsigned k_scissor_test                = GL_SCISSOR_TEST;
inline constexpr unsigned k_src_alpha                   = GL_SRC_ALPHA;
inline constexpr unsigned k_src_color                   = GL_SRC_COLOR;
inline constexpr unsigned k_static_draw                 = GL_STATIC_DRAW;
inline constexpr unsigned k_stream_draw                 = GL_STREAM_DRAW;
inline constexpr unsigned k_texture0                    = GL_TEXTURE0;
inline constexpr unsigned k_texture_2d                  = GL_TEXTURE_2D;
inline constexpr unsigned k_texture_mag_filter          = GL_TEXTURE_MAG_FILTER;
inline constexpr unsigned k_texture_min_filter          = GL_TEXTURE_MIN_FILTER;
inline constexpr unsigned k_texture_wrap_s              = GL_TEXTURE_WRAP_S;
inline constexpr unsigned k_texture_wrap_t              = GL_TEXTURE_WRAP_T;
inline constexpr unsigned k_triangles                   = GL_TRIANGLES;
inline constexpr unsigned k_triangle_strip              = GL_TRIANGLE_STRIP;
inline constexpr unsigned k_uniform_buffer              = GL_UNIFORM_BUFFER;
inline constexpr unsigned k_uniform_block_data_size     = GL_UNIFORM_BLOCK_DATA_SIZE;
inline constexpr unsigned k_unpack_alignment            = GL_UNPACK_ALIGNMENT;
inline constexpr unsigned k_unsigned_byte               = GL_UNSIGNED_BYTE;
inline constexpr unsigned k_unsigned_int                = GL_UNSIGNED_INT;
inline constexpr unsigned k_unsigned_int_2_10_10_10_rev = GL_UNSIGNED_INT_2_10_10_10_REV;
inline constexpr unsigned k_vertex_shader               = GL_VERTEX_SHADER;
inline constexpr unsigned k_zero                        = GL_ZERO;
}  // namespace gl
