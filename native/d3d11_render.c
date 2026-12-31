// Genuine Direct3D 11 3D Renderer (C23 + COBJMACROS + HLSL SM 5.0).
// Features: Flip-discard sRGB RTV, Reverse-Z D32_FLOAT hardware depth buffer,
// procedural dusk apocalypse sky dome, real GLB static + GPU skeletal-skinned
// textured meshes (cgltf.h + stb_image.h), instanced primitives, dynamic muzzle
// flash light, exponential fog, crisp UI + bitmap font pass, F12 BMP screenshot
// capture, window resize, and device-lost recovery.
#include "ashwood_native.h"

#ifdef _WIN32
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d3dcompiler.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COM_RELEASE(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)
#define MAX_INST_CAP  4096u
#define MAX_UI_CAP    2048u

typedef struct AshVertex {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
} AshVertex;

typedef struct MeshGPU {
    ID3D11Buffer *vb;
    ID3D11Buffer *ib;
    UINT          index_count;
} MeshGPU;

static ID3D11Device           *g_dev = NULL;
static ID3D11DeviceContext    *g_ctx = NULL;
static IDXGISwapChain1        *g_sc  = NULL;
static ID3D11RenderTargetView *g_rtv = NULL;
static ID3D11Texture2D        *g_ds_tex = NULL;
static ID3D11DepthStencilView *g_dsv = NULL;

// Procedural instanced world shaders
static ID3D11VertexShader     *g_wvs = NULL;
static ID3D11PixelShader      *g_wps = NULL;
static ID3D11InputLayout      *g_wlayout = NULL;
static ID3D11Buffer           *g_frame_cb = NULL;
static ID3D11Buffer           *g_inst_buf = NULL;
static ID3D11ShaderResourceView *g_inst_srv = NULL;

// Real GLTF textured static & GPU skeletal-skinned shaders
static ID3D11VertexShader     *g_gvs_st = NULL;
static ID3D11VertexShader     *g_gvs_sk = NULL;
static ID3D11PixelShader      *g_gps    = NULL;
static ID3D11InputLayout      *g_glay_st = NULL;
static ID3D11InputLayout      *g_glay_sk = NULL;
static ID3D11Buffer           *g_cb_model = NULL;
static ID3D11Buffer           *g_cb_bones = NULL;
static ID3D11SamplerState     *g_tex_samp = NULL;

// Procedural dusk sky dome pass
static ID3D11VertexShader     *g_sky_vs = NULL;
static ID3D11PixelShader      *g_sky_ps = NULL;

// 2D UI & bitmap font pass
static ID3D11VertexShader     *g_uvs = NULL;
static ID3D11PixelShader      *g_ups = NULL;
static ID3D11Buffer           *g_ui_buf = NULL;
static ID3D11ShaderResourceView *g_ui_srv = NULL;
static ID3D11Buffer           *g_ui_cb = NULL;
static ID3D11Texture2D        *g_font_tex = NULL;
static ID3D11ShaderResourceView *g_font_srv = NULL;
static ID3D11SamplerState     *g_font_samp = NULL;

static ID3D11RasterizerState   *g_rs_3d = NULL;
static ID3D11RasterizerState   *g_rs_ui = NULL;
static ID3D11DepthStencilState *g_dss_3d = NULL;
static ID3D11DepthStencilState *g_dss_ui = NULL;
static ID3D11BlendState        *g_bs_opaque = NULL;
static ID3D11BlendState        *g_bs_alpha = NULL;

static MeshGPU  g_meshes[ASH_MESH_COUNT];
static uint32_t g_w = 1280, g_h = 720;
static HWND     g_hwnd = NULL;
static uint32_t g_last_draws = 0;
static uint32_t g_loaded_models = 0;
static int      g_want_shot = 0;
static uint32_t g_shot_idx = 0;

// ---------------------------------------------------------------------------
// HLSL SM 5.0 Shaders
// ---------------------------------------------------------------------------
static const char *g_hlsl_sky =
"struct VSOut { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; };\n"
"VSOut vs_main(uint vid : SV_VertexID) {\n"
"    float2 p = float2((vid == 1) ? 3.0 : -1.0, (vid == 2) ? 3.0 : -1.0);\n"
"    VSOut o; o.pos = float4(p, 0.0, 1.0); o.uv = float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);\n"
"    return o;\n"
"}\n"
"float4 ps_main(VSOut i) : SV_TARGET {\n"
"    float h = saturate(1.0 - i.uv.y * 1.12);\n"
"    float3 horizon = float3(0.56, 0.27, 0.16);\n"
"    float3 mid     = float3(0.15, 0.19, 0.28);\n"
"    float3 zenith  = float3(0.05, 0.08, 0.16);\n"
"    float3 col = (h < 0.34) ? lerp(horizon, mid, h / 0.34) : lerp(mid, zenith, (h - 0.34) / 0.66);\n"
"    float sun = exp(-length((i.uv - float2(0.66, 0.32)) * float2(1.5, 1.0)) * 6.5);\n"
"    col += float3(1.0, 0.60, 0.26) * sun * 0.78;\n"
"    float haze = exp(-abs(i.uv.y - 0.56) * 8.0) * 0.14;\n"
"    col += float3(0.65, 0.34, 0.20) * haze;\n"
"    return float4(col, 1.0);\n"
"}\n";

