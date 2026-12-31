// Cross-Platform 38-Effect Layered Horror & Combat Audio Engine (miniaudio.h).
// Uses WASAPI on Windows and AAudio / OpenSL ES on Android.
// Includes continuous eerie wind/horror-drone ambience loop, weapon Foley,
// explosions, zombie type variants, player heal/armor/heartbeat, car hum & sirens.
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#define MA_NO_FLAC
#include "third_party/miniaudio.h"
#include "ashwood_native.h"

#if defined(_WIN32) || defined(__ANDROID__)
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SR 22050
#define MAX_MA_VOICES 24

static ma_engine  g_engine;
static int        g_ready = 0;
static int        g_muted = 0;
static int        g_paused = 0;
static float      g_vol_master = 1.0f;
static float      g_vol_sfx = 1.0f;
static float      g_vol_amb = 0.34f;
static uint8_t   *g_wavs[ASH_SFX_COUNT];
static size_t     g_wav_sz[ASH_SFX_COUNT];
static uint8_t   *g_amb_wav = NULL;
static size_t     g_amb_sz = 0;
static ma_decoder g_amb_dec;
static ma_sound   g_amb_snd;
static int        g_amb_ok = 0;

static ma_decoder g_dec[MAX_MA_VOICES];
static ma_sound   g_snd[MAX_MA_VOICES];
static int        g_snd_used[MAX_MA_VOICES];
static int        g_rr = 0;
static uint32_t   g_rng = 0x51a7f3c9u;
static float      g_lp = 0.0f;

static float arand(void) {
    uint32_t x = g_rng; x ^= x << 13; x ^= x >> 17; x ^= x << 5; g_rng = x;
    return ((float)(x & 0xffffu) / 32768.0f) - 1.0f;
}
static float lp(float x, float a) { g_lp += (x - g_lp) * a; return g_lp; }
static float sat(float x) { return tanhf(x * 1.35f); }
static void wu32(uint8_t *p, uint32_t v) { p[0]=v&255; p[1]=(v>>8)&255; p[2]=(v>>16)&255; p[3]=(v>>24)&255; }
static void wu16(uint8_t *p, uint16_t v) { p[0]=v&255; p[1]=(v>>8)&255; }

static uint8_t *make_wav_buf(int n, float (*gen)(int i, int n), size_t *out_sz) {
    g_lp = 0.0f;
    uint32_t db = (uint32_t)n * 2u, tot = 44u + db;
    uint8_t *b = (uint8_t *)malloc(tot);
    if (!b) { *out_sz = 0; return NULL; }
    memcpy(b, "RIFF", 4); wu32(b+4, tot-8); memcpy(b+8, "WAVEfmt ", 8);
    wu32(b+16, 16); wu16(b+20, 1); wu16(b+22, 1);
    wu32(b+24, SR); wu32(b+28, SR*2); wu16(b+32, 2); wu16(b+34, 16);
    memcpy(b+36, "data", 4); wu32(b+40, db);
    for (int i = 0; i < n; i++) {
        float s = gen(i, n);
        if (s > 1.0f) s = 1.0f;
        if (s < -1.0f) s = -1.0f;
        wu16(b+44+(size_t)i*2, (uint16_t)(int16_t)(s * 26500.0f));
    }
    *out_sz = tot;
    return b;
}

static void build_wav(uint32_t id, int n, float (*gen)(int i, int n)) {
    g_wavs[id] = make_wav_buf(n, gen, &g_wav_sz[id]);
}

// --- Layered Firearms ---
static float g_pistol(int i, int n)  { float t=(float)i/n; float crack=arand()*expf(-t*28.0f); float body=sinf(i*0.14f*(1-t*0.65f))*expf(-t*13.0f); float tail=lp(arand(),0.18f)*expf(-t*5.0f)*0.4f; return sat(crack*0.95f+body*0.65f+tail); }
static float g_shotgun(int i, int n) { float t=(float)i/n; float boom=sinf(i*0.048f*(1-t*0.55f))*expf(-t*5.5f); float blast=arand()*expf(-t*10.0f); float tail=lp(arand(),0.12f)*expf(-t*3.2f)*0.6f; return sat(boom*0.85f+blast*1.05f+tail); }
static float g_smg(int i, int n)     { float t=(float)i/n; return sat((arand()*0.82f+sinf(i*0.24f*(1-t*0.4f))*0.42f)*expf(-t*20.0f)); }
static float g_rifle(int i, int n)   { float t=(float)i/n; float snap=arand()*expf(-t*19.0f); float thump=sinf(i*0.095f*(1-t*0.55f))*expf(-t*10.0f); float echo=lp(arand(),0.15f)*expf(-t*4.2f)*0.45f; return sat(snap*0.95f+thump*0.75f+echo); }

