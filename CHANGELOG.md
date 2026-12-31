# CHANGELOG.md — DEADLINE: ASHWOOD 3D

## v0.4.0 — Real CC0 3D Assets, Skeletal Animation, Sky Dome & miniaudio
- Vendored `cgltf.h` (MIT), `stb_image.h` (PD/MIT), and `miniaudio.h` (PD/MIT-0).
- Downloaded **24 verified CC0 `.glb` 3D models** (~4.0 MB total): rigged survivor (`hero.glb`), 3 distinct rigged zombie models (`walker.glb`, `runner.glb`, `brute.glb`), 4 vehicles (`police_car.glb`, `sedan.glb`, `fire_truck.glb`, `heavy_truck.glb`), 14 city buildings & street furniture, and 2 industrial horror props.
- Added `native/gltf_loader.c` supporting static textured meshes, vertex colors, embedded PNG textures with D3D11 mipmaps, auto-grounding normalization, and **GPU skeletal skinning (up to 64 bones)** with TRS animation sampling.
- Replaced `sfx_mixer.c` with `native/audio_engine.c` powered by **`miniaudio.h`** (WASAPI 16-voice stereo mixer with subtle pitch variation).
- Upgraded `native/d3d11_render.c` with a **procedural dusk apocalypse sky dome**, textured static/skinned HLSL SM 5.0 shaders, and **`F12` BMP screenshot capture**.
- Fixed bullet tracer orientation bug in `src/render.blood`.
- Updated minimap to display real building footprints.
- Updated `F3` overlay to show live `GLB X/24` loaded model count and `MODS` count.
- Preserved `game_legacy_2d/` and `game/` untouched.

## v0.3.0 — Phase 0 Direct3D 11 Foundation
- Replaced `pkg/ui` 2.5D renderer with native C23 Direct3D 11 + reverse-Z `D32_FLOAT` hardware depth + `WM_INPUT` raw mouse + Touchpad Mode.
