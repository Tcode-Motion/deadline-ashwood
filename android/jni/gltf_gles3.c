// OpenGL ES 3.0 Real CC0 GLB Asset Loader (cgltf.h + stb_image.h + AAssetManager).
// Shares the exact same 24 .glb models and fixed parent-chain skeletal bone walk
// as the Windows D3D11 backend!
#include <GLES3/gl3.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CGLTF_IMPLEMENTATION
#include "third_party/cgltf.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include "third_party/stb_image.h"
#include "ashwood_native.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "AshwoodGLTF", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "AshwoodGLTF", __VA_ARGS__)

#define MAX_GL_PRIMS 24
#define MAX_GL_BONES 64

typedef struct GLVertStatic {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    float r, g, b, a;
} GLVertStatic;

typedef struct GLVertSkin {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    uint8_t j0, j1, j2, j3;
    float w0, w1, w2, w3;
} GLVertSkin;

typedef struct GLPrim {
    GLuint vao, vbo, ibo;
    GLsizei index_count;
    GLuint tex;
    int has_tex;
    int skinned;
} GLPrim;

typedef struct GLBoneInfo {
    int parent;
    float inv_bind[16];
    float rest_t[3], rest_r[4], rest_s[3];
    const cgltf_node *node;
} GLBoneInfo;

typedef struct GLAnimChan {
    int bone_idx;
    int path; // 0=T, 1=R, 2=S
    int count;
    float *times;
    float *vals;
} GLAnimChan;

typedef struct GLAnimClip {
    float duration;
    int num_ch;
    GLAnimChan *ch;
} GLAnimClip;

typedef struct GLModel {
    int loaded;
    int skinned;
    float auto_scale;
    float min_y;
    float cx, cz;
    int num_prims;
    GLPrim prims[MAX_GL_PRIMS];
    int num_bones;
    GLBoneInfo bones[MAX_GL_BONES];
    int num_clips;
    GLAnimClip *clips;
} GLModel;

static GLModel g_models[ASH_MOD_COUNT];
static uint32_t g_loaded_count = 0;
static GLuint g_white_tex = 0;

static const char *g_model_paths[ASH_MOD_COUNT] = {
    "characters/hero.glb",
    "zombies/walker.glb",
    "zombies/runner.glb",
    "zombies/brute.glb",
    "vehicles/police_car.glb",
    "vehicles/sedan.glb",
    "vehicles/fire_truck.glb",
    "vehicles/heavy_truck.glb",
    "environment/barrel.glb",
    "environment/crate.glb",
    "environment/hospital.glb",
    "environment/gas_station.glb",
    "environment/market.glb",
    "environment/corner_shop.glb",
    "environment/tower.glb",
    "environment/bank.glb",
    "environment/hotel.glb",
    "environment/town_hall.glb",
    "environment/school.glb",
    "environment/garage.glb",
    "environment/house_large.glb",
    "environment/house.glb",
    "environment/streetlamp.glb",
    "environment/bench.glb",
    "weapons/rifle.glb",
    "weapons/pistol.glb",
    "weapons/medkit.glb",
    "weapons/gascan.glb"
};

static void m4_id(float *m) { memset(m, 0, 64); m[0]=m[5]=m[10]=m[15]=1.0f; }
static void m4_mul(float *out, const float *a, const float *b) {
    float r[16];
    for (int c=0;c<4;c++) for (int row=0;row<4;row++) {
        r[c*4+row] = a[0*4+row]*b[c*4+0] + a[1*4+row]*b[c*4+1] + a[2*4+row]*b[c*4+2] + a[3*4+row]*b[c*4+3];
    }
    memcpy(out, r, 64);
}
static void m4_trs(float *m, const float *t, const float *q, const float *s) {
    float x=q[0], y=q[1], z=q[2], w=q[3];
    float xx=x*x, yy=y*y, zz=z*z, xy=x*y, xz=x*z, yz=y*z, wx=w*x, wy=w*y, wz=w*z;
    m[0] = (1-2*(yy+zz))*s[0]; m[1] = 2*(xy+wz)*s[0];     m[2]  = 2*(xz-wy)*s[0];     m[3]=0;
    m[4] = 2*(xy-wz)*s[1];     m[5] = (1-2*(xx+zz))*s[1]; m[6]  = 2*(yz+wx)*s[1];     m[7]=0;
    m[8] = 2*(xz+wy)*s[2];     m[9] = 2*(yz-wx)*s[2];     m[10] = (1-2*(xx+yy))*s[2]; m[11]=0;
    m[12]= t[0];               m[13]= t[1];               m[14] = t[2];               m[15]=1;
}
static void quat_nlerp(float *out, const float *a, const float *b, float t) {
    float dot = a[0]*b[0]+a[1]*b[1]+a[2]*b[2]+a[3]*b[3];
    float s = (dot < 0.0f) ? -1.0f : 1.0f;
    float r[4] = { a[0]+(b[0]*s-a[0])*t, a[1]+(b[1]*s-a[1])*t, a[2]+(b[2]*s-a[2])*t, a[3]+(b[3]*s-a[3])*t };
    float l = sqrtf(r[0]*r[0]+r[1]*r[1]+r[2]*r[2]+r[3]*r[3]);
    if (l > 1e-6f) { out[0]=r[0]/l; out[1]=r[1]/l; out[2]=r[2]/l; out[3]=r[3]/l; }
    else { out[0]=0; out[1]=0; out[2]=0; out[3]=1; }
}