// --- Explosions & Grenades ---
static float g_explosion(int i, int n) {
    float t=(float)i/n;
    float sub=sinf(i*0.024f*(1.0f-t*0.65f))*expf(-t*3.2f);
    float roar=lp(arand(), 0.08f + (1.0f-t)*0.28f)*expf(-t*2.6f);
    float crack=arand()*expf(-t*18.0f)*0.75f;
    return sat(sub*1.1f + roar*1.2f + crack);
}
static float g_pin(int i, int n) {
    float t=(float)i/n;
    float c1 = (t<0.18f) ? sinf(i*0.55f)*expf(-t*35.0f) : 0.0f;
    float c2 = (t>0.38f && t<0.85f) ? (sinf(i*0.72f)*0.5f+arand()*0.4f)*expf(-(t-0.38f)*28.0f) : 0.0f;
    return c1*0.7f + c2*0.7f;
}

// --- Melee Punch & Heavy Kick ---
static float g_melee(int i, int n) {
    float t=(float)i/n;
    float whoosh=lp(arand(), 0.25f)*sinf(t*3.14159f)*0.65f;
    float thud=sinf(i*0.075f*(1-t*0.6f))*expf(-t*14.0f)*0.75f;
    return sat(whoosh+thud);
}
static float g_kick(int i, int n) {
    float t=(float)i/n;
    float slam=sinf(i*0.042f*(1-t*0.65f))*expf(-t*7.5f)*1.1f;
    float crunch=arand()*expf(-t*18.0f)*0.72f;
    return sat(slam+crunch);
}

// --- Mature Horror Zombie Sounds (Vocal Formants + Gritty Rasps) ---
static float g_groan(int i, int n) {
    float t=(float)i/n;
    float f = 0.024f - t*0.008f + 0.003f*sinf(t*18.0f);
    float rasp = sat(sinf(i*f) + 0.5f*sinf(i*f*2.02f) + 0.25f*sinf(i*f*3.01f));
    float breath = lp(arand(), 0.14f)*0.5f;
    float env = sinf(t*3.14159f) * (0.75f + 0.25f*sinf(t*22.0f));
    return (rasp*0.55f + breath*0.45f) * env * 0.85f;
}
static float g_roar(int i, int n) {
    float t=(float)i/n;
    float f = 0.036f - t*0.016f + 0.004f*sinf(t*34.0f);
    float throat = sat(sinf(i*f)*1.4f + sinf(i*f*1.98f)*0.8f + arand()*0.55f);
    float env = sinf(t*3.14159f) * expf(-t*1.2f);
    return throat * env * 0.88f;
}
static float g_zhit(int i, int n) {
    float t=(float)i/n;
    float meat=lp(arand(), 0.22f)*expf(-t*13.0f);
    float grunt=sinf(i*0.058f*(1-t*0.65f))*expf(-t*10.0f);
    return sat(meat*0.85f + grunt*0.65f);
}
static float g_zkill(int i, int n) {
    float t=(float)i/n;
    float drop=sinf(i*(0.040f - t*0.022f))*expf(-t*3.8f);
    float rattle=lp(arand(), 0.18f)*expf(-t*3.2f)*(0.6f+0.4f*sinf(t*45.0f));
    return sat(drop*0.65f + rattle*0.65f);
}
static float g_bite(int i, int n) {
    float t=(float)i/n;
    float snap=arand()*expf(-t*22.0f);
    float growl=sinf(i*0.044f)*expf(-t*6.5f);
    return sat(snap*0.85f + growl*0.75f);
}

