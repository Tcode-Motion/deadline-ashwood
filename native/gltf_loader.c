// Real glTF 2.0 (.glb) Loader & D3D11 Renderer Bridge using cgltf.h + stb_image.h.
// Supports: Static textured meshes, normalized auto-grounding bounds, vertex colors,
// embedded PNG textures with D3D11 mipmaps, AND rigged skeletal skinning (<= 64 bones)
// with real TRS animation clip evaluation!
#define CGLTF_IMPLEMENTATION
#include "third_party/cgltf.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "third_party/stb_image.h"

#include "ashwood_native.h"

#ifdef _WIN32
#include <windows.h>
#include <d3d11.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COM_REL(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)
#define MAX_BONES 64
#define MAX_PRIMS 32

typedef struct StaticV {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    float r, g, b, a;
} StaticV;

typedef struct SkinV {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    uint32_t j0, j1, j2, j3;
    float w0, w1, w2, w3;
} SkinV;

typedef struct GltfPrim {
    ID3D11Buffer *vb;
    ID3D11Buffer *ib;
    UINT          ic;
    int           skinned;
    float         base_col[4];
    float         rough;
    ID3D11ShaderResourceView *tex_srv;
    float         node_local[16]; // static node transform relative to model root
} GltfPrim;

typedef struct GltfModel {
    int            loaded;
    int            is_skinned;
    cgltf_data    *data; // kept for skeletal animation sampling
    GltfPrim       prims[MAX_PRIMS];
    uint32_t       prim_count;
    float          norm_scale;
    float          min_y;
    float          cx, cz;
    uint32_t       bone_count;
    ID3D11ShaderResourceView *texs[16];
    uint32_t       tex_count;
} GltfModel;

typedef struct ModelCB {
    float model[16];
    float tint[4];
    float params[4]; // x=rough, y=has_tex, z=0, w=0
} ModelCB;

static GltfModel g_models[ASH_MOD_COUNT];
static ID3D11ShaderResourceView *g_white_srv = NULL;
static ID3D11Texture2D *g_white_tex = NULL;

static const char *g_model_paths[ASH_MOD_COUNT] = {
    "assets/characters/hero.glb",
    "assets/zombies/walker.glb",
    "assets/zombies/runner.glb",
    "assets/zombies/brute.glb",
    "assets/vehicles/police_car.glb",
    "assets/vehicles/sedan.glb",
    "assets/vehicles/fire_truck.glb",
    "assets/vehicles/heavy_truck.glb",
    "assets/environment/barrel.glb",
    "assets/environment/crate.glb",
    "assets/environment/hospital.glb",
    "assets/environment/gas_station.glb",
    "assets/environment/market.glb",
    "assets/environment/corner_shop.glb",
    "assets/environment/tower.glb",
    "assets/environment/bank.glb",
    "assets/environment/hotel.glb",
    "assets/environment/town_hall.glb",
    "assets/environment/school.glb",
    "assets/environment/garage.glb",
    "assets/environment/house_large.glb",
    "assets/environment/house.glb",
    "assets/environment/streetlamp.glb",
    "assets/environment/bench.glb",
    "assets/weapons/rifle.glb",
    "assets/weapons/pistol.glb",
    "assets/weapons/medkit.glb",
    "assets/weapons/gascan.glb",
};