static const char *g_hlsl_world =
"cbuffer FrameCB : register(b0) {\n"
"    float4x4 u_vp;\n"
"    float4 u_cam_pos; float4 u_sun_dir; float4 u_sun_col; float4 u_fog_col;\n"
"    float4 u_flash_pos; float4 u_flash_col; float4 u_viewport;\n"
"};\n"
"struct Inst { float4x4 model; float4 color; float4 params; };\n"
"StructuredBuffer<Inst> g_inst : register(t0);\n"
"struct VSIn { float3 pos : POSITION; float3 nrm : NORMAL; float2 uv : TEXCOORD0; uint iid : SV_InstanceID; };\n"
"struct VSOut { float4 pos : SV_POSITION; float3 wpos : TEXCOORD0; float3 wnrm : TEXCOORD1; float2 uv : TEXCOORD2; float4 col : COLOR0; float4 prm : COLOR1; };\n"
"VSOut vs_main(VSIn i) {\n"
"    Inst ins = g_inst[i.iid];\n"
"    float4 wp = mul(ins.model, float4(i.pos, 1.0));\n"
"    VSOut o;\n"
"    o.pos = mul(u_vp, wp);\n"
"    o.wpos = wp.xyz;\n"
"    o.wnrm = normalize(mul((float3x3)ins.model, i.nrm));\n"
"    o.uv = i.uv; o.col = ins.color; o.prm = ins.params;\n"
"    return o;\n"
"}\n"
"float4 ps_main(VSOut i) : SV_TARGET {\n"
"    float3 N = normalize(i.wnrm);\n"
"    float3 L = normalize(u_sun_dir.xyz);\n"
"    float3 V = normalize(u_cam_pos.xyz - i.wpos);\n"
"    float ndl = max(dot(N, L), 0.0);\n"
"    float hemi = N.y * 0.5 + 0.5;\n"
"    float3 amb = lerp(float3(0.08, 0.06, 0.05), float3(0.28, 0.30, 0.38), hemi) * u_sun_col.w;\n"
"    float3 diff = u_sun_col.rgb * (ndl * u_sun_dir.w);\n"
"    float3 H = normalize(L + V);\n"
"    float rough = clamp(i.prm.x, 0.12, 1.0);\n"
"    float spec = pow(max(dot(N, H), 0.0), lerp(72.0, 6.0, rough)) * (1.0 - rough * 0.85) * 0.35 * ndl;\n"
"    float3 base = i.col.rgb;\n"
"    if (i.prm.w > 0.5 && i.prm.w < 1.5) {\n"
"        float gx = abs(frac(i.wpos.x * 0.5) - 0.5);\n"
"        float gz = abs(frac(i.wpos.z * 0.5) - 0.5);\n"
"        float grit = (gx < 0.025 || gz < 0.025) ? 0.84 : 1.0;\n"
"        float tile = (fmod(floor(i.wpos.x * 0.25) + floor(i.wpos.z * 0.25), 2.0) == 0.0) ? 0.90 : 1.10;\n"
"        float macro = 0.94 + 0.06 * sin(i.wpos.x * 0.17) * cos(i.wpos.z * 0.19);\n"
"        base *= grit * tile * macro;\n"
"    }\n"
"    float3 toF = u_flash_pos.xyz - i.wpos;\n"
"    float distF = length(toF);\n"
"    float att = saturate(1.0 - distF / max(u_flash_col.w, 0.1));\n"
"    float3 flash = u_flash_col.rgb * (u_flash_pos.w * att * att * (0.25 + 0.75 * max(dot(N, toF / max(distF, 0.001)), 0.0)));\n"
"    float3 lit = base * (amb + diff + flash) + u_sun_col.rgb * spec + base * i.prm.y;\n"
"    float fogf = saturate(1.0 - exp(-length(u_cam_pos.xyz - i.wpos) * u_fog_col.w));\n"
"    return float4(lerp(lit, u_fog_col.rgb, fogf), i.col.a);\n"
"}\n";

static const char *g_hlsl_gltf =
"cbuffer FrameCB : register(b0) {\n"
"    float4x4 u_vp;\n"
"    float4 u_cam_pos; float4 u_sun_dir; float4 u_sun_col; float4 u_fog_col;\n"
"    float4 u_flash_pos; float4 u_flash_col; float4 u_viewport;\n"
"};\n"
"cbuffer ModelCB : register(b1) {\n"
"    float4x4 u_model;\n"
"    float4 u_tint;\n"
"    float4 u_mparams;\n"
"};\n"
"cbuffer BonesCB : register(b2) {\n"
"    float4x4 u_bones[64];\n"
"};\n"
"Texture2D g_tex : register(t0);\n"
"SamplerState g_samp : register(s0);\n"
"struct VSStatic { float3 pos : POSITION; float3 nrm : NORMAL; float2 uv : TEXCOORD0; float4 col : COLOR0; };\n"
"struct VSSkin   { float3 pos : POSITION; float3 nrm : NORMAL; float2 uv : TEXCOORD0; uint4 jnt : BLENDINDICES; float4 wt : BLENDWEIGHT; };\n"
"struct VSOut    { float4 pos : SV_POSITION; float3 wpos : TEXCOORD0; float3 wnrm : TEXCOORD1; float2 uv : TEXCOORD2; float4 col : COLOR0; };\n"
"VSOut vs_static(VSStatic i) {\n"
"    float4 wp = mul(u_model, float4(i.pos, 1.0));\n"
"    VSOut o;\n"
"    o.pos = mul(u_vp, wp);\n"
"    o.wpos = wp.xyz;\n"
"    o.wnrm = normalize(mul((float3x3)u_model, i.nrm));\n"
"    o.uv = i.uv; o.col = i.col * u_tint;\n"
"    return o;\n"
"}\n"
"VSOut vs_skinned(VSSkin i) {\n"
"    float4x4 skin = u_bones[i.jnt.x] * i.wt.x + u_bones[i.jnt.y] * i.wt.y + u_bones[i.jnt.z] * i.wt.z + u_bones[i.jnt.w] * i.wt.w;\n"
"    float4 lp = mul(skin, float4(i.pos, 1.0));\n"
"    float3 ln = mul((float3x3)skin, i.nrm);\n"
"    float4 wp = mul(u_model, lp);\n"
"    VSOut o;\n"
"    o.pos = mul(u_vp, wp);\n"
"    o.wpos = wp.xyz;\n"
"    o.wnrm = normalize(mul((float3x3)u_model, ln));\n"
"    o.uv = i.uv; o.col = u_tint;\n"
"    return o;\n"
"}\n"
"float4 ps_lit(VSOut i) : SV_TARGET {\n"
"    float4 texel = g_tex.Sample(g_samp, i.uv);\n"
"    float3 base = texel.rgb * i.col.rgb;\n"
"    float alpha = texel.a * i.col.a;\n"
"    if (alpha < 0.08) discard;\n"
"    float3 N = normalize(i.wnrm);\n"
"    float3 L = normalize(u_sun_dir.xyz);\n"
"    float3 V = normalize(u_cam_pos.xyz - i.wpos);\n"
"    float ndl = max(dot(N, L), 0.0);\n"
"    float hemi = N.y * 0.5 + 0.5;\n"
"    float3 amb = lerp(float3(0.11, 0.09, 0.08), float3(0.34, 0.36, 0.44), hemi) * u_sun_col.w;\n"
"    float3 diff = u_sun_col.rgb * (ndl * u_sun_dir.w);\n"
"    float3 H = normalize(L + V);\n"
"    float rough = clamp(u_mparams.x, 0.15, 1.0);\n"
"    float spec = pow(max(dot(N, H), 0.0), lerp(64.0, 6.0, rough)) * (1.0 - rough * 0.85) * 0.32 * ndl;\n"
"    float3 toF = u_flash_pos.xyz - i.wpos;\n"
"    float distF = length(toF);\n"
"    float att = saturate(1.0 - distF / max(u_flash_col.w, 0.1));\n"
"    float3 flash = u_flash_col.rgb * (u_flash_pos.w * att * att * (0.3 + 0.7 * max(dot(N, toF / max(distF, 0.001)), 0.0)));\n"
"    float rim = pow(1.0 - saturate(dot(N, V)), 3.2) * 0.22 * (0.4 + 0.6 * hemi);\n"
"    float3 rim_col = float3(0.95, 0.72, 0.50) * rim;\n"
"    float3 lit = base * (amb + diff + flash) + u_sun_col.rgb * spec + rim_col;\n"
"    float fogf = saturate(1.0 - exp(-length(u_cam_pos.xyz - i.wpos) * u_fog_col.w));\n"
"    return float4(lerp(lit, u_fog_col.rgb, fogf), alpha);\n"
"}\n";

