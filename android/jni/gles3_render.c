// OpenGL ES 3.0 Renderer for Android (EGL + GLSL ES 3.00).
// Matches Windows D3D11 backend: dusk sunset sky dome, lit primitives (box/cyl/sphere/cone/plane),
// real CC0 GLB static + GPU skeletal-skinned textured meshes with rim lighting, and crisp
// 2D UI + 5x7 bitmap font pass (HUD, minimap, health bars, mobile touch controls).
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/native_window.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "ashwood_native.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "AshwoodGLES", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "AshwoodGLES", __VA_ARGS__)

extern int32_t  ashwood_gles_gltf_load_all(AAssetManager *mgr);
extern uint32_t ashwood_gles_gltf_count(void);
extern void     ashwood_gles_gltf_draw_all(
    GLuint prog_st, GLuint prog_sk,
    GLint loc_vp_st, GLint loc_model_st, GLint loc_tint_st,
    GLint loc_vp_sk, GLint loc_model_sk, GLint loc_tint_sk, GLint loc_bones_sk,
    const float *vp,
    const AshwoodModelDraw *draws, uint32_t count,
    uint32_t *io_draws);

typedef struct PVert { float px, py, pz, nx, ny, nz; } PVert;
typedef struct GMesh { GLuint vao, vbo, ibo; GLsizei count; } GMesh;

static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static EGLSurface g_surf = EGL_NO_SURFACE;
static int g_w = 1280, g_h = 720;

static GLuint g_prog_sky = 0, g_prog_world = 0, g_prog_st = 0, g_prog_sk = 0, g_prog_ui = 0;
static GLuint g_sky_vao = 0, g_ui_vao = 0, g_ui_vbo = 0, g_font_tex = 0;
static GMesh  g_meshes[ASH_MESH_COUNT];

// Cached uniform locations
static GLint lw_vp, lw_model, lw_col, lw_params, lw_sun, lw_sun_col, lw_fog, lw_cam;
static GLint ls_vp, ls_model, ls_tint, ls_tex, ls_sun, ls_sun_col, ls_fog, ls_cam;
static GLint lk_vp, lk_model, lk_tint, lk_bones, lk_tex, lk_sun, lk_sun_col, lk_fog, lk_cam;
static GLint lsky_hor, lsky_mid, lsky_zen, lsky_sun;
static GLint lu_res, lu_tex;

static GLuint compile_sh(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512]; glGetShaderInfoLog(s, 512, NULL, log);
        LOGE("Shader compile error: %s", log);
    }
    return s;
}
static GLuint link_prog(const char *vs, const char *fs) {
    GLuint v = compile_sh(GL_VERTEX_SHADER, vs);
    GLuint f = compile_sh(GL_FRAGMENT_SHADER, fs);
    GLuint p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    return p;
}

static const char *g_sky_vs =
"#version 300 es\n"
"out vec2 v_uv;\n"
"void main() {\n"
"  vec2 p = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);\n"
"  v_uv = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);\n"
"  gl_Position = vec4(p, 0.999, 1.0);\n"
"}\n";

static const char *g_sky_fs =
"#version 300 es\n"
"precision mediump float;\n"
"in vec2 v_uv; out vec4 o;\n"
"uniform vec3 u_hor; uniform vec3 u_mid; uniform vec3 u_zen; uniform vec4 u_sky_sun;\n"
"void main() {\n"
"  float h = clamp(1.0 - v_uv.y * 1.12, 0.0, 1.0);\n"
"  vec3 col = (h < 0.36) ? mix(u_hor, u_mid, h / 0.36) : mix(u_mid, u_zen, (h - 0.36) / 0.64);\n"
"  float sun = exp(-length((v_uv - u_sky_sun.xy) * vec2(1.4, 1.0)) * 5.8) * u_sky_sun.z;\n"
"  col += u_hor * sun * 0.95;\n"
"  o = vec4(col, 1.0);\n"
"}\n";

