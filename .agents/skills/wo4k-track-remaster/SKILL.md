---
name: wo4k-track-remaster
description: >-
  Remaster Wipeout 2097 (WO4K) tracks with offline Blender 5.1 Cycles OptiX
  8-bounce baked lighting, physically accurate runtime materials (metal, glass,
  wet asphalt), and strict <6.06 ms (165 FPS) performance discipline. Use this
  skill whenever the user asks to relight, remaster, bake, or tune a Wipeout
  track preset or fix runtime lighting/material/performance issues in wohr.dll.
---

# WO4K Track Remastering Skill (Technique & Vibes)

> **Where things live (since 2026-12-04).** Work in `tools/light-bake/` of this repository:
> `blender_bake_talons.py` (paths relative to the repository), `talons/presets/<X>/` (one folder
> per preset, playable as it is), `talons/base-nrace01.light` (the layout every bake starts from;
> never bake from `manifests/light/`, which holds the installed preset). Before installing a preset:
> `build\tools\wo4k-build.exe light-check <folder>`; after: `mingw32-make test-perf` (frame rate,
> on demand) and the full suite. Changes to `src/runtime/` reach every track: describe what the
> bake needs and why, and they go through review before a commit. See `tools/light-bake/README.md`.

A repeatable artistic and engineering workflow for transforming Wipeout 2097 tracks into high-contrast, physically grounded modern remasters while respecting the original artists' vision and locking 165 FPS (`< 6.06 ms`/frame) at 4K MSAA4x.

---

## 1. The Vibes (Art Direction Principles)

1. **Kill flat, muddy ambient — sculpt with darkness first.**
   - Keep `shadow_floor` ultra-low (`0.005–0.012`) and tinted slightly to the environment's true night/sky color (cold cobalt-indigo for night, never muddy brown-grey).
   - Darkness is not empty; it frames light. Unlit walls, upper trusses, and distant architecture should fall into readable silhouettes so lit elements pop.
2. **Create a kinetic dance of light and shadow on the track.**
   - Avoid uniform flat light tubes along the entire road. Use **tightly focused cones** (`50°–70°` spread) or **rhythmic discrete bays** with deep shadow troughs between them so speed is felt through alternating pools of light and shadow.
   - Put primary luminance **on the racing surface** ("the assembly line"); let walls and ceilings live off real fixtures, bounced light, moonlight/sunlight shafts, and dramatic architectural accents.
3. **Commit to a coherent warm-vs-cool color story.**
   - Anchor the palette in the track's real setting and drawn textures (e.g., cold Canadian midnight moon + surgical cool-white overhead metal-halide bays + warm high-pressure sodium wall strips `S18/S19` + glowing billboards; or molten crimson furnace coves vs silver-blue moonlit glass tunnels).
   - Use **portal transitions** (entering/exiting tunnels, bridges, viaducts) to create unforgettable mood shifts (`env` smooth fade over ~4 path segments at mouths/exits).
4. **Physical material honesty — respect conductors vs dielectrics vs emissives.**
   - **Rough brushed metal (ships, engines, rails):** Conductors tint reflections by their own albedo (`texture × gleam->color`). **Never** add unmodulated white `gleam->specular` over dark engine parts — that reads as shiny leather/vinyl. Dark engine components must stay deep dark except for crisp metallic edge highlights.
   - **Glass panels over emissive screens (billboards + `S`/`C`/`F` sign):** Real backlit displays emit light *and* have a dielectric glass front pane. Always pair emissive screen faces (including untextured advert side bars!) with Fresnel environment reflection (`SCENE_MIRROR_TAG`) + crisp clear-coat specular streaks (`SCENE_COAT_TAG`).
   - **Wet / damp track surfaces:** Calibrate `rt_track_wet`, `rt_track_dry`, `rt_track_rough`, and `rt_track_expose` so the road mirrors real baked fixtures, boards, and glowing walls without washing out track markings.