static const char *g_hlsl_ui =
"cbuffer UICB : register(b0) { float4 u_vp; };\n"
"struct UIQ { float2 pos; float2 sz; float4 uv; uint rgba; uint tex; uint p0; uint p1; };\n"
"StructuredBuffer<UIQ> g_q : register(t0);\n"
"Texture2D g_font : register(t1);\n"
"SamplerState g_samp : register(s0);\n"
"struct VSOut { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; float4 col : COLOR0; uint tex : TEXCOORD1; };\n"
"VSOut vs_main(uint vid : SV_VertexID, uint iid : SV_InstanceID) {\n"
"    UIQ q = g_q[iid];\n"
"    float2 c = float2((vid == 1 || vid == 2 || vid == 4) ? 1.0 : 0.0,\n"
"                      (vid == 2 || vid == 4 || vid == 5) ? 1.0 : 0.0);\n"
"    float2 px = q.pos + q.sz * c;\n"
"    float2 ndc = float2(px.x * u_vp.z * 2.0 - 1.0, 1.0 - px.y * u_vp.w * 2.0);\n"
"    float4 col = float4((q.rgba & 255u) / 255.0, ((q.rgba >> 8) & 255u) / 255.0,\n"
"                        ((q.rgba >> 16) & 255u) / 255.0, ((q.rgba >> 24) & 255u) / 255.0);\n"
"    col.rgb = pow(max(col.rgb, 0.0), 2.2);\n"
"    VSOut o; o.pos = float4(ndc, 0.0, 1.0); o.uv = lerp(q.uv.xy, q.uv.zw, c); o.col = col; o.tex = q.tex;\n"
"    return o;\n"
"}\n"
"float4 ps_main(VSOut i) : SV_TARGET {\n"
"    if (i.tex != 0u) return float4(i.col.rgb, i.col.a * g_font.Sample(g_samp, i.uv).a);\n"
"    return i.col;\n"
"}\n";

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
    {0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x20,0x40,0x44,0x3D,0x00},{0x00,0x7F,0x10,0x28,0x44},
    {0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
    {0x7C,0x14,0x14,0x14,0x08},{0x08,0x14,0x14,0x18,0x7C},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
    {0x04,0x3F,0x44,0x40,0x20},{0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},
    {0x44,0x28,0x10,0x28,0x44},{0x0C,0x50,0x50,0x50,0x3C},{0x44,0x64,0x54,0x4C,0x44},{0x00,0x08,0x36,0x41,0x00},
    {0x00,0x00,0x7F,0x00,0x00},{0x00,0x41,0x36,0x08,0x00},{0x08,0x08,0x2A,0x1C,0x08},{0x00,0x00,0x00,0x00,0x00},
};

static void upload_mesh(uint32_t id, const AshVertex *verts, uint32_t vc, const uint32_t *idx, uint32_t ic) {
    D3D11_BUFFER_DESC bd; memset(&bd, 0, sizeof(bd));
    D3D11_SUBRESOURCE_DATA sd; memset(&sd, 0, sizeof(sd));
    bd.ByteWidth = vc * sizeof(AshVertex); bd.Usage = D3D11_USAGE_IMMUTABLE; bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    sd.pSysMem = verts; ID3D11Device_CreateBuffer(g_dev, &bd, &sd, &g_meshes[id].vb);
    memset(&bd, 0, sizeof(bd)); memset(&sd, 0, sizeof(sd));
    bd.ByteWidth = ic * sizeof(uint32_t); bd.Usage = D3D11_USAGE_IMMUTABLE; bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    sd.pSysMem = idx; ID3D11Device_CreateBuffer(g_dev, &bd, &sd, &g_meshes[id].ib);
    g_meshes[id].index_count = ic;
}

