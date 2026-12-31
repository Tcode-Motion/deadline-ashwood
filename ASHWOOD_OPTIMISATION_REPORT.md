# ASHWOOD_OPTIMISATION_REPORT.md

**Target Hardware:** 13th Gen Intel Core i5-1334U (10C/12T), Intel Iris Xe integrated graphics (unified shared memory, driver `32.0.101.7076`), 15.65 GB RAM, Windows 11.

## Measured Footprint (`v0.4.0`)

| Metric | Measured Value | Budget (`LOW` / `MEDIUM`) | Status |
|---|---|---|---|
| **Executable (`ashwood3d.exe`)** | **`0.98 MB`** | — | Ultra-light |
| **3D Assets (`assets/`, 24 `.glb` files)** | **`4.00 MB`** | ≤ 100 MB | Well under budget |
| **Live Process RAM Working Set** | **`108.11 MB`** | ≤ 512 MB / ≤ 900 MB | **4.7× under LOW cap!** |
| **Hardware Depth Format** | Reverse-Z `D32_FLOAT` (`R32_TYPELESS`) | `D32_FLOAT` | Optimal precision |
| **Swapchain** | Flip-discard `B8G8R8A8_UNORM` + `SRGB` RTV | Flip-discard | Zero-copy present |
| **Textures** | Embedded PNG with D3D11 linear mipmaps (`GenerateMips`) | Mipmapped | Reduces Iris Xe aliasing/bandwidth |
| **Procedural World Props** | GPU-instanced (`DrawIndexedInstanced`, ≤ 6 draws) | ≤ 150 draws | Minimal CPU submit overhead |
| **Max Zombies** | `36` live (including Boss cap) | 24–48 live | Safe for i5-1334U |

## Active Optimisations
1. **Shared CC0 low-poly `.glb` assets** (24 models, ~4.0 MB total on disk) — zero duplicate texture bloat.
2. **D3D11 hardware mipmapping** (`D3D11_RESOURCE_MISC_GENERATE_MIPS`) on every embedded GLB texture.
3. **In-place `swap_remove` compaction** (`src/sim.blood`) — zero per-frame `Vec` allocations.
4. **Reverse-Z `D32_FLOAT` depth buffer + back-face culling** — prevents Z-fighting and overdraw.
5. **Batched GPU instancing** for ground, roads, trees, tracers, and particles.
6. **Procedural dusk sky dome** drawn in 1 fullscreen triangle (3 vertices, zero texture fetches).
