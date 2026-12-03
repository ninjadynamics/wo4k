# Offline light bakes (Talon's Reach)

Talon's Reach ships with light baked offline in Blender (Cycles, 8 bounces) instead of the
game's own bake: `lights.txt` has `baked 1` for `[nrace01]`, and the game reads
`manifests/light/nrace01.light` and `nrace01.png` (plus `nrace01-over.png`) as they are. Nothing
here is part of a release; `manifests/` is.

## What is here

| Path | What it is |
| --- | --- |
| `blender_bake_talons.py` | The baker and preview renderer (Blender 5.1). Presets A, B, C and Z are defined in it. |
| `talons/base-nrace01.light` | The patch layout and drawn fixtures of the game's own bake, as shipped before the presets. Every bake starts from it. Never point the script at `manifests/light/nrace01.light`: that is now Preset Z's output, and a bake would build on a bake. |
| `talons/base-nrace01.png`, `base-nrace01-form.png` | That bake's light and form layer: with the `[nrace01]` section of `lights.txt` from 88ee7e3, the look before Preset Z. |
| `talons/rig-placement.txt`, `talons/ice-marks.txt` | Inputs the script reads. |
| `talons/presets/{A,B,C,Z}/` | Each preset as a folder the game can play: `lighting.yaml`, `lights.txt`, `materials.txt`, `ice-marks.txt` and `light/`. Z is the one installed. |
| `talons/trial-furnace/` | The in-game bake trial before the presets (red furnace uplights, coolant, flood strips): no `light/`, the game traces it as the level loads. |
| `run-preset.sh` | Races Talon's with a preset folder and takes shots during the race and at fixed free-camera poses, into `build/light-shots/<label>/`. |

The design notes are in `docs/talons/`: `TALONS-LIGHTING.md` (the art direction and the in-game
bake's levers) and `TALONS-REMASTER-SUMMARY.md` (Neon's record of the presets and the runtime
work). The agent skill is `.agents/skills/wo4k-track-remaster/SKILL.md`.

## Bake, check, try, install

1. **Bake** (writes `talons/presets/<X>/light/`; previews and caches go to `build/light-previews/`):

   ```
   blender --background --python tools/light-bake/blender_bake_talons.py -- --preset Z --samples 160
   ```

   It reads the game's `wobble/TRACK01/TRACK.WAD` and the textures in `assets/auth`, `assets/hd`
   and `assets/sd`, so the mod must be installed in this folder. `WO4K_ROOT` points it elsewhere.

2. **Check** the folder the way the game will read it:

   ```
   build\tools\wo4k-build.exe light-check tools\light-bake\talons\presets\Z
   ```

   It refuses what the game would quietly not show: a `lighting.yaml` over 64 KB (ignored
   whole), carriage returns in `lights.txt`, a missing `materials.txt` (read beside
   `lighting.yaml`), a `.light` whose counts and size disagree or whose patches leave the page, a
   picture of another size than its `.light` (dropped), and a track marked `baked 1` without its
   files (traced anew at load). `make test` runs it on `manifests/` and on every folder here.

3. **Try** it without installing (Git Bash; nothing in `manifests/` changes):

   ```
   tools/light-bake/run-preset.sh z-try tools/light-bake/talons/presets/Z
   ```

   or play it: `set WO4K_LIGHTING_YAML=<folder>\lighting.yaml` and start `Play.exe`.

4. **Install**: copy the preset's `lighting.yaml`, `lights.txt` and `light/nraceNN.*` into
   `manifests/` (only the track's own section of each text file should differ), run the check on
   `manifests`, then the frame-rate test and the full suite.

## Frame rate

`mingw32-make test-perf` races every track on autopilot for three minutes and fails any whose
frame rate dips below 165 after the first two seconds (a frame shown more than 1.5 refreshes after
the last, or a whole second under 162 frames). It takes the screen, needs the display at 165 Hz,
and is never part of `make test`. `PERF="--seconds 60 talons"` narrows it; each track's frames
stay in `logs/perf-<track>.bin` for `build\tests\perf\track_fps.exe --frames <file>`.