static void build_meshes(void) {
    static const AshVertex bv[24] = {
        {-0.5f,-0.5f, 0.5f, 0,0,1, 0,1}, { 0.5f,-0.5f, 0.5f, 0,0,1, 1,1}, { 0.5f, 0.5f, 0.5f, 0,0,1, 1,0}, {-0.5f, 0.5f, 0.5f, 0,0,1, 0,0},
        { 0.5f,-0.5f,-0.5f, 0,0,-1, 0,1}, {-0.5f,-0.5f,-0.5f, 0,0,-1, 1,1}, {-0.5f, 0.5f,-0.5f, 0,0,-1, 1,0}, { 0.5f, 0.5f,-0.5f, 0,0,-1, 0,0},
        { 0.5f,-0.5f, 0.5f, 1,0,0, 0,1}, { 0.5f,-0.5f,-0.5f, 1,0,0, 1,1}, { 0.5f, 0.5f,-0.5f, 1,0,0, 1,0}, { 0.5f, 0.5f, 0.5f, 1,0,0, 0,0},
        {-0.5f,-0.5f,-0.5f,-1,0,0, 0,1}, {-0.5f,-0.5f, 0.5f,-1,0,0, 1,1}, {-0.5f, 0.5f, 0.5f,-1,0,0, 1,0}, {-0.5f, 0.5f,-0.5f,-1,0,0, 0,0},
        {-0.5f, 0.5f, 0.5f, 0,1,0, 0,1}, { 0.5f, 0.5f, 0.5f, 0,1,0, 1,1}, { 0.5f, 0.5f,-0.5f, 0,1,0, 1,0}, {-0.5f, 0.5f,-0.5f, 0,1,0, 0,0},
        {-0.5f,-0.5f,-0.5f, 0,-1,0, 0,1}, { 0.5f,-0.5f,-0.5f, 0,-1,0, 1,1}, { 0.5f,-0.5f, 0.5f, 0,-1,0, 1,0}, {-0.5f,-0.5f, 0.5f, 0,-1,0, 0,0},
    };
    uint32_t bi[36];
    for (uint32_t f=0; f<6; f++) { uint32_t o=f*4, k=f*6; bi[k]=o; bi[k+1]=o+2; bi[k+2]=o+1; bi[k+3]=o; bi[k+4]=o+3; bi[k+5]=o+2; }
    upload_mesh(ASH_MESH_BOX, bv, 24, bi, 36);

    const int cs = 12; AshVertex cv[64]; uint32_t ci[160], vc=0, ic=0;
    for (int i=0;i<cs;i++) {
        float a0=i*6.2831853f/cs, a1=(i+1)*6.2831853f/cs;
        float c0=cosf(a0), s0=sinf(a0), c1=cosf(a1), s1=sinf(a1); uint32_t b=vc;
        cv[vc++]=(AshVertex){c0*0.5f,-0.5f,s0*0.5f,c0,0,s0,0,1}; cv[vc++]=(AshVertex){c1*0.5f,-0.5f,s1*0.5f,c1,0,s1,1,1};
        cv[vc++]=(AshVertex){c1*0.5f, 0.5f,s1*0.5f,c1,0,s1,1,0}; cv[vc++]=(AshVertex){c0*0.5f, 0.5f,s0*0.5f,c0,0,s0,0,0};
        ci[ic++]=b; ci[ic++]=b+1; ci[ic++]=b+2; ci[ic++]=b; ci[ic++]=b+2; ci[ic++]=b+3;
    }
    uint32_t tc=vc; cv[vc++]=(AshVertex){0,0.5f,0,0,1,0,0.5f,0.5f};
    for (int i=0;i<cs;i++) { float a0=i*6.2831853f/cs; cv[vc++]=(AshVertex){cosf(a0)*0.5f,0.5f,sinf(a0)*0.5f,0,1,0,0,0}; }
    for (int i=0;i<cs;i++) { uint32_t n=(uint32_t)((i+1)%cs); ci[ic++]=tc; ci[ic++]=tc+1+n; ci[ic++]=tc+1+(uint32_t)i; }
    upload_mesh(ASH_MESH_CYLINDER, cv, vc, ci, ic);

    const int rings=8, sl=12; AshVertex sv[117]; uint32_t si[576]; vc=0; ic=0;
    for (int r=0;r<=rings;r++) { float v=(float)r/rings, phi=v*3.1415927f, y=cosf(phi), rr=sinf(phi);
        for (int s=0;s<=sl;s++) { float u=(float)s/sl, th=u*6.2831853f, x=rr*cosf(th), z=rr*sinf(th);
            sv[vc++]=(AshVertex){x*0.5f,y*0.5f,z*0.5f,x,y,z,u,v}; } }
    for (int r=0;r<rings;r++) for (int s=0;s<sl;s++) {
        uint32_t a=(uint32_t)(r*(sl+1)+s), b=a+1, c=a+(sl+1), d=c+1;
        si[ic++]=a; si[ic++]=b; si[ic++]=c; si[ic++]=b; si[ic++]=d; si[ic++]=c;
    }
    upload_mesh(ASH_MESH_SPHERE, sv, vc, si, ic);

    const int ks=10; AshVertex kv[64]; uint32_t ki[96]; vc=0; ic=0;
    for (int i=0;i<ks;i++) { float a0=i*6.2831853f/ks, a1=(i+1)*6.2831853f/ks, am=(a0+a1)*0.5f;
        float nx=cosf(am)*0.894f, nz=sinf(am)*0.894f, ny=0.447f; uint32_t b=vc;
        kv[vc++]=(AshVertex){cosf(a0)*0.5f,-0.5f,sinf(a0)*0.5f,nx,ny,nz,0,1};
        kv[vc++]=(AshVertex){cosf(a1)*0.5f,-0.5f,sinf(a1)*0.5f,nx,ny,nz,1,1};
        kv[vc++]=(AshVertex){0,0.5f,0,nx,ny,nz,0.5f,0};
        ki[ic++]=b; ki[ic++]=b+1; ki[ic++]=b+2; }
    upload_mesh(ASH_MESH_CONE, kv, vc, ki, ic);

    static const AshVertex pv[4] = { {-0.5f,0,0.5f,0,1,0,0,1},{0.5f,0,0.5f,0,1,0,1,1},{0.5f,0,-0.5f,0,1,0,1,0},{-0.5f,0,-0.5f,0,1,0,0,0} };
    static const uint32_t pi[6] = { 0, 2, 1, 0, 3, 2 };
    upload_mesh(ASH_MESH_PLANE, pv, 4, pi, 6);
}

