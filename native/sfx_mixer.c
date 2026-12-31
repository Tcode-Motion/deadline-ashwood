// Zero-dependency 16-voice stereo 3D spatial procedural audio mixer (Windows waveOut).
// Overlapping gunshots, hits, kills, footsteps, reloads, groans & eerie wind ambience!
#include "ashwood_native.h"

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MIX_SR     22050
#define MIX_BUF_N  512
#define MIX_BUFS   3
#define MAX_VOICES 16

typedef struct SfxClip {
    float   *pcm;
    uint32_t len;
} SfxClip;

typedef struct Voice {
    uint32_t clip_id;
    uint32_t pos;
    float    gain;
    float    pan; // -1 left .. +1 right
    int      active;
} Voice;

static SfxClip  g_clips[ASH_SFX_COUNT];
static Voice    g_voices[MAX_VOICES];
static HWAVEOUT g_wo = NULL;
static WAVEHDR  g_hdrs[MIX_BUFS];
static int16_t  g_out[MIX_BUFS][MIX_BUF_N * 2];
static HANDLE   g_thread = NULL;
static CRITICAL_SECTION g_cs;
static volatile LONG g_running = 0;
static volatile LONG g_muted = 0;
static uint32_t g_rng = 0x9e3779b9u;
static uint32_t g_amb_phase = 0;

static float m_rand(void) {
    uint32_t x = g_rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g_rng = x;
    return ((float)(x & 0xffffu) / 32768.0f) - 1.0f;
}

static void make_clip(uint32_t id, uint32_t n, float (*gen)(uint32_t i, uint32_t n)) {
    float *b = (float *)malloc((size_t)n * sizeof(float));
    if (!b) return;
    for (uint32_t i = 0; i < n; i++) {
        float s = gen(i, n);
        if (s > 1.0f) s = 1.0f;
        if (s < -1.0f) s = -1.0f;
        b[i] = s;
    }
    g_clips[id].pcm = b;
    g_clips[id].len = n;
}

static float s_pistol(uint32_t i, uint32_t n)  { float t=(float)i/n; return (m_rand()*0.75f + sinf(i*0.14f*(1-t*0.6f))*0.45f)*expf(-t*13.0f); }
static float s_shotgun(uint32_t i, uint32_t n) { float t=(float)i/n; return (m_rand()*0.92f + sinf(i*0.06f*(1-t*0.5f))*0.58f)*expf(-t*7.0f); }
static float s_smg(uint32_t i, uint32_t n)     { float t=(float)i/n; return (m_rand()*0.68f + sinf(i*0.23f)*0.35f)*expf(-t*18.0f); }
static float s_rifle(uint32_t i, uint32_t n)   { float t=(float)i/n; return (m_rand()*0.82f + sinf(i*0.11f*(1-t*0.55f))*0.55f)*expf(-t*10.5f); }
static float s_melee(uint32_t i, uint32_t n)   { float t=(float)i/n; return (m_rand()*0.55f + sinf(i*(0.04f+t*0.14f))*0.34f)*sinf(t*3.14159f)*expf(-t*3.2f); }
static float s_zhit(uint32_t i, uint32_t n)    { float t=(float)i/n; return (m_rand()*0.48f + sinf(i*0.085f*(1-t*0.7f))*0.55f)*expf(-t*11.0f); }
static float s_zkill(uint32_t i, uint32_t n)   { float t=(float)i/n; return (m_rand()*0.55f + sinf(i*0.05f*(1-t*0.65f))*0.58f)*expf(-t*4.8f); }
static float s_phurt(uint32_t i, uint32_t n)   { float t=(float)i/n; return (sinf(i*0.042f)*0.78f + m_rand()*0.38f)*expf(-t*7.8f); }
static float s_dash(uint32_t i, uint32_t n)    { float t=(float)i/n; return m_rand()*sinf(t*3.14159f)*0.60f; }
static float s_reload(uint32_t i, uint32_t n)  {
    float t=(float)i/n;
    float p1=(t>0.05f && t<0.25f) ? expf(-(t-0.05f)*38.0f) : 0.0f;
    float p2=(t>0.55f && t<0.85f) ? expf(-(t-0.55f)*32.0f) : 0.0f;
    return (sinf(i*0.34f)*0.55f + m_rand()*0.35f)*(p1+p2);
}
static float s_pickup(uint32_t i, uint32_t n)  { float t=(float)i/n; float f=(t<0.45f)?0.16f:0.24f; return sinf(i*f)*expf(-t*4.5f)*0.55f; }
static float s_wave(uint32_t i, uint32_t n)    { float t=(float)i/n; float f=(t<0.33f)?0.12f:((t<0.66f)?0.15f:0.19f); return (sinf(i*f)+0.3f*sinf(i*f*2.0f))*(1.0f-t*0.65f)*0.45f; }
static float s_hs(uint32_t i, uint32_t n)      { float t=(float)i/n; return (sinf(i*0.42f)*0.6f + sinf(i*0.63f)*0.4f + m_rand()*0.3f)*expf(-t*14.0f); }
static float s_step(uint32_t i, uint32_t n)    { float t=(float)i/n; return (m_rand()*0.38f + sinf(i*0.07f)*0.22f)*expf(-t*18.0f); }
static float s_groan(uint32_t i, uint32_t n)   { float t=(float)i/n; return (sinf(i*(0.032f-t*0.008f))*0.45f + sinf(i*0.066f)*0.25f + m_rand()*0.15f)*sinf(t*3.14159f)*0.42f; }