5. **Respect original assets & the mod's texture priority.**
   - Never edit game geometry, UVs, palettes, textures, `manifests/*`, or save files (`CONFIG.DAT`, `SAVEGAME.BIN`, `Wipeout2097.ini`).
   - Always resolve textures in the mod's strict priority order:
     **`assets/auth` → `assets/hd` → `assets/sd` (debanded) → native WAD/PS1 fallback**.

---

## 2. The Technical Workflow

### Step 1 — Isolate the Trial Preset
Work in a dedicated trial folder (e.g. `trial-<track>/preset-<X>/`) containing:
- `lighting.yaml` (launched via `WO4K_LIGHTING_YAML` in `play-preset-<X>.cmd`)
- `lights.txt` (**MUST use LF `\n` line endings** — verify `b'\r' not in bytes`)
- `materials.txt` (and any track-specific marker files)
- `light/<track>.{light,png,-over.png}`

### Step 2 — Offline 8-Bounce Path-Traced Bake (Blender 5.1 Cycles OptiX)
1. **Extract 1:1 exact geometry:** Parse `TRACK.WAD` (`track.trv`, `track.trf`, `scene.prm`) and the base `manifests/light/<track>.light` (`LbPatch` rectangles).
2. **Build three meshes:**
   - `Bake_Atlas`: Exact 1:1 `LbPatch` faces oriented toward the road via BVH, carrying both `UVMap_Tex` (material sampling) and `UVMap_Bake` (`2×` atlas, e.g. `4096×2048`, exact pixel-center UVs matching `scene_lightmap.c`).
   - `World_Extra`: Unpatched trim/grates/trusses with real alpha-cutout transparency (`Transparent BSDF`) so overhead grates cast razor-sharp moon/sun shadows.
   - `World_Signs`: Non-caster glowing billboards and ceiling lightboxes.
3. **Place physically motivated lights in separated collections:**
   - `Lights_Main`: Sun/Moon (`SUN` with tight angular size `0.6°` for crisp shadows), rhythmic/focused overhead track `AREA` bays, and roof-grate moonlight shafts positioned *above* alpha-masked tunnel roofs.
   - `Lights_Fire` / `Lights_Ice` (only when a preset uses glowing cove accents): Clamped via Cycles `Light Path -> Ray Length -> Smoothstep` so local glows never muddy distant sections.
   - Export dynamic `LbLight` entries (`hung=0` fixtures, `hung=4/6` local lights) into `<track>.light` so moving ships, fans, cameras, and sprites match the baked world seamlessly.
4. **Bake & encode cleanly:**
   - Pass 1: Total irradiance (`160 spp`, `8 bounces`, OptiX denoiser).
   - Pass 2/3 (optional over-glow): Emissive-accent-only passes for `<track>-over.png` (screen-blend over dark concrete; always zero out road patches).
   - Post-process every patch with patch-local smoothing, unused-triangle fill, 2-pixel clamp border padding, and 4×4 Bayer ordered dithering before 8-bit PNG encoding (`x = E / (1 + E)`, `raw = x^(1/2.2)`).

### Step 3 — Visual Verification Before Launching the Game
Always render both:
1. **Cycles PBR preview shots** covering the hero straight, tunnel mouths/exits, connecting tunnels, boards, and ceiling fixtures.
2. **Engine-simulation verification (`00_baked_engine_sim.png`):** Load *only* the exported `<track>.png` + `<track>-over.png` and decode them with `wohr.dll`'s exact `lb_film` + screen-blend math. Verify zero UV flips, black seams, banding, or clamped highlights before testing live.