static void create_font_atlas(void) {
    uint32_t pix[96*48]; memset(pix, 0, sizeof(pix));
    for (int ch=0; ch<96; ch++) {
        int gx=(ch%16)*6, gy=(ch/16)*8;
        for (int col=0; col<5; col++) { uint8_t bits=g_font5x7[ch][col];
            for (int row=0; row<7; row++) if (bits & (1u<<row)) pix[(gy+row)*96+(gx+col)] = 0xFFFFFFFFu; }
    }
    D3D11_TEXTURE2D_DESC td; memset(&td, 0, sizeof(td));
    td.Width=96; td.Height=48; td.MipLevels=1; td.ArraySize=1; td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count=1; td.Usage=D3D11_USAGE_IMMUTABLE; td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd; memset(&sd, 0, sizeof(sd)); sd.pSysMem=pix; sd.SysMemPitch=96*4;
    ID3D11Device_CreateTexture2D(g_dev, &td, &sd, &g_font_tex);
    ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_font_tex, NULL, &g_font_srv);
    D3D11_SAMPLER_DESC spd; memset(&spd, 0, sizeof(spd));
    spd.Filter=D3D11_FILTER_MIN_MAG_MIP_POINT; spd.AddressU=spd.AddressV=spd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    ID3D11Device_CreateSamplerState(g_dev, &spd, &g_font_samp);
    memset(&spd, 0, sizeof(spd));
    spd.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR; spd.AddressU=spd.AddressV=spd.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
    spd.MaxLOD=D3D11_FLOAT32_MAX;
    ID3D11Device_CreateSamplerState(g_dev, &spd, &g_tex_samp);
}

static int create_rtv_and_depth(uint32_t w, uint32_t h) {
    ID3D11Texture2D *bb = NULL;
    if (FAILED(IDXGISwapChain1_GetBuffer(g_sc, 0, &IID_ID3D11Texture2D, (void **)&bb))) return 0;
    D3D11_RENDER_TARGET_VIEW_DESC rtvd; memset(&rtvd, 0, sizeof(rtvd));
    rtvd.Format=DXGI_FORMAT_B8G8R8A8_UNORM_SRGB; rtvd.ViewDimension=D3D11_RTV_DIMENSION_TEXTURE2D;
    HRESULT hr = ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)bb, &rtvd, &g_rtv);
    COM_RELEASE(bb); if (FAILED(hr)) return 0;
    D3D11_TEXTURE2D_DESC dd; memset(&dd, 0, sizeof(dd));
    dd.Width=w; dd.Height=h; dd.MipLevels=1; dd.ArraySize=1; dd.Format=DXGI_FORMAT_R32_TYPELESS;
    dd.SampleDesc.Count=1; dd.Usage=D3D11_USAGE_DEFAULT; dd.BindFlags=D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &g_ds_tex))) return 0;
    D3D11_DEPTH_STENCIL_VIEW_DESC dsvd; memset(&dsvd, 0, sizeof(dsvd));
    dsvd.Format=DXGI_FORMAT_D32_FLOAT; dsvd.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2D;
    if (FAILED(ID3D11Device_CreateDepthStencilView(g_dev, (ID3D11Resource *)g_ds_tex, &dsvd, &g_dsv))) return 0;
    return 1;
}

static ID3DBlob *compile_hlsl(const char *src, const char *entry, const char *target) {
    ID3DBlob *blob=NULL, *err=NULL;
    HRESULT hr = D3DCompile(src, strlen(src), NULL, NULL, NULL, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &err);
    if (FAILED(hr)) {
        FILE *lf = fopen("ashwood_diag.txt", "a");
        if (lf) {
            fprintf(lf, "HLSL FAIL %s (%s): %s\n", entry, target, err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "no msg");
            fclose(lf);
        }
        COM_RELEASE(err);
        COM_RELEASE(blob);
        return NULL;
    }
    COM_RELEASE(err);
    return blob;
}

static void save_bmp_screenshot(void) {
    ID3D11Texture2D *bb = NULL;
    if (FAILED(IDXGISwapChain1_GetBuffer(g_sc, 0, &IID_ID3D11Texture2D, (void **)&bb))) return;
    D3D11_TEXTURE2D_DESC td; ID3D11Texture2D_GetDesc(bb, &td);
    td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
    ID3D11Texture2D *st = NULL;
    if (SUCCEEDED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &st))) {
        ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)st, (ID3D11Resource *)bb);
        D3D11_MAPPED_SUBRESOURCE ms;
        if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &ms))) {
            CreateDirectoryA("screenshots", NULL);
            char path[128]; sprintf(path, "screenshots/shot_%u.bmp", g_shot_idx++);
            FILE *fp = fopen(path, "wb");
            if (fp) {
                uint32_t w = td.Width, h = td.Height, row_b = (w * 3u + 3u) & ~3u, img_b = row_b * h;
                uint8_t hdr[54]; memset(hdr, 0, 54);
                hdr[0]='B'; hdr[1]='M';
                uint32_t fsz = 54u + img_b; memcpy(hdr+2, &fsz, 4); uint32_t off=54; memcpy(hdr+10, &off, 4);
                uint32_t bis=40; memcpy(hdr+14, &bis, 4); memcpy(hdr+18, &w, 4); memcpy(hdr+22, &h, 4);
                uint16_t pl=1, bpp=24; memcpy(hdr+26, &pl, 2); memcpy(hdr+28, &bpp, 2); memcpy(hdr+34, &img_b, 4);
                fwrite(hdr, 1, 54, fp);
                uint8_t *row = (uint8_t *)calloc(row_b, 1);
                for (int y = (int)h - 1; y >= 0; y--) {
                    const uint8_t *src = (const uint8_t *)ms.pData + (size_t)y * ms.RowPitch;
                    for (uint32_t x = 0; x < w; x++) { row[x*3+0]=src[x*4+0]; row[x*3+1]=src[x*4+1]; row[x*3+2]=src[x*4+2]; }
                    fwrite(row, 1, row_b, fp);
                }
                free(row); fclose(fp);
            }
            ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)st, 0);
        }
        COM_RELEASE(st);
    }
    COM_RELEASE(bb);
}

void ashwood_d3d_request_screenshot(void) { g_want_shot = 1; }
uint32_t ashwood_d3d_loaded_models(void) { return g_loaded_models; }
uint32_t ashwood_d3d_last_draw_calls(void) { return g_last_draws; }