static GLuint make_white_tex(void) {
    GLuint t = 0;
    uint8_t px[4] = { 255, 255, 255, 255 };
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    return t;
}

static GLuint upload_image_rgba(const uint8_t *buf, size_t len) {
    int w=0, h=0, n=0;
    uint8_t *px = stbi_load_from_memory(buf, (int)len, &w, &h, &n, 4);
    if (!px) return 0;
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glGenerateMipmap(GL_TEXTURE_2D);
    stbi_image_free(px);
    return t;
}

static void read_acc_f(const cgltf_accessor *a, size_t i, float *out, int n) {
    cgltf_accessor_read_float(a, i, out, (cgltf_size)n);
}

static int load_one_glb(AAssetManager *mgr, uint32_t id, const char *rel) {
    AAsset *asset = AAssetManager_open(mgr, rel, AASSET_MODE_BUFFER);
    if (!asset) { LOGE("Missing asset: %s", rel); return 0; }
    size_t sz = (size_t)AAsset_getLength(asset);
    uint8_t *data = (uint8_t *)malloc(sz);
    if (!data) { AAsset_close(asset); return 0; }
    AAsset_read(asset, data, sz);
    AAsset_close(asset);

    cgltf_options opt; memset(&opt, 0, sizeof(opt));
    cgltf_data *gl = NULL;
    if (cgltf_parse(&opt, data, sz, &gl) != cgltf_result_success) {
        free(data); LOGE("cgltf_parse failed: %s", rel); return 0;
    }
    if (cgltf_load_buffers(&opt, gl, NULL) != cgltf_result_success) {
        cgltf_free(gl); free(data); LOGE("cgltf_load_buffers failed: %s", rel); return 0;
    }

    GLModel *md = &g_models[id];
    memset(md, 0, sizeof(*md));
    float bmin[3] = {1e9f,1e9f,1e9f}, bmax[3] = {-1e9f,-1e9f,-1e9f};

    // Load skeleton if present
    if (gl->skins_count > 0 && gl->skins[0].joints_count > 0) {
        const cgltf_skin *sk = &gl->skins[0];
        md->skinned = 1;
        md->num_bones = (int)(sk->joints_count < MAX_GL_BONES ? sk->joints_count : MAX_GL_BONES);
        for (int b = 0; b < md->num_bones; b++) {
            const cgltf_node *jn = sk->joints[b];
            md->bones[b].node = jn;
            md->bones[b].parent = -1;
            if (sk->inverse_bind_matrices) {
                cgltf_accessor_read_float(sk->inverse_bind_matrices, (cgltf_size)b, md->bones[b].inv_bind, 16);
            } else {
                m4_id(md->bones[b].inv_bind);
            }
            if (jn->has_translation) memcpy(md->bones[b].rest_t, jn->translation, 12);
            if (jn->has_rotation)    memcpy(md->bones[b].rest_r, jn->rotation, 16);
            else { md->bones[b].rest_r[3] = 1.0f; }
            if (jn->has_scale)       memcpy(md->bones[b].rest_s, jn->scale, 12);
            else { md->bones[b].rest_s[0]=md->bones[b].rest_s[1]=md->bones[b].rest_s[2]=1.0f; }
        }
        for (int b = 0; b < md->num_bones; b++) {
            for (int p = 0; p < md->num_bones; p++) {
                if (md->bones[b].node->parent == md->bones[p].node) { md->bones[b].parent = p; break; }
            }
        }
        // Load animation clips
        if (gl->animations_count > 0) {
            md->num_clips = (int)gl->animations_count;
            md->clips = (GLAnimClip *)calloc((size_t)md->num_clips, sizeof(GLAnimClip));
            for (int ci = 0; ci < md->num_clips; ci++) {
                const cgltf_animation *an = &gl->animations[ci];
                GLAnimClip *cl = &md->clips[ci];
                cl->ch = (GLAnimChan *)calloc(an->channels_count, sizeof(GLAnimChan));
                int out_c = 0;
                for (size_t k = 0; k < an->channels_count; k++) {
                    const cgltf_animation_channel *ch = &an->channels[k];
                    int bi = -1;
                    for (int b = 0; b < md->num_bones; b++) if (md->bones[b].node == ch->target_node) { bi = b; break; }
                    if (bi < 0 || !ch->sampler || !ch->sampler->input || !ch->sampler->output) continue;
                    int path = (ch->target_path == cgltf_animation_path_type_translation) ? 0
                             : (ch->target_path == cgltf_animation_path_type_rotation)    ? 1
                             : (ch->target_path == cgltf_animation_path_type_scale)       ? 2 : -1;
                    if (path < 0) continue;
                    int cnt = (int)ch->sampler->input->count;
                    int nc = (path == 1) ? 4 : 3;
                    float *tm = (float *)malloc((size_t)cnt * sizeof(float));
                    float *vl = (float *)malloc((size_t)cnt * (size_t)nc * sizeof(float));
                    for (int j = 0; j < cnt; j++) {
                        cgltf_accessor_read_float(ch->sampler->input, (cgltf_size)j, &tm[j], 1);
                        cgltf_accessor_read_float(ch->sampler->output, (cgltf_size)j, &vl[j*nc], (cgltf_size)nc);
                        if (tm[j] > cl->duration) cl->duration = tm[j];
                    }
                    cl->ch[out_c].bone_idx = bi;
                    cl->ch[out_c].path = path;
                    cl->ch[out_c].count = cnt;
                    cl->ch[out_c].times = tm;
                    cl->ch[out_c].vals = vl;
                    out_c++;
                }
                cl->num_ch = out_c;
            }
        }
    }

    // Load textures
    GLuint *tex_ids = (GLuint *)calloc(gl->images_count + 1, sizeof(GLuint));
    for (size_t im = 0; im < gl->images_count; im++) {
        const cgltf_image *img = &gl->images[im];
        if (img->buffer_view && img->buffer_view->buffer && img->buffer_view->buffer->data) {
            const uint8_t *p = (const uint8_t *)img->buffer_view->buffer->data + img->buffer_view->offset;
            tex_ids[im] = upload_image_rgba(p, img->buffer_view->size);
        }
    }

    // Build GPU primitives
    for (size_t ni = 0; ni < gl->nodes_count && md->num_prims < MAX_GL_PRIMS; ni++) {
        const cgltf_node *nd = &gl->nodes[ni];
        if (!nd->mesh) continue;
        float nw[16];
        cgltf_node_transform_world(nd, nw);
        for (size_t pi = 0; pi < nd->mesh->primitives_count && md->num_prims < MAX_GL_PRIMS; pi++) {
            const cgltf_primitive *pr = &nd->mesh->primitives[pi];
            if (pr->type != cgltf_primitive_type_triangles) continue;
            const cgltf_accessor *pos = NULL, *nrm = NULL, *uv = NULL, *col = NULL, *jnt = NULL, *wt = NULL;
            for (size_t ai = 0; ai < pr->attributes_count; ai++) {
                const cgltf_attribute *at = &pr->attributes[ai];
                if (at->type == cgltf_attribute_type_position) pos = at->data;
                else if (at->type == cgltf_attribute_type_normal) nrm = at->data;
                else if (at->type == cgltf_attribute_type_texcoord && at->index == 0) uv = at->data;
                else if (at->type == cgltf_attribute_type_color && at->index == 0) col = at->data;
                else if (at->type == cgltf_attribute_type_joints && at->index == 0) jnt = at->data;
                else if (at->type == cgltf_attribute_type_weights && at->index == 0) wt = at->data;
            }
            if (!pos) continue;
            size_t nv = pos->count;
            float base_c[4] = {1,1,1,1};
            GLuint tex = g_white_tex;
            int has_tex = 0;
            if (pr->material && pr->material->has_pbr_metallic_roughness) {
                memcpy(base_c, pr->material->pbr_metallic_roughness.base_color_factor, 16);
                const cgltf_texture *tx = pr->material->pbr_metallic_roughness.base_color_texture.texture;
                if (tx && tx->image) {
                    size_t idx = (size_t)(tx->image - gl->images);
                    if (idx < gl->images_count && tex_ids[idx]) { tex = tex_ids[idx]; has_tex = 1; }
                }
            }
            int is_sk = (md->skinned && md->num_clips > 0 && jnt && wt);
            GLPrim *gp = &md->prims[md->num_prims++];
            gp->tex = tex;
            gp->has_tex = has_tex;
            gp->skinned = is_sk;

            glGenVertexArrays(1, &gp->vao);
            glBindVertexArray(gp->vao);
            glGenBuffers(1, &gp->vbo);
            glBindBuffer(GL_ARRAY_BUFFER, gp->vbo);

            if (is_sk) {
                GLVertSkin *vs = (GLVertSkin *)calloc(nv, sizeof(GLVertSkin));
                for (size_t i = 0; i < nv; i++) {
                    float p[3]={0}, n[3]={0,1,0}, t[2]={0}, w4[4]={1,0,0,0};
                    cgltf_uint j4[4]={0};
                    read_acc_f(pos, i, p, 3);
                    if (nrm) read_acc_f(nrm, i, n, 3);
                    if (uv)  read_acc_f(uv,  i, t, 2);
                    cgltf_accessor_read_uint(jnt, i, j4, 4);
                    read_acc_f(wt, i, w4, 4);
                    vs[i].px=p[0]; vs[i].py=p[1]; vs[i].pz=p[2];
                    vs[i].nx=n[0]; vs[i].ny=n[1]; vs[i].nz=n[2];
                    vs[i].u=t[0];  vs[i].v=t[1];
                    vs[i].j0=(uint8_t)j4[0]; vs[i].j1=(uint8_t)j4[1]; vs[i].j2=(uint8_t)j4[2]; vs[i].j3=(uint8_t)j4[3];
                    vs[i].w0=w4[0]; vs[i].w1=w4[1]; vs[i].w2=w4[2]; vs[i].w3=w4[3];
                    for (int a=0;a<3;a++) { if (p[a]<bmin[a]) bmin[a]=p[a]; if (p[a]>bmax[a]) bmax[a]=p[a]; }
                }
                glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(nv * sizeof(GLVertSkin)), vs, GL_STATIC_DRAW);
                glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(GLVertSkin), (void*)0);
                glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(GLVertSkin), (void*)12);
                glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(GLVertSkin), (void*)24);
                glEnableVertexAttribArray(3); glVertexAttribIPointer(3, 4, GL_UNSIGNED_BYTE, sizeof(GLVertSkin), (void*)32);
                glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(GLVertSkin), (void*)36);
                free(vs);
            } else {
                GLVertStatic *vs = (GLVertStatic *)calloc(nv, sizeof(GLVertStatic));
                for (size_t i = 0; i < nv; i++) {
                    float p[3]={0}, n[3]={0,1,0}, t[2]={0}, c[4]={1,1,1,1};
                    read_acc_f(pos, i, p, 3);
                    float wp[3] = {
                        nw[0]*p[0]+nw[4]*p[1]+nw[8]*p[2]+nw[12],
                        nw[1]*p[0]+nw[5]*p[1]+nw[9]*p[2]+nw[13],
                        nw[2]*p[0]+nw[6]*p[1]+nw[10]*p[2]+nw[14]
                    };
                    if (nrm) {
                        read_acc_f(nrm, i, n, 3);
                        float wn[3] = {
                            nw[0]*n[0]+nw[4]*n[1]+nw[8]*n[2],
                            nw[1]*n[0]+nw[5]*n[1]+nw[9]*n[2],
                            nw[2]*n[0]+nw[6]*n[1]+nw[10]*n[2]
                        };
                        float nl = sqrtf(wn[0]*wn[0]+wn[1]*wn[1]+wn[2]*wn[2]);
                        if (nl > 1e-5f) { n[0]=wn[0]/nl; n[1]=wn[1]/nl; n[2]=wn[2]/nl; }
                    }
                    if (uv)  read_acc_f(uv, i, t, 2);
                    if (col) read_acc_f(col, i, c, (col->type == cgltf_type_vec3) ? 3 : 4);
                    vs[i].px=wp[0]; vs[i].py=wp[1]; vs[i].pz=wp[2];
                    vs[i].nx=n[0];  vs[i].ny=n[1];  vs[i].nz=n[2];
                    vs[i].u=t[0];   vs[i].v=t[1];
                    vs[i].r=c[0]*base_c[0]; vs[i].g=c[1]*base_c[1]; vs[i].b=c[2]*base_c[2]; vs[i].a=c[3]*base_c[3];
                    for (int a=0;a<3;a++) { if (wp[a]<bmin[a]) bmin[a]=wp[a]; if (wp[a]>bmax[a]) bmax[a]=wp[a]; }
                }
                glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(nv * sizeof(GLVertStatic)), vs, GL_STATIC_DRAW);
                glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(GLVertStatic), (void*)0);
                glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(GLVertStatic), (void*)12);
                glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(GLVertStatic), (void*)24);
                glEnableVertexAttribArray(3); glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(GLVertStatic), (void*)32);
                free(vs);
            }

            // Indices
            size_t ni_cnt = pr->indices ? pr->indices->count : nv;
            uint32_t *idx = (uint32_t *)malloc(ni_cnt * sizeof(uint32_t));
            for (size_t i = 0; i < ni_cnt; i++) {
                idx[i] = pr->indices ? (uint32_t)cgltf_accessor_read_index(pr->indices, i) : (uint32_t)i;
            }
            glGenBuffers(1, &gp->ibo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gp->ibo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(ni_cnt * sizeof(uint32_t)), idx, GL_STATIC_DRAW);
            gp->index_count = (GLsizei)ni_cnt;
            free(idx);
            glBindVertexArray(0);
        }
    }

    float hy = bmax[1] - bmin[1];
    md->auto_scale = (hy > 0.01f) ? (1.0f / hy) : 1.0f;
    md->min_y = (bmin[1] < 1e8f) ? bmin[1] : 0.0f;
    md->cx = (bmin[0] + bmax[0]) * 0.5f;
    md->cz = (bmin[2] + bmax[2]) * 0.5f;
    md->loaded = (md->num_prims > 0);
    free(tex_ids);
    cgltf_free(gl);
    free(data);
    LOGI("OK [%u] %s prims=%d skin=%d bones=%d", id, rel, md->num_prims, md->skinned, md->num_bones);
    return md->loaded;
}