### Step 4 — Runtime Engine Audit & Dynamic-Object Parity (`wohr.dll`)
When adding or tuning runtime features in `wo-beta-mod/src/runtime/`:
- **Dynamic object parity:** Verify *every* non-lightmapped object gets baked lighting:
  - Static non-lightmapped scenery (`lb_vertex` in `light_bake.c` using `lb_sets_now`, never `lm_sets` before it is assigned).
  - Billboard untextured side bars (`v_bar` on `ref->is_sign`, `s == sets - 1`): preserve exact `billboard-layout.json` edge RGB verbatim and guard `lb_screens()` against overwriting them.
  - `S`/`C`/`F` sign (`SROID.PRM`, `screen`) and start gantry (`light1`): never early-return unlit `m->rest` in `rt_light_ship_entry()`; pass original unlit `src_v` into `prop_screens()` so lamps & sign faces stay bright while support arches/bezels are lit.
  - Sprites/pillars (`lb_sprites_light`), fans/cameras (`prop_metal_draw`), and ships (`ship_metal.c` + `ship_scenery_colours`).
- **D3DIM 4096-vertex hard limit:** Never let any ExecuteBuffer exceed 4096 post-clip vertices (`BLOOM_POINTS <= 3840`, `point_cap <= 3900`, `tl_make` hard-clamped `<= 4096`, `D3DPROCESSVERTICES.dwCount = m->n`). Confirm `tl_failed 0` in live logs.

---

## 3. Performance Budget Discipline (`< 6.06 ms` / 165 FPS at 4K MSAA4x)

Always inspect the latest `wo-beta-mod/logs/play-*.ok.log` for `refresh_render_fps_milli`, `profile_work_mean_us`, `profile_execute_mean_us`, `profile_cost_max_us`, `profile_cost_over`, `distance_execute_buffers`, `bloom_probe_emits`, and `tl_failed`:

1. **Coalesce scenery overlays into the opaque-grouped pass (`half = 0`)**:
   - Any per-scenery overlay (like `SCENE_REDMAP_TAG` / `KIND_REDMAP`) MUST have a `layer_rank[]` entry so `group_layers()` batches it into **one draw per texture page** instead of exploding ExecuteBuffers and per-object state switches in `half = 1`.
   - **Prune per face** at load time: omit every face whose over-glow peak is `<= 0.055f` so dark backs of pipes/ceilings generate zero 4K MSAA4x pixel overdraw.
2. **Keep runtime lightmaps `2048×1024` (`texfine <= 1.15`)**:
   - Keeping `scene_light_texels <= 2,000,000` halves 4K MSAA4x VRAM texture bandwidth (`32 MB → 16 MB`) while keeping the full `4096×2048` baked PNG source.
3. **Keep bloom lean (`bloom.c` & `shadow_patch.c`)**:
   - `BLOOM_PER=8` (`80×60`), `BLOOM_COPY=4` (`256×256` copy surface), **4 render-target passes** (`EMITS+KEPT`, `ACROSS`, `DOWN`, `SOFT`), and cap dynamic `glow_triangles` (`top >= 48`, `glow_nows < 256`) so `bloom_probe_emits` stays `~180–260`.
4. **Cache dynamic light lookups (`lb_near_lights`)**:
   - Pre-filter dynamic lights into a compact index list at load time and use a spatial cache (`d < 110` units) so stationary props cost `0 ms` after frame 1.
5. **Fade distant multi-layer reflections cleanly (`track_reflect.c`)**:
   - Smoothly fade secondary reflection layers (`mirror2`/`cloud`/`gloss`) and ultra-far scenery gloss before dropping them in `ref_layers`/`ref_scene_draw` so open caverns never waste 5× 4K overdraw on distant 4-pixel strips.

---

## 4. Build, Test & Atomic Install Checklist

1. Build to staging path:
   `mingw32-make RUNTIME_DLL=build/next/wohr.dll RUNTIME_MAP=build/next/wohr.map build/next/wohr.dll` (must compile with **zero warnings** under `-Wall -Wextra -Werror`).
2. Run full automated suite:
   `mingw32-make -k -j8 test` (must exit `0` with 100% pass).
3. Atomically install (never leave `runtime/wohr.dll` missing):
   Copy `build/next/wohr.dll` → `runtime/wohr.new`, then move `runtime/wohr.new` → `runtime/wohr.dll` (and update `runtime/wohr.map`), verify hash match.
4. Confirm `git status -s manifests wobble` is empty and all `lights.txt` files are LF-only.