int32_t ashwood_d3d_init(void *hwnd, uint32_t w, uint32_t h) {
    g_hwnd=(HWND)hwnd; g_w=w; g_h=h;
    D3D_FEATURE_LEVEL fls[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 }, got_fl;
    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, fls, 2, D3D11_SDK_VERSION, &g_dev, &got_fl, &g_ctx))) return 0;
    IDXGIDevice *dxdev=NULL; IDXGIAdapter *adap=NULL; IDXGIFactory2 *fac=NULL;
    ID3D11Device_QueryInterface(g_dev, &IID_IDXGIDevice, (void **)&dxdev);
    IDXGIDevice_GetAdapter(dxdev, &adap);
    IDXGIAdapter_GetParent(adap, &IID_IDXGIFactory2, (void **)&fac);
    DXGI_SWAP_CHAIN_DESC1 scd; memset(&scd, 0, sizeof(scd));
    scd.Width=w; scd.Height=h; scd.Format=DXGI_FORMAT_B8G8R8A8_UNORM; scd.SampleDesc.Count=1;
    scd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; scd.BufferCount=2; scd.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
    HRESULT hr = IDXGIFactory2_CreateSwapChainForHwnd(fac, (IUnknown *)g_dev, g_hwnd, &scd, NULL, NULL, &g_sc);
    COM_RELEASE(fac); COM_RELEASE(adap); COM_RELEASE(dxdev);
    if (FAILED(hr) || !create_rtv_and_depth(w, h)) { ashwood_d3d_shutdown(); return 0; }

    ID3DBlob *wvs=compile_hlsl(g_hlsl_world,"vs_main","vs_5_0"), *wps=compile_hlsl(g_hlsl_world,"ps_main","ps_5_0");
    ID3DBlob *svs=compile_hlsl(g_hlsl_sky,"vs_main","vs_5_0"),   *sps=compile_hlsl(g_hlsl_sky,"ps_main","ps_5_0");
    ID3DBlob *uvs=compile_hlsl(g_hlsl_ui,"vs_main","vs_5_0"),    *ups=compile_hlsl(g_hlsl_ui,"ps_main","ps_5_0");
    ID3DBlob *gst=compile_hlsl(g_hlsl_gltf,"vs_static","vs_5_0"),*gsk=compile_hlsl(g_hlsl_gltf,"vs_skinned","vs_5_0"),*gps=compile_hlsl(g_hlsl_gltf,"ps_lit","ps_5_0");
    if (!wvs||!wps||!svs||!sps||!uvs||!ups||!gst||!gsk||!gps) { ashwood_d3d_shutdown(); return 0; }

    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(wvs), ID3D10Blob_GetBufferSize(wvs), NULL, &g_wvs);
    ID3D11Device_CreatePixelShader(g_dev,  ID3D10Blob_GetBufferPointer(wps), ID3D10Blob_GetBufferSize(wps), NULL, &g_wps);
    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(svs), ID3D10Blob_GetBufferSize(svs), NULL, &g_sky_vs);
    ID3D11Device_CreatePixelShader(g_dev,  ID3D10Blob_GetBufferPointer(sps), ID3D10Blob_GetBufferSize(sps), NULL, &g_sky_ps);
    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(uvs), ID3D10Blob_GetBufferSize(uvs), NULL, &g_uvs);
    ID3D11Device_CreatePixelShader(g_dev,  ID3D10Blob_GetBufferPointer(ups), ID3D10Blob_GetBufferSize(ups), NULL, &g_ups);
    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(gst), ID3D10Blob_GetBufferSize(gst), NULL, &g_gvs_st);
    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(gsk), ID3D10Blob_GetBufferSize(gsk), NULL, &g_gvs_sk);
    ID3D11Device_CreatePixelShader(g_dev,  ID3D10Blob_GetBufferPointer(gps), ID3D10Blob_GetBufferSize(gps), NULL, &g_gps);

    D3D11_INPUT_ELEMENT_DESC il_w[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0, 0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",  0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,   0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
    };
    ID3D11Device_CreateInputLayout(g_dev, il_w, 3, ID3D10Blob_GetBufferPointer(wvs), ID3D10Blob_GetBufferSize(wvs), &g_wlayout);

    D3D11_INPUT_ELEMENT_DESC il_gs[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,   0, 0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",  0,DXGI_FORMAT_R32G32B32_FLOAT,   0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,      0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"COLOR",   0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,32,D3D11_INPUT_PER_VERTEX_DATA,0},
    };
    ID3D11Device_CreateInputLayout(g_dev, il_gs, 4, ID3D10Blob_GetBufferPointer(gst), ID3D10Blob_GetBufferSize(gst), &g_glay_st);

    D3D11_INPUT_ELEMENT_DESC il_gk[] = {
        {"POSITION",    0,DXGI_FORMAT_R32G32B32_FLOAT,   0, 0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",      0,DXGI_FORMAT_R32G32B32_FLOAT,   0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",    0,DXGI_FORMAT_R32G32_FLOAT,      0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"BLENDINDICES",0,DXGI_FORMAT_R32G32B32A32_UINT, 0,32,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"BLENDWEIGHT", 0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,48,D3D11_INPUT_PER_VERTEX_DATA,0},
    };
    ID3D11Device_CreateInputLayout(g_dev, il_gk, 5, ID3D10Blob_GetBufferPointer(gsk), ID3D10Blob_GetBufferSize(gsk), &g_glay_sk);
    COM_RELEASE(wvs); COM_RELEASE(wps); COM_RELEASE(svs); COM_RELEASE(sps); COM_RELEASE(uvs); COM_RELEASE(ups);
    COM_RELEASE(gst); COM_RELEASE(gsk); COM_RELEASE(gps);

    D3D11_BUFFER_DESC bd;
    memset(&bd,0,sizeof(bd)); bd.ByteWidth=sizeof(AshwoodFrameCB); bd.Usage=D3D11_USAGE_DYNAMIC; bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
    ID3D11Device_CreateBuffer(g_dev,&bd,NULL,&g_frame_cb);
    memset(&bd,0,sizeof(bd)); bd.ByteWidth=96; bd.Usage=D3D11_USAGE_DYNAMIC; bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
    ID3D11Device_CreateBuffer(g_dev,&bd,NULL,&g_cb_model);
    memset(&bd,0,sizeof(bd)); bd.ByteWidth=64*64; bd.Usage=D3D11_USAGE_DYNAMIC; bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
    ID3D11Device_CreateBuffer(g_dev,&bd,NULL,&g_cb_bones);
    memset(&bd,0,sizeof(bd)); bd.ByteWidth=16; bd.Usage=D3D11_USAGE_DYNAMIC; bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
    ID3D11Device_CreateBuffer(g_dev,&bd,NULL,&g_ui_cb);
    memset(&bd,0,sizeof(bd)); bd.ByteWidth=MAX_INST_CAP*sizeof(AshwoodInstance); bd.Usage=D3D11_USAGE_DYNAMIC; bd.BindFlags=D3D11_BIND_SHADER_RESOURCE; bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE; bd.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED; bd.StructureByteStride=sizeof(AshwoodInstance);
    ID3D11Device_CreateBuffer(g_dev,&bd,NULL,&g_inst_buf);
    ID3D11Device_CreateShaderResourceView(g_dev,(ID3D11Resource*)g_inst_buf,NULL,&g_inst_srv);
    memset(&bd,0,sizeof(bd)); bd.ByteWidth=MAX_UI_CAP*sizeof(AshwoodUIQuad); bd.Usage=D3D11_USAGE_DYNAMIC; bd.BindFlags=D3D11_BIND_SHADER_RESOURCE; bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE; bd.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED; bd.StructureByteStride=sizeof(AshwoodUIQuad);
    ID3D11Device_CreateBuffer(g_dev,&bd,NULL,&g_ui_buf);
    ID3D11Device_CreateShaderResourceView(g_dev,(ID3D11Resource*)g_ui_buf,NULL,&g_ui_srv);

    D3D11_RASTERIZER_DESC rd; memset(&rd,0,sizeof(rd));
    rd.FillMode=D3D11_FILL_SOLID; rd.CullMode=D3D11_CULL_BACK; rd.FrontCounterClockwise=TRUE; rd.DepthClipEnable=TRUE;
    ID3D11Device_CreateRasterizerState(g_dev,&rd,&g_rs_3d);
    rd.CullMode=D3D11_CULL_NONE; rd.DepthClipEnable=FALSE;
    ID3D11Device_CreateRasterizerState(g_dev,&rd,&g_rs_ui);

    D3D11_DEPTH_STENCIL_DESC dsd; memset(&dsd,0,sizeof(dsd));
    dsd.DepthEnable=TRUE; dsd.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL; dsd.DepthFunc=D3D11_COMPARISON_GREATER_EQUAL;
    ID3D11Device_CreateDepthStencilState(g_dev,&dsd,&g_dss_3d);
    dsd.DepthEnable=FALSE; dsd.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
    ID3D11Device_CreateDepthStencilState(g_dev,&dsd,&g_dss_ui);

    D3D11_BLEND_DESC bld; memset(&bld,0,sizeof(bld)); bld.RenderTarget[0].RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
    ID3D11Device_CreateBlendState(g_dev,&bld,&g_bs_opaque);
    bld.RenderTarget[0].BlendEnable=TRUE; bld.RenderTarget[0].SrcBlend=D3D11_BLEND_SRC_ALPHA; bld.RenderTarget[0].DestBlend=D3D11_BLEND_INV_SRC_ALPHA;
    bld.RenderTarget[0].BlendOp=D3D11_BLEND_OP_ADD; bld.RenderTarget[0].SrcBlendAlpha=D3D11_BLEND_ONE; bld.RenderTarget[0].DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA; bld.RenderTarget[0].BlendOpAlpha=D3D11_BLEND_OP_ADD;
    ID3D11Device_CreateBlendState(g_dev,&bld,&g_bs_alpha);

    build_meshes();
    create_font_atlas();
    g_loaded_models = (uint32_t)ashwood_gltf_load_all(g_dev, g_ctx);
    return 1;
}

