# Asset Credits & Third-Party Licenses

## Third-Party Single-Header Libraries (`native/third_party/`)
| Library | Purpose | License |
|---|---|---|
| `cgltf.h` | glTF / GLB mesh & animation parsing | MIT |
| `miniaudio.h` | Cross-platform audio engine (WASAPI / OpenSL ES / AAudio) | MIT-0 / Public Domain |
| `stb_image.h` | Embedded PNG/JPG texture decoding | MIT / Public Domain |

## 3D Assets (`assets/`)
- Existing `ASSET_CATALOG.md` and `CREDITS.md` in the repository root list the exact model origins and CC0/permissive sources used for weapons, supplies, vehicles, buildings, and animated character/zombie GLBs.
- **Audio:** All 46 runtime sound effects in `native/audio_engine.c` are **100% original procedurally synthesized PCM waveforms** generated locally at startup — zero copyrighted audio clips are bundled.

## Custom App Icon
- Original generated launcher icon resized into `android/res/mipmap-{mdpi..xxxhdpi}/ic_launcher.png`.