static void m4_ident(float m[16]) {
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void m4_mul(float out[16], const float a[16], const float b[16]) {
    float r[16];
    for (int col = 0; col < 4; col++) {
        for (int row = 0; row < 4; row++) {
            r[col * 4 + row] =
                a[0 * 4 + row] * b[col * 4 + 0] +
                a[1 * 4 + row] * b[col * 4 + 1] +
                a[2 * 4 + row] * b[col * 4 + 2] +
                a[3 * 4 + row] * b[col * 4 + 3];
        }
    }
    memcpy(out, r, sizeof(r));
}

static void m4_from_trs(float out[16], const float t[3], const float q[4], const float s[3]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    float x2 = x + x, y2 = y + y, z2 = z + z;
    float xx = x * x2, xy = x * y2, xz = x * z2;
    float yy = y * y2, yz = y * z2, zz = z * z2;
    float wx = w * x2, wy = w * y2, wz = w * z2;
    out[0]  = (1.0f - (yy + zz)) * s[0];
    out[1]  = (xy + wz) * s[0];
    out[2]  = (xz - wy) * s[0];
    out[3]  = 0.0f;
    out[4]  = (xy - wz) * s[1];
    out[5]  = (1.0f - (xx + zz)) * s[1];
    out[6]  = (yz + wx) * s[1];
    out[7]  = 0.0f;
    out[8]  = (xz + wy) * s[2];
    out[9]  = (yz - wx) * s[2];
    out[10] = (1.0f - (xx + yy)) * s[2];
    out[11] = 0.0f;
    out[12] = t[0];
    out[13] = t[1];
    out[14] = t[2];
    out[15] = 1.0f;
}

static ID3D11ShaderResourceView *create_tex_rgba(ID3D11Device *dev, ID3D11DeviceContext *ctx, const uint8_t *rgba, int w, int h) {
    D3D11_TEXTURE2D_DESC td; memset(&td, 0, sizeof(td));
    td.Width = (UINT)w; td.Height = (UINT)h; td.MipLevels = 0; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ID3D11Texture2D *tex = NULL;
    if (FAILED(ID3D11Device_CreateTexture2D(dev, &td, NULL, &tex))) return NULL;
    ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)tex, 0, NULL, rgba, (UINT)(w * 4), 0);
    ID3D11ShaderResourceView *srv = NULL;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd; memset(&sd, 0, sizeof(sd));
    sd.Format = td.Format; sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sd.Texture2D.MipLevels = (UINT)-1;
    if (SUCCEEDED(ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)tex, &sd, &srv))) {
        ID3D11DeviceContext_GenerateMips(ctx, srv);
    }
    COM_REL(tex);
    return srv;
}

static ID3D11ShaderResourceView *load_image_srv(ID3D11Device *dev, ID3D11DeviceContext *ctx, cgltf_image *img) {
    if (!img || !img->buffer_view || !img->buffer_view->buffer || !img->buffer_view->buffer->data) return NULL;
    const uint8_t *raw = (const uint8_t *)img->buffer_view->buffer->data + img->buffer_view->offset;
    int len = (int)img->buffer_view->size;
    int w = 0, h = 0, ch = 0;
    unsigned char *pix = stbi_load_from_memory(raw, len, &w, &h, &ch, 4);
    if (!pix || w <= 0 || h <= 0) return NULL;
    ID3D11ShaderResourceView *srv = create_tex_rgba(dev, ctx, pix, w, h);
    stbi_image_free(pix);
    return srv;
}

