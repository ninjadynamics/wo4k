# A Direct3D 11 renderer for WO4K

The game's only renderer since 2026-12-05: the game's own Direct3D 5, as
DDrawCompat ran it, is no longer drawn with, and `WO4K_RENDERER` is gone. A
PC without Direct3D 11 (feature level 10.0, Windows 10) is told so, and the
game ends. DDrawCompat's `ddraw.dll` is still the one the game loads: its
`DirectDrawCreate` is what this renderer takes the place of. (The sections
below describe the work as it was planned, beside the old renderer.)

## Why

Wipeout 2097 draws with DirectX 5's Direct3D: fixed function, no shaders,
the oldest device interface. DDrawCompat makes that run on a modern PC
(4K, MSAA, 10-bit colour, vsync), and everything the mod adds (lightmaps,
mirrors, puddles, bloom, metal) is built from execute-buffer rewriting,
texture tricks and extra passes. Real shaders need a renderer of our own.

## How the game draws today

- The game imports `DDRAW.dll!DirectDrawCreate` and `DirectDrawEnumerateA`
  (import table at RVA `0x7ce300`). `wobble\ddraw.dll` is DDrawCompat.
- `wohr.dll` is the game's WinMM import, loaded before the game's code runs.
  It patches game functions (`build/render_hooks.h`) and reads the game's
  DirectDraw/Direct3D objects from its globals (IDirectDraw `0xc8b50`,
  device `0xc8d10`, viewport `0xc8c88`, back buffer `0xabd24`, primary
  `0x8f8d8`, texture handles `0xc7910`). It never wraps the COM objects.
