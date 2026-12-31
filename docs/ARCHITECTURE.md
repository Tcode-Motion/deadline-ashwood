# Architecture Overview

DEADLINE: ASHWOOD uses a thin native rendering/audio layer paired with Blood gameplay logic:

```
deadline_ashwood/
├── src/                  # Shared Blood modules (sim, world, math3d, state, render, android_api)
├── tests/                # Automated Blood unit tests (core_tests.blood)
├── native/               # Windows D3D11 host, glTF loader, miniaudio 46-SFX engine
│   └── third_party/      # cgltf.h, miniaudio.h, stb_image.h
├── android/              # Pure NDK arm64-v8a host (no Android Studio required)
│   ├── jni/              # android_main.c, gles3_render.c, gltf_gles3.c
│   ├── res/              # Tactical launcher icons (mdpi–xxxhdpi)
│   └── build_android.ps1 # Compiles .so, packs POSIX assets, signs APK
└── assets/               # Optimized CC0/licensed .glb models (characters, zombies, weapons, city)
```

## Key Technical Decisions
- **Mali-G57 `fp16` Safety:** `g_world_fs` uses `precision highp float` with `mod(p, 64.0)` in `hash21()` so procedural grit never overflows on ARM Mali GPUs.
- **True 3D Crosshair Raycast:** Bullets trace from camera crosshair → world aim point, then fire cleanly from the gun muzzle to that target while stopping at walls.
- **Atomic Saves:** Writes to `ashwood_save.bin.tmp` and atomically renames to `ashwood_save.bin` with magic header + version check.
