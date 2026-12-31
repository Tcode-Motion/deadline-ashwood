#ifndef ASHWOOD_NATIVE_H
#define ASHWOOD_NATIVE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AshwoodInput {
    float    mouse_dx;
    float    mouse_dy;
    float    mouse_x;
    float    mouse_y;
    uint32_t keys_down;
    uint32_t keys_pressed;
    uint32_t mouse_down;
    uint32_t mouse_pressed;
    uint32_t width;
    uint32_t height;
    uint32_t flags; // bit 0=closed, 1=focused, 2=resized, 3=pointer_locked
    uint32_t _pad;
} AshwoodInput;

#define ASH_KEY_W      (1u << 0)
#define ASH_KEY_A      (1u << 1)
#define ASH_KEY_S      (1u << 2)
#define ASH_KEY_D      (1u << 3)
#define ASH_KEY_SHIFT  (1u << 4)
#define ASH_KEY_CTRL   (1u << 5)
#define ASH_KEY_SPACE  (1u << 6)
#define ASH_KEY_R      (1u << 7)
#define ASH_KEY_E      (1u << 8)
#define ASH_KEY_F      (1u << 9)
#define ASH_KEY_G      (1u << 10)
#define ASH_KEY_Q      (1u << 11)
#define ASH_KEY_M      (1u << 12)
#define ASH_KEY_P      (1u << 13)
#define ASH_KEY_ESC    (1u << 14)
#define ASH_KEY_ENTER  (1u << 15)
#define ASH_KEY_1      (1u << 16)
#define ASH_KEY_2      (1u << 17)
#define ASH_KEY_3      (1u << 18)
#define ASH_KEY_4      (1u << 19)
#define ASH_KEY_F3     (1u << 20)
#define ASH_KEY_TAB    (1u << 21)
#define ASH_KEY_J      (1u << 22)
#define ASH_KEY_K      (1u << 23)
#define ASH_KEY_LEFT   (1u << 24)
#define ASH_KEY_RIGHT  (1u << 25)
#define ASH_KEY_UP     (1u << 26)
#define ASH_KEY_DOWN   (1u << 27)
#define ASH_KEY_T      (1u << 28)
#define ASH_KEY_F12    (1u << 29)
#define ASH_KEY_5      (1u << 30)
#define ASH_KEY_6      (1u << 31)

typedef struct AshwoodFrameCB {
    float view_proj[16];
    float cam_pos[4];
    float sun_dir[4];
    float sun_color[4];
    float fog_color[4];
    float flash_pos[4];
    float flash_col[4];
    float viewport[4];
} AshwoodFrameCB;

typedef struct AshwoodInstance {
    float model[16];
    float color[4];
    float params[4]; // x=roughness, y=emissive, z=mesh_id, w=flags
} AshwoodInstance;

typedef struct AshwoodUIQuad {
    float x, y, w, h;
    float u0, v0, u1, v1;
    uint32_t rgba;
    uint32_t textured;
    uint32_t _p0, _p1;
} AshwoodUIQuad;

// Real GLB model draw command (rendered with real textures + optional skeletal animation!)
typedef struct AshwoodModelDraw {
    float    model[16];
    float    tint[4];     // linear RGBA multiplier (flash/damage)
    uint32_t model_id;    // 0..23
    uint32_t anim_clip;   // clip index (e.g. 0=idle, 1=walk, 2=run, ...)
    float    anim_time;   // seconds
    uint32_t flags;       // bit 0 = looping
} AshwoodModelDraw;

// Built-in procedural mesh IDs (ground/tracers/particles/weapons)
enum {
    ASH_MESH_BOX      = 0,
    ASH_MESH_CYLINDER = 1,
    ASH_MESH_SPHERE   = 2,
    ASH_MESH_CONE     = 3,
    ASH_MESH_PLANE    = 4,
    ASH_MESH_COUNT    = 5
};

// Real downloaded CC0 GLB Model IDs
enum {
    ASH_MOD_HERO        = 0,
    ASH_MOD_WALKER      = 1,
    ASH_MOD_RUNNER      = 2,
    ASH_MOD_BRUTE       = 3,
    ASH_MOD_POLICE_CAR  = 4,
    ASH_MOD_SEDAN       = 5,
    ASH_MOD_FIRE_TRUCK  = 6,
    ASH_MOD_HEAVY_TRUCK = 7,
    ASH_MOD_BARREL      = 8,
    ASH_MOD_CRATE       = 9,
    ASH_MOD_HOSPITAL    = 10,
    ASH_MOD_GAS_STATION = 11,
    ASH_MOD_MARKET      = 12,
    ASH_MOD_CORNER_SHOP = 13,
    ASH_MOD_TOWER       = 14,
    ASH_MOD_BANK        = 15,
    ASH_MOD_HOTEL       = 16,
    ASH_MOD_TOWN_HALL   = 17,
    ASH_MOD_SCHOOL      = 18,
    ASH_MOD_GARAGE      = 19,
    ASH_MOD_HOUSE_LARGE = 20,
    ASH_MOD_HOUSE       = 21,
    ASH_MOD_STREETLAMP  = 22,
    ASH_MOD_BENCH       = 23,
    ASH_MOD_RIFLE       = 24,
    ASH_MOD_PISTOL      = 25,
    ASH_MOD_MEDKIT      = 26,
    ASH_MOD_GASCAN      = 27,
    ASH_MOD_COUNT       = 28
};