// --- Player, Foley & UI ---
static float g_phurt(int i, int n)  { float t=(float)i/n; return sat((sinf(i*0.038f*(1-t*0.4f))*0.88f + lp(arand(),0.20f)*0.55f)*expf(-t*7.2f)); }
static float g_dash(int i, int n)   { float t=(float)i/n; return lp(arand(), 0.30f)*sinf(t*3.14159f)*0.72f; }
static float g_reload(int i, int n) { float t=(float)i/n; float p1=(t>0.04f&&t<0.24f)?expf(-(t-0.04f)*38):0; float p2=(t>0.52f&&t<0.88f)?expf(-(t-0.52f)*30):0; return (sinf(i*0.36f)*0.55f+arand()*0.40f)*(p1+p2); }
static float g_swap(int i, int n)   { float t=(float)i/n; return (sinf(i*0.28f)*0.45f+arand()*0.35f)*expf(-t*22.0f); }
static float g_pickup(int i, int n) { float t=(float)i/n; float f=(t<0.45f)?0.16f:0.24f; return (sinf(i*f)+0.25f*sinf(i*f*2))*expf(-t*4.2f)*0.55f; }
static float g_wave(int i, int n)   { float t=(float)i/n; float f=(t<0.33f)?0.11f:((t<0.66f)?0.14f:0.18f); return (sinf(i*f)+0.35f*sinf(i*f*2))*(1-t*0.6f)*0.50f; }
static float g_siren(int i, int n)  { float t=(float)i/n; float f=0.055f + 0.020f*sinf(t*6.283f); return sinf(i*f)*sinf(t*3.14159f)*0.36f; }
static float g_hs(int i, int n)     { float t=(float)i/n; return (sinf(i*0.44f)*0.65f+sinf(i*0.66f)*0.45f+arand()*0.3f)*expf(-t*13.0f); }
static float g_step(int i, int n)   { float t=(float)i/n; return (lp(arand(),0.28f)*0.52f+sinf(i*0.065f)*0.25f)*expf(-t*18.0f); }

