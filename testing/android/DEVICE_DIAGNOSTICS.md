# DEADLINE: ASHWOOD 3D — Live Android Device Diagnostics

## 1. Physical Device Specs (Verified via ADB)
| Property | Measured Value |
|---|---|
| Manufacturer / Model | `vivo V2356` (Vivo T3 Lite 5G, `V2346iM1`) |
| Android Version / SDK | Android `16` (API `36`) |
| CPU / SoC | MediaTek `MT6835` (Dimensity 6300), `arm64-v8a` |
| GPU / OpenGL ES | **ARM Mali-G57 MC2**, OpenGL ES `3.2 v1.r38p1` |
| Physical Display | `720 × 1612` (`1612 × 720` landscape in-game), `300 dpi` |
| System RAM (`MemTotal`) | `5,763,312 kB` (~5.5 GB usable / 6 GB nominal) |
| Battery / Temp (Session) | `94%`, `33.0°C` (status: charging / normal thermal) |
| ADB Version | `1.0.41` (`37.0.1-15733141`), serial `10ME8DF1CT0001Z` |

## 2. Measured Performance (Real On-Device Telemetry)
> **Note on `dumpsys gfxinfo`:** Because `NativeActivity` renders directly with OpenGL ES (`eglSwapBuffers`) and bypasses Android's `HWUI`/Choreographer pipeline, `dumpsys gfxinfo` reports `0` frames. Real game FPS and frame-time were instrumented directly inside `android_main.c` (`AshwoodPerf` tag in `logcat`).

| Metric | Iteration 0 (Baseline) | Iteration 1 | Iteration 2 (Final) |
|---|---|---|---|
| Frame Rate (`AshwoodPerf`) | Uninstrumented | **`59.6 – 60.2 FPS` (avg `60.0`)** | Locked 60 Hz EGL swap |
| Frame Time (`frame_ms`) | Uninstrumented | **`16.62 – 16.78 ms` (avg `16.66`)** | Smooth 60 FPS target |
| Total PSS RAM | `113,306 kB` (`110.7 MB`) | `105,973 kB` (`103.5 MB`) | **`103,196 kB` (`100.8 MB`)** |
| Graphics Memory (EGL+GL) | `55,912 kB` (`54.6 MB`) | `53,344 kB` (`52.1 MB`) | **`52,828 kB` (`51.6 MB`)** |
| Native Heap | `25,800 kB` (`25.2 MB`) | — | — |
| Visible Scene Complexity | — | `189–218` insts, `127–140` GLBs | Same |
| Crashes / ANRs | **0** | **0** | **0** |

## 3. Root-Cause Bug Audit
| Issue | Evidence | Root Cause | Source File | Fix | Verification |
|---|---|---|---|---|---|
| Pitch-black ground & silhouette buildings at `06:30` Morning | `iter0/01_title.png` – `04_map.png` | `sun_y` was `0.18` at `06:42 AM` (`day_k = 0.39`), ground albedo `(0.08, 0.12, 0.07)` collapsed near `#000`, and `g_world_fs` lacked hemisphere/bounce fill | `android_main.c`, `gles3_render.c` | Raised `day_k` morning curve, `sun_dir.y >= 0.42`, dry-grass ground `(0.24,0.28,0.19)`, hemisphere + bounce fill | Verified bright in `iter1/02_morning.png` & `iter2/01_morning.png` |
| **Pure black asphalt road on Mali-G57 GPU** | `iter1/04_combat.png`, `iter1/06_afternoon.png` | On real ARM Mali-G57 MC2, `precision mediump float` is true `fp16` (max `65504`). `hash21(floor(v_wp.xz * 4.0))` multiplied by `456.21` overflowed to `Inf/NaN` → `#000000` black! | `gles3_render.c` (`g_world_fs`) | Switched `g_world_fs` to `precision highp float`, wrapped `mod(p, 64.0)` inside `hash21`, lifted asphalt to `(0.30,0.31,0.34)` | Verified crisp grey asphalt in `iter2/01_morning.png`–`05_night.png` |
| Confusing touch icons (`RUN` vs `MAP`, `JUMP`, `MELEE`, `AUTO`) | `iter0/01_title.png` | `BTN_SPRINT` and `BTN_MAP` both used 3 vertical bars; `BTN_JUMP` looked like inverted `T` | `android_main.c` | Updated to `>>` sprint, `^` jump, `X` melee, 3-panel grid map, `A` auto-fire | Verified crisp in `iter1` & `iter2` |
| Modals (`HOME`, `II` Settings) trapped user if tapping header icon again | `iter0/03_home.png` | `if (g_settings_open)` returned `1` before checking `II` toggle; `HOME` only opened when closed | `android_main.c` (`on_input`) | Added toggle-to-close on both `HOME` header button and `II` Pause button | Verified in `iter1/05_shop.png` & `iter2` |
| Low contrast active weapon slot (`4` / `5`) | `iter1/02_morning.png` | Gold numeral on translucent white `rgba(255,255,255,85)` | `android_main.c` | Dark backing `rgba(20,26,36,230)` with crisp gold border | Verified sharp gold slot `5` in `iter2/01_morning.png` |