static const char *g_world_vs =
"#version 300 es\n"
"layout(location=0) in vec3 a_pos;\n"
"layout(location=1) in vec3 a_nrm;\n"
"uniform mat4 u_vp; uniform mat4 u_model;\n"
"out vec3 v_wp; out vec3 v_wn;\n"
"void main() {\n"
"  vec4 wp = u_model * vec4(a_pos, 1.0);\n"
"  v_wp = wp.xyz; v_wn = normalize(mat3(u_model) * a_nrm);\n"
"  vec4 cp = u_vp * wp;\n"
"  gl_Position = cp;\n"
"}\n";

static const char *g_world_fs =
"#version 300 es\n"
"precision highp float;\n"
"in vec3 v_wp; in vec3 v_wn;\n"
"uniform vec4 u_col; uniform vec4 u_params;\n"
"uniform vec4 u_sun; uniform vec4 u_sun_col; uniform vec4 u_fog; uniform vec3 u_cam;\n"
"out vec4 o;\n"
"float hash21(vec2 p) { p = fract(mod(p, 64.0) * vec2(12.34, 45.67)); p += dot(p, p + 19.32); return fract(p.x * p.y); }\n"
"void main() {\n"
"  vec3 N = normalize(v_wn); vec3 L = normalize(u_sun.xyz);\n"
"  vec3 V = normalize(u_cam - v_wp);\n"
"  float ndl = max(dot(N, L), 0.0);\n"
"  float fill = max(dot(N, normalize(vec3(-L.x, 0.55, -L.z))), 0.0) * 0.28;\n"
"  float hemi = N.y * 0.5 + 0.5;\n"
"  float day = clamp(u_sun_col.w, 0.35, 1.40);\n"
"  vec3 amb = mix(vec3(0.26, 0.25, 0.24), vec3(0.58, 0.64, 0.72), hemi) * day;\n"
"  vec3 base = u_col.rgb;\n"
"  if (u_params.w > 0.5) {\n"
"    float n1 = hash21(floor(v_wp.xz * 2.5));\n"
"    float n2 = hash21(floor(v_wp.xz * 0.7));\n"
"    float gx = abs(fract(v_wp.x * 0.5) - 0.5);\n"
"    float gz = abs(fract(v_wp.z * 0.5) - 0.5);\n"
"    float grit = (gx < 0.022 || gz < 0.022) ? 0.90 : 1.0;\n"
"    base *= (0.88 + n1 * 0.16 + n2 * 0.10) * grit;\n"
"  } else if (N.y > 0.85 && base.r < 0.30 && base.b < 0.30) {\n"
"    float n = hash21(floor(v_wp.xz * 4.0));\n"
"    base *= (0.88 + n * 0.24);\n"
"  }\n"
"  vec3 lit = base * (amb + u_sun_col.rgb * (ndl + fill) * u_sun.w) + base * u_params.y;\n"
"  float fogf = clamp(1.0 - exp(-length(u_cam - v_wp) * u_fog.w), 0.0, 1.0);\n"
"  o = vec4(mix(lit, u_fog.rgb, fogf), u_col.a);\n"
"}\n";

static const char *g_st_vs =
"#version 300 es\n"
"layout(location=0) in vec3 a_pos;\n"
"layout(location=1) in vec3 a_nrm;\n"
"layout(location=2) in vec2 a_uv;\n"
"layout(location=3) in vec4 a_col;\n"
"uniform mat4 u_vp; uniform mat4 u_model; uniform vec4 u_tint;\n"
"out vec3 v_wp; out vec3 v_wn; out vec2 v_uv; out vec4 v_col;\n"
"void main() {\n"
"  vec4 wp = u_model * vec4(a_pos, 1.0);\n"
"  v_wp = wp.xyz; v_wn = normalize(mat3(u_model) * a_nrm);\n"
"  v_uv = a_uv; v_col = a_col * u_tint;\n"
"  gl_Position = u_vp * wp;\n"
"}\n";

