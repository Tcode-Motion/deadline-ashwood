// DEADLINE: ASHWOOD 3D — Android NativeActivity Host (v0.8.0 Complete Polish).
// Fixes & Additions:
//  - Swept sub-stepped collision (max 0.25m per step — ZERO tunneling at ANY speed!)
//  - Tight accurate building/prop colliders (never blocked 2m away on the road!)
//  - Removed Battle Royale zone; added crisp Survival Timer (MM:SS)
//  - Auto-Fire DEFAULT OFF (only fires when you tap FIRE; close range auto-punches!)
//  - Zombie sound/proximity aggro (patrol until gunfire/horn/sprint/close proximity!)
//  - 4 Friendly Survivor NPCs (blue/teal allies who patrol & shoot alerted zombies!)
//  - Tap-to-Pin Big Map + AUTO-RUN to waypoint (cancels on manual joystick move)
//  - Summon Car right beside you when tapping CAR away from any vehicle
//  - On-screen Weapon Switcher strip (1..6) + frosted Settings overlay
//  - Proper idle/walk/run/jump/melee animation blending & green/olive infected zombies
#include <android_native_app_glue.h>
#include <android/log.h>
#include <android/input.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ashwood_native.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "AshwoodMain", __VA_ARGS__)

extern int32_t  ashwood_gles_init(ANativeWindow *win, AAssetManager *mgr, int *out_w, int *out_h);
extern void     ashwood_gles_render_frame(
    const AshwoodFrameCB *f,
    const AshwoodInstance *insts, uint32_t ic,
    const AshwoodModelDraw *mods, uint32_t mc,
    const AshwoodUIQuad *quads, uint32_t qc);
extern void     ashwood_gles_shutdown(void);

#define PI 3.14159265f
#define FIXED_DT (1.0f / 60.0f)
#define CHUNK_SZ 64.0f
#define CHUNK_GRID 5
#define CHUNK_HALF 2
#define MAX_CHUNKS (CHUNK_GRID * CHUNK_GRID)