// --- Additional 16 Foley, Player, Zombie & Environment SFX ---
static float g_empty_click(int i, int n)  { float t=(float)i/n; return (sinf(i*0.65f)*0.55f + arand()*0.45f) * expf(-t*45.0f); }
static float g_mag_out(int i, int n)      { float t=(float)i/n; return (sinf(i*0.30f*(1-t*0.4f))*0.6f + arand()*0.3f) * expf(-t*18.0f); }
static float g_mag_in(int i, int n)       { float t=(float)i/n; return (sinf(i*0.42f)*0.65f + arand()*0.35f) * expf(-t*22.0f); }
static float g_reload_done(int i, int n)  { float t=(float)i/n; float c1=(t<0.3f)?expf(-t*30):0; float c2=(t>0.4f)?expf(-(t-0.4f)*26):0; return (sinf(i*0.52f)*0.6f+arand()*0.3f)*(c1+c2); }
static float g_shell_clink(int i, int n)  { float t=(float)i/n; return (sinf(i*0.88f)*0.5f + sinf(i*1.32f)*0.3f) * expf(-t*28.0f); }
static float g_impact_stone(int i, int n) { float t=(float)i/n; return sat((arand()*0.7f + sinf(i*0.22f)*0.4f) * expf(-t*24.0f)); }
static float g_land_thud(int i, int n)    { float t=(float)i/n; return sat((sinf(i*0.048f*(1-t*0.5f))*0.9f + lp(arand(),0.22f)*0.5f) * expf(-t*10.0f)); }
static float g_heal(int i, int n)         { float t=(float)i/n; float f=0.14f+t*0.18f; return (sinf(i*f)+0.3f*sinf(i*f*2.0f))*sinf(t*3.14159f)*0.48f; }
static float g_armor_hit(int i, int n)    { float t=(float)i/n; return sat((sinf(i*0.52f)*0.65f + arand()*0.55f) * expf(-t*16.0f)); }
static float g_heartbeat(int i, int n)    { float t=(float)i/n; float b1=(t<0.35f)?sinf(i*0.032f)*expf(-t*16):0; float b2=(t>0.42f&&t<0.82f)?sinf(i*0.028f)*expf(-(t-0.42f)*18)*0.78f:0; return sat((b1+b2)*1.2f); }
static float g_player_death(int i, int n) { float t=(float)i/n; return sat((sinf(i*(0.042f-t*0.028f))*0.7f + lp(arand(),0.15f)*0.5f)*expf(-t*2.6f)); }
static float g_runner_scree(int i, int n) { float t=(float)i/n; float f=0.14f-t*0.05f+0.015f*sinf(t*50.0f); return sat(sinf(i*f)*1.1f + arand()*0.45f) * sinf(t*3.14159f) * 0.72f; }
static float g_brute_stomp(int i, int n)  { float t=(float)i/n; return sat((sinf(i*0.028f*(1-t*0.5f))*1.2f + lp(arand(),0.16f)*0.65f)*expf(-t*6.0f)); }
static float g_zalert(int i, int n)       { float t=(float)i/n; float f=0.055f+t*0.025f; return sat((sinf(i*f)+0.5f*sinf(i*f*2.01f)+arand()*0.3f)*sinf(t*3.14159f)*0.8f); }
static float g_dist_boom(int i, int n)    { float t=(float)i/n; return lp(arand(),0.06f)*expf(-t*2.2f)*0.85f + sinf(i*0.018f)*expf(-t*2.8f)*0.55f; }
static float g_car_hum(int i, int n)      { float t=(float)i/n; return sat((sinf(i*0.045f)+0.5f*sinf(i*0.09f))*0.35f + lp(arand(),0.12f)*0.2f)*sinf(t*3.14159f)*0.45f; }
static float g_katana_swing(int i, int n) { float t=(float)i/n; float whoosh=lp(arand(),0.42f)*sinf(t*3.14159f)*1.1f; float steel=(sinf(i*(0.72f-t*0.32f))*0.35f+sinf(i*(1.44f-t*0.58f))*0.18f)*expf(-t*7.5f); return sat(whoosh*0.75f + steel*0.65f); }
static float g_katana_hit(int i, int n)   { float t=(float)i/n; float cut=arand()*expf(-t*22.0f)*0.75f; float ring=(sinf(i*0.58f)*0.55f+sinf(i*0.92f)*0.35f)*expf(-t*10.0f); float thud=sinf(i*0.045f*(1-t*0.4f))*expf(-t*14.0f)*0.65f; return sat(cut + ring*0.65f + thud*0.7f); }
static float g_sun_ignite(int i, int n)   { float t=(float)i/n; float fire=lp(arand(),0.20f)*sinf(t*3.14159f)*1.3f; float chime=(sinf(i*(0.22f+t*0.26f))*0.55f+sinf(i*(0.44f+t*0.48f))*0.30f)*expf(-t*2.8f); float boom=sinf(i*0.032f)*expf(-t*4.5f)*0.75f; return sat(fire*0.80f + chime*0.55f + boom*0.65f); }
static float g_vocal_kiai(int i, int n)   { float t=(float)i/n; float env=sinf(t*3.14159f)*expf(-t*1.8f); float f=0.068f-t*0.022f; float voice=sinf(i*f)+0.65f*sinf(i*f*2.02f)+0.35f*sinf(i*f*3.05f)+0.25f*lp(arand(),0.32f); return sat(voice*env*0.55f); }
static float g_car_smash(int i, int n)    { float t=(float)i/n; float dent=sinf(i*0.036f*(1-t*0.45f))*expf(-t*7.5f)*1.1f; float metal=sinf(i*0.41f)*expf(-t*12.0f)*0.55f; float glass=arand()*expf(-t*18.0f)*0.65f; return sat(dent + metal*0.6f + glass*0.7f); }
static float g_sheathe(int i, int n)      { float t=(float)i/n; float shing=(sinf(i*(0.92f-t*0.25f))*0.42f+sinf(i*(1.58f-t*0.42f))*0.28f)*expf(-t*6.5f); float scrape=lp(arand(),0.48f)*expf(-t*11.0f)*0.45f; return sat(shing + scrape); }
static float g_breath_in(int i, int n)    { float t=(float)i/n; float env=sinf(t*3.14159f)*t; return sat(lp(arand(),0.22f)*env*0.95f + sinf(i*0.09f)*env*0.18f); }
static float g_voice_chant(int i, int n)  { float t=(float)i/n; float p1=(t<0.28f)?sinf(t/0.28f*3.14159f):0; float p2=(t>0.32f&&t<0.62f)?sinf((t-0.32f)/0.30f*3.14159f):0; float p3=(t>0.66f&&t<0.96f)?sinf((t-0.66f)/0.30f*3.14159f):0; float env=p1*0.85f+p2*0.95f+p3*1.0f; float f=(t<0.30f)?0.072f:((t<0.64f)?0.086f:0.062f); float v=sinf(i*f)+0.60f*sinf(i*f*2.0f)+0.32f*sinf(i*f*3.0f)+0.16f*lp(arand(),0.28f); return sat(v*env*0.48f); }