static const char *g_sk_vs =
"#version 300 es\n"
"layout(location=0) in vec3 a_pos;\n"
"layout(location=1) in vec3 a_nrm;\n"
"layout(location=2) in vec2 a_uv;\n"
"layout(location=3) in uvec4 a_jnt;\n"
"layout(location=4) in vec4 a_wt;\n"
"uniform mat4 u_vp; uniform mat4 u_model; uniform vec4 u_tint;\n"
"uniform mat4 u_bones[64];\n"
"out vec3 v_wp; out vec3 v_wn; out vec2 v_uv; out vec4 v_col;\n"
"void main() {\n"
"  mat4 sk = u_bones[a_jnt.x]*a_wt.x + u_bones[a_jnt.y]*a_wt.y + u_bones[a_jnt.z]*a_wt.z + u_bones[a_jnt.w]*a_wt.w;\n"
"  vec4 wp = u_model * (sk * vec4(a_pos, 1.0));\n"
"  v_wp = wp.xyz; v_wn = normalize(mat3(u_model) * (mat3(sk) * a_nrm));\n"
"  v_uv = a_uv; v_col = u_tint;\n"
"  gl_Position = u_vp * wp;\n"
"}\n";

static const char *g_gltf_fs =
"#version 300 es\n"
"precision mediump float;\n"
"in vec3 v_wp; in vec3 v_wn; in vec2 v_uv; in vec4 v_col;\n"
"uniform sampler2D u_tex;\n"
"uniform vec4 u_sun; uniform vec4 u_sun_col; uniform vec4 u_fog; uniform vec3 u_cam;\n"
"out vec4 o;\n"
"void main() {\n"
"  vec4 tx = texture(u_tex, v_uv);\n"
"  vec3 base = tx.rgb * v_col.rgb;\n"
"  float a = tx.a * v_col.a;\n"
"  if (a < 0.08) discard;\n"
"  vec3 N = normalize(v_wn); vec3 L = normalize(u_sun.xyz);\n"
"  vec3 V = normalize(u_cam - v_wp);\n"
"  float ndl = max(dot(N, L), 0.0);\n"
"  float fill = max(dot(N, normalize(vec3(-L.x, 0.55, -L.z))), 0.0) * 0.26;\n"
"  float hemi = N.y * 0.5 + 0.5;\n"
"  float day = clamp(u_sun_col.w, 0.40, 1.40);\n"
"  vec3 amb = mix(vec3(0.28, 0.27, 0.26), vec3(0.60, 0.64, 0.72), hemi) * day;\n"
"  float rim = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 3.0) * 0.22;\n"
"  vec3 lit = base * (amb + u_sun_col.rgb * (ndl + fill) * u_sun.w) + u_sun_col.rgb * rim;\n"
"  float lum = dot(lit, vec3(0.299, 0.587, 0.114));\n"
"  lit = mix(vec3(lum), lit, 0.88);\n"
"  float fogf = clamp(1.0 - exp(-length(u_cam - v_wp) * u_fog.w), 0.0, 1.0);\n"
"  o = vec4(mix(lit, u_fog.rgb, fogf), a);\n"
"}\n";

static const char *g_ui_vs =
"#version 300 es\n"
"layout(location=0) in vec2 a_pos;\n"
"layout(location=1) in vec2 a_uv;\n"
"layout(location=2) in vec4 a_col;\n"
"layout(location=3) in float a_tex;\n"
"uniform vec2 u_res;\n"
"out vec2 v_uv; out vec4 v_col; out float v_tex;\n"
"void main() {\n"
"  vec2 ndc = vec2(a_pos.x / u_res.x * 2.0 - 1.0, 1.0 - a_pos.y / u_res.y * 2.0);\n"
"  v_uv = a_uv; v_col = a_col; v_tex = a_tex;\n"
"  gl_Position = vec4(ndc, 0.0, 1.0);\n"
"}\n";