void ashwood_d3d_resize(uint32_t w, uint32_t h) {
    if (!g_sc || w==0 || h==0) return;
    g_w=w; g_h=h;
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
    COM_RELEASE(g_rtv); COM_RELEASE(g_dsv); COM_RELEASE(g_ds_tex);
    if (SUCCEEDED(IDXGISwapChain1_ResizeBuffers(g_sc, 2, w, h, DXGI_FORMAT_B8G8R8A8_UNORM, 0))) create_rtv_and_depth(w, h);
}

void ashwood_d3d_shutdown(void) {
    ashwood_gltf_free_all();
    for (int i=0;i<ASH_MESH_COUNT;i++) { COM_RELEASE(g_meshes[i].vb); COM_RELEASE(g_meshes[i].ib); }
    COM_RELEASE(g_tex_samp); COM_RELEASE(g_font_samp); COM_RELEASE(g_font_srv); COM_RELEASE(g_font_tex);
    COM_RELEASE(g_bs_alpha); COM_RELEASE(g_bs_opaque); COM_RELEASE(g_dss_ui); COM_RELEASE(g_dss_3d);
    COM_RELEASE(g_rs_ui); COM_RELEASE(g_rs_3d);
    COM_RELEASE(g_ui_srv); COM_RELEASE(g_ui_buf); COM_RELEASE(g_ui_cb);
    COM_RELEASE(g_cb_bones); COM_RELEASE(g_cb_model); COM_RELEASE(g_glay_sk); COM_RELEASE(g_glay_st);
    COM_RELEASE(g_gps); COM_RELEASE(g_gvs_sk); COM_RELEASE(g_gvs_st);
    COM_RELEASE(g_sky_ps); COM_RELEASE(g_sky_vs);
    COM_RELEASE(g_inst_srv); COM_RELEASE(g_inst_buf); COM_RELEASE(g_frame_cb);
    COM_RELEASE(g_wlayout); COM_RELEASE(g_ups); COM_RELEASE(g_uvs); COM_RELEASE(g_wps); COM_RELEASE(g_wvs);
    COM_RELEASE(g_dsv); COM_RELEASE(g_ds_tex); COM_RELEASE(g_rtv);
    COM_RELEASE(g_sc); COM_RELEASE(g_ctx); COM_RELEASE(g_dev);
}