// Audio SFX IDs (38 mature layered horror, weapon, player & environment effects!)
enum {
    ASH_SFX_PISTOL       = 0,
    ASH_SFX_SHOTGUN      = 1,
    ASH_SFX_SMG          = 2,
    ASH_SFX_RIFLE        = 3,
    ASH_SFX_MELEE        = 4,
    ASH_SFX_ZOMBIE_HIT   = 5,
    ASH_SFX_ZOMBIE_KILL  = 6,
    ASH_SFX_PLAYER_HURT  = 7,
    ASH_SFX_DASH         = 8,
    ASH_SFX_RELOAD       = 9,
    ASH_SFX_PICKUP       = 10,
    ASH_SFX_WAVE_CLEAR   = 11,
    ASH_SFX_HEADSHOT     = 12,
    ASH_SFX_STEP         = 13,
    ASH_SFX_GROAN        = 14,
    ASH_SFX_EXPLOSION    = 15,
    ASH_SFX_GRENADE_PIN  = 16,
    ASH_SFX_ZOMBIE_ROAR  = 17,
    ASH_SFX_ZOMBIE_BITE  = 18,
    ASH_SFX_KICK         = 19,
    ASH_SFX_WEAPON_SWAP  = 20,
    ASH_SFX_SIREN        = 21,
    ASH_SFX_EMPTY_CLICK  = 22,
    ASH_SFX_MAG_OUT      = 23,
    ASH_SFX_MAG_IN       = 24,
    ASH_SFX_RELOAD_DONE  = 25,
    ASH_SFX_SHELL_CLINK  = 26,
    ASH_SFX_IMPACT_STONE = 27,
    ASH_SFX_LAND_THUD    = 28,
    ASH_SFX_HEAL         = 29,
    ASH_SFX_ARMOR_HIT    = 30,
    ASH_SFX_HEARTBEAT    = 31,
    ASH_SFX_PLAYER_DEATH = 32,
    ASH_SFX_RUNNER_SCREE = 33,
    ASH_SFX_BRUTE_STOMP  = 34,
    ASH_SFX_ZOMBIE_ALERT = 35,
    ASH_SFX_DIST_BOOM    = 36,
    ASH_SFX_CAR_HUM      = 37,
    ASH_SFX_KATANA_SWING = 38,
    ASH_SFX_KATANA_HIT   = 39,
    ASH_SFX_SUN_IGNITE   = 40,
    ASH_SFX_VOCAL_KIAI   = 41,
    ASH_SFX_CAR_SMASH    = 42,
    ASH_SFX_SHEATHE      = 43,
    ASH_SFX_BREATH_IN    = 44,
    ASH_SFX_VOICE_CHANT  = 45,
    ASH_SFX_COUNT        = 46
};

// Win32 host
int32_t  ashwood_win_open(uint32_t w, uint32_t h);
void     ashwood_win_close(void);
void     ashwood_win_poll(AshwoodInput *out);
void     ashwood_win_set_lock(uint32_t locked);
void    *ashwood_win_hwnd(void);
uint64_t ashwood_now_ns(void);
uint32_t ashwood_win_autoshot(void);

// Direct3D 11 Renderer + Real GLB Assets
int32_t  ashwood_d3d_init(void *hwnd, uint32_t w, uint32_t h);
void     ashwood_d3d_shutdown(void);
void     ashwood_d3d_resize(uint32_t w, uint32_t h);
void     ashwood_d3d_request_screenshot(void);
int32_t  ashwood_d3d_render_frame(
    const AshwoodFrameCB   *frame,
    const AshwoodInstance  *insts,  uint32_t inst_count,
    const AshwoodModelDraw *models, uint32_t model_count,
    const AshwoodUIQuad    *quads,  uint32_t quad_count);
uint32_t ashwood_d3d_last_draw_calls(void);
uint32_t ashwood_d3d_loaded_models(void);

// glTF/GLB loader (internal C helpers implemented in gltf_loader.c)
int32_t  ashwood_gltf_load_all(void *d3d_dev, void *d3d_ctx);
void     ashwood_gltf_free_all(void);
uint32_t ashwood_gltf_count(void);
void     ashwood_gltf_draw_all(
    void *d3d_ctx, void *cb_bones, void *cb_model,
    void *vs_static, void *vs_skinned, void *ps_lit,
    void *layout_static, void *layout_skinned, void *sampler,
    const AshwoodModelDraw *draws, uint32_t count,
    uint32_t *io_draw_calls);

// Audio engine (miniaudio.h WASAPI on Windows, AAudio/OpenSL ES on Android)
int32_t  ashwood_sfx_init(void);
void     ashwood_sfx_shutdown(void);
void     ashwood_sfx_play(uint32_t id, float gain, float pan);
void     ashwood_sfx_set_muted(uint32_t muted);
void     ashwood_sfx_set_paused(uint32_t paused);
void     ashwood_sfx_set_volumes(float master, float sfx, float amb);

#ifdef __cplusplus
}
#endif
#endif