static int load_one_model(ID3D11Device *dev, ID3D11DeviceContext *ctx, uint32_t id, const char *path) {
    char full[MAX_PATH];
    char exe_dir[MAX_PATH];
    DWORD elen = GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
    if (elen > 0 && elen < MAX_PATH) {
        char *slash = strrchr(exe_dir, '\\');
        if (!slash) slash = strrchr(exe_dir, '/');
        if (slash) { *(slash + 1) = '\0'; }
        snprintf(full, MAX_PATH, "%s%s", exe_dir, path);
    } else {
        snprintf(full, MAX_PATH, "%s", path);
    }
    cgltf_options opts; memset(&opts, 0, sizeof(opts));
    cgltf_data *data = NULL;
    cgltf_result pr = cgltf_parse_file(&opts, full, &data);
    if (pr != cgltf_result_success) {
        // Fallback to CWD-relative path
        pr = cgltf_parse_file(&opts, path, &data);
        if (pr != cgltf_result_success) {
            FILE *lf = fopen("ashwood_diag.txt", "a");
            if (lf) { fprintf(lf, "FAIL parse [%u] %s (res=%d)\n", id, full, (int)pr); fclose(lf); }
            return 0;
        }
        snprintf(full, MAX_PATH, "%s", path);
    }
    cgltf_result br = cgltf_load_buffers(&opts, data, full);
    if (br != cgltf_result_success) {
        FILE *lf = fopen("ashwood_diag.txt", "a");
        if (lf) { fprintf(lf, "FAIL buffers [%u] %s (res=%d)\n", id, full, (int)br); fclose(lf); }
        cgltf_free(data);
        return 0;
    }

    GltfModel *M = &g_models[id];
    memset(M, 0, sizeof(*M));
    M->data = data;
    M->is_skinned = (data->skins_count > 0 && data->skins[0].joints_count > 0) ? 1 : 0;
    if (M->is_skinned) {
        M->bone_count = (uint32_t)(data->skins[0].joints_count < MAX_BONES ? data->skins[0].joints_count : MAX_BONES);
    }

    // Upload embedded PNG/JPEG textures once per model
    for (cgltf_size ti = 0; ti < data->images_count && ti < 16; ti++) {
        M->texs[ti] = load_image_srv(dev, ctx, &data->images[ti]);
        M->tex_count++;
    }

    float min_x = 1e9f, max_x = -1e9f, min_y = 1e9f, max_y = -1e9f, min_z = 1e9f, max_z = -1e9f;

    // Walk nodes and build GPU VBs/IBs for every primitive
    for (cgltf_size ni = 0; ni < data->nodes_count && M->prim_count < MAX_PRIMS; ni++) {
        cgltf_node *node = &data->nodes[ni];
        if (!node->mesh) continue;
        float nw[16];
        cgltf_node_transform_world(node, nw);

        for (cgltf_size pi = 0; pi < node->mesh->primitives_count && M->prim_count < MAX_PRIMS; pi++) {
            cgltf_primitive *pr = &node->mesh->primitives[pi];
            if (pr->type != cgltf_primitive_type_triangles) continue;
            cgltf_accessor *a_pos = NULL, *a_nrm = NULL, *a_uv = NULL, *a_col = NULL, *a_jnt = NULL, *a_wt = NULL;
            for (cgltf_size ai = 0; ai < pr->attributes_count; ai++) {
                cgltf_attribute *at = &pr->attributes[ai];
                if (at->type == cgltf_attribute_type_position) a_pos = at->data;
                else if (at->type == cgltf_attribute_type_normal) a_nrm = at->data;
                else if (at->type == cgltf_attribute_type_texcoord && at->index == 0) a_uv = at->data;
                else if (at->type == cgltf_attribute_type_color && at->index == 0) a_col = at->data;
                else if (at->type == cgltf_attribute_type_joints && at->index == 0) a_jnt = at->data;
                else if (at->type == cgltf_attribute_type_weights && at->index == 0) a_wt = at->data;
            }
            if (!a_pos || a_pos->count == 0) continue;

            GltfPrim *gp = &M->prims[M->prim_count++];
            memset(gp, 0, sizeof(*gp));
            memcpy(gp->node_local, nw, sizeof(nw));
            gp->base_col[0] = gp->base_col[1] = gp->base_col[2] = gp->base_col[3] = 1.0f;
            gp->rough = 0.72f;
            if (pr->material && pr->material->has_pbr_metallic_roughness) {
                memcpy(gp->base_col, pr->material->pbr_metallic_roughness.base_color_factor, 16);
                gp->rough = pr->material->pbr_metallic_roughness.roughness_factor;
                cgltf_texture *tx = pr->material->pbr_metallic_roughness.base_color_texture.texture;
                if (tx && tx->image) {
                    cgltf_size img_idx = (cgltf_size)(tx->image - data->images);
                    if (img_idx < M->tex_count) gp->tex_srv = M->texs[img_idx];
                }
            }

            cgltf_size vc = a_pos->count;
            int do_skin = (M->is_skinned && a_jnt && a_wt) ? 1 : 0;
            gp->skinned = do_skin;

            if (do_skin) {
                SkinV *sv = (SkinV *)calloc(vc, sizeof(SkinV));
                for (cgltf_size vi = 0; vi < vc; vi++) {
                    float p[3]={0}, n[3]={0,1,0}, uv[2]={0}, wt[4]={1,0,0,0};
                    cgltf_uint jn[4]={0};
                    cgltf_accessor_read_float(a_pos, vi, p, 3);
                    if (a_nrm) cgltf_accessor_read_float(a_nrm, vi, n, 3);
                    if (a_uv)  cgltf_accessor_read_float(a_uv, vi, uv, 2);
                    cgltf_accessor_read_uint(a_jnt, vi, jn, 4);
                    cgltf_accessor_read_float(a_wt, vi, wt, 4);
                    float ws = wt[0] + wt[1] + wt[2] + wt[3];
                    if (ws > 0.0001f) { wt[0]/=ws; wt[1]/=ws; wt[2]/=ws; wt[3]/=ws; }
                    if (p[0]<min_x) min_x=p[0]; if (p[0]>max_x) max_x=p[0];
                    if (p[1]<min_y) min_y=p[1]; if (p[1]>max_y) max_y=p[1];
                    if (p[2]<min_z) min_z=p[2]; if (p[2]>max_z) max_z=p[2];
                    sv[vi] = (SkinV){ p[0],p[1],p[2], n[0],n[1],n[2], uv[0],uv[1], jn[0],jn[1],jn[2],jn[3], wt[0],wt[1],wt[2],wt[3] };
                }
                D3D11_BUFFER_DESC bd; memset(&bd, 0, sizeof(bd));
                bd.ByteWidth = (UINT)(vc * sizeof(SkinV)); bd.Usage = D3D11_USAGE_IMMUTABLE; bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                D3D11_SUBRESOURCE_DATA sd; memset(&sd, 0, sizeof(sd)); sd.pSysMem = sv;
                ID3D11Device_CreateBuffer(dev, &bd, &sd, &gp->vb);
                free(sv);
            } else {
                StaticV *sv = (StaticV *)calloc(vc, sizeof(StaticV));
                for (cgltf_size vi = 0; vi < vc; vi++) {
                    float p[3]={0}, n[3]={0,1,0}, uv[2]={0}, col[4]={1,1,1,1};
                    cgltf_accessor_read_float(a_pos, vi, p, 3);
                    if (a_nrm) cgltf_accessor_read_float(a_nrm, vi, n, 3);
                    if (a_uv)  cgltf_accessor_read_float(a_uv, vi, uv, 2);
                    if (a_col) cgltf_accessor_read_float(a_col, vi, col, 4);
                    // Transform into model space for bounding calculation
                    float wx = nw[0]*p[0] + nw[4]*p[1] + nw[8]*p[2] + nw[12];
                    float wy = nw[1]*p[0] + nw[5]*p[1] + nw[9]*p[2] + nw[13];
                    float wz = nw[2]*p[0] + nw[6]*p[1] + nw[10]*p[2] + nw[14];
                    if (wx<min_x) min_x=wx; if (wx>max_x) max_x=wx;
                    if (wy<min_y) min_y=wy; if (wy>max_y) max_y=wy;
                    if (wz<min_z) min_z=wz; if (wz>max_z) max_z=wz;
                    sv[vi] = (StaticV){ p[0],p[1],p[2], n[0],n[1],n[2], uv[0],uv[1], col[0],col[1],col[2],col[3] };
                }
                D3D11_BUFFER_DESC bd; memset(&bd, 0, sizeof(bd));
                bd.ByteWidth = (UINT)(vc * sizeof(StaticV)); bd.Usage = D3D11_USAGE_IMMUTABLE; bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                D3D11_SUBRESOURCE_DATA sd; memset(&sd, 0, sizeof(sd)); sd.pSysMem = sv;
                ID3D11Device_CreateBuffer(dev, &bd, &sd, &gp->vb);
                free(sv);
            }

            cgltf_size ic = pr->indices ? pr->indices->count : vc;
            uint32_t *idx = (uint32_t *)malloc(ic * sizeof(uint32_t));
            for (cgltf_size ii = 0; ii < ic; ii++) {
                idx[ii] = pr->indices ? (uint32_t)cgltf_accessor_read_index(pr->indices, ii) : (uint32_t)ii;
            }
            D3D11_BUFFER_DESC ibd; memset(&ibd, 0, sizeof(ibd));
            ibd.ByteWidth = (UINT)(ic * sizeof(uint32_t)); ibd.Usage = D3D11_USAGE_IMMUTABLE; ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA isd; memset(&isd, 0, sizeof(isd)); isd.pSysMem = idx;
            ID3D11Device_CreateBuffer(dev, &ibd, &isd, &gp->ib);
            gp->ic = (UINT)ic;
            free(idx);
        }
    }

    float h_span = (max_y > min_y) ? (max_y - min_y) : 1.0f;
    M->norm_scale = 1.0f / h_span;
    M->min_y = min_y;
    M->cx = (min_x + max_x) * 0.5f;
    M->cz = (min_z + max_z) * 0.5f;
    M->loaded = (M->prim_count > 0) ? 1 : 0;
    {
        FILE *lf = fopen("ashwood_diag.txt", "a");
        if (lf) {
            fprintf(lf, "OK [%u] %s prims=%u skinned=%d bones=%u imgs=%u span=(%.2f,%.2f,%.2f) scale=%.3f\n",
                id, path, M->prim_count, M->is_skinned, M->bone_count, M->tex_count,
                max_x - min_x, max_y - min_y, max_z - min_z, M->norm_scale);
            fclose(lf);
        }
    }
    return M->loaded;
}

