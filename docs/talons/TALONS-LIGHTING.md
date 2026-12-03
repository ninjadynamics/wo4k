# Talon's Reach lighting: design and technical notes

> **Status (2026-12-04).** Talon's now ships Preset Z, baked offline in Blender (see
> `TALONS-REMASTER-SUMMARY.md` and `tools/light-bake/README.md`). These notes describe the art
> direction and the game's own bake as tuned before it; that trial is kept in
> `tools/light-bake/talons/trial-furnace/`. Paths below under `trial-talons\` were the trial
> folder beside the repository: its tools now live in `tools/light-bake/`, its shots in
> `build/light-shots/`.

Design direction and technical reference for the relight of **Talon's Reach** (track 1,
`[nrace01] talons_reach`) in the Wipeout 2097 PC mod. It covers the look being aimed for, how the
lighting system works, its settings, what has been decided, and known pitfalls.

---

## 1. The vibe

Talon's Reach is an **industrial plant at night**. In the user's words:

> "The track is an industrial setting. In industry you get ultra bright white no-bullshit lights
> focused on things that matter and who-gives-a-fuck darkness in things that don't. The track is the
> assembly line, it needs that brightness. The sides don't matter, so darkness takes over and only
> the red from the furnace and the cold from the night illuminate the surroundings! That's what we're
> going for here, not this muddy look!"

What that means for each element:

| Element | Wanted look |
|---|---|
| **The road** (the assembly line) | Bright, clean white light from two overhead strips, one centred on each half of the road. Just enough reaches the rails at the edges. |
| **Fixtures** (ceiling panels, wall strips) | "Ultra bright blinding light (operating room)". The fixture textures themselves glow white: "all physical light sources must glow", "anything gray should glow white". |
| **The sides, walls, ceilings** | Dark. Lit only by the furnace red and the cold night (moon and sky). |
| **The furnace** | A deep red glow rising from beneath, along the outer track edges, except in stretches the user marked clear. |
| **Coolant pipes** | Intense icy blue on the ceiling pipes, "full of coolant, so it's more local than the furnace in terms of spreading downwards". |
| **Pipe/pillar sprites** | Red only at their foot, fading to their own colour upward. None in furnace-clear stretches. |
| **Moon** | Cold, bright full moon. It comes through openings and the tunnel's meshed panels, which should cast meshed shadows. |
| **Night sky** | A faint cold-blue ambient on everything, so dark parts aren't pure black. |
| **Floodlight rhythm along the lap** | 100% at the starting grid, easing down to 33% at the connecting tunnel's mouth, 33% through the tunnel, then ramping back to 100% by the grid. |

What the user rejects:
- **Muddy, grey, flat light.**
- **Tuning the whole image instead of individual lights.** A global exposure knob was tried and
  rejected: "I didn't want to tune the image, I wanted to tune individual light."
- **Changes too small to see.** The user tunes like "focus 13, strength 20,000" and expects every
  small step to be visible.

### Standing art direction (all tracks)

- **The painted vertex light is the brief.** Wipeout 2097 lives on hand-painted vertex colour. Real
  light may shape, shadow and round what the artists painted; it never replaces the colour story.
- **Target: ILM miniatures.** It should look like a photographed physical model under real light.
- **Never change assets or colours.** Only light, and how materials respond to it: no texture,
  geometry, UV or palette edits. If something can't be fixed without them, say so and park it.
- **Shader bloom stays off** unless asked.

---

## 2. Project constraints

- **Work in the trial folder only:** `C:\Users\bruno\Desktop\Wipeout\trial-talons`. The game reads
  `lights.txt` and `materials.txt` beside whichever yaml is loaded, and `play-trial.cmd` points the
  game at this folder's `lighting.yaml`. The normal game (`wo-beta-mod\manifests`) stays untouched
  until the user accepts.
- **`lights.txt` uses LF line endings.** Keep them LF (Python: `newline=''`).
- **Before each change, save the current `lights.txt` as `lights-before-<what>.txt`**, so the user
  has a one-line rollback.
- **Never leave `runtime\wohr.dll` missing;** the user may launch the game at any moment. Build
  beside it and rename into place (section 6).
- **Never add a new .exe or .dll** to the package.
- **Saves and settings must stay byte-identical:** `wo-beta-mod\wobble\CONFIG.DAT`, `SAVEGAME.BIN`,
  `Wipeout2097.ini`. The run script checks them.
- **Don't run the game while the user might be playing.** Check first that `Play` and
  `Wipeout2097` aren't running; the run script refuses if they are.
- **A running screensaver (Mystify) crashes game startup.** Stop it before a run
  (`Stop-Process -Name Mystify.scr`); never disable it in settings. The run script stops it.
- **Commit only when the user asks,** and run the full suite first: `mingw32-make -k -j8 test` in
  `wo-beta-mod`. Everything since commit 88ee7e3 is uncommitted.
- **Frame budget:** every frame under 6.06 ms (165 fps). Bake work happens at track load, so it is
  fine within reason; the bake currently takes about 6.5 s.

---

## 3. How the lighting works

Light is **baked when the track loads** by `wo-beta-mod/src/runtime/light_bake.c`. That file is
compiled into `runtime/wohr.dll` as a unity build through `render_patch.c`. The bake writes a
lightmap (texels about 76 world units, coarser far from the road) plus vertex colours for small
objects and sprites. Nothing is computed per frame except the runtime material and shine layer
(`rt_lighting.c`, set in `lighting.yaml`).

The bake reads three files beside the yaml:
- **`lights.txt`:** one section per track, the light settings. The header of the file documents the
  older keys.
- **`materials.txt`:** how materials respond (shine, metal).
- **`ice-marks.txt`:** where the coolant pipes are (section 4).

It also writes **`rig-placement.txt`**, which lists every path point and every light it placed, by
kind. Use it to check placement.

### The steps of one bake, in order

1. **Fixtures.** Drawn lamps are found by texture: `lamp S19 33 70` means texels of texture S19
   brighter than 70 emit light, at power 33. Talon's uses S16 (ceiling panels), S18 and S19 (wall
   strips). `glow` makes a texture glow without casting light. `fixed 1` keeps fixtures at their
   listed strength.
2. **Rig lights are placed along the track path** (section 4): the white floodlight strips, the red
   furnace uplights along the outer road edges, and the coolant lights along marked pipes.
3. **The fit.** Floodlight strengths are solved so the road matches the artists' painted vertex
   light × `lift`. The moon is left out of this at night.
4. **After the fit,** fixtures are multiplied by `lampgain`, and floodlights by `hang` and by the
   lap profile `framp`. Because this happens after the fit, these knobs change exactly what they say.
5. **Trace.** For each texel, direct light from lamps and the moon is traced with shadows, plus a
   bounce. Shadow rays respect see-through textures (alpha), so meshes and grilles cast patterned
   shadows.
6. **Show.** The light becomes what you see, in this order:
   - **Film curve:** white point `LB_WHITE` 3.2 in linear light, gamma 2.4. Light above about 1.0
     is compressed hard.
   - **Painted hue:** the result follows the painted colour (`follow 0.75`).
   - **Form layer:** reshapes light within a face (`form tint dim indoors`); it adds no light.
   - **Red furnace layer.**
   - **`rdim`:** dims every light except the red, but only on non-road faces. The road, the moon
     and the night sky are exempt.
   - **Night sky:** added on top (`nsky`, `ncover`).
   - **`lampwhite`:** fixture texels glow white last.
7. **Encode.** Each face's lightmap is stored relative to its corner colour (`texel = lit / (2 ×
   corner)`, corner at most 1), so the most a surface can show is 2× its texture.

Sprites (the pipe and pillar billboards) are lit separately: furnace red at the foot only (`rfoot`),
none in furnace-clear stretches, and coolant blue. The code is `lb_sprites_light` in
`light_bake.c` and `correct_billboards` in `sprite_patch.c`.

Runtime and image settings are in the trial `lighting.yaml`, Talon's section: `exposure 1.72`,
`gamma 0.90`, `rt_dynamic_sat: true`, track shine and so on. These are image or material settings,
not light, and are not used to fake lighting.

### Light kinds (`LbLight.hung`)

| hung | What | Set by |
|---|---|---|
| 0 | Drawn fixtures, found by texture | `lamp`, `glow`, `lampgain`, `lampwhite` |
| 3 | White floodlight strips over the road | `hang fsize fstrip fstrips focus framp rig` |
| 4 | Red furnace uplights along the outer road edges | `red rline rglow rdark rreach rnoise rfar rfarg rclear rdim rfoot` |
| 6 | Coolant (icy blue) along marked ceiling pipes | `ice ireach idown`, `ice-marks.txt` |

Kinds 1, 2 and 5 are other tracks' or unused here (`flood 0`).

---

## 4. The levers (Talon's section of `lights.txt`)

### Floodlights (the road)

| Key | Now | Meaning |
|---|---|---|
| `hang` | 7.5 | Strength, after the fit. |
| `focus` | 9 | Cone tightness, as cos^focus. Higher means narrower. At 9 the rails get about 18% of the light directly under a strip. |
| `fsize` | 650 | Source size in units. Bigger means softer shadows. Big sources get up to 6 shadow rays each in strip mode, against grain. |
| `fstrip` | 500 | Strip mode, with lights this many units apart, hanging straight down. 0 restores the old zigzag of side floodlights spaced by `rig`. |
| `fstrips` | 2 | 2 means one strip over the middle of each half of the road (from the road edges per section); 1 means a single centre strip. |
| `framp x z share` | two lines, 0.33 | Strength profile along the lap: 1.0 at path 0 (the grid) and at the lap's end, straight lines between the marks. The marks are the tunnel mouth (path 183) and exit (path 225). |
| `roadwhite` | (unset) | Road-only white point for the film curve. It lets floodlights burn the road past the normal knee. The user found `roadwhite 12` with `hang 15` "too much". |

### Fixtures

| Key | Now | Meaning |
|---|---|---|
| `lampgain` | 9.76 | Fixture light after the fit; 8× the original 1.22. |
| `lampwhite` | 1 | Fixture texels glow white. Keep it at 1: see trap 3 in section 5. |
| `lamp S16/S18/S19` | 33 / threshold | Power is fixed into the fit. Change `lampgain` instead (trap 2). |

### Furnace

| Key | Now | Meaning |
|---|---|---|
| `red` | 6000000 | Uplight strength. |
| `rline` | 400 | Uplight spacing. |
| `rglow` | 4 | Gain of the red glow. |
| `rdark` | 4 | How much the white light yields to the red on walls, so red over white doesn't turn pink. |
| `rreach` | 700 | How far the red reaches. |
| `rnoise` | 0.2 | Random variation in the uplights' reach. |
| `rfar`, `rfarg` | 3, 0.1 | A far, faint second glow: how far it reaches and how strong it is. |
| `rdim` | 0.8 | Dims non-red light on the sides. The road, moon and sky are exempt. |
| `rclear x z x z` | 4 stretches | No furnace from one point to the next, in race direction. |
| `rfoot` | 3 | Extra red at sprite feet. |

### Coolant

| Key | Now | Meaning |
|---|---|---|
| `ice` | 6000000 | Strength. |
| `ireach` | 450 | Reach. |
| `idown` | 0.25 | Share of the light that goes downward, so it stays local. |

`ice-marks.txt` gives the pipes as `run x z x z` (a path range), `spot x z`, or `fat x z x z` (a
segment). Coolant colour is fixed in code at (0.20, 0.52, 1.0), about 216°.

### Night

| Key | Now | Meaning |
|---|---|---|
| `moon r g b` | 0.30 0.40 0.62 | Moon colour, about 221°. **Keep r + g + b ≤ 1.5:** above that the bake treats the track as daytime. |
| `moongain` | 3.2 | Moon brightness without tripping day mode. |
| `cone` | 0.005 | The moon's angular size: small is crisp, as for a full moon. |
| `nsky r g b` | 0.012 0.018 0.034 | Night-sky ambient, added in display-linear light, exempt from `rdim`. |
| `ncover` | 0.35 | Share of the night sky that reaches covered places; open places get it all. |
| `sun_dir` | [0.84, 0.52, -0.12] | Moon direction, in `lighting.yaml` (at night the sun direction is the moon's). |

### Other keys in the section

`fixed form tint dim indoors paint raise follow sky horizon fill bounce lift throw` are the painted
light's base response. They were tuned before this work and have not changed during it.

---

## 5. Traps we already hit

1. **The film knee.** The road's light averages about 1.0, right at the knee, so more floodlight
   barely shows: `hang` ×2.6 gave +17% on the road. On the road, `roadwhite` is the lever that lets
   it go further. Elsewhere, raise the light at its source.
2. **Raising a fixture's `lamp` power turns the floodlights down,** because the fit compensates.
   Use `lampgain`, which applies after the fit.
3. **`lampwhite` above 1 made walls muddy and dark.** It raises each face's brightest texel, which
   crushes the precision and level of everything else on that face.
4. **Global exposure (`expose`) was rejected** as image tuning, and the code was removed. Tune
   sources instead.
5. **`rdim` used to dim the road and the moon.** Both are exempt now. Any new light is dimmed on the
   sides by `rdim` unless it is exempted the same way (see how the moon uses `lb_moon` in
   `lb_face_show`).
6. **Moon r + g + b above 1.5 switches the bake to daytime.** Use `moongain` instead.
7. **The light limit is `LB_LIGHTS` = 8000.** About 5,850 are used now. Red and coolant lights are
   placed after the floodlights, so a denser strip can silently starve them. Check the counts in
   the log (`light_red`, `light_ice`).
8. **Meshed moon shadows blur.** With texels of about 76 units, mesh holes become soft bands. Crisp
   mesh shadows would need a finer lightmap in that tunnel or a runtime moon shadow; that's a code
   project, not a setting.
9. **The moon mostly can't reach.** The track is largely roofed, so the moon only lights openings.
   `nsky`/`ncover` is the broad night ambient.
10. **Dynamic saturation is on** (`rt_dynamic_sat`, Purkinje): it desaturates dark faces down to
    0.66×. Red-lit dark walls may be greyed by it. Turning it off is untested; ask before changing it.
11. **Runs differ unless the camera is fixed.** Race positions vary from run to run, so compare only
    the free-camera poses, and use the numbers as well as your eyes.

---

## 6. Testing and building

### Coordinates

- Each game screenshot (`wo-beta-mod\screenshots\wo4k-*.png`) has a `Position` text chunk, for
  example `camera 39626, 934, -34800; free camera, heading 276, up -11`.
- **World x, z = −camera x, −camera z.** `lights.txt` (`rclear`, `framp`) and `ice-marks.txt` use
  world x, z.
- **The path:** main lap points 0–288, with the starting grid at 0 and race direction increasing;
  the branch is 289–321. All of them are in `rig-placement.txt`.
- **Landmarks:**

  | Place | Path point |
  |---|---|
  | Starting grid, then a long straight along x = −40000 | 0 |
  | Furnace stop near the Piranha advert | 17 |
  | Connecting tunnel mouth | 183 |
  | Connecting tunnel exit | 225 |

### A test bake with fixed cameras (Git Bash)

```sh
/c/Users/bruno/Desktop/Wipeout/trial-talons/tools/run-shots.sh my-label [some-lights.txt]
cd /c/Users/bruno/Desktop/Wipeout/trial-talons
python tools/sheet.py bright before-label my-label bright/compare.png   # labelled side-by-side, prints mean brightness per shot
python tools/road.py bright before-label my-label                       # road-area brightness, shots 1, 4, 6
```

- **What the script does:** it bakes with that lights file (then restores the real one), flies the
  free camera to six poses, takes one 4K shot per pose, quits, checks the saves, and prints the
  bake numbers.
- **Bake numbers:** `light_road_mean` is the road's average light × 1000 (about 958 now);
  `light_shown_mean` is the same for everything; `light_red`, `light_ice` and `light_hung` are light
  counts.
- **The six poses, in order:**
  1. Tunnel mouth
  2. Tunnel exit
  3. Piranha furnace edge
  4. Checkered stretch
  5. FSOL board on the road
  6. Ceiling panels by the blue arc board
- **Other poses:** set `POSES='x,y,z,heading,up;...'`, copied from screenshots, up to 8.
- **The hook:** `WO2097_FREECAM` lives in `free_camera.c` and is test-only; normal play ignores it.
- **Lights-only changes need no rebuild.**

### Code changes

Build beside the dll and rename it into place:

```sh
cd /c/Users/bruno/Desktop/Wipeout/wo-beta-mod
mingw32-make RUNTIME_DLL=build/next/wohr.dll RUNTIME_MAP=build/next/wohr.map build/next/wohr.dll
cp build/next/wohr.dll runtime/wohr.new && mv -f runtime/wohr.new runtime/wohr.dll
```

- **Where things are in `light_bake.c`:**

  | Function | What it does |
  |---|---|
  | `lb_rig` | Floodlight placement and strips |
  | `lb_flood_ramp` | The lap profile (`framp`) |
  | `lb_rig_red` | Furnace uplight placement |
  | `lb_rig_ice` | Coolant light placement |
  | `lb_geometry` | Each kind's beam shape |
  | `lb_straight` | Direct light and shadows |
  | `lb_film` / `lb_film_white` | The film curve |
  | `lb_face_show` | The show step: red, `rdim`, night sky, `lampwhite` |
  | `lb_sprites_light`, `lb_sprite_upper` | Sprites |

- **New settings:** add the field to `LbTrack` (line 17) and a parse line near the other `lb_is(w, ...)`
  lines.
- **Playing the trial:** `trial-talons\play-trial.cmd` starts the game with the trial's lighting.

---

## 7. Decided, and open

**Decided by the user:**
- Two white strips over the road halves, narrow enough to keep the sides dark, wide enough to
  just reach the rails. Soft shadows.
- The floodlight lap profile: 100% at the grid, 33% from the tunnel mouth to its exit, back to
  100% by the grid.
- The furnace-clear stretches (`rclear`), including the stop moved two path points back at the
  Piranha advert.
- Fixtures at 8× and glowing white; strips and other grey lamp parts glow white.
- Intense icy-blue coolant on the marked ceiling pipes, including the fat pipe along x ≈ 38.8k.
  The huge side tubes near (−14689, −95243) were scrapped.
- Red at sprite feet only, stronger than at first.
- A cold full moon at 3.2, and the night-sky ambient.

**Open:**
- Crisp meshed moon shadows in the tunnel (code: finer local lightmap or runtime shadow).
- Whether dynamic saturation should be off for this track.
- The overall balance of road brightness against side darkness, and how dark "dark" should be.
- Colour of the night: moon and sky hue against the furnace red.
- Coverage of the big fat pipe.