static void mix_buffer(int16_t *dst) {
    float L[MIX_BUF_N], R[MIX_BUF_N];
    memset(L, 0, sizeof(L));
    memset(R, 0, sizeof(R));
    if (!InterlockedCompareExchange(&g_muted, 0, 0)) {
        // Subtle spooky wind ambience bed
        for (int i = 0; i < MIX_BUF_N; i++) {
            float t = (float)(g_amb_phase + (uint32_t)i) * 0.00025f;
            float env = 0.020f + 0.014f * sinf(t);
            float w = m_rand() * env;
            L[i] += w;
            R[i] += w * (0.85f + 0.15f * sinf(t * 1.7f));
        }
        g_amb_phase += MIX_BUF_N;

        EnterCriticalSection(&g_cs);
        for (int v = 0; v < MAX_VOICES; v++) {
            if (!g_voices[v].active) continue;
            SfxClip *c = &g_clips[g_voices[v].clip_id];
            if (!c->pcm) { g_voices[v].active = 0; continue; }
            float gl = g_voices[v].gain * (1.0f - (g_voices[v].pan > 0 ? g_voices[v].pan * 0.65f : 0.0f));
            float gr = g_voices[v].gain * (1.0f + (g_voices[v].pan < 0 ? g_voices[v].pan * 0.65f : 0.0f));
            for (int i = 0; i < MIX_BUF_N; i++) {
                if (g_voices[v].pos >= c->len) { g_voices[v].active = 0; break; }
                float s = c->pcm[g_voices[v].pos++];
                L[i] += s * gl;
                R[i] += s * gr;
            }
        }
        LeaveCriticalSection(&g_cs);
    }
    for (int i = 0; i < MIX_BUF_N; i++) {
        float lv = L[i]; if (lv > 1.0f) lv = 1.0f; if (lv < -1.0f) lv = -1.0f;
        float rv = R[i]; if (rv > 1.0f) rv = 1.0f; if (rv < -1.0f) rv = -1.0f;
        dst[i * 2]     = (int16_t)(lv * 26000.0f);
        dst[i * 2 + 1] = (int16_t)(rv * 26000.0f);
    }
}

static DWORD WINAPI mixer_thread(LPVOID arg) {
    (void)arg;
    while (InterlockedCompareExchange(&g_running, 0, 0)) {
        for (int b = 0; b < MIX_BUFS; b++) {
            if (g_hdrs[b].dwFlags & WHDR_DONE) {
                mix_buffer(g_out[b]);
                waveOutWrite(g_wo, &g_hdrs[b], sizeof(WAVEHDR));
            }
        }
        Sleep(8);
    }
    return 0;
}