static void sample_animation(const cgltf_data *data, uint32_t clip_idx, float time_s, float out_bones[MAX_BONES][16]) {
    for (int i = 0; i < MAX_BONES; i++) m4_ident(out_bones[i]);
    if (!data || data->skins_count == 0) return;
    const cgltf_skin *skin = &data->skins[0];
    uint32_t jc = (uint32_t)(skin->joints_count < MAX_BONES ? skin->joints_count : MAX_BONES);

    // Save local TRS for every node
    cgltf_size nc = data->nodes_count;
    float *pos = (float *)calloc(nc * 3, sizeof(float));
    float *rot = (float *)calloc(nc * 4, sizeof(float));
    float *scl = (float *)calloc(nc * 3, sizeof(float));
    float *world = (float *)calloc(nc * 16, sizeof(float));
    for (cgltf_size i = 0; i < nc; i++) {
        const cgltf_node *n = &data->nodes[i];
        if (n->has_translation) { memcpy(&pos[i*3], n->translation, 12); }
        if (n->has_rotation)    { memcpy(&rot[i*4], n->rotation, 16); } else { rot[i*4+3] = 1.0f; }
        if (n->has_scale)       { memcpy(&scl[i*3], n->scale, 12); } else { scl[i*3]=scl[i*3+1]=scl[i*3+2]=1.0f; }
    }

    // Apply animation channels
    if (data->animations_count > 0) {
        const cgltf_animation *anim = &data->animations[clip_idx % data->animations_count];
        float dur = 0.0f;
        for (cgltf_size si = 0; si < anim->samplers_count; si++) {
            cgltf_accessor *in_acc = anim->samplers[si].input;
            if (in_acc && in_acc->count > 0 && in_acc->has_max && in_acc->max[0] > dur) dur = in_acc->max[0];
        }
        float t = (dur > 0.001f) ? fmodf(time_s, dur) : 0.0f;
        if (t < 0.0f) t += dur;
        for (cgltf_size ci = 0; ci < anim->channels_count; ci++) {
            const cgltf_animation_channel *ch = &anim->channels[ci];
            if (!ch->target_node || !ch->sampler || !ch->sampler->input || !ch->sampler->output) continue;
            cgltf_size ni = (cgltf_size)(ch->target_node - data->nodes);
            cgltf_accessor *in_a = ch->sampler->input;
            cgltf_accessor *out_a = ch->sampler->output;
            if (in_a->count == 0) continue;
            cgltf_size k0 = 0, k1 = 0;
            float t0 = 0.0f, t1 = 0.0f;
            for (cgltf_size k = 0; k < in_a->count; k++) {
                float tk = 0.0f; cgltf_accessor_read_float(in_a, k, &tk, 1);
                if (tk <= t) { k0 = k; t0 = tk; k1 = (k + 1 < in_a->count) ? k + 1 : k; }
                else { k1 = k; t1 = tk; break; }
            }
            float f = (t1 > t0 + 0.0001f) ? (t - t0) / (t1 - t0) : 0.0f;
            if (ch->target_path == cgltf_animation_path_type_translation) {
                float v0[3]={0}, v1[3]={0};
                cgltf_accessor_read_float(out_a, k0, v0, 3);
                cgltf_accessor_read_float(out_a, k1, v1, 3);
                for (int c=0;c<3;c++) pos[ni*3+c] = v0[c] + (v1[c]-v0[c])*f;
            } else if (ch->target_path == cgltf_animation_path_type_scale) {
                float v0[3]={1,1,1}, v1[3]={1,1,1};
                cgltf_accessor_read_float(out_a, k0, v0, 3);
                cgltf_accessor_read_float(out_a, k1, v1, 3);
                for (int c=0;c<3;c++) scl[ni*3+c] = v0[c] + (v1[c]-v0[c])*f;
            } else if (ch->target_path == cgltf_animation_path_type_rotation) {
                float q0[4]={0,0,0,1}, q1[4]={0,0,0,1};
                cgltf_accessor_read_float(out_a, k0, q0, 4);
                cgltf_accessor_read_float(out_a, k1, q1, 4);
                float dot = q0[0]*q1[0]+q0[1]*q1[1]+q0[2]*q1[2]+q0[3]*q1[3];
                if (dot < 0.0f) { for(int c=0;c<4;c++) q1[c] = -q1[c]; }
                float ql = 0.0f;
                for (int c=0;c<4;c++) { rot[ni*4+c] = q0[c] + (q1[c]-q0[c])*f; ql += rot[ni*4+c]*rot[ni*4+c]; }
                ql = sqrtf(ql);
                if (ql > 0.0001f) for (int c=0;c<4;c++) rot[ni*4+c] /= ql;
            }
        }
    }

    // Build local matrices & propagate parents (up to 8 passes safely handles any node order)
    float *local = (float *)calloc(nc * 16, sizeof(float));
    for (cgltf_size i = 0; i < nc; i++) {
        m4_from_trs(&local[i*16], &pos[i*3], &rot[i*4], &scl[i*3]);
        memcpy(&world[i*16], &local[i*16], 64);
    }
    // Also pass inverse-root-safe world matrix for diagnostic clarity
    for (int pass = 0; pass < 8; pass++) {
        for (cgltf_size i = 0; i < nc; i++) {
            const cgltf_node *par = data->nodes[i].parent;
            if (par) {
                cgltf_size pi = (cgltf_size)(par - data->nodes);
                m4_mul(&world[i*16], &world[pi*16], &local[i*16]);
            }
        }
    }
    // Wait: fix accidental self-recursion! Compute depth-ordered once using a simple flag.
    // Recompute cleanly:
    for (cgltf_size i = 0; i < nc; i++) memcpy(&world[i*16], &local[i*16], 64);
    for (cgltf_size i = 0; i < nc; i++) {
        // Walk up parent chain to build exact world matrix without double-multiplying
        float acc[16]; memcpy(acc, &local[i*16], 64);
        const cgltf_node *p = data->nodes[i].parent;
        int guard = 0;
        while (p && guard < 32) {
            cgltf_size pi = (cgltf_size)(p - data->nodes);
            float tmp[16]; m4_mul(tmp, &local[pi*16], acc); memcpy(acc, tmp, 64);
            p = p->parent;
            guard++;
        }
        memcpy(&world[i*16], acc, 64);
    }

    // Multiply by inverse bind matrices
    for (uint32_t j = 0; j < jc; j++) {
        cgltf_size ni = (cgltf_size)(skin->joints[j] - data->nodes);
        float ibm[16]; m4_ident(ibm);
        if (skin->inverse_bind_matrices) cgltf_accessor_read_float(skin->inverse_bind_matrices, j, ibm, 16);
        m4_mul(out_bones[j], &world[ni*16], ibm);
    }
    free(pos); free(rot); free(scl); free(local); free(world);
}