static const char *g_ui_fs =
"#version 300 es\n"
"precision mediump float;\n"
"in vec2 v_uv; in vec4 v_col; in float v_tex;\n"
"uniform sampler2D u_tex;\n"
"out vec4 o;\n"
"void main() {\n"
"  if (v_tex > 2.5) {\n"
"    // Smooth hollow ring border (v_uv in [0,1]x[0,1])\n"
"    float d = length(v_uv - vec2(0.5)) * 2.0;\n"
"    float a = smoothstep(1.0, 0.92, d) * smoothstep(0.76, 0.86, d);\n"
"    if (a < 0.01) discard;\n"
"    o = vec4(v_col.rgb, v_col.a * a);\n"
"  } else if (v_tex > 1.5) {\n"
"    // Smooth anti-aliased filled circle\n"
"    float d = length(v_uv - vec2(0.5)) * 2.0;\n"
"    float a = smoothstep(1.0, 0.90, d);\n"
"    if (a < 0.01) discard;\n"
"    o = vec4(v_col.rgb, v_col.a * a);\n"
"  } else if (v_tex > 0.5) {\n"
"    o = vec4(v_col.rgb, v_col.a * texture(u_tex, v_uv).a);\n"
"  } else {\n"
"    o = v_col;\n"
"  }\n"
"}\n";

