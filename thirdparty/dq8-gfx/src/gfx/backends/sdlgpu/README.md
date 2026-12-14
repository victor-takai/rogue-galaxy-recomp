# SDL GPU renderer

Implements the GS backend with SDL3 GPU. Rogue Galaxy uses it by default
(`RG_GS=sw` picks the software rasterizer); the internal scale is the F1
menu's, or `RG_GS_SCALE=N` for a run.

| File | Responsibility |
| --- | --- |
| `sdlgpu_backend` | Draw dispatch, pipelines, and render-pass management |
| `sdlgpu_device` | SDL device, window, and GPU resource lifetime |
| `sdlgpu_targets` | Render targets, page ownership, feedback, and readback |
| `sdlgpu_textures` | Texture decoding, caching, and invalidation |
| `sdlgpu_regions.h` | Larger versions of the 2D art a sprite samples, for texture packs |
| `sdlgpu_display` | Display composition, and how the picture is fitted into the window |
| `sdlgpu_window` | Display options and the overlay hook the in-game menu (`src/ui`) draws through |
| `sdlgpu_input` | Keyboard and gamepad input, with remappable bindings and controller selection |
| `shaders` | GS drawing, native VU1 meshes (`gs_native.vert`), reinterpretation, local copies, 8-bit texture expansion, and display shaders (FSR 1, the side borders) |

Under the native pipeline it hosts the renderer in `../../native` and
presents its frame (`presentNativeFrame`).

See the [graphics guide](https://github.com/Sinan-Karakaya/DQ8-Recompiled/wiki/Graphics)
for synchronization rules and limitations, and the
[testing guide](https://github.com/Sinan-Karakaya/DQ8-Recompiled/wiki/Testing)
for the standalone renderer harness.
