<div align="center">

![DEADLINE: ASHWOOD 3D Banner](docs/social_preview.png)

# DEADLINE: ASHWOOD 3D

**A lightweight, open-source 3D zombie-apocalypse survival shooter for Android & Windows.**  
Built with **Blood**, **C17/C23**, **OpenGL ES 3.0**, **Direct3D 11**, and **miniaudio**.

[![Release v1.0.0](https://img.shields.io/badge/release-v1.0.0-orange?style=for-the-badge)](https://github.com/Tcode-Motion/deadline-ashwood/releases/tag/v1.0.0)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg?style=for-the-badge)](LICENSE)
[![Android arm64](https://img.shields.io/badge/Android-5.41%20MB%20APK-3DDC84?style=for-the-badge&logo=android&logoColor=white)](https://github.com/Tcode-Motion/deadline-ashwood/releases/download/v1.0.0/deadline-ashwood-release.apk)
[![Windows x64](https://img.shields.io/badge/Windows-1.03%20MB%20EXE-0078D6?style=for-the-badge&logo=windows&logoColor=white)](https://github.com/Tcode-Motion/deadline-ashwood/releases/download/v1.0.0/deadline-ashwood-release.exe)

---

### Download Now

| Platform | Download | Size | Target |
|---|---|---|---|
| **Android (APK)** | [**Download `deadline-ashwood-release.apk`**](https://github.com/Tcode-Motion/deadline-ashwood/releases/download/v1.0.0/deadline-ashwood-release.apk) | **5.41 MB** | Android 9+ (`arm64-v8a`, OpenGL ES 3.0) |
| **Windows (EXE)** | [**Download `deadline-ashwood-release.exe`**](https://github.com/Tcode-Motion/deadline-ashwood/releases/download/v1.0.0/deadline-ashwood-release.exe) | **1.03 MB** | Windows 10/11 (`x64`, Direct3D 11) |

[All Releases](https://github.com/Tcode-Motion/deadline-ashwood/releases) · [Gameplay Guide](docs/GAMEPLAY.md) · [Controls](docs/CONTROLS.md) · [Build from Source](BUILDING.md)

</div>

---

## Screenshots

### PC Version (Windows Direct3D 11)

| Ashwood Town (PC) | Combat & Survival HUD (PC) |
|---|---|
| ![PC Town](screenshots/shot_0.png) | ![PC Combat](screenshots/shot_1.png) |

### Mobile Version (Android OpenGL ES 3.0 — Vivo T3 Lite 5G)

| Morning (`06:36`) & Combat | Clear Daylight (`10:37`) |
|---|---|
| ![Morning Gameplay](testing/android/screenshots/iter2/01_morning.png) | ![Noon Daylight](testing/android/screenshots/iter2/03_noon.png) |

| Dusk & Night Streetlamps (`18:38`) | Armory Shop (`HOME`) |
|---|---|
| ![Dusk Streetlamp](testing/android/screenshots/iter2/05_night.png) | ![Armory Shop](testing/android/screenshots/iter1/05_shop.png) |

| Vehicles & Town Street | Real-World Streamed Map |
|---|---|
| ![Vehicles](testing/android/screenshots/iter2/02_vehicle.png) | ![Big Map](testing/android/screenshots/iter0/04_map.png) |

---

## Features

- **7 Weapons + Free Fire-Style Switching:** `PST`, `SHT`, `SMG`, `AK`, `RPG`, `GRN`, and **`KTN` (Katana)** with snappy draw delays (`0.22s–0.38s`), true 3D camera crosshair raycast shooting, `2.2×` red headshot crits, recoil, muzzle flash, and hitmarker confirmation.
- **Katana + All 12 Sun Breathing Forms:** Dedicated 2×6 form selection menu (`1ST FORM: DANCE` → `12TH FORM: FLAME DANCE`), directional hit arcs, Sun Energy (`0–100`), per-form cooldowns, auto-cycle toggle, glowing 3D flame trails, and katana/vocal-chant audio.
- **Open-World Chunk Streaming:** Infinite deterministic 5×5 chunk streaming with roads, ruined props, burning barrels, night-glowing streetlamps, and a multi-story enterable Safe House (Ground → Stairs → 2nd Floor → Rooftop).
- **6 Zombie Classes & Destructible Vehicles:** Walker, Slim Runner (`2.05m`), Heavy Brute (`2.85m`), Colossal Boss Juggernaut (`3.75m`), Crawler (`0.98m`), and Acid Spitter (`1.98m`) + free-roaming Survivor NPCs. Zombies smash and **explode occupied cars**, ejecting the player so vehicles are never safe hiding spots.
- **Exact 2-Hour Day-Night Cycle:** **1 real hour Day** (`06:00 → 18:00`) + **1 real hour Night** (`18:00 → 06:00`) with a persistent multi-day counter (`DAY 1`, `DAY 2`, …), pause-safe clock, and tactical night flashlight cone.
- **46 Procedurally Synthesized SFX:** Zero bloated audio files — powered by `miniaudio.h` (guns, reloads, explosions, Katana swings/hits, sheathe *shing!*, Sun Breathing ignition, car smash, footsteps, zombie roars, and wind ambience).
- **Survival Conditions, Objectives & Atomic Saves:** Health, Armor, Hunger, Thirst (starvation/dehydration slows energy regen with HUD warnings), live `OBJ` objectives with cash rewards, and atomic `.tmp → rename` save persistence (`ashwood_save.bin`).

---

## Verified Performance (Vivo T3 Lite 5G)

| Metric | Measured Value |
|---|---|
| **Device** | `vivo V2356` (MediaTek Dimensity 6300 / Mali-G57 MC2 / Android 16) |
| **Frame Rate** | **`53.4 – 60.0 FPS`** (`16.6 – 18.7 ms` frame time) |
| **RAM (Launch / Active 3D)** | **`35.3 MB`** / **`100.8 MB`** PSS (~1.8% of 5.5 GB RAM) |
| **APK Size** | **`5.41 MB`** (`28` GLB models + `46` SFX included) |
| **Crashes / ANRs** | **`0`** |

---

## Quick Start

### Android
1. Download [`deadline-ashwood-release.apk`](https://github.com/Tcode-Motion/deadline-ashwood/releases/download/v1.0.0/deadline-ashwood-release.apk).
2. Allow **Install from unknown sources** and install.
3. Launch **DEADLINE: ASHWOOD** and tap **PLAY**.

### Windows
1. Download [`deadline-ashwood-release.exe`](https://github.com/Tcode-Motion/deadline-ashwood/releases/download/v1.0.0/deadline-ashwood-release.exe).
2. Run directly on Windows 10/11 (no dedicated GPU required — verified on Intel Iris Xe).

---

<details>
<summary><b>12 Sun Breathing Forms (Click to expand)</b></summary>

| # | Form | Type | Cost / CD |
|---|---|---|---|
| 1 | Dance | Arc Slash | `12E` / `1.2s` |
| 2 | Clear Blue Sky | 360° Ring | `18E` / `1.8s` |
| 3 | Raging Sun | Dual Cross | `22E` / `2.2s` |
| 4 | Burning Bones | Spiral Wall | `20E` / `2.0s` |
| 5 | Setting Sun Trans. | High Cleave | `24E` / `2.4s` |
| 6 | Solar Heat Haze | Dash Lunge | `20E` / `2.0s` |
| 7 | Beneficent Radiance | Flame Pillar | `26E` / `2.6s` |
| 8 | Sunflower Thrust | Pierce Spear | `28E` / `2.8s` |
| 9 | Dragon Sun Halo | Dragon Halo | `36E` / `4.0s` |
| 10 | Fire Wheel | Fire Wheel | `26E` / `2.6s` |
| 11 | Fake Rainbow | Evade Flash | `16E` / `1.6s` |
| 12 | Flame Dance | Twin Finisher | `42E` / `5.5s` |

</details>

---

## Documentation

| Document | Contents |
|---|---|
| [BUILDING.md](BUILDING.md) | Reproducible Windows & Android build instructions |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | Blood + C native architecture & Mali-G57 fixes |
| [docs/GAMEPLAY.md](docs/GAMEPLAY.md) | Survival, Sun Breathing, vehicles & 2h day-night cycle |
| [docs/CONTROLS.md](docs/CONTROLS.md) | Complete Android touch & Windows keyboard/mouse layout |
| [docs/ASSET_CREDITS.md](docs/ASSET_CREDITS.md) | Third-party headers & asset licensing |
| [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md) | Honest limitations & roadmap |
| [testing/android/DEVICE_DIAGNOSTICS.md](testing/android/DEVICE_DIAGNOSTICS.md) | Real-device metrics & root-cause bug audit |
| [testing/android/ITERATION_HISTORY.md](testing/android/ITERATION_HISTORY.md) | Play → fix → rebuild iteration log |

---

## License

Original source code is licensed under the **[MIT License](LICENSE)**. Third-party headers and assets remain under their own respective licenses documented in [docs/ASSET_CREDITS.md](docs/ASSET_CREDITS.md).
