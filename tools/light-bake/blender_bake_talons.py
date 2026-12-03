"""
Mirror's Edge-style Blender 5.1 Cycles OptiX lightmap baker & preview renderer
for Wipeout 2097 Talon's Reach ([nrace01] talons_reach).

Usage:
  blender --background --python blender_bake_talons.py -- --preset A --samples 192
  blender --background --python blender_bake_talons.py -- --preset B --samples 192
"""
import argparse
import functools
import math
import os
import struct
import sys
import time
import zlib
from collections import defaultdict

print = functools.partial(print, flush=True)

import bpy
import bmesh
import numpy as np
from mathutils import Vector, Matrix
from mathutils.bvhtree import BVHTree

# ---------------------------------------------------------------------------
# Paths & constants
# ---------------------------------------------------------------------------
# The repository (this file is tools/light-bake/), the Talon's inputs and presets beside it, and the
# previews with their caches under build/ (not kept). WO4K_ROOT overrides the repository.
ROOT_WO = os.environ.get("WO4K_ROOT") or os.path.abspath(
    os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
ROOT_TRIAL = os.path.join(ROOT_WO, "tools", "light-bake", "talons")
ROOT_PREVIEWS = os.path.join(ROOT_WO, "build", "light-previews")
WAD_PATH = os.path.join(ROOT_WO, "wobble", "TRACK01", "TRACK.WAD")
HD_DIR = os.path.join(ROOT_WO, "assets", "hd")
AUTH_DIR = os.path.join(ROOT_WO, "assets", "auth")
SD_DIR = os.path.join(ROOT_WO, "assets", "sd")
# The patch layout and drawn fixtures of the game's own bake, as shipped before the presets; never a
# preset's output (manifests/light/nrace01.light is now Preset Z's), or each bake builds on the last.
BASE_LIGHT_PATH = os.path.join(ROOT_TRIAL, "base-nrace01.light")
RIG_PATH = os.path.join(ROOT_TRIAL, "rig-placement.txt")
MAT_PATH = os.path.join(ROOT_WO, "manifests", "materials.txt")
ICE_MARKS_PATH = os.path.join(ROOT_TRIAL, "ice-marks.txt")

SCALE = 0.001  # 1000 Wipeout units = 1.0 Blender meter
LB_MAGIC = 0x334C4F57
LB_WHITE = 3.2
LB_GAMMA = 2.4

NON_CASTER_SUBS = (
    "camera", "zeppelin", "agunit", "quetza", "train", "alphabill",
    "wfall", "twat", "water", "glass", "lightbox", "flare", "beam", "glow",
)
SKIP_RENDER_SUBS = (
    "camera", "zeppelin", "agunit", "quetza", "train",
    "wfall", "twat", "water", "flare", "beam", "glow",
)
SIGN_SUBS = (
    "board", "sign", "alpha", "agunit", "grid95", "grid96",
    "light", "lamp", "camera", "redb", "screen", "lostad",
)

# All 4 furnace-clear stretches (world x, z pairs, race order — split line 50 fixed!)
RCLEAR_STRETCHES = [
    (-40000.0,  33899.0, -24127.0,  74220.0),
    ( 16155.0,  85728.0,  22851.0,  85353.0),
    ( 53423.0, -26036.0,  41419.0, -74710.0),
    ( 25855.0, -86172.0, -19567.0, -99355.0),
]

# Floodlight lap ramp marks (world x, z, share)
FRAMP_MARKS = [
    ( 26349.0, -86266.0, 0.33),
    (-18187.0, -99013.0, 0.33),
]

# Camera poses: (name, cam_x, cam_y, cam_z, heading_deg, up_deg, fov_deg, is_hero)
# Using screenshot Position convention: world = (-cam_x, +cam_y, -cam_z)
CAM_POSES = [
    # Hero shot matching uploaded_media_1796293069772.jpg (0:00.8 starting straight toward FEED ME)
    ("00_concept_start",  40200,  140, -18350,   0,  -3, 74.0, True),
    # 6 benchmark poses from run-shots.sh:
    ("01_tunnel_mouth",  -26349,  -60,  86266, 106,   8, 64.0, False),
    ("02_tunnel_exit",    18187,  378,  99013, 265, -12, 64.0, False),
    ("03_piranha_edge",   39626,  934, -34800, 276, -11, 64.0, False),
    ("04_checkered",      33821, 1506,  27693,  15,   6, 64.0, False),
    ("05_fsol_board",     40007,  609, -15127,   1,   3, 66.0, False),
    ("06_ceiling_panels", 26167, 9911, -69789,  70,   8, 66.0, False),
    ("07_connecting_tunnel", -11686, 480, 114734, 255, -5, 70.0, False),
]

# ---------------------------------------------------------------------------
# Preset lighting definitions (iterated visually via renders!)
# ---------------------------------------------------------------------------
PRESETS = {
    "A": {
        "name": "Preset A — Mirror's Edge Baked RTX ON",
        "out_dir": os.path.join(ROOT_TRIAL, "presets", "A"),
        "preview_dir": os.path.join(ROOT_PREVIEWS, "preset-A"),
        # Twin overhead white operating-room road strips (bright assembly line, dark upper walls!)
        "flood_color": (0.98, 0.99, 1.05),
        "flood_power": 52.0,           # Bright, surgical white road strips
        "flood_width": 0.58,
        "flood_spread_deg": 70.0,      # Tight industrial pool: bright road, dark upper walls
        # Physical drawn fixtures (S16 ceiling panels, S18/S19 wall strips)
        "fixture_emit": 28.0,
        "fixture_color": (1.0, 0.99, 1.03),
        # Glowing boards (FEED ME S10, FSOL S13, S14)
        "board_emit": 3.8,
        # Molten deep-crimson furnace trenches along both outer curbs (respects all 4 rclear!)
        "furnace_main_color": (1.0, 0.018, 0.004),
        "furnace_main_power": 64.0,
        "furnace_core_color": (1.0, 0.11, 0.007),
        "furnace_core_power": 32.0,
        "furnace_core_range": 2.4,
        "furnace_curb_spill": 6.5,
        # Hyper-local electric icy-blue coolant pipes (Ray Length clamped <= 1.85m — ZERO road spill!)
        "ice_enabled": True,
        "ice_color": (0.06, 0.54, 1.0),
        "ice_power": 50.0,
        "ice_range": 1.85,
        # Full moon + deep midnight indigo sky
        "moon_color": (0.50, 0.72, 1.0),
        "moon_strength": 4.2,
        "moon_angle_deg": 0.60,
        "sky_color": (0.014, 0.028, 0.068),
        "sky_strength": 1.25,
        # Irradiance -> lightmap & over-glow shaping (calibrated to wohr.dll lb_film!)
        "irrad_scale": 0.14,
        "shadow_floor": (0.005, 0.009, 0.019),  # Subtle cold midnight-blue floor (never pure black!)
        "road_white": 4.8,
        "over_gain": 0.055,
        "over_cap": 0.54,              # Deep glowing crimson over textured concrete (never flat orange!)
        "over_hot": 0.50,              # Subtle molten scarlet-orange ONLY at hottest seam cores
        "over_ice_gain": 0.085,
        "over_ice_cap": 0.68,
        # Preview PBR road look (mirrors lighting.yaml)
        "prev_road_rough": 0.22,
        "prev_road_spec": 0.85,
        "prev_road_tint": (0.96, 0.96, 1.00),
        "prev_exhaust_power": 30.0,
        # Runtime LbLight intensities for ships, trusses & billboard sprites
        "lb_red_scale": 1.15,
        "lb_ice_scale": 1.15,
        "lb_sky": (0.014, 0.024, 0.052),
        "lb_horizon": (0.018, 0.028, 0.056),
        "lb_sun": (0.30, 0.44, 0.68),
    },
    "B": {
        "name": "Preset B — Concept Art (Molten Furnace & Glossy Dark Road)",
        "out_dir": os.path.join(ROOT_TRIAL, "presets", "B"),
        "preview_dir": os.path.join(ROOT_PREVIEWS, "preset-B"),
        # Moody cool-violet road base fill so dark asphalt stays rich charcoal-violet & mirror-glossy
        "flood_color": (0.56, 0.34, 0.82),
        "flood_power": 14.0,
        "flood_width": 0.88,
        "flood_spread_deg": 86.0,
        # Fixtures: warm golden industrial fixtures
        "fixture_emit": 14.0,
        "fixture_color": (1.0, 0.74, 0.42),
        # Glowing boards: rich saturated golden FEED ME lightbox reflecting onto the curve!
        "board_emit": 6.2,
        # BLAZING incandescent crimson-scarlet furnace trenches + tight molten orange curb seam!
        "furnace_main_color": (1.0, 0.024, 0.004),
        "furnace_main_power": 125.0,   # Pure fiery crimson 8-bounce onto overhead pipes & gantry!
        "furnace_core_color": (1.0, 0.095, 0.006),
        "furnace_core_power": 64.0,    # Incandescent scarlet-orange hugging bottom seam & vents!
        "furnace_core_range": 2.6,     # Decays sharply upward into smoky dark concrete!
        "furnace_curb_spill": 22.0,    # Fiery crimson-amber wash over outer curbs & yellow chevrons!
        # Pure molten furnace on main track, PLUS crisp silver moonlight + electric icy-blue cryo glow in the connecting tunnel!
        "ice_enabled": False,
        "tunnel_moon_ice": True,
        "ice_color": (0.06, 0.58, 1.0),
        "ice_power": 0.0,
        "ice_range": 0.0,
        # Subtle smoky night sky & soft moonlight so concrete ribs & vaults remain readable
        "moon_color": (0.44, 0.40, 0.64),
        "moon_strength": 0.75,
        "moon_angle_deg": 1.6,
        "sky_color": (0.022, 0.011, 0.022),
        "sky_strength": 0.90,
        # Irradiance -> lightmap & over-glow shaping (calibrated to wohr.dll lb_film!)
        "irrad_scale": 0.17,
        "shadow_floor": (0.011, 0.006, 0.010),  # Subtle warm smoky-charcoal floor so tunnel alcoves stay readable!
        "road_white": 3.2,
        "over_gain": 0.095,
        "over_cap": 0.80,              # Blazing fiery crimson-scarlet over dark concrete, preserving texture!
        "over_hot": 1.15,              # Crisp molten orange-gold at hottest curb seam & recessed vents
        "over_ice_gain": 0.088,        # Crisp icy-blue cryo glow strictly inside the connecting tunnel!
        "over_ice_cap": 0.62,
        # Preview PBR road look (deep dark glossy violet-charcoal reflecting fiery crimson walls!)
        "prev_road_rough": 0.14,
        "prev_road_spec": 1.0,
        "prev_road_tint": (0.50, 0.42, 0.60),
        "prev_exhaust_power": 68.0,
        # Runtime LbLight intensities for ships, trusses & billboard sprites
        "lb_red_scale": 1.9,
        "lb_ice_scale": 1.35,
        "lb_sky": (0.016, 0.008, 0.018),
        "lb_horizon": (0.020, 0.010, 0.018),
        "lb_sun": (0.18, 0.18, 0.30),
    },
    "C": {
        "name": "Preset C — Concept Art Unified (Moonlit Crimson Connecting Tunnel)",
        "out_dir": os.path.join(ROOT_TRIAL, "presets", "C"),
        "preview_dir": os.path.join(ROOT_PREVIEWS, "preset-C"),
        # Identical to Preset B across the entire track, except connecting tunnel coves are furnace red (consistent!)
        "flood_color": (0.56, 0.34, 0.82),
        "flood_power": 14.0,
        "flood_width": 0.88,
        "flood_spread_deg": 86.0,
        "fixture_emit": 14.0,
        "fixture_color": (1.0, 0.74, 0.42),
        "board_emit": 6.2,
        "furnace_main_color": (1.0, 0.024, 0.004),
        "furnace_main_power": 125.0,
        "furnace_core_color": (1.0, 0.095, 0.006),
        "furnace_core_power": 64.0,
        "furnace_core_range": 2.6,
        "furnace_curb_spill": 22.0,
        "ice_enabled": False,
        "tunnel_moon_ice": False,
        "tunnel_moon_red": True,
        "ice_color": (0.0, 0.0, 0.0),
        "ice_power": 0.0,
        "ice_range": 0.0,
        "moon_color": (0.44, 0.40, 0.64),
        "moon_strength": 0.75,
        "moon_angle_deg": 1.6,
        "sky_color": (0.022, 0.011, 0.022),
        "sky_strength": 0.90,
        "irrad_scale": 0.17,
        "shadow_floor": (0.011, 0.006, 0.010),
        "road_white": 3.2,
        "over_gain": 0.095,
        "over_cap": 0.80,
        "over_hot": 1.15,
        "over_ice_gain": 0.0,
        "over_ice_cap": 0.0,
        "prev_road_rough": 0.14,
        "prev_road_spec": 1.0,
        "prev_road_tint": (0.50, 0.42, 0.60),
        "prev_exhaust_power": 68.0,
        "lb_red_scale": 1.9,
        "lb_ice_scale": 0.0,
        "lb_sky": (0.016, 0.008, 0.018),
        "lb_horizon": (0.020, 0.010, 0.018),
        "lb_sun": (0.18, 0.18, 0.30),
    },
    "Z": {
        "name": "Preset Z — Reimagined Vanilla (Canadian Industrial Night, No Furnace)",
        "out_dir": os.path.join(ROOT_TRIAL, "presets", "Z"),
        "preview_dir": os.path.join(ROOT_PREVIEWS, "preset-Z"),
        # Rhythmic overhead industrial metal-halide bays: crisp dance of light pools & deep shadows on the track!
        "flood_color": (0.94, 0.97, 1.04),
        "flood_warm_color": (1.0, 0.86, 0.68),
        "flood_power": 56.0,
        "flood_width": 0.56,
        "flood_spread_deg": 52.0,       # Tight industrial down-cones: dramatic pools on track, dark moody sides!
        "flood_rhythm": True,           # Alternating bright overhead bay pools & deep shadow troughs!
        # Real drawn fixtures: surgical white overhead S16 lightboxes + warm industrial sodium S18/S19 wall strips!
        "fixture_emit": 42.0,
        "fixture_color": (0.94, 0.98, 1.05),
        "wall_fixture_color": (1.0, 0.62, 0.22),
        # Vivid glowing billboards (FEED ME amber, FSOL cyan, Omega) casting real 8-bounce color onto damp road
        "board_emit": 7.5,
        # ZERO imaginary furnace! Authentic industrial setting only.
        "furnace_main_color": (0.0, 0.0, 0.0),
        "furnace_main_power": 0.0,
        "furnace_core_color": (0.0, 0.0, 0.0),
        "furnace_core_power": 0.0,
        "furnace_core_range": 0.0,
        "furnace_curb_spill": 0.0,
        "ice_enabled": False,
        "tunnel_moon_ice": False,
        "tunnel_moon_red": False,
        "tunnel_moon_only": True,       # Pure crisp silver-blue full moonlight pouring through the connecting tunnel roof grates!
        "ice_color": (0.0, 0.0, 0.0),
        "ice_power": 0.0,
        "ice_range": 0.0,
        # Crisp sub-zero Canadian full moon & deep midnight cobalt-indigo sky
        "moon_color": (0.54, 0.76, 1.0),
        "moon_strength": 5.2,
        "moon_angle_deg": 0.60,
        "sky_color": (0.015, 0.028, 0.068),
        "sky_strength": 1.25,
        # High-contrast clean industrial lighting curve (zero muddy grey!)
        "irrad_scale": 0.19,
        "shadow_floor": (0.005, 0.008, 0.016),
        "road_white": 4.2,
        "over_gain": 0.0,
        "over_cap": 0.0,
        "over_hot": 0.0,
        "over_ice_gain": 0.0,
        "over_ice_cap": 0.0,
        # Preview PBR road look (damp midnight Canadian asphalt reflecting crisp bays, sodium strips & moonlight)
        "prev_road_rough": 0.19,
        "prev_road_spec": 0.92,
        "prev_road_tint": (0.76, 0.80, 0.88),
        "prev_exhaust_power": 42.0,
        # Runtime LbLight intensities (cool moonlit night + drawn fixtures only)
        "lb_red_scale": 0.0,
        "lb_ice_scale": 0.0,
        "lb_sky": (0.014, 0.024, 0.056),
        "lb_horizon": (0.018, 0.028, 0.060),
        "lb_sun": (0.36, 0.50, 0.78),
    },
}


# ---------------------------------------------------------------------------
# Coordinate helpers
# ---------------------------------------------------------------------------
def w2b(wx, wy, wz):
    """Wipeout Y-up (X right, Y up, Z forward) -> Blender Z-up (X right, Y forward, Z up)."""
    return Vector((wx * SCALE, wz * SCALE, wy * SCALE))


def parse_wad(path):
    data = open(path, "rb").read()
    count = struct.unpack_from("<H", data, 0)[0]
    at = 2
    entries = []
    for _ in range(count):
        nul = data.index(0, at)
        name = data[at:nul].decode("ascii", "replace")
        for p in range(nul + 5, nul + 14):
            s1, s2 = struct.unpack_from("<II", data, p)
            if s1 > 0 and s1 == s2 and data[p + 8] == 0:
                entries.append((name.lower(), s1))
                at = p + 9
                break
    out = {}
    for name, size in entries:
        out[name] = data[at:at + size]
        at += size
    return out


def parse_materials(path):
    """Parse [nrace01] section of materials.txt -> dict {('R', n): (w,h,mat), ('S', n): (w,h,mat)}."""
    in_sec = False
    mats = {}
    for line in open(path, "r", encoding="utf-8", errors="replace"):
        s = line.strip()
        if not s or s.startswith("#"):
            continue
        if s.startswith("["):
            in_sec = s.startswith("[nrace01]")
            continue
        if not in_sec:
            continue
        parts = s.split()
        if len(parts) >= 7 and parts[0][0] in ("R", "S") and parts[0][1:].isdigit():
            kind = parts[0][0]
            num = int(parts[0][1:])
            w, h = int(parts[4]), int(parts[5])
            mtype = parts[6]
            mats[(kind, num)] = (w, h, mtype)
    return mats


def parse_rig_placement(path):
    by = defaultdict(list)
    for line in open(path, "r", encoding="utf-8", errors="replace"):
        p = line.split()
        if len(p) == 4:
            by[p[0]].append((float(p[1]), float(p[2]), float(p[3])))
    return by


def load_base_light(path):
    lb = open(path, "rb").read()
    magic, n_patches, n_lamps, n_hung, wide, high = struct.unpack_from("<6I", lb, 0)
    assert magic == LB_MAGIC, f"Bad magic {hex(magic)}"
    patches = []
    for i in range(n_patches):
        v = struct.unpack_from("<3i9h2H4B", lb, 60 + i * 40)
        p0 = v[0:3]
        d = [v[3:6], v[6:9], v[9:12]]
        x, y, w, h, corners, road = v[12:18]
        pts = [p0] + [(p0[0] + d[k][0], p0[1] + d[k][1], p0[2] + d[k][2]) for k in range(corners - 1)]
        patches.append({
            "idx": i, "p0": p0, "d": d, "pts": pts,
            "x": x, "y": y, "w": w, "h": h, "corners": corners, "road": road,
        })
    lamps = []
    loff = 60 + n_patches * 40
    for i in range(n_lamps):
        v = struct.unpack_from("<3f3f3f3f2B2x", lb, loff + i * 52)
        lamps.append({
            "at": v[0:3], "n": v[3:6], "rgb": v[6:9],
            "size": v[9], "omni": v[10], "weight": v[11],
            "hung": v[12], "keeps": v[13],
        })
    return wide, high, patches, lamps, n_hung


def parse_track_and_scene(wad, mat_info):
    # 1. Track vertices & faces
    trv = wad["track.trv"]
    trf = wad["track.trf"]
    n_tv = len(trv) // 16
    tvs = []
    for i in range(n_tv):
        x, y, z, _ = struct.unpack_from(">4i", trv, i * 16)
        tvs.append((x, -y, z))

    n_tf = len(trf) // 20
    road_faces = []
    road_ctrs = []
    for i in range(n_tf):
        v0, v1, v2, v3, nx, ny, nz, tile, flags, r, g, b, _ = struct.unpack_from(">4H3hBB4B", trf, i * 20)
        # Order matching scene_lightmap.c:849: p[0]=v0, p[1]=v1, p[2]=v3, p[3]=v2
        # Perimeter: p[0]->p[1]->p[3]->p[2] = v0->v1->v2->v3!
        pts_lb = [tvs[v0], tvs[v1], tvs[v3], tvs[v2]]
        # UVs matching light_bake.c:260 (c=0..3 for v0,v1,v2,v3):
        # c=0: a=1,b=0; c=1: a=0,b=0; c=2: a=0,b=1; c=3: a=1,b=1 (if flags&4: a = 1-a)
        uv_orig = []
        for c in range(4):
            a = 1.0 if (c == 0 or c == 3) else 0.0
            bv = 1.0 if c >= 2 else 0.0
            if flags & 4:
                a = 1.0 - a
            # Blender V is bottom-up, image PNG is top-down -> 1 - bv
            uv_orig.append((a, 1.0 - bv))
        uvs_lb = [uv_orig[0], uv_orig[1], uv_orig[3], uv_orig[2]]
        nvec = Vector((float(nx), float(nz), float(-ny)))
        if nvec.length > 1e-6:
            nvec.normalize()
        else:
            nvec = Vector((0.0, 0.0, 1.0))
        road_faces.append({
            "idx": i, "pts": pts_lb, "uvs": uvs_lb, "normal_b": nvec,
            "tile": tile, "flags": flags, "rgb": (r, g, b),
        })
        if flags & 1:
            cx = sum(p[0] for p in pts_lb) * 0.25
            cy = sum(p[1] for p in pts_lb) * 0.25
            cz = sum(p[2] for p in pts_lb) * 0.25
            road_ctrs.append((cx, cy, cz))

    # 2. Scenery PRM objects & faces
    FACE_KINDS = {
        1: (3, 0, 0, 6),   2: (3, 0, 1, 6),   3: (4, 0, 0, 4),   4: (4, 0, 1, 6),
        5: (3, 0, 0, 14),  6: (3, 0, 1, 14),  7: (4, 0, 0, 16),  8: (4, 0, 1, 18),
        9: (3, 1, 0, 4),   10: (3, 1, 1, 4),  12: (4, 1, 1, 4),  13: (3, 3, 0, 12),
        14: (3, 3, 1, 12), 15: (4, 4, 0, 16), 16: (4, 4, 1, 18), 17: (1, 3, 0, 4),
        18: (1, 3, 0, 4),
    }
    SKIPPED_KINDS = {11: 12, 20: 52, 21: 24, 22: 36, 23: 12}

    prm = wad["scene.prm"]
    at = 0
    scn_faces = []
    while len(prm) - at >= 144 and at < len(prm):
        name = prm[at:at + 16].split(b"\x00")[0].decode("ascii", "replace")
        lname = name.lower()
        non_caster = any(sub in lname for sub in NON_CASTER_SUBS) or lname.startswith("fan")
        skip_render = any(sub in lname for sub in SKIP_RENDER_SUBS) or lname.startswith("fan")
        is_sign = any(sub in lname for sub in SIGN_SUBS)
        nv = struct.unpack_from(">h", prm, at + 16)[0]
        nn = struct.unpack_from(">h", prm, at + 24)[0]
        nf = struct.unpack_from(">h", prm, at + 32)[0]
        rot = struct.unpack_from(">9h", prm, at + 64)
        origin = struct.unpack_from(">3i", prm, at + 84)
        at += 144
        pts_raw = []
        for v in range(nv):
            vx, vy, vz, _ = struct.unpack_from(">4h", prm, at + v * 8)
            wx = origin[0] + (vx * rot[0] + vy * rot[1] + vz * rot[2]) / 4096.0
            wy = origin[1] + (vx * rot[3] + vy * rot[4] + vz * rot[5]) / 4096.0
            wz = origin[2] + (vx * rot[6] + vy * rot[7] + vz * rot[8]) / 4096.0
            pts_raw.append((round(wx), round(-wy), round(wz)))
        at += (nv + nn) * 8
        for _ in range(nf):
            kind, flag = struct.unpack_from(">HH", prm, at)
            at += 4
            if kind in SKIPPED_KINDS:
                at += SKIPPED_KINDS[kind]
                continue
            corners, extra, textured, tail = FACE_KINDS[kind]
            size = corners * 2 + extra * 2 + (6 + corners * 2 if textured else 0) + tail
            if corners >= 3:
                idxs = [struct.unpack_from(">H", prm, at + c * 2)[0] for c in range(corners)]
                tex = struct.unpack_from(">H", prm, at + corners * 2 + extra * 2)[0] if textured else -1
                uvs = []
                if textured:
                    tw, th = mat_info.get(("S", tex), (64, 64, "concrete"))[:2]
                    uoff = at + corners * 2 + extra * 2 + 6
                    for c in range(corners):
                        u, v = prm[uoff + c * 2], prm[uoff + c * 2 + 1]
                        # PS1 pixel coords -> normalized [0..1] Blender bottom-up V
                        uvs.append(((u + 0.5) / float(tw), 1.0 - (v + 0.5) / float(th)))
                else:
                    uvs = [(0.5, 0.5)] * corners
                fpts = [pts_raw[idx] for idx in idxs]
                scn_faces.append({
                    "name": name, "pts": fpts, "uvs": uvs, "tex": tex,
                    "corners": corners, "non_caster": non_caster, "skip_render": skip_render, "is_sign": is_sign,
                })
            at += size
    return road_faces, road_ctrs, scn_faces


def match_patches(patches, road_faces, scn_faces):
    """Match every LbPatch to its exact track.trf or scene.prm face & corner UVs."""
    # Road spatial lookup
    road_map = {}
    for rf in road_faces:
        road_map[tuple(sorted(rf["pts"]))] = rf

    # Scenery spatial hash (including split quad triangles for folded quads)
    scn_entries = []
    grid = defaultdict(list)
    for fi, sf in enumerate(scn_faces):
        pts = sf["pts"]
        uvs = sf["uvs"]
        candidates = [(pts, uvs)]
        if sf["corners"] == 4:
            for tri_idx in ((0, 1, 2), (1, 3, 2), (0, 1, 3), (0, 3, 2)):
                candidates.append(([pts[k] for k in tri_idx], [uvs[k] for k in tri_idx]))
        for cpts, cuvs in candidates:
            eid = len(scn_entries)
            scn_entries.append((fi, cpts, cuvs))
            cx = sum(p[0] for p in cpts) / len(cpts)
            cy = sum(p[1] for p in cpts) / len(cpts)
            cz = sum(p[2] for p in cpts) / len(cpts)
            grid[(int(math.floor(cx / 64.0)), int(math.floor(cy / 64.0)), int(math.floor(cz / 64.0)))].append(eid)

    used_scn_face = set()
    used_road_face = set()
    matched_r = matched_s = 0

    for pat in patches:
        pts = pat["pts"]
        corners = pat["corners"]
        if pat["road"]:
            rf = road_map.get(tuple(sorted(pts)))
            if rf is not None:
                # Reorder rf UVs to match pat["pts"] exact corner order
                p_uvs = []
                for p in pts:
                    best_k = min(range(4), key=lambda k: sum((p[c] - rf["pts"][k][c]) ** 2 for c in range(3)))
                    p_uvs.append(rf["uvs"][best_k])
                pat["mat_key"] = ("R", rf["tile"])
                pat["tex_uvs"] = p_uvs
                pat["normal_b"] = rf["normal_b"]
                pat["flags"] = rf["flags"]
                pat["is_drivable"] = bool(rf["flags"] & 1)
                used_road_face.add(rf["idx"])
                matched_r += 1
            else:
                pat["mat_key"] = ("R", 6)
                pat["tex_uvs"] = [(0, 0), (1, 0), (0, 1), (1, 1)][:corners]
                pat["normal_b"] = Vector((0, 0, 1))
                pat["flags"] = 1
                pat["is_drivable"] = True
        else:
            cx = sum(p[0] for p in pts) / corners
            cy = sum(p[1] for p in pts) / corners
            cz = sum(p[2] for p in pts) / corners
            gx = int(math.floor(cx / 64.0 - 0.5))
            gy = int(math.floor(cy / 64.0 - 0.5))
            gz = int(math.floor(cz / 64.0 - 0.5))
            best_match = None
            for dx in (0, 1):
                for dy in (0, 1):
                    for dz in (0, 1):
                        for eid in grid.get((gx + dx, gy + dy, gz + dz), ()):
                            fi, fpts, fuvs = scn_entries[eid]
                            if len(fpts) != corners:
                                continue
                            used = 0
                            perm = []
                            ok = True
                            for p in pts:
                                hit = -1
                                for k, q in enumerate(fpts):
                                    if not (used & (1 << k)) and abs(p[0] - q[0]) <= 3 and abs(p[1] - q[1]) <= 3 and abs(p[2] - q[2]) <= 3:
                                        hit = k
                                        break
                                if hit < 0:
                                    ok = False
                                    break
                                used |= 1 << hit
                                perm.append(hit)
                            if ok:
                                best_match = (fi, [fuvs[k] for k in perm])
                                break
                        if best_match:
                            break
                    if best_match:
                        break
                if best_match:
                    break
            if best_match is not None:
                fi, p_uvs = best_match
                sf = scn_faces[fi]
                pat["mat_key"] = ("S", sf["tex"]) if sf["tex"] >= 0 else ("PLAIN", 0)
                pat["tex_uvs"] = p_uvs
                pat["scn_name"] = sf["name"]
                used_scn_face.add(fi)
                matched_s += 1
            else:
                pat["mat_key"] = ("PLAIN", 0)
                pat["tex_uvs"] = [(0.5, 0.5)] * corners
                pat["scn_name"] = ""

    print(f"[match] Road {matched_r}/{sum(p['road'] for p in patches)}, "
          f"Scenery {matched_s}/{sum(not p['road'] for p in patches)}")
    return used_road_face, used_scn_face


def build_bvh_and_orient_patches(patches, road_faces, road_ctrs, scn_faces):
    """Build world BVH and orient every scenery patch normal toward the road-visible side (lm_face_side)."""
    bvh_verts = []
    bvh_polys = []

    def add_poly(pts_w):
        base = len(bvh_verts)
        for p in pts_w:
            bvh_verts.append(w2b(*p))
        if len(pts_w) == 4:
            # Perimeter order for scene.prm & road_faces (p0,p1,p3,p2)
            bvh_polys.append((base, base + 1, base + 3, base + 2))
        else:
            bvh_polys.append((base, base + 1, base + 2))

    for rf in road_faces:
        add_poly(rf["pts"])
    for sf in scn_faces:
        if not sf["non_caster"]:
            add_poly(sf["pts"])

    bvh = BVHTree.FromPolygons(bvh_verts, bvh_polys)

    # Sample ~180 road eye points along the lap
    step = max(1, len(road_ctrs) // 180)
    eyes = [w2b(c[0], c[1] + 420.0, c[2]) for c in road_ctrs[::step]]

    # Orient each patch polygon (p0, p1, p3, p2 for quads; p0, p1, p2 for tris)
    flipped = 0
    for pat in patches:
        pts_b = [w2b(*p) for p in pat["pts"]]
        if pat["corners"] == 4:
            n = (pts_b[1] - pts_b[0]).cross(pts_b[3] - pts_b[0]) + (pts_b[3] - pts_b[0]).cross(pts_b[2] - pts_b[0])
            mid = (pts_b[0] + pts_b[1] + pts_b[2] + pts_b[3]) * 0.25
        else:
            n = (pts_b[1] - pts_b[0]).cross(pts_b[2] - pts_b[0])
            mid = (pts_b[0] + pts_b[1] + pts_b[2]) / 3.0
        if n.length < 1e-8:
            pat["flip"] = False
            pat["oriented_n"] = Vector((0, 0, 1))
            continue
        n.normalize()

        if pat["road"]:
            want_n = pat["normal_b"]
            flip = n.dot(want_n) < 0.0
            pat["flip"] = flip
            pat["oriented_n"] = -n if flip else n
            if flip:
                flipped += 1
            continue

        # Scenery patch: test visibility from nearby road eye positions on +n vs -n side
        side_pos = 0.0
        side_neg = 0.0
        nearest_dir = Vector((0, 0, 1))
        nearest_d2 = 1e30
        for eye in eyes:
            e = eye - mid
            d2 = e.length_squared
            if d2 < nearest_d2:
                nearest_d2 = d2
                nearest_dir = e
            if d2 > 22.0 * 22.0 or d2 < 0.16:
                continue
            dist = math.sqrt(d2)
            en = e / dist
            c = en.dot(n)
            if abs(c) < 0.02:
                continue
            sgn = 1.0 if c > 0.0 else -1.0
            orig = mid + n * (0.025 * sgn)
            hit = bvh.ray_cast(orig, en, dist - 0.18)
            if hit[0] is None:
                w = abs(c) / (1.0 + d2 / 36.0)
                if c > 0.0:
                    side_pos += w
                else:
                    side_neg += w

        if abs(side_pos - side_neg) > 1e-4:
            flip = side_neg > side_pos
        else:
            # Fallback: face nearest road point
            flip = nearest_dir.dot(n) < 0.0

        pat["flip"] = flip
        pat["oriented_n"] = -n if flip else n
        if flip:
            flipped += 1

    print(f"[orient] BVH built ({len(bvh_polys)} polys), flipped {flipped}/{len(patches)} patches toward road")
    return bvh


# ---------------------------------------------------------------------------
# Materials builder (supports bake mode vs PBR preview mode)
# ---------------------------------------------------------------------------
def tex_file_for(mat_key):
    kind, num = mat_key
    # Mod texture priority: auth -> hd -> sd (debanded) -> internal
    if kind == "R":
        for d in (AUTH_DIR, HD_DIR, SD_DIR):
            p = os.path.join(d, f"track01-road-{num}-128.png")
            if os.path.exists(p):
                return p
        return None
    if kind == "S":
        for d in (AUTH_DIR, HD_DIR, SD_DIR):
            p = os.path.join(d, f"track01-scene-cmp-{num}.png")
            if os.path.exists(p):
                return p
    return None


def create_materials(mat_info, cfg, bake_img_name):
    """Create one Blender material per unique ('R', n) / ('S', n) / ('PLAIN', 0)."""
    mats = {}
    img_cache = {}

    def load_img(path):
        if path in img_cache:
            return img_cache[path]
        img = bpy.data.images.load(path, check_existing=True)
        img.colorspace_settings.name = "sRGB"
        img_cache[path] = img
        return img

    keys = [("R", i) for i in range(12)] + [("S", i) for i in range(39)] + [("PLAIN", 0)]
    bake_img = bpy.data.images[bake_img_name]

    for key in keys:
        kind, num = key
        mname = f"mat_{kind}{num}"
        mat = bpy.data.materials.new(name=mname)
        mat.use_nodes = True
        nt = mat.node_tree
        nt.nodes.clear()

        out = nt.nodes.new("ShaderNodeOutputMaterial")
        out.location = (600, 0)

        bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
        bsdf.name = "Principled"
        bsdf.location = (100, 0)
        bsdf.inputs["Metallic"].default_value = 0.0
        bsdf.inputs["Roughness"].default_value = 1.0
        bsdf.inputs["Specular IOR Level"].default_value = 0.0

        # Active bake target Image Texture node (unconnected, selected during bake!)
        bake_node = nt.nodes.new("ShaderNodeTexImage")
        bake_node.name = "BAKE_TARGET"
        bake_node.image = bake_img
        bake_node.location = (100, -350)
        uv_bake = nt.nodes.new("ShaderNodeUVMap")
        uv_bake.uv_map = "UVMap_Bake"
        uv_bake.location = (-150, -350)
        nt.links.new(uv_bake.outputs["UV"], bake_node.inputs["Vector"])

        tpath = tex_file_for(key)
        mtype = mat_info.get(key, (64, 64, "concrete"))[2]

        if tpath:
            tex = nt.nodes.new("ShaderNodeTexImage")
            tex.name = "TEX_ALBEDO"
            tex.image = load_img(tpath)
            tex.location = (-450, 100)
            uv_tex = nt.nodes.new("ShaderNodeUVMap")
            uv_tex.uv_map = "UVMap_Tex"
            uv_tex.location = (-700, 100)
            nt.links.new(uv_tex.outputs["UV"], tex.inputs["Vector"])

            # Optional road tint node (for Preview mode, neutral during bake)
            tint = nt.nodes.new("ShaderNodeMix")
            tint.name = "ALBEDO_TINT"
            tint.data_type = "RGBA"
            tint.blend_type = "MULTIPLY"
            tint.inputs["Factor"].default_value = 1.0
            tint.inputs["B"].default_value = (1.0, 1.0, 1.0, 1.0)
            tint.location = (-180, 140)
            nt.links.new(tex.outputs["Color"], tint.inputs["A"])
            nt.links.new(tint.outputs["Result"], bsdf.inputs["Base Color"])

            # Physical fixture emission (linear thresholds matching lights.txt S16>200, S18/S19>70!)
            if kind == "S" and num in (16, 18, 19):
                thresh = 0.46 if num == 16 else 0.08
                rgb2bw = nt.nodes.new("ShaderNodeRGBToBW")
                rgb2bw.location = (-220, -60)
                nt.links.new(tex.outputs["Color"], rgb2bw.inputs["Color"])

                ramp = nt.nodes.new("ShaderNodeValToRGB")
                ramp.location = (-40, -60)
                ramp.color_ramp.elements[0].position = max(0.01, thresh - 0.04)
                ramp.color_ramp.elements[0].color = (0, 0, 0, 1)
                ramp.color_ramp.elements[1].position = min(0.99, thresh + 0.04)
                ramp.color_ramp.elements[1].color = (1, 1, 1, 1)
                nt.links.new(rgb2bw.outputs["Val"], ramp.inputs["Fac"])

                em_mul = nt.nodes.new("ShaderNodeMath")
                em_mul.name = "EMIT_SCALE"
                em_mul.operation = "MULTIPLY"
                em_mul.inputs[1].default_value = cfg["fixture_emit"]
                em_mul.location = (0, -220)
                nt.links.new(ramp.outputs["Color"], em_mul.inputs[0])

                fc = cfg.get("wall_fixture_color", cfg["fixture_color"]) if num in (18, 19) else cfg["fixture_color"]
                bsdf.inputs["Emission Color"].default_value = (fc[0], fc[1], fc[2], 1.0)
                nt.links.new(em_mul.outputs["Value"], bsdf.inputs["Emission Strength"])

            # Glowing lightbox boards (S10 FEED ME, S13 FSOL, S14)
            elif kind == "S" and num in (10, 13, 14):
                em_val = nt.nodes.new("ShaderNodeValue")
                em_val.name = "BOARD_EMIT"
                em_val.outputs[0].default_value = cfg["board_emit"]
                em_val.location = (-100, -180)
                nt.links.new(tex.outputs["Color"], bsdf.inputs["Emission Color"])
                nt.links.new(em_val.outputs[0], bsdf.inputs["Emission Strength"])

            # Alpha cutout for meshes/grates/trusses (Transparent BSDF where alpha < 0.5)
            transp = nt.nodes.new("ShaderNodeBsdfTransparent")
            transp.location = (100, 260)
            ath = nt.nodes.new("ShaderNodeMath")
            ath.operation = "GREATER_THAN"
            ath.inputs[1].default_value = 0.45
            ath.location = (-100, 280)
            nt.links.new(tex.outputs["Alpha"], ath.inputs[0])
            mix = nt.nodes.new("ShaderNodeMixShader")
            mix.location = (380, 80)
            nt.links.new(ath.outputs["Value"], mix.inputs["Fac"])
            nt.links.new(transp.outputs["BSDF"], mix.inputs[1])
            nt.links.new(bsdf.outputs["BSDF"], mix.inputs[2])
            nt.links.new(mix.outputs["Shader"], out.inputs["Surface"])
        else:
            bsdf.inputs["Base Color"].default_value = (0.28, 0.28, 0.30, 1.0)
            nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

        mat["wo_kind"] = kind
        mat["wo_num"] = num
        mat["wo_mtype"] = mtype
        mats[key] = mat

    return mats


def set_materials_mode(mats, cfg, mode, bake_img_name=None):
    """Switch material properties between 'bake_total', 'bake_fire', and 'preview_pbr'."""
    for key, mat in mats.items():
        kind, num = key
        mtype = mat["wo_mtype"]
        nt = mat.node_tree
        bsdf = nt.nodes.get("Principled")
        bake_node = nt.nodes.get("BAKE_TARGET")
        tint = nt.nodes.get("ALBEDO_TINT")
        em_mul = nt.nodes.get("EMIT_SCALE")
        board_em = nt.nodes.get("BOARD_EMIT")

        if bake_node and bake_img_name:
            bake_node.image = bpy.data.images[bake_img_name]
            nt.nodes.active = bake_node

        if mode in ("bake_total", "bake_fire"):
            bsdf.inputs["Metallic"].default_value = 0.0
            bsdf.inputs["Roughness"].default_value = 1.0
            bsdf.inputs["Specular IOR Level"].default_value = 0.0
            if tint:
                tint.inputs["B"].default_value = (1.0, 1.0, 1.0, 1.0)
            if em_mul:
                em_mul.inputs[1].default_value = cfg["fixture_emit"] if mode == "bake_total" else 0.0
            if board_em:
                board_em.outputs[0].default_value = cfg["board_emit"] if mode == "bake_total" else 0.0
        elif mode == "preview_pbr":
            if em_mul:
                em_mul.inputs[1].default_value = cfg["fixture_emit"]
            if board_em:
                board_em.outputs[0].default_value = cfg["board_emit"]
            if kind == "R" and mtype in ("asphalt", "paint", "pad", "metal"):
                bsdf.inputs["Roughness"].default_value = cfg["prev_road_rough"]
                bsdf.inputs["Specular IOR Level"].default_value = cfg["prev_road_spec"]
                bsdf.inputs["Metallic"].default_value = 0.08
                if tint:
                    rt = cfg["prev_road_tint"]
                    tint.inputs["B"].default_value = (rt[0], rt[1], rt[2], 1.0)
            elif mtype in ("metal", "painted_metal", "rail"):
                bsdf.inputs["Metallic"].default_value = 0.55
                bsdf.inputs["Roughness"].default_value = 0.34
                bsdf.inputs["Specular IOR Level"].default_value = 0.65
                if tint:
                    tint.inputs["B"].default_value = (1.0, 1.0, 1.0, 1.0)
            elif mtype == "metal_dull":
                bsdf.inputs["Metallic"].default_value = 0.35
                bsdf.inputs["Roughness"].default_value = 0.48
                bsdf.inputs["Specular IOR Level"].default_value = 0.50
            elif mtype == "board":
                bsdf.inputs["Metallic"].default_value = 0.0
                bsdf.inputs["Roughness"].default_value = 0.18
                bsdf.inputs["Specular IOR Level"].default_value = 0.8
            else:
                bsdf.inputs["Metallic"].default_value = 0.0
                bsdf.inputs["Roughness"].default_value = 0.78
                bsdf.inputs["Specular IOR Level"].default_value = 0.35


# ---------------------------------------------------------------------------
# Build Blender meshes: Bake_Atlas (5,437 exact LbPatches) + World_Extra
# ---------------------------------------------------------------------------
def build_meshes(patches, road_faces, scn_faces, used_road, used_scn, mats, atlas_w, atlas_h, atlas_scale):
    mat_list = list(mats.values())
    mat_idx = {k: i for i, k in enumerate(mats.keys())}

    # --- 1. Bake_Atlas mesh (exact 5,437 patches with UVMap_Tex and UVMap_Bake) ---
    mesh_bake = bpy.data.meshes.new("Bake_Atlas_Mesh")
    bm = bmesh.new()
    uv_tex_layer = bm.loops.layers.uv.new("UVMap_Tex")
    uv_bake_layer = bm.loops.layers.uv.new("UVMap_Bake")

    for pat in patches:
        x2 = pat["x"] * atlas_scale
        y2 = pat["y"] * atlas_scale
        w2 = min(255, pat["w"] * atlas_scale - (atlas_scale - 1))
        h2 = min(255, pat["h"] * atlas_scale - (atlas_scale - 1))
        pat["x2"], pat["y2"], pat["w2"], pat["h2"] = x2, y2, w2, h2

        # Exact pixel-center UVs in top-down atlas -> Blender bottom-up V
        u0 = (x2 + 0.5) / float(atlas_w)
        u1 = (x2 + w2 - 0.5) / float(atlas_w)
        v0 = 1.0 - (y2 + 0.5) / float(atlas_h)
        v1 = 1.0 - (y2 + h2 - 0.5) / float(atlas_h)

        # Corner UV mapping matching scene_lightmap.c:938-939:
        # k=0:(u0,v0), k=1:(u1,v0), k=2:(u0,v1), k=3:(u1,v1)
        bake_uvs = [(u0, v0), (u1, v0), (u0, v1), (u1, v1)]
        pts_b = [w2b(*p) for p in pat["pts"]]
        tuvs = pat["tex_uvs"]

        if pat["corners"] == 4:
            # Perimeter order: 0, 1, 3, 2 (reversed if flipped so geometric normal faces road!)
            order = [0, 2, 3, 1] if pat["flip"] else [0, 1, 3, 2]
        else:
            order = [0, 2, 1] if pat["flip"] else [0, 1, 2]

        verts = [bm.verts.new(pts_b[k]) for k in order]
        try:
            face = bm.faces.new(verts)
        except ValueError:
            continue
        face.material_index = mat_idx.get(pat["mat_key"], mat_idx[("PLAIN", 0)])
        face.smooth = False
        for loop, k in zip(face.loops, order):
            loop[uv_tex_layer].uv = tuvs[k]
            loop[uv_bake_layer].uv = bake_uvs[k]

    bm.to_mesh(mesh_bake)
    bm.free()
    # CRITICAL: Cycles bakes into uv_layers.active (UVMap_Bake), while shader nodes sample UVMap_Tex!
    mesh_bake.uv_layers["UVMap_Tex"].active_render = True
    mesh_bake.uv_layers["UVMap_Bake"].active = True
    for m in mat_list:
        mesh_bake.materials.append(m)
    obj_bake = bpy.data.objects.new("Bake_Atlas", mesh_bake)
    bpy.context.collection.objects.link(obj_bake)

    # --- 2. World_Extra (solid unpatched trim/grates) + World_Signs (alphabill FEED ME/FSOL + lightbox ceiling panels!) ---
    mesh_extra = bpy.data.meshes.new("World_Extra_Mesh")
    bm2 = bmesh.new()
    uv_tex2 = bm2.loops.layers.uv.new("UVMap_Tex")
    uv_bake2 = bm2.loops.layers.uv.new("UVMap_Bake")

    mesh_signs = bpy.data.meshes.new("World_Signs_Mesh")
    bm3 = bmesh.new()
    uv_tex3 = bm3.loops.layers.uv.new("UVMap_Tex")
    uv_bake3 = bm3.loops.layers.uv.new("UVMap_Bake")

    extra_count = 0
    signs_count = 0
    for rf in road_faces:
        if rf["idx"] in used_road:
            continue
        pts_b = [w2b(*p) for p in rf["pts"]]
        order = [0, 1, 3, 2]
        n = (pts_b[1] - pts_b[0]).cross(pts_b[3] - pts_b[0])
        if n.dot(rf["normal_b"]) < 0:
            order = [0, 2, 3, 1]
        verts = [bm2.verts.new(pts_b[k]) for k in order]
        try:
            face = bm2.faces.new(verts)
        except ValueError:
            continue
        face.material_index = mat_idx.get(("R", rf["tile"]), mat_idx[("PLAIN", 0)])
        for loop, k in zip(face.loops, order):
            loop[uv_tex2].uv = rf["uvs"][k]
            loop[uv_bake2].uv = (0.0, 0.0)
        extra_count += 1

    for fi, sf in enumerate(scn_faces):
        if fi in used_scn or sf["skip_render"]:
            continue
        pts_b = [w2b(*p) for p in sf["pts"]]
        order = [0, 1, 3, 2] if sf["corners"] == 4 else [0, 1, 2]
        mk = ("S", sf["tex"]) if sf["tex"] >= 0 else ("PLAIN", 0)
        if sf["non_caster"]:
            verts = [bm3.verts.new(pts_b[k]) for k in order]
            try:
                face = bm3.faces.new(verts)
            except ValueError:
                continue
            face.material_index = mat_idx.get(mk, mat_idx[("PLAIN", 0)])
            for loop, k in zip(face.loops, order):
                loop[uv_tex3].uv = sf["uvs"][k]
                loop[uv_bake3].uv = (0.0, 0.0)
            signs_count += 1
        else:
            verts = [bm2.verts.new(pts_b[k]) for k in order]
            try:
                face = bm2.faces.new(verts)
            except ValueError:
                continue
            face.material_index = mat_idx.get(mk, mat_idx[("PLAIN", 0)])
            for loop, k in zip(face.loops, order):
                loop[uv_tex2].uv = sf["uvs"][k]
                loop[uv_bake2].uv = (0.0, 0.0)
            extra_count += 1

    bm2.to_mesh(mesh_extra)
    bm2.free()
    for m in mat_list:
        mesh_extra.materials.append(m)
    obj_extra = bpy.data.objects.new("World_Extra", mesh_extra)
    bpy.context.collection.objects.link(obj_extra)

    bm3.to_mesh(mesh_signs)
    bm3.free()
    for m in mat_list:
        mesh_signs.materials.append(m)
    obj_signs = bpy.data.objects.new("World_Signs", mesh_signs)
    obj_signs.visible_shadow = False  # Non-caster boards & lightboxes emit & reflect without blocking light!
    bpy.context.collection.objects.link(obj_signs)
    print(f"[mesh] Bake_Atlas={len(mesh_bake.polygons)} polys, World_Extra={extra_count}, World_Signs={signs_count}")
    return obj_bake, obj_extra


# ---------------------------------------------------------------------------
# Path helpers (rclear & framp matching light_bake.c exactly)
# ---------------------------------------------------------------------------
def build_lap_path(rig):
    """Return main lap points (indices 0..288) and all path points (0..321)."""
    path = rig["path"]
    # Find branch break (large jump between consecutive path points)
    lap_end = len(path)
    for i in range(1, len(path)):
        dx = path[i][0] - path[i - 1][0]
        dz = path[i][2] - path[i - 1][2]
        if dx * dx + dz * dz > 12000.0 * 12000.0:
            lap_end = i
            break
    return path[:lap_end], path


def nearest_idx(pts, x, z):
    best = 0
    best_d = 1e30
    for i, p in enumerate(pts):
        d = (p[0] - x) ** 2 + (p[2] - z) ** 2
        if d < best_d:
            best_d = d
            best = i
    return best


def is_rcleared(lap_pts, x, z):
    idx = nearest_idx(lap_pts, x, z)
    for x0, z0, x1, z1 in RCLEAR_STRETCHES:
        a = nearest_idx(lap_pts, x0, z0)
        b = nearest_idx(lap_pts, x1, z1)
        if a <= b:
            if a <= idx <= b:
                return True
        else:
            if idx >= a or idx <= b:
                return True
    return False


def flood_ramp_at(lap_pts, x, z):
    n = len(lap_pts)
    keys = [(0.0, 1.0), (float(n), 1.0)]
    for fx, fz, share in FRAMP_MARKS:
        keys.append((float(nearest_idx(lap_pts, fx, fz)), share))
    keys.sort(key=lambda t: t[0])
    idx = float(nearest_idx(lap_pts, x, z))
    for k in range(1, len(keys)):
        if idx <= keys[k][0]:
            span = keys[k][0] - keys[k - 1][0]
            if span <= 0:
                return keys[k][1]
            t = (idx - keys[k - 1][0]) / span
            return keys[k - 1][1] + (keys[k][1] - keys[k - 1][1]) * t
    return 1.0


# ---------------------------------------------------------------------------
# Physical Light Rig Builder (OptiX-optimized continuous AREA strips!)
# ---------------------------------------------------------------------------
def set_light_range_falloff(ldata, max_dist):
    """Attach Cycles Ray Length smoothstep falloff so light decays cleanly to 0 at max_dist meters!"""
    if max_dist <= 0.0:
        return
    ldata.use_nodes = True
    nt = ldata.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputLight")
    em = nt.nodes.new("ShaderNodeEmission")
    em.inputs["Color"].default_value = (ldata.color[0], ldata.color[1], ldata.color[2], 1.0)
    lp = nt.nodes.new("ShaderNodeLightPath")
    mr = nt.nodes.new("ShaderNodeMapRange")
    mr.interpolation_type = "SMOOTHSTEP"
    mr.clamp = True
    mr.inputs["From Min"].default_value = 0.20
    mr.inputs["From Max"].default_value = max_dist
    mr.inputs["To Min"].default_value = 1.0
    mr.inputs["To Max"].default_value = 0.0
    nt.links.new(lp.outputs["Ray Length"], mr.inputs["Value"])
    nt.links.new(mr.outputs["Result"], em.inputs["Strength"])
    nt.links.new(em.outputs["Emission"], out.inputs["Surface"])


def add_area_light(coll, name, loc_b, aim_dir_b, tangent_b, sx, sy, color, power, spread_deg, max_dist=0.0):
    ldata = bpy.data.lights.new(name=name, type="AREA")
    ldata.shape = "RECTANGLE"
    ldata.size = sx
    ldata.size_y = sy
    ldata.color = color
    ldata.energy = power
    ldata.spread = math.radians(spread_deg)
    if max_dist > 0.0:
        set_light_range_falloff(ldata, max_dist)

    obj = bpy.data.objects.new(name=name, object_data=ldata)
    obj.location = loc_b
    # Build orthonormal frame: local -Z = aim_dir_b, local Y = tangent_b
    z_ax = -aim_dir_b.normalized()
    y_ax = tangent_b - z_ax * tangent_b.dot(z_ax)
    if y_ax.length < 1e-5:
        y_ax = Vector((0, 1, 0)) if abs(z_ax.y) < 0.9 else Vector((1, 0, 0))
        y_ax = y_ax - z_ax * y_ax.dot(z_ax)
    y_ax.normalize()
    x_ax = y_ax.cross(z_ax).normalized()
    y_ax = z_ax.cross(x_ax).normalized()
    rot = Matrix((
        (x_ax.x, y_ax.x, z_ax.x, 0.0),
        (x_ax.y, y_ax.y, z_ax.y, 0.0),
        (x_ax.z, y_ax.z, z_ax.z, 0.0),
        (0.0, 0.0, 0.0, 1.0),
    ))
    obj.matrix_world = Matrix.Translation(loc_b) @ rot
    obj.visible_camera = False
    coll.objects.link(obj)
    return obj


def build_lights(rig, bvh, cfg):
    """Build cleanly grouped physical lights in separate collections for 2-pass baking."""
    scene = bpy.context.scene
    coll_main = bpy.data.collections.new("Lights_Main")
    coll_fire = bpy.data.collections.new("Lights_Fire")
    coll_ice = bpy.data.collections.new("Lights_Ice")
    coll_prev = bpy.data.collections.new("Lights_PreviewOnly")
    for c in (coll_main, coll_fire, coll_ice, coll_prev):
        scene.collection.children.link(c)

    lap_pts, all_pts = build_lap_path(rig)

    # --- 1. Full Moon (SUN) + Night Sky World ---
    sun_data = bpy.data.lights.new(name="Moon", type="SUN")
    sun_data.color = cfg["moon_color"]
    sun_data.energy = cfg["moon_strength"]
    sun_data.angle = math.radians(cfg["moon_angle_deg"])
    sun_obj = bpy.data.objects.new(name="Moon", object_data=sun_data)
    # lighting.yaml sun_dir = [0.84, 0.52, -0.12] (Wipeout Y-up vector TOWARD moon)
    moon_to = w2b(0.84, 0.52, -0.12).normalized()
    sun_obj.rotation_euler = (-moon_to).to_track_quat("-Z", "Y").to_euler()
    coll_main.objects.link(sun_obj)

    world = bpy.data.worlds.new("Talons_Night_World")
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    sc = cfg["sky_color"]
    bg.inputs["Color"].default_value = (sc[0], sc[1], sc[2], 1.0)
    bg.inputs["Strength"].default_value = cfg["sky_strength"]
    scene.world = world

    # --- 2. Twin Overhead Road Strips (paired continuous AREA ribbons for 2x faster OptiX!) ---
    n_flood = 0
    for i in range(0, len(all_pts) - 1, 2):
        p0 = all_pts[i]
        p1 = all_pts[min(i + 2, len(all_pts) - 1)]
        # Don't span across the lap->branch jump!
        if i + 1 < len(all_pts):
            pm = all_pts[i + 1]
            if (pm[0] - p0[0]) ** 2 + (pm[2] - p0[2]) ** 2 > 9000.0 ** 2:
                continue
            if (p1[0] - pm[0]) ** 2 + (p1[2] - pm[2]) ** 2 > 9000.0 ** 2:
                p1 = pm
        dx = p1[0] - p0[0]
        dy = p1[1] - p0[1]
        dz = p1[2] - p0[2]
        seg_len = math.sqrt(dx * dx + dy * dy + dz * dz)
        if seg_len < 100.0 or seg_len > 12000.0:
            continue
        mid = ((p0[0] + p1[0]) * 0.5, (p0[1] + p1[1]) * 0.5, (p0[2] + p1[2]) * 0.5)
        horiz = math.sqrt(dx * dx + dz * dz)
        if horiz < 1.0:
            continue
        side_x, side_z = -dz / horiz, dx / horiz
        tang_b = w2b(dx, dy, dz).normalized()
        ramp = flood_ramp_at(lap_pts, mid[0], mid[2])

        # Find overhead ceiling clearance
        hit = bvh.ray_cast(w2b(mid[0], mid[1] + 180.0, mid[2]), Vector((0, 0, 1)), 4.5)
        ceil_h = (hit[3] + 0.18) if hit[0] is not None else 4.5
        up_h = min(1.55, max(0.55, ceil_h * 0.72))

        seg_m = seg_len * SCALE
        if cfg.get("flood_rhythm"):
            # Kinetic dance of light & shadow: discrete bright industrial bay fixtures separated by deep shadow valleys!
            slot_idx = (i // 2) % 4
            if slot_idx in (1, 2):
                continue
            # Alternate crisp cool metal-halide bays with occasional warm industrial sodium accent bays in sheltered sections
            bay_col = cfg["flood_warm_color"] if ((i // 8) % 3 == 2) else cfg["flood_color"]
            bay_len = seg_m * (0.72 if slot_idx == 0 else 0.38)
            bay_gain = 1.65 if slot_idx == 0 else 0.55
            for sgn in (-1.0, 1.0):
                lx = mid[0] + side_x * sgn * 840.0
                lz = mid[2] + side_z * sgn * 840.0
                loc_b = w2b(lx, mid[1], lz) + Vector((0, 0, up_h))
                power = cfg["flood_power"] * seg_m * ramp * bay_gain
                add_area_light(
                    coll_main, f"Flood_{i}_{int(sgn>0)}", loc_b,
                    Vector((0, 0, -1)), tang_b,
                    cfg["flood_width"], bay_len,
                    bay_col, power, cfg["flood_spread_deg"],
                )
                n_flood += 1
        else:
            for sgn in (-1.0, 1.0):
                # Each strip centered over half of road (~880 units from centerline)
                lx = mid[0] + side_x * sgn * 880.0
                lz = mid[2] + side_z * sgn * 880.0
                loc_b = w2b(lx, mid[1], lz) + Vector((0, 0, up_h))
                power = cfg["flood_power"] * seg_m * ramp
                add_area_light(
                    coll_main, f"Flood_{i}_{int(sgn>0)}", loc_b,
                    Vector((0, 0, -1)), tang_b,
                    cfg["flood_width"], seg_m * 0.98,
                    cfg["flood_color"], power, cfg["flood_spread_deg"],
                )
                n_flood += 1

    # --- 3. Molten Furnace Trenches along BOTH outer track curbs (respecting ALL 4 rclear!) ---
    n_furn = 0
    lb_furn_lights = []  # Stored into nrace01.light (hung=4) for dynamic ships, trusses & sprites!
    for i in range(0, len(all_pts) - 1, 2):
        if cfg["furnace_main_power"] <= 0.0 and cfg["furnace_core_power"] <= 0.0:
            break
        p0 = all_pts[i]
        p1 = all_pts[min(i + 2, len(all_pts) - 1)]
        if i + 1 < len(all_pts):
            pm = all_pts[i + 1]
            if (pm[0] - p0[0]) ** 2 + (pm[2] - p0[2]) ** 2 > 9000.0 ** 2:
                continue
            if (p1[0] - pm[0]) ** 2 + (p1[2] - pm[2]) ** 2 > 9000.0 ** 2:
                p1 = pm
        dx = p1[0] - p0[0]
        dy = p1[1] - p0[1]
        dz = p1[2] - p0[2]
        seg_len = math.sqrt(dx * dx + dy * dy + dz * dz)
        if seg_len < 100.0 or seg_len > 12000.0:
            continue
        mid = ((p0[0] + p1[0]) * 0.5, (p0[1] + p1[1]) * 0.5, (p0[2] + p1[2]) * 0.5)
        if is_rcleared(lap_pts, mid[0], mid[2]):
            continue
        horiz = math.sqrt(dx * dx + dz * dz)
        if horiz < 1.0:
            continue
        side_x, side_z = -dz / horiz, dx / horiz
        tang_b = w2b(dx, dy, dz).normalized()
        seg_m = seg_len * SCALE

        for sgn in (-1.0, 1.0):
            out_b = Vector((side_x * sgn, side_z * sgn, 0.0)).normalized()
            road_c = w2b(mid[0], mid[1], mid[2])
            probe_o = road_c + Vector((0, 0, 0.45))
            hit_wall = bvh.ray_cast(probe_o, out_b, 6.0)
            wall_dist = hit_wall[3] if hit_wall[0] is not None else 3.4
            trench_d = max(2.05, min(wall_dist - 0.35, 2.85))
            trench_loc = road_c + out_b * trench_d + Vector((0, 0, 0.06))

            # (a) Main deep fiery furnace uplight aimed UP and slightly OUTWARD at walls & ceiling pipes!
            aim_up = (Vector((0, 0, 1.0)) + out_b * 0.38).normalized()
            add_area_light(
                coll_fire, f"FurnMain_{i}_{int(sgn>0)}", trench_loc,
                aim_up, tang_b,
                0.65, seg_m * 0.98,
                cfg["furnace_main_color"], cfg["furnace_main_power"] * seg_m, 128.0,
            )

            # (b) Super-hot molten scarlet-orange seam strip right against lower wall base & recessed vents!
            seam_d = max(1.95, wall_dist - 0.24)
            seam_loc = road_c + out_b * seam_d + Vector((0, 0, 0.08))
            aim_wall = (out_b * 0.72 + Vector((0, 0, 0.69))).normalized()
            add_area_light(
                coll_fire, f"FurnCore_{i}_{int(sgn>0)}", seam_loc,
                aim_wall, tang_b,
                0.32, seg_m * 0.98,
                cfg["furnace_core_color"], cfg["furnace_core_power"] * seg_m, 118.0,
                max_dist=cfg.get("furnace_core_range", 2.5),
            )

            # (c) Diffuse warm fiery curb-spill ribbon grazing INWARD onto outer road & chevrons (deep crimson, no yellow spots!)
            if cfg["furnace_curb_spill"] > 0.0:
                lip_loc = road_c + out_b * 2.02 + Vector((0, 0, 0.44))
                aim_in = (-out_b * 0.78 + Vector((0, 0, -0.62))).normalized()
                mc = cfg["furnace_main_color"]
                fc = cfg["furnace_core_color"]
                spill_col = (1.0, 0.5 * mc[1] + 0.5 * fc[1] * 0.45, 0.5 * mc[2] + 0.5 * fc[2] * 0.45)
                lobj = add_area_light(
                    coll_fire, f"FurnRoad_{i}_{int(sgn>0)}", lip_loc,
                    aim_in, tang_b,
                    0.50, seg_m * 0.98,
                    spill_col, cfg["furnace_curb_spill"] * seg_m, 118.0,
                    max_dist=2.5,
                )
                lobj.visible_glossy = False

            # Record runtime LbLight (hung=4) for dynamic ships, alpha trusses & billboard sprites!
            wx = trench_loc.x / SCALE
            wy = trench_loc.z / SCALE
            wz = trench_loc.y / SCALE
            mc = cfg["furnace_main_color"]
            cc = cfg["furnace_core_color"]
            r_s = 6000000.0 * cfg["lb_red_scale"]
            lb_furn_lights.append({
                "at": (wx, wy, wz),
                "n": (side_x * sgn * 0.35, 0.93, side_z * sgn * 0.35),
                "rgb": (r_s * (0.65 * mc[0] + 0.35 * cc[0]),
                        r_s * (0.65 * mc[1] + 0.35 * cc[1]),
                        r_s * (0.65 * mc[2] + 0.35 * cc[2])),
                "size": 280.0, "omni": 0.25, "weight": 850.0, "hung": 4, "keeps": 0,
            })
            n_furn += 1

    # --- 4. Hyper-local Electric Icy-Blue Coolant Pipes (Preset A ONLY, Ray Length clamped!) ---
    n_ice = 0
    lb_ice_lights = []
    if cfg["ice_enabled"]:
        ice_pts = rig["ice"]
        for idx in range(0, len(ice_pts), 3):
            px, py, pz = ice_pts[idx]
            loc_b = w2b(px, py - 60.0, pz)
            ldata = bpy.data.lights.new(name=f"Ice_{idx}", type="POINT")
            ldata.color = cfg["ice_color"]
            ldata.energy = cfg["ice_power"]
            ldata.shadow_soft_size = 0.24
            set_light_range_falloff(ldata, cfg.get("ice_range", 1.9))
            obj = bpy.data.objects.new(name=f"Ice_{idx}", object_data=ldata)
            obj.location = loc_b
            obj.visible_camera = False
            coll_ice.objects.link(obj)
            n_ice += 1

            i_s = 5000000.0 * cfg["lb_ice_scale"]
            ic = cfg["ice_color"]
            lb_ice_lights.append({
                "at": (px, py - 80.0, pz),
                "n": (0.0, -1.0, 0.0),
                "rgb": (i_s * ic[0], i_s * ic[1], i_s * ic[2]),
                "size": 220.0, "omni": 0.45, "weight": 450.0, "hung": 6, "keeps": 0,
            })

    # --- 4b. Connecting Tunnel: Crisp Silver-Blue Full Moonlight (+ Icy Cryo in B, Furnace Red in C, Pure Moonlight in Z) ---
    n_tun_moon = 0
    tun_ice = cfg.get("tunnel_moon_ice", False)
    tun_red = cfg.get("tunnel_moon_red", False)
    tun_moon_only = cfg.get("tunnel_moon_only", False)
    if tun_ice or tun_red or tun_moon_only:
        i_mouth = nearest_idx(lap_pts, 26349.0, -86266.0)
        i_exit = nearest_idx(lap_pts, -18187.0, -99013.0)
        for i in range(max(0, i_mouth - 1), min(len(lap_pts) - 2, i_exit + 2), 2):
            p0 = lap_pts[i]
            p1 = lap_pts[min(i + 2, len(lap_pts) - 1)]
            dx, dy, dz = p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]
            seg_len = math.sqrt(dx * dx + dy * dy + dz * dz)
            horiz = math.sqrt(dx * dx + dz * dz)
            if seg_len < 100.0 or seg_len > 12000.0 or horiz < 1.0:
                continue
            mid = ((p0[0] + p1[0]) * 0.5, (p0[1] + p1[1]) * 0.5, (p0[2] + p1[2]) * 0.5)
            side_x, side_z = -dz / horiz, dx / horiz
            tang_b = w2b(dx, dy, dz).normalized()
            road_c = w2b(mid[0], mid[1], mid[2])
            seg_m = seg_len * SCALE
            # Smooth fade at tunnel mouth & exit
            t_in = min(1.0, max(0.0, (i - (i_mouth - 1)) / 4.0))
            t_out = min(1.0, max(0.0, ((i_exit + 1) - i) / 4.0))
            env = min(t_in, t_out)
            if env <= 0.05:
                continue

            # (a) Crisp silver-blue moonlight beam shining DOWN through the meshed ceiling grates!
            hit_c = bvh.ray_cast(road_c + Vector((0, 0, 0.35)), Vector((0, 0, 1)), 8.0)
            ceil_h = (hit_c[3] + 0.35) if hit_c[0] is not None else 3.2
            moon_aim = Vector((-0.34, -0.14, -0.93)).normalized()
            moon_loc = road_c + Vector((0, 0, ceil_h + 1.8)) - moon_aim * 0.8
            moon_pwr = (96.0 if tun_moon_only else 72.0) * seg_m * env
            add_area_light(
                coll_main, f"TunMoon_{i}", moon_loc, moon_aim, tang_b,
                2.6, seg_m * 0.96, (0.58, 0.80, 1.0), moon_pwr, 16.0 if tun_moon_only else 20.0,
            )
            # (b) Soft cool moonlit fill inside the vault so dark concrete arches & road stay crisp and readable
            fill_loc = road_c + Vector((0, 0, max(0.9, ceil_h - 0.30)))
            add_area_light(
                coll_main, f"TunFill_{i}", fill_loc, Vector((0, 0, -1)), tang_b,
                1.4, seg_m * 0.95, (0.38, 0.62, 1.0), (14.0 if tun_moon_only else 19.0) * seg_m * env, 108.0,
            )
            n_tun_moon += 1

            if tun_moon_only:
                continue

            # (c) Cove uplights along both outer connecting tunnel walls: electric icy blue (B) or molten furnace red (C)!
            for sgn in (-1.0, 1.0):
                out_b = Vector((side_x * sgn, side_z * sgn, 0.0)).normalized()
                hit_w = bvh.ray_cast(road_c + Vector((0, 0, 0.45)), out_b, 6.0)
                wall_d = hit_w[3] if hit_w[0] is not None else 3.2
                cove_d = max(1.95, min(wall_d - 0.35, 2.75))
                cove_loc = road_c + out_b * cove_d + Vector((0, 0, 0.14))
                cove_aim = (out_b * 0.48 + Vector((0, 0, 0.88))).normalized()
                wx, wy, wz = cove_loc.x / SCALE, cove_loc.z / SCALE, cove_loc.y / SCALE
                if tun_ice:
                    add_area_light(
                        coll_ice, f"TunIce_{i}_{int(sgn>0)}", cove_loc, cove_aim, tang_b,
                        0.50, seg_m * 0.96, (0.06, 0.58, 1.0), 58.0 * seg_m * env, 105.0,
                        max_dist=4.4,
                    )
                    n_ice += 1
                    i_s = 5000000.0 * cfg["lb_ice_scale"] * env
                    lb_ice_lights.append({
                        "at": (wx, wy, wz),
                        "n": (side_x * sgn * 0.35, 0.93, side_z * sgn * 0.35),
                        "rgb": (i_s * 0.08, i_s * 0.58, i_s * 1.0),
                        "size": 260.0, "omni": 0.35, "weight": 750.0, "hung": 6, "keeps": 0,
                    })
                else:
                    mc = cfg["furnace_main_color"]
                    cc = cfg["furnace_core_color"]
                    add_area_light(
                        coll_fire, f"TunFire_{i}_{int(sgn>0)}", cove_loc, cove_aim, tang_b,
                        0.52, seg_m * 0.96, mc, 78.0 * seg_m * env, 105.0,
                        max_dist=4.6,
                    )
                    n_furn += 1
                    r_s = 6000000.0 * cfg["lb_red_scale"] * env
                    lb_furn_lights.append({
                        "at": (wx, wy, wz),
                        "n": (side_x * sgn * 0.35, 0.93, side_z * sgn * 0.35),
                        "rgb": (r_s * (0.65 * mc[0] + 0.35 * cc[0]),
                                r_s * (0.65 * mc[1] + 0.35 * cc[1]),
                                r_s * (0.65 * mc[2] + 0.35 * cc[2])),
                        "size": 280.0, "omni": 0.25, "weight": 850.0, "hung": 4, "keeps": 0,
                    })
        print(f"[lights] Connecting tunnel moon+{'ice' if tun_ice else 'red'} segments={n_tun_moon}")

    # --- 5. Preview-only electric-blue ship exhaust light at 0:00.8 starting straight! ---
    # Placed right where FEISAR sits in uploaded_media_1796293069772.jpg (disabled during bake!)
    ex_data = bpy.data.lights.new(name="Preview_ShipExhaust", type="POINT")
    ex_data.color = (0.12, 0.40, 1.0)
    ex_data.energy = cfg["prev_exhaust_power"]
    ex_data.shadow_soft_size = 0.12
    ex_obj = bpy.data.objects.new(name="Preview_ShipExhaust", object_data=ex_data)
    ex_obj.location = w2b(-40200.0, -230.0, 19850.0)
    ex_obj.visible_camera = False
    coll_prev.objects.link(ex_obj)

    print(f"[lights] Flood strips={n_flood}, Furnace segments={n_furn}, Coolant={n_ice}")
    return {
        "main": coll_main, "fire": coll_fire, "ice": coll_ice, "prev": coll_prev,
        "lb_furn": lb_furn_lights, "lb_ice": lb_ice_lights,
    }


# ---------------------------------------------------------------------------
# Cycles OptiX Setup
# ---------------------------------------------------------------------------
def configure_optix(scene, samples, max_bounces, use_denoising=True):
    scene.render.engine = "CYCLES"
    scene.cycles.device = "GPU"
    prefs = bpy.context.preferences.addons["cycles"].preferences
    prefs.compute_device_type = "OPTIX"
    prefs.get_devices()
    gpu_names = []
    for dev in prefs.devices:
        dev.use = (dev.type == "OPTIX")
        if dev.use:
            gpu_names.append(dev.name)
    if not gpu_names:
        prefs.compute_device_type = "CUDA"
        prefs.get_devices()
        for dev in prefs.devices:
            dev.use = (dev.type == "CUDA")
            if dev.use:
                gpu_names.append(dev.name)
    scene.cycles.samples = samples
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = 0.02
    scene.cycles.use_denoising = use_denoising
    scene.cycles.denoiser = "OPTIX" if gpu_names else "OPENIMAGEDENOISE"
    scene.cycles.max_bounces = max_bounces
    scene.cycles.diffuse_bounces = max_bounces
    scene.cycles.glossy_bounces = min(4, max_bounces)
    scene.cycles.transparent_max_bounces = 8
    scene.cycles.use_light_tree = True
    scene.cycles.sample_clamp_direct = 18.0
    scene.cycles.sample_clamp_indirect = 8.0
    print(f"[optix] GPUs={gpu_names}, samples={samples}, bounces={max_bounces}, denoise={scene.cycles.denoiser if use_denoising else 'OFF'}")


# ---------------------------------------------------------------------------
# Atlas Post-Processing & Binary Writer (nrace01.light, .png, -over.png)
# ---------------------------------------------------------------------------
def img_to_numpy_topdown(img_name, w, h):
    """Read Blender float32 image (bottom-up RGBA) -> top-down (h, w, 3) float32 array."""
    img = bpy.data.images[img_name]
    buf = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(buf)
    arr = buf.reshape((h, w, 4))[::-1, :, :3].copy()
    return np.maximum(arr, 0.0)


def pad_patches_topdown(arr, patches, smooth_passes=1):
    """Patch-local denoise + fill unused upper-right triangle half + 2px clamp border around every patch rect."""
    h_tot, w_tot, _ = arr.shape
    out = np.zeros_like(arr)
    for pat in patches:
        x, y, w, h = pat["x2"], pat["y2"], pat["w2"], pat["h2"]
        sub = arr[y:y + h, x:x + w, :].copy()
        # For triangles (corners==3), mirror/clamp unused upper-right half (a + b > 1) onto hypotenuse FIRST!
        if pat["corners"] == 3 and w > 1 and h > 1:
            yy, xx = np.mgrid[0:h, 0:w]
            a = xx / float(w - 1)
            b = yy / float(h - 1)
            mask = (a + b) > 1.001
            if np.any(mask):
                over = 0.5 * (a[mask] + b[mask] - 1.0)
                sa = np.clip((a[mask] - over) * (w - 1), 0, w - 1).round().astype(np.int32)
                sb = np.clip((b[mask] - over) * (h - 1), 0, h - 1).round().astype(np.int32)
                sub[mask] = sub[sb, sa]
        # Gentle separable 1-2-1 patch-local smoothing to remove any Monte Carlo fireflies cleanly!
        for _ in range(smooth_passes):
            if w >= 3:
                p = np.pad(sub, ((0, 0), (1, 1), (0, 0)), mode="edge")
                sub = 0.25 * p[:, :-2, :] + 0.50 * p[:, 1:-1, :] + 0.25 * p[:, 2:, :]
            if h >= 3:
                p = np.pad(sub, ((1, 1), (0, 0), (0, 0)), mode="edge")
                sub = 0.25 * p[:-2, :, :] + 0.50 * p[1:-1, :, :] + 0.25 * p[2:, :, :]
        out[y:y + h, x:x + w, :] = sub
        # 2px clamp border dilation around each patch
        for d in (1, 2):
            if x - d >= 0:
                out[y:y + h, x - d] = sub[:, 0]
            if x + w - 1 + d < w_tot:
                out[y:y + h, x + w - 1 + d] = sub[:, w - 1]
            xlo = max(0, x - d)
            xhi = min(w_tot, x + w + d)
            if y - d >= 0:
                out[y - d, xlo:xhi] = out[y, xlo:xhi]
            if y + h - 1 + d < h_tot:
                out[y + h - 1 + d, xlo:xhi] = out[y + h - 1, xlo:xhi]
    return out


def save_png_rgb(path, u8_rgb):
    """Bit-exact fast PNG writer for top-down (H, W, 3) uint8 RGB numpy array (zero color-management risk)."""
    h, w, _ = u8_rgb.shape
    raw = b"".join(b"\x00" + u8_rgb[y].tobytes() for y in range(h))
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def encode_irradiance_png(hdr_topdown):
    """Exact lb_kept_light encoding (light_bake.c:3704): round(((E/(E+1))^(1/2.2))*255 + bayer)."""
    h, w, _ = hdr_topdown.shape
    # Ordered 4x4 Bayer dither for silky smooth dark gradients
    bayer = np.array([
        [0,  8,  2, 10],
        [12, 4, 14,  6],
        [3, 11,  1,  9],
        [15, 7, 13,  5],
    ], dtype=np.float32) / 16.0
    dith = np.tile(bayer, ((h + 3) // 4, (w + 3) // 4))[:h, :w, None]
    e = np.maximum(hdr_topdown, 0.0)
    x = e / (e + 1.0)
    y = np.power(np.clip(x, 0.0, 1.0), 1.0 / 2.2) * 255.0 + dith
    return np.clip(y, 0.0, 255.0).astype(np.uint8)


def compute_over_glow(fire_hdr, ice_hdr, patches, cfg):
    """Compute subtle, physically-shadowed per-texel RGB screen-blend glow (nrace01-over.png) for scenery patches."""
    h, w, _ = fire_hdr.shape
    over = np.zeros((h, w, 3), dtype=np.float32)

    # Furnace incandescent glow: stays DEEP BLOOD-CRIMSON on walls, shifting scarlet-orange ONLY at hottest seam cores!
    fg = np.maximum(fire_hdr, 0.0) * cfg["over_gain"]
    fmax = np.maximum(fg[:, :, 0], np.maximum(fg[:, :, 1], fg[:, :, 2]))
    cap = cfg.get("over_cap", 0.60)
    # Steep power curve so faint bounce stays dark/textured and ONLY intense furnace light glows incandescently!
    v = cap * (fmax / (1.0 + fmax)) * np.clip((fmax - 0.06) / 0.35, 0.0, 1.0)
    ratio = fg / np.maximum(fmax[:, :, None], 1e-6)
    # Keep fire rich saturated crimson (not pastel!)
    fire_srgb = np.clip(v[:, :, None] * np.power(np.clip(ratio, 0.0, 1.0), 1.15), 0.0, 1.0)

    # Molten orange-gold core shift ONLY in the hottest curb seam & vent cores (fmax > 1.2)
    hot = np.clip((fmax - 1.1) / 3.5, 0.0, 1.0)
    hot_p = (hot ** 2.2) * cfg["over_hot"] * cap
    fire_srgb[:, :, 1] = np.clip(fire_srgb[:, :, 1] + 0.36 * hot_p, 0.0, 1.0)
    fire_srgb[:, :, 2] = np.clip(fire_srgb[:, :, 2] + 0.08 * (hot ** 3.0) * cfg["over_hot"] * cap, 0.0, 1.0)
    over += fire_srgb

    # Coolant / connecting-tunnel electric icy-blue glow
    if (cfg["ice_enabled"] or cfg.get("tunnel_moon_ice")) and cfg["over_ice_gain"] > 0.0 and ice_hdr is not None:
        ig = np.maximum(ice_hdr, 0.0) * cfg["over_ice_gain"]
        imax = np.maximum(ig[:, :, 0], np.maximum(ig[:, :, 1], ig[:, :, 2]))
        icap = cfg.get("over_ice_cap", 0.65)
        iv = icap * (imax / (1.0 + imax)) * np.clip((imax - 0.05) / 0.30, 0.0, 1.0)
        iratio = ig / np.maximum(imax[:, :, None], 1e-6)
        ice_srgb = np.clip(iv[:, :, None] * np.power(np.clip(iratio, 0.0, 1.0), 1.10), 0.0, 1.0)
        ihot = (np.clip((imax - 1.2) / 3.0, 0.0, 1.0) ** 2.0) * icap
        ice_srgb[:, :, 0] = np.clip(ice_srgb[:, :, 0] + 0.25 * ihot, 0.0, 1.0)
        ice_srgb[:, :, 1] = np.clip(ice_srgb[:, :, 1] + 0.20 * ihot, 0.0, 1.0)
        over = 1.0 - (1.0 - np.clip(over, 0.0, 1.0)) * (1.0 - ice_srgb)

    # Zero out road patches (SCENE_REDMAP_TAG applies to scenery only; road uses lm_page + reflections!)
    for pat in patches:
        if pat["road"]:
            x, y, pw, ph = pat["x2"], pat["y2"], pat["w2"], pat["h2"]
            over[max(0, y - 2):min(h, y + ph + 2), max(0, x - 2):min(w, x + pw + 2)] = 0.0

    over = pad_patches_topdown(over, patches, smooth_passes=1)
    bayer = np.array([
        [0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]
    ], dtype=np.float32) / 16.0
    dith = np.tile(bayer, ((h + 3) // 4, (w + 3) // 4))[:h, :w, None]
    return np.clip(over * 255.0 + dith, 0.0, 255.0).astype(np.uint8)


def write_light_binary(path, atlas_w, atlas_h, patches, base_lamps, light_info, cfg):
    """Write exact nrace01.light binary (LbKept + LbPatch[N] + LbLight[M])."""
    # Keep drawn fixtures (hung==0) from base nrace01.light, then append preset hung lights (furnace + ice)
    fixtures = [l for l in base_lamps if l["hung"] == 0]
    hung_list = []
    # Keep road hung lights scaled by preset flood ratio so dynamic ships catch overhead strips too!
    flood_scale = cfg["flood_power"] / 185.0
    for l in base_lamps:
        if l["hung"] == 1:
            c = dict(l)
            fc = cfg["flood_color"]
            c["rgb"] = (l["rgb"][0] * flood_scale * fc[0],
                        l["rgb"][1] * flood_scale * fc[1],
                        l["rgb"][2] * flood_scale * fc[2])
            hung_list.append(c)
    hung_list.extend(light_info["lb_furn"])
    hung_list.extend(light_info["lb_ice"])

    # Respect LB_LIGHTS = 8000 cap
    if len(fixtures) + len(hung_list) > 7900:
        hung_list = hung_list[:7900 - len(fixtures)]

    all_lamps = fixtures + hung_list
    n_hung = len(hung_list)

    with open(path, "wb") as f:
        f.write(struct.pack(
            "<6I9f",
            LB_MAGIC, len(patches), len(all_lamps), n_hung, atlas_w, atlas_h,
            *cfg["lb_sky"], *cfg["lb_horizon"], *cfg["lb_sun"],
        ))
        for pat in patches:
            p0 = pat["p0"]
            d = pat["d"]
            f.write(struct.pack(
                "<3i9h2H4B2x",
                p0[0], p0[1], p0[2],
                d[0][0], d[0][1], d[0][2],
                d[1][0], d[1][1], d[1][2],
                d[2][0], d[2][1], d[2][2],
                pat["x2"], pat["y2"], pat["w2"], pat["h2"],
                pat["corners"], pat["road"],
            ))
        for l in all_lamps:
            f.write(struct.pack(
                "<3f3f3f3f2B2x",
                l["at"][0], l["at"][1], l["at"][2],
                l["n"][0], l["n"][1], l["n"][2],
                l["rgb"][0], l["rgb"][1], l["rgb"][2],
                l["size"], l["omni"], l["weight"],
                l["hung"], l["keeps"],
            ))
    print(f"[write] {path}: {len(patches)} patches, {len(all_lamps)} lamps (hung={n_hung}), {atlas_w}x{atlas_h}")


# ---------------------------------------------------------------------------
# Camera Preview Renderer (Hero 0:00.8 + 6 benchmark poses + contact sheet!)
# ---------------------------------------------------------------------------
def setup_camera_pose(cam_obj, cx, cy, cz, heading_deg, up_deg, fov_deg):
    wx, wy, wz = -cx, +cy, -cz
    loc_b = w2b(wx, wy, wz)
    hd = math.radians(heading_deg)
    up = math.radians(up_deg)
    # Wipeout ahead: (sin(h)*cos(u), sin(u), cos(h)*cos(u)) -> Blender (X, Z, Y)
    ahead_b = Vector((math.sin(hd) * math.cos(up), math.cos(hd) * math.cos(up), math.sin(up))).normalized()
    cam_obj.location = loc_b
    cam_obj.rotation_euler = ahead_b.to_track_quat("-Z", "Y").to_euler()
    cam_obj.data.lens_unit = "FOV"
    cam_obj.data.angle = math.radians(fov_deg)
    cam_obj.data.clip_start = 0.05
    cam_obj.data.clip_end = 500.0


def render_previews(mats, lights_dict, cfg, samples=64):
    os.makedirs(cfg["preview_dir"], exist_ok=True)
    scene = bpy.context.scene
    set_materials_mode(mats, cfg, "preview_pbr")

    # Enable all lights including preview ship exhaust!
    lights_dict["main"].hide_render = False
    lights_dict["fire"].hide_render = False
    lights_dict["ice"].hide_render = not (cfg["ice_enabled"] or cfg.get("tunnel_moon_ice"))
    lights_dict["prev"].hide_render = False

    configure_optix(scene, samples=samples, max_bounces=8, use_denoising=True)
    scene.view_settings.view_transform = "AgX"
    try:
        scene.view_settings.look = "AgX - Punchy"
    except Exception:
        scene.view_settings.look = "None"
    scene.view_settings.exposure = 0.15
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGB"

    cam_data = bpy.data.cameras.new("PreviewCam")
    cam_obj = bpy.data.objects.new("PreviewCam", cam_data)
    scene.collection.objects.link(cam_obj)
    scene.camera = cam_obj

    rendered_paths = []
    for name, cx, cy, cz, hd, up, fov, is_hero in CAM_POSES:
        setup_camera_pose(cam_obj, cx, cy, cz, hd, up, fov)
        scene.render.resolution_x = 1280 if is_hero else 800
        scene.render.resolution_y = 720 if is_hero else 450
        scene.render.resolution_percentage = 100
        out_p = os.path.join(cfg["preview_dir"], f"{name}.png")
        scene.render.filepath = out_p
        # Only show simulated ship exhaust on starting-straight hero shot!
        lights_dict["prev"].hide_render = not is_hero
        t0 = time.time()
        bpy.ops.render.render(write_still=True)
        print(f"[preview] {name}.png rendered in {time.time()-t0:.1f}s")
        rendered_paths.append((name, out_p))

    bpy.data.objects.remove(cam_obj, do_unlink=True)
    return rendered_paths


def render_baked_engine_sim(obj_bake, obj_extra, mats, lights_dict, cfg, png_irr_path, png_over_path):
    """
    Render the EXACT in-engine baked look using ONLY our exported nrace01.png + nrace01-over.png
    decoded via wohr.dll's exact lb_film + screen-blend formula (with glossy road reflections)!
    Verifies zero UV/normal/seam/clamping artifacts in the actual files wohr.dll loads!
    """
    scene = bpy.context.scene
    # Load our exported PNGs and simulate wohr.dll's exact shader math in shader nodes!
    irr_img = bpy.data.images.load(png_irr_path, check_existing=False)
    irr_img.colorspace_settings.name = "Non-Color"
    over_img = bpy.data.images.load(png_over_path, check_existing=False)
    over_img.colorspace_settings.name = "Non-Color"

    # Compute decoded sRGB lighting image via exact wohr.dll lb_kept_light + lb_film_white!
    w, h = irr_img.size
    buf = np.empty(w * h * 4, dtype=np.float32)
    irr_img.pixels.foreach_get(buf)
    raw = buf.reshape((h, w, 4))[:, :, :3]
    x = np.clip(np.power(np.clip(raw, 0.0, 1.0), 2.2), 0.0, 0.985)
    E = x / (1.0 - x)
    # Exact lb_film(E) (LB_WHITE=3.2, LB_GAMMA=2.4)
    top = np.maximum(E[:, :, 0], np.maximum(E[:, :, 1], E[:, :, 2]))[:, :, None]
    k = LB_WHITE / (top + LB_WHITE)
    lit_srgb = np.power(np.clip(E * k, 0.0, 2.0), 1.0 / LB_GAMMA)
    # Pack half-scaled (lit_srgb / 2.0) into linear float image for shader node multiply * 2.0
    sim_img = bpy.data.images.new("__sim_lit", width=w, height=h, alpha=False, float_buffer=True)
    sim_rgba = np.ones((h, w, 4), dtype=np.float32)
    sim_rgba[:, :, :3] = lit_srgb
    sim_img.colorspace_settings.name = "Non-Color"
    sim_img.pixels.foreach_set(sim_rgba.ravel())

    # Temporarily assign baked-verification shader to Bake_Atlas materials
    saved_links = []
    for key, mat in mats.items():
        kind, num = key
        nt = mat.node_tree
        out = nt.nodes.get("Material Output")
        tex = nt.nodes.get("TEX_ALBEDO")
        if not out:
            continue
        # Save old surface link
        old_from = out.inputs["Surface"].links[0].from_socket if out.inputs["Surface"].links else None
        saved_links.append((mat, old_from))

        uv_b = nt.nodes.new("ShaderNodeUVMap")
        uv_b.uv_map = "UVMap_Bake"
        n_lit = nt.nodes.new("ShaderNodeTexImage")
        n_lit.image = sim_img
        nt.links.new(uv_b.outputs["UV"], n_lit.inputs["Vector"])

        n_ov = nt.nodes.new("ShaderNodeTexImage")
        n_ov.image = over_img
        nt.links.new(uv_b.outputs["UV"], n_ov.inputs["Vector"])

        # Base color in sRGB-like display space approximated via linear -> gamma -> mult -> screen -> linear
        # For exact visual verification: Emission = linear(clamp(tex_srgb * lit_srgb, 0, 1) + over * (1 - dst))
        # Using Blender nodes cleanly:
        em = nt.nodes.new("ShaderNodeEmission")
        if tex:
            # Convert tex (Blender linear) back to sRGB via pow(1/2.2)
            t_srgb = nt.nodes.new("ShaderNodeGamma")
            t_srgb.inputs["Gamma"].default_value = 1.0 / 2.2
            nt.links.new(tex.outputs["Color"], t_srgb.inputs["Color"])

            if kind == "S" and num in (10, 13, 14):
                # Glowing board: pure bright texture
                final_srgb = t_srgb.outputs["Color"]
            else:
                mul = nt.nodes.new("ShaderNodeVectorMath")
                mul.operation = "MULTIPLY"
                nt.links.new(t_srgb.outputs["Color"], mul.inputs[0])
                nt.links.new(n_lit.outputs["Color"], mul.inputs[1])

                # Clamp dst to [0,1] then Screen blend with over (1 - (1-dst)*(1-over))
                dst_clamp = nt.nodes.new("ShaderNodeVectorMath")
                dst_clamp.operation = "MINIMUM"
                dst_clamp.inputs[1].default_value = (1.0, 1.0, 1.0)
                nt.links.new(mul.outputs["Vector"], dst_clamp.inputs[0])

                inv_dst = nt.nodes.new("ShaderNodeVectorMath")
                inv_dst.operation = "SUBTRACT"
                inv_dst.inputs[0].default_value = (1.0, 1.0, 1.0)
                nt.links.new(dst_clamp.outputs["Vector"], inv_dst.inputs[1])

                add_ov = nt.nodes.new("ShaderNodeVectorMath")
                add_ov.operation = "MULTIPLY_ADD"
                nt.links.new(n_ov.outputs["Color"], add_ov.inputs[0])
                nt.links.new(inv_dst.outputs["Vector"], add_ov.inputs[1])
                nt.links.new(dst_clamp.outputs["Vector"], add_ov.inputs[2])
                final_srgb = add_ov.outputs["Vector"]

            # Back to linear for Blender output (with Standard sRGB view transform!)
            to_lin = nt.nodes.new("ShaderNodeGamma")
            to_lin.inputs["Gamma"].default_value = 2.2
            nt.links.new(final_srgb, to_lin.inputs["Color"])

            if kind == "R" and mat["wo_mtype"] in ("asphalt", "paint", "pad"):
                # Simulate glossy wet track mirror reflection of the baked scenery!
                gloss = nt.nodes.new("ShaderNodeBsdfGlossy")
                gloss.inputs["Roughness"].default_value = cfg["prev_road_rough"]
                gloss.inputs["Color"].default_value = (0.55, 0.52, 0.58, 1.0) if cfg["name"].startswith("Preset B") else (0.38, 0.38, 0.42, 1.0)
                add_sh = nt.nodes.new("ShaderNodeAddShader")
                nt.links.new(to_lin.outputs["Color"], em.inputs["Color"])
                em.inputs["Strength"].default_value = 0.72 if cfg["name"].startswith("Preset B") else 1.0
                nt.links.new(em.outputs["Emission"], add_sh.inputs[0])
                nt.links.new(gloss.outputs["BSDF"], add_sh.inputs[1])
                nt.links.new(add_sh.outputs["Shader"], out.inputs["Surface"])
            else:
                nt.links.new(to_lin.outputs["Color"], em.inputs["Color"])
                em.inputs["Strength"].default_value = 1.0
                nt.links.new(em.outputs["Emission"], out.inputs["Surface"])

    # Disable direct lights except ship exhaust for road reflection verification
    lights_dict["main"].hide_render = True
    lights_dict["fire"].hide_render = True
    lights_dict["ice"].hide_render = True
    lights_dict["prev"].hide_render = False
    obj_extra.hide_render = True  # Pure Bake_Atlas check (World_Signs stays visible for FEED ME / FSOL / lightboxes!)

    configure_optix(scene, samples=32, max_bounces=2, use_denoising=True)
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = 0.0

    cam_data = bpy.data.cameras.new("SimCam")
    cam_obj = bpy.data.objects.new("SimCam", cam_data)
    scene.collection.objects.link(cam_obj)
    scene.camera = cam_obj

    name, cx, cy, cz, hd, up, fov, _ = CAM_POSES[0]
    setup_camera_pose(cam_obj, cx, cy, cz, hd, up, fov)
    scene.render.resolution_x = 1280
    scene.render.resolution_y = 720
    out_p = os.path.join(cfg["preview_dir"], "00_baked_engine_sim.png")
    scene.render.filepath = out_p
    bpy.ops.render.render(write_still=True)
    print(f"[sim] Baked engine verification rendered -> {out_p}")

    # Restore links & cleanup
    for mat, old_from in saved_links:
        if old_from:
            mat.node_tree.links.new(old_from, mat.node_tree.nodes["Material Output"].inputs["Surface"])
    obj_extra.hide_render = False
    bpy.data.objects.remove(cam_obj, do_unlink=True)
    bpy.data.images.remove(irr_img)
    bpy.data.images.remove(over_img)
    bpy.data.images.remove(sim_img)


# ---------------------------------------------------------------------------
# Main Pipeline
# ---------------------------------------------------------------------------
def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--preset", choices=["A", "B", "C", "Z"], required=True)
    ap.add_argument("--samples", type=int, default=160)
    ap.add_argument("--fire-samples", type=int, default=64)
    ap.add_argument("--preview-samples", type=int, default=64)
    ap.add_argument("--atlas-scale", type=int, default=2, choices=[1, 2])
    ap.add_argument("--skip-bake", action="store_true")
    ap.add_argument("--skip-previews", action="store_true")
    ap.add_argument("--reencode-only", action="store_true")
    args = ap.parse_args(argv)

    cfg = PRESETS[args.preset]
    t_start = time.time()
    print(f"=== {cfg['name']} (samples={args.samples}, atlas_scale={args.atlas_scale}) ===")

    # Clear default scene
    bpy.ops.wm.read_factory_settings(use_empty=True)

    # Parse game data
    wad = parse_wad(WAD_PATH)
    mat_info = parse_materials(MAT_PATH)
    rig = parse_rig_placement(RIG_PATH)
    base_w, base_h, patches, base_lamps, _ = load_base_light(BASE_LIGHT_PATH)
    road_faces, road_ctrs, scn_faces = parse_track_and_scene(wad, mat_info)
    used_road, used_scn = match_patches(patches, road_faces, scn_faces)
    bvh = build_bvh_and_orient_patches(patches, road_faces, road_ctrs, scn_faces)

    atlas_w = base_w * args.atlas_scale
    atlas_h = base_h * args.atlas_scale

    # Create float32 bake images
    img_total = bpy.data.images.new("Bake_Total", width=atlas_w, height=atlas_h, alpha=False, float_buffer=True)
    img_fire = bpy.data.images.new("Bake_Fire", width=atlas_w, height=atlas_h, alpha=False, float_buffer=True)
    has_ice = cfg["ice_enabled"] or cfg.get("tunnel_moon_ice", False)
    img_ice = bpy.data.images.new("Bake_Ice", width=atlas_w, height=atlas_h, alpha=False, float_buffer=True) if has_ice else None

    mats = create_materials(mat_info, cfg, "Bake_Total")
    obj_bake, obj_extra = build_meshes(patches, road_faces, scn_faces, used_road, used_scn, mats, atlas_w, atlas_h, args.atlas_scale)
    lights_dict = build_lights(rig, bvh, cfg)

    out_light_dir = os.path.join(cfg["out_dir"], "light")
    os.makedirs(out_light_dir, exist_ok=True)
    out_light = os.path.join(out_light_dir, "nrace01.light")
    out_png = os.path.join(out_light_dir, "nrace01.png")
    out_over = os.path.join(out_light_dir, "nrace01-over.png")
    cache_dir = os.path.join(cfg["preview_dir"], "cache")
    os.makedirs(cache_dir, exist_ok=True)
    npy_total = os.path.join(cache_dir, f"total_{atlas_w}x{atlas_h}.npy")
    npy_fire = os.path.join(cache_dir, f"fire_{atlas_w}x{atlas_h}.npy")
    npy_ice = os.path.join(cache_dir, f"ice_{atlas_w}x{atlas_h}.npy")

    if args.reencode_only and os.path.exists(npy_total) and os.path.exists(npy_fire):
        sf = np.array(cfg.get("shadow_floor", (0.0, 0.0, 0.0)), dtype=np.float32)[None, None, :]
        total_hdr = np.load(npy_total) * cfg["irrad_scale"] + sf
        fire_hdr = np.load(npy_fire)
        ice_hdr = np.load(npy_ice) if (has_ice and os.path.exists(npy_ice)) else None
        print(f"[reencode] loaded cached float32 HDR ({atlas_w}x{atlas_h})")
        print(f"[stats] total_hdr p50={np.percentile(total_hdr, 50):.3f} p95={np.percentile(total_hdr, 95):.3f} max={total_hdr.max():.2f}")
        u8_irr = encode_irradiance_png(total_hdr)
        u8_over = compute_over_glow(fire_hdr, ice_hdr, patches, cfg)
        write_light_binary(out_light, atlas_w, atlas_h, patches, base_lamps, lights_dict, cfg)
        save_png_rgb(out_png, u8_irr)
        save_png_rgb(out_over, u8_over)
        print(f"[saved] {out_png} & {out_over}")
    elif not args.skip_bake:
        scene = bpy.context.scene
        bpy.ops.object.select_all(action="DESELECT")
        obj_bake.select_set(True)
        bpy.context.view_layer.objects.active = obj_bake
        obj_bake.data.uv_layers.active = obj_bake.data.uv_layers["UVMap_Bake"]
        obj_bake.data.uv_layers["UVMap_Tex"].active_render = True
        # Preview-only ship exhaust OFF during static track bake!
        lights_dict["prev"].hide_render = True

        # --- Pass 1: Total 8-bounce Cycles OptiX irradiance ---
        t0 = time.time()
        set_materials_mode(mats, cfg, "bake_total", "Bake_Total")
        lights_dict["main"].hide_render = False
        lights_dict["fire"].hide_render = False
        lights_dict["ice"].hide_render = not (cfg["ice_enabled"] or cfg.get("tunnel_moon_ice"))
        scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = cfg["sky_strength"]

        configure_optix(scene, samples=args.samples, max_bounces=8, use_denoising=True)
        bpy.ops.object.bake(
            type="DIFFUSE",
            pass_filter={"DIRECT", "INDIRECT"},
            use_clear=True,
            margin=2,
            margin_type="EXTEND",
        )
        print(f"[bake] Pass 1 (Total 8-bounce OptiX {atlas_w}x{atlas_h}) finished in {time.time()-t0:.1f}s")
        raw_total = pad_patches_topdown(img_to_numpy_topdown("Bake_Total", atlas_w, atlas_h) * math.pi, patches)
        np.save(npy_total, raw_total)
        sf = np.array(cfg.get("shadow_floor", (0.0, 0.0, 0.0)), dtype=np.float32)[None, None, :]
        total_hdr = raw_total * cfg["irrad_scale"] + sf

        # --- Pass 2: Furnace-only 4-bounce irradiance (skipped when furnace is disabled, e.g. Preset Z!) ---
        if cfg["over_gain"] > 0.0:
            t1 = time.time()
            set_materials_mode(mats, cfg, "bake_fire", "Bake_Fire")
            lights_dict["main"].hide_render = True
            lights_dict["fire"].hide_render = False
            lights_dict["ice"].hide_render = True
            scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.0

            configure_optix(scene, samples=args.fire_samples, max_bounces=4, use_denoising=True)
            bpy.ops.object.bake(
                type="DIFFUSE",
                pass_filter={"DIRECT", "INDIRECT"},
                use_clear=True,
                margin=2,
                margin_type="EXTEND",
            )
            print(f"[bake] Pass 2 (Furnace 4-bounce OptiX) finished in {time.time()-t1:.1f}s")
            fire_hdr = img_to_numpy_topdown("Bake_Fire", atlas_w, atlas_h) * math.pi
        else:
            fire_hdr = np.zeros((atlas_h, atlas_w, 3), dtype=np.float32)
            print("[bake] Pass 2 (Furnace) skipped (over_gain=0)")
        np.save(npy_fire, fire_hdr)

        # --- Pass 3: Coolant / Connecting-Tunnel Ice 2-bounce irradiance ---
        ice_hdr = None
        if has_ice:
            t2 = time.time()
            set_materials_mode(mats, cfg, "bake_fire", "Bake_Ice")
            lights_dict["main"].hide_render = True
            lights_dict["fire"].hide_render = True
            lights_dict["ice"].hide_render = False
            configure_optix(scene, samples=max(32, args.fire_samples // 2), max_bounces=2, use_denoising=True)
            bpy.ops.object.bake(
                type="DIFFUSE",
                pass_filter={"DIRECT", "INDIRECT"},
                use_clear=True,
                margin=4,
                margin_type="EXTEND",
            )
            print(f"[bake] Pass 3 (Coolant OptiX) finished in {time.time()-t2:.1f}s")
            ice_hdr = img_to_numpy_topdown("Bake_Ice", atlas_w, atlas_h) * math.pi
            np.save(npy_ice, ice_hdr)

        # Restore world sky strength
        scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = cfg["sky_strength"]

        # Encode & write nrace01.light, nrace01.png, nrace01-over.png
        print(f"[stats] total_hdr p50={np.percentile(total_hdr, 50):.3f} p95={np.percentile(total_hdr, 95):.3f} p99={np.percentile(total_hdr, 99):.3f} max={total_hdr.max():.2f}")
        print(f"[stats] fire_hdr  p95={np.percentile(fire_hdr, 95):.3f} p99={np.percentile(fire_hdr, 99):.3f} max={fire_hdr.max():.2f}")
        u8_irr = encode_irradiance_png(total_hdr)
        u8_over = compute_over_glow(fire_hdr, ice_hdr, patches, cfg)

        write_light_binary(out_light, atlas_w, atlas_h, patches, base_lamps, lights_dict, cfg)
        save_png_rgb(out_png, u8_irr)
        save_png_rgb(out_over, u8_over)
        print(f"[saved] {out_png} & {out_over}")

    if not args.skip_previews:
        if not args.reencode_only:
            render_previews(mats, lights_dict, cfg, samples=args.preview_samples)
        if os.path.exists(out_png) and os.path.exists(out_over):
            render_baked_engine_sim(obj_bake, obj_extra, mats, lights_dict, cfg, out_png, out_over)

    print(f"=== DONE {cfg['name']} in {time.time()-t_start:.1f}s ===")


if __name__ == "__main__":
    main()
