#!/bin/sh
# Race Talon's Reach on autopilot with a preset folder's light (lighting.yaml, lights.txt,
# materials.txt and light/ side by side; nothing in manifests/ is touched) and take shots:
# two during the race (WO2097_RACESHOOT, ms after the start) and one at each free-camera pose
# (WO2097_FREECAM: "x,y,z,heading,up;..." as a screenshot's Position text gives them, up to 8,
# from 8 s after the start, 3 s each). Shots land in build/light-shots/<label>/.
#   tools/light-bake/run-preset.sh <label> <preset-dir>        (Git Bash, from anywhere)
# Check the folder first: build/tools/wo4k-build.exe light-check <preset-dir>
label=$1; P=$(cd "$2" && pwd) || exit 1
G=$(cd "$(dirname "$0")/../.." && pwd); cd "$G" || exit 1
out="$G/build/light-shots/$label"
if tasklist | grep -q -i -E '^(play|wipeout2097)'; then echo "the game is running (the user may be playing): not starting"; exit 1; fi
powershell -NoProfile -Command "Stop-Process -Name Mystify.scr -ErrorAction SilentlyContinue" 2>/dev/null  # a running screensaver crashes startup; never disable it
md5sum wobble/CONFIG.DAT wobble/SAVEGAME.BIN wobble/Wipeout2097.ini > "$TEMP/preset-saves.md5"
ls screenshots/*.png > "$TEMP/preset-shots-pre.txt" 2>/dev/null
POSES=${POSES:-'40000,120,-22500,0,2;-26349,-60,86266,106,8;18187,378,99013,265,-12;39626,934,-34800,276,-11;33821,1506,27693,15,6;40007,609,-15127,1,3;26167,9911,-69789,70,8;39128,2800,-52476,18,6'}
RACESHOOT=${RACESHOOT:-'4550,5350'}
WO2097_RACESHOOT="$RACESHOOT" WO2097_FREECAM="$POSES" WO4K_LIGHTING_YAML="$(cygpath -w "$P/lighting.yaml")" timeout 140 ./Play.exe --no-error-dialog --race talons --race-seconds 46 >/dev/null
md5sum -c "$TEMP/preset-saves.md5" --quiet && echo saves-ok || echo "SAVES CHANGED: restore them"
mkdir -p "$out"; rm -f "$out"/*.png
for f in screenshots/*.png; do grep -qx "$f" "$TEMP/preset-shots-pre.txt" || mv "$f" "$out/"; done
log=$(ls -t logs/play-*.log | head -1); echo "$log"
grep -o -E '"(light_road_mean|light_shown_mean|light_hung|light_lamps|light_kept|light_missed|scene_light_texels|track_mirror_pictures|bloom_made|bloom_error|refresh_render_fps_milli|pacing_late_frames) [0-9]+ t=[0-9]+' "$log" | tail -n 30
echo "$(ls "$out" | wc -l) shots in build/light-shots/$label"