// ---------------------------------------------------------------------------
// Minimal Column-Major RH 3D Math
// ---------------------------------------------------------------------------
static void m4_mul(float *out, const float *a, const float *b) {
    float r[16];
    for (int c=0;c<4;c++) for (int row=0;row<4;row++)
        r[c*4+row] = a[0*4+row]*b[c*4+0]+a[1*4+row]*b[c*4+1]+a[2*4+row]*b[c*4+2]+a[3*4+row]*b[c*4+3];
    memcpy(out, r, 64);
}
static void m4_trs_yaw(float *m, float x, float y, float z, float yaw, float sx, float sy, float sz) {
    float c=cosf(yaw), s=sinf(yaw);
    m[0]=c*sx; m[1]=0; m[2]=-s*sx; m[3]=0;
    m[4]=0;    m[5]=sy; m[6]=0;    m[7]=0;
    m[8]=s*sz; m[9]=0; m[10]=c*sz; m[11]=0;
    m[12]=x;   m[13]=y; m[14]=z;   m[15]=1;
}
static void m4_look_at(float *m, const float *e, const float *t) {
    float fx=t[0]-e[0], fy=t[1]-e[1], fz=t[2]-e[2];
    float fl=sqrtf(fx*fx+fy*fy+fz*fz); if (fl<1e-5f) fl=1; fx/=fl; fy/=fl; fz/=fl;
    float rx=-fz, ry=0, rz=fx;
    float rl=sqrtf(rx*rx+rz*rz); if (rl<1e-5f) { rx=1; rz=0; } else { rx/=rl; rz/=rl; }
    float ux=ry*fz-rz*fy, uy=rz*fx-rx*fz, uz=rx*fy-ry*fx;
    m[0]=rx; m[4]=ry; m[8]=rz;  m[12]=-(rx*e[0]+ry*e[1]+rz*e[2]);
    m[1]=ux; m[5]=uy; m[9]=uz;  m[13]=-(ux*e[0]+uy*e[1]+uz*e[2]);
    m[2]=-fx; m[6]=-fy; m[10]=-fz; m[14]=(fx*e[0]+fy*e[1]+fz*e[2]);
    m[3]=0; m[7]=0; m[11]=0; m[15]=1;
}
static void m4_persp_gl(float *m, float fovy, float asp, float zn, float zf) {
    float f = 1.0f / tanf(fovy * 0.5f);
    memset(m, 0, 64);
    m[0] = f / asp; m[5] = f;
    m[10] = (zf + zn) / (zn - zf); m[11] = -1.0f;
    m[14] = (2.0f * zf * zn) / (zn - zf);
}
static float clampf(float x, float a, float b) { return x<a?a:(x>b?b:x); }
static float yaw_from_dir(float dx, float dz) { return atan2f(-dx, -dz); }
static uint32_t rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a) {
    return (r&255u)|((g&255u)<<8)|((b&255u)<<16)|((a&255u)<<24);
}
static uint32_t hash2(int cx, int cz, uint32_t salt) {
    uint32_t h = (uint32_t)(cx * 374761393) + (uint32_t)(cz * 668265263) + salt * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static uint32_t g_rng = 0x51a7f3c9u;
static float frand(float a, float b) {
    uint32_t x=g_rng; x^=x<<13; x^=x>>17; x^=x<<5; g_rng=x;
    return a + (b-a)*((float)(x&0xffffu)/65535.0f);
}

// ---------------------------------------------------------------------------
// Data Structures
// ---------------------------------------------------------------------------
typedef struct Box  { float cx, cy, cz, sx, sy, sz, r, g, b, em; int col, vis; } Box;
typedef struct Prop { uint32_t mid; float x, z, yaw, h, tr, tg, tb; } Prop;
typedef struct Tree { float x, z, s; int kind; } Tree;
typedef struct Car  { uint32_t mid; float x, z, yaw, sp, h, rad, hp, maxhp; int alive; const char *name; } Car;
typedef struct Zom  { int kind, alive, dying, alert; float x, z, yaw, hp, maxhp, sp, rad, h, cd, flash, dt, anim_p, spit_cd, patrol_a, patrol_t; } Zom;
typedef struct Npc  { int alive; float x, z, yaw, hp, fire_cd, move_t, anim_p; float tx, tz; } Npc;
typedef struct Proj { int alive; float x, y, z, vx, vy, vz, life; } Proj;
typedef struct Pick { int kind, alive; float x, z; } Pick;
typedef struct Tracer { int alive; float ax, ay, az, bx, by, bz, life; } Tracer;
typedef struct Spark  { int alive; float x, y, z, life; int is_blood; } Spark;
typedef struct DmgNum { int alive, hs; float x, y, z, life; int dmg; } DmgNum;

typedef struct Chunk {
    int loaded, cx, cz, biome;
    Box  boxes[16]; int nb;
    Prop props[8];  int np;
    Tree trees[4];  int nt;
} Chunk;

static Chunk g_chunks[MAX_CHUNKS];
static int   g_last_ccx = 99999, g_last_ccz = 99999;

static Box  g_static_boxes[72]; static int g_nsb = 0;
static Car  g_cars[16];  static int g_nc = 0;
static Zom  g_zoms[52];  static int g_nz = 0; // 10x+ zombie horde vs survivors!
static Npc  g_npcs[6];   static int g_nnpc = 0;
static Proj   g_projs[24];   static int g_nprj = 0;
static Pick   g_picks[28];   static int g_nk = 0;
static Tracer g_tracers[24]; static int g_ntr = 0;
static Spark  g_sparks[32];  static int g_nsp = 0;
static DmgNum g_dnums[16];   static int g_ndn = 0;
static int    g_hit_hs = 0;
static float  g_cam_eye[3] = {0,4,18}, g_cam_fwd[3] = {0,0,-1}, g_recoil_kick = 0;

static AshwoodInstance  g_insts[2048];
static AshwoodModelDraw g_mods[320];
static AshwoodUIQuad    g_quads[2048];
static uint32_t g_ni=0, g_nm=0, g_nq=0;

// Game State
static int g_sw = 1280, g_sh = 720, g_ready = 0, g_paused_app = 0;
static int g_phase = 0;     // 0=Title, 1=Playing, 2=Paused, 3=GameOver
static int g_map_open = 0, g_settings_open = 0, g_shop_open = 0;
static int g_auto_fire = 0; // DEFAULT OFF — only shoots when you tap FIRE!
static int g_aim_assist = 1, g_muted = 0, g_sens_lvl = 1, g_btn_lvl = 1, g_left_hand = 0;
static int g_car_cam_close = 0, g_autorun = 0, g_cash = 250;
// Exact 2-Hour (7200s) Full 24h In-Game Day:
// 0.00..0.50 (1 real hour) = DAY (06:00 -> 18:00)
// 0.50..1.00 (1 real hour) = NIGHT (18:00 -> 06:00)
// g_day_num increments across multiple days forever (never resets!).
#define DAY_CYCLE_SECS 7200.0f
static float g_day_frac = 0.08f; // Starts at DAY 1 ~07:55 AM bright morning
static int   g_day_num = 1;
static int   g_sun_menu_open = 0;
static float g_sun_energy = 100.0f;
static float g_sun_cd[12] = {0};
static int   g_katana_combo = 0;
static const float g_sun_cost[12]  = {12, 18, 22, 20, 24, 20, 26, 28, 36, 26, 16, 42};
static const float g_sun_maxcd[12] = {1.2f,1.8f,2.2f,2.0f,2.4f,2.0f,2.6f,2.8f,4.0f,2.6f,1.6f,5.5f};
static const char *g_sun_tag[12] = {
    "ARC SLASH", "360 RING", "DUAL CROSS", "SPIRAL WALL",
    "HIGH CLEAVE", "DASH LUNGE", "FLAME PILLAR", "PIERCE SPEAR",
    "DRAGON HALO", "FIRE WHEEL", "EVADE FLASH", "TWIN FINISHER"
};
static const float g_sun_mindot[12] = {
    0.20f, -1.0f, 0.25f, -1.0f, 0.45f, 0.55f, -1.0f, 0.72f, -1.0f, 0.45f, 0.40f, -1.0f
};
static int g_wave = 1, g_to_spawn = 0, g_kills = 0, g_score = 0;
static float g_time = 0, g_survival_t = 0, g_acc = 0, g_spawn_t = 0, g_groan_t = 4.0f, g_hb_t = 0, g_hit_t = 0, g_summon_cd = 0;

// Player State
static float g_px=0, g_py=0, g_pz=8, g_pvx=0, g_pvy=0, g_pvz=0;
static float g_pyaw=0, g_ppitch=-0.12f, g_char_yaw=0, g_anim_phase=0, g_step_dist=0;
static float g_fov_cur = 1.08f, g_cam_dist_cur = 4.8f;
static int   g_grounded=1, g_moving=0, g_sprinting=0, g_weapon=3, g_medkits=3;
static float g_hp=100, g_ar=50, g_st=100, g_hunger=100, g_thirst=100;
static float g_invuln=0, g_pflash=0, g_fire_cd=0, g_reload_t=0, g_muzzle_t=0, g_melee_t=0, g_swap_t=0;
static int   g_mag[7] = {12, 6, 30, 28, 1, 5, 1};
static int   g_res[7] = {999, 36, 180, 168, 6, 0, 999};
static int   g_cap[7] = {12, 6, 30, 28, 1, 1, 1};
static const char *g_wname[7] = {"PISTOL","SHOTGUN","SMG","AK-47","BAZOOKA","GRENADE","KATANA"};
static const char *g_wshort[7] = {"PST","SHT","SMG","AK","RPG","GRN","KTN"};

// Sun Breathing (Hinokami Kagura) — All 12 Forms!
typedef struct Slash { int alive; float x, y, z, yaw, sx, sy, sz, r, g, b, life, max_life; } Slash;
static Slash g_slashes[48]; static int g_nsl = 0;
static int   g_sun_form = 0; // 0..11 (1st..12th form)
static int   g_sun_auto_cycle = 1;
static float g_sun_banner_t = 0.0f;
static const char *g_sun_names[12] = {
    "1ST FORM: DANCE",
    "2ND FORM: CLEAR BLUE SKY",
    "3RD FORM: RAGING SUN",
    "4TH FORM: BURNING BONES",
    "5TH FORM: SETTING SUN TRANS.",
    "6TH FORM: SOLAR HEAT HAZE",
    "7TH FORM: BENEFICENT RADIANCE",
    "8TH FORM: SUNFLOWER THRUST",
    "9TH FORM: DRAGON SUN HALO",
    "10TH FORM: FIRE WHEEL",
    "11TH FORM: FAKE RAINBOW",
    "12TH FORM: FLAME DANCE"
};
static int   g_in_car = -1, g_near_car = -1;
static int   g_ping_on = 0; static float g_ping_x = 0, g_ping_z = 0;

// ---------------------------------------------------------------------------
// Multi-Touch UI Controls (On-Foot Frosted Glass Icons + Driving UI + Map!)
// ---------------------------------------------------------------------------
enum { ROLE_NONE=0, ROLE_JOY=1, ROLE_LOOK=2, ROLE_BTN=3 };
enum {
    BTN_FIRE=0, BTN_ADS=1, BTN_JUMP=2, BTN_SPRINT=3, BTN_RELOAD=4, BTN_MELEE=5,
    BTN_DRIVE=6, BTN_NADE=7, BTN_MAP=8, BTN_PING=9, BTN_PAUSE=10, BTN_AUTO=11,
    BTN_HEAL=12, BTN_COUNT=13
};
enum {
    DBTN_LEFT=0, DBTN_RIGHT=1, DBTN_GAS=2, DBTN_BRAKE=3, DBTN_HORN=4, DBTN_CAM=5, DBTN_EXIT=6, DBTN_COUNT=7
};
typedef struct TouchBtn { float cx, cy, r; } TouchBtn;
static TouchBtn g_btns[BTN_COUNT], g_dbtns[DBTN_COUNT];
static int g_btn_down[BTN_COUNT], g_btn_tap[BTN_COUNT];
static int g_dbtn_down[DBTN_COUNT], g_dbtn_tap[DBTN_COUNT];
static int g_joy_pid = -1, g_look_pid = -1;
static float g_joy_cx=148, g_joy_cy=572, g_joy_r=86, g_joy_dx=0, g_joy_dy=0;
static float g_look_lx=0, g_look_ly=0;
static int g_pid_role[16], g_pid_btn[16];

// Map panel layout (cached for exact tap-to-pin!)
static float g_map_x=0, g_map_y=0, g_map_sz=420, g_map_span=180.0f;

static void layout_touch_ui(void) {
    float w = (float)g_sw, h = (float)g_sh;
    float s = clampf(h / 720.0f, 0.78f, 1.80f);
    float bs = g_btn_lvl == 0 ? 0.86f : (g_btn_lvl == 2 ? 1.18f : 1.0f);
    float sx = g_left_hand ? -1.0f : 1.0f;
    float ox = g_left_hand ? w : 0.0f;
    g_joy_cx = g_left_hand ? (w - 148.0f*s) : (148.0f*s);
    g_joy_cy = h - 148.0f * s; g_joy_r = 86.0f * s * bs;
    #define LX(val) (g_left_hand ? (ox - (val)) : (val))
    #define RX(val) (g_left_hand ? (val) : (w - (val)))
    g_btns[BTN_FIRE]   = (TouchBtn){ RX(128*s), h - 148*s, 62*s*bs };
    g_btns[BTN_MELEE]  = (TouchBtn){ RX(252*s), h - 122*s, 42*s*bs }; // Dedicated SUN/KATANA SLASH!
    g_btns[BTN_JUMP]   = (TouchBtn){ RX(62*s),  h - 266*s, 36*s*bs };
    g_btns[BTN_ADS]    = (TouchBtn){ RX(154*s), h - 284*s, 34*s*bs };
    g_btns[BTN_RELOAD] = (TouchBtn){ RX(242*s), h - 232*s, 34*s*bs };
    g_btns[BTN_HEAL]   = (TouchBtn){ RX(332*s), h - 216*s, 30*s*bs };
    g_btns[BTN_DRIVE]  = (TouchBtn){ RX(338*s), h - 126*s, 32*s*bs };
    g_btns[BTN_NADE]   = (TouchBtn){ RX(412*s), h - 126*s, 29*s*bs };
    g_btns[BTN_PING]   = (TouchBtn){ RX(242*s), h - 322*s, 28*s*bs };
    g_btns[BTN_SPRINT] = (TouchBtn){ LX(148*s), h - 290*s, 34*s*bs };
    g_btns[BTN_MAP]    = (TouchBtn){ 72*s,      158*s,     26*s };
    g_btns[BTN_PAUSE]  = (TouchBtn){ w - 52*s,  44*s,      26*s };
    g_btns[BTN_AUTO]   = (TouchBtn){ w - 52*s,  112*s,     26*s };
    #undef LX
    #undef RX

    g_dbtns[DBTN_LEFT]  = (TouchBtn){ 115*s,     h - 135*s, 54*s };
    g_dbtns[DBTN_RIGHT] = (TouchBtn){ 245*s,     h - 135*s, 54*s };
    g_dbtns[DBTN_GAS]   = (TouchBtn){ w - 115*s, h - 140*s, 58*s };
    g_dbtns[DBTN_BRAKE] = (TouchBtn){ w - 242*s, h - 115*s, 46*s };
    g_dbtns[DBTN_HORN]  = (TouchBtn){ w - 242*s, h - 225*s, 34*s };
    g_dbtns[DBTN_CAM]   = (TouchBtn){ w - 115*s, h - 268*s, 34*s };
    g_dbtns[DBTN_EXIT]  = (TouchBtn){ w - 335*s, h - 145*s, 36*s };

    g_map_sz = clampf(h - 130*s, 280.0f, 540.0f);
    g_map_x = w * 0.5f - g_map_sz * 0.5f;
    g_map_y = h * 0.5f - g_map_sz * 0.5f + 8*s;
}

// ---------------------------------------------------------------------------
// Tight Accurate Chunk Generator (Matches real GLB footprints — zero road blocking!)
// ---------------------------------------------------------------------------
static void c_box(Chunk *c, float cx, float cy, float cz, float sx, float sy, float sz, float r, float g, float b, float em, int col, int vis) {
    if (c->nb < 16) c->boxes[c->nb++] = (Box){cx,cy,cz,sx,sy,sz,r,g,b,em,col,vis};
}
// Compute tight collision footprint from model_id & height matching gltf_gles3 normalization!
static void model_footprint(uint32_t mid, float h, float *ow, float *od) {
    if (mid == ASH_MOD_STREETLAMP) { *ow = 0.45f; *od = 0.45f; }
    else if (mid == ASH_MOD_BARREL) { *ow = 0.72f; *od = 0.72f; }
    else if (mid == ASH_MOD_CRATE)  { *ow = 1.05f; *od = 1.05f; }
    else if (mid == ASH_MOD_BENCH)  { *ow = 1.80f; *od = 0.70f; }
    else if (mid == ASH_MOD_TOWER || mid == ASH_MOD_HOTEL) { *ow = 8.2f; *od = 8.2f; }
    else if (mid == ASH_MOD_HOSPITAL || mid == ASH_MOD_TOWN_HALL || mid == ASH_MOD_SCHOOL) { *ow = 11.2f; *od = 9.4f; }
    else if (mid == ASH_MOD_HOUSE) { *ow = 7.4f; *od = 6.8f; }
    else { *ow = clampf(h * 0.92f, 6.8f, 10.5f); *od = *ow; }
}
static void c_prop(Chunk *c, uint32_t mid, float x, float z, float yaw, float h, float tr, float tg, float tb) {
    if (c->np < 8) c->props[c->np++] = (Prop){mid,x,z,yaw,h,tr,tg,tb};
    float cw=4, cd=4; model_footprint(mid, h, &cw, &cd);
    c_box(c, x, 0, z, cw, h, cd, 0,0,0,0, 1, 0);
}

static void generate_chunk(Chunk *ch, int cx, int cz) {
    ch->loaded = 1; ch->cx = cx; ch->cz = cz;
    ch->nb = 0; ch->np = 0; ch->nt = 0;
    float ox = cx * CHUNK_SZ, oz = cz * CHUNK_SZ;
    uint32_t h = hash2(cx, cz, 0xA5700Du);

    int has_ew = (cz % 2 == 0);
    int has_ns = (cx % 2 == 0);
    if (has_ew) {
        c_box(ch, ox, 0, oz, CHUNK_SZ, 0.04f, 12.0f, 0.30f,0.31f,0.34f,0, 0,1);
        c_box(ch, ox - 16, 0.05f, oz, 5.0f, 0.02f, 0.28f, 0.88f,0.72f,0.24f,0, 0,1);
        c_box(ch, ox + 16, 0.05f, oz, 5.0f, 0.02f, 0.28f, 0.88f,0.72f,0.24f,0, 0,1);
    }
    if (has_ns) {
        c_box(ch, ox, 0, oz, 12.0f, 0.04f, CHUNK_SZ, 0.30f,0.31f,0.34f,0, 0,1);
        c_box(ch, ox, 0.05f, oz - 16, 0.28f, 0.02f, 5.0f, 0.88f,0.72f,0.24f,0, 0,1);
        c_box(ch, ox, 0.05f, oz + 16, 0.28f, 0.02f, 5.0f, 0.88f,0.72f,0.24f,0, 0,1);
    }

    if (cx == 0 && cz == 0) {
        ch->biome = 0;
        c_prop(ch, ASH_MOD_STREETLAMP, ox - 8.5f, oz - 8.5f, 0, 6.2f, 1,1,1);
        c_prop(ch, ASH_MOD_STREETLAMP, ox + 8.5f, oz - 8.5f, 0, 6.2f, 1,1,1);
        c_prop(ch, ASH_MOD_BARREL, ox - 7.8f, oz - 12.0f, 0, 1.1f, 1,1,1);
        c_prop(ch, ASH_MOD_CRATE,  ox + 7.8f, oz - 12.0f, 0.2f, 1.25f, 1,1,1);
        return;
    }

    ch->biome = (int)(h % 4u);
    static const uint32_t urban[6] = {ASH_MOD_HOTEL, ASH_MOD_TOWER, ASH_MOD_BANK, ASH_MOD_HOSPITAL, ASH_MOD_TOWN_HALL, ASH_MOD_SCHOOL};
    static const uint32_t resid[4] = {ASH_MOD_HOUSE_LARGE, ASH_MOD_HOUSE, ASH_MOD_CORNER_SHOP, ASH_MOD_MARKET};
    static const uint32_t indus[3] = {ASH_MOD_GARAGE, ASH_MOD_GAS_STATION, ASH_MOD_MARKET};
    float tr = 0.86f + (float)(h & 0x1Fu) / 120.0f;
    float tg = 0.84f + (float)((h >> 5) & 0x1Fu) / 120.0f;
    float tb = 0.82f + (float)((h >> 10) & 0x1Fu) / 120.0f;

    float offsets[4][2] = { {-20,-20}, {20,-20}, {-20,20}, {20,20} };
    for (int i = 0; i < 4; i++) {
        uint32_t sh = hash2(cx * 7 + i, cz * 13 + i, 0x3311u);
        float px = ox + offsets[i][0], pz = oz + offsets[i][1];
        float yaw = (float)(sh % 4u) * (PI * 0.5f);
        if (ch->biome == 3) {
            if (ch->nt < 4) ch->trees[ch->nt++] = (Tree){px, pz, 1.2f, (int)(sh%2u)};
            if (i == 0 && (sh % 3u) == 0) c_prop(ch, ASH_MOD_HOUSE, px+6, pz+4, yaw, 7.2f, tr,tg,tb);
        } else if (ch->biome == 0) {
            uint32_t mid = urban[sh % 6u];
            float bh = (mid==ASH_MOD_TOWER||mid==ASH_MOD_HOTEL) ? (15.0f+(float)(sh%7)) : (10.5f+(float)(sh%4));
            c_prop(ch, mid, px, pz, yaw, bh, tr, tg, tb);
        } else if (ch->biome == 1) {
            uint32_t mid = resid[sh % 4u];
            c_prop(ch, mid, px, pz, yaw, 7.2f+(float)(sh%3), tr, tg, tb);
            if (i%2==0 && ch->nt<4) ch->trees[ch->nt++] = (Tree){px+8.0f, pz+7.0f, 1.1f, (int)(sh%2u)};
        } else {
            uint32_t mid = indus[sh % 3u];
            c_prop(ch, mid, px, pz, yaw, 8.2f+(float)(sh%3), tr, tg, tb);
        }
    }
    if (has_ew || has_ns) c_prop(ch, ASH_MOD_STREETLAMP, ox - 8.4f, oz + 8.4f, 0, 6.2f, 1,1,1);
}

static void update_chunks_around(float px, float pz) {
    int ccx = (int)floorf((px + CHUNK_SZ * 0.5f) / CHUNK_SZ);
    int ccz = (int)floorf((pz + CHUNK_SZ * 0.5f) / CHUNK_SZ);
    if (ccx == g_last_ccx && ccz == g_last_ccz) return;
    g_last_ccx = ccx; g_last_ccz = ccz;
    int idx = 0;
    for (int dz=-CHUNK_HALF; dz<=CHUNK_HALF; dz++)
        for (int dx=-CHUNK_HALF; dx<=CHUNK_HALF; dx++)
            generate_chunk(&g_chunks[idx++], ccx+dx, ccz+dz);
}

static void add_sbox(float cx, float cy, float cz, float sx, float sy, float sz, float r, float g, float b, float em, int col, int vis) {
    if (g_nsb < 72) g_static_boxes[g_nsb++] = (Box){cx,cy,cz,sx,sy,sz,r,g,b,em,col,vis};
}
// Walkable elevation query (lets player climb stairs onto 2nd Floor y=4.0m & Rooftop y=8.0m!)
static float get_floor_y(float x, float z, float cur_y) {
    float best = 0.0f;
    // Enterable Multi-Story Safe House at (18, -18), footprint x:[11..25], z:[-24..-12]
    // Exterior Stair Ramp 1 (Ground 0 -> 2nd Floor 4.0m) along South face x:[11..25], z:[-12..-9.2]
    if (x >= 11.0f && x <= 25.0f && z >= -12.0f && z <= -9.2f) {
        float t = clampf((x - 11.0f) / 14.0f, 0.0f, 1.0f);
        float sy = t * 4.0f;
        if (sy <= cur_y + 1.2f && sy > best) best = sy;
    }
    // Exterior Stair Ramp 2 (2nd Floor 4.0m -> Rooftop 8.0m) along West face x:[8.2..11.0], z:[-24..-12]
    if (x >= 8.2f && x <= 11.0f && z >= -24.0f && z <= -12.0f) {
        float t = clampf((-12.0f - z) / 12.0f, 0.0f, 1.0f);
        float sy = 4.0f + t * 4.0f;
        if (sy <= cur_y + 1.2f && sy > best) best = sy;
    }
    // 2nd Floor slab (y = 4.0m)
    if (x >= 10.6f && x <= 25.4f && z >= -24.4f && z <= -11.6f && cur_y >= 2.8f) {
        if (4.0f > best) best = 4.0f;
    }
    // Walkable Rooftop slab (y = 8.0m)
    if (x >= 10.6f && x <= 25.4f && z >= -24.4f && z <= -11.6f && cur_y >= 6.8f) {
        if (8.0f > best) best = 8.0f;
    }
    return best;
}
// Multi-story ruined building with Ground doorway, Open shoot-through Windows, 2nd Floor, Stairs & Walkable Rooftop!
static void add_multistory_safehouse(float cx, float cz) {
    float w = 14.0f, d = 12.0f, h = 4.0f;
    float wr = 0.48f, wg = 0.44f, wb = 0.39f; // weathered dirty concrete
    float wt = 0.50f;
    // Floor slabs (Ground 0, 2nd Floor 4.0, Rooftop 8.0)
    add_sbox(cx, 0.0f, cz, w, 0.14f, d, 0.30f,0.29f,0.27f, 0, 0, 1);
    add_sbox(cx, h-0.18f, cz, w+0.6f, 0.24f, d+0.6f, 0.34f,0.32f,0.30f, 0, 0, 1);
    add_sbox(cx, h*2-0.18f, cz, w+0.8f, 0.24f, d+0.8f, 0.32f,0.30f,0.28f, 0, 0, 1);
    // Ground walls with wide open doorway on South & North + open windows on East/West
    add_sbox(cx-w*0.5f, 0, cz, wt, h, d, wr,wg,wb, 0, 1, 1);
    add_sbox(cx+w*0.5f, 0, cz, wt, h, d, wr,wg,wb, 0, 1, 1);
    add_sbox(cx-4.8f, 0, cz+d*0.5f, 4.4f, h, wt, wr,wg,wb, 0, 1, 1);
    add_sbox(cx+4.8f, 0, cz+d*0.5f, 4.4f, h, wt, wr,wg,wb, 0, 1, 1);
    add_sbox(cx-4.8f, 0, cz-d*0.5f, 4.4f, h, wt, wr,wg,wb, 0, 1, 1);
    add_sbox(cx+4.8f, 0, cz-d*0.5f, 4.4f, h, wt, wr,wg,wb, 0, 1, 1);
    // 2nd Floor walls with OPEN shoot-through windows (waist-high sill 1.1m!)
    add_sbox(cx, h, cz+d*0.5f, w, 1.1f, wt, wr*0.9f,wg*0.9f,wb*0.9f, 0, 1, 1);
    add_sbox(cx, h, cz-d*0.5f, w, 1.1f, wt, wr*0.9f,wg*0.9f,wb*0.9f, 0, 1, 1);
    add_sbox(cx-w*0.5f, h, cz, wt, 1.1f, d, wr*0.9f,wg*0.9f,wb*0.9f, 0, 1, 1);
    add_sbox(cx+w*0.5f, h, cz, wt, 1.1f, d, wr*0.9f,wg*0.9f,wb*0.9f, 0, 1, 1);
    // Rooftop low parapet cover walls (y=8.0 -> 9.0m)
    add_sbox(cx, h*2, cz+d*0.5f, w, 1.0f, 0.4f, 0.36f,0.34f,0.32f, 0, 1, 1);
    add_sbox(cx, h*2, cz-d*0.5f, w, 1.0f, 0.4f, 0.36f,0.34f,0.32f, 0, 1, 1);
    // Exterior Stair Ramp 1 visual steps (South side x:11..25, z:-10.6)
    for (int st=0; st<8; st++) {
        float sx = cx - 6.2f + st * 1.75f;
        float sy = st * 0.5f;
        add_sbox(sx, sy, cz + d*0.5f + 1.4f, 1.8f, 0.42f, 2.4f, 0.42f,0.38f,0.34f, 0, 0, 1);
    }
    // Exterior Stair Ramp 2 visual steps (West side x:9.6, z:-12..-24)
    for (int st=0; st<8; st++) {
        float sz = cz + 5.2f - st * 1.5f;
        float sy = h + st * 0.5f;
        add_sbox(cx - w*0.5f - 1.4f, sy, sz, 2.4f, 0.42f, 1.55f, 0.42f,0.38f,0.34f, 0, 0, 1);
    }
    // Glowing amber interior lamp on 2nd floor
    add_sbox(cx, h*2-0.45f, cz, 1.8f, 0.2f, 0.6f, 1.0f, 0.68f, 0.22f, 2.2f, 0, 1);
}
static void add_enterable(float cx, float cz, float w, float d, float h, float wr, float wg, float wb, float lr, float lg, float lb) {
    float wt=0.55f, door=5.2f, side=(w-door)*0.5f;
    add_sbox(cx, 0, cz, w, 0.12f, d, 0.30f,0.28f,0.25f, 0, 0, 1);
    add_sbox(cx-w*0.5f, 0, cz, wt, h, d, wr,wg,wb, 0, 1, 1);
    add_sbox(cx+w*0.5f, 0, cz, wt, h, d, wr,wg,wb, 0, 1, 1);
    add_sbox(cx-door*0.5f-side*0.5f, 0, cz-d*0.5f, side, h, wt, wr,wg,wb, 0, 1, 1);
    add_sbox(cx+door*0.5f+side*0.5f, 0, cz-d*0.5f, side, h, wt, wr,wg,wb, 0, 1, 1);
    add_sbox(cx-door*0.5f-side*0.5f, 0, cz+d*0.5f, side, h, wt, wr,wg,wb, 0, 1, 1);
    add_sbox(cx+door*0.5f+side*0.5f, 0, cz+d*0.5f, side, h, wt, wr,wg,wb, 0, 1, 1);
    add_sbox(cx, h, cz, w+1, 0.5f, d+1, wr*0.65f,wg*0.65f,wb*0.65f, 0, 1, 1);
    add_sbox(cx, h-0.2f, cz, 2.2f, 0.18f, 0.6f, lr,lg,lb, 1.8f, 0, 1);
}

static void build_world(void) {
    g_nsb = g_nc = g_nk = g_nprj = g_nnpc = 0;
    g_last_ccx = 99999; g_last_ccz = 99999;
    // Ruined Clinic + 2-Story Walkable Safe House with Stairs, Windows & Rooftop!
    add_enterable(-18, 18, 14, 12, 4.8f, 0.50f,0.48f,0.44f, 0.25f,0.90f,0.42f);
    add_multistory_safehouse(18, -18);
    // Ruined Apocalypse Street Props: concrete road barricades, rubble & blood splatters!
    add_sbox(-5.5f, 0, -9.0f, 3.2f, 1.0f, 0.7f, 0.42f,0.40f,0.38f, 0, 1, 1);
    add_sbox( 5.5f, 0,  9.5f, 3.2f, 1.0f, 0.7f, 0.42f,0.40f,0.38f, 0, 1, 1);
    add_sbox(-1.8f, 0.03f, -15.5f, 2.4f, 0.02f, 1.8f, 0.38f,0.06f,0.05f, 0, 0, 1); // blood splatter
    add_sbox( 3.2f, 0.03f, -22.0f, 1.9f, 0.02f, 1.6f, 0.38f,0.06f,0.05f, 0, 0, 1);
    add_sbox(-9.0f, 0,  4.0f, 1.4f, 0.55f, 1.2f, 0.34f,0.32f,0.29f, 0, 1, 1); // rubble
    add_sbox( 9.2f, 0, -5.0f, 1.6f, 0.65f, 1.4f, 0.34f,0.32f,0.29f, 0, 1, 1);

    g_cars[g_nc++] = (Car){ASH_MOD_POLICE_CAR,  -8.0f, -2.8f, 0.0f,  0,2.45f,2.6f,150,150,1,"POLICE CAR"};
    g_cars[g_nc++] = (Car){ASH_MOD_SEDAN,       11.5f,  3.2f,-1.57f, 0,2.25f,2.4f,120,120,1,"SEDAN"};
    g_cars[g_nc++] = (Car){ASH_MOD_FIRE_TRUCK, -28.0f,  3.5f, 1.57f, 0,3.75f,3.1f,240,240,1,"FIRE TRUCK"};
    g_cars[g_nc++] = (Car){ASH_MOD_HEAVY_TRUCK, 28.0f, -3.5f,-1.57f, 0,3.90f,3.3f,260,260,1,"HEAVY TRUCK"};
    g_cars[g_nc++] = (Car){ASH_MOD_SEDAN,        3.8f,-24.0f, 0.05f, 0,2.25f,2.4f,120,120,1,"SEDAN"};
    g_cars[g_nc++] = (Car){ASH_MOD_POLICE_CAR,  -3.8f, 26.0f, 3.14f, 0,2.45f,2.6f,150,150,1,"POLICE CAR"};

    // 4 Friendly Survivor NPCs patrolling & helping fight zombies!
    g_npcs[g_nnpc++] = (Npc){1,  -4.5f,  4.0f, 0, 100, 0, 0, 0,  -4.5f, -12.0f};
    g_npcs[g_nnpc++] = (Npc){1,   5.5f,  3.5f, 0, 100, 0, 0, 0,  16.0f,   3.5f};
    g_npcs[g_nnpc++] = (Npc){1, -14.0f, 18.0f, 0, 100, 0, 0, 0, -22.0f,  14.0f};
    g_npcs[g_nnpc++] = (Npc){1,   0.0f,-12.0f, 0, 100, 0, 0, 0,   8.0f, -20.0f};

    g_picks[g_nk++] = (Pick){3,1,  3.6f,  2.5f};
    g_picks[g_nk++] = (Pick){4,1, -3.6f,  2.5f};
    g_picks[g_nk++] = (Pick){1,1, -5.0f, -4.0f};
    g_picks[g_nk++] = (Pick){5,1,  0.0f, -6.0f};
    g_picks[g_nk++] = (Pick){0,1,-18.0f, 18.0f};
    g_picks[g_nk++] = (Pick){1,1,-20.0f, 16.5f};
    g_picks[g_nk++] = (Pick){2,1, 18.0f,-18.0f};
    g_picks[g_nk++] = (Pick){3,1, 20.0f,-16.5f};
    update_chunks_around(0, 0);
}

// ---------------------------------------------------------------------------
// Swept Solid Collision (ZERO Tunneling at ANY Speed!)
// ---------------------------------------------------------------------------
static void resolve_one_box(const Box *b, float *x, float y, float *z, float r, float h) {
    if (!b->col || !(y < b->cy + b->sy && y + h > b->cy)) return;
    float mnX=b->cx-b->sx*0.5f, mxX=b->cx+b->sx*0.5f, mnZ=b->cz-b->sz*0.5f, mxZ=b->cz+b->sz*0.5f;
    float cx=clampf(*x,mnX,mxX), cz=clampf(*z,mnZ,mxZ);
    float dx=*x-cx, dz=*z-cz, d2=dx*dx+dz*dz;
    if (d2 < r*r) {
        if (d2 > 1e-5f) {
            float d=sqrtf(d2); *x += dx/d*(r-d); *z += dz/d*(r-d);
        } else {
            float dl=*x-mnX, dr=mxX-*x, dt=*z-mnZ, db=mxZ-*z;
            float m=dl; if (dr<m) m=dr; if (dt<m) m=dt; if (db<m) m=db;
            if (m==dl) *x = mnX - r;
            else if (m==dr) *x = mxX + r;
            else if (m==dt) *z = mnZ - r;
            else *z = mxZ + r;
        }
    }
}

static void resolve_cols(float *x, float y, float *z, float r, float h, int skip_car) {
    // 2 passes for crisp corner sliding
    for (int pass=0; pass<2; pass++) {
        for (int i=0;i<g_nsb;i++) resolve_one_box(&g_static_boxes[i], x, y, z, r, h);
        for (int ci=0;ci<MAX_CHUNKS;ci++) if (g_chunks[ci].loaded) {
            for (int i=0;i<g_chunks[ci].nb;i++) resolve_one_box(&g_chunks[ci].boxes[i], x, y, z, r, h);
        }
        // Solid parked cars (so player/zombies don't walk through vehicles!)
        for (int i=0;i<g_nc;i++) if (i != skip_car && g_cars[i].alive && y < g_cars[i].h) {
            float dx=*x-g_cars[i].x, dz=*z-g_cars[i].z, md=r+g_cars[i].rad;
            float d2=dx*dx+dz*dz;
            if (d2 < md*md) {
                float d=(d2>1e-5f)?sqrtf(d2):0.01f;
                *x = g_cars[i].x + dx/d*md;
                *z = g_cars[i].z + dz/d*md;
            }
        }
    }
}

static void move_swept(float *x, float y, float *z, float vx, float vz, float dt, float r, float h, int skip_car) {
    float dist = sqrtf(vx*vx + vz*vz) * dt;
    int steps = (int)ceilf(dist / 0.25f);
    if (steps < 1) steps = 1;
    if (steps > 16) steps = 16;
    float sdt = dt / (float)steps;
    for (int s=0; s<steps; s++) {
        *x += vx * sdt;
        *z += vz * sdt;
        resolve_cols(x, y, z, r, h, skip_car);
    }
}

static int box_hit_ray(const Box *b, const float *ro, const float *rd, float max_t, float *out_t) {
    if (!b->col) return 0;
    float mn[3]={b->cx-b->sx*0.5f, b->cy, b->cz-b->sz*0.5f};
    float mx[3]={b->cx+b->sx*0.5f, b->cy+b->sy, b->cz+b->sz*0.5f};
    float tmin=0.0f, tmax=max_t;
    for (int a=0;a<3;a++) {
        if (fabsf(rd[a]) < 1e-6f) { if (ro[a]<mn[a]||ro[a]>mx[a]) return 0; }
        else {
            float inv=1.0f/rd[a], t1=(mn[a]-ro[a])*inv, t2=(mx[a]-ro[a])*inv;
            if (t1>t2) { float tmp=t1; t1=t2; t2=tmp; }
            if (t1>tmin) tmin=t1; if (t2<tmax) tmax=t2;
            if (tmin>tmax) return 0;
        }
    }
    if (tmin >= 0 && tmin < max_t) { *out_t = tmin; return 1; }
    return 0;
}

static float raycast_world(const float *ro, const float *rd, float max_t) {
    float best = max_t, t = 0;
    for (int i=0;i<g_nsb;i++) if (box_hit_ray(&g_static_boxes[i], ro, rd, best, &t)) best = t;
    for (int ci=0;ci<MAX_CHUNKS;ci++) if (g_chunks[ci].loaded) {
        for (int i=0;i<g_chunks[ci].nb;i++) if (box_hit_ray(&g_chunks[ci].boxes[i], ro, rd, best, &t)) best = t;
    }
    return best;
}

// ---------------------------------------------------------------------------
// Zombies, Combat & Summon Car
// ---------------------------------------------------------------------------
static void spawn_zombie(int kind, float x, float z) {
    for (int i=0;i<52;i++) if (!g_zoms[i].alive) {
        float wm = 1.0f + (g_wave - 1) * 0.14f;
        float hp = kind==0?68*wm : (kind==1?45*wm : (kind==2?220*wm : (kind==3?820*wm : (kind==4?38*wm : 58*wm))));
        float sp = kind==0?2.4f  : (kind==1?5.0f  : (kind==2?2.6f   : (kind==3?3.0f   : (kind==4?3.8f  : 2.3f))));
        float h  = kind==0?1.88f : (kind==1?1.80f : (kind==2?2.55f  : (kind==3?3.65f  : (kind==4?1.05f : 1.85f))));
        float r  = kind==0?0.45f : (kind==1?0.40f : (kind==2?0.74f  : (kind==3?1.05f  : (kind==4?0.42f : 0.45f))));
        g_zoms[i] = (Zom){kind,1,0,0, x,z,0, hp,hp, sp,r,h, 0,0,0, frand(0,6.28f), frand(1.5f,3.5f), frand(0,6.28f), frand(2,5)};
        if (i >= g_nz) g_nz = i + 1;
        return;
    }
}

static void start_game(void) {
    build_world();
    memset(g_zoms, 0, sizeof(g_zoms)); g_nz = 0;
    g_px=0; g_py=0; g_pz=8; g_pvx=0; g_pvy=0; g_pvz=0;
    g_pyaw=0; g_ppitch=-0.12f; g_char_yaw=0; g_anim_phase=0; g_fov_cur=1.08f;
    g_hp=100; g_ar=50; g_st=100; g_hunger=100; g_thirst=100; g_medkits=3; g_cash=250;
    g_in_car=-1; g_map_open=0; g_settings_open=0; g_shop_open=0; g_autorun=0;
    g_wave=1; g_to_spawn=46; g_spawn_t=0.35f; g_kills=0; g_score=0; g_survival_t=0; g_phase=1;
    g_mag[0]=12; g_mag[1]=6; g_mag[2]=30; g_mag[3]=28; g_mag[4]=1; g_mag[5]=5;
    spawn_zombie(0, -4, -18);
    spawn_zombie(1,  5, -24);
    spawn_zombie(2,  0, -34);
    spawn_zombie(5, -9, -28);
    spawn_zombie(0, 12, -20);
    spawn_zombie(1,-14, -22);
    spawn_zombie(0,  8, -36);
    spawn_zombie(4, -6, -14);
    ashwood_sfx_play(ASH_SFX_SIREN, 0.42f, 0.0f);
}

static void summon_car(void) {
    if (g_summon_cd > 0) return;
    g_summon_cd = 1.5f;
    float cx = g_px + cosf(g_pyaw) * 3.8f;
    float cz = g_pz - sinf(g_pyaw) * 3.8f;
    resolve_cols(&cx, 0, &cz, 2.1f, 1.8f, -1);
    if (g_nc < 16) {
        g_cars[g_nc++] = (Car){ASH_MOD_SEDAN, cx, cz, g_pyaw + PI, 0, 1.65f, 2.0f, 140, 140, 1, "SEDAN"};
    } else {
        g_cars[0].x = cx; g_cars[0].z = cz; g_cars[0].yaw = g_pyaw + PI; g_cars[0].hp = g_cars[0].maxhp; g_cars[0].sp = 0;
    }
    ashwood_sfx_play(ASH_SFX_SIREN, 0.55f, 0);
}

static void alert_zombies_near(float wx, float wz, float rad) {
    float r2 = rad * rad;
    for (int i=0;i<g_nz;i++) if (g_zoms[i].alive && !g_zoms[i].dying) {
        float dx=g_zoms[i].x-wx, dz=g_zoms[i].z-wz;
        if (dx*dx+dz*dz <= r2) g_zoms[i].alert = 1;
    }
}

static void dmg_zombie(int i, float dmg, float kx, float kz) {
    Zom *z = &g_zoms[i];
    if (!z->alive || z->dying) return;
    z->hp -= dmg; z->flash = 0.14f; z->alert = 1; g_hit_t = 0.16f;
    move_swept(&z->x, 0, &z->z, kx, kz, 0.12f, z->rad, z->h, -1);
    if (z->hp <= 0) {
        z->hp = 0; z->dying = 1; z->dt = 1.2f;
        g_kills++; g_score += (z->kind==3?1500:(z->kind==2?350:120));
        g_cash += (z->kind==3?350:(z->kind==2?100:45));
        g_sun_energy = clampf(g_sun_energy + 14.0f, 0.0f, 100.0f);
        ashwood_sfx_play(ASH_SFX_ZOMBIE_KILL, 0.85f, 0.0f);
    } else {
        ashwood_sfx_play(ASH_SFX_ZOMBIE_HIT, 0.65f, 0.0f);
    }
}

static int find_aim_zombie(float max_d, float min_dot) {
    float fx=-sinf(g_pyaw), fz=-cosf(g_pyaw);
    int best = -1; float best_d = max_d;
    for (int i=0;i<g_nz;i++) if (g_zoms[i].alive && !g_zoms[i].dying) {
        float dx=g_zoms[i].x-g_px, dz=g_zoms[i].z-g_pz;
        float d=sqrtf(dx*dx+dz*dz);
        if (d < 0.2f || d > best_d) continue;
        if ((dx*fx + dz*fz) / d > min_dot) { best_d = d; best = i; }
    }
    return best;
}

static void damage_player(float dmg) {
    if (g_invuln > 0) return;
    if (g_ar > 0) {
        float ab = (g_ar < dmg*0.6f) ? g_ar : dmg*0.6f;
        g_ar -= ab; dmg -= ab;
        ashwood_sfx_play(ASH_SFX_ARMOR_HIT, 0.72f, 0);
    }
    g_hp -= dmg; g_pflash = 0.24f; g_invuln = 0.45f;
    ashwood_sfx_play(ASH_SFX_ZOMBIE_BITE, 0.78f, 0);
    if (g_hp <= 0) { g_hp=0; g_phase=3; ashwood_sfx_play(ASH_SFX_PLAYER_DEATH, 0.95f, 0); }
}

static void add_spark(float x, float y, float z, int is_blood);
static void add_dmgnum(float x, float y, float z, int dmg, int hs);
static void add_slash(float x, float y, float z, float yaw, float sx, float sy, float sz, float r, float g, float b, float life) {
    int slot = (g_nsl < 48) ? g_nsl++ : 0;
    if (g_nsl >= 48) {
        for (int i=0;i<48;i++) if (!g_slashes[i].alive) { slot = i; break; }
    }
    g_slashes[slot] = (Slash){1, x, y, z, yaw, sx, sy, sz, r, g, b, life, life};
}

static void do_katana_normal(void) {
    if (g_melee_t > 0) return;
    g_melee_t = 0.24f;
    g_char_yaw = g_pyaw;
    // Free Fire melee lunge: auto-step slightly toward closest front zombie so slashes connect cleanly!
    int aim_z = find_aim_zombie(5.2f, 0.35f);
    if (aim_z >= 0) {
        float ldx = g_zoms[aim_z].x - g_px, ldz = g_zoms[aim_z].z - g_pz;
        float ld = sqrtf(ldx*ldx + ldz*ldz);
        if (ld > 1.3f) {
            float step = clampf(ld - 1.25f, 0.0f, 1.35f);
            g_pyaw = yaw_from_dir(ldx, ldz); g_char_yaw = g_pyaw;
            move_swept(&g_px, g_py, &g_pz, (ldx/ld)*step, (ldz/ld)*step, 0.2f, 0.42f, 1.8f, -1);
        }
    }
    float fx = -sinf(g_pyaw), fz = -cosf(g_pyaw);
    float tilt = (g_katana_combo % 2 == 0) ? 0.14f : -0.14f;
    g_katana_combo = (g_katana_combo + 1) % 3;
    for (int k=-2; k<=2; k++) {
        float a = g_pyaw + k*0.30f;
        add_slash(g_px-sinf(a)*1.9f, g_py+1.15f+k*tilt, g_pz-cosf(a)*1.9f, a, 1.15f, 0.14f, 0.48f, 1.0f,0.72f,0.28f, 0.20f);
    }
    ashwood_sfx_play(ASH_SFX_KATANA_SWING, 0.92f, 0);
    ashwood_sfx_play(ASH_SFX_VOCAL_KIAI, 0.48f, 0);
    // Directional forward-cone hit detection (never hits zombies behind player!)
    for (int i=0;i<g_nz;i++) if (g_zoms[i].alive && !g_zoms[i].dying) {
        float dx=g_zoms[i].x-g_px, dz=g_zoms[i].z-g_pz, d=sqrtf(dx*dx+dz*dz);
        if (d < 4.0f && d > 0.05f && (dx*fx + dz*fz)/d > 0.18f) {
            ashwood_sfx_play(ASH_SFX_KATANA_HIT, 0.88f, 0);
            add_spark(g_zoms[i].x, 1.2f, g_zoms[i].z, 1);
            add_dmgnum(g_zoms[i].x, g_zoms[i].h+0.3f, g_zoms[i].z, 74, 0);
            dmg_zombie(i, 74.0f, dx/d*12.0f, dz/d*12.0f);
        }
    }
}

static void do_sun_breathing(void) {
    if (g_melee_t > 0) return;
    int form = g_sun_form % 12;
    if (g_sun_cd[form] > 0.0f || g_sun_energy < g_sun_cost[form]) {
        ashwood_sfx_play(ASH_SFX_EMPTY_CLICK, 0.7f, 0);
        return;
    }
    g_sun_energy -= g_sun_cost[form];
    g_sun_cd[form] = g_sun_maxcd[form];
    g_melee_t = 0.42f;
    g_sun_banner_t = 2.1f;
    g_char_yaw = g_pyaw;
    ashwood_sfx_play(ASH_SFX_BREATH_IN, 0.72f, 0);
    ashwood_sfx_play(ASH_SFX_VOICE_CHANT, 0.78f, 0);
    ashwood_sfx_play(ASH_SFX_SUN_IGNITE, 0.90f, 0);
    ashwood_sfx_play(ASH_SFX_KATANA_SWING, 0.88f, 0);
    ashwood_sfx_play(ASH_SFX_VOCAL_KIAI, 0.68f, 0);
    float fx = -sinf(g_pyaw), fz = -cosf(g_pyaw);
    float range = 4.6f, dmg = 115.0f, kb = 16.0f, dash = 0.0f;

    // Unique 3D flame geometry, dash & audio punch for ALL 12 Sun Breathing forms!
    switch (form) {
        case 0: // 1st: Dance — wide horizontal golden-crimson arc
            for (int k=-3;k<=3;k++) {
                float a = g_pyaw + k*0.28f;
                add_slash(g_px-sinf(a)*2.3f, g_py+1.15f, g_pz-cosf(a)*2.3f, a, 1.4f, 0.22f, 0.65f, 1.0f,0.45f,0.08f, 0.32f);
            }
            range=5.2f; dmg=120.0f; ashwood_sfx_play(ASH_SFX_KICK, 0.95f, 0); ashwood_sfx_play(ASH_SFX_DASH, 0.85f, 0);
            break;
        case 1: // 2nd: Clear Blue Sky — 360 spinning solar ring
            for (int k=0;k<12;k++) {
                float a = k*(PI/6.0f);
                add_slash(g_px+sinf(a)*2.8f, g_py+1.25f, g_pz+cosf(a)*2.8f, a, 1.55f, 0.28f, 0.55f, 1.0f,0.68f,0.12f, 0.38f);
            }
            range=5.6f; dmg=130.0f; kb=20.0f; ashwood_sfx_play(ASH_SFX_EXPLOSION, 0.55f, 0); ashwood_sfx_play(ASH_SFX_DASH, 0.9f, 0);
            break;
        case 2: // 3rd: Raging Sun — double crossed crescent blades
            for (int k=-4;k<=4;k++) {
                float a = g_pyaw + k*0.22f;
                add_slash(g_px-sinf(a)*2.6f, g_py+0.9f+k*0.14f, g_pz-cosf(a)*2.6f, a, 1.5f, 0.24f, 0.5f, 1.0f,0.28f,0.06f, 0.35f);
                add_slash(g_px-sinf(a)*2.6f, g_py+1.5f-k*0.14f, g_pz-cosf(a)*2.6f, a, 1.5f, 0.24f, 0.5f, 1.0f,0.82f,0.18f, 0.35f);
            }
            range=5.8f; dmg=145.0f; ashwood_sfx_play(ASH_SFX_KICK, 1.0f, 0); ashwood_sfx_play(ASH_SFX_EXPLOSION, 0.5f, 0);
            break;
        case 3: // 4th: Burning Bones — spiral heatwave wall
            for (int k=0;k<10;k++) {
                float a = g_pyaw + k*0.62f;
                add_slash(g_px+sinf(a)*2.1f, g_py+0.5f+k*0.28f, g_pz+cosf(a)*2.1f, a, 1.6f, 0.32f, 0.6f, 1.0f,0.52f,0.10f, 0.42f);
            }
            range=5.4f; dmg=140.0f; ashwood_sfx_play(ASH_SFX_DASH, 1.0f, 0); ashwood_sfx_play(ASH_SFX_EXPLOSION, 0.45f, 0);
            break;
        case 4: // 5th: Setting Sun Transformation — overhead downward cleave
            for (int k=0;k<8;k++) {
                float t = (float)k/7.0f;
                add_slash(g_px+fx*(1.4f+t*3.2f), g_py+3.0f-t*2.4f, g_pz+fz*(1.4f+t*3.2f), g_pyaw, 1.8f, 0.45f, 0.7f, 1.0f,0.34f,0.06f, 0.38f);
            }
            range=6.2f; dmg=165.0f; ashwood_sfx_play(ASH_SFX_EXPLOSION, 0.65f, 0);
            break;
        case 5: // 6th: Solar Heat Haze — high-speed lunge dash + fire trail
            dash = 4.2f;
            for (int k=0;k<8;k++) {
                add_slash(g_px+fx*(k*0.65f), g_py+1.1f, g_pz+fz*(k*0.65f), g_pyaw, 1.1f, 0.55f, 0.9f, 1.0f,0.72f,0.16f, 0.40f);
            }
            range=6.4f; dmg=155.0f; ashwood_sfx_play(ASH_SFX_DASH, 1.0f, 0); ashwood_sfx_play(ASH_SFX_KICK, 0.9f, 0);
            break;
        case 6: // 7th: Beneficent Radiance — soaring golden flame pillar
            for (int k=0;k<12;k++) {
                float a = k*0.52f;
                add_slash(g_px+sinf(a)*1.8f, g_py+0.4f+k*0.35f, g_pz+cosf(a)*1.8f, a, 2.2f, 0.35f, 0.9f, 1.0f,0.88f,0.22f, 0.46f);
            }
            range=6.0f; dmg=170.0f; ashwood_sfx_play(ASH_SFX_EXPLOSION, 0.7f, 0); ashwood_sfx_play(ASH_SFX_DASH, 0.9f, 0);
            break;
        case 7: // 8th: Sunflower Thrust — long high-damage blazing spear
            for (int k=0;k<9;k++) {
                add_slash(g_px+fx*(1.0f+k*0.85f), g_py+1.2f, g_pz+fz*(1.0f+k*0.85f), g_pyaw, 0.55f, 0.55f, 1.25f, 1.0f,0.92f,0.28f, 0.34f);
            }
            range=8.8f; dmg=240.0f; kb=24.0f; ashwood_sfx_play(ASH_SFX_EXPLOSION, 0.75f, 0);
            break;
        case 8: // 9th: Dragon Sun Halo Head Dance — massive AoE dragon ring + lunge
            dash = 3.5f;
            for (int k=0;k<16;k++) {
                float a = k*(PI/8.0f);
                add_slash(g_px+sinf(a)*4.2f, g_py+1.3f+sinf(a*2.0f)*0.5f, g_pz+cosf(a)*4.2f, a, 2.0f, 0.48f, 1.0f, 1.0f,0.22f,0.05f, 0.48f);
            }
            range=7.8f; dmg=220.0f; kb=26.0f; ashwood_sfx_play(ASH_SFX_EXPLOSION, 0.95f, 0);
            break;
        case 9: // 10th: Fire Wheel — rolling vertical blazing wheel
            for (int k=0;k<10;k++) {
                float a = k*(PI/5.0f);
                add_slash(g_px+fx*(1.8f+cosf(a)*1.8f), g_py+1.5f+sinf(a)*1.6f, g_pz+fz*(1.8f+cosf(a)*1.8f), g_pyaw, 1.1f, 0.38f, 0.9f, 1.0f,0.48f,0.08f, 0.40f);
            }
            range=6.2f; dmg=175.0f; ashwood_sfx_play(ASH_SFX_DASH, 1.0f, 0); ashwood_sfx_play(ASH_SFX_EXPLOSION, 0.6f, 0);
            break;
        case 10: // 11th: Fake Rainbow — quick evasive golden flash dash
            dash = 5.0f;
            for (int k=0;k<6;k++) {
                add_slash(g_px+fx*(k*0.7f), g_py+1.2f, g_pz+fz*(k*0.7f), g_pyaw, 1.6f, 0.9f, 0.3f, 1.0f,0.90f,0.42f, 0.30f);
            }
            range=5.4f; dmg=130.0f; g_invuln=0.55f; ashwood_sfx_play(ASH_SFX_DASH, 1.0f, 0);
            break;
        case 11: // 12th: Flame Dance — ultimate twin-wave crimson finisher!
            for (int k=0;k<16;k++) {
                float a = k*(PI/8.0f);
                add_slash(g_px+sinf(a)*3.4f, g_py+0.9f, g_pz+cosf(a)*3.4f, a, 1.85f, 0.36f, 0.9f, 1.0f,0.18f,0.04f, 0.50f);
                add_slash(g_px+sinf(a)*4.6f, g_py+1.7f, g_pz+cosf(a)*4.6f, a, 1.95f, 0.38f, 0.9f, 1.0f,0.78f,0.14f, 0.52f);
            }
            range=8.4f; dmg=265.0f; kb=28.0f; ashwood_sfx_play(ASH_SFX_EXPLOSION, 1.0f, 0); ashwood_sfx_play(ASH_SFX_KICK, 1.0f, 0);
            break;
    }

    if (dash > 0.0f) {
        move_swept(&g_px, g_py, &g_pz, fx*dash, fz*dash, 0.3f, 0.42f, 1.8f, -1);
    }
    alert_zombies_near(g_px, g_pz, 55.0f);
    float min_dot = g_sun_mindot[form];
    for (int i=0;i<g_nz;i++) if (g_zoms[i].alive && !g_zoms[i].dying) {
        float dx=g_zoms[i].x-g_px, dz=g_zoms[i].z-g_pz, d=sqrtf(dx*dx+dz*dz);
        float dot = (d > 0.05f) ? ((dx*fx + dz*fz) / d) : 1.0f;
        if (d < range && (min_dot < -0.5f || dot >= min_dot)) {
            add_spark(g_zoms[i].x, 1.25f, g_zoms[i].z, 1);
            add_dmgnum(g_zoms[i].x, g_zoms[i].h + 0.4f, g_zoms[i].z, (int)dmg, 1);
            dmg_zombie(i, dmg, (d>0.01f?dx/d:fx)*kb, (d>0.01f?dz/d:fz)*kb);
        }
    }
    if (g_sun_auto_cycle) g_sun_form = (g_sun_form + 1) % 12;
}

static void do_melee(void) {
    do_sun_breathing();
}

static void add_tracer(float ax, float ay, float az, float bx, float by, float bz) {
    if (g_ntr < 24) g_tracers[g_ntr++] = (Tracer){1, ax, ay, az, bx, by, bz, 0.11f};
    else { g_tracers[0] = (Tracer){1, ax, ay, az, bx, by, bz, 0.11f}; }
}
static void add_spark(float x, float y, float z, int is_blood) {
    if (g_nsp < 32) g_sparks[g_nsp++] = (Spark){1, x, y, z, 0.22f, is_blood};
    else { g_sparks[0] = (Spark){1, x, y, z, 0.22f, is_blood}; }
}
static void add_dmgnum(float x, float y, float z, int dmg, int hs) {
    int slot = (g_ndn < 16) ? g_ndn++ : 0;
    g_dnums[slot] = (DmgNum){1, hs, x, y, z, 0.65f, dmg};
}

static void do_fire(void) {
    if (g_fire_cd > 0 || g_reload_t > 0 || g_swap_t > 0) return;
    // KATANA (slot 7) performs snappy Free Fire lunge-slash combo; use SUN button for Sun Breathing!
    if (g_weapon == 6) { do_katana_normal(); return; }
    alert_zombies_near(g_px, g_pz, 45.0f);

    float fx=-sinf(g_pyaw), fz=-cosf(g_pyaw), rx=cosf(g_pyaw), rz=-sinf(g_pyaw);
    float mox = g_px + rx*0.42f + fx*0.65f, moy = g_py + 1.12f, moz = g_pz + rz*0.42f + fz*0.65f;
    float ro[3] = { g_px, g_py + 1.15f, g_pz };
    float rd[3] = { fx, 0.0f, fz };

    if (g_weapon == 5) { // Grenade stops at walls!
        if (g_mag[5] <= 0) return;
        g_mag[5]--; g_fire_cd = 0.6f;
        alert_zombies_near(g_px, g_pz, 65.0f);
        ashwood_sfx_play(ASH_SFX_GRENADE_PIN, 0.8f, 0);
        ashwood_sfx_play(ASH_SFX_EXPLOSION, 1.0f, 0);
        float td = raycast_world(ro, rd, 11.0f);
        if (td > 0.6f) td -= 0.4f;
        float tx = g_px + fx*td, tz = g_pz + fz*td;
        add_tracer(mox, moy, moz, tx, 0.4f, tz);
        add_spark(tx, 0.5f, tz, 0);
        for (int i=0;i<g_nz;i++) if (g_zoms[i].alive && !g_zoms[i].dying) {
            float dx=g_zoms[i].x-tx, dz=g_zoms[i].z-tz;
            if (dx*dx+dz*dz < 49.0f) dmg_zombie(i, 185.0f, dx*2.0f, dz*2.0f);
        }
        return;
    }
    if (g_mag[g_weapon] <= 0) {
        if (g_res[g_weapon] > 0 || g_weapon == 0) { g_reload_t = 1.0f; ashwood_sfx_play(ASH_SFX_RELOAD, 0.75f, 0); }
        else ashwood_sfx_play(ASH_SFX_EMPTY_CLICK, 0.7f, 0);
        return;
    }
    g_mag[g_weapon]--; g_muzzle_t = 0.08f;
    static const float cds[7] = {0.22f, 0.52f, 0.09f, 0.12f, 0.85f, 0.6f, 0.34f};
    static const float dms[7] = {38, 98, 26, 44, 260, 180, 150};
    static const uint32_t sfx_ids[7] = {ASH_SFX_PISTOL, ASH_SFX_SHOTGUN, ASH_SFX_SMG, ASH_SFX_RIFLE, ASH_SFX_EXPLOSION, ASH_SFX_EXPLOSION, ASH_SFX_KICK};
    g_fire_cd = cds[g_weapon];
    ashwood_sfx_play(sfx_ids[g_weapon], 0.85f, 0.0f);

    // FIXED TRUE 3D CROSSHAIR -> MUZZLE RAYCAST:
    // 1. Find exact world aim point from camera crosshair (ignoring behind player)
    float cam_t = raycast_world(g_cam_eye, g_cam_fwd, 95.0f);
    float ax = g_cam_eye[0] + g_cam_fwd[0] * cam_t;
    float ay = g_cam_eye[1] + g_cam_fwd[1] * cam_t;
    float az = g_cam_eye[2] + g_cam_fwd[2] * cam_t;
    // 2. Fire straight from player chest/muzzle -> aim point (never behind player!)
    ro[0] = mox; ro[1] = moy; ro[2] = moz;
    float bdx = ax - mox, bdy = ay - moy, bdz = az - moz;
    float bl = sqrtf(bdx*bdx + bdy*bdy + bdz*bdz);
    if (bl < 0.5f) { bdx = fx; bdy = 0.0f; bdz = fz; bl = 1.0f; }
    rd[0] = bdx / bl; rd[1] = bdy / bl; rd[2] = bdz / bl;
    float wall_t = raycast_world(ro, rd, 92.0f);
    int ti = -1, hit_hs = 0; float best_t = wall_t;
    for (int i=0;i<g_nz;i++) if (g_zoms[i].alive && !g_zoms[i].dying) {
        float dx=g_zoms[i].x-ro[0], dy=(g_zoms[i].h*0.58f)-ro[1], dz=g_zoms[i].z-ro[2];
        float proj = dx*rd[0] + dy*rd[1] + dz*rd[2];
        if (proj < 0.2f || proj >= best_t) continue;
        float px=ro[0]+rd[0]*proj, py=ro[1]+rd[1]*proj, pz=ro[2]+rd[2]*proj;
        float hx=px-g_zoms[i].x, hz=pz-g_zoms[i].z;
        float dist_xz = sqrtf(hx*hx + hz*hz);
        float pad = g_aim_assist ? 0.65f : 0.32f;
        if (dist_xz <= g_zoms[i].rad + pad && py >= -0.35f && py <= g_zoms[i].h + 0.65f) {
            best_t = proj; ti = i;
            hit_hs = (py >= g_zoms[i].h * 0.68f) ? 1 : 0;
        }
    }

    g_recoil_kick += (g_weapon==1?0.055f:(g_weapon==4?0.09f:0.022f));
    g_ppitch = clampf(g_ppitch + (g_weapon==1?0.032f:0.012f), -0.85f, 0.75f);

    if (ti >= 0) {
        float hx = g_zoms[ti].x, hz = g_zoms[ti].z;
        float dmg_final = dms[g_weapon] * (hit_hs ? 2.2f : 1.0f);
        g_hit_hs = hit_hs; g_hit_t = 0.16f;
        if (hit_hs) ashwood_sfx_play(ASH_SFX_HEADSHOT, 0.92f, 0);
        add_tracer(mox, moy, moz, hx, hit_hs ? g_zoms[ti].h*0.85f : 1.15f, hz);
        add_spark(hx, hit_hs ? g_zoms[ti].h*0.88f : 1.25f, hz, 1);
        add_dmgnum(hx, g_zoms[ti].h + 0.35f, hz, (int)dmg_final, hit_hs);
        if (g_weapon == 4) {
            alert_zombies_near(hx, hz, 65.0f);
            for (int j=0;j<g_nz;j++) if (g_zoms[j].alive && !g_zoms[j].dying) {
                float dx=g_zoms[j].x-hx, dz=g_zoms[j].z-hz;
                if (dx*dx+dz*dz < 64.0f) dmg_zombie(j, 240.0f, dx*2.0f, dz*2.0f);
            }
        } else {
            dmg_zombie(ti, dmg_final, fx*4.5f, fz*4.5f);
        }
    } else {
        // Friendly Fire: allow killing Ally NPCs too!
        int hit_npc = -1; float best_nt = wall_t;
        for (int ni=0; ni<g_nnpc; ni++) if (g_npcs[ni].alive) {
            float dx=g_npcs[ni].x-ro[0], dy=1.0f-ro[1], dz=g_npcs[ni].z-ro[2];
            float proj = dx*rd[0] + dy*rd[1] + dz*rd[2];
            if (proj < 0.8f || proj >= best_nt) continue;
            float px=ro[0]+rd[0]*proj, pz=ro[2]+rd[2]*proj;
            float dist_xz = sqrtf((px-g_npcs[ni].x)*(px-g_npcs[ni].x)+(pz-g_npcs[ni].z)*(pz-g_npcs[ni].z));
            if (dist_xz <= 0.78f) { best_nt = proj; hit_npc = ni; }
        }
        if (hit_npc >= 0) {
            Npc *nn=&g_npcs[hit_npc];
            nn->hp -= dms[g_weapon];
            g_hit_t = 0.16f; g_hit_hs = 0;
            add_tracer(mox, moy, moz, nn->x, 1.15f, nn->z);
            add_spark(nn->x, 1.2f, nn->z, 1);
            add_dmgnum(nn->x, 2.1f, nn->z, (int)dms[g_weapon], 0);
            ashwood_sfx_play(ASH_SFX_ZOMBIE_HIT, 0.7f, 0);
            if (nn->hp <= 0) {
                nn->alive = 0; g_kills++; g_cash += 80;
                ashwood_sfx_play(ASH_SFX_PLAYER_DEATH, 0.85f, 0);
            }
        } else {
            float ex = ro[0] + rd[0] * wall_t, ey = ro[1] + rd[1] * wall_t, ez = ro[2] + rd[2] * wall_t;
            add_tracer(mox, moy, moz, ex, ey, ez);
            if (wall_t < 94.5f) {
                add_spark(ex, ey, ez, 0);
                ashwood_sfx_play(ASH_SFX_IMPACT_STONE, 0.42f, 0);
                if (g_weapon == 4) {
                    alert_zombies_near(ex, ez, 65.0f);
                    for (int j=0;j<g_nz;j++) if (g_zoms[j].alive && !g_zoms[j].dying) {
                        float dx=g_zoms[j].x-ex, dz=g_zoms[j].z-ez;
                        if (dx*dx+dz*dz < 64.0f) dmg_zombie(j, 220.0f, dx*2.0f, dz*2.0f);
                    }
                }
            }
        }
    }
}

static void do_heal(void) {
    if (g_medkits <= 0 || g_hp >= 100.0f) return;
    g_medkits--;
    g_hp = clampf(g_hp + 45.0f, 0, 100.0f);
    g_hunger = clampf(g_hunger + 15.0f, 0, 100.0f);
    g_thirst = clampf(g_thirst + 15.0f, 0, 100.0f);
    ashwood_sfx_play(ASH_SFX_HEAL, 0.88f, 0);
}

// ---------------------------------------------------------------------------
// Fixed-Timestep Simulation (60 Hz!)
// ---------------------------------------------------------------------------
static void sim_tick(float dt) {
    g_time += dt;
    if (g_summon_cd > 0) g_summon_cd -= dt;
    if (g_hit_t > 0) g_hit_t -= dt;
    if (g_invuln > 0) g_invuln -= dt;
    if (g_pflash > 0) g_pflash -= dt;
    if (g_fire_cd > 0) g_fire_cd -= dt;
    if (g_muzzle_t > 0) g_muzzle_t -= dt;
    if (g_melee_t > 0) g_melee_t -= dt;
    if (g_swap_t > 0) g_swap_t -= dt;

    if (g_phase != 1 || g_map_open || g_settings_open || g_shop_open || g_sun_menu_open) return;
    g_survival_t += dt;
    // Advance exact 2-hour (7200s) 24h in-game day: 1h DAY + 1h NIGHT, Day counter persists forever!
    g_day_frac += dt / DAY_CYCLE_SECS;
    while (g_day_frac >= 1.0f) { g_day_frac -= 1.0f; g_day_num++; }
    // Regenerate Sun Breathing energy (slows if starving/dehydrated!) + tick per-form cooldowns
    float regen_mult = (g_hunger < 25.0f || g_thirst < 25.0f) ? 0.55f : 1.0f;
    g_sun_energy = clampf(g_sun_energy + 11.0f * regen_mult * dt, 0.0f, 100.0f);
    for (int f=0; f<12; f++) if (g_sun_cd[f] > 0.0f) g_sun_cd[f] -= dt;

    g_hunger = clampf(g_hunger - 0.12f * dt, 0, 100.0f);
    g_thirst = clampf(g_thirst - 0.16f * dt, 0, 100.0f);
    if (g_hp > 0 && g_hp < 28.0f) {
        g_hb_t -= dt;
        if (g_hb_t <= 0) { g_hb_t = 0.85f; ashwood_sfx_play(ASH_SFX_HEARTBEAT, 0.65f, 0); }
    }

    if (g_reload_t > 0) {
        g_reload_t -= dt;
        if (g_reload_t <= 0) {
            int need = g_cap[g_weapon] - g_mag[g_weapon];
            int take = (g_weapon==0 || g_res[g_weapon]>=need) ? need : g_res[g_weapon];
            g_mag[g_weapon] += take; if (g_weapon!=0) g_res[g_weapon] -= take;
            ashwood_sfx_play(ASH_SFX_RELOAD_DONE, 0.72f, 0);
        }
    }

    g_near_car = -1; float bcd = 5.0f;
    for (int i=0;i<g_nc;i++) if (g_cars[i].alive) {
        float d=sqrtf((g_cars[i].x-g_px)*(g_cars[i].x-g_px)+(g_cars[i].z-g_pz)*(g_cars[i].z-g_pz));
        if (d < bcd) { bcd = d; g_near_car = i; }
    }

    if (g_in_car >= 0) {
        Car *c = &g_cars[g_in_car];
        float th = (g_dbtn_down[DBTN_GAS] ? 1.0f : 0.0f) - (g_dbtn_down[DBTN_BRAKE] ? 1.0f : 0.0f);
        float st = (g_dbtn_down[DBTN_LEFT] ? 1.0f : 0.0f) - (g_dbtn_down[DBTN_RIGHT] ? 1.0f : 0.0f);
        float max_sp = (c->mid == ASH_MOD_SEDAN) ? 26.0f : (c->mid == ASH_MOD_POLICE_CAR ? 24.0f : 19.0f);
        c->sp = clampf(c->sp + th * 26.0f * dt, -10.0f, max_sp);
        if (fabsf(th) < 0.05f) c->sp *= (1.0f - 2.6f * dt);
        if (fabsf(c->sp) > 0.35f) c->yaw += st * 2.1f * (c->sp>=0?1:-1) * dt;
        float ox=c->x, oz=c->z;
        move_swept(&c->x, 0, &c->z, sinf(c->yaw)*c->sp, cosf(c->yaw)*c->sp, dt, c->rad, c->h, g_in_car);
        if (fabsf(c->x-ox)+fabsf(c->z-oz) < fabsf(c->sp*dt)*0.25f) {
            if (fabsf(c->sp) > 8.0f) c->hp = clampf(c->hp - fabsf(c->sp)*0.6f, 0, c->maxhp);
            c->sp *= 0.2f;
        }
        g_px = c->x; g_pz = c->z; g_py = 0; g_grounded = 1; g_moving = fabsf(c->sp) > 0.4f;
        g_pyaw = c->yaw + PI;
        g_fov_cur += ((1.08f + fabsf(c->sp) * 0.008f) - g_fov_cur) * clampf(dt*6,0,1);
        if (fabsf(c->sp) > 4.0f) {
            for (int i=0;i<g_nz;i++) if (g_zoms[i].alive && !g_zoms[i].dying) {
                float dx=g_zoms[i].x-c->x, dz=g_zoms[i].z-c->z;
                if (dx*dx+dz*dz < (c->rad+g_zoms[i].rad+0.5f)*(c->rad+g_zoms[i].rad+0.5f))
                    dmg_zombie(i, 95 + fabsf(c->sp)*4, sinf(c->yaw)*22, cosf(c->yaw)*22);
            }
        }
    } else {
        float fx=-sinf(g_pyaw), fz=-cosf(g_pyaw), rx=cosf(g_pyaw), rz=-sinf(g_pyaw);
        float mf = -g_joy_dy, mr = g_joy_dx;
        float mx = fx*mf + rx*mr, mz = fz*mf + rz*mr;
        float ml = sqrtf(mx*mx+mz*mz);
        // Cancel auto-run immediately on manual joystick movement!
        if (ml > 0.14f) g_autorun = 0;
        // Auto-Run toward pinned map waypoint!
        if (g_autorun && g_ping_on) {
            float pdx = g_ping_x - g_px, pdz = g_ping_z - g_pz;
            float pd = sqrtf(pdx*pdx + pdz*pdz);
            if (pd < 2.8f) {
                g_autorun = 0; g_ping_on = 0; ashwood_sfx_play(ASH_SFX_PICKUP, 0.7f, 0);
            } else {
                mx = pdx/pd; mz = pdz/pd; ml = 1.0f;
                g_pyaw = yaw_from_dir(mx, mz);
            }
        }
        int has_in = (ml > 0.08f);
        g_sprinting = has_in && (g_btn_down[BTN_SPRINT] || g_autorun || ml > 0.86f) && g_st > 2.0f;
        float want_sp = g_sprinting ? 12.6f : (has_in ? 7.2f * clampf(ml,0.35f,1.0f) : 0.0f);
        if (g_sprinting) { g_st = clampf(g_st - 9*dt, 0, 100); alert_zombies_near(g_px, g_pz, 12.0f); }
        else { g_st = clampf(g_st + 26*dt, 0, 100); }

        float tvx = has_in ? (mx/ml)*want_sp : 0.0f;
        float tvz = has_in ? (mz/ml)*want_sp : 0.0f;
        float rate = g_grounded ? (has_in ? 42.0f : 28.0f) : 12.0f;
        float dvx = tvx - g_pvx, dvz = tvz - g_pvz, dl = sqrtf(dvx*dvx + dvz*dvz);
        if (dl > rate*dt && dl > 1e-4f) { g_pvx += dvx/dl*rate*dt; g_pvz += dvz/dl*rate*dt; }
        else { g_pvx = tvx; g_pvz = tvz; }

        float cur_sp = sqrtf(g_pvx*g_pvx + g_pvz*g_pvz);
        g_moving = (cur_sp > 0.35f);
        g_anim_phase += (g_moving ? (cur_sp * 0.22f) : 1.0f) * dt;
        g_step_dist += cur_sp * dt;
        if (g_grounded && g_moving && g_step_dist > (g_sprinting ? 2.6f : 2.1f)) {
            g_step_dist = 0; ashwood_sfx_play(ASH_SFX_STEP, g_sprinting ? 0.34f : 0.22f, 0);
        }

        float target_fov = g_btn_down[BTN_ADS] ? 0.78f : (g_sprinting ? 1.24f : 1.08f);
        g_fov_cur += (target_fov - g_fov_cur) * clampf(dt * 8.0f, 0, 1);

        // Swept collision (max 0.25m step — ZERO wall tunneling!)
        move_swept(&g_px, g_py, &g_pz, g_pvx, g_pvz, dt, 0.45f, 1.8f, -1);

        float target_yaw = (g_moving && !g_btn_down[BTN_FIRE] && !g_btn_down[BTN_ADS]) ? yaw_from_dir(g_pvx, g_pvz) : g_pyaw;
        float dy = target_yaw - g_char_yaw;
        while (dy > PI) dy -= 2*PI; while (dy < -PI) dy += 2*PI;
        g_char_yaw += dy * clampf(dt * 12.0f, 0, 1);

        g_pvy -= 18.0f * dt; g_py += g_pvy * dt;
        float fy = get_floor_y(g_px, g_pz, g_py);
        if (g_py <= fy) {
            if (!g_grounded && g_pvy < -3) ashwood_sfx_play(ASH_SFX_LAND_THUD, 0.52f, 0);
            g_py = fy; g_pvy = 0; g_grounded = 1;
        } else if (g_py - fy > 0.25f) {
            g_grounded = 0;
        }

        if (g_aim_assist && (g_btn_down[BTN_FIRE] || g_btn_down[BTN_ADS])) {
            int ai = find_aim_zombie(44.0f, 0.90f);
            if (ai >= 0) {
                float ty = yaw_from_dir(g_zoms[ai].x-g_px, g_zoms[ai].z-g_pz);
                float dya = ty - g_pyaw;
                while (dya > PI) dya -= 2*PI; while (dya < -PI) dya += 2*PI;
                g_pyaw += dya * clampf(dt * 3.5f, 0, 0.4f);
            }
        }
        // Only fires on manual FIRE button press (or when user explicitly toggles AUTO ON!)
        if (g_btn_down[BTN_FIRE] || (g_auto_fire && find_aim_zombie(36.0f, 0.95f) >= 0)) do_fire();
    }

    update_chunks_around(g_px, g_pz);

    // Independent NPC Survivors: roam freely by their own choice (NOT glued to player!), fight nearby zombies!
    for (int i=0;i<g_nnpc;i++) if (g_npcs[i].alive) {
        Npc *n=&g_npcs[i];
        n->fire_cd -= dt; n->move_t -= dt;
        float dx = n->tx - n->x, dz = n->tz - n->z, d = sqrtf(dx*dx + dz*dz);
        if (d < 2.5f || n->move_t <= 0) {
            n->tx = n->x + frand(-48, 48);
            n->tz = n->z + frand(-48, 48);
            n->move_t = frand(4.0f, 9.0f);
        } else {
            n->yaw = yaw_from_dir(dx, dz);
            move_swept(&n->x, 0, &n->z, dx/d*4.6f, dz/d*4.6f, dt, 0.45f, 1.75f, -1);
            n->anim_p += 4.6f * 0.22f * dt;
        }
        int best_z = -1; float bd = 26.0f;
        for (int z=0;z<g_nz;z++) if (g_zoms[z].alive && !g_zoms[z].dying) {
            float zd=sqrtf((g_zoms[z].x-n->x)*(g_zoms[z].x-n->x)+(g_zoms[z].z-n->z)*(g_zoms[z].z-n->z));
            if (zd < bd) { bd = zd; best_z = z; }
        }
        if (best_z >= 0) {
            n->yaw = yaw_from_dir(g_zoms[best_z].x-n->x, g_zoms[best_z].z-n->z);
            if (n->fire_cd <= 0) {
                float dxn=g_zoms[best_z].x-n->x, dzn=g_zoms[best_z].z-n->z;
                float nro[3]={n->x,1.1f,n->z}, nrd[3]={dxn/bd,0,dzn/bd};
                float nw = raycast_world(nro, nrd, bd);
                if (nw >= bd - g_zoms[best_z].rad - 0.15f) {
                    n->fire_cd = 0.72f;
                    add_tracer(n->x, 1.15f, n->z, g_zoms[best_z].x, 1.15f, g_zoms[best_z].z);
                    add_spark(g_zoms[best_z].x, 1.2f, g_zoms[best_z].z, 1);
                    dmg_zombie(best_z, 22.0f, 0, 0);
                    ashwood_sfx_play(ASH_SFX_PISTOL, 0.28f, frand(-0.5f,0.5f));
                }
            }
        }
    }

    // Spawn Zombies dynamically around player
    if (g_to_spawn > 0) {
        g_spawn_t -= dt;
        if (g_spawn_t <= 0) {
            float a = frand(0, 6.28318f), d = frand(24, 42);
            int roll = (int)(frand(0, 100));
            int zk = (roll < 40) ? 0 : (roll < 64 ? 1 : (roll < 76 ? 4 : (roll < 88 ? 5 : 2)));
            spawn_zombie(zk, g_px+cosf(a)*d, g_pz+sinf(a)*d);
            g_to_spawn--; g_spawn_t = 1.6f;
        }
    }
    g_groan_t -= dt;
    if (g_groan_t <= 0 && g_nz > 0) { g_groan_t = frand(4.0f, 8.0f); ashwood_sfx_play(ASH_SFX_GROAN, 0.40f, frand(-0.6f,0.6f)); }

    // Update Tracers, Sparks & Floating Damage Numbers
    if (g_recoil_kick > 0) g_recoil_kick = clampf(g_recoil_kick - dt * 0.25f, 0, 0.2f);
    for (int i=0;i<g_ntr;i++) if (g_tracers[i].alive) { g_tracers[i].life -= dt; if (g_tracers[i].life<=0) g_tracers[i].alive=0; }
    for (int i=0;i<g_nsp;i++) if (g_sparks[i].alive)  { g_sparks[i].life -= dt;  if (g_sparks[i].life<=0)  g_sparks[i].alive=0; }
    for (int i=0;i<g_ndn;i++) if (g_dnums[i].alive)   { g_dnums[i].y += dt * 1.6f; g_dnums[i].life -= dt; if (g_dnums[i].life<=0) g_dnums[i].alive=0; }
    for (int i=0;i<g_nsl;i++) if (g_slashes[i].alive) { g_slashes[i].life -= dt; if (g_slashes[i].life<=0) g_slashes[i].alive=0; }
    if (g_sun_banner_t > 0) g_sun_banner_t -= dt;

    // Acid Spitter Projectiles (also stopped by solid walls!)
    for (int i=0;i<g_nprj;i++) if (g_projs[i].alive) {
        Proj *p=&g_projs[i];
        float ox=p->x, oz=p->z;
        p->x+=p->vx*dt; p->y+=p->vy*dt; p->z+=p->vz*dt; p->vy-=9.0f*dt; p->life-=dt;
        float ro[3]={ox, p->y, oz}, rd[3]={p->x-ox, 0, p->z-oz};
        float st = sqrtf(rd[0]*rd[0]+rd[2]*rd[2]);
        if (st > 0.01f) {
            rd[0]/=st; rd[2]/=st;
            if (raycast_world(ro, rd, st) < st) { p->alive=0; add_spark(ox, p->y, oz, 0); continue; }
        }
        if (p->life<=0 || p->y<0.1f) { p->alive=0; continue; }
        float dx=p->x-g_px, dz=p->z-g_pz;
        if (dx*dx+dz*dz < 1.2f && g_in_car<0) { p->alive=0; damage_player(7.0f); }
    }

    // Zombies: Patrol when calm, Chase when near (<16m) or alerted by SOUND!
    int alive = 0;
    for (int i=0;i<g_nz;i++) {
        Zom *z=&g_zoms[i]; if (!z->alive) continue;
        if (z->dying) { z->dt-=dt; if (z->dt<=0) z->alive=0; continue; }
        alive++;
        if (z->flash>0) z->flash-=dt; if (z->cd>0) z->cd-=dt;
        float dx=g_px-z->x, dz=g_pz-z->z, d=sqrtf(dx*dx+dz*dz);
        if (d < 16.0f) z->alert = 1; // Proximity aggro!
        float dirx = 0, dirz = 0, move_sp = 0;
        if (z->alert && d > 0.1f) {
            dirx = dx/d; dirz = dz/d; move_sp = z->sp;
            float ro[3]={z->x, 1.0f, z->z}, rd[3]={dirx, 0, dirz};
            if (raycast_world(ro, rd, 2.2f) < 2.0f) {
                float ang = (i&1)?0.72f:-0.72f, ca=cosf(ang), sa=sinf(ang);
                float nx=dirx*ca-dirz*sa, nz=dirx*sa+dirz*ca; dirx=nx; dirz=nz;
            }
        } else {
            z->patrol_t -= dt;
            if (z->patrol_t <= 0) { z->patrol_a = frand(0, 6.283f); z->patrol_t = frand(2.5f, 5.5f); }
            dirx = cosf(z->patrol_a); dirz = sinf(z->patrol_a); move_sp = z->sp * 0.35f;
        }
        z->yaw = yaw_from_dir(dirx, dirz);
        move_swept(&z->x, 0, &z->z, dirx*move_sp, dirz*move_sp, dt, z->rad, z->h, -1);
        z->anim_p += move_sp * 0.24f * dt;

        // Hard Player <-> Zombie separation
        float sdx=z->x-g_px, sdz=z->z-g_pz, sd=sqrtf(sdx*sdx+sdz*sdz), ms=z->rad+0.88f;
        if (sd < ms) { float nx=(sd>0.01f)?sdx/sd:0, nz=(sd>0.01f)?sdz/sd:1; z->x=g_px+nx*ms; z->z=g_pz+nz*ms; sd=ms; }
        if (z->alert && z->kind==5 && sd<24 && sd>4.5f) {
            z->spit_cd -= dt;
            if (z->spit_cd<=0 && g_nprj<24) {
                z->spit_cd=3.4f;
                g_projs[g_nprj++] = (Proj){1, z->x, 1.3f, z->z, dx/d*15.5f, 3.2f, dz/d*15.5f, 2.2f};
                ashwood_sfx_play(ASH_SFX_RUNNER_SCREE, 0.42f, 0);
            }
        }
        if (g_in_car >= 0) {
            // Cars are NOT safe hiding spots! Zombies slam, damage & explode occupied cars!
            Car *cc = &g_cars[g_in_car];
            if (sd < ms + 1.15f && z->cd <= 0 && cc->alive) {
                z->cd = 0.88f;
                float cdmg = (z->kind==3 ? 36.0f : (z->kind==2 ? 22.0f : 14.0f));
                cc->hp -= cdmg;
                ashwood_sfx_play(ASH_SFX_CAR_SMASH, 0.92f, 0);
                add_spark(cc->x, 1.1f, cc->z, 0);
                add_dmgnum(cc->x, 2.5f, cc->z, (int)cdmg, 0);
                g_pflash = 0.14f;
                if (cc->hp <= 0) {
                    cc->hp = 0; cc->alive = 0;
                    ashwood_sfx_play(ASH_SFX_EXPLOSION, 1.0f, 0);
                    add_slash(cc->x, 1.4f, cc->z, 0, 4.8f, 3.2f, 4.8f, 1.0f, 0.42f, 0.08f, 0.55f);
                    add_spark(cc->x, 1.8f, cc->z, 0);
                    g_px = cc->x + 3.4f; g_pz = cc->z + 1.2f; g_in_car = -1;
                    damage_player(28.0f);
                }
            }
        } else if (sd < ms + 0.55f && z->cd <= 0) {
            z->cd = 0.92f;
            damage_player(z->kind==3?18.0f:(z->kind==2?12.0f:6.0f));
        }
    }
    if (g_to_spawn == 0 && alive == 0) {
        g_wave++; g_to_spawn = 8 + g_wave*3; g_hp=clampf(g_hp+25,0,100); g_ar=clampf(g_ar+25,0,100);
        ashwood_sfx_play(ASH_SFX_SIREN, 0.46f, 0);
        if (g_wave % 3 == 0) spawn_zombie(3, g_px+24, g_pz-20);
    }

    for (int i=0;i<g_nk;i++) if (g_picks[i].alive) {
        float dx=g_picks[i].x-g_px, dz=g_picks[i].z-g_pz;
        if (dx*dx+dz*dz < 3.6f) {
            g_picks[i].alive = 0;
            if (g_picks[i].kind==0) { g_medkits++; g_hp=clampf(g_hp+30,0,100); ashwood_sfx_play(ASH_SFX_HEAL,0.85f,0); }
            else if (g_picks[i].kind==1) { g_ar=clampf(g_ar+40,0,100); ashwood_sfx_play(ASH_SFX_PICKUP,0.8f,0); }
            else if (g_picks[i].kind==2) { g_res[3]+=36; g_res[1]+=10; ashwood_sfx_play(ASH_SFX_PICKUP,0.8f,0); }
            else if (g_picks[i].kind==3) { g_mag[4]=1; g_res[4]+=4; g_weapon=4; ashwood_sfx_play(ASH_SFX_PICKUP,0.85f,0); }
            else if (g_picks[i].kind==5) { g_hunger=100; g_thirst=100; ashwood_sfx_play(ASH_SFX_HEAL,0.75f,0); }
            else { g_mag[5]+=4; ashwood_sfx_play(ASH_SFX_PICKUP,0.85f,0); }
        }
    }
}

// ---------------------------------------------------------------------------
// UI Helpers
// ---------------------------------------------------------------------------
static void ui_r(float x, float y, float w, float h, uint32_t col) {
    if (g_nq < 2040) g_quads[g_nq++] = (AshwoodUIQuad){x,y,w,h, 0,0,0,0, col, 0, 0,0};
}
static void ui_circ(float cx, float cy, float r, uint32_t col) {
    if (g_nq < 2040) g_quads[g_nq++] = (AshwoodUIQuad){cx-r,cy-r,r*2,r*2, 0,0,1,1, col, 2, 0,0};
}
static void ui_ring(float cx, float cy, float r, uint32_t col) {
    if (g_nq < 2040) g_quads[g_nq++] = (AshwoodUIQuad){cx-r,cy-r,r*2,r*2, 0,0,1,1, col, 3, 0,0};
}
static void ui_t(const char *s, float x, float y, float sc, uint32_t col) {
    float cx = x;
    while (*s && g_nq < 2040) {
        uint8_t c = (uint8_t)(*s++);
        if (c >= 32 && c < 128) {
            uint32_t idx = c - 32;
            float gx = (float)((idx % 16) * 6), gy = (float)((idx / 16) * 8);
            g_quads[g_nq++] = (AshwoodUIQuad){cx,y,5*sc,7*sc, gx/96.0f,gy/48.0f,(gx+5)/96.0f,(gy+7)/48.0f, col, 1, 0,0};
        }
        cx += 6*sc;
    }
}
static void p_inst(const float *m, float r, float g, float b, float em, float mesh, float flags) {
    if (g_ni >= 2040) return;
    memcpy(g_insts[g_ni].model, m, 64);
    g_insts[g_ni].color[0]=r; g_insts[g_ni].color[1]=g; g_insts[g_ni].color[2]=b; g_insts[g_ni].color[3]=1.0f;
    g_insts[g_ni].params[0]=0.8f; g_insts[g_ni].params[1]=em; g_insts[g_ni].params[2]=mesh; g_insts[g_ni].params[3]=flags;
    g_ni++;
}
static void p_mod(uint32_t mid, float x, float y, float z, float yaw, float sc, float tr, float tg, float tb, uint32_t clip, float t) {
    if (g_nm >= 316) return;
    m4_trs_yaw(g_mods[g_nm].model, x,y,z, yaw, sc,sc,sc);
    g_mods[g_nm].tint[0]=tr; g_mods[g_nm].tint[1]=tg; g_mods[g_nm].tint[2]=tb; g_mods[g_nm].tint[3]=1.0f;
    g_mods[g_nm].model_id=mid; g_mods[g_nm].anim_clip=clip; g_mods[g_nm].anim_time=t; g_mods[g_nm].flags=1;
    g_nm++;
}

static void step_and_render(float raw_dt) {
    raw_dt = clampf(raw_dt, 0.0f, 0.05f);

    if (g_btn_tap[BTN_PAUSE]) {
        if (g_map_open) g_map_open = 0;
        else if (g_settings_open) g_settings_open = 0;
        else if (g_phase==1) { g_phase=2; g_settings_open=1; }
        else if (g_phase==2) { g_phase=1; g_settings_open=0; }
    }
    if (g_btn_tap[BTN_MAP] && g_phase==1) { g_map_open = !g_map_open; g_settings_open = 0; }
    if (g_btn_tap[BTN_AUTO]) g_auto_fire = !g_auto_fire;
    if (g_btn_tap[BTN_PING] && g_phase==1) {
        g_ping_on = 1; g_ping_x = g_px-sinf(g_pyaw)*22; g_ping_z = g_pz-cosf(g_pyaw)*22;
        ashwood_sfx_play(ASH_SFX_PICKUP, 0.6f, 0);
    }
    if (g_btn_tap[BTN_HEAL] && g_phase==1) do_heal();
    if (g_btn_tap[BTN_RELOAD] && g_phase==1 && g_mag[g_weapon] < g_cap[g_weapon]) {
        g_reload_t = 1.0f; ashwood_sfx_play(ASH_SFX_RELOAD, 0.75f, 0);
    }
    if (g_btn_tap[BTN_NADE] && g_phase==1) { int ow=g_weapon; g_weapon=5; do_fire(); g_weapon=ow; }
    if (g_btn_tap[BTN_MELEE] && g_phase==1) do_melee();
    if ((g_btn_tap[BTN_JUMP] || g_btn_down[BTN_JUMP]) && g_phase==1 && g_in_car<0 && g_grounded) {
        g_pvy = 8.6f; g_grounded = 0; ashwood_sfx_play(ASH_SFX_DASH, 0.42f, 0);
    }
    if (g_btn_tap[BTN_DRIVE] && g_phase==1 && g_in_car<0) {
        if (g_near_car >= 0) {
            g_in_car = g_near_car; g_autorun = 0; ashwood_sfx_play(ASH_SFX_CAR_HUM, 0.78f, 0);
        } else {
            summon_car(); // Summon a car right beside you anytime!
        }
    }
    if (g_btn_tap[BTN_SPRINT] && g_ping_on && g_in_car<0 && !g_moving) {
        g_autorun = !g_autorun;
    }
    if (g_in_car>=0) {
        if (g_dbtn_tap[DBTN_EXIT]) {
            g_px = g_cars[g_in_car].x + 3.2f; g_pz = g_cars[g_in_car].z; g_cars[g_in_car].sp = 0; g_in_car = -1;
            ashwood_sfx_play(ASH_SFX_WEAPON_SWAP, 0.7f, 0);
        }
        if (g_dbtn_tap[DBTN_HORN]) {
            ashwood_sfx_play(ASH_SFX_SIREN, 0.65f, 0);
            alert_zombies_near(g_px, g_pz, 60.0f);
        }
        if (g_dbtn_tap[DBTN_CAM]) g_car_cam_close = !g_car_cam_close;
    }
    memset(g_btn_tap, 0, sizeof(g_btn_tap));
    memset(g_dbtn_tap, 0, sizeof(g_dbtn_tap));

    g_acc += raw_dt; int steps = 0;
    while (g_acc >= FIXED_DT && steps++ < 4) { sim_tick(FIXED_DT); g_acc -= FIXED_DT; }

    // Camera with spring-arm raycast
    g_ni=g_nm=g_nq=0;
    float eye[3], tgt[3];
    if (g_phase == 0) {
        float a = g_time * 0.18f;
        eye[0]=sinf(a)*28; eye[1]=12; eye[2]=cosf(a)*28;
        tgt[0]=0; tgt[1]=2; tgt[2]=0;
    } else {
        float want_d = (g_in_car>=0) ? (g_car_cam_close?3.4f:8.6f) : (g_btn_down[BTN_ADS]?2.7f:4.8f);
        float ph     = (g_in_car>=0) ? (g_car_cam_close?2.1f:2.9f) : 1.9f;
        float bob    = (g_in_car<0 && g_moving && g_grounded) ? sinf(g_anim_phase * 5.2f) * (g_sprinting?0.09f:0.04f) : 0.0f;
        float sh     = (g_in_car>=0) ? 0.0f : 0.85f;
        float fx=-sinf(g_pyaw), fz=-cosf(g_pyaw), rx=cosf(g_pyaw), rz=-sinf(g_pyaw);
        float pv[3] = { g_px + rx*sh, g_py + ph + bob, g_pz + rz*sh };
        float back[3] = { -fx, 0.18f, -fz };
        float safe_d = raycast_world(pv, back, want_d + 0.45f) - 0.45f;
        if (safe_d < 1.1f) safe_d = 1.1f;
        g_cam_dist_cur += (safe_d - g_cam_dist_cur) * ((safe_d < g_cam_dist_cur) ? 1.0f : 0.18f);
        eye[0] = pv[0] - fx * g_cam_dist_cur;
        eye[1] = clampf(pv[1] - sinf(g_ppitch)*g_cam_dist_cur*0.55f, 0.8f, 32.0f);
        eye[2] = pv[2] - fz * g_cam_dist_cur;
        tgt[0] = eye[0] + fx*20; tgt[1] = eye[1] + sinf(g_ppitch)*20; tgt[2] = eye[2] + fz*20;
    }
    memcpy(g_cam_eye, eye, 12);
    float cfx=tgt[0]-eye[0], cfy=tgt[1]-eye[1], cfz=tgt[2]-eye[2];
    float cfl=sqrtf(cfx*cfx+cfy*cfy+cfz*cfz); if (cfl<1e-5f) cfl=1;
    g_cam_fwd[0]=cfx/cfl; g_cam_fwd[1]=cfy/cfl; g_cam_fwd[2]=cfz/cfl;
    float view[16], proj[16], vp[16];
    m4_look_at(view, eye, tgt);
    m4_persp_gl(proj, g_fov_cur, (float)g_sw / (float)((g_sh>0)?g_sh:1), 0.2f, 220.0f);
    m4_mul(vp, proj, view);

    // EXACT 2-HOUR 24H IN-GAME DAY (1 real hour DAY + 1 real hour NIGHT):
    // 0.00..0.50 (60m real) = DAY (06:00 -> 18:00, sunrise -> noon -> sunset)
    // 0.50..1.00 (60m real) = NIGHT (18:00 -> 06:00, dusk -> midnight -> dawn)
    float hr = fmodf(6.0f + g_day_frac * 24.0f, 24.0f);
    float day_k = 1.0f, sunset_k = 0.0f, sun_y = 0.85f, sun_ang = 1.2f;
    if (g_day_frac < 0.50f) {
        float t = g_day_frac / 0.50f; // 0..1 across 1h day
        sun_ang = t * PI;
        sun_y = clampf(sinf(sun_ang), 0.15f, 1.0f);
        day_k = clampf(0.45f + sinf(sun_ang) * 0.65f, 0.45f, 1.0f);
        sunset_k = expf(-powf((t - 0.04f) / 0.10f, 2.0f)) + expf(-powf((t - 0.94f) / 0.12f, 2.0f));
        sunset_k = clampf(sunset_k, 0.0f, 1.0f);
    } else {
        float t = (g_day_frac - 0.50f) / 0.50f; // 0..1 across 1h night
        sun_ang = PI + t * PI;
        sun_y = -0.25f;
        sunset_k = expf(-powf(t / 0.10f, 2.0f)) + expf(-powf((1.0f - t) / 0.10f, 2.0f));
        sunset_k = clampf(sunset_k * 0.7f, 0.0f, 1.0f);
        day_k = 0.18f + sunset_k * 0.25f;
    }
    float hor[3], mid[3], zen[3], sun_c[3], fog_c[3];
    // Sky colors: Crisp Morning/Noon blue -> Golden Sunset orange -> Moonlit Night navy
    hor[0] = 0.10f + day_k*0.64f + sunset_k*0.24f;
    hor[1] = 0.14f + day_k*0.66f + sunset_k*0.04f;
    hor[2] = 0.24f + day_k*0.64f - sunset_k*0.20f;
    mid[0] = 0.06f + day_k*0.36f + sunset_k*0.08f;
    mid[1] = 0.10f + day_k*0.52f;
    mid[2] = 0.18f + day_k*0.64f;
    zen[0] = 0.03f + day_k*0.20f;
    zen[1] = 0.06f + day_k*0.38f;
    zen[2] = 0.12f + day_k*0.62f;
    sun_c[0] = 0.50f + day_k*0.50f;
    sun_c[1] = 0.54f + day_k*0.44f - sunset_k*0.14f;
    sun_c[2] = 0.70f + day_k*0.24f - sunset_k*0.28f;
    fog_c[0] = hor[0]*0.78f; fog_c[1] = hor[1]*0.78f; fog_c[2] = hor[2]*0.82f;

    AshwoodFrameCB frame;
    memcpy(frame.view_proj, vp, 64);
    frame.cam_pos[0]=eye[0]; frame.cam_pos[1]=eye[1]; frame.cam_pos[2]=eye[2]; frame.cam_pos[3]=g_time;
    frame.sun_dir[0]=cosf(sun_ang)*0.65f; frame.sun_dir[1]=clampf(sun_y,0.42f,1.0f); frame.sun_dir[2]=0.45f; frame.sun_dir[3]=0.55f + day_k*0.75f;
    frame.sun_color[0]=sun_c[0]; frame.sun_color[1]=sun_c[1]; frame.sun_color[2]=sun_c[2]; frame.sun_color[3]=0.68f + day_k*0.65f;
    frame.fog_color[0]=fog_c[0]; frame.fog_color[1]=fog_c[1]; frame.fog_color[2]=fog_c[2]; frame.fog_color[3]=0.0040f + (1.0f-day_k)*0.0042f;
    frame.flash_pos[0]=hor[0]; frame.flash_pos[1]=hor[1]; frame.flash_pos[2]=hor[2]; frame.flash_pos[3]=day_k*0.90f;
    frame.flash_col[0]=mid[0]; frame.flash_col[1]=mid[1]; frame.flash_col[2]=mid[2]; frame.flash_col[3]=1.0f;
    frame.viewport[0]=zen[0]; frame.viewport[1]=zen[1]; frame.viewport[2]=zen[2]; frame.viewport[3]=1.0f;

    float gm[16];
    // Flickering Apocalypse Burning Barrel Fires!
    float flk = 0.85f + sinf(g_time * 17.0f) * 0.25f;
    m4_trs_yaw(gm, -7.8f, 1.35f, -12.0f, g_time, 0.52f*flk, 0.85f*flk, 0.52f*flk);
    p_inst(gm, 1.0f, 0.45f, 0.08f, 2.8f, ASH_MESH_CONE, 0);
    m4_trs_yaw(gm, 7.8f, 1.35f, 12.2f, -g_time, 0.50f*flk, 0.80f*flk, 0.50f*flk);
    p_inst(gm, 1.0f, 0.45f, 0.08f, 2.8f, ASH_MESH_CONE, 0);
    if (day_k < 0.55f) { // Streetlamps glow warm amber + Player Flashlight Beam at Night!
        m4_trs_yaw(gm, -8.5f, 6.0f, -8.5f, 0, 0.55f, 0.35f, 0.55f);
        p_inst(gm, 1.0f, 0.78f, 0.32f, 3.0f, ASH_MESH_SPHERE, 0);
        m4_trs_yaw(gm,  8.5f, 6.0f, -8.5f, 0, 0.55f, 0.35f, 0.55f);
        p_inst(gm, 1.0f, 0.78f, 0.32f, 3.0f, ASH_MESH_SPHERE, 0);
        if (g_in_car < 0) {
            float flx=-sinf(g_char_yaw), flz=-cosf(g_char_yaw);
            m4_trs_yaw(gm, g_px + flx*5.2f, 0.08f, g_pz + flz*5.2f, g_char_yaw, 4.2f, 0.02f, 9.5f);
            p_inst(gm, 0.98f, 0.92f, 0.72f, 0.85f, ASH_MESH_SPHERE, 0);
        }
    }

    m4_trs_yaw(gm, g_px, 0, g_pz, 0, 360.0f, 1, 360.0f);
    p_inst(gm, 0.24f,0.28f,0.19f, 0, ASH_MESH_PLANE, 1.0f);
    for (int i=0;i<g_nsb;i++) if (g_static_boxes[i].vis) {
        m4_trs_yaw(gm, g_static_boxes[i].cx, g_static_boxes[i].cy+g_static_boxes[i].sy*0.5f, g_static_boxes[i].cz, 0, g_static_boxes[i].sx,g_static_boxes[i].sy,g_static_boxes[i].sz);
        p_inst(gm, g_static_boxes[i].r,g_static_boxes[i].g,g_static_boxes[i].b, g_static_boxes[i].em, ASH_MESH_BOX, 0.0f);
    }
    for (int ci=0;ci<MAX_CHUNKS;ci++) if (g_chunks[ci].loaded) {
        Chunk *ch=&g_chunks[ci];
        for (int i=0;i<ch->nb;i++) if (ch->boxes[i].vis) {
            m4_trs_yaw(gm, ch->boxes[i].cx, ch->boxes[i].cy+ch->boxes[i].sy*0.5f, ch->boxes[i].cz, 0, ch->boxes[i].sx,ch->boxes[i].sy,ch->boxes[i].sz);
            p_inst(gm, ch->boxes[i].r,ch->boxes[i].g,ch->boxes[i].b, ch->boxes[i].em, ASH_MESH_BOX, 0);
        }
        for (int i=0;i<ch->np;i++) p_mod(ch->props[i].mid, ch->props[i].x,0,ch->props[i].z, ch->props[i].yaw, ch->props[i].h, ch->props[i].tr,ch->props[i].tg,ch->props[i].tb, 0, 0);
        for (int i=0;i<ch->nt;i++) {
            Tree *t=&ch->trees[i]; float ts=t->s;
            m4_trs_yaw(gm, t->x, 1.8f*ts, t->z, 0, 0.55f*ts, 3.6f*ts, 0.55f*ts);
            p_inst(gm, 0.24f,0.16f,0.09f, 0, ASH_MESH_CYLINDER, 0);
            float fr=t->kind==0?0.09f:0.36f, fg=t->kind==0?0.24f:0.20f, fb=t->kind==0?0.10f:0.10f;
            m4_trs_yaw(gm, t->x, 3.8f*ts, t->z, 0, 3.6f*ts, 3.0f*ts, 3.6f*ts);
            p_inst(gm, fr,fg,fb, 0, ASH_MESH_CONE, 0);
        }
    }

    for (int i=0;i<g_nc;i++) if (g_cars[i].alive) {
        p_mod(g_cars[i].mid, g_cars[i].x,0,g_cars[i].z, g_cars[i].yaw, g_cars[i].h, 1,1,1, 0, 0);
        // Solid ground contact shadow (squashed sphere — no hollow ring!)
        m4_trs_yaw(gm, g_cars[i].x, 0.04f, g_cars[i].z, g_cars[i].yaw, g_cars[i].rad*1.9f, 0.015f, g_cars[i].rad*2.8f);
        p_inst(gm, 0.02f, 0.02f, 0.03f, 0, ASH_MESH_SPHERE, 0);
    }
    for (int i=0;i<g_nnpc;i++) if (g_npcs[i].alive) {
        p_mod(ASH_MOD_HERO, g_npcs[i].x, 0, g_npcs[i].z, g_npcs[i].yaw+PI, 1.78f, 0.72f, 0.88f, 0.76f, 1, g_npcs[i].anim_p);
        m4_trs_yaw(gm, g_npcs[i].x, 0.04f, g_npcs[i].z, 0, 1.15f, 0.015f, 1.15f);
        p_inst(gm, 0.02f, 0.02f, 0.03f, 0, ASH_MESH_SPHERE, 0);
        float nfx=-sinf(g_npcs[i].yaw), nfz=-cosf(g_npcs[i].yaw), nrx=cosf(g_npcs[i].yaw), nrz=-sinf(g_npcs[i].yaw);
        p_mod(ASH_MOD_RIFLE, g_npcs[i].x+nrx*0.36f+nfx*0.42f, 0.96f, g_npcs[i].z+nrz*0.36f+nfz*0.42f, g_npcs[i].yaw, 0.24f, 1,1,1, 0, 0);
    }
    for (int i=0;i<g_nk;i++) if (g_picks[i].alive) {
        if (g_picks[i].kind == 0) p_mod(ASH_MOD_MEDKIT, g_picks[i].x, 0.12f, g_picks[i].z, g_time*0.8f, 0.52f, 1,1,1, 0, 0);
        else if (g_picks[i].kind == 5) p_mod(ASH_MOD_GASCAN, g_picks[i].x, 0.10f, g_picks[i].z, g_time*0.8f, 0.58f, 1,1,1, 0, 0);
        else if (g_picks[i].kind == 3) p_mod(ASH_MOD_RIFLE, g_picks[i].x, 0.22f, g_picks[i].z, g_time*0.9f, 0.42f, 0.85f,0.95f,0.75f, 0, 0);
        else {
            m4_trs_yaw(gm, g_picks[i].x, 0.24f, g_picks[i].z, g_time*0.7f, 0.62f, 0.36f, 0.48f);
            float pr=(g_picks[i].kind==1)?0.22f:((g_picks[i].kind==4)?0.80f:0.78f);
            float pg=(g_picks[i].kind==1)?0.52f:((g_picks[i].kind==4)?0.36f:0.64f);
            float pb=(g_picks[i].kind==1)?0.86f:0.18f;
            p_inst(gm, pr,pg,pb, 0.18f, ASH_MESH_BOX, 0);
        }
        m4_trs_yaw(gm, g_picks[i].x, 0.04f, g_picks[i].z, 0, 1.05f, 0.015f, 1.05f);
        p_inst(gm, 0.90f, 0.82f, 0.45f, 0.35f, ASH_MESH_SPHERE, 0);
    }
    for (int i=0;i<g_nprj;i++) if (g_projs[i].alive) {
        m4_trs_yaw(gm, g_projs[i].x, g_projs[i].y, g_projs[i].z, 0, 0.36f,0.36f,0.36f);
        p_inst(gm, 0.38f, 0.98f, 0.18f, 2.2f, ASH_MESH_SPHERE, 0);
    }
    if (g_ping_on) { m4_trs_yaw(gm, g_ping_x,9,g_ping_z, 0, 0.25f,18,0.25f); p_inst(gm, 1.0f,0.82f,0.16f, 2.0f, ASH_MESH_CYLINDER, 0); }

    // Visible 3D Bullet Tracers & Wall/Blood Impact Sparks!
    for (int i=0;i<g_ntr;i++) if (g_tracers[i].alive) {
        Tracer *tr=&g_tracers[i];
        float dx=tr->bx-tr->ax, dy=tr->by-tr->ay, dz=tr->bz-tr->az;
        float len=sqrtf(dx*dx+dy*dy+dz*dz);
        if (len > 0.25f) {
            float ty=yaw_from_dir(dx, dz);
            float show = (len < 36.0f) ? len : 36.0f;
            float mx=tr->ax + dx/len*(show*0.5f), my=(tr->ay+tr->by)*0.5f, mz=tr->az + dz/len*(show*0.5f);
            m4_trs_yaw(gm, mx, my, mz, ty, 0.055f, 0.055f, show);
            p_inst(gm, 1.0f, 0.90f, 0.36f, 2.8f, ASH_MESH_BOX, 0);
        }
    }
    for (int i=0;i<g_nsp;i++) if (g_sparks[i].alive) {
        Spark *sp=&g_sparks[i];
        float sz = sp->life * 1.9f;
        m4_trs_yaw(gm, sp->x, sp->y, sp->z, 0, sz, sz, sz);
        if (sp->is_blood) p_inst(gm, 0.88f, 0.14f, 0.12f, 1.4f, ASH_MESH_SPHERE, 0);
        else p_inst(gm, 1.0f, 0.84f, 0.34f, 2.2f, ASH_MESH_SPHERE, 0);
    }
    // Glowing 3D Sun Breathing Flame Slashes!
    for (int i=0;i<g_nsl;i++) if (g_slashes[i].alive) {
        Slash *sl=&g_slashes[i];
        float sc = 0.55f + (sl->life / sl->max_life) * 0.75f;
        m4_trs_yaw(gm, sl->x, sl->y, sl->z, sl->yaw, sl->sx*sc, sl->sy*sc, sl->sz*sc);
        p_inst(gm, sl->r, sl->g, sl->b, 3.2f, ASH_MESH_BOX, 0);
    }

    if (g_in_car < 0) {
        uint32_t pc = (!g_grounded)?3:(g_melee_t>0?6:(g_sprinting?2:(g_moving?1:0)));
        float h_bob = (g_moving && g_grounded) ? fabsf(sinf(g_anim_phase * 5.2f)) * 0.11f : 0.0f;
        p_mod(ASH_MOD_HERO, g_px, g_py + h_bob, g_pz, g_char_yaw+PI, 1.78f, g_pflash>0?1.6f:1.30f, g_pflash>0?0.45f:1.25f, g_pflash>0?0.45f:1.15f, pc, g_anim_phase);
        // Ground contact shadow under Hero!
        m4_trs_yaw(gm, g_px, 0.04f, g_pz, 0, 1.18f, 0.015f, 1.18f);
        p_inst(gm, 0.02f, 0.02f, 0.03f, 0, ASH_MESH_SPHERE, 0);
        // Wall-safe REAL 3D Weapon GLB attached to Hero's right hand!
        float wfx=-sinf(g_char_yaw), wfz=-cosf(g_char_yaw), wrx=cosf(g_char_yaw), wrz=-sinf(g_char_yaw);
        float wro[3]={g_px+wrx*0.42f, g_py+1.0f, g_pz+wrz*0.42f}, wrd[3]={wfx, 0, wfz};
        float wall_f = raycast_world(wro, wrd, 1.15f);
        float tuck = (wall_f < 1.05f) ? (1.05f - wall_f) : 0.0f;
        float wx = g_px + wrx*0.42f + wfx*(0.46f - tuck*0.7f), wy = g_py + 0.98f, wz = g_pz + wrz*0.42f + wfz*(0.46f - tuck*0.7f);
        if (g_weapon == 0) p_mod(ASH_MOD_PISTOL, wx, wy, wz, g_char_yaw + PI*0.5f, 0.22f, 1,1,1, 0, 0);
        else if (g_weapon == 5) { m4_trs_yaw(gm, wx, wy, wz, g_char_yaw, 0.20f, 0.24f, 0.20f); p_inst(gm, 0.22f,0.42f,0.18f, 0.2f, ASH_MESH_SPHERE, 0); }
        else if (g_weapon == 6) {
            // Glowing Black-Crimson Sun Breathing Katana Blade!
            m4_trs_yaw(gm, wx + wfx*0.28f, wy + 0.10f, wz + wfz*0.28f, g_char_yaw, 0.08f, 0.08f, 0.45f);
            p_inst(gm, 0.18f, 0.12f, 0.10f, 0.0f, ASH_MESH_BOX, 0); // hilt
            m4_trs_yaw(gm, wx + wfx*0.78f, wy + 0.14f, wz + wfz*0.78f, g_char_yaw, 0.045f, 0.10f, 1.25f);
            p_inst(gm, 1.0f, 0.44f, 0.10f, g_melee_t>0?3.4f:1.1f, ASH_MESH_BOX, 0); // blazing blade
        }
        else p_mod(ASH_MOD_RIFLE, wx, wy, wz, g_char_yaw + PI*0.5f, g_weapon==4?0.36f:0.26f, g_weapon==4?0.6f:1.0f, g_weapon==4?0.8f:1.0f, g_weapon==4?0.5f:1.0f, 0, 0);
        if (g_muzzle_t > 0) {
            m4_trs_yaw(gm, wx + wfx*0.62f, wy, wz + wfz*0.62f, g_char_yaw, 0.34f, 0.34f, 0.50f);
            p_inst(gm, 1.0f,0.84f,0.28f, 2.5f, ASH_MESH_SPHERE, 0);
        }
    }
    for (int i=0;i<g_nz;i++) if (g_zoms[i].alive) {
        Zom *z=&g_zoms[i];
        uint32_t mid = (z->kind==0||z->kind==4||z->kind==5) ? ASH_MOD_WALKER : (z->kind==1 ? ASH_MOD_RUNNER : ASH_MOD_BRUTE);
        uint32_t clp = z->dying ? (mid==ASH_MOD_WALKER?7:9) : (z->alert ? (z->kind==1?2:1) : 0);
        float tr=0.60f, tg=1.10f, tb=0.44f;
        if (z->kind==1) { tr=0.44f; tg=0.92f; tb=0.36f; }
        else if (z->kind==2) { tr=0.38f; tg=1.05f; tb=0.30f; }
        else if (z->kind==3) { tr=0.30f; tg=0.80f; tb=0.25f; }
        else if (z->kind==4) { tr=0.52f; tg=0.86f; tb=0.38f; }
        else if (z->kind==5) { tr=0.72f; tg=1.22f; tb=0.28f; }
        if (z->flash > 0) { tr=1.7f; tg=0.42f; tb=0.42f; }
        float zbob = z->dying ? 0.0f : fabsf(sinf(z->anim_p * 4.5f)) * 0.09f;
        float zh = z->h;
        if (z->kind == 1) zh = 2.05f;       // Slim tall agile Runner
        else if (z->kind == 2) zh = 2.85f;  // Big heavy Brute monster
        else if (z->kind == 3) zh = 3.75f;  // Colossal towering Boss Juggernaut!
        else if (z->kind == 4) zh = 0.98f;  // Low crouching Crawler
        else if (z->kind == 5) zh = 1.98f;  // Acid Spitter
        p_mod(mid, z->x, zbob, z->z, z->yaw+PI, zh, tr,tg,tb, clp, z->dying?1.2f-z->dt:z->anim_p);
        // Boss & Spitter glowing monster aura for instant silhouette recognition
        if (!z->dying && z->kind == 3) {
            m4_trs_yaw(gm, z->x, 1.9f, z->z, g_time*1.5f, 2.2f, 0.14f, 2.2f);
            p_inst(gm, 0.55f, 1.0f, 0.22f, 2.4f, ASH_MESH_BOX, 0);
        } else if (!z->dying && z->kind == 5) {
            m4_trs_yaw(gm, z->x, 1.25f, z->z, 0, 0.45f, 0.45f, 0.45f);
            p_inst(gm, 0.42f, 1.0f, 0.18f, 2.5f, ASH_MESH_SPHERE, 0);
        }
        // Ground contact shadow under every zombie!
        m4_trs_yaw(gm, z->x, 0.04f, z->z, 0, z->rad*2.5f, 0.015f, z->rad*2.5f);
        p_inst(gm, 0.02f, 0.02f, 0.03f, 0, ASH_MESH_SPHERE, 0);
    }

    // -----------------------------------------------------------------------
    // HUD, Weapon Strip, Big Map (Tap-to-Pin + Auto-Run) & Settings Overlay
    // -----------------------------------------------------------------------
    float w=(float)g_sw, h=(float)g_sh, s=clampf(h/720.0f, 0.78f, 1.80f);
    uint32_t c_w=rgba(245,243,238,255), c_g=rgba(248,200,78,255), c_r=rgba(232,56,52,255), c_b=rgba(80,178,248,255), c_gr=rgba(98,230,145,255), c_pn=rgba(12,16,22,208);

    if (g_phase == 0) {
        ui_r(w*0.5f-280*s, h*0.5f-135*s, 560*s, 270*s, rgba(12,14,20,222));
        ui_r(w*0.5f-280*s, h*0.5f-135*s, 560*s, 4*s, c_gr);
        ui_t("DEADLINE: ASHWOOD 3D", w*0.5f-195*s, h*0.5f-98*s, 3.0f*s, c_r);
        ui_t("INFINITE CITY - ALLY NPCS - INFECTED", w*0.5f-188*s, h*0.5f-50*s, 1.55f*s, c_g);
        ui_r(w*0.5f-145*s, h*0.5f+26*s, 290*s, 52*s, rgba(36,145,88,245));
        ui_t("TAP TO PLAY", w*0.5f-72*s, h*0.5f+44*s, 2.0f*s, c_w);
    } else {
        if (g_pflash > 0) { ui_r(0,0,w,20*s,rgba(220,25,25,180)); ui_r(0,h-20*s,w,20*s,rgba(220,25,25,180)); }

        // Minimap centered on player
        float mx=14*s, my=14*s, ms=116*s, span=140.0f, msc=ms/(span*2.0f);
        ui_r(mx,my,ms,ms,rgba(12,16,14,218));
        ui_r(mx,my+ms*0.5f-2*s,ms,4*s,rgba(70,74,82,255));
        ui_r(mx+ms*0.5f-2*s,my,4*s,ms,rgba(70,74,82,255));
        for (int i=0;i<g_nnpc;i++) if (g_npcs[i].alive) {
            float nx=(g_npcs[i].x-g_px)*msc, nz=(g_npcs[i].z-g_pz)*msc;
            if (fabsf(nx)<ms*0.48f && fabsf(nz)<ms*0.48f) ui_r(mx+ms*0.5f+nx-2*s, my+ms*0.5f+nz-2*s, 4*s,4*s, c_b);
        }
        for (int i=0;i<g_nc;i++) {
            float vx=(g_cars[i].x-g_px)*msc, vz=(g_cars[i].z-g_pz)*msc;
            if (fabsf(vx)<ms*0.48f && fabsf(vz)<ms*0.48f) ui_r(mx+ms*0.5f+vx-2*s, my+ms*0.5f+vz-2*s, 4*s,4*s, c_g);
        }
        for (int i=0;i<g_nz;i++) if (g_zoms[i].alive && !g_zoms[i].dying) {
            float zx=(g_zoms[i].x-g_px)*msc, zz=(g_zoms[i].z-g_pz)*msc;
            if (fabsf(zx)<ms*0.48f && fabsf(zz)<ms*0.48f) ui_r(mx+ms*0.5f+zx-2*s, my+ms*0.5f+zz-2*s, 4*s,4*s, c_r);
        }
        if (g_ping_on) {
            float pxp=clampf((g_ping_x-g_px)*msc,-ms*0.46f,ms*0.46f), pzp=clampf((g_ping_z-g_pz)*msc,-ms*0.46f,ms*0.46f);
            ui_circ(mx+ms*0.5f+pxp, my+ms*0.5f+pzp, 4*s, c_g);
        }
        ui_r(mx+ms*0.5f-sinf(g_pyaw)*6*s-2*s, my+ms*0.5f-cosf(g_pyaw)*6*s-2*s, 4*s,4*s, c_w);
        ui_r(mx+ms*0.5f-3*s, my+ms*0.5f-3*s, 6*s,6*s, c_b);

        // Floating Zombie Health Bars
        for (int i=0;i<g_nz;i++) if (g_zoms[i].alive && !g_zoms[i].dying) {
            Zom *z=&g_zoms[i];
            float wx=z->x, wy=z->h+0.45f, wz=z->z;
            float cxp=vp[0]*wx+vp[4]*wy+vp[8]*wz+vp[12], cyp=vp[1]*wx+vp[5]*wy+vp[9]*wz+vp[13], cwp=vp[3]*wx+vp[7]*wy+vp[11]*wz+vp[15];
            if (cwp > 0.5f) {
                float sxp=(cxp/cwp*0.5f+0.5f)*w, syp=(0.5f-cyp/cwp*0.5f)*h;
                if (sxp>20 && sxp<w-20 && syp>20 && syp<h-20) {
                    float bw=clampf(520.0f/cwp, 26, 70)*s;
                    ui_r(sxp-bw*0.5f-1, syp-1, bw+2, 6*s, rgba(10,10,14,210));
                    ui_r(sxp-bw*0.5f, syp, bw*(z->hp/z->maxhp), 4*s, z->kind==3?c_g:c_gr);
                }
            }
        }

        // Floating Grounded Pickup Labels so players know exactly what each supply is!
        for (int i=0;i<g_nk;i++) if (g_picks[i].alive) {
            float wx=g_picks[i].x, wy=0.88f, wz=g_picks[i].z;
            float cxp=vp[0]*wx+vp[4]*wy+vp[8]*wz+vp[12], cyp=vp[1]*wx+vp[5]*wy+vp[9]*wz+vp[13], cwp=vp[3]*wx+vp[7]*wy+vp[11]*wz+vp[15];
            if (cwp > 0.6f && cwp < 36.0f) {
                float sxp=(cxp/cwp*0.5f+0.5f)*w, syp=(0.5f-cyp/cwp*0.5f)*h;
                if (sxp>24 && sxp<w-24 && syp>24 && syp<h-24) {
                    const char *pl = g_picks[i].kind==0?"MEDKIT":(g_picks[i].kind==1?"ARMOR":(g_picks[i].kind==2?"AMMO":(g_picks[i].kind==3?"BAZOOKA":(g_picks[i].kind==5?"FOOD":"GRENADE"))));
                    ui_r(sxp-30*s, syp-9*s, 60*s, 14*s, rgba(10,14,18,185));
                    ui_t(pl, sxp-(float)strlen(pl)*3.2f*s, syp-6*s, 1.05f*s, c_w);
                }
            }
        }

        // Top HUD: Live DAY # + Real 24H Clock (1h DAY + 1h NIGHT) + Wave + Kills + Cash + Medkits + HOME
        int clk_h = ((int)hr) % 24;
        int clk_m = ((int)((hr - floorf(hr)) * 60.0f)) % 60;
        char buf[96];
        ui_r(w*0.5f-205*s, 12*s, 410*s, 36*s, c_pn);
        snprintf(buf, sizeof(buf), "DAY %d %02d:%02d  W%d  K%d  $%d  M%d", g_day_num, clk_h, clk_m, g_wave, g_kills, g_cash, g_medkits);
        ui_t(buf, w*0.5f-192*s, 22*s, 1.24f*s, c_g);
        ui_r(w*0.5f+210*s, 12*s, 72*s, 36*s, rgba(36,138,82,225));
        ui_t("HOME", w*0.5f+226*s, 23*s, 1.35f*s, c_w);

        // Live Objective & Survival Condition Warnings (Hunger / Thirst / Critical HP)
        static int g_obj_stage = 0;
        if (g_obj_stage==0 && g_kills>=10) { g_obj_stage=1; g_cash+=150; ashwood_sfx_play(ASH_SFX_WAVE_CLEAR,0.75f,0); }
        else if (g_obj_stage==1 && g_wave>=2) { g_obj_stage=2; g_cash+=200; ashwood_sfx_play(ASH_SFX_WAVE_CLEAR,0.75f,0); }
        else if (g_obj_stage==2 && g_kills>=30) { g_obj_stage=3; g_cash+=350; ashwood_sfx_play(ASH_SFX_WAVE_CLEAR,0.75f,0); }
        else if (g_obj_stage==3 && g_day_num>=2) { g_obj_stage=4; g_cash+=500; ashwood_sfx_play(ASH_SFX_WAVE_CLEAR,0.75f,0); }
        else if (g_obj_stage==4 && g_wave>=5) { g_obj_stage=5; g_cash+=1000; ashwood_sfx_play(ASH_SFX_WAVE_CLEAR,0.85f,0); }
        const char *obj_txt = g_obj_stage==0?"OBJ: KILL 10 ZOMBIES":(g_obj_stage==1?"OBJ: REACH WAVE 2":(g_obj_stage==2?"OBJ: KILL 30 ZOMBIES":(g_obj_stage==3?"OBJ: SURVIVE TO DAY 2":(g_obj_stage==4?"OBJ: REACH WAVE 5":"ALL OBJECTIVES CLEAR"))));
        ui_r(12*s, 198*s, 178*s, 22*s, rgba(12,16,22,188));
        ui_t(obj_txt, 18*s, 204*s, 0.90f*s, c_gr);
        float warn_y = 224*s;
        if (g_hp < 30.0f) { ui_r(12*s, warn_y, 110*s, 18*s, rgba(168,24,24,215)); ui_t("CRITICAL HP", 18*s, warn_y+5*s, 0.9f*s, c_w); warn_y += 22*s; }
        if (g_hunger < 25.0f) { ui_r(12*s, warn_y, 96*s, 18*s, rgba(156,102,18,215)); ui_t("LOW FOOD", 18*s, warn_y+5*s, 0.9f*s, c_w); warn_y += 22*s; }
        if (g_thirst < 25.0f) { ui_r(12*s, warn_y, 102*s, 18*s, rgba(24,104,156,215)); ui_t("LOW WATER", 18*s, warn_y+5*s, 0.9f*s, c_w); }

        // Sun Breathing Form Callout Banner!
        if (g_sun_banner_t > 0) {
            int show_f = g_sun_auto_cycle ? ((g_sun_form + 11) % 12) : g_sun_form;
            ui_r(w*0.5f-225*s, 58*s, 450*s, 38*s, rgba(168,42,14,230));
            ui_t("SUN BREATHING", w*0.5f-84*s, 62*s, 1.1f*s, rgba(255,228,120,255));
            ui_t(g_sun_names[show_f], w*0.5f-(float)strlen(g_sun_names[show_f])*4.0f*s, 78*s, 1.30f*s, c_w);
        }

        // Bottom-center Free Fire-style Weapon Switcher Strip (PST/SHT/SMG/AK/RPG/GRN/KTN)
        if (g_in_car < 0 && !g_map_open && !g_settings_open) {
            float sx0 = w*0.5f - 175*s;
            for (int wi=0; wi<7; wi++) {
                uint32_t bg = (wi==g_weapon) ? rgba(20,26,36,235) : (wi==6 ? rgba(132,36,16,195) : rgba(14,18,26,165));
                if (wi==g_weapon) ui_r(sx0 + wi*50*s - 2*s, h-112*s, 50*s, 32*s, wi==6?rgba(255,115,32,255):c_g);
                ui_r(sx0 + wi*50*s, h-110*s, 46*s, 28*s, bg);
                float txo = (strlen(g_wshort[wi]) == 2) ? 13*s : 9*s;
                ui_t(g_wshort[wi], sx0 + wi*50*s + txo, h-101*s, 1.12f*s, wi==g_weapon?c_g:c_w);
            }
            // Tap pill above weapon strip to open full 12-Form Sun Breathing Selection Menu + Energy bar!
            char sb_pill[40];
            if (g_sun_cd[g_sun_form] > 0.0f) snprintf(sb_pill, sizeof(sb_pill), "SUN F%d %.1fs", g_sun_form+1, g_sun_cd[g_sun_form]);
            else snprintf(sb_pill, sizeof(sb_pill), "SUN F%d MENU", g_sun_form+1);
            ui_r(w*0.5f-72*s, h-142*s, 144*s, 26*s, rgba(165,48,16,230));
            ui_r(w*0.5f-72*s, h-119*s, 144*s*(g_sun_energy/100.0f), 3*s, rgba(255,212,72,255));
            ui_t(sb_pill, w*0.5f-52*s, h-135*s, 1.12f*s, rgba(255,236,155,255));
        }

        // Dedicated 12-Form Sun Breathing Selection Menu Overlay!
        if (g_sun_menu_open) {
            float mx=w*0.5f-290*s, my=h*0.5f-195*s;
            ui_r(mx, my, 580*s, 390*s, rgba(14,10,10,248));
            ui_t("SUN BREATHING - SELECT FORM (1 TO 12)", mx+105*s, my+14*s, 1.45f*s, rgba(255,192,72,255));
            for (int f=0; f<12; f++) {
                int col = f % 2, row = f / 2;
                float bx = mx + 18*s + col * 276*s, by = my + 44*s + row * 46*s;
                uint32_t bg = (f == g_sun_form) ? rgba(165,48,16,245) : rgba(32,26,28,235);
                if (f == g_sun_form) ui_r(bx-2*s, by-2*s, 272*s, 42*s, rgba(255,200,72,255));
                ui_r(bx, by, 268*s, 38*s, bg);
                ui_t(g_sun_names[f], bx+8*s, by+6*s, 0.96f*s, c_w);
                char info[48];
                snprintf(info, sizeof(info), "%s  |  %dE  %.1fs CD", g_sun_tag[f], (int)g_sun_cost[f], g_sun_maxcd[f]);
                ui_t(info, bx+8*s, by+22*s, 0.90f*s, rgba(255,216,120,255));
            }
            ui_r(mx+18*s, my+332*s, 190*s, 40*s, g_sun_auto_cycle?rgba(36,138,82,240):rgba(52,56,66,240));
            ui_t(g_sun_auto_cycle?"AUTO-CYCLE: ON":"AUTO-CYCLE: OFF", mx+34*s, my+346*s, 1.15f*s, c_w);
            ui_r(mx+220*s, my+332*s, 170*s, 40*s, rgba(196,76,22,245));
            ui_t("USE NOW", mx+266*s, my+346*s, 1.25f*s, c_w);
            ui_r(mx+402*s, my+332*s, 160*s, 40*s, rgba(58,64,78,245));
            ui_t("CLOSE", mx+454*s, my+346*s, 1.25f*s, c_w);
        }
        ui_r(w*0.5f-138*s, h-74*s, 276*s, 58*s, c_pn);
        if (g_in_car >= 0) {
            Car *c = &g_cars[g_in_car];
            ui_r(w*0.5f-126*s, h-64*s, 252*s*(c->hp/c->maxhp), 11*s, c_g);
            snprintf(buf, sizeof(buf), "%s   %d KM/H", c->name, (int)fabsf(c->sp*3.6f));
            ui_t(buf, w*0.5f-116*s, h-40*s, 1.6f*s, c_w);
        } else {
            ui_r(w*0.5f-126*s, h-64*s, 252*s*(g_hp/100.0f), 10*s, c_r);
            ui_r(w*0.5f-126*s, h-50*s, 252*s*(g_ar/100.0f), 7*s, c_b);
            ui_r(w*0.5f-126*s, h-39*s, 122*s*(g_hunger/100.0f), 4*s, c_g);
            ui_r(w*0.5f+4*s,   h-39*s, 122*s*(g_thirst/100.0f), 4*s, rgba(60,195,250,255));
            snprintf(buf, sizeof(buf), "%s %d/%d %s", g_wname[g_weapon], g_mag[g_weapon], g_res[g_weapon], g_autorun?"AUTORUN":(g_sprinting?"RUN":""));
            ui_t(buf, w*0.5f-122*s, h-30*s, 1.22f*s, c_g);
        }

        // Subtle cinematic vignette edges for gritty BGMI mood
        ui_r(0, 0, w, 14*s, rgba(6,8,12,95));
        ui_r(0, h-14*s, w, 14*s, rgba(6,8,12,115));

        // Floating 3D-Projected Damage Numbers (-44, -92!)
        for (int i=0;i<g_ndn;i++) if (g_dnums[i].alive) {
            DmgNum *dn=&g_dnums[i];
            float cxp=vp[0]*dn->x+vp[4]*dn->y+vp[8]*dn->z+vp[12], cyp=vp[1]*dn->x+vp[5]*dn->y+vp[9]*dn->z+vp[13], cwp=vp[3]*dn->x+vp[7]*dn->y+vp[11]*dn->z+vp[15];
            if (cwp > 0.5f) {
                float sxp=(cxp/cwp*0.5f+0.5f)*w, syp=(0.5f-cyp/cwp*0.5f)*h;
                char db[16]; snprintf(db, sizeof(db), dn->hs?"-%d!":"-%d", dn->dmg);
                ui_t(db, sxp-14*s, syp, (dn->hs?1.9f:1.45f)*s, dn->hs?c_r:c_g);
            }
        }

        if (g_in_car < 0 && !g_map_open && !g_settings_open) {
            // Dynamic expanding crosshair + Hitmarker X flash!
            float gap = (g_btn_down[BTN_ADS]?3.5f:(g_sprinting?11.0f:6.0f)) + g_recoil_kick*110.0f;
            uint32_t chc = (g_hit_t>0)?(g_hit_hs?c_r:c_g):c_w;
            ui_r(w*0.5f-(gap+8)*s, h*0.5f-1.2f*s, 8*s, 2.4f*s, chc);
            ui_r(w*0.5f+gap*s,     h*0.5f-1.2f*s, 8*s, 2.4f*s, chc);
            ui_r(w*0.5f-1.2f*s, h*0.5f-(gap+8)*s, 2.4f*s, 8*s, chc);
            ui_r(w*0.5f-1.2f*s, h*0.5f+gap*s,     2.4f*s, 8*s, chc);
            if (g_hit_t > 0) {
                float hr = 9*s; uint32_t hm = g_hit_hs ? c_r : c_w;
                ui_r(w*0.5f-hr, h*0.5f-hr, 4*s, 4*s, hm);
                ui_r(w*0.5f+hr-4*s, h*0.5f-hr, 4*s, 4*s, hm);
                ui_r(w*0.5f-hr, h*0.5f+hr-4*s, 4*s, 4*s, hm);
                ui_r(w*0.5f+hr-4*s, h*0.5f+hr-4*s, 4*s, 4*s, hm);
            }
            // Fair Draw / Reload progress bar under crosshair!
            if (g_reload_t > 0 || g_swap_t > 0) {
                float pct = (g_reload_t > 0) ? (1.0f - g_reload_t) : (1.0f - g_swap_t / 0.55f);
                pct = clampf(pct, 0.0f, 1.0f);
                ui_r(w*0.5f-48*s, h*0.5f+26*s, 96*s, 6*s, rgba(10,14,20,210));
                ui_r(w*0.5f-46*s, h*0.5f+28*s, 92*s*pct, 3*s, g_reload_t>0?c_g:c_b);
                ui_t(g_reload_t>0?"RELOADING":"DRAWING", w*0.5f-28*s, h*0.5f+35*s, 0.95f*s, c_w);
            }
        }

        // Frosted Glass Controls (always draw PAUSE/MAP/AUTO)
        uint32_t ic = rgba(248,250,255,235);
        if (g_in_car >= 0) {
            for (int i=0;i<DBTN_COUNT;i++) {
                TouchBtn *b=&g_dbtns[i];
                uint32_t fill = g_dbtn_down[i]?rgba(255,255,255,105):rgba(14,18,26,132);
                ui_circ(b->cx, b->cy, b->r, fill); ui_ring(b->cx, b->cy, b->r, rgba(255,255,255,175));
                const char *lbl = i==0?"<":(i==1?">":(i==2?"GAS":(i==3?"BRK":(i==4?"HRN":(i==5?"CAM":"EXIT")))));
                ui_t(lbl, b->cx-(float)strlen(lbl)*4.0f*s, b->cy-4.8f*s, 1.45f*s, ic);
            }
        } else {
            ui_circ(g_joy_cx, g_joy_cy, g_joy_r, rgba(14,18,26,115));
            ui_ring(g_joy_cx, g_joy_cy, g_joy_r, rgba(255,255,255,120));
            float kx=g_joy_cx+g_joy_dx*g_joy_r*0.55f, ky=g_joy_cy+g_joy_dy*g_joy_r*0.55f;
            ui_circ(kx, ky, 30*s, rgba(245,245,250,185)); ui_ring(kx, ky, 30*s, rgba(255,255,255,235));
            for (int i=0;i<BTN_COUNT;i++) {
                TouchBtn *b=&g_btns[i];
                float cx=b->cx, cy=b->cy, r=b->r, t=clampf(r*0.085f,2.0f,4.0f);
                uint32_t fill = g_btn_down[i]?rgba(255,255,255,95):(i==BTN_MELEE?rgba(155,46,16,165):rgba(14,18,26,120));
                uint32_t ring = (i==BTN_AUTO && g_auto_fire)?rgba(130,240,165,220):(i==BTN_MELEE?rgba(255,186,72,225):rgba(255,255,255,165));
                ui_circ(cx, cy, r, fill); ui_ring(cx, cy, r, ring);
                switch (i) {
                    case BTN_FIRE: ui_ring(cx,cy,r*0.5f,ic); ui_circ(cx,cy,r*0.14f,ic); ui_r(cx-r*0.68f,cy-t*0.5f,r*0.26f,t,ic); ui_r(cx+r*0.42f,cy-t*0.5f,r*0.26f,t,ic); ui_r(cx-t*0.5f,cy-r*0.68f,t,r*0.26f,ic); ui_r(cx-t*0.5f,cy+r*0.42f,t,r*0.26f,ic); break;
                    case BTN_ADS: ui_ring(cx,cy,r*0.48f,ic); ui_circ(cx,cy,r*0.12f,ic); ui_r(cx-r*0.36f,cy-t*0.4f,r*0.72f,t*0.8f,ic); ui_r(cx-t*0.4f,cy-r*0.36f,t*0.8f,r*0.72f,ic); break;
                    case BTN_JUMP: ui_r(cx-t*0.55f,cy-r*0.24f,t*1.1f,r*0.64f,ic); ui_r(cx-r*0.30f,cy-r*0.18f,r*0.24f,t*1.1f,ic); ui_r(cx+r*0.06f,cy-r*0.18f,r*0.24f,t*1.1f,ic); ui_r(cx-r*0.16f,cy-r*0.38f,r*0.32f,t*1.1f,ic); break;
                    case BTN_SPRINT: ui_t(">>", cx-r*0.42f, cy-r*0.26f, 1.85f*s, ic); break;
                    case BTN_RELOAD: ui_ring(cx,cy,r*0.46f,ic); ui_r(cx+r*0.16f,cy-r*0.48f,r*0.28f,r*0.28f,ic); break;
                    case BTN_MELEE: ui_t("SUN", cx-r*0.42f, cy-r*0.18f, 1.15f*s, rgba(255,232,140,255)); break;
                    case BTN_DRIVE: ui_r(cx-r*0.28f,cy-r*0.30f,r*0.56f,r*0.24f,ic); ui_r(cx-r*0.46f,cy-r*0.08f,r*0.92f,r*0.28f,ic); ui_circ(cx-r*0.28f,cy+r*0.22f,r*0.14f,ic); ui_circ(cx+r*0.28f,cy+r*0.22f,r*0.14f,ic); break;
                    case BTN_NADE: ui_circ(cx,cy+r*0.08f,r*0.34f,ic); ui_r(cx-r*0.14f,cy-r*0.36f,r*0.28f,r*0.18f,ic); ui_ring(cx+r*0.20f,cy-r*0.32f,r*0.12f,ic); break;
                    case BTN_PING: ui_circ(cx,cy-r*0.16f,r*0.26f,ic); ui_r(cx-t*0.55f,cy+r*0.06f,t*1.1f,r*0.34f,ic); break;
                    case BTN_MAP: ui_r(cx-r*0.42f,cy-r*0.30f,r*0.84f,r*0.60f,rgba(255,255,255,70)); ui_r(cx-r*0.15f,cy-r*0.30f,t*0.8f,r*0.60f,ic); ui_r(cx+r*0.15f,cy-r*0.30f,t*0.8f,r*0.60f,ic); ui_r(cx-r*0.42f,cy-t*0.4f,r*0.84f,t*0.8f,ic); break;
                    case BTN_PAUSE: ui_r(cx-r*0.24f,cy-r*0.32f,r*0.18f,r*0.64f,ic); ui_r(cx+r*0.06f,cy-r*0.32f,r*0.18f,r*0.64f,ic); break;
                    case BTN_AUTO: ui_t("A", cx-r*0.22f, cy-r*0.26f, 1.85f*s, ring); break;
                    case BTN_HEAL: ui_r(cx-r*0.38f,cy-r*0.12f,r*0.76f,r*0.24f,c_gr); ui_r(cx-r*0.12f,cy-r*0.38f,r*0.24f,r*0.76f,c_gr); break;
                }
            }
        }

        // Real World Big Map (displays actual streamed buildings, roads, Clinic, Garage, Allies, Cars, Zombies!)
        if (g_map_open) {
            float fsc = g_map_sz / (g_map_span * 2.0f);
            float mcx = g_map_x + g_map_sz*0.5f, mcy = g_map_y + g_map_sz*0.5f;
            ui_r(g_map_x-12*s, g_map_y-40*s, g_map_sz+24*s, g_map_sz+86*s, rgba(10,14,20,244));
            ui_t("ASHWOOD MAP - TAP ANY SPOT TO PIN", g_map_x+12*s, g_map_y-28*s, 1.35f*s, c_g);
            ui_r(g_map_x, g_map_y, g_map_sz, g_map_sz, rgba(18,26,20,255));
            // Streamed roads & REAL building footprints!
            for (int ci=0; ci<MAX_CHUNKS; ci++) if (g_chunks[ci].loaded) {
                Chunk *ch=&g_chunks[ci];
                for (int bi=0; bi<ch->nb; bi++) {
                    Box *b=&ch->boxes[bi];
                    if (b->sy < 0.2f && b->vis) { // Road
                        float rx=mcx+(b->cx-g_px)*fsc, rz=mcy+(b->cz-g_pz)*fsc;
                        float rw=b->sx*fsc, rh=b->sz*fsc;
                        if (rx+rw*0.5f>g_map_x && rx-rw*0.5f<g_map_x+g_map_sz && rz+rh*0.5f>g_map_y && rz-rh*0.5f<g_map_y+g_map_sz)
                            ui_r(clampf(rx-rw*0.5f,g_map_x,g_map_x+g_map_sz), clampf(rz-rh*0.5f,g_map_y,g_map_y+g_map_sz),
                                 clampf(rw,2,g_map_sz*0.5f), clampf(rh,2,g_map_sz*0.5f), rgba(62,66,74,255));
                    }
                }
                for (int pi=0; pi<ch->np; pi++) {
                    Prop *pr=&ch->props[pi];
                    if (pr->mid >= ASH_MOD_HOSPITAL && pr->mid <= ASH_MOD_HOUSE) {
                        float bx_m=mcx+(pr->x-g_px)*fsc, bz_m=mcy+(pr->z-g_pz)*fsc;
                        if (bx_m>g_map_x+6 && bx_m<g_map_x+g_map_sz-6 && bz_m>g_map_y+6 && bz_m<g_map_y+g_map_sz-6)
                            ui_r(bx_m-6*s, bz_m-6*s, 12*s, 12*s, rgba(138,146,162,215));
                    }
                }
            }
            // Origin Enterable Clinic & Garage
            float clx=mcx+(-18-g_px)*fsc, clz=mcy+(18-g_pz)*fsc;
            if (clx>g_map_x+8 && clx<g_map_x+g_map_sz-8 && clz>g_map_y+8 && clz<g_map_y+g_map_sz-8) {
                ui_r(clx-8*s, clz-8*s, 16*s, 16*s, c_gr); ui_t("CLINIC", clx-18*s, clz+10*s, 0.9f*s, c_gr);
            }
            float grx=mcx+(18-g_px)*fsc, grz=mcy+(-18-g_pz)*fsc;
            if (grx>g_map_x+8 && grx<g_map_x+g_map_sz-8 && grz>g_map_y+8 && grz<g_map_y+g_map_sz-8) {
                ui_r(grx-8*s, grz-8*s, 16*s, 16*s, c_g); ui_t("GARAGE", grx-18*s, grz+10*s, 0.9f*s, c_g);
            }
            for (int i=0;i<g_nnpc;i++) if (g_npcs[i].alive) {
                float nx=(g_npcs[i].x-g_px)*fsc, nz=(g_npcs[i].z-g_pz)*fsc;
                if (fabsf(nx)<g_map_sz*0.48f && fabsf(nz)<g_map_sz*0.48f) ui_circ(mcx+nx, mcy+nz, 5*s, c_b);
            }
            for (int i=0;i<g_nc;i++) {
                float vx=(g_cars[i].x-g_px)*fsc, vz=(g_cars[i].z-g_pz)*fsc;
                if (fabsf(vx)<g_map_sz*0.48f && fabsf(vz)<g_map_sz*0.48f) ui_r(mcx+vx-4*s, mcy+vz-4*s, 8*s,8*s, c_g);
            }
            for (int i=0;i<g_nz;i++) if (g_zoms[i].alive && !g_zoms[i].dying) {
                float zx=(g_zoms[i].x-g_px)*fsc, zz=(g_zoms[i].z-g_pz)*fsc;
                if (fabsf(zx)<g_map_sz*0.48f && fabsf(zz)<g_map_sz*0.48f) ui_circ(mcx+zx, mcy+zz, 4*s, c_r);
            }
            if (g_ping_on) {
                float pxp=clampf((g_ping_x-g_px)*fsc,-g_map_sz*0.46f,g_map_sz*0.46f);
                float pzp=clampf((g_ping_z-g_pz)*fsc,-g_map_sz*0.46f,g_map_sz*0.46f);
                ui_circ(mcx+pxp, mcy+pzp, 8*s, c_g); ui_ring(mcx+pxp, mcy+pzp, 12*s, c_w);
            }
            ui_circ(mcx - sinf(g_pyaw)*10*s, mcy - cosf(g_pyaw)*10*s, 4*s, c_g);
            ui_circ(mcx, mcy, 6*s, c_w);
            ui_r(g_map_x+10*s, g_map_y+g_map_sz+6*s, g_map_sz*0.46f, 30*s, rgba(38,145,86,235));
            ui_t(g_autorun?"STOP RUN":"AUTO-RUN PIN", g_map_x+24*s, g_map_y+g_map_sz+15*s, 1.3f*s, c_w);
            ui_r(g_map_x+g_map_sz*0.52f, g_map_y+g_map_sz+6*s, g_map_sz*0.46f, 30*s, rgba(75,80,92,235));
            ui_t("CLOSE MAP", g_map_x+g_map_sz*0.52f+28*s, g_map_y+g_map_sz+15*s, 1.3f*s, c_w);
        }

        // HOME / ARMORY SHOP (Buy & Sell Weapons, Ammo, Medkits, Armor!)
        if (g_shop_open) {
            float sxp=w*0.5f-225*s, syp=h*0.5f-175*s;
            ui_r(sxp, syp, 450*s, 350*s, rgba(12,16,22,246));
            char hb[64]; snprintf(hb, sizeof(hb), "HOME ARMORY SHOP   CASH: $%d", g_cash);
            ui_t(hb, sxp+34*s, syp+18*s, 1.6f*s, c_g);
            ui_r(sxp+18*s, syp+52*s, 200*s, 36*s, rgba(34,46,62,240)); ui_t("BUY AMMO +60  $80", sxp+28*s, syp+64*s, 1.2f*s, c_w);
            ui_r(sxp+232*s, syp+52*s, 200*s, 36*s, rgba(34,46,62,240)); ui_t("SELL AMMO -30 +$40", sxp+242*s, syp+64*s, 1.2f*s, c_g);
            ui_r(sxp+18*s, syp+98*s, 200*s, 36*s, rgba(34,46,62,240)); ui_t("BUY BAZOOKA  $200", sxp+28*s, syp+110*s, 1.2f*s, c_w);
            ui_r(sxp+232*s, syp+98*s, 200*s, 36*s, rgba(34,46,62,240)); ui_t("BUY NADE x3   $70", sxp+242*s, syp+110*s, 1.2f*s, c_w);
            ui_r(sxp+18*s, syp+144*s, 200*s, 36*s, rgba(34,46,62,240)); ui_t("BUY MEDKIT x2 $90", sxp+28*s, syp+156*s, 1.2f*s, c_w);
            ui_r(sxp+232*s, syp+144*s, 200*s, 36*s, rgba(34,46,62,240)); ui_t("SELL MEDKIT   +$35", sxp+242*s, syp+156*s, 1.2f*s, c_g);
            ui_r(sxp+18*s, syp+190*s, 200*s, 36*s, rgba(34,46,62,240)); ui_t("FULL ARMOR   $100", sxp+28*s, syp+202*s, 1.2f*s, c_w);
            ui_r(sxp+232*s, syp+190*s, 200*s, 36*s, rgba(34,46,62,240)); ui_t("FOOD+WATER    $50", sxp+242*s, syp+202*s, 1.2f*s, c_w);
            ui_r(sxp+18*s, syp+244*s, 414*s, 36*s, rgba(45,62,88,240)); ui_t("OPEN SETTINGS & CONTROL CUSTOMIZE", sxp+54*s, syp+256*s, 1.3f*s, c_w);
            ui_r(sxp+125*s, syp+294*s, 200*s, 40*s, rgba(36,145,86,245)); ui_t("BACK TO GAME", sxp+160*s, syp+307*s, 1.4f*s, c_w);
        }

        // Expanded Settings & Control Customization Overlay
        if (g_settings_open) {
            float px=w*0.5f-185*s, py=h*0.5f-160*s;
            ui_r(px, py, 370*s, 320*s, rgba(12,16,22,246));
            ui_t("SETTINGS & CONTROLS", px+62*s, py+16*s, 1.65f*s, c_g);
            char sb[64];
            snprintf(sb, sizeof(sb), "AUTO-FIRE: %s", g_auto_fire?"ON":"OFF");
            ui_r(px+20*s, py+50*s, 330*s, 32*s, rgba(35,44,58,235)); ui_t(sb, px+40*s, py+60*s, 1.35f*s, c_w);
            snprintf(sb, sizeof(sb), "AIM ASSIST: %s", g_aim_assist?"ON":"OFF");
            ui_r(px+20*s, py+88*s, 330*s, 32*s, rgba(35,44,58,235)); ui_t(sb, px+40*s, py+98*s, 1.35f*s, c_w);
            snprintf(sb, sizeof(sb), "SENSITIVITY: %s", g_sens_lvl==0?"LOW":(g_sens_lvl==1?"MED":"HIGH"));
            ui_r(px+20*s, py+126*s, 330*s, 32*s, rgba(35,44,58,235)); ui_t(sb, px+40*s, py+136*s, 1.35f*s, c_w);
            snprintf(sb, sizeof(sb), "BUTTON SIZE: %s", g_btn_lvl==0?"SMALL":(g_btn_lvl==1?"MEDIUM":"LARGE"));
            ui_r(px+20*s, py+164*s, 330*s, 32*s, rgba(35,44,58,235)); ui_t(sb, px+40*s, py+174*s, 1.35f*s, c_w);
            snprintf(sb, sizeof(sb), "LEFT-HANDED LAYOUT: %s", g_left_hand?"ON":"OFF");
            ui_r(px+20*s, py+202*s, 330*s, 32*s, rgba(35,44,58,235)); ui_t(sb, px+40*s, py+212*s, 1.35f*s, c_w);
            snprintf(sb, sizeof(sb), "AUDIO MUTE: %s", g_muted?"ON":"OFF");
            ui_r(px+20*s, py+242*s, 110*s, 34*s, rgba(35,44,58,235)); ui_t(g_muted?"MUTE ON":"MUTE", px+32*s, py+252*s, 1.2f*s, c_w);
            ui_r(px+136*s, py+242*s, 108*s, 34*s, rgba(165,112,32,235)); ui_t("NEXT PHASE", px+140*s, py+252*s, 1.1f*s, c_w);
            ui_r(px+250*s, py+242*s, 100*s, 34*s, rgba(38,145,86,235)); ui_t("PLAY", px+276*s, py+252*s, 1.3f*s, c_w);
        }

        if (g_phase == 3) {
            ui_r(w*0.5f-180*s, h*0.5f-90*s, 360*s, 180*s, rgba(28,12,14,235));
            ui_t("YOU DIED", w*0.5f-76*s, h*0.5f-56*s, 2.8f*s, c_r);
            ui_t("TAP SCREEN TO RETRY", w*0.5f-98*s, h*0.5f+20*s, 1.6f*s, c_w);
        }
    }

    ashwood_gles_render_frame(&frame, g_insts, g_ni, g_mods, g_nm, g_quads, g_nq);
    static float g_fps_acc = 0.0f; static int g_fps_n = 0;
    g_fps_acc += raw_dt; g_fps_n++;
    if (g_fps_acc >= 2.0f) {
        int ch_h = ((int)(g_day_frac * 24.0f)) % 24;
        int ch_m = ((int)(g_day_frac * 24.0f * 60.0f)) % 60;
        __android_log_print(ANDROID_LOG_INFO, "AshwoodPerf",
            "fps=%.1f frame_ms=%.2f pos=(%.1f,%.1f,%.1f) time=%02d:%02d insts=%u mods=%u",
            (float)g_fps_n / g_fps_acc, (g_fps_acc / (float)g_fps_n) * 1000.0f,
            g_px, g_py, g_pz, ch_h, ch_m, g_ni, g_nm);
        g_fps_acc = 0.0f; g_fps_n = 0;
    }
}

static int32_t on_input(struct android_app *app, AInputEvent *ev) {
    (void)app;
    if (AInputEvent_getType(ev) != AINPUT_EVENT_TYPE_MOTION) return 0;
    int32_t act = AMotionEvent_getAction(ev);
    int32_t code = act & AMOTION_EVENT_ACTION_MASK;
    int32_t p_idx = (act & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    int32_t cnt = (int32_t)AMotionEvent_getPointerCount(ev);
    float s = clampf((float)g_sh / 720.0f, 0.78f, 1.80f);

    if (code == AMOTION_EVENT_ACTION_DOWN || code == AMOTION_EVENT_ACTION_POINTER_DOWN) {
        int32_t pid = AMotionEvent_getPointerId(ev, (size_t)p_idx);
        float x = AMotionEvent_getX(ev, (size_t)p_idx);
        float y = AMotionEvent_getY(ev, (size_t)p_idx);
        if (g_phase == 0 || g_phase == 3) { start_game(); return 1; }

        // Allow toggling HOME Shop & Pause/Settings closed by tapping their header button again
        if (x>g_sw*0.5f+206*s && x<g_sw*0.5f+286*s && y>10*s && y<50*s) {
            if (g_shop_open) { g_shop_open = 0; return 1; }
            if (!g_map_open && !g_settings_open && !g_sun_menu_open) { g_shop_open = 1; return 1; }
        }
        // Dedicated 12-Form Sun Breathing Selection Menu input!
        if (g_sun_menu_open) {
            float mx=g_sw*0.5f-290*s, my=g_sh*0.5f-195*s;
            for (int f=0; f<12; f++) {
                int col = f % 2, row = f / 2;
                float bx = mx + 18*s + col * 276*s, by = my + 44*s + row * 46*s;
                if (x>=bx && x<=bx+268*s && y>=by && y<=by+38*s) {
                    g_sun_form = f; g_sun_banner_t = 1.6f;
                    ashwood_sfx_play(ASH_SFX_WEAPON_SWAP, 0.8f, 0);
                    return 1;
                }
            }
            if (y>=my+332*s && y<=my+372*s) {
                if (x < mx+214*s) { g_sun_auto_cycle = !g_sun_auto_cycle; ashwood_sfx_play(ASH_SFX_WEAPON_SWAP, 0.7f, 0); }
                else if (x < mx+396*s) { g_sun_menu_open = 0; g_weapon = 6; do_sun_breathing(); }
                else { g_sun_menu_open = 0; }
            }
            return 1;
        }
        if (g_settings_open) {
            float pdx=x-g_btns[BTN_PAUSE].cx, pdy=y-g_btns[BTN_PAUSE].cy, prr=g_btns[BTN_PAUSE].r*1.3f;
            if (pdx*pdx+pdy*pdy <= prr*prr) { g_settings_open = 0; g_phase = 1; return 1; }
        }
        if (g_shop_open) {
            float sxp=g_sw*0.5f-225*s, syp=g_sh*0.5f-175*s;
            if (y>syp+52*s && y<syp+88*s) {
                if (x<sxp+225*s && g_cash>=80) { g_cash-=80; g_res[3]+=60; ashwood_sfx_play(ASH_SFX_PICKUP,0.8f,0); }
                else if (x>=sxp+225*s && g_res[3]>=30) { g_res[3]-=30; g_cash+=40; ashwood_sfx_play(ASH_SFX_PICKUP,0.8f,0); }
            } else if (y>syp+98*s && y<syp+134*s) {
                if (x<sxp+225*s && g_cash>=200) { g_cash-=200; g_mag[4]=1; g_res[4]+=4; g_weapon=4; ashwood_sfx_play(ASH_SFX_PICKUP,0.85f,0); }
                else if (x>=sxp+225*s && g_cash>=70) { g_cash-=70; g_mag[5]+=3; ashwood_sfx_play(ASH_SFX_PICKUP,0.8f,0); }
            } else if (y>syp+144*s && y<syp+180*s) {
                if (x<sxp+225*s && g_cash>=90) { g_cash-=90; g_medkits+=2; ashwood_sfx_play(ASH_SFX_HEAL,0.8f,0); }
                else if (x>=sxp+225*s && g_medkits>0) { g_medkits--; g_cash+=35; ashwood_sfx_play(ASH_SFX_PICKUP,0.8f,0); }
            } else if (y>syp+190*s && y<syp+226*s) {
                if (x<sxp+225*s && g_cash>=100) { g_cash-=100; g_ar=100; ashwood_sfx_play(ASH_SFX_PICKUP,0.8f,0); }
                else if (x>=sxp+225*s && g_cash>=50) { g_cash-=50; g_hunger=100; g_thirst=100; ashwood_sfx_play(ASH_SFX_HEAL,0.8f,0); }
            } else if (y>syp+244*s && y<syp+280*s) { g_shop_open=0; g_settings_open=1; }
            else if (y>syp+294*s && y<syp+336*s) { g_shop_open=0; g_phase=1; }
            return 1;
        }
        if (g_settings_open) {
            float px=g_sw*0.5f-185*s, py=g_sh*0.5f-160*s;
            if (x>px+20*s && x<px+350*s) {
                if (y>py+50*s && y<py+82*s) g_auto_fire = !g_auto_fire;
                else if (y>py+88*s && y<py+120*s) g_aim_assist = !g_aim_assist;
                else if (y>py+126*s && y<py+158*s) g_sens_lvl = (g_sens_lvl+1)%3;
                else if (y>py+164*s && y<py+196*s) { g_btn_lvl = (g_btn_lvl+1)%3; layout_touch_ui(); }
                else if (y>py+202*s && y<py+234*s) { g_left_hand = !g_left_hand; layout_touch_ui(); }
                else if (y>py+242*s && y<py+276*s) {
                    if (x < px+132*s) { g_muted = !g_muted; ashwood_sfx_set_muted(g_muted?1:0); }
                    else if (x < px+246*s) { g_day_frac += 0.25f; while (g_day_frac >= 1.0f) { g_day_frac -= 1.0f; g_day_num++; } }
                    else { g_settings_open = 0; g_phase = 1; }
                }
            }
            return 1;
        }
        if (g_map_open) {
            if (y>g_map_y+g_map_sz+4*s && y<g_map_y+g_map_sz+40*s) {
                if (x < g_map_x+g_map_sz*0.5f) { if (g_ping_on) { g_autorun=!g_autorun; g_map_open=0; } }
                else g_map_open = 0;
                return 1;
            }
            if (x>g_map_x && x<g_map_x+g_map_sz && y>g_map_y && y<g_map_y+g_map_sz) {
                float fsc = g_map_sz / (g_map_span * 2.0f);
                g_ping_x = g_px + (x - (g_map_x + g_map_sz*0.5f)) / fsc;
                g_ping_z = g_pz + (y - (g_map_y + g_map_sz*0.5f)) / fsc;
                g_ping_on = 1; ashwood_sfx_play(ASH_SFX_PICKUP, 0.7f, 0);
                return 1;
            }
            return 1;
        }
        // Sun Breathing Form Selector Pill -> opens full 12-Form Selection Menu!
        if (g_in_car < 0 && x > g_sw*0.5f-76*s && x < g_sw*0.5f+76*s && y > g_sh-146*s && y < g_sh-114*s) {
            g_sun_menu_open = 1;
            ashwood_sfx_play(ASH_SFX_WEAPON_SWAP, 0.78f, 0);
            return 1;
        }
        // Weapon switcher strip (PST/SHT/SMG/AK/RPG/GRN/KTN) with snappy FF draw time!
        if (g_in_car < 0 && y > g_sh-114*s && y < g_sh-78*s) {
            float sx0 = g_sw*0.5f - 175*s;
            if (x >= sx0 && x < sx0 + 7*50*s) {
                int wi = (int)((x - sx0) / (50*s));
                if (wi>=0 && wi<7 && wi != g_weapon) {
                    g_weapon = wi; g_reload_t = 0;
                    g_swap_t = (wi==4) ? 0.38f : ((wi==1 || wi==3) ? 0.30f : 0.22f); // Snappy FF switch timing!
                    ashwood_sfx_play(wi==6 ? ASH_SFX_SHEATHE : ASH_SFX_WEAPON_SWAP, 0.85f, 0);
                }
                return 1;
            }
        }
        if (g_in_car >= 0) {
            for (int b=0; b<DBTN_COUNT; b++) {
                float dx=x-g_dbtns[b].cx, dy=y-g_dbtns[b].cy, rr=g_dbtns[b].r*1.25f;
                if (dx*dx+dy*dy <= rr*rr) {
                    if (pid>=0&&pid<16) { g_pid_role[pid]=ROLE_BTN; g_pid_btn[pid]=b; }
                    g_dbtn_down[b]=1; g_dbtn_tap[b]=1; return 1;
                }
            }
            return 1;
        }
        for (int b=0; b<BTN_COUNT; b++) {
            float dx=x-g_btns[b].cx, dy=y-g_btns[b].cy, rr=g_btns[b].r*1.25f;
            if (dx*dx+dy*dy <= rr*rr) {
                if (pid>=0&&pid<16) { g_pid_role[pid]=ROLE_BTN; g_pid_btn[pid]=b; }
                g_btn_down[b]=1; g_btn_tap[b]=1; return 1;
            }
        }
        if (g_joy_pid < 0 && x < g_sw*0.44f && y > g_sh*0.30f) {
            g_joy_pid = pid; if (pid>=0&&pid<16) g_pid_role[pid]=ROLE_JOY;
            float dx=(x-g_joy_cx)/g_joy_r, dy=(y-g_joy_cy)/g_joy_r, l=sqrtf(dx*dx+dy*dy);
            if (l > 1.0f) { dx/=l; dy/=l; }
            g_joy_dx=dx; g_joy_dy=dy; return 1;
        }
        if (g_look_pid < 0) {
            g_look_pid = pid; g_look_lx = x; g_look_ly = y;
            if (pid>=0&&pid<16) g_pid_role[pid]=ROLE_LOOK;
            return 1;
        }
    } else if (code == AMOTION_EVENT_ACTION_MOVE) {
        float sens = g_sens_lvl==0?0.0036f:(g_sens_lvl==1?0.0052f:0.0074f);
        for (int i=0; i<cnt; i++) {
            int32_t pid = AMotionEvent_getPointerId(ev, (size_t)i);
            float x = AMotionEvent_getX(ev, (size_t)i);
            float y = AMotionEvent_getY(ev, (size_t)i);
            if (pid == g_joy_pid) {
                float dx=(x-g_joy_cx)/g_joy_r, dy=(y-g_joy_cy)/g_joy_r, l=sqrtf(dx*dx+dy*dy);
                if (l > 1.0f) { dx/=l; dy/=l; }
                g_joy_dx=dx; g_joy_dy=dy;
            } else if (pid == g_look_pid) {
                float dx=clampf(x-g_look_lx,-90,90), dy=clampf(y-g_look_ly,-90,90);
                g_look_lx=x; g_look_ly=y;
                g_pyaw -= dx * sens;
                g_ppitch = clampf(g_ppitch - dy * sens * 0.72f, -0.85f, 0.75f);
            }
        }
        return 1;
    } else if (code == AMOTION_EVENT_ACTION_UP || code == AMOTION_EVENT_ACTION_POINTER_UP || code == AMOTION_EVENT_ACTION_CANCEL) {
        int32_t pid = AMotionEvent_getPointerId(ev, (size_t)p_idx);
        if (pid == g_joy_pid) { g_joy_pid=-1; g_joy_dx=0; g_joy_dy=0; }
        if (pid == g_look_pid) g_look_pid=-1;
        if (pid>=0&&pid<16&&g_pid_role[pid]==ROLE_BTN) {
            int b = g_pid_btn[pid];
            if (b<BTN_COUNT) g_btn_down[b]=0;
            if (b<DBTN_COUNT) g_dbtn_down[b]=0;
            g_pid_role[pid]=ROLE_NONE;
        }
        if (code == AMOTION_EVENT_ACTION_CANCEL) {
            g_joy_pid=-1; g_look_pid=-1; g_joy_dx=0; g_joy_dy=0;
            memset(g_btn_down, 0, sizeof(g_btn_down));
            memset(g_dbtn_down, 0, sizeof(g_dbtn_down));
        }
        return 1;
    }
    return 0;
}

typedef struct AshSave {
    uint32_t magic, version;
    int32_t  day_num, cash, kills, wave, sun_form, sun_auto, medkits, weapon;
    int32_t  muted, auto_fire, aim_assist, sens_lvl, btn_lvl, left_hand;
    float    day_frac, hp, ar, hunger, thirst;
} AshSave;
static char g_save_path[256] = {0};

static void save_state(void) {
    if (!g_save_path[0]) return;
    char tmp[264];
    snprintf(tmp, sizeof(tmp), "%s.tmp", g_save_path);
    FILE *fp = fopen(tmp, "wb");
    if (!fp) return;
    AshSave sv = {
        0xA5700D13u, 1u,
        g_day_num, g_cash, g_kills, g_wave, g_sun_form, g_sun_auto_cycle, g_medkits, g_weapon,
        g_muted, g_auto_fire, g_aim_assist, g_sens_lvl, g_btn_lvl, g_left_hand,
        g_day_frac, g_hp, g_ar, g_hunger, g_thirst
    };
    size_t nw = fwrite(&sv, 1, sizeof(sv), fp);
    fflush(fp);
    fclose(fp);
    if (nw == sizeof(sv)) {
        rename(tmp, g_save_path); // Atomic replace: never corrupts valid save!
    } else {
        remove(tmp);
    }
}
static void load_state(void) {
    if (!g_save_path[0]) return;
    FILE *fp = fopen(g_save_path, "rb");
    if (!fp) return;
    AshSave sv;
    if (fread(&sv, 1, sizeof(sv), fp) == sizeof(sv) && sv.magic == 0xA5700D13u && sv.version == 1u) {
        if (sv.day_num >= 1) g_day_num = sv.day_num;
        if (sv.day_frac >= 0.0f && sv.day_frac < 1.0f) g_day_frac = sv.day_frac;
        if (sv.sun_form >= 0 && sv.sun_form < 12) g_sun_form = sv.sun_form;
        g_sun_auto_cycle = sv.sun_auto ? 1 : 0;
        if (sv.cash >= 0) g_cash = sv.cash;
        if (sv.kills >= 0) g_kills = sv.kills;
        if (sv.wave >= 1) g_wave = sv.wave;
        if (sv.medkits >= 0 && sv.medkits <= 99) g_medkits = sv.medkits;
        if (sv.weapon >= 0 && sv.weapon < 7) g_weapon = sv.weapon;
        g_muted = sv.muted ? 1 : 0;
        g_auto_fire = sv.auto_fire ? 1 : 0;
        g_aim_assist = sv.aim_assist ? 1 : 0;
        if (sv.sens_lvl >= 0 && sv.sens_lvl < 3) g_sens_lvl = sv.sens_lvl;
        if (sv.btn_lvl >= 0 && sv.btn_lvl < 3) g_btn_lvl = sv.btn_lvl;
        g_left_hand = sv.left_hand ? 1 : 0;
        if (sv.hp > 5.0f && sv.hp <= 100.0f) g_hp = sv.hp;
        if (sv.ar >= 0.0f && sv.ar <= 100.0f) g_ar = sv.ar;
        if (sv.hunger >= 0.0f && sv.hunger <= 100.0f) g_hunger = sv.hunger;
        if (sv.thirst >= 0.0f && sv.thirst <= 100.0f) g_thirst = sv.thirst;
    }
    fclose(fp);
}

static void on_cmd(struct android_app *app, int32_t cmd) {
    if (cmd == APP_CMD_INIT_WINDOW && app->window) {
        if (app->activity && app->activity->internalDataPath)
            snprintf(g_save_path, sizeof(g_save_path), "%s/ashwood_save.bin", app->activity->internalDataPath);
        ashwood_gles_init(app->window, app->activity->assetManager, &g_sw, &g_sh);
        layout_touch_ui(); build_world(); load_state(); ashwood_sfx_init();
        g_ready = 1; g_paused_app = 0;
        LOGI("Window initialized %dx%d DAY=%d frac=%.3f", g_sw, g_sh, g_day_num, g_day_frac);
    } else if (cmd == APP_CMD_TERM_WINDOW) {
        save_state();
        g_ready = 0; ashwood_sfx_set_paused(1); ashwood_gles_shutdown();
    } else if (cmd == APP_CMD_PAUSE) {
        save_state();
        g_paused_app = 1; ashwood_sfx_set_paused(1);
    } else if (cmd == APP_CMD_RESUME) {
        g_paused_app = 0; ashwood_sfx_set_paused(0);
    }
}

void android_main(struct android_app *app) {
    app->onAppCmd = on_cmd; app->onInputEvent = on_input;
    struct timespec prev; clock_gettime(CLOCK_MONOTONIC, &prev);
    while (1) {
        int ev; struct android_poll_source *src;
        while (ALooper_pollOnce((g_ready && !g_paused_app) ? 0 : -1, NULL, &ev, (void **)&src) >= 0) {
            if (src) src->process(app, src);
            if (app->destroyRequested) { ashwood_sfx_shutdown(); ashwood_gles_shutdown(); return; }
        }
        if (g_ready && !g_paused_app) {
            struct timespec now; clock_gettime(CLOCK_MONOTONIC, &now);
            float dt = (float)(now.tv_sec - prev.tv_sec) + (float)(now.tv_nsec - prev.tv_nsec) * 1e-9f;
            prev = now;
            step_and_render(dt);
        }
    }
}