// Continuous eerie wind + low apocalypse drone (3.5s seamless loop)
static float g_ambience(int i, int n) {
    float t = (float)i / (float)n;
    float wind = lp(arand(), 0.035f) * (0.28f + 0.16f * sinf(t * 6.28318f));
    float drone = sinf(t * 6.28318f * 140.0f) * 0.035f + sinf(t * 6.28318f * 210.0f) * 0.020f;
    return wind + drone;
}

int32_t ashwood_sfx_init(void) {
    if (g_ready) return 1;
    build_wav(ASH_SFX_PISTOL,      3200, g_pistol);
    build_wav(ASH_SFX_SHOTGUN,     6800, g_shotgun);
    build_wav(ASH_SFX_SMG,         2100, g_smg);
    build_wav(ASH_SFX_RIFLE,       3800, g_rifle);
    build_wav(ASH_SFX_MELEE,       3800, g_melee);
    build_wav(ASH_SFX_ZOMBIE_HIT,  3200, g_zhit);
    build_wav(ASH_SFX_ZOMBIE_KILL, 7400, g_zkill);
    build_wav(ASH_SFX_PLAYER_HURT, 4800, g_phurt);
    build_wav(ASH_SFX_DASH,        3600, g_dash);
    build_wav(ASH_SFX_RELOAD,      5600, g_reload);
    build_wav(ASH_SFX_PICKUP,      4800, g_pickup);
    build_wav(ASH_SFX_WAVE_CLEAR, 12000, g_wave);
    build_wav(ASH_SFX_HEADSHOT,    3200, g_hs);
    build_wav(ASH_SFX_STEP,        1600, g_step);
    build_wav(ASH_SFX_GROAN,      14500, g_groan);
    build_wav(ASH_SFX_EXPLOSION,  19500, g_explosion);
    build_wav(ASH_SFX_GRENADE_PIN, 4200, g_pin);
    build_wav(ASH_SFX_ZOMBIE_ROAR,16000, g_roar);
    build_wav(ASH_SFX_ZOMBIE_BITE, 5200, g_bite);
    build_wav(ASH_SFX_KICK,        5800, g_kick);
    build_wav(ASH_SFX_WEAPON_SWAP,  2600, g_swap);
    build_wav(ASH_SFX_SIREN,       28000, g_siren);
    build_wav(ASH_SFX_EMPTY_CLICK,  1200, g_empty_click);
    build_wav(ASH_SFX_MAG_OUT,      2800, g_mag_out);
    build_wav(ASH_SFX_MAG_IN,       2400, g_mag_in);
    build_wav(ASH_SFX_RELOAD_DONE,  4200, g_reload_done);
    build_wav(ASH_SFX_SHELL_CLINK,  1800, g_shell_clink);
    build_wav(ASH_SFX_IMPACT_STONE, 2000, g_impact_stone);
    build_wav(ASH_SFX_LAND_THUD,    3200, g_land_thud);
    build_wav(ASH_SFX_HEAL,         9200, g_heal);
    build_wav(ASH_SFX_ARMOR_HIT,    3600, g_armor_hit);
    build_wav(ASH_SFX_HEARTBEAT,   11000, g_heartbeat);
    build_wav(ASH_SFX_PLAYER_DEATH,14000, g_player_death);
    build_wav(ASH_SFX_RUNNER_SCREE, 9500, g_runner_scree);
    build_wav(ASH_SFX_BRUTE_STOMP,  6800, g_brute_stomp);
    build_wav(ASH_SFX_ZOMBIE_ALERT, 8200, g_zalert);
    build_wav(ASH_SFX_DIST_BOOM,   18000, g_dist_boom);
    build_wav(ASH_SFX_CAR_HUM,      6400, g_car_hum);
    build_wav(ASH_SFX_KATANA_SWING, 4600, g_katana_swing);
    build_wav(ASH_SFX_KATANA_HIT,   5200, g_katana_hit);
    build_wav(ASH_SFX_SUN_IGNITE,  13500, g_sun_ignite);
    build_wav(ASH_SFX_VOCAL_KIAI,   6800, g_vocal_kiai);
    build_wav(ASH_SFX_CAR_SMASH,    7200, g_car_smash);
    build_wav(ASH_SFX_SHEATHE,      6400, g_sheathe);
    build_wav(ASH_SFX_BREATH_IN,    9600, g_breath_in);
    build_wav(ASH_SFX_VOICE_CHANT, 14500, g_voice_chant);

    g_amb_wav = make_wav_buf(SR * 3, g_ambience, &g_amb_sz);

    if (ma_engine_init(NULL, &g_engine) != MA_SUCCESS) return 0;
    memset(g_snd_used, 0, sizeof(g_snd_used));

    // Start continuous looping wind + eerie horror drone bed
    if (g_amb_wav && ma_decoder_init_memory(g_amb_wav, g_amb_sz, NULL, &g_amb_dec) == MA_SUCCESS) {
        if (ma_sound_init_from_data_source(&g_engine, &g_amb_dec, MA_SOUND_FLAG_LOOPING, NULL, &g_amb_snd) == MA_SUCCESS) {
            ma_sound_set_volume(&g_amb_snd, 0.34f);
            ma_sound_start(&g_amb_snd);
            g_amb_ok = 1;
        }
    }
    g_ready = 1;
    return 1;
}

