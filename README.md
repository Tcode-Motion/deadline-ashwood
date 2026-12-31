# DEADLINE: ASHWOOD 3D

A lightweight, dual-platform (**Android + Windows**) third-person 3D zombie-apocalypse survival shooter built with **Blood**, **C17/C23**, **OpenGL ES 3.0** (Android), **Direct3D 11** (Windows), and **miniaudio**.

## Key Features
- **Open-World Chunk Streaming:** Infinite deterministic 5×5 chunk streaming with roads, intersections, ruined props, streetlamps, burning barrels, and a multi-story enterable Safe House (Ground → Stairs → 2nd Floor with open windows → Stairs → Rooftop).
- **7 Weapons + Free Fire-Style Switching:** `PST`, `SHT`, `SMG`, `AK`, `RPG`, `GRN`, and **`KTN` (Katana)** with snappy weapon draw delays, recoil, muzzle flash, true 3D camera crosshair raycast shooting, `2.2×` headshot crits, and hitmarker flashes.
- **Katana + All 12 Sun Breathing Forms:** Dedicated 2×6 selection menu (`1ST FORM: DANCE` → `12TH FORM: FLAME DANCE`), directional hit arcs, Sun Energy bar (`0–100`), per-form cooldowns, auto-cycle toggle, glowing 3D flame trails, and battle-cry/ignition SFX.
- **Zombie Variety & Destructible Vehicles:** 6 zombie classes (Walker, Slim Runner `2.05m`, Heavy Brute `2.85m`, Colossal Boss Juggernaut `3.75m`, Crawler `0.98m`, Acid Spitter `1.98m`) + independent free-roaming Survivor NPCs. Zombies smash, damage, and **explode occupied cars**, ejecting the player so vehicles are never safe hiding spots.
- **Exact 2-Hour Day-Night Cycle:** 1 real-world hour of daylight (`06:00 → 18:00`) + 1 real-world hour of night (`18:00 → 06:00`) with a persistent multi-day counter (`DAY 1`, `DAY 2`, …), pause-safe clock, glowing night streetlamps, and a player tactical flashlight beam.
- **46 Synthesized Sound Effects:** Powered by `miniaudio.h` (guns, reloads, explosions, zombie groans/roars, footsteps, Katana swings/hits, sheathe *shing!*, Sun Breathing ignition, breath-in, vocal chant, car smash, and ambient wind).
- **Survival Conditions, Objectives & Atomic Saves:** Health, Armor, Hunger, Thirst (starvation/dehydration slows energy regen with HUD warnings), live `OBJ` objectives with cash rewards, `HOME` Armory Shop, Big Tap-to-Pin Map with Auto-Run, and versioned atomic local save (`ashwood_save.bin`).

## Supported Platforms & Verified Testing
| Platform | Renderer | Verified Hardware | Status |
|---|---|---|---|
| **Android (`arm64-v8a`)** | OpenGL ES 3.0 | Vivo T3 Lite 5G (`V2356`, Android 16, Mali-G57 MC2, 5.5 GB RAM) | **`56.5–60.0 FPS`**, `~103 MB` PSS RAM, `0` crashes |
| **Windows (`x64`)** | Direct3D 11 | Intel Core i5-1334U / Iris Xe / 16 GB RAM | `blood check .` ok, `blood test .` `7/7` passed |

## Quick Build
See [BUILDING.md](BUILDING.md) for full Windows and Android build instructions.

## Documentation
- [Architecture](docs/ARCHITECTURE.md)
- [Gameplay Guide](docs/GAMEPLAY.md)
- [Controls](docs/CONTROLS.md)
- [Asset Credits & Licenses](docs/ASSET_CREDITS.md)
- [Known Issues](docs/KNOWN_ISSUES.md)
- [Android Diagnostics](testing/android/DEVICE_DIAGNOSTICS.md)
- [Iteration History](testing/android/ITERATION_HISTORY.md)

## License
Original source code is licensed under the [MIT License](LICENSE). Third-party headers and 3D assets retain their respective licenses documented in [docs/ASSET_CREDITS.md](docs/ASSET_CREDITS.md).
