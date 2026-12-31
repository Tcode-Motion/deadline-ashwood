# ASSET_CATALOG.md — DEADLINE: ASHWOOD 3D

Every 3D model and library in `ashwood3d/` is verified **CC0 1.0 Universal**, **MIT**, or **MIT-0 / Public Domain**, permitting free modification, commercial use, and redistribution.

## Single-Header Native Libraries (`native/third_party/`)

| File | Library | Author | License | Source URL |
|---|---|---|---|---|
| `cgltf.h` | cgltf (glTF 2.0 loader) | Johannes Kuhlmann (`jkuhlmann`) | MIT | https://raw.githubusercontent.com/jkuhlmann/cgltf/master/cgltf.h |
| `stb_image.h` | stb_image (PNG/JPEG decoder) | Sean Barrett (`nothings`) | Public Domain / MIT | https://raw.githubusercontent.com/nothings/stb/master/stb_image.h |
| `miniaudio.h` | miniaudio (WASAPI 3D spatial audio) | David Reid (`mackron`) | Public Domain / MIT-0 | https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h |

## Characters (`assets/characters/`)

| File | Model | Source Repo | License | Rig / Anims |
|---|---|---|---|---|
| `hero.glb` (361.5 KB) | `blocky_01_hero.glb` | [Vuena/free-game-assets-mega-starter-cc0](https://github.com/Vuena/free-game-assets-mega-starter-cc0) | CC0-1.0 | Skinned (10 clips: idle, walk, run, jump, fall, wave, punch, death, cheer, dance) + embedded PNG textures |

## Zombies (`assets/zombies/`)

| File | Model | Source Repo | License | Rig / Anims |
|---|---|---|---|---|
| `walker.glb` (336.2 KB) | `blocky_09_zombie.glb` | Vuena/free-game-assets-mega-starter-cc0 | CC0-1.0 | Skinned (10 clips) + embedded PNG textures |
| `runner.glb` (580.7 KB) | `monster_10_skeleton.glb` | Vuena/free-game-assets-mega-starter-cc0 | CC0-1.0 | Skinned (12 clips: idle, walk, run, jump, fall, wave, attack_1, attack_2, hit, death, roar, spawn) |
| `brute.glb` (401.6 KB) | `monster_01_pumpkinhead.glb` | Vuena/free-game-assets-mega-starter-cc0 | CC0-1.0 | Skinned (12 clips; also scaled up for Juggernaut Boss) |

## Vehicles (`assets/vehicles/`)

| File | Model | Source Repo | License | Notes |
|---|---|---|---|---|
| `police_car.glb` (293.4 KB) | `police_classic.glb` | Vuena/free-game-assets-mega-starter-cc0 | CC0-1.0 | 5 meshes + embedded PNG textures |
| `sedan.glb` (317.7 KB) | `muscle_blue.glb` | Vuena/free-game-assets-mega-starter-cc0 | CC0-1.0 | 5 meshes + embedded PNG textures |
| `fire_truck.glb` (330.2 KB) | `fire_red.glb` | Vuena/free-game-assets-mega-starter-cc0 | CC0-1.0 | 5 meshes + embedded PNG textures |
| `heavy_truck.glb` (399.8 KB) | `monster_orange.glb` | Vuena/free-game-assets-mega-starter-cc0 | CC0-1.0 | 5 meshes + embedded PNG textures |

## Environment & City Buildings (`assets/environment/`)

All 14 buildings/furniture from [kayquer/kit-cidade-lowpoly](https://github.com/kayquer/kit-cidade-lowpoly) (**CC0-1.0**), plus 2 horror props from `Vuena/free-game-assets-mega-starter-cc0` (**CC0-1.0**):

| File | Original Asset | Size |
|---|---|---|
| `hospital.glb` | `models/publicos/hospital.glb` | 76.7 KB |
| `gas_station.glb` | `models/comercial/posto_combustivel.glb` | 86.5 KB |
| `market.glb` | `models/comercial/mercado.glb` | 36.4 KB |
| `corner_shop.glb` | `models/comercial/loja_esquina.glb` | 46.0 KB |
| `tower.glb` | `models/comercial/predio_misto.glb` | 85.7 KB |
| `bank.glb` | `models/comercial/banco.glb` | 45.0 KB |
| `hotel.glb` | `models/comercial/hotel.glb` | 61.8 KB |
| `town_hall.glb` | `models/publicos/prefeitura.glb` | 74.5 KB |
| `school.glb` | `models/publicos/escola.glb` | 81.9 KB |
| `garage.glb` | `models/industrial/oficina.glb` | 65.0 KB |
| `house_large.glb` | `models/residencial/casa_sobrado.glb` | 84.7 KB |
| `house.glb` | `models/residencial/casa_media.glb` | 75.4 KB |
| `streetlamp.glb` | `models/mobiliario/poste_luz.glb` | 15.7 KB |
| `bench.glb` | `models/mobiliario/banco_praca.glb` | 25.7 KB |
| `barrel.glb` | `PSX-Horror/.../px_barrel.glb` | 100.5 KB |
| `crate.glb` | `PSX-Horror/.../px_crate_wood.glb` | 101.0 KB |

**Total downloaded 3D assets:** 24 `.glb` files (~4.0 MB on disk).