- Everything 3D and most 2D is drawn as execute buffers:
  `STATETRANSFORM`, `STATERENDER`, `PROCESSVERTICES` (TRANSFORM for the game's
  pre-lit `D3DLVERTEX` world buffers; COPY for the mod's `D3DTLVERTEX`),
  `TRIANGLE`, `EXIT`. The mod reuses `D3DLVERTEX.reserved` as an effect tag.
- Logical size is 640x480; DDrawCompat scales render targets and Blts to the
  display (anamorphic: the mod widens the projection inside 4:3).
- One frame of latency: the game's present flips, then executes the buffers
  queued for the next frame.

## The plan: our own DX5 front end, drawn with Direct3D 11

`wohr.dll` hands the game its own DirectDraw object (the two imports are
redirected in DllMain when the switch is on). The game and the mod keep
talking DX5 to it; it draws with Direct3D 11. So everything the mod already
does keeps working, and each effect can then move to a real shader on its own.

| Layer | What it does |
| --- | --- |
| `dx5_ddraw.c` | IDirectDraw, IDirectDrawSurface, palette and clipper objects with full vtables. Unused methods log once and fail politely. Surfaces: the primary chain (front, back), textures (RGB555 from the game, ARGB8888 from the mod, mip chains), render targets (bloom), Z buffer. Lock/Unlock on CPU memory, uploaded on Unlock; Blt/COLORFILL/KEYSRC on the GPU; Flip presents. |
| `dx5_d3d.c` | IDirect3D, IDirect3DDevice (v1), execute buffers, viewports, textures (handles per device), matrices, materials. |
| `dx5_exec.c` | The execute-buffer interpreter: keeps vertices, render state and transforms; turns triangles into batches. |
| `dx11_gpu.c` | The D3D11 device and flip-model swap chain (vsync, waitable), render targets at display size (MSAA 4x, 10-bit), state objects cached by key, HLSL compiled at load by `d3dcompiler_47.dll` from System32, texture uploads, batched draws, present, and frame capture to PNG for checks. |

DX5 fixed function becomes one shader family:

- TL vertices: screen x, y (logical 640x480) to clip space at display size;
  rhw kept for perspective-correct interpolation. Untransformed world
  vertices: world, view and projection matrices on the GPU.
- `TEXTUREMAPBLEND` MODULATE, MODULATEALPHA, COPY/DECAL; specular added;
  colour key as alpha test 128 (as DDrawCompat's `alphatest(128)`); alpha
  test GREATER ref; flat or Gouraud shading.
- Blend factors as D3D11 blend states, including DESTCOLOR, INVDESTCOLOR and
  SRCCOLOR (the mod's 2x modulate, screen and subtract-by-inversion recipes).
- Samplers: point, linear, linear-mip-linear, wrap and clamp, AF 16x.

## Milestones

1. **Foundation.** The switch and the import redirect; IDirectDraw,
   surfaces, palette and clipper; the D3D11 device, swap chain and present;
   2D Blts and COLORFILL; every unimplemented method logged. Done when the
   startup art and loading screens show.
2. **Direct3D.** Device, viewports, execute buffers, textures and handles,
   matrices; the interpreter and the fixed-function shaders. Done when menus
   and a race draw correctly at 640x480 logical.
3. **The mod's layers.** Render-target surfaces with their own devices
   (bloom), Blts from the scaled back buffer (water), mip chains, sub-rect
   locks (waterfall, adverts), page warming; DDrawCompat-only code
   (`early_submit.c`, `video_memory.c`) skipped. Done when every track
   matches DDrawCompat's picture, pose for pose.
4. **Output.** Display resolution, anamorphic widescreen, MSAA 4x, 10-bit,
   AF 16x, vsync and pacing, borderless, alt-tab, screenshots, F12 recorder.
   Done when `mingw32-make test-perf` passes where DDrawCompat does.
5. **Shaders.** Effects rewritten as shaders one at a time, each compared
   with what it replaces: bloom from an emission mask, then tone and the
   rest as decided.

## Rules

- The shipped mod must not change while this is off; `make test` passes.
- No new DLL or EXE: `d3d11.dll`, `dxgi.dll` and `d3dcompiler_47.dll` are
  Windows' own, loaded from System32.
- The runtime is freestanding 32-bit C (no C library); COM objects are C
  structs with vtables.

## Status and list (2026-12-04)

Done: the game runs start to finish on the DX5 front end over Direct3D 11; Talon's matches
DDrawCompat at eight fixed poses; 4x MSAA, 10-bit frame dithered to 8 bits, 16x anisotropy and the
w2097-hd sharpening are the renderer's own; the glow is a mip-chain bloom (0.43 ms at 4K). Talon's
holds 165 fps; uncapped it averages 306 fps (CPU 3.0 ms, GPU busy 2.5-3.5 ms a frame), but about a
tenth of frames pass 4.17 ms (the 240 fps target).

Measuring: WO4K_RENDERER_VSYNC=0 (present at once), WO4K_RENDERER_GPUBUSY=1 (GPU busy time a frame,
dx_gpu_busy_us), WO4K_RENDERER_MSAA=1|2|4, WO4K_GLOW=0|2 (none, every other frame),
WO4K_RENDERER_CAPTURE=<folder> with WO4K_RENDERER_EVERY=<presents> (the frame as presented, two in a
row), wobble\profile.txt "f" (logs\frames.bin, CPU a frame).

Loading (2026-12-04, both renderers): the load screen is the game's own, never changed or imitated
(the user: "don't change the loading screen ... load shit in the background and that's it").
- The level's setup (light bake, road mirror, page warming) used to run in the race's first frame:
  the screen froze about 0.8 s while the race's music played. Now refresh_reset (once the game has
  loaded the level, before its first race frame) runs it on a thread of its own
  (level_setup_behind_load_screen) while the game thread keeps making load screen frames exactly as
  the game's loader does between its steps (game 39790, loading_ui, game d070). DirectDraw use by
  the two never overlaps (level_guard in render_patch.c, taken in ui_hd_upload/ui_hd_release and
  around each load screen frame; the setup gets its turn first).
- The mirror needed a drawn sky; it is now taken from the level as loaded (backdrop_from_level:
  sky table 0x517de0, entry 1 on every track, its own points and faces), so the level is lit once.
- The mod's HD pages for the level (one of the loader's steps, 150 ms) let a load screen frame
  through between pages whenever a display refresh has passed (load_screen_breath).
- Pages are warmed eight per load screen frame during the setup; in this renderer big pages go to
  the GPU as they are written (made with their pixels, outside the lock).
- The bloom's shaders are compiled when the device is made (they cost 60 ms in the first race frame).
- After a one-off stall the game clock catches up at most three steps (no fast-forward).
- The music file is opened, played and asked about by a thread of its own (wohd.c music_run; the game
  is answered from what it last found and from what it was asked since): opening one held the game's
  thread 50-100 ms as the load screen ended. music_device_mode is logged when it changes.
- Talon's, this renderer: load screen frames through the whole setup (86-95 frames in ~0.55 s); worst
  gaps left: the game's own 345 ms before the load screen appears, about 80 ms in the loader's last
  step, first race frames up to ~30 ms.

Parity and fixes (2026-12-04, the goal: everything looks as in the old renderer, except the bloom):
- The viewport now reports a depth range of exactly 0..1, as DirectX 5 does: the mod's own transform pass
  (tl_patch.c, 8 threads, and everything that hangs off it: Gare's puddle mirror) never ran in this renderer.
- A copy from the back buffer read the front buffer (the flip chain's back has the front as its `top`, which
  only mip levels should follow: dx_picture_of): Gare's puddles showed the last frame's road.
- Puddle and wet-road ripple at a tenth in this renderer (the user's choice: the full one looked like a
  tsunami beside the rain drops); rain rings as they were.
- All eight tracks match the old renderer in race shots (Vostok, whose races diverge, in fixed views); the
  title and menus match; Alt-Tab is clean; the F12 recorder records (55 fps, as the old one).
- Screenshots come from the renderer's own frame (screenshot_source 3): nothing in front of the game is in them.
- With vsync on, a present that comes back at once (window hidden or covered) is held to the display's rate
  (it ran at 400 fps).
- Bloom shaders compiled when the device is made; the GPU busy timer leaves out the present pass (it still
  counts waits inside a frame: use Windows' GPU engine counter for the game, scratch gpucount.ps1).
- Talon's at 165 Hz: GPU 3D engine 42% (about 2.6 ms a frame; the old renderer 77%, 4.7 ms); CPU work mean
  2.2 ms, slowest 3.3 ms, none over 4.17 ms (old: 2.2 / 3.8 ms; its Execute 1.4 ms against 0.4 ms here).

To do, in order:
1. The other seven tracks against DDrawCompat (Gare's puddles and rain, Sagarmatha's ice,
   Valparaiso), menus, movies, Alt-Tab, the F12 recorder.
2. 240 fps: the mod's stacked road layers as single shader passes (GPU); the mod's CPU vertex
   transforms on the GPU (CPU).

Parked (the user's call, 2026-12-04): the engine glow's square still shows, blurred, around the
exhaust; it showed in the DDrawCompat glow too. To be solved, not now.