void ashwood_sfx_play(uint32_t id, float gain, float pan) {
    if (!g_ready || g_muted || id >= ASH_SFX_COUNT || !g_wavs[id]) return;
    int slot = g_rr;
    g_rr = (g_rr + 1) % MAX_MA_VOICES;
    if (g_snd_used[slot]) {
        ma_sound_uninit(&g_snd[slot]);
        ma_decoder_uninit(&g_dec[slot]);
        g_snd_used[slot] = 0;
    }
    if (ma_decoder_init_memory(g_wavs[id], g_wav_sz[id], NULL, &g_dec[slot]) != MA_SUCCESS) return;
    if (ma_sound_init_from_data_source(&g_engine, &g_dec[slot], 0, NULL, &g_snd[slot]) != MA_SUCCESS) {
        ma_decoder_uninit(&g_dec[slot]);
        return;
    }
    ma_sound_set_volume(&g_snd[slot], gain * g_vol_sfx);
    ma_sound_set_pan(&g_snd[slot], pan);
    float pv = 0.90f + (arand() * 0.12f);
    ma_sound_set_pitch(&g_snd[slot], pv);
    ma_sound_start(&g_snd[slot]);
    g_snd_used[slot] = 1;
}

void ashwood_sfx_set_muted(uint32_t muted) {
    g_muted = muted ? 1 : 0;
    if (g_ready) ma_engine_set_volume(&g_engine, (g_muted || g_paused) ? 0.0f : g_vol_master);
}

void ashwood_sfx_set_paused(uint32_t paused) {
    g_paused = paused ? 1 : 0;
    if (g_ready) ma_engine_set_volume(&g_engine, (g_muted || g_paused) ? 0.0f : g_vol_master);
}

void ashwood_sfx_set_volumes(float master, float sfx, float amb) {
    g_vol_master = master;
    g_vol_sfx = sfx;
    g_vol_amb = amb;
    if (g_ready) {
        ma_engine_set_volume(&g_engine, (g_muted || g_paused) ? 0.0f : g_vol_master);
        if (g_amb_ok) ma_sound_set_volume(&g_amb_snd, g_vol_amb);
    }
}

void ashwood_sfx_shutdown(void) {
    if (!g_ready) return;
    if (g_amb_ok) { ma_sound_uninit(&g_amb_snd); ma_decoder_uninit(&g_amb_dec); g_amb_ok = 0; }
    for (int i = 0; i < MAX_MA_VOICES; i++) {
        if (g_snd_used[i]) { ma_sound_uninit(&g_snd[i]); ma_decoder_uninit(&g_dec[i]); g_snd_used[i] = 0; }
    }
    ma_engine_uninit(&g_engine);
    for (int i = 0; i < ASH_SFX_COUNT; i++) { free(g_wavs[i]); g_wavs[i] = NULL; }
    free(g_amb_wav); g_amb_wav = NULL;
    g_ready = 0;
}
#endif