int32_t ashwood_sfx_init(void) {
    if (g_wo) return 1;
    InitializeCriticalSection(&g_cs);
    memset(g_clips, 0, sizeof(g_clips));
    memset(g_voices, 0, sizeof(g_voices));

    make_clip(ASH_SFX_PISTOL,      2800, s_pistol);
    make_clip(ASH_SFX_SHOTGUN,     5400, s_shotgun);
    make_clip(ASH_SFX_SMG,         1800, s_smg);
    make_clip(ASH_SFX_RIFLE,       3200, s_rifle);
    make_clip(ASH_SFX_MELEE,       3600, s_melee);
    make_clip(ASH_SFX_ZOMBIE_HIT,  2400, s_zhit);
    make_clip(ASH_SFX_ZOMBIE_KILL, 5600, s_zkill);
    make_clip(ASH_SFX_PLAYER_HURT, 4400, s_phurt);
    make_clip(ASH_SFX_DASH,        3400, s_dash);
    make_clip(ASH_SFX_RELOAD,      4800, s_reload);
    make_clip(ASH_SFX_PICKUP,      4400, s_pickup);
    make_clip(ASH_SFX_WAVE_CLEAR, 11000, s_wave);
    make_clip(ASH_SFX_HEADSHOT,    2600, s_hs);
    make_clip(ASH_SFX_STEP,        1400, s_step);
    make_clip(ASH_SFX_GROAN,       8800, s_groan);

    WAVEFORMATEX wf;
    memset(&wf, 0, sizeof(wf));
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 2;
    wf.nSamplesPerSec = MIX_SR;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 4;
    wf.nAvgBytesPerSec = MIX_SR * 4;
    if (waveOutOpen(&g_wo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        g_wo = NULL;
        return 0;
    }
    for (int b = 0; b < MIX_BUFS; b++) {
        memset(&g_hdrs[b], 0, sizeof(WAVEHDR));
        g_hdrs[b].lpData = (LPSTR)g_out[b];
        g_hdrs[b].dwBufferLength = sizeof(g_out[b]);
        waveOutPrepareHeader(g_wo, &g_hdrs[b], sizeof(WAVEHDR));
        mix_buffer(g_out[b]);
        waveOutWrite(g_wo, &g_hdrs[b], sizeof(WAVEHDR));
    }
    InterlockedExchange(&g_running, 1);
    g_thread = CreateThread(NULL, 0, mixer_thread, NULL, 0, NULL);
    return 1;
}

void ashwood_sfx_shutdown(void) {
    if (!g_wo) return;
    InterlockedExchange(&g_running, 0);
    if (g_thread) { WaitForSingleObject(g_thread, 500); CloseHandle(g_thread); g_thread = NULL; }
    waveOutReset(g_wo);
    for (int b = 0; b < MIX_BUFS; b++) waveOutUnprepareHeader(g_wo, &g_hdrs[b], sizeof(WAVEHDR));
    waveOutClose(g_wo);
    g_wo = NULL;
    for (int i = 0; i < ASH_SFX_COUNT; i++) { free(g_clips[i].pcm); g_clips[i].pcm = NULL; }
    DeleteCriticalSection(&g_cs);
}

void ashwood_sfx_play(uint32_t id, float gain, float pan) {
    if (!g_wo || id >= ASH_SFX_COUNT) return;
    if (pan < -1.0f) pan = -1.0f;
    if (pan >  1.0f) pan =  1.0f;
    if (gain < 0.0f) gain = 0.0f;
    if (gain > 1.2f) gain = 1.2f;
    EnterCriticalSection(&g_cs);
    int slot = 0;
    uint32_t best_pos = 0;
    for (int v = 0; v < MAX_VOICES; v++) {
        if (!g_voices[v].active) { slot = v; break; }
        if (g_voices[v].pos >= best_pos) { best_pos = g_voices[v].pos; slot = v; }
    }
    g_voices[slot].clip_id = id;
    g_voices[slot].pos = 0;
    g_voices[slot].gain = gain;
    g_voices[slot].pan = pan;
    g_voices[slot].active = 1;
    LeaveCriticalSection(&g_cs);
}

void ashwood_sfx_set_muted(uint32_t muted) {
    InterlockedExchange(&g_muted, muted ? 1 : 0);
}
#endif