int32_t ashwood_d3d_render_frame(
    const AshwoodFrameCB   *frame,
    const AshwoodInstance  *insts,  uint32_t inst_count,
    const AshwoodModelDraw *models, uint32_t model_count,
    const AshwoodUIQuad    *quads,  uint32_t quad_count)
{
    if (!g_dev || !g_sc || !g_rtv || !g_dsv) return 0;
    uint32_t draws = 0;
    D3D11_VIEWPORT vp = { 0, 0, (float)g_w, (float)g_h, 0.0f, 1.0f };
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_rtv, g_dsv);
    float cc[4] = { frame->fog_color[0], frame->fog_color[1], frame->fog_color[2], 1.0f };
    ID3D11DeviceContext_ClearRenderTargetView(g_ctx, g_rtv, cc);
    ID3D11DeviceContext_ClearDepthStencilView(g_ctx, g_dsv, D3D11_CLEAR_DEPTH, 0.0f, 0);

    // 1. Procedural Dusk Apocalypse Sky Dome (no depth write)
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_sky_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_sky_ps, NULL, 0);
    ID3D11DeviceContext_RSSetState(g_ctx, g_rs_ui);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, g_dss_ui, 0);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, g_bs_opaque, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    draws++;

    D3D11_MAPPED_SUBRESOURCE ms;
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_frame_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
        memcpy(ms.pData, frame, sizeof(AshwoodFrameCB));
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_frame_cb, 0);
    }
    ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 0, 1, &g_frame_cb);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 0, 1, &g_frame_cb);
    ID3D11DeviceContext_RSSetState(g_ctx, g_rs_3d);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, g_dss_3d, 0);

    // 2. Instanced world ground, roads, trees, weapons, particles, tracers
    if (inst_count > MAX_INST_CAP) inst_count = MAX_INST_CAP;
    if (inst_count > 0 && insts) {
        static AshwoodInstance sorted[MAX_INST_CAP];
        uint32_t counts[ASH_MESH_COUNT]={0}, offsets[ASH_MESH_COUNT]={0}, cur=0;
        for (uint32_t i=0;i<inst_count;i++) { int m=(int)(insts[i].params[2]+0.5f); if(m<0||m>=ASH_MESH_COUNT) m=0; counts[m]++; }
        for (int m=0;m<ASH_MESH_COUNT;m++) { offsets[m]=cur; cur+=counts[m]; counts[m]=0; }
        for (uint32_t i=0;i<inst_count;i++) { int m=(int)(insts[i].params[2]+0.5f); if(m<0||m>=ASH_MESH_COUNT) m=0; sorted[offsets[m]+counts[m]++]=insts[i]; }
        if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_inst_buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
            memcpy(ms.pData, sorted, inst_count*sizeof(AshwoodInstance));
            ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_inst_buf, 0);
        }
        ID3D11DeviceContext_IASetInputLayout(g_ctx, g_wlayout);
        ID3D11DeviceContext_VSSetShader(g_ctx, g_wvs, NULL, 0);
        ID3D11DeviceContext_PSSetShader(g_ctx, g_wps, NULL, 0);
        ID3D11DeviceContext_VSSetShaderResources(g_ctx, 0, 1, &g_inst_srv);
        UINT stride=sizeof(AshVertex), zero=0;
        for (int m=0;m<ASH_MESH_COUNT;m++) {
            if (!counts[m]) continue;
            ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, &g_meshes[m].vb, &stride, &zero);
            ID3D11DeviceContext_IASetIndexBuffer(g_ctx, g_meshes[m].ib, DXGI_FORMAT_R32_UINT, 0);
            ID3D11DeviceContext_DrawIndexedInstanced(g_ctx, g_meshes[m].index_count, counts[m], 0, 0, offsets[m]);
            draws++;
        }
    }

    // 3. Real CC0 GLB 3D Models (textured buildings, cars, props + GPU skeletal-skinned hero & zombies!)
    if (model_count > 0 && models) {
        // Use CULL_NONE so CC0 GLB meshes with mixed CW/CCW winding never vanish
        ID3D11DeviceContext_RSSetState(g_ctx, g_rs_ui);
        ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, g_dss_3d, 0);
        ID3D11DeviceContext_OMSetBlendState(g_ctx, g_bs_opaque, NULL, 0xFFFFFFFFu);
        ashwood_gltf_draw_all(g_ctx, g_cb_bones, g_cb_model, g_gvs_st, g_gvs_sk, g_gps, g_glay_st, g_glay_sk, g_tex_samp, models, model_count, &draws);
    }

    // 4. 2D UI / Crosshair / Minimap / HUD pass
    if (quad_count > MAX_UI_CAP) quad_count = MAX_UI_CAP;
    if (quad_count > 0 && quads) {
        if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_ui_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
            float uvp[4]={(float)g_w,(float)g_h,1.0f/(float)g_w,1.0f/(float)g_h}; memcpy(ms.pData,uvp,16);
            ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_ui_cb, 0);
        }
        if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_ui_buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
            memcpy(ms.pData, quads, quad_count*sizeof(AshwoodUIQuad));
            ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_ui_buf, 0);
        }
        ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
        ID3D11DeviceContext_VSSetShader(g_ctx, g_uvs, NULL, 0);
        ID3D11DeviceContext_PSSetShader(g_ctx, g_ups, NULL, 0);
        ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 0, 1, &g_ui_cb);
        ID3D11ShaderResourceView *srvs[2] = { g_ui_srv, g_font_srv };
        ID3D11DeviceContext_VSSetShaderResources(g_ctx, 0, 1, &g_ui_srv);
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 2, srvs);
        ID3D11DeviceContext_PSSetSamplers(g_ctx, 0, 1, &g_font_samp);
        ID3D11DeviceContext_RSSetState(g_ctx, g_rs_ui);
        ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, g_dss_ui, 0);
        ID3D11DeviceContext_OMSetBlendState(g_ctx, g_bs_alpha, NULL, 0xFFFFFFFFu);
        ID3D11DeviceContext_DrawInstanced(g_ctx, 6, quad_count, 0, 0);
        draws++;
    }

    if (g_want_shot) { g_want_shot = 0; save_bmp_screenshot(); }
    g_last_draws = draws;
    HRESULT hr = IDXGISwapChain1_Present(g_sc, 1, 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        HWND sh=g_hwnd; uint32_t sw=g_w, shh=g_h;
        ashwood_d3d_shutdown(); ashwood_d3d_init(sh, sw, shh);
        return 2;
    }
    return SUCCEEDED(hr) ? 1 : 0;
}
#endif
