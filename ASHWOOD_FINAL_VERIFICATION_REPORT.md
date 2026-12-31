# ASHWOOD_FINAL_VERIFICATION_REPORT.md

**Version:** `ashwood3d v0.4.0`  
**Build Date:** 2026-12-31  
**Protected Legacy Backup:** `game_legacy_2d/` (untouched), `game/` (untouched)

## What Was Completed & Verified

1. **Real Single-Header C Libraries Vendored (`native/third_party/`):**
   - `cgltf.h` (MIT) — glTF 2.0 `.glb` parser, skeletal skins, TRS animation clips
   - `stb_image.h` (PD/MIT) — embedded PNG/JPEG texture decoder
   - `miniaudio.h` (PD/MIT-0) — WASAPI 16-voice stereo audio engine with subtle pitch randomization
2. **24 Verified CC0 `.glb` 3D Models Downloaded (`assets/`, ~4.0 MB total):**
   - Survivor: `hero.glb` (rigged, 10 animation clips + PNG textures)
   - Zombies (3 distinct silhouettes): `walker.glb`, `runner.glb`, `brute.glb` (rigged, 10–12 clips each; Brute scaled up for Juggernaut Boss)
   - Vehicles (4): `police_car.glb`, `sedan.glb`, `fire_truck.glb`, `heavy_truck.glb`
   - City Buildings & Props (16): `hospital.glb`, `gas_station.glb`, `market.glb`, `corner_shop.glb`, `tower.glb`, `bank.glb`, `hotel.glb`, `town_hall.glb`, `school.glb`, `garage.glb`, `house_large.glb`, `house.glb`, `streetlamp.glb`, `bench.glb`, `barrel.glb`, `crate.glb`
3. **D3D11 Graphics Overhaul (`native/d3d11_render.c` + `native/gltf_loader.c`):**
   - Procedural **dusk apocalypse sky dome** (horizon glow + sun halo)
   - Textured static & **GPU skeletal-skinned** HLSL SM 5.0 shaders (64-bone `cbuffer Bones`)
   - Auto-grounding normalization (every `.glb` rests cleanly on `y = 0`)
   - Embedded PNG textures decoded & mipmapped via D3D11
   - Dynamic muzzle-flash point light + exponential distance fog
   - **`F12` BMP screenshot capture** (`screenshots/shot_N.bmp`)
4. **Bug Fixes:**
   - Fixed bullet tracer orientation bug (now aligns with exact `muzzle -> hit_point` segment)
   - Upgraded minimap to show real city building footprints
   - Updated `F3` overlay to report live `GLB X/24` loaded model count & `MODS` count
5. **Verification Results:**
   - `blood check .` → **`ok: check`**
   - `blood test .` → **`ok listed=0 picked=4 executed=4 passed=4 failed=0 skipped=0 refused=0`**
   - `blood build ashwood3d.main -o ashwood3d.exe` → **`ok: built ashwood3d.main -> ashwood3d.exe`** (`0.98 MB`)
   - Live smoke launch → **`Alive: True`**, **`108.11 MB` RAM working set**

## Known Remaining Limitations (Honest Notes)
- **Visual screenshot inspection:** `F12` screenshot capture is wired and compiles cleanly, but I have not yet interactively played/rotated the camera inside the live desktop window to inspect every angle and model scale in person — launch the game, press `F3` (verify `GLB 24/24`) and `F12` (saves `screenshots/shot_0.bmp`), and tell me if any building/car/character scale or rotation needs tweaking!
- **Next optional polish items:** Shadow map pass (PCF), recorded `.wav`/`.ogg` gunshot & zombie packs (currently using crisp `miniaudio` procedural WAV buffers with pitch variation), real `.glb` 3D weapon models (currently held procedural guns), navgrid pathfinding around buildings, and an in-game Settings menu for Graphics/Volume sliders.