// Compact 5x7 ASCII font atlas (96x48 RGBA) matching Windows D3D11 UI quads
static const uint8_t g_font5x7[96][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x08,0x2A,0x1C,0x2A,0x08},{0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
    {0x00,0x08,0x14,0x22,0x41},{0x14,0x14,0x14,0x14,0x14},{0x41,0x22,0x14,0x08,0x00},{0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x01,0x01},{0x3E,0x41,0x41,0x51,0x32},
    {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x04,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x7F,0x20,0x18,0x20,0x7F},
    {0x63,0x14,0x08,0x14,0x63},{0x03,0x04,0x78,0x04,0x03},{0x61,0x51,0x49,0x45,0x43},{0x00,0x7F,0x41,0x41,0x00},
    {0x02,0x04,0x08,0x10,0x20},{0x00,0x41,0x41,0x7F,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},
    {0x00,0x01,0x02,0x04,0x00},{0x20,0x54,0x54,0x54,0x78},{0x7F,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x20},
    {0x38,0x44,0x44,0x48,0x7F},{0x38,0x54,0x54,0x54,0x18},{0x08,0x7E,0x09,0x01,0x02},{0x08,0x54,0x54,0x54,0x3C},
    {0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x20,0x40,0x44,0x3D,0x00},{0x7F,0x10,0x28,0x44,0x00},
    {0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
    {0x7C,0x14,0x14,0x14,0x08},{0x08,0x14,0x14,0x18,0x7C},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
    {0x04,0x3F,0x44,0x40,0x20},{0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},
    {0x44,0x28,0x10,0x28,0x44},{0x0C,0x50,0x50,0x50,0x3C},{0x44,0x64,0x54,0x4C,0x44},{0x00,0x08,0x36,0x41,0x00},
    {0x00,0x00,0x7F,0x00,0x00},{0x00,0x41,0x36,0x08,0x00},{0x08,0x04,0x08,0x10,0x08},{0x00,0x00,0x00,0x00,0x00}
};

static GLuint make_font_tex(void) {
    uint8_t px[96 * 48 * 4];
    memset(px, 0, sizeof(px));
    for (int ch = 0; ch < 96; ch++) {
        int gx = (ch % 16) * 6, gy = (ch / 16) * 8;
        for (int col = 0; col < 5; col++) {
            uint8_t bits = g_font5x7[ch][col];
            for (int row = 0; row < 7; row++) {
                if (bits & (1u << row)) {
                    int idx = ((gy + row) * 96 + (gx + col)) * 4;
                    px[idx]=px[idx+1]=px[idx+2]=px[idx+3]=255;
                }
            }
        }
    }
    GLuint t = 0; glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 96, 48, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return t;
}

static GMesh make_mesh(const PVert *v, int nv, const uint16_t *ix, int ni) {
    GMesh m = {0};
    glGenVertexArrays(1, &m.vao);
    glBindVertexArray(m.vao);
    glGenBuffers(1, &m.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, nv * (GLsizeiptr)sizeof(PVert), v, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(PVert), (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(PVert), (void*)12);
    glGenBuffers(1, &m.ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, ni * (GLsizeiptr)sizeof(uint16_t), ix, GL_STATIC_DRAW);
    m.count = ni;
    glBindVertexArray(0);
    return m;
}

static void build_primitives(void) {
    // Box
    static const PVert bv[24] = {
        {-0.5f,-0.5f, 0.5f, 0,0,1},{ 0.5f,-0.5f, 0.5f, 0,0,1},{ 0.5f, 0.5f, 0.5f, 0,0,1},{-0.5f, 0.5f, 0.5f, 0,0,1},
        { 0.5f,-0.5f,-0.5f, 0,0,-1},{-0.5f,-0.5f,-0.5f, 0,0,-1},{-0.5f, 0.5f,-0.5f, 0,0,-1},{ 0.5f, 0.5f,-0.5f, 0,0,-1},
        {-0.5f, 0.5f, 0.5f, 0,1,0},{ 0.5f, 0.5f, 0.5f, 0,1,0},{ 0.5f, 0.5f,-0.5f, 0,1,0},{-0.5f, 0.5f,-0.5f, 0,1,0},
        {-0.5f,-0.5f,-0.5f, 0,-1,0},{ 0.5f,-0.5f,-0.5f, 0,-1,0},{ 0.5f,-0.5f, 0.5f, 0,-1,0},{-0.5f,-0.5f, 0.5f, 0,-1,0},
        { 0.5f,-0.5f, 0.5f, 1,0,0},{ 0.5f,-0.5f,-0.5f, 1,0,0},{ 0.5f, 0.5f,-0.5f, 1,0,0},{ 0.5f, 0.5f, 0.5f, 1,0,0},
        {-0.5f,-0.5f,-0.5f,-1,0,0},{-0.5f,-0.5f, 0.5f,-1,0,0},{-0.5f, 0.5f, 0.5f,-1,0,0},{-0.5f, 0.5f,-0.5f,-1,0,0}
    };
    uint16_t bi[36];
    for (int f=0;f<6;f++) { int o=f*4; bi[f*6+0]=o; bi[f*6+1]=o+1; bi[f*6+2]=o+2; bi[f*6+3]=o; bi[f*6+4]=o+2; bi[f*6+5]=o+3; }
    g_meshes[ASH_MESH_BOX] = make_mesh(bv, 24, bi, 36);

    // Plane
    static const PVert pv[4] = { {-0.5f,0,0.5f,0,1,0},{0.5f,0,0.5f,0,1,0},{0.5f,0,-0.5f,0,1,0},{-0.5f,0,-0.5f,0,1,0} };
    static const uint16_t pi[6] = { 0,1,2, 0,2,3 };
    g_meshes[ASH_MESH_PLANE] = make_mesh(pv, 4, pi, 6);

    // Cylinder (12 seg)
    PVert cv[24]; uint16_t ci[72];
    for (int s=0;s<12;s++) {
        float a = s * 6.2831853f / 12.0f, x = cosf(a)*0.5f, z = sinf(a)*0.5f;
        cv[s*2]   = (PVert){ x, -0.5f, z, x*2, 0, z*2 };
        cv[s*2+1] = (PVert){ x,  0.5f, z, x*2, 0, z*2 };
        int n = (s+1)%12;
        ci[s*6+0]=s*2; ci[s*6+1]=n*2; ci[s*6+2]=n*2+1;
        ci[s*6+3]=s*2; ci[s*6+4]=n*2+1; ci[s*6+5]=s*2+1;
    }
    g_meshes[ASH_MESH_CYLINDER] = make_mesh(cv, 24, ci, 72);

    // Cone (12 seg)
    PVert kv[13]; uint16_t ki[36];
    kv[12] = (PVert){0, 0.5f, 0, 0, 1, 0};
    for (int s=0;s<12;s++) {
        float a = s * 6.2831853f / 12.0f, x = cosf(a)*0.5f, z = sinf(a)*0.5f;
        kv[s] = (PVert){ x, -0.5f, z, x*2, 0.4f, z*2 };
        int n = (s+1)%12;
        ki[s*3+0]=s; ki[s*3+1]=n; ki[s*3+2]=12;
    }
    g_meshes[ASH_MESH_CONE] = make_mesh(kv, 13, ki, 36);

    // Low-poly Sphere (8x6)
    PVert sv[64]; uint16_t si[384]; int vn=0, in=0;
    for (int r=0;r<=5;r++) {
        float phi = r * 3.1415926f / 5.0f;
        for (int c=0;c<8;c++) {
            float th = c * 6.2831853f / 8.0f;
            float x = sinf(phi)*cosf(th), y = cosf(phi), z = sinf(phi)*sinf(th);
            sv[vn++] = (PVert){ x*0.5f, y*0.5f, z*0.5f, x, y, z };
        }
    }
    for (int r=0;r<5;r++) for (int c=0;c<8;c++) {
        int a=r*8+c, b=r*8+(c+1)%8, d=(r+1)*8+c, e=(r+1)*8+(c+1)%8;
        si[in++]=a; si[in++]=b; si[in++]=e; si[in++]=a; si[in++]=e; si[in++]=d;
    }
    g_meshes[ASH_MESH_SPHERE] = make_mesh(sv, vn, si, in);
}

int32_t ashwood_gles_init(ANativeWindow *win, AAssetManager *mgr, int *out_w, int *out_h) {
    g_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(g_dpy, NULL, NULL);
    const EGLint attribs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_DEPTH_SIZE, 24, EGL_NONE
    };
    EGLConfig cfg; EGLint ncfg = 0;
    eglChooseConfig(g_dpy, attribs, &cfg, 1, &ncfg);
    const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    g_ctx = eglCreateContext(g_dpy, cfg, EGL_NO_CONTEXT, ctx_attr);
    g_surf = eglCreateWindowSurface(g_dpy, cfg, win, NULL);
    if (!eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) { LOGE("eglMakeCurrent failed"); return 0; }
    eglQuerySurface(g_dpy, g_surf, EGL_WIDTH, &g_w);
    eglQuerySurface(g_dpy, g_surf, EGL_HEIGHT, &g_h);
    if (out_w) *out_w = g_w;
    if (out_h) *out_h = g_h;
    eglSwapInterval(g_dpy, 1);

    g_prog_sky   = link_prog(g_sky_vs, g_sky_fs);
    g_prog_world = link_prog(g_world_vs, g_world_fs);
    g_prog_st    = link_prog(g_st_vs, g_gltf_fs);
    g_prog_sk    = link_prog(g_sk_vs, g_gltf_fs);
    g_prog_ui    = link_prog(g_ui_vs, g_ui_fs);

    lw_vp=glGetUniformLocation(g_prog_world,"u_vp"); lw_model=glGetUniformLocation(g_prog_world,"u_model");
    lw_col=glGetUniformLocation(g_prog_world,"u_col"); lw_params=glGetUniformLocation(g_prog_world,"u_params");
    lw_sun=glGetUniformLocation(g_prog_world,"u_sun"); lw_sun_col=glGetUniformLocation(g_prog_world,"u_sun_col");
    lw_fog=glGetUniformLocation(g_prog_world,"u_fog"); lw_cam=glGetUniformLocation(g_prog_world,"u_cam");

    ls_vp=glGetUniformLocation(g_prog_st,"u_vp"); ls_model=glGetUniformLocation(g_prog_st,"u_model");
    ls_tint=glGetUniformLocation(g_prog_st,"u_tint"); ls_tex=glGetUniformLocation(g_prog_st,"u_tex");
    ls_sun=glGetUniformLocation(g_prog_st,"u_sun"); ls_sun_col=glGetUniformLocation(g_prog_st,"u_sun_col");
    ls_fog=glGetUniformLocation(g_prog_st,"u_fog"); ls_cam=glGetUniformLocation(g_prog_st,"u_cam");

    lk_vp=glGetUniformLocation(g_prog_sk,"u_vp"); lk_model=glGetUniformLocation(g_prog_sk,"u_model");
    lk_tint=glGetUniformLocation(g_prog_sk,"u_tint"); lk_bones=glGetUniformLocation(g_prog_sk,"u_bones");
    lk_tex=glGetUniformLocation(g_prog_sk,"u_tex"); lk_sun=glGetUniformLocation(g_prog_sk,"u_sun");
    lk_sun_col=glGetUniformLocation(g_prog_sk,"u_sun_col"); lk_fog=glGetUniformLocation(g_prog_sk,"u_fog"); lk_cam=glGetUniformLocation(g_prog_sk,"u_cam");

    lsky_hor=glGetUniformLocation(g_prog_sky,"u_hor"); lsky_mid=glGetUniformLocation(g_prog_sky,"u_mid");
    lsky_zen=glGetUniformLocation(g_prog_sky,"u_zen"); lsky_sun=glGetUniformLocation(g_prog_sky,"u_sky_sun");

    lu_res=glGetUniformLocation(g_prog_ui,"u_res"); lu_tex=glGetUniformLocation(g_prog_ui,"u_tex");

    glGenVertexArrays(1, &g_sky_vao);
    glGenVertexArrays(1, &g_ui_vao);
    glGenBuffers(1, &g_ui_vbo);
    glBindVertexArray(g_ui_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_ui_vbo);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 36, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 36, (void*)8);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 36, (void*)16);
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, 36, (void*)32);
    glBindVertexArray(0);

    g_font_tex = make_font_tex();
    build_primitives();
    ashwood_gles_gltf_load_all(mgr);
    LOGI("GLES3 ready %dx%d models=%u", g_w, g_h, ashwood_gles_gltf_count());
    return 1;
}

