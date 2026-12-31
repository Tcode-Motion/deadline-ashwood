# DEADLINE: ASHWOOD 3D — Android Live Play-Fix Iteration History

## Iteration 0 — Baseline Capture & Hardware Discovery
- **Build:** `deadline-ashwood-debug.apk` (`5.38 MB`, `libashwood_android.so` `991.2 KB`).
- **Device:** Vivo T3 Lite 5G (`V2356`, Android 16 / API 36, MediaTek MT6835, Mali-G57 MC2, 5.5 GB RAM).
- **Screenshots:** `testing/android/screenshots/iter0/{01_title,02_settings,03_home,04_map,05_shoot}.png`.
- **Metrics:** `TOTAL PSS: 113.3 MB`, `Graphics: 55.9 MB`, `0` crashes.
- **Problems Found:**
  1. Pitch-black ground & silhouette buildings at `06:42 AM` morning.
  2. Confusing button icons (`RUN` vs `MAP`, `JUMP`, `MELEE`, `AUTO`).
  3. `HOME` / `II` Settings couldn't be toggled closed by tapping the same header button.
  4. No live FPS telemetry (`dumpsys gfxinfo` returns `0` for NativeActivity EGL).

## Iteration 1 — Morning Daylight, Hemisphere Fill, Clear Icons & Live FPS
- **Changes Made:**
  - `gles3_render.c`: Added hemisphere ambient boost + opposite-side bounce fill in `g_world_fs` and `g_gltf_fs`.
  - `android_main.c`: Raised `day_k` morning curve & `sun_dir.y >= 0.42`, dry-grass ground `(0.24, 0.28, 0.19)`, unmistakable icons (`>>`, `^`, `X`, grid map, `A`), toggle-to-close on `HOME`/`II`, and 2-second `AshwoodPerf` FPS logging.
- **Build:** `deadline-ashwood-debug.apk` (`5.38 MB`, `libashwood_android.so` `991.6 KB`).
- **Screenshots:** `testing/android/screenshots/iter1/{01_title,02_morning,03_walk,04_combat,05_shop,06_afternoon}.png`.
- **Metrics:** **`60.0 FPS` (`16.66 ms` avg, `59.6–60.2` range)**, `189–218` insts, `127–140` GLB models, `TOTAL PSS: 105.9 MB`, `Graphics: 53.3 MB`, `0` crashes.
- **New Bugs Found:**
  1. **ARM Mali-G57 `fp16` shader overflow** in `g_world_fs` `hash21()` turned asphalt roads pure black.
  2. Active weapon slot numeral (`4`) low contrast against translucent grey box.

## Iteration 2 — Mali-G57 `highp` Asphalt Fix, Weapon Slot Contrast & Full Day-Night Verification
- **Changes Made:**
  - `gles3_render.c`: `g_world_fs` upgraded to `precision highp float` with `mod(p, 64.0)` inside `hash21()`.
  - `android_main.c`: Asphalt road lifted to weathered grey `(0.30, 0.31, 0.34)`, crisp gold border on active weapon slot.
- **Build:** `deadline-ashwood-debug.apk` (`5.38 MB`, `libashwood_android.so` `992.2 KB`).
- **Screenshots & Recording:**
  - `testing/android/screenshots/iter2/{01_morning,02_vehicle,03_noon,04_sunset,05_night}.png`
  - `testing/android/recordings/ashwood_iter2.mp4` (`1.98 MB`, 4-second live recording).
- **Metrics:** **`TOTAL PSS: 103.2 MB`**, `Graphics: 52.8 MB`, `0` crashes.
- **Verified Fixed:**
  - Crisp grey asphalt road across Morning (`06:36`), Noon (`10:37`), Afternoon (`14:38`), and Dusk/Night (`18:38`).
  - Glowing warm amber streetlamp automatically turning ON at dusk (`18:38`).
  - Crisp gold border on active weapon slot `5` (`BAZOOKA`).
  - Animated hero, zombies (including red hit flash + damage vignette bars), police car, blue muscle car, and floating pickup labels (`MEDKIT`, `ARMOR`, `GRENADE`).

## Remaining Known Limitations (Honest Notes)
- Current character & zombie `.glb`s are the animated blocky `_backup_voxel` models (per prior approval to restore working animations without T-posing). Drop any free licensed Sketchfab `.glb`s into `deadline_ashwood/assets/{characters,zombies,environment}/` to upgrade art style.
- Windows EXE still has the older town lighting/HUD; these Android `iter1`/`iter2` shader and daylight fixes can be ported to Windows D3D11 next if requested.