int32_t ashwood_gles_gltf_load_all(AAssetManager *mgr) {
    if (!g_white_tex) g_white_tex = make_white_tex();
    g_loaded_count = 0;
    for (uint32_t i = 0; i < ASH_MOD_COUNT; i++) {
        if (load_one_glb(mgr, i, g_model_paths[i])) g_loaded_count++;
    }
    LOGI("TOTAL LOADED: %u / %u", g_loaded_count, (unsigned)ASH_MOD_COUNT);
    return (int32_t)g_loaded_count;
}

uint32_t ashwood_gles_gltf_count(void) { return g_loaded_count; }

static void eval_bones(const GLModel *md, uint32_t clip_idx, float time_s, float out_bones[MAX_GL_BONES][16]) {
    float lt[MAX_GL_BONES][3], lr[MAX_GL_BONES][4], ls[MAX_GL_BONES][3], local[MAX_GL_BONES][16];
    for (int b = 0; b < md->num_bones; b++) {
        memcpy(lt[b], md->bones[b].rest_t, 12);
        memcpy(lr[b], md->bones[b].rest_r, 16);
        memcpy(ls[b], md->bones[b].rest_s, 12);
    }
    if (md->num_clips > 0) {
        const GLAnimClip *cl = &md->clips[(int)(clip_idx % (uint32_t)md->num_clips)];
        float t = (cl->duration > 0.001f) ? fmodf(time_s, cl->duration) : 0.0f;
        if (t < 0.0f) t += cl->duration;
        for (int k = 0; k < cl->num_ch; k++) {
            const GLAnimChan *ch = &cl->ch[k];
            int cnt = ch->count;
            if (cnt <= 0) continue;
            int i0 = 0;
            while (i0 + 1 < cnt && ch->times[i0 + 1] <= t) i0++;
            int i1 = (i0 + 1 < cnt) ? i0 + 1 : i0;
            float span = ch->times[i1] - ch->times[i0];
            float f = (span > 1e-5f) ? ((t - ch->times[i0]) / span) : 0.0f;
            if (f < 0.0f) f = 0.0f;
            if (f > 1.0f) f = 1.0f;
            int bi = ch->bone_idx;
            if (ch->path == 0) {
                for (int a=0;a<3;a++) lt[bi][a] = ch->vals[i0*3+a] + (ch->vals[i1*3+a]-ch->vals[i0*3+a])*f;
            } else if (ch->path == 1) {
                quat_nlerp(lr[bi], &ch->vals[i0*4], &ch->vals[i1*4], f);
            } else {
                for (int a=0;a<3;a++) ls[bi][a] = ch->vals[i0*3+a] + (ch->vals[i1*3+a]-ch->vals[i0*3+a])*f;
            }
        }
    }
    for (int b = 0; b < md->num_bones; b++) m4_trs(local[b], lt[b], lr[b], ls[b]);
    // Safe parent-chain walk (exact fix from Windows backend — prevents bone explosions!)
    for (int b = 0; b < md->num_bones; b++) {
        float acc[16];
        memcpy(acc, local[b], 64);
        int pi = md->bones[b].parent;
        int guard = 0;
        while (pi >= 0 && pi < md->num_bones && guard++ < 64) {
            float tmp[16];
            m4_mul(tmp, local[pi], acc);
            memcpy(acc, tmp, 64);
            pi = md->bones[pi].parent;
        }
        m4_mul(out_bones[b], acc, md->bones[b].inv_bind);
    }
}