void ashwood_gles_render_frame(
    const AshwoodFrameCB *f,
    const AshwoodInstance *insts, uint32_t ic,
    const AshwoodModelDraw *mods, uint32_t mc,
    const AshwoodUIQuad *quads, uint32_t qc)
{
    if (g_dpy == EGL_NO_DISPLAY || g_surf == EGL_NO_SURFACE) return;
    glViewport(0, 0, g_w, g_h);
    glClearColor(0.08f, 0.10f, 0.15f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // 1. Dynamic 1.5-Hour Day/Night Sky Dome (packed into flash_pos=hor, flash_col=mid, viewport=zen)
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glUseProgram(g_prog_sky);
    glUniform3fv(lsky_hor, 1, f->flash_pos);
    glUniform3fv(lsky_mid, 1, f->flash_col);
    glUniform3fv(lsky_zen, 1, f->viewport);
    float sky_sun[4] = { 0.65f, 0.32f + (1.0f - f->sun_dir[1]) * 0.28f, f->flash_pos[3], 0.0f };
    glUniform4fv(lsky_sun, 1, sky_sun);
    glBindVertexArray(g_sky_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // 2. 3D World Primitives
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glUseProgram(g_prog_world);
    glUniformMatrix4fv(lw_vp, 1, GL_FALSE, f->view_proj);
    glUniform4fv(lw_sun, 1, f->sun_dir);
    glUniform4fv(lw_sun_col, 1, f->sun_color);
    glUniform4fv(lw_fog, 1, f->fog_color);
    glUniform3fv(lw_cam, 1, f->cam_pos);
    for (uint32_t i = 0; i < ic; i++) {
        uint32_t mid = (uint32_t)insts[i].params[2];
        if (mid >= ASH_MESH_COUNT) mid = 0;
        glUniformMatrix4fv(lw_model, 1, GL_FALSE, insts[i].model);
        glUniform4fv(lw_col, 1, insts[i].color);
        glUniform4fv(lw_params, 1, insts[i].params);
        glBindVertexArray(g_meshes[mid].vao);
        glDrawElements(GL_TRIANGLES, g_meshes[mid].count, GL_UNSIGNED_SHORT, 0);
    }

    // 3. Real CC0 GLB Models (Static + GPU Skinned)
    glUseProgram(g_prog_st);
    glUniform1i(ls_tex, 0);
    glUniform4fv(ls_sun, 1, f->sun_dir);
    glUniform4fv(ls_sun_col, 1, f->sun_color);
    glUniform4fv(ls_fog, 1, f->fog_color);
    glUniform3fv(ls_cam, 1, f->cam_pos);
    glUseProgram(g_prog_sk);
    glUniform1i(lk_tex, 0);
    glUniform4fv(lk_sun, 1, f->sun_dir);
    glUniform4fv(lk_sun_col, 1, f->sun_color);
    glUniform4fv(lk_fog, 1, f->fog_color);
    glUniform3fv(lk_cam, 1, f->cam_pos);
    uint32_t dc = 0;
    ashwood_gles_gltf_draw_all(g_prog_st, g_prog_sk, ls_vp, ls_model, ls_tint, lk_vp, lk_model, lk_tint, lk_bones, f->view_proj, mods, mc, &dc);

    // 4. 2D UI + Touch Controls Overlay
    if (qc > 0) {
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        static float ui_verts[2048 * 6 * 9];
        uint32_t nq = (qc > 2048) ? 2048 : qc;
        int k = 0;
        for (uint32_t i = 0; i < nq; i++) {
            const AshwoodUIQuad *q = &quads[i];
            float r = (q->rgba & 255u) / 255.0f;
            float g = ((q->rgba >> 8) & 255u) / 255.0f;
            float b = ((q->rgba >> 16) & 255u) / 255.0f;
            float a = ((q->rgba >> 24) & 255u) / 255.0f;
            float tx = (float)q->textured;
            float x0 = q->x, y0 = q->y, x1 = q->x + q->w, y1 = q->y + q->h;
            float u0 = (q->textured >= 2u) ? 0.0f : q->u0;
            float v0 = (q->textured >= 2u) ? 0.0f : q->v0;
            float u1 = (q->textured >= 2u) ? 1.0f : q->u1;
            float v1 = (q->textured >= 2u) ? 1.0f : q->v1;
            float cs[6][4] = { {x0,y0,u0,v0},{x1,y0,u1,v0},{x1,y1,u1,v1},
                               {x0,y0,u0,v0},{x1,y1,u1,v1},{x0,y1,u0,v1} };
            for (int c=0;c<6;c++) {
                ui_verts[k++]=cs[c][0]; ui_verts[k++]=cs[c][1]; ui_verts[k++]=cs[c][2]; ui_verts[k++]=cs[c][3];
                ui_verts[k++]=r; ui_verts[k++]=g; ui_verts[k++]=b; ui_verts[k++]=a; ui_verts[k++]=tx;
            }
        }
        glUseProgram(g_prog_ui);
        glUniform2f(lu_res, (float)g_w, (float)g_h);
        glUniform1i(lu_tex, 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, g_font_tex);
        glBindVertexArray(g_ui_vao);
        glBindBuffer(GL_ARRAY_BUFFER, g_ui_vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(k * sizeof(float)), ui_verts, GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(nq * 6));
    }

    eglSwapBuffers(g_dpy, g_surf);
}

void ashwood_gles_shutdown(void) {
    if (g_dpy != EGL_NO_DISPLAY) {
        eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (g_surf != EGL_NO_SURFACE) eglDestroySurface(g_dpy, g_surf);
        if (g_ctx != EGL_NO_CONTEXT) eglDestroyContext(g_dpy, g_ctx);
        eglTerminate(g_dpy);
    }
    g_dpy = EGL_NO_DISPLAY; g_surf = EGL_NO_SURFACE; g_ctx = EGL_NO_CONTEXT;
}