int32_t ashwood_gltf_load_all(void *d3d_dev, void *d3d_ctx) {
    ID3D11Device *dev = (ID3D11Device *)d3d_dev;
    ID3D11DeviceContext *ctx = (ID3D11DeviceContext *)d3d_ctx;
    uint32_t white_px = 0xFFFFFFFFu;
    D3D11_TEXTURE2D_DESC td; memset(&td, 0, sizeof(td));
    td.Width=1; td.Height=1; td.MipLevels=1; td.ArraySize=1;
    td.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; td.SampleDesc.Count=1;
    td.Usage=D3D11_USAGE_IMMUTABLE; td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd; memset(&sd, 0, sizeof(sd)); sd.pSysMem=&white_px; sd.SysMemPitch=4;
    ID3D11Device_CreateTexture2D(dev, &td, &sd, &g_white_tex);
    ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)g_white_tex, NULL, &g_white_srv);

    FILE *lf0 = fopen("ashwood_diag.txt", "w");
    if (lf0) { fprintf(lf0, "=== ashwood3d GLTF load log ===\n"); fclose(lf0); }
    int loaded = 0;
    for (uint32_t i = 0; i < ASH_MOD_COUNT; i++) {
        if (load_one_model(dev, ctx, i, g_model_paths[i])) loaded++;
    }
    FILE *lf1 = fopen("ashwood_diag.txt", "a");
    if (lf1) { fprintf(lf1, "TOTAL LOADED: %d / %d\n", loaded, (int)ASH_MOD_COUNT); fclose(lf1); }
    return loaded;
}