void ashwood_gles_gltf_draw_all(
    GLuint prog_st, GLuint prog_sk,
    GLint loc_vp_st, GLint loc_model_st, GLint loc_tint_st,
    GLint loc_vp_sk, GLint loc_model_sk, GLint loc_tint_sk, GLint loc_bones_sk,
    const float *vp,
    const AshwoodModelDraw *draws, uint32_t count,
    uint32_t *io_draws)
{
    for (uint32_t i = 0; i < count; i++) {
        const AshwoodModelDraw *dr = &draws[i];
        if (dr->model_id >= ASH_MOD_COUNT) continue;
        const GLModel *md = &g_models[dr->model_id];
        if (!md->loaded) continue;

        float norm[16], world[16];
        m4_id(norm);
        norm[0] = norm[5] = norm[10] = md->auto_scale;
        norm[12] = -md->cx * md->auto_scale;
        norm[13] = -md->min_y * md->auto_scale;
        norm[14] = -md->cz * md->auto_scale;
        m4_mul(world, dr->model, norm);

        float bones[MAX_GL_BONES][16];
        if (md->skinned && md->num_clips > 0) {
            eval_bones(md, dr->anim_clip, dr->anim_time, bones);
            glUseProgram(prog_sk);
            glUniformMatrix4fv(loc_vp_sk, 1, GL_FALSE, vp);
            glUniformMatrix4fv(loc_model_sk, 1, GL_FALSE, world);
            glUniform4fv(loc_tint_sk, 1, dr->tint);
            glUniformMatrix4fv(loc_bones_sk, md->num_bones, GL_FALSE, &bones[0][0]);
        } else {
            glUseProgram(prog_st);
            glUniformMatrix4fv(loc_vp_st, 1, GL_FALSE, vp);
            glUniformMatrix4fv(loc_model_st, 1, GL_FALSE, world);
            glUniform4fv(loc_tint_st, 1, dr->tint);
        }

        for (int p = 0; p < md->num_prims; p++) {
            const GLPrim *gp = &md->prims[p];
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, gp->tex);
            glBindVertexArray(gp->vao);
            glDrawElements(GL_TRIANGLES, gp->index_count, GL_UNSIGNED_INT, 0);
            if (io_draws) (*io_draws)++;
        }
    }
    glBindVertexArray(0);
}