uint32_t ashwood_gltf_count(void) {
    uint32_t c = 0;
    for (uint32_t i = 0; i < ASH_MOD_COUNT; i++) if (g_models[i].loaded) c++;
    return c;
}

void ashwood_gltf_free_all(void) {
    for (uint32_t i = 0; i < ASH_MOD_COUNT; i++) {
        GltfModel *M = &g_models[i];
        for (uint32_t p = 0; p < M->prim_count; p++) { COM_REL(M->prims[p].vb); COM_REL(M->prims[p].ib); }
        for (uint32_t t = 0; t < M->tex_count; t++) { COM_REL(M->texs[t]); }
        if (M->data) { cgltf_free(M->data); M->data = NULL; }
        M->loaded = 0;
    }
    COM_REL(g_white_srv); COM_REL(g_white_tex);
}

void ashwood_gltf_draw_all(
    void *d3d_ctx, void *cb_bones_v, void *cb_model_v,
    void *vs_static_v, void *vs_skinned_v, void *ps_lit_v,
    void *layout_static_v, void *layout_skinned_v, void *sampler_v,
    const AshwoodModelDraw *draws, uint32_t count,
    uint32_t *io_draw_calls)
{
    if (!draws || count == 0) return;
    ID3D11DeviceContext *ctx = (ID3D11DeviceContext *)d3d_ctx;
    ID3D11Buffer *cb_bones = (ID3D11Buffer *)cb_bones_v;
    ID3D11Buffer *cb_model = (ID3D11Buffer *)cb_model_v;
    ID3D11VertexShader *vs_st = (ID3D11VertexShader *)vs_static_v;
    ID3D11VertexShader *vs_sk = (ID3D11VertexShader *)vs_skinned_v;
    ID3D11PixelShader *ps = (ID3D11PixelShader *)ps_lit_v;
    ID3D11InputLayout *il_st = (ID3D11InputLayout *)layout_static_v;
    ID3D11InputLayout *il_sk = (ID3D11InputLayout *)layout_skinned_v;
    ID3D11SamplerState *samp = (ID3D11SamplerState *)sampler_v;

    ID3D11DeviceContext_PSSetShader(ctx, ps, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &samp);
    ID3D11DeviceContext_VSSetConstantBuffers(ctx, 1, 1, &cb_model);
    ID3D11DeviceContext_PSSetConstantBuffers(ctx, 1, 1, &cb_model);
    ID3D11DeviceContext_VSSetConstantBuffers(ctx, 2, 1, &cb_bones);

    static float bones[MAX_BONES][16];
    D3D11_MAPPED_SUBRESOURCE ms;
    for (uint32_t di = 0; di < count; di++) {
        const AshwoodModelDraw *d = &draws[di];
        if (d->model_id >= ASH_MOD_COUNT) continue;
        GltfModel *M = &g_models[d->model_id];
        if (!M->loaded) continue;

        if (M->is_skinned) {
            sample_animation(M->data, d->anim_clip, d->anim_time, bones);
            if (SUCCEEDED(ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)cb_bones, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
                memcpy(ms.pData, bones, sizeof(bones));
                ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)cb_bones, 0);
            }
        }

        // Normalize model so height = 1.0 and bottom rests on Y = 0.0
        float norm[16]; m4_ident(norm);
        norm[0] = norm[5] = norm[10] = M->norm_scale;
        norm[12] = -M->cx * M->norm_scale;
        norm[13] = -M->min_y * M->norm_scale;
        norm[14] = -M->cz * M->norm_scale;
        float base_w[16]; m4_mul(base_w, d->model, norm);

        for (uint32_t p = 0; p < M->prim_count; p++) {
            GltfPrim *gp = &M->prims[p];
            if (!gp->vb || !gp->ib || gp->ic == 0) continue;

            ModelCB mcb;
            if (gp->skinned) {
                memcpy(mcb.model, base_w, 64);
            } else {
                m4_mul(mcb.model, base_w, gp->node_local);
            }
            for (int c = 0; c < 4; c++) mcb.tint[c] = d->tint[c] * gp->base_col[c];
            mcb.params[0] = gp->rough;
            mcb.params[1] = gp->tex_srv ? 1.0f : 0.0f;
            mcb.params[2] = 0.0f; mcb.params[3] = 0.0f;

            if (SUCCEEDED(ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)cb_model, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
                memcpy(ms.pData, &mcb, sizeof(mcb));
                ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)cb_model, 0);
            }

            ID3D11ShaderResourceView *srv = gp->tex_srv ? gp->tex_srv : g_white_srv;
            ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &srv);

            UINT stride = gp->skinned ? sizeof(SkinV) : sizeof(StaticV), zero = 0;
            ID3D11DeviceContext_IASetInputLayout(ctx, gp->skinned ? il_sk : il_st);
            ID3D11DeviceContext_VSSetShader(ctx, gp->skinned ? vs_sk : vs_st, NULL, 0);
            ID3D11DeviceContext_IASetVertexBuffers(ctx, 0, 1, &gp->vb, &stride, &zero);
            ID3D11DeviceContext_IASetIndexBuffer(ctx, gp->ib, DXGI_FORMAT_R32_UINT, 0);
            ID3D11DeviceContext_DrawIndexed(ctx, gp->ic, 0, 0);
            (*io_draw_calls)++;
        }
    }
}
#endif
