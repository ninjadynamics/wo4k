/* The track as rough metal, so that it belongs to the same world as its ships: part
 * of its painted light gives way to a reflection of what is round it, which slides
 * as the camera moves and grows towards the horizon. The light comes from a probe
 * per track section (the ships' own rays), a strip of lamps along the hall, or the
 * sun, and the exhausts of the ships on it. It goes into the colours of the track's
 * own vertices; only what is past full brightness, and the sheen, need a second,
 * added layer, on the near sections that have any.
 *
 * Near faces are cut finer for it, in halves that stay on the drawn triangles and
 * keep the baked colours they had: without the reflection they would look the same.
 * A finer cut grows out of the coarser one, so nothing pops. The tones that choose a
 * triangle's texture stay those of the baked triangle it was cut from. */
#define TRACK_METAL_FAR 130000.0f /* as far as there is track to see */
#define TRACK_METAL_NEAR 90000.0f
#ifndef TRACK_CUT_2 /* (a build that has all of it at its finest, to compare with) */
#define TRACK_CUT_4 9000.0f
#define TRACK_CUT_2 24000.0f
#define TRACK_LIGHT_FAR 60000.0f
#endif
#define TRACK_DAY_SKY 0.48f
#define TRACK_FLARE_MORE 1.25f /* an exhaust's light on what is round it: so much further and stronger (the glow itself is as it was) */
#define TRACK_FLARE_REACH (1500.0f * TRACK_FLARE_MORE) /* how far a ship's exhaust lights the track */
#define TRACK_SECTIONS 1024u
#define TRACK_NO_SECTION 0xffffu
#define TRACK_GRID 9u
typedef struct TrackProbe { float light[SHIP_SH][4]; BOOL ready; } TrackProbe;
typedef struct TrackPair { WORD a, b; } TrackPair; /* the sections a vertex belongs to */
typedef struct TrackFlare { RtVec3 at; float level; } TrackFlare;
/* Floodlights that breathe (lights.txt bpulse): the bake leaves them out of its light and lists them
 * here; each frame those near the eye light the road, each at its own strength and reach of the
 * moment, out of step with its neighbours (track_beacons_now, track_shade). */
#define TRACK_BEACONS 1024u
#define TRACK_BEACONS_NEAR 32u
typedef struct TrackBeacon { RtVec3 at, n; float strength, phase; } TrackBeacon;
static TrackBeacon track_beacon[TRACK_BEACONS];
static UINT track_beacons;
static float track_beacon_period, track_beacon_focus = 12.0f, track_beacon_reach = 2600.0f, track_beacon_swing = 0.35f, track_beacon_gain = 1.0f;
static struct { RtVec3 at, n; float level, reach; } track_lit[TRACK_BEACONS_NEAR];
static UINT track_lits;
static double ship_trail_clock; /* ship_trail.c */
typedef struct TrackPoint { RtVec3 p, n; float x, y, z, u, v, c[3], base[3], over[3], sheen[3], rain; } TrackPoint;
/* The light along the track between one end of a face and the other. */
typedef struct TrackLight { float sh[SHIP_SH][4], run, hue[3]; RtVec3 over, along; } TrackLight;
/* The far track: what its light adds at the corners, worked out a few sections a
 * frame. It is drawn by the bake's own path, at the bake's own cut. */
static SHORT (*track_far)[4][3];
static DWORD track_far_serial[TRACK_SECTIONS], track_object_serial[RT_MAX_SCN_OBJS];
static DWORD *track_scene_baked; /* the scenery's baked colours: its own are lit in place */
static BYTE track_object_lit[RT_MAX_SCN_OBJS];
static TrackProbe *track_probe;
static TrackPair *track_vertex_pair;
static WORD *track_face_section;
static RtVec3 (*track_normal)[4];
static RtVec3 track_centre[TRACK_SECTIONS];
static WORD track_next[TRACK_SECTIONS];
static WORD track_object_section[RT_MAX_SCN_OBJS];
static RtVec3 track_object_at[RT_MAX_SCN_OBJS];
static float track_object_size[RT_MAX_SCN_OBJS];
static UINT track_sections;
static BOOL track_metal_built, track_metal_ready;
static float track_metal_share; /* 0..1: eased in once every probe has its light */
/* The frame's own. */
static DWORD track_metal_serial;
static BOOL track_metal_frame;
static RtVec3 track_eye, track_ahead;
static const SceneTrackProfile *track_profile;
static TrackFlare track_flare[6];
static UINT track_flares;
static float track_hue[TRACK_SECTIONS][3]; /* the colour of the light a section is painted in, or the nearest lit one */
static float track_size[TRACK_SECTIONS]; /* from its centre to its farthest vertex */
static float track_lamp_wave = 1.0f / 6500.0f; /* lamps to a unit of track: a whole number to a lap */
static float track_run[TRACK_SECTIONS]; /* how far along the track a section is */
static BOOL refresh_ship_pose(int ship, float *position, float *nose, float *wing);
/* What lies over the road: its light by the texel (scene_lightmap.c), and what it mirrors. */
typedef struct RefFace { /* its two pictures, the second's share and the weather at its corners */
    WORD a, b;
    float w[4], rain[4], level[4], gloss; /* what of the rain stays on it, as steep as it is; its material's gloss on the whole */
    BYTE shiny, axis, second, rail; /* which way the clouds lie on it; whether it is more the second's; beside the road */
    WORD light; /* a rail: its lamps (rail_light_at) */
} RefFace;
typedef struct RefPoint { float u[2], v[2], c[2], tint, cu, cv, mask, dull, damp, rest, lean[2], cut, glint[3]; } RefPoint; /* where the light leans along its page, and how deep its relief is */
static RefFace *ref_face;
static float ref_dry; /* how far the track is a dry one */
static BOOL ref_frame(void);
static float ref_wetness(float wet);
static float ref_stays(float up);
static void ref_point(RefPoint *o, RtVec3 at, RtVec3 n, const RefFace *f, float w, float rain, float level, BOOL both, BOOL moves);
static BYTE ref_layers(UINT face, UINT slot, const LitVertex *quad);
static BOOL lm_road_uv(UINT face, float fu, float fv, float *u, float *v);
static BOOL lm_road_lit(UINT face);
static void puddle_section(const BYTE *entry, UINT face_start, UINT face_count, RtVec3 moved); /* track_puddles.c */
static BOOL puddle_mirrors(const BYTE *entry, RtVec3 moved);

static BOOL track_metal_owns(const void *vertices) {
    return rt_frame_verts && (const LitVertex *)vertices >= rt_frame_verts && (const LitVertex *)vertices < rt_frame_verts + RT_FRAME_MAX_VERTS;
}
static UINT track_metal_waited;
static BYTE track_leans[SCENE_TRACK_MAX_FACES]; /* whose relief is leant: track_relief_face */
static void track_metal_forget(void) { for (UINT f = 0; f < SCENE_TRACK_MAX_FACES; ++f) track_leans[f] = FALSE; track_metal_built = track_metal_ready = FALSE; track_metal_share = 0; track_metal_serial = 0; track_metal_waited = 0; }
static BOOL track_metal_pools(void) {
    if (!track_probe) track_probe = (TrackProbe *)rt_valloc(TRACK_SECTIONS * sizeof(TrackProbe));
    if (!track_vertex_pair) track_vertex_pair = (TrackPair *)rt_valloc(16384 * sizeof(TrackPair));
    if (!track_face_section) track_face_section = (WORD *)rt_valloc(SCENE_TRACK_MAX_FACES * sizeof(WORD));
    if (!track_normal) track_normal = (RtVec3 (*)[4])rt_valloc(SCENE_TRACK_MAX_FACES * 4 * sizeof(RtVec3));
    if (!track_far) track_far = (SHORT (*)[4][3])rt_valloc(SCENE_TRACK_MAX_FACES * sizeof(*track_far));
    if (!track_scene_baked) track_scene_baked = (DWORD *)rt_valloc(RT_MAX_SCN_VERTS * sizeof(DWORD));
    return track_probe && track_vertex_pair && track_face_section && track_normal && track_far && track_scene_baked;
}
static RtVec3 track_face_normal(const BYTE *face) {
    return rv3_norm(rv3((float)*(const SHORT *)(face + 8), -(float)*(const SHORT *)(face + 10), (float)*(const SHORT *)(face + 12)));
}
static float track_decoded_table[256];
static float track_decoded(float encoded) { /* a colour of 0..1, as light */
    if (track_decoded_table[255] == 0) for (UINT i = 1; i < 256; ++i) track_decoded_table[i] = light_pow((float)i / 255.0f, 2.2f);
    float x = light_clamp(encoded, 0, 1) * 254.999f;
    UINT i = (UINT)x;
    return track_decoded_table[i] + (track_decoded_table[i + 1] - track_decoded_table[i]) * (x - (float)i);
}
/* What colour the lamps over a section have, from the light its faces were painted
 * in. Faint light has a colour as much as bright light has: only a stretch with
 * next to none takes the colour of its neighbours. */
static void track_lamp_hues(const BYTE *sections, UINT faces) {
    static float own[TRACK_SECTIONS][3], keep[3];
    for (UINT s = 0; s < track_sections; ++s) {
        UINT first = *(const WORD *)(sections + s * 156 + 0x8e), count = *(const WORD *)(sections + s * 156 + 0x90);
        for (UINT q = 0; q < 3; ++q) own[s][q] = track_hue[s][q] = 0;
        for (UINT f = first; f < first + count && f < faces; ++f) {
            DWORD c = rt_track_colors[f * RT_GRID_VERTS + 12];
            for (UINT q = 0; q < 3; ++q) own[s][q] += track_decoded((float)((c >> (16 - q * 8)) & 255) / 255.0f) / (float)(count ? count : 1);
        }
        float bright = own[s][0] > own[s][1] ? own[s][0] : own[s][1];
        if (own[s][2] > bright) bright = own[s][2];
        for (UINT q = 0; q < 3; ++q) { own[s][q] = bright > 0 ? own[s][q] / (bright + 0.002f) : 0; track_hue[s][q] = own[s][q]; }
    }
    /* Each passes its light on ahead and, from there, back: both ways round a loop. */
    for (UINT from = 0; from < track_sections; ++from) {
        UINT s = from;
        float share = 1.0f;
        for (UINT step = 0; step < 24; ++step) {
            UINT n = track_next[s];
            if (n == s) break;
            share *= 0.62f;
            for (UINT q = 0; q < 3; ++q) { track_hue[n][q] += own[from][q] * share; track_hue[from][q] += own[n][q] * share; }
            s = n;
        }
    }
    for (UINT s = 0; s < track_sections; ++s) {
        float top = 0;
        for (UINT q = 0; q < 3; ++q) { keep[q] = track_hue[s][q]; if (keep[q] > top) top = keep[q]; }
        for (UINT q = 0; q < 3; ++q) track_hue[s][q] = top > 0.0001f ? keep[q] / top : 1.0f;
    }
}
/* After a bake: which sections meet at each vertex, and normals that turn smoothly
 * over the road's bends but keep the edge to its walls. */
static void track_metal_build(void) {
    track_metal_forget();
    const BYTE *track = *(const BYTE *const *)(game + 0x65f794);
    if (!track || !rt_baked_valid || !track_metal_pools()) return;
    UINT vertices = *(const UINT *)track, faces = rt_baked_face_count;
    const BYTE *sections = *(const BYTE *const *)(track + 0x14), *face = rt_baked_track_ptr;
    track_sections = *(const UINT *)(track + 8);
    if (!sections || !face || !track_sections || track_sections > TRACK_SECTIONS || vertices > 16384) return;
    for (UINT v = 0; v < vertices; ++v) track_vertex_pair[v].a = track_vertex_pair[v].b = TRACK_NO_SECTION;
    for (UINT f = 0; f < faces; ++f) track_face_section[f] = TRACK_NO_SECTION;
    for (UINT s = 0; s < track_sections; ++s) {
        const BYTE *x = sections + s * 156;
        const LONG *c = (const LONG *)(x + 12);
        const BYTE *next = *(const BYTE *const *)(x + 8); /* an address: the loader made it of the file's number */
        track_centre[s] = rv3((float)c[0], -(float)c[1], (float)c[2]);
        track_next[s] = (WORD)(next >= sections && next < sections + track_sections * 156 ? (UINT)(next - sections) / 156u : s);
        track_probe[s].ready = FALSE;
        track_size[s] = 0;
        UINT first = *(const WORD *)(x + 0x8e), count = *(const WORD *)(x + 0x90);
        for (UINT f = first; f < first + count && f < faces; ++f) {
            track_face_section[f] = (WORD)s;
            for (UINT k = 0; k < 4; ++k) {
                UINT v = ((const WORD *)(face + f * 20))[k];
                if (v >= vertices) continue;
                RtVec3 d = rv3_sub(rt_tr_verts[v], track_centre[s]);
                float size = light_sqrt(rv3_dot(d, d));
                if (size > track_size[s]) track_size[s] = size;
                TrackPair *p = track_vertex_pair + v;
                if (p->a == TRACK_NO_SECTION) p->a = p->b = (WORD)s;
                else if (p->a != s && p->b == p->a) p->b = (WORD)s;
            }
        }
    }
    /* Faces that share a vertex are neighbours along the list, never far apart in it
     * but at its ends: every face is looked at through a list of those at a vertex. */
    static int head[16384], link[SCENE_TRACK_MAX_FACES * 4];
    for (UINT v = 0; v < vertices; ++v) head[v] = -1;
    for (UINT i = 0; i < faces * 4; ++i) {
        UINT v = ((const WORD *)(face + (i >> 2) * 20))[i & 3];
        if (v >= vertices) { link[i] = -1; continue; }
        link[i] = head[v]; head[v] = (int)i;
    }
    for (UINT f = 0; f < faces; ++f) {
        RtVec3 own = track_face_normal(face + f * 20);
        for (UINT k = 0; k < 4; ++k) {
            UINT v = ((const WORD *)(face + f * 20))[k];
            RtVec3 sum = own;
            if (v < vertices) for (int i = head[v]; i >= 0; i = link[i]) {
                if ((UINT)i >> 2 == f) continue;
                RtVec3 n = track_face_normal(face + ((UINT)i >> 2) * 20);
                if (rv3_dot(n, own) > 0.82f) sum = rv3_add(sum, n);
            }
            track_normal[f][k] = rv3_norm(sum);
        }
    }
    track_lamp_hues(sections, faces);
    for (UINT i = 0; i < track_sections; ++i) track_far_serial[i] = 0;
    for (UINT o = 0; o < rt_scn_obj_count; ++o) {
        const RtScnObjRef *r = rt_scn_objs + o;
        track_object_serial[o] = 0; track_object_lit[o] = 0;
        for (UINT v = 0; v < r->vert_count; ++v) track_scene_baked[r->orig_offset + v] = r->verts[v].color;
    }
    for (UINT s = 0; s < track_sections; ++s) track_run[s] = -1;
    for (UINT from = 0; from < track_sections; ++from) {
        float run = 0;
        for (UINT s = from; track_run[s] < 0; s = track_next[s]) {
            RtVec3 d = rv3_sub(track_centre[track_next[s]], track_centre[s]);
            track_run[s] = run;
            run += light_sqrt(rv3_dot(d, d));
        }
        if (!from && run > 13000.0f) track_lamp_wave = (float)(int)(run * (1.0f / 6500.0f) + 0.5f) / run;
    }
    for (UINT o = 0; o < rt_scn_obj_count; ++o) {
        const RtScnObjRef *r = rt_scn_objs + o;
        RtVec3 lo = rv3(1e30f, 1e30f, 1e30f), hi = rv3(-1e30f, -1e30f, -1e30f);
        for (UINT v = 0; v < r->vert_count; ++v) {
            lo = rv3_min(lo, rt_scn_world[r->orig_offset + v]);
            hi = rv3_max(hi, rt_scn_world[r->orig_offset + v]);
        }
        RtVec3 at = rv3_mul(rv3_add(lo, hi), 0.5f), half = rv3_mul(rv3_sub(hi, lo), 0.5f);
        float best = 1e30f;
        track_object_at[o] = at;
        track_object_size[o] = r->vert_count ? light_sqrt(rv3_dot(half, half)) : 0;
        track_object_section[o] = 0;
        for (UINT s = 0; s < track_sections; ++s) {
            RtVec3 d = rv3_sub(track_centre[s], at);
            float d2 = rv3_dot(d, d);
            if (d2 < best) { best = d2; track_object_section[o] = (WORD)s; }
        }
    }
    track_metal_built = TRUE;
}
/* All of them at once, as soon as the faces' colours are known, which the first frames'
 * drawing fills in: none of it is seen to come. */
static void track_probe_of(UINT s, void *arg) {
    (void)arg;
    static const RtVec3 none;
    ShipProbe scratch;
    rt_zero(&scratch, sizeof(scratch));
    RtVec3 at = rv3_add(track_centre[s], rv3(0, 520.0f, 0));
    for (UINT r = 0; r < SHIP_RAYS; ++r) ship_radiance(track_profile, at, ship_ray[r], scratch.light[r]);
    ship_probe_fit(&scratch, &none, 0, 0, 1.0f);
    copy((BYTE *)track_probe[s].light, (const BYTE *)scratch.sh, sizeof(track_probe[s].light));
    track_probe[s].ready = TRUE;
}
static void track_metal_probes(void) {
    if (track_metal_ready) { track_metal_share = 1.0f; return; }
    if (++track_metal_waited < 3) { /* every section is drawn in these (view_misses_section) */
        UINT missing = 0;
        for (UINT f = 0; f < rt_baked_face_count; ++f) if (track_face_section[f] != TRACK_NO_SECTION && ship_face_tint[f][0] < 0) ++missing;
        if (missing) return;
    }
    ship_rays_init();
    work_run(track_probe_of, 0, track_sections, 8);
    track_metal_ready = TRUE;
    track_metal_share = 1.0f;
}
static BOOL track_metal_begin(void) {
    if (track_metal_serial == ui_present_serial + 1u) return track_metal_frame;
    track_metal_serial = ui_present_serial + 1u;
    track_metal_frame = FALSE;
    UINT slot = rt_baked_slot < SCENE_TRACK_SLOTS ? rt_baked_slot : 0;
    track_profile = scene_profiles + slot;
    if (!rt_baked_valid || !scene_yaml_loaded || scene_light_capture || track_profile->rt_mode == SCENE_RT_OFF ||
        (track_profile->rt_track_metal <= 0 && track_profile->rt_scene_metal <= 0 && !lb_valid) || !ship_shine_eye(&track_eye)) return FALSE;
    ship_shown_ready();
    if (!track_metal_built) track_metal_build();
    if (!track_metal_built) return FALSE;
    track_metal_probes();
    if (track_metal_share < 0.004f) return FALSE;
    float cam[16];
    const BYTE *camera = refresh_camera();
    track_ahead = rv3(0, 0, 0);
    if (camera && precise_transform(cam, camera, 0)) track_ahead = rv3_norm(rv3(cam[2], -cam[6], cam[10]));
    track_flares = 0;
    track_lits = 0;
    if (track_beacons && track_beacon_period > 0.1f) { /* the floodlights near the eye, as they are this moment */
        float t = (float)ship_trail_clock;
        for (UINT i = 0; i < track_beacons && track_lits < TRACK_BEACONS_NEAR; ++i) {
            RtVec3 d = rv3_sub(track_beacon[i].at, track_eye);
            if (rv3_dot(d, d) > 14000.0f * 14000.0f) continue;
            float s, c;
            rt_sincos(6.2831853f * t / track_beacon_period - track_beacon[i].phase, &s, &c);
            track_lit[track_lits].at = track_beacon[i].at; track_lit[track_lits].n = track_beacon[i].n;
            track_lit[track_lits].level = track_beacon[i].strength * (1.0f + track_beacon_swing * s);
            track_lit[track_lits].reach = track_beacon_reach * (1.0f + 0.6f * track_beacon_swing * s);
            ++track_lits;
        }
    }
    for (int ship = 0; ship < 15 && track_profile->rt_ship_exhaust > 0; ++ship) {
        float level = ship_exhaust_level(ship) * track_profile->rt_ship_exhaust, at[3], nose[3], wing[3];
        if (level < 0.01f || !refresh_ship_pose(ship, at, nose, wing)) continue;
        for (UINT q = 0; q < 3; ++q) at[q] -= nose[q] * ((470.0f + (float)glow_aft_offset) / 4096.0f);
        RtVec3 p = rv3(at[0], -at[1] + 15.0f, at[2]), d = rv3_sub(p, track_eye);
        float far_off = light_sqrt(rv3_dot(d, d));
        level *= 1.0f - light_smoothstep(9000.0f, 14000.0f, far_off);
        if (level < 0.01f || track_flares >= 6) continue;
        track_flare[track_flares].at = p;
        track_flare[track_flares++].level = level * TRACK_FLARE_MORE;
    }
    return track_metal_frame = TRUE;
}
/* Near enough to show, and not wholly behind the camera. */
static BOOL track_metal_seen(RtVec3 at, float size, float far_off) {
    RtVec3 d = rv3_sub(at, track_eye);
    float d2 = rv3_dot(d, d), reach = far_off + size;
    if (d2 > reach * reach) return FALSE;
    return rv3_dot(d, track_ahead) > light_sqrt(d2) * 0.45f - size * 1.3f; /* within 63 degrees of the view's middle */
}
static void track_light_at(TrackPair pair, TrackLight *l) {
    const TrackProbe *a = track_probe + pair.a, *b = track_probe + pair.b;
    for (UINT k = 0; k < SHIP_SH; ++k) _mm_storeu_ps(l->sh[k], _mm_mul_ps(_mm_set1_ps(0.5f), _mm_add_ps(_mm_loadu_ps(a->light[k]), _mm_loadu_ps(b->light[k]))));
    for (UINT q = 0; q < 3; ++q) l->hue[q] = 0.5f * (track_hue[pair.a][q] + track_hue[pair.b][q]);
    RtVec3 da = rv3_sub(track_centre[track_next[pair.a]], track_centre[pair.a]), db = rv3_sub(track_centre[track_next[pair.b]], track_centre[pair.b]);
    RtVec3 along = rv3_add(rv3_norm(da), rv3_norm(db));
    along.y *= 0.35f;
    l->along = rv3_dot(along, along) > 0.01f ? rv3_norm(along) : rv3(0, 0, 1);
    RtVec3 gap = rv3_sub(track_centre[pair.b], track_centre[pair.a]);
    float ra = track_run[pair.a], rb = track_run[pair.b], step = light_sqrt(rv3_dot(gap, gap));
    l->run = rt_fabs(rb - ra) < step * 1.5f + 1.0f ? 0.5f * (ra + rb) : (ra > rb ? ra + step * 0.5f : rb + step * 0.5f);
    l->over = rv3_add(rv3_mul(rv3_add(track_centre[pair.a], track_centre[pair.b]), 0.5f), rv3(0, 2300.0f, 0));
}
/* 1 / sqrt(x) to float precision, without the x87 round trip of light_sqrt. */
static __inline__ float track_rsqrt(float x) {
    float y;
    if (x < 1e-12f) x = 1e-12f;
    __asm__("rsqrtss %1,%0" : "=x"(y) : "x"(x));
    return y * (1.5f - 0.5f * x * y * y);
}
static __inline__ RtVec3 track_unit(RtVec3 v) { return rv3_mul(v, track_rsqrt(rv3_dot(v, v))); }
/* One point: its light, what is past full, and the untextured sheen, all as shown.
 * `sun` is how much of the sun's light reaches it, `metal` how far it is metal. */
static UINT track_shaded; /* points this frame, for the tests */
static BOOL track_rail_face; /* of a rail */
static __attribute__((flatten)) void track_shade(TrackPoint *t, const TrackLight *a, const TrackLight *b, float w, float metal, float sun, int rows, float lamps) {
    ++track_shaded;
    RtVec3 rel = rv3_sub(t->p, track_eye);
    float d2 = rv3_dot(rel, rel), near_rel = track_rsqrt(d2 > 1.0f ? d2 : 1.0f), dist = 1.0f / near_rel;
    float m = metal * track_metal_share * (1.0f - light_smoothstep(TRACK_METAL_NEAR, TRACK_METAL_FAR, dist));
    for (UINT q = 0; q < 3; ++q) { t->base[q] = t->c[q]; t->over[q] = t->sheen[q] = 0; }
    if (lb_valid) { /* all the light there is it has, from where that really is (light_bake.c) */
        if (rows >= 0) {
            if (ref_handle && m > 0.004f) { /* but what is wet is a little darker, and what is looked at along mirrors instead */
                float graze = 1.0f - light_clamp(-rv3_dot(t->n, rel) * near_rel, 0, 1), g3 = graze * graze * graze, wet = ref_wetness(track_profile->rt_track_wet * t->rain) * ref_stays(t->n.y) * (1.0f - track_profile->rt_track_ice);
                float dark = light_pow(1.0f - (0.02f + 0.08f * g3 + (0.06f + 0.16f * g3) * wet) * m, 0.5f);
                if (track_rail_face) dark *= 1.0f - 0.24f * m * light_clamp(track_profile->rt_track_rails, 0, 1); /* what metal shows is what it mirrors (ref_rail) */
                for (UINT q = 0; q < 3; ++q) t->base[q] *= dark;
            }
            return;
        }
        m = 0;
    }
    BOOL flared = FALSE;
    for (UINT i = 0; rows < 0 && i < track_flares && !flared; ++i) { /* (the road's has points of its own: track_flare_patches) */
        RtVec3 d = rv3_sub(track_flare[i].at, t->p);
        flared = rv3_dot(d, d) < TRACK_FLARE_REACH * TRACK_FLARE_REACH;
    }
    if (m < 0.004f && !flared) return;
    RtVec3 V = rv3_mul(rel, -near_rel), N = t->n;
    float ndv = rv3_dot(N, V);
    /* Edge on, and from behind, the normal leans to the eye: nothing turns over. */
    if (ndv < 0.18f) { /* from nothing, smoothly */
        N = track_unit(rv3_add(N, rv3_mul(V, (0.18f - ndv) * (0.18f - ndv) * (1.0f / 0.36f))));
        ndv = rv3_dot(N, V);
        if (ndv < 0.02f) ndv = 0.02f;
    }
    RtVec3 R = rv3_sub(rv3_mul(N, 2.0f * ndv), V);
    float y[SHIP_SH], l[3], lit[3] = {0, 0, 0};
    ship_sh_basis(R, y);
    float graze = 1.0f - ndv, fresnel = 0.42f + 0.30f * graze * graze * graze, damp = 1.0f;
    float look = 0.42f + 1.25f * light_smoothstep(-0.05f, 0.80f, R.y);
    float around[3], u = 1.0f - w;
    BOOL lifted = rows >= 0 && track_page_lifted && track_page_lifted == rt_baked_slot; /* the scenery's pages are as they were */
    __m128 sum = _mm_setzero_ps(), wu = _mm_set1_ps(u), ww = _mm_set1_ps(w);
    for (UINT k = 0; k < SHIP_SH; ++k)
        sum = _mm_add_ps(sum, _mm_mul_ps(_mm_add_ps(_mm_mul_ps(_mm_loadu_ps(a->sh[k]), wu), _mm_mul_ps(_mm_loadu_ps(b->sh[k]), ww)), _mm_set1_ps(y[k])));
    rgb_store(around, sum);
    /* A coloured metal shows its surroundings in its own colour: how bright they are
     * comes from the probe, their hue mostly from the light the face was painted in. */
    float own[3], bright = 0, most = 0.02f;
    for (UINT q = 0; q < 3; ++q) {
        if (around[q] < 0.03f) around[q] = 0.03f;
        bright += around[q] * (1.0f / 3.0f);
        own[q] = track_decoded(t->c[q]);
        if (own[q] > most) most = own[q];
    }
    float wet = rows >= 0 && ref_handle ? ref_wetness(track_profile->rt_track_wet * t->rain) * (1.0f - track_profile->rt_track_ice) : 0, g3 = graze * graze * graze;
    float dark = rows >= 0 && ref_handle ? 1.0f - (0.05f + 0.12f * g3 + (0.16f + 0.20f * g3) * (1.0f + light_smoothstep(0.40f, 1.0f, track_profile->rt_track_wet)) * wet) * m : 1.0f; /* wet ground is darker, and what is looked at along mirrors instead */
    for (UINT q = 0; q < 3; ++q) {
        float env = bright * 1.08f * (own[q] / most) * (0.85f + 0.15f * (own[q] / most));
        l[q] = own[q] * (1.0f - (lifted ? 0.54f : 0.50f) * m) * dark + env * look * fresnel * (0.75f + 0.25f * damp) * (0.25f + 0.75f * t->c[q]) * m * (lifted ? 0.52f : 0.7f) * (rows >= 0 && ref_handle ? 0.50f : 1.0f);
    }
    float shine = track_profile->rt_track_shine * m, lamp_hue[3];
    if (track_profile->rt_mode == SCENE_RT_NIGHT_LOCAL) {
        /* At night the lamps have the colour of the light on this very spot or, where
         * there is next to none, of its stretch of track. */
        float mine = own[0] > own[1] ? own[0] : own[1];
        if (own[2] > mine) mine = own[2];
        float here = light_smoothstep(0.0015f, 0.012f, mine), strong = 0.10f + 0.90f * (mine / most);
        for (UINT q = 0; q < 3; ++q) lamp_hue[q] = strong * ((a->hue[q] * u + b->hue[q] * w) * (1.0f - here) + (mine > 0 ? own[q] / mine : 0) * here);
    } else for (UINT q = 0; q < 3; ++q) lamp_hue[q] = 0.10f + 0.90f * (own[q] / most);
    if (shine > 0 && rows >= 0 && track_profile->rt_mode == SCENE_RT_DAY_FULL) {
        /* By day it is the sky that lies on a wet road, as much of it as the bake lets
         * through: more on its damp patches, less between them. */
        float sky = TRACK_DAY_SKY * (0.45f + 0.55f * damp) * shine;
        for (UINT q = 0; q < 3; ++q) l[q] += own[q] * sky;
    }
    if (shine > 0 && rows >= 0 && track_profile->rt_mode != SCENE_RT_DAY_FULL) {
        /* Lamps over the track, each where it hangs: the road is lit under them and less
         * between. Nothing here knows where the eye is. A mirror image of a row of lamps
         * always lies ahead of whoever looks, and reads as the ship's own headlamps. */
        RtVec3 along = track_unit(rv3_add(a->along, rv3_mul(rv3_sub(b->along, a->along), w)));
        RtVec3 over = rv3_sub(rv3_add(a->over, rv3_mul(rv3_sub(b->over, a->over), w)), t->p);
        RtVec3 side = track_unit(rv3_cross(rv3(0, 1, 0), along));
        float ahead = rv3_dot(over, along), beside = rv3_dot(over, side);
        RtVec3 to = rv3_sub(over, rv3_mul(along, ahead));
        float q2 = rv3_dot(to, to), ndl = light_clamp(rv3_dot(t->n, rv3_mul(to, track_rsqrt(q2 > 1.0f ? q2 : 1.0f))) * 0.85f + 0.15f, 0, 1);
        float turn = rt_fabs(rt_fmod1((a->run + (b->run - a->run) * w - ahead) * track_lamp_wave + 8.0f) * 2.0f - 1.0f);
        float lamp = turn * turn * (3.0f - 2.0f * turn), aside = 1.0f / (1.0f + beside * beside * (1.0f / (1900.0f * 1900.0f)));
        float light = 2.60f * (0.26f + 0.74f * lamp * (0.45f + 0.55f * lamp)) * (0.34f + 0.66f * aside) * ndl * damp * shine * lamps * (track_profile->rt_mode == SCENE_RT_NIGHT_LOCAL ? 0.215f : 1.0f);
        for (UINT q = 0; q < 3; ++q) lit[q] += light * lamp_hue[q];
    }
    (void)sun; /* the sun is in the bake; its glitter on a road would follow the eye */
    for (UINT i = 0; i < track_lits; ++i) { /* a breathing floodlight: its cone on the road, as strong and as far as it is now */
        RtVec3 to = rv3_sub(track_lit[i].at, t->p);
        float d2 = rv3_dot(to, to), r = track_lit[i].reach * 2.2f;
        if (d2 > r * r || d2 < 1.0f) continue;
        float inv = track_rsqrt(d2), away = -rv3_dot(track_lit[i].n, to) * inv;
        if (away <= 0) continue;
        float lobe = light_pow(away, track_beacon_focus), nl = light_clamp(rv3_dot(N, to) * inv, 0, 1), edge = 1.0f - d2 / (r * r);
        float k = track_beacon_gain * track_lit[i].level * lobe * nl * edge * edge / (1.0f + d2 / (track_lit[i].reach * track_lit[i].reach));
        for (UINT q = 0; q < 3; ++q) l[q] += k;
    }
    for (UINT i = 0; rows < 0 && i < track_flares; ++i) {
        /* A ship's exhaust: a pool of blue under it, and its broken mirror image. */
        RtVec3 to = rv3_sub(track_flare[i].at, t->p);
        float f2 = rv3_dot(to, to);
        if (f2 > TRACK_FLARE_REACH * TRACK_FLARE_REACH) continue;
        float edge = 1.0f - f2 / (TRACK_FLARE_REACH * TRACK_FLARE_REACH);
        to = rv3_mul(to, track_rsqrt(f2 > 1.0f ? f2 : 1.0f));
        RtVec3 H = track_unit(rv3_add(to, V));
        float nl = 0.25f + 0.75f * light_clamp((rv3_dot(N, to) + 0.30f) / 1.30f, 0, 1), nh = rv3_dot(N, H);
        if (nh < 0) nh = 0;
        float e1 = 1.0f - nh * nh * (1.0f - 0.08f), near_by = edge * edge / (1.0f + f2 * (1.0f / (330.0f * 330.0f * TRACK_FLARE_MORE * TRACK_FLARE_MORE)));
        float k = track_flare[i].level * near_by * nl, s = track_flare[i].level * near_by * 0.08f / (e1 * e1) * fresnel * 0.35f;
        for (UINT q = 0; q < 3; ++q) {
            l[q] += ship_exhaust_rgb[q] * k * 2.2f; /* on the paint, as any light */
            lit[q] += ship_exhaust_rgb[q] * s * 3.0f;
        }
    }
    __m128 full = ship_shown_rgb(_mm_add_ps(rgb_load(l), rgb_load(lit))), shown = _mm_min_ps(full, _mm_set1_ps(1.0f));
    rgb_store(t->base, shown);
    rgb_store(t->over, _mm_mul_ps(rgb_clamp(_mm_sub_ps(full, shown)), _mm_set1_ps(1.0f - light_smoothstep(12000.0f, 18500.0f, dist))));
    t->sheen[0] = t->sheen[1] = t->sheen[2] = 0;
}
static TrackPoint track_grid[TRACK_GRID * TRACK_GRID], track_half[TRACK_GRID * TRACK_GRID];
static void track_midpoint(TrackPoint *m, const TrackPoint *a, const TrackPoint *b) {
    m->x = 0.5f * (a->x + b->x); m->y = 0.5f * (a->y + b->y); m->z = 0.5f * (a->z + b->z);
    m->u = 0.5f * (a->u + b->u); m->v = 0.5f * (a->v + b->v);
    for (UINT q = 0; q < 3; ++q) m->c[q] = 0.5f * (a->c[q] + b->c[q]);
}
/* Halve every cell along the edges it is drawn with: sides, and the a-c diagonal. */
static void track_halve(UINT cells) {
    UINT from = cells + 1u, to = cells * 2u + 1u;
    for (UINT i = 0; i < from * from; ++i) track_half[i] = track_grid[i];
    for (UINT y = 0; y < from; ++y) for (UINT x = 0; x < from; ++x) {
        const TrackPoint *p = track_half + y * from + x;
        track_grid[y * 2 * to + x * 2] = *p;
        if (x + 1 < from) track_midpoint(track_grid + y * 2 * to + x * 2 + 1, p, p + 1);
        if (y + 1 < from) track_midpoint(track_grid + (y * 2 + 1) * to + x * 2, p, p + from);
        if (x + 1 < from && y + 1 < from) track_midpoint(track_grid + (y * 2 + 1) * to + x * 2 + 1, p, p + from + 1);
    }
}
static void track_ease(TrackPoint *p, const TrackPoint *a, const TrackPoint *b, float own) {
    for (UINT q = 0; q < 3; ++q) {
        float x = 0.5f * (a->base[q] + b->base[q]), o = 0.5f * (a->over[q] + b->over[q]), s = 0.5f * (a->sheen[q] + b->sheen[q]);
        p->base[q] = x + (p->base[q] - x) * own; p->over[q] = o + (p->over[q] - o) * own; p->sheen[q] = s + (p->sheen[q] - s) * own;
    }
}
static __inline__ DWORD track_colour(const float *c) { return rgb_colour(rgb_load(c)); }
static UINT track_tone_at(UINT x, UINT y, UINT cells) { /* the baked sample nearest a point */
    return ((y * RT_SUB + cells / 2u) / cells) * RT_GRID + (x * RT_SUB + cells / 2u) / cells;
}
static BOOL track_emit(LitVertex *v, LitVertex *g, const TrackPoint *p, DWORD tag) {
    v->x = p->x; v->y = p->y; v->z = p->z; v->u = p->u; v->v = p->v;
    v->color = track_colour(p->base);
    v->specular = 0;
    v->reserved = tag;
    if (!g) return FALSE;
    *g = *v;
    g->reserved = TRACK_GLEAM_TAG;
    g->color = track_colour(p->over);
    g->specular = game[0x519290] ? 0 : track_colour(p->sheen) & 0xffffffu; /* as a hull's: not in a screen fade */
    return ((g->color | g->specular) & 0xfcfcfcu) != 0;
}
/* A grid's triangles, as the bake cuts them: a-b-c (1) and a-c-d (2) of each cell.
 * One of the two alone keeps to its side of the grid's own diagonal. */
static UINT track_cell_triangles(ShadowTriangle *t, UINT n, UINT first, UINT wide, UINT cells, UINT sides, WORD flags) {
    for (UINT y = 0; y < cells; ++y) for (UINT x = 0; x < cells; ++x) {
        WORD a = (WORD)(first + y * wide + x), b = (WORD)(a + 1), d = (WORD)(a + wide), c = (WORD)(d + 1);
        if (sides == 3 || (sides == 1 ? x >= y : y > x)) { t[n].a = c; t[n].b = b; t[n].c = a; t[n++].flags = flags; }
        if (sides == 3 || (sides == 1 ? x > y : y >= x)) { t[n].a = d; t[n].b = c; t[n].c = a; t[n++].flags = flags; }
    }
    return n;
}
static void track_shade_corner(UINT f, UINT k, const TrackLight *l, float metal, float lamps, float *out) {
    const BYTE *face = rt_baked_track_ptr + f * 20;
    static const BYTE sample[4] = {0, RT_GRID - 1u, RT_GRID_VERTS - 1u, RT_GRID_VERTS - RT_GRID};
    DWORD c = rt_drawn_colour(rt_track_colors[f * RT_GRID_VERTS + sample[k]]);
    TrackPoint p;
    p.p = rt_tr_verts[((const WORD *)face)[k]]; p.n = track_normal[f][k]; p.rain = ref_handle ? ref_face[f].rain[k] : 0;
    for (UINT q = 0; q < 3; ++q) p.c[q] = (float)((c >> (16 - q * 8)) & 255u) / 255.0f;
    BYTE tone = rt_track_tags[f * RT_GRID_VERTS + sample[k]];
    track_rail_face = ref_handle && ref_face[f].rail;
    track_shade(&p, l, l, 0, metal, tone == 0 ? 1.0f : (tone == 2 ? 0.5f : 0.08f), 1, lamps);
    for (UINT q = 0; q < 3; ++q) out[q] = p.base[q] - p.c[q];
}
static float track_face_metal(const BYTE *face) { return track_profile->rt_track_metal * (face[15] & 0x3a ? 0.35f : 1.0f); }
/* A section too far off to be cut: its corners, every few frames. */
static void track_metal_far(UINT section, UINT face_start, UINT face_count, float dist) {
    if (lb_valid && !ref_handle) return; /* its light is all it has */
    DWORD since = ui_present_serial + 1u - track_far_serial[section], period = dist < 30000.0f ? 4u : (dist < 55000.0f ? 8u : 16u);
    if (!track_far_serial[section] || since > period || (since && (ui_present_serial + section) % period == 0)) { /* (it was out of view) */
        track_far_serial[section] = ui_present_serial + 1u;
        for (UINT f = face_start; f < face_start + face_count; ++f) {
            const BYTE *face = rt_baked_track_ptr + f * 20;
            for (UINT k = 0; k < 4; ++k) {
                TrackLight l;
                float add[3];
                track_light_at(track_vertex_pair[((const WORD *)face)[k]], &l);
                track_shade_corner(f, k, &l, track_face_metal(face), face[15] & 1 ? 1.0f : 0.45f, add);
                for (UINT q = 0; q < 3; ++q) track_far[f][k][q] = (SHORT)(add[q] * 255.0f + (add[q] < 0 ? -0.5f : 0.5f));
            }
        }
    }
    track_far_face = track_far;
}
/* A layer over a section, for the frame: its points, and its triangles by page. */
typedef struct TrackLayer { LitVertex *v; ShadowList *lists; UINT verts; } TrackLayer;
static BOOL track_layer(TrackLayer *l, UINT verts, UINT tris) {
    if (!verts || verts > 60000 || rt_frame_sec_used >= RT_FRAME_MAX_SECTIONS || rt_frame_vert_used + verts > RT_FRAME_MAX_VERTS || rt_frame_tri_used + tris > RT_FRAME_MAX_TRIS) return FALSE;
    l->v = rt_frame_verts + rt_frame_vert_used; l->verts = verts;
    l->lists = rt_frame_lists + rt_frame_sec_used * 32;
    rt_frame_vert_used += verts;
    ++rt_frame_sec_used;
    for (UINT s = 0; s < 32; ++s) { l->lists[s].count = 0; l->lists[s].triangles = 0; }
    return TRUE;
}
static void track_layer_entry(const BYTE *entry, const TrackLayer *l, BOOL blended) {
    int at = *(int *)(game + 0x53f19c);
    if (at < 1 || at + 1 > 4096) return;
    BYTE *extra = render_entries + at * 96;
    copy(extra, entry, 96);
    *(UINT *)(extra + 0x40) = 0;
    *(const LitVertex **)(extra + 0x48) = l->v;
    *(UINT *)(extra + 0x4c) = l->verts;
    *(const ShadowList **)(extra + 0x50) = l->lists;
    *(UINT *)(extra + 0x54) = blended;
    *(UINT *)(extra + 0x58) = 0;
    *(int *)(game + 0x53f19c) = at + 1;
}
/* What lies on a section's faces, by the bits of `has`: under their own picture what they
 * mirror (1, and 2 where the next picture comes in), less what the clouds (4) and their
 * material (8) leave of it; over it their light (32) and what is darker for being damp (16);
 * over a rail's (64) what rough metal mirrors, in its own colours; and its relief (128, 256). */
typedef struct TrackPlan { WORD has[256]; BYTE goes[9]; WORD first[9][256]; TrackLayer entry[4]; UINT unders, overs; BYTE side[256]; ShadowList *beside[2]; BOOL split; } TrackPlan; /* `split`: the faces beside the road are drawn by themselves, for water mirrors those and not it */
static TrackPlan track_plan;
static const BYTE track_plan_order[9] = {0, 1, 2, 3, 5, 4, 6, 7, 8}; /* four under, five over */
#define TRACK_SHINES 65u /* 1 | 64 */
#define TRACK_RELIEF_STEP (1.90f / 1024.0f) /* of its page */
#ifndef TRACK_DRY_GRAIN
#define TRACK_DRY_GRAIN 1.8f /* how much more of a dry road's shine is in its relief */
#endif
#define TRACK_RELIEF_NEAR 3200.0f
#define TRACK_RELIEF_FAR 9000.0f
static BOOL track_under_room(void) { int at = *(int *)(game + 0x53f19c); return at >= 1 && at + 8 < 4096; }
/* The native draw takes 6500 points and 1800 triangles of one page at a time, and stops at
 * an entry with more (distance_patch.c). */
static BOOL track_plan_fits(const UINT *verts, UINT (*tris)[32], UINT a, UINT b) {
    UINT v = 0;
    for (UINT k = a; k < b; ++k) v += verts[track_plan_order[k]];
    if (v > 6000) return FALSE;
    for (UINT s = 0; s < 32; ++s) {
        UINT n = 0;
        for (UINT k = a; k < b; ++k) n += tris[track_plan_order[k]][s];
        if (n > 1700) return FALSE;
    }
    return TRUE;
}
static UINT track_plan_tris; /* what it comes to */
static BOOL track_plan_sort(TrackPlan *p, UINT faces, const BYTE *bucket, const BYTE *cells, UINT *sum) {
    UINT verts[9];
    static UINT tris[9][32];
    p->unders = p->overs = track_plan_tris = 0;
    rt_zero(verts, sizeof(verts)); rt_zero(tris, sizeof(tris)); rt_zero(sum, 4 * sizeof(UINT));
    for (UINT q = 0; q < faces; ++q) for (UINT k = 0; k < 9; ++k) if (p->has[q] >> k & 1) {
        verts[k] += (cells[q] + 1u) * (cells[q] + 1u);
        tris[k][bucket[q]] += cells[q] * cells[q] * 2u;
        track_plan_tris += cells[q] * cells[q] * 2u;
    }
    if (!verts[0]) {} else if (track_plan_fits(verts, tris, 0, 4)) { p->unders = 1; for (UINT k = 0; k < 4; ++k) p->goes[track_plan_order[k]] = 0; }
    else if (track_plan_fits(verts, tris, 0, 2) && track_plan_fits(verts, tris, 2, 4)) { p->unders = 2; for (UINT k = 0; k < 4; ++k) p->goes[track_plan_order[k]] = k >= 2; }
    else return FALSE;
    if (!verts[4] && !verts[5] && !verts[6] && !verts[7]) {} else if (track_plan_fits(verts, tris, 4, 9)) { p->overs = 1; for (UINT k = 4; k < 9; ++k) p->goes[track_plan_order[k]] = 2; }
    else if (track_plan_fits(verts, tris, 4, 7) && track_plan_fits(verts, tris, 7, 9)) { p->overs = 2; for (UINT k = 4; k < 9; ++k) p->goes[track_plan_order[k]] = k < 7 ? 2 : 3; }
    else if (track_plan_fits(verts, tris, 4, 5) && track_plan_fits(verts, tris, 5, 9)) { p->overs = 2; for (UINT k = 4; k < 9; ++k) p->goes[track_plan_order[k]] = k < 5 ? 2 : 3; }
    else return FALSE;
    for (UINT k = 0; k < 9; ++k) if (verts[k]) sum[p->goes[k]] += verts[k];
    if (p->unders == 2 && !sum[1]) p->unders = 1;
    return TRUE;
}
static BOOL track_plan_make(TrackPlan *p, UINT faces, const BYTE *bucket, const BYTE *cells) {
    UINT sum[4];
    BOOL fits = track_plan_sort(p, faces, bucket, cells, sum);
    if (!fits || !track_plan_tris || rt_frame_tri_used + track_plan_tris > RT_FRAME_MAX_TRIS) { p->unders = p->overs = 0; return FALSE; }
    UINT sections = 0, points = 0;
    for (UINT e = 0; e < 4; ++e) if (sum[e]) { ++sections; points += sum[e]; }
    if (rt_frame_sec_used + sections > RT_FRAME_MAX_SECTIONS || rt_frame_vert_used + points > RT_FRAME_MAX_VERTS) { p->unders = p->overs = 0; return FALSE; }
    for (UINT e = 0; e < 4; ++e) { if (sum[e]) track_layer(p->entry + e, sum[e], 0); sum[e] = 0; }
    for (UINT i = 0; i < 9; ++i) {
        UINT k = track_plan_order[i];
        for (UINT q = 0; q < faces; ++q) if (p->has[q] >> k & 1) { p->first[k][q] = (WORD)sum[p->goes[k]]; sum[p->goes[k]] += (cells[q] + 1u) * (cells[q] + 1u); }
    }
    return TRUE;
}
static void track_plan_lists(TrackPlan *p, UINT faces, const BYTE *bucket, const WORD *flags, const BYTE *cells) {
    for (UINT e = 0; e < 4; ++e) {
        if (e < 2 ? e >= p->unders : e - 2 >= p->overs) continue;
        for (UINT s = 0; s < 32; ++s) {
            ShadowTriangle *t = rt_frame_tris + rt_frame_tri_used;
            UINT n = 0;
            for (UINT i = e < 2 ? 0 : 4; i < (e < 2 ? 4u : 9u); ++i) {
                UINT k = track_plan_order[i];
                if (p->goes[k] != e) continue;
                for (UINT q = 0; q < faces; ++q) if ((p->has[q] >> k & 1) && bucket[q] == s && !(p->split && p->side[q]))
                    n = track_cell_triangles(t, n, p->first[k][q], cells[q] + 1u, cells[q], 3, flags[q]);
            }
            p->entry[e].lists[s].count = n; p->entry[e].lists[s].triangles = t;
            rt_frame_tri_used += n;
            if (e < 2 || !p->split) continue;
            t += n; n = 0;
            for (UINT i = 4; i < 9u; ++i) {
                UINT k = track_plan_order[i];
                if (p->goes[k] != e) continue;
                for (UINT q = 0; q < faces; ++q) if ((p->has[q] >> k & 1) && bucket[q] == s && p->side[q])
                    n = track_cell_triangles(t, n, p->first[k][q], cells[q] + 1u, cells[q], 3, flags[q]);
            }
            p->beside[e - 2][s].count = n; p->beside[e - 2][s].triangles = t;
            rt_frame_tri_used += n;
        }
    }
}
/* Into the queue: those under a section's own picture take its place, and it comes next. */
static void track_plan_queue(const TrackPlan *p, BYTE *entry) {
    BYTE kept[96];
    copy(kept, entry, 96);
    if (p->unders) {
        int at = *(int *)(game + 0x53f19c);
        for (UINT e = 0; e < p->unders + 1u; ++e) {
            BYTE *x = e ? render_entries + (at + (int)e - 1) * 96 : entry;
            copy(x, kept, 96);
            if (e) *(UINT *)(x + 0x40) = 0;
            if (e == p->unders) break;
            *(const LitVertex **)(x + 0x48) = p->entry[e].v;
            *(UINT *)(x + 0x4c) = p->entry[e].verts;
            *(const ShadowList **)(x + 0x50) = p->entry[e].lists;
        }
        *(int *)(game + 0x53f19c) = at + (int)p->unders;
    }
    for (UINT e = 2; e < 2 + p->overs; ++e) track_layer_entry(kept, p->entry + e, FALSE);
}
static __inline__ DWORD track_grey(float c) { DWORD g = (DWORD)(light_clamp(c, 0, 255.0f) + 0.5f); return 0xff000000u | g << 16 | g << 8 | g; }
static void track_plan_put(const TrackPlan *p, UINT q, UINT i, const LitVertex *place, const RefPoint *r, UINT face, float fu, float fv) {
    for (UINT k = 0; k < 9; ++k) {
        if (!(p->has[q] >> k & 1)) continue;
        LitVertex *v = p->entry[p->goes[k]].v + p->first[k][q] + i;
        v->x = place->x; v->y = place->y; v->z = place->z;
        v->specular = 0;
        if (k >= 7) { /* as on the hulls: less by its height where the light leans, more by it here (even at middle height) */
            float c = light_clamp(r->cut, 0, 1);
            v->reserved = k == 7 ? SHIP_DENT_TAG : SHIP_BUMP_TAG;
            v->color = track_grey((k == 7 ? c : light_clamp(c / (1.0f - 0.5f * c), 0, 1)) * 255.0f);
            v->u = place->u + (k == 7 ? r->lean[0] * TRACK_RELIEF_STEP : 0); v->v = place->v + (k == 7 ? r->lean[1] * TRACK_RELIEF_STEP : 0);
        } else if (k == 6) {
            v->reserved = TRACK_RAIL_TAG;
            v->color = track_grey(r->c[0]);
            v->specular = game[0x519290] ? 0 : track_colour(r->glint) & 0xffffffu; /* its lamps; not in a screen fade */
            v->u = r->u[0]; v->v = r->v[0];
        } else if (k < 2) {
            float c = r->c[k] + 0.5f;
            v->reserved = k ? TRACK_MIRROR2_TAG : TRACK_MIRROR_TAG;
            v->color = 0xff000000u | (DWORD)(c * (1.0f - 0.16f * r->tint)) << 16 | (DWORD)(c * (1.0f - 0.03f * r->tint)) << 8 | (DWORD)c;
            v->u = r->u[k]; v->v = r->v[k];
        } else if (k == 2) {
            v->reserved = TRACK_CLOUD_TAG;
            v->color = (DWORD)(r->mask * 255.0f + 0.5f) << 24;
            v->u = r->cu; v->v = r->cv;
        } else if (k == 3) {
            v->reserved = TRACK_GLOSS_TAG;
            v->color = track_grey(r->dull * 255.0f);
            v->u = place->u; v->v = place->v;
        } else if (k == 4) {
            v->reserved = TRACK_DAMP_TAG;
            v->color = track_grey(r->damp * 255.0f);
            v->u = r->cu; v->v = r->cv;
        } else {
            v->reserved = SCENE_LIGHT_TAG;
            v->color = 0xffffffffu;
            lm_road_uv(face, fu, fv, &v->u, &v->v);
        }
    }
}
static void track_shine_between(RefPoint *o, const RefPoint *c, float fu, float fv) { /* of four corners round a face */
    float w[4] = {(1 - fu) * (1 - fv), fu * (1 - fv), fu * fv, (1 - fu) * fv};
    for (UINT i = 0; i < sizeof(*o) / sizeof(float); ++i)
        ((float *)o)[i] = ((const float *)c)[i] * w[0] + ((const float *)(c + 1))[i] * w[1] + ((const float *)(c + 2))[i] * w[2] + ((const float *)(c + 3))[i] * w[3];
}
static void track_shine_ease(RefPoint *p, const RefPoint *a, const RefPoint *b, float own) {
    for (UINT i = 0; i < sizeof(*p) / sizeof(float); ++i) {
        float x = 0.5f * (((const float *)a)[i] + ((const float *)b)[i]);
        ((float *)p)[i] = x + (((const float *)p)[i] - x) * own;
    }
}
static DWORD track_over_tag(DWORD tag) { return tag == RT_BAKED_SHADE_TAG ? RT_OVER_SHADE_TAG : (tag == RT_BAKED_SUN_TAG ? RT_OVER_SUN_TAG : RT_OVER_MID_TAG); }
/* The same for a section drawn by the bake's own path, on its very points. What it mirrors
 * is worked out at its corners and goes evenly between them. src: those corners, in their
 * order round a face; v: what is drawn, and where a face's begin in it. */
static BOOL track_far_shines(void) {
    return track_metal_serial == ui_present_serial + 1u && track_metal_frame && track_profile->rt_track_metal > 0 && distance_active && ref_frame() && track_under_room();
}
static BOOL track_far_lit(void) { return lb_valid && track_metal_serial == ui_present_serial + 1u && track_metal_frame && distance_active; }
static void track_far_layers(BYTE *entry, UINT face_start, UINT face_count, RtVec3 moved, const LitVertex *src, LitVertex *v, const WORD *voff, const BYTE *bucket, const WORD *flags) {
    if (track_metal_serial != ui_present_serial + 1u || !track_metal_frame || (track_profile->rt_track_metal <= 0 && !lb_valid) || !distance_active || face_count > 256) return;
    UINT section = track_face_section[face_start];
    if (section >= track_sections) return;
    RtVec3 gone = rv3_sub(track_centre[section], track_eye);
    float gone_by = light_sqrt(rv3_dot(gone, gone)) - track_size[section];
    static BYTE cells[256];
    TrackPlan *p = &track_plan;
    BOOL wet = track_far_shines();
    p->split = FALSE;
    for (UINT q = 0; q < face_count; ++q) {
        p->has[q] = 0;
        if (bucket[q] == 255) continue;
        cells[q] = (BYTE)(1u << rt_track_level[face_start + q]);
        if (wet) p->has[q] = ref_layers(face_start + q, bucket[q], src + q * 4u);
        if ((cells[q] > 1 || lb_valid) && gone_by < (lb_valid ? 1.6f * TRACK_LIGHT_FAR : TRACK_LIGHT_FAR) && lm_road_lit(face_start + q)) p->has[q] |= 32;
    }
    if (!track_plan_make(p, face_count, bucket, cells)) { if (wet) puddle_section(entry, face_start, face_count, moved); return; }
    for (UINT q = 0; q < face_count; ++q) {
        if (!p->has[q]) continue;
        UINT f = face_start + q, n = cells[q];
        const RefFace *r = ref_face + f;
        RefPoint corner[4], at;
        if (p->has[q] & TRACK_SHINES) for (UINT i = 0; i < 4; ++i) {
            const LitVertex *c = src + q * 4u + i;
            ref_point(corner + i, rv3_add(moved, rv3(c->x * 4096.0f, -c->y * 4096.0f, c->z * 4096.0f)), track_normal[f][i], r, r->w[i], r->rain[i], r->level[i], (p->has[q] & 2) != 0, FALSE);
        }
        for (UINT i = 0; i < (n + 1u) * (n + 1u); ++i) {
            static const BYTE round[4] = {0, 1, 3, 2}; /* an uncut face's points are the corners in their order round it */
            LitVertex *own = v + voff[q] + (n == 1 ? round[i] : i);
            float fu = (float)(i % (n + 1u)) / (float)n, fv = (float)(i / (n + 1u)) / (float)n;
            if (p->has[q] & TRACK_SHINES) {
                track_shine_between(&at, corner, fu, fv);
                if (p->has[q] & 1) own->reserved = track_over_tag(own->reserved);
                if (at.rest > 0.004f) {
                    UINT keep = (UINT)((1.0f - at.rest) * 256.0f);
                    DWORD c = own->color;
                    own->color = (c & 0xff000000u) | (((c & 0xff00ffu) * keep >> 8) & 0xff00ffu) | (((c & 0xff00u) * keep >> 8) & 0xff00u);
                }
            }
            track_plan_put(p, q, i, own, &at, f, fu, fv);
        }
    }
    track_plan_lists(p, face_count, bucket, flags, cells);
    track_plan_queue(p, entry);
    if (wet) puddle_section(entry, face_start, face_count, moved);
}
/* A ship's exhaust on the road: its light on the paint, and its broken mirror image. On
 * patches of their own over the road's points, close together under the nozzle, so it has
 * a shape however coarse the road is cut. They lie a hair nearer the eye, which is where
 * the points' own space begins. */
#define TRACK_POOL_REACH (1150.0f * TRACK_FLARE_MORE)
#define TRACK_POOL_CELLS 10u  /* on the face it is over; */
#define TRACK_POOL_AROUND 6u  /* on those beside that */
static RtVec3 track_surface(const RtVec3 *c, const float (*t)[2], UINT n, float u, float v, float *uv) { /* of a face as it is drawn: cut n by n, each cell along its a-c */
    float x = u * (float)n, y = v * (float)n;
    UINT ix = (UINT)x, iy = (UINT)y;
    if (ix >= n) ix = n - 1u;
    if (iy >= n) iy = n - 1u;
    x -= (float)ix; y -= (float)iy;
    RtVec3 at[4];
    float st[4][2];
    for (UINT k = 0; k < 4; ++k) { /* a b c d */
        float a = (float)(ix + (k == 1 || k == 2)) / (float)n, b = (float)(iy + (k >= 2)) / (float)n, w[4] = {(1 - a) * (1 - b), a * (1 - b), a * b, (1 - a) * b};
        at[k] = rv3_add(rv3_add(rv3_mul(c[0], w[0]), rv3_mul(c[1], w[1])), rv3_add(rv3_mul(c[2], w[2]), rv3_mul(c[3], w[3])));
        for (UINT q = 0; q < 2; ++q) st[k][q] = t[0][q] * w[0] + t[1][q] * w[1] + t[2][q] * w[2] + t[3][q] * w[3];
    }
    float w[4] = {x >= y ? 1 - x : 1 - y, x >= y ? x - y : 0, x >= y ? y : x, x >= y ? 0 : y - x};
    for (UINT q = 0; q < 2; ++q) uv[q] = st[0][q] * w[0] + st[1][q] * w[1] + st[2][q] * w[2] + st[3][q] * w[3];
    return rv3_add(rv3_add(rv3_mul(at[0], w[0]), rv3_mul(at[1], w[1])), rv3_add(rv3_mul(at[2], w[2]), rv3_mul(at[3], w[3])));
}
static void track_flare_patches(const BYTE *entry, UINT face_start, UINT face_count, const BYTE *bucket, const WORD *flags, const LitVertex *src) {
    static struct { BYTE q, flare, cells; WORD first; float u, v, hu, hv; } patch[48];
    UINT patches = 0, verts = 0, tris = 0, per[32], sets = *(const WORD *)(game + 0xc8620) + 1u;
    if (sets > 32) return;
    for (UINT s = 0; s < 32; ++s) per[s] = 0;
    float wet_track = ref_handle ? ref_wetness(track_profile->rt_track_wet) * (1.0f - 0.5f * track_profile->rt_track_ice) : 0;
    float streak = lb_exstreak_now > 0 ? lb_exstreak_now : 0;
    float pool_reach = TRACK_POOL_REACH * (1.0f + 0.70f * streak);
    for (UINT pass = 0; pass < 2; ++pass) for (UINT q = 0; q < face_count; ++q) { /* those it is over first */
        if (bucket[q] == 255) continue;
        RtVec3 c[4];
        for (UINT k = 0; k < 4; ++k) c[k] = rt_tr_verts[((const WORD *)(rt_baked_track_ptr + (face_start + q) * 20))[k]];
        RtVec3 u = rv3_mul(rv3_add(rv3_sub(c[1], c[0]), rv3_sub(c[2], c[3])), 0.5f), w = rv3_mul(rv3_add(rv3_sub(c[3], c[0]), rv3_sub(c[2], c[1])), 0.5f), n = rv3_cross(u, w);
        float uu = rv3_dot(u, u), uw = rv3_dot(u, w), ww = rv3_dot(w, w), det = uu * ww - uw * uw, nn = rv3_dot(n, n);
        if (det < 1.0f || nn < 1.0f) continue;
        for (UINT i = 0; i < track_flares && patches < 48; ++i) {
            RtVec3 off = rv3_sub(track_flare[i].at, rv3_mul(rv3_add(rv3_add(c[0], c[1]), rv3_add(c[2], c[3])), 0.25f));
            float above = rv3_dot(off, n) * track_rsqrt(nn), ou = rv3_dot(off, u), ow = rv3_dot(off, w);
            if (above * above > pool_reach * pool_reach) continue;
            float x = 0.5f + (ou * ww - ow * uw) / det, y = 0.5f + (ow * uu - ou * uw) / det, hu = pool_reach * light_sqrt(ww / det), hv = pool_reach * light_sqrt(uu / det);
            if (x + hu <= 0 || x - hu >= 1 || y + hv <= 0 || y - hv >= 1) continue;
            BOOL over = x > -0.3f * hu && x < 1 + 0.3f * hu && y > -0.3f * hv && y < 1 + 0.3f * hv;
            UINT cells = over ? TRACK_POOL_CELLS : TRACK_POOL_AROUND, points = (cells + 1u) * (cells + 1u) * 2u, own = cells * cells * 2u, s = bucket[q], beside = (s + 1u) % sets;
            if (over == (pass != 0) || per[s] + own > 1700u || per[beside] + own * (beside == s ? 2u : 1u) > 1700u || verts + points > 6000u) continue;
            per[s] += own; per[beside] += own; /* its mirror image has no picture: it may lie with another page's */
            patch[patches].q = (BYTE)q; patch[patches].flare = (BYTE)i; patch[patches].cells = (BYTE)cells; patch[patches].first = (WORD)verts;
            patch[patches].u = x; patch[patches].v = y; patch[patches].hu = hu; patch[patches].hv = hv;
            verts += points; tris += own * 2u;
            ++patches;
        }
    }
    TrackLayer l;
    if (!patches || rt_frame_tri_used + tris > RT_FRAME_MAX_TRIS || !track_layer(&l, verts, 0)) return;
    BOOL any = FALSE;
    for (UINT i = 0; i < patches; ++i) {
        UINT q = patch[i].q, f = face_start + q, n = 1u << rt_track_level[f], cells = patch[i].cells, each = (cells + 1u) * (cells + 1u);
        const WORD *fv = (const WORD *)(rt_baked_track_ptr + f * 20);
        const TrackFlare *flare = track_flare + patch[i].flare;
        RtVec3 world[4], local[4];
        float st[4][2];
        for (UINT k = 0; k < 4; ++k) {
            world[k] = rt_tr_verts[fv[k]];
            local[k] = rv3(src[q * 4u + k].x, src[q * 4u + k].y, src[q * 4u + k].z);
            st[k][0] = src[q * 4u + k].u; st[k][1] = src[q * 4u + k].v;
        }
        for (UINT j = 0; j < each; ++j) {
            float a = (float)(j % (cells + 1u)) * (2.0f / (float)cells) - 1.0f, b = (float)(j / (cells + 1u)) * (2.0f / (float)cells) - 1.0f, uv[2], lamp[2];
            /* Close together in the middle. */
            float fu = light_clamp(patch[i].u + patch[i].hu * a * (0.22f + 0.78f * a * a), 0, 1), fv2 = light_clamp(patch[i].v + patch[i].hv * b * (0.22f + 0.78f * b * b), 0, 1);
            RtVec3 at = track_surface(local, (const float (*)[2])st, n, fu, fv2, uv), p = track_surface(world, (const float (*)[2])st, n, fu, fv2, lamp);
            const RtVec3 *cn = track_normal[f];
            RtVec3 N = track_unit(rv3_add(rv3_add(rv3_mul(cn[0], (1 - fu) * (1 - fv2)), rv3_mul(cn[1], fu * (1 - fv2))), rv3_add(rv3_mul(cn[2], fu * fv2), rv3_mul(cn[3], (1 - fu) * fv2))));
            RtVec3 to = rv3_sub(flare->at, p), V = rv3_sub(track_eye, p);
            float d2 = rv3_dot(to, to), edge = 1.0f - d2 / (pool_reach * pool_reach), paint[3], gloss[3];
            edge = edge > 0 ? edge : 0;
            RtVec3 L = rv3_mul(to, track_rsqrt(d2 > 1.0f ? d2 : 1.0f)), E = track_unit(V);
            float nl = light_clamp((rv3_dot(N, L) + 0.30f) / 1.30f, 0, 1), near_by = edge * edge / (1.0f + d2 * (1.0f / (260.0f * 260.0f * TRACK_FLARE_MORE * TRACK_FLARE_MORE)));
            float k = flare->level * near_by * (0.25f + 0.75f * nl) * 2.2f;
            /* Where the road mirrors it: long towards the eye, narrow across, the more so the wetter. */
            RtVec3 H = track_unit(rv3_add(L, E)), T = rv3_sub(E, rv3_mul(N, rv3_dot(E, N)));
            T = rv3_mul(T, track_rsqrt(rv3_dot(T, T)));
            RtVec3 B = rv3_cross(N, T);
            float nh = rv3_dot(H, N), hx = rv3_dot(H, T), hy = rv3_dot(H, B), rain = ref_handle ? (ref_face[f].rain[0] + ref_face[f].rain[1] + ref_face[f].rain[2] + ref_face[f].rain[3]) * 0.25f : 0, wet = wet_track * rain;
            float along = (0.42f - 0.12f * wet) * (1.0f + 0.50f * streak), across = (0.34f - 0.21f * wet) / (1.0f + 0.40f * streak), graze = 1.0f - light_clamp(rv3_dot(E, N), 0, 1);
            nh = nh > 0.05f ? nh : 0.05f;
            float slope = (hx * hx / (along * along) + hy * hy / (across * across)) / (nh * nh);
            float s = flare->level * edge * edge * (0.05f + 0.60f * wet) * (1.0f + 0.70f * streak) * (0.35f + 0.65f * graze * graze) / (1.0f + slope) / (1.0f + slope);
            for (UINT c = 0; c < 3; ++c) { paint[c] = ship_exhaust_rgb[c] * k; gloss[c] = ship_exhaust_rgb[c] * s * 1.5f + s * s * s * s * 0.20f; }
            LitVertex *v = l.v + patch[i].first + j, *m = v + each;
            rt_zero(v, sizeof(*v)); rt_zero(m, sizeof(*m));
            float nearer = 1.0f - light_clamp(16.0f * track_rsqrt(rv3_dot(V, V)), 0.0012f, 0.02f); /* past how the face bends between them */
            v->x = m->x = at.x * nearer; v->y = m->y = at.y * nearer; v->z = m->z = at.z * nearer;
            v->u = uv[0]; v->v = uv[1];
            v->reserved = TRACK_GLEAM_TAG; m->reserved = SHIP_HALO_TAG;
            float shown[3];
            rgb_store(shown, ship_shown_rgb(rgb_clamp(rgb_load(paint)))); v->color = track_colour(shown);
            rgb_store(shown, ship_shown_rgb(rgb_clamp(rgb_load(gloss)))); m->color = track_colour(shown);
            if ((v->color | m->color) & 0xf8f8f8u) any = TRUE;
        }
    }
    if (!any) return;
    for (UINT s = 0; s < 32; ++s) {
        ShadowTriangle *t = rt_frame_tris + rt_frame_tri_used;
        UINT made = 0;
        for (UINT part = 0; part < 2; ++part) for (UINT i = 0; i < patches; ++i) if ((part ? (bucket[patch[i].q] + 1u) % sets : bucket[patch[i].q]) == s) {
            UINT cells = patch[i].cells;
            made = track_cell_triangles(t, made, patch[i].first + part * (cells + 1u) * (cells + 1u), cells + 1u, cells, 3, flags[patch[i].q]);
        }
        l.lists[s].count = made; l.lists[s].triangles = t;
        rt_frame_tri_used += made;
    }
    ship_metal_entry(entry, l.v, l.verts, l.lists);
}
/* Where the light leans at a point of the road, along its page: from where more of it comes
 * than from the other side, and, as what is rough shows most of what lies ahead, away from
 * the eye; and how deep its relief shows there. */
typedef struct TrackCarve { float lean[2], cut; } TrackCarve;
static BOOL track_relief_here(float gone_by, UINT face, UINT slot) {
    return distance_active && lb_valid && gone_by < TRACK_RELIEF_FAR && track_profile->rt_track_relief > 0 && face < rt_baked_face_count && ship_relief_ready(slot);
}
static __inline__ float track_light_from(const TrackLight *a, const TrackLight *b, float w, RtVec3 d) {
    float y[SHIP_SH], c[4];
    __m128 sum = _mm_setzero_ps(), wu = _mm_set1_ps(1.0f - w), ww = _mm_set1_ps(w);
    ship_sh_basis(d, y);
    for (UINT k = 0; k < SHIP_SH; ++k) sum = _mm_add_ps(sum, _mm_mul_ps(_mm_add_ps(_mm_mul_ps(_mm_loadu_ps(a->sh[k]), wu), _mm_mul_ps(_mm_loadu_ps(b->sh[k]), ww)), _mm_set1_ps(y[k])));
    _mm_storeu_ps(c, sum);
    float l = 0.30f * c[0] + 0.59f * c[1] + 0.11f * c[2];
    return l > 0.004f ? l : 0.004f;
}
/* What of it the light makes does not change: once for a face, at its corners. */
static float (*track_lean)[4][2];
static const float (*track_relief_face(UINT f, const TrackLight *a, const TrackLight *b, const float *end, RtVec3 tu, RtVec3 tv))[2] {
    if (!track_lean) track_lean = (float (*)[4][2])rt_valloc(SCENE_TRACK_MAX_FACES * sizeof(*track_lean));
    if (!track_lean) return 0;
    const RtVec3 way[2] = {tu, tv};
    for (UINT k = 0; !track_leans[f] && k < 4; ++k) for (UINT q = 0; q < 2; ++q) {
        RtVec3 n = track_normal[f][k], side = rv3_mul(way[q], 0.75f);
        float to = track_light_from(a, b, end[k], track_unit(rv3_add(n, side))), fro = track_light_from(a, b, end[k], track_unit(rv3_sub(n, side)));
        track_lean[f][k][q] = 1.9f * (to - fro) / (to + fro);
    }
    track_leans[f] = TRUE;
    return (const float (*)[2])track_lean[f];
}
static void track_relief_point(TrackCarve *o, const TrackPoint *t, float light_u, float light_v, float thrown, RtVec3 tu, RtVec3 tv) {
    RtVec3 away = rv3_sub(t->p, track_eye), n = t->n;
    float d2 = rv3_dot(away, away), near_by = track_rsqrt(d2 > 1.0f ? d2 : 1.0f), fade = 1.0f - light_smoothstep(TRACK_RELIEF_NEAR, TRACK_RELIEF_FAR, d2 * near_by);
    o->lean[0] = o->lean[1] = o->cut = 0;
    if (fade <= 0) return;
    RtVec3 look = rv3_mul(away, near_by), ahead = rv3_sub(look, rv3_mul(n, rv3_dot(look, n)));
    float lean[2] = {light_u + 0.42f * rv3_dot(ahead, tu), light_v + 0.42f * rv3_dot(ahead, tv)};
    float far_over = lean[0] * lean[0] + lean[1] * lean[1], k = far_over > 1.0f ? track_rsqrt(far_over) : 1.0f;
    o->lean[0] = lean[0] * k; o->lean[1] = lean[1] * k;
    /* A normal map is not a pattern: it is seen by what light does on it. So where that comes
     * from all round there is none of it, and the more the more it comes from one side; and in
     * as much of what is seen as is thrown back, and not the road's own picture. */
    float sides = light_smoothstep(0.12f, 0.85f, light_sqrt(light_u * light_u + light_v * light_v));
    o->cut = light_clamp(track_profile->rt_track_relief * (0.46f * sides + 0.75f * light_clamp(thrown, 0, 1)), 0, 0.62f) * fade * track_metal_share;
}
/* Draw a section as metal instead. FALSE: it is left to its baked colours. */
static BOOL track_metal_section(BYTE *entry, UINT face_start, UINT face_count) {
    track_far_face = 0;
    if (!track_metal_begin() || (track_profile->rt_track_metal <= 0 && !lb_valid) || !face_count || face_count > 64 ||
        face_start + face_count > rt_baked_face_count || rt_frame_sec_used + 3u > RT_FRAME_MAX_SECTIONS) return FALSE;
    UINT section = track_face_section[face_start];
    if (section >= track_sections) return FALSE;
    if (!track_metal_seen(track_centre[section], track_size[section], TRACK_METAL_FAR)) return FALSE;
    RtVec3 gone = rv3_sub(track_centre[section], track_eye);
    float gone_by = light_sqrt(rv3_dot(gone, gone)) - track_size[section];
    if (gone_by > TRACK_CUT_2) { track_metal_far(section, face_start, face_count, gone_by); return FALSE; }
    const LitVertex *src = *(const LitVertex *const *)(entry + 0x48);
    const ShadowList *lists = *(const ShadowList *const *)(entry + 0x50);
    UINT sets = *(const WORD *)(game + 0xc8620) + 1u;
    if (!src || !lists || sets > 32 || *(const UINT *)(entry + 0x4c) != face_count * 4) return FALSE;
    static BYTE bucket[64], cells[64], mixed[64];
    static WORD flags[64], first[64];
    static float own[64];
    for (UINT q = 0; q < face_count; ++q) bucket[q] = 255;
    for (UINT s = 0; s < sets; ++s) for (UINT t = 0; lists[s].triangles && t < lists[s].count; ++t) {
        UINT q = lists[s].triangles[t].c >> 2;
        if (q < face_count && bucket[q] == 255) { bucket[q] = (BYTE)s; flags[q] = lists[s].triangles[t].flags; }
    }
    TrackPlan *plan = &track_plan;
    BOOL wet = distance_active && ref_frame() && track_under_room(), planned, flared = FALSE;
    const RtVec3 own_moved = rv3_sub(rt_tr_verts[*(const WORD *)(rt_baked_track_ptr + face_start * 20)], rv3(src[0].x * 4096.0f, -src[0].y * 4096.0f, src[0].z * 4096.0f));
    plan->split = wet && rt_frame_sec_used + 10u < RT_FRAME_MAX_SECTIONS && puddle_mirrors(entry, own_moved);
    for (UINT q = 0; q < face_count; ++q) {
        plan->has[q] = 0;
        plan->side[q] = !((rt_baked_track_ptr + (face_start + q) * 20)[15] & 1);
        if (bucket[q] == 255) continue;
        if (wet) plan->has[q] = ref_layers(face_start + q, bucket[q], src + q * 4u);
        if (plan->split && plan->side[q]) plan->has[q] &= 64; /* (nothing lies under them) */
        if (track_relief_here(gone_by, face_start + q, bucket[q])) plan->has[q] |= 128 | 256;
        if (distance_active && lm_road_lit(face_start + q)) plan->has[q] |= 32;
    }
    for (UINT i = 0; i < 2 && plan->split; ++i) { plan->beside[i] = rt_frame_lists + rt_frame_sec_used++ * 32; for (UINT s = 0; s < 32; ++s) { plan->beside[i][s].count = 0; plan->beside[i][s].triangles = 0; } }
    for (UINT i = 0; i < track_flares && !flared; ++i) {
        RtVec3 d = rv3_sub(track_flare[i].at, track_centre[section]);
        float reach = track_size[section] + TRACK_POOL_REACH * (1.0f + 0.70f * (lb_exstreak_now > 0 ? lb_exstreak_now : 0));
        flared = rv3_dot(d, d) < reach * reach;
    }
    /* How fine: by distance, never coarser than the bake; and no finer than lets all that
     * lies on it be drawn. */
    UINT verts = 0, tris = 0, cap = 8;
    for (; cap; cap /= 2) {
        verts = tris = 0;
        for (UINT q = 0; q < face_count; ++q) {
            if (bucket[q] == 255) continue;
            UINT f = face_start + q, baked = 1u << rt_track_level[f], want = 1;
            const WORD *fv = (const WORD *)(rt_baked_track_ptr + f * 20);
            float near2 = 1e30f, dist, limit = 0;
            for (UINT i = 0; i < 9; ++i) {
                float a = 0.5f * (float)(i % 3), b = 0.5f * (float)(i / 3);
                RtVec3 at = rv3_add(rv3_mul(rv3_add(rv3_mul(rt_tr_verts[fv[0]], 1 - a), rv3_mul(rt_tr_verts[fv[1]], a)), 1 - b),
                                    rv3_mul(rv3_add(rv3_mul(rt_tr_verts[fv[3]], 1 - a), rv3_mul(rt_tr_verts[fv[2]], a)), b));
                RtVec3 d = rv3_sub(at, track_eye);
                float d2 = rv3_dot(d, d);
                if (d2 < near2) near2 = d2;
            }
            dist = light_sqrt(near2);
            if (dist < TRACK_CUT_4) { want = 4; limit = TRACK_CUT_4; }
            else if (dist < TRACK_CUT_2) { want = 2; limit = TRACK_CUT_2; }
            if (want > cap) want = cap;
            own[q] = 0;
            mixed[q] = FALSE;
            if (want > baked) {
                for (UINT i = 1; i < RT_GRID_VERTS; ++i) if (rt_track_tags[f * RT_GRID_VERTS + i] != rt_track_tags[f * RT_GRID_VERTS]) mixed[q] = TRUE;
                own[q] = limit;
            }
            cells[q] = (BYTE)(want > baked ? want : baked);
            first[q] = (WORD)verts;
            UINT part = cells[q] / baked + 1u;
            verts += mixed[q] ? baked * baked * 2u * part * part : (cells[q] + 1u) * (cells[q] + 1u);
            tris += cells[q] * cells[q] * 2u;
        }
        UINT sum[4];
        if (verts <= 4000 && tris <= 1600 && track_plan_sort(plan, face_count, bucket, cells, sum)) break;
    }
    if (!cap || !verts || rt_frame_vert_used + verts * 2u > RT_FRAME_MAX_VERTS || rt_frame_tri_used + tris > RT_FRAME_MAX_TRIS) return FALSE;
    LitVertex *out = rt_frame_verts + rt_frame_vert_used, *gleam = distance_active ? out + verts : 0;
    ShadowList *out_lists = rt_frame_lists + rt_frame_sec_used++ * 32;
    rt_frame_vert_used += verts * 2u; /* its own two, then what lies on them */
    UINT own_tris = rt_frame_tri_used;
    rt_frame_tri_used += tris;
    static RefPoint shine[TRACK_GRID * TRACK_GRID];
    static TrackCarve carve[TRACK_GRID * TRACK_GRID];
    planned = track_plan_make(plan, face_count, bucket, cells);
    if (!planned) for (UINT q = 0; q < face_count; ++q) plan->has[q] = 0;
    BOOL any = FALSE;
    for (UINT q = 0; q < face_count; ++q) {
        if (bucket[q] == 255) continue;
        UINT f = face_start + q, n = 1u << rt_track_level[f], wide = cells[q] + 1u;
        const BYTE *face = rt_baked_track_ptr + f * 20;
        const DWORD *baked = rt_track_colors + f * RT_GRID_VERTS;
        const BYTE *tags = rt_track_tags + f * RT_GRID_VERTS;
        BOOL finer = cells[q] > n;
        /* The grid the bake draws with, its corners first, then halves of halves. */
        static const BYTE corner_of[4] = {0, 1, 3, 2};
        for (UINT k = 0; k < 4; ++k) {
            const LitVertex *v = src + q * 4 + corner_of[k];
            TrackPoint *p = track_grid + k;
            p->x = v->x; p->y = v->y; p->z = v->z; p->u = v->u; p->v = v->v;
        }
        for (UINT c = 1; c < n; c *= 2) { /* bilinear, as rt_subdivide_track_entry cuts it */
            UINT to = c * 2u + 1u;
            track_halve(c);
            for (UINT y = 1; y < to; y += 2) for (UINT x = 1; x < to; x += 2)
                track_midpoint(track_grid + y * to + x, track_grid + (y - 1) * to + x, track_grid + (y + 1) * to + x);
        }
        for (UINT y = 0; y <= n; ++y) for (UINT x = 0; x <= n; ++x) {
            DWORD c = rt_drawn_colour(baked[(y * (RT_SUB / n)) * RT_GRID + x * (RT_SUB / n)]);
            TrackPoint *p = track_grid + y * (n + 1u) + x;
            for (UINT i = 0; i < 3; ++i) p->c[i] = (float)((c >> (16 - i * 8)) & 255) / 255.0f;
        }
        for (UINT c = n; c < cells[q]; c *= 2) track_halve(c);
        /* Its light: between the sections it touches. */
        TrackPair pair[4], other;
        TrackLight from, to;
        float end[4];
        for (UINT k = 0; k < 4; ++k) pair[k] = track_vertex_pair[((const WORD *)face)[k]];
        other = pair[0];
        for (UINT k = 0; k < 4; ++k) {
            end[k] = pair[k].a == pair[0].a && pair[k].b == pair[0].b ? 0.0f : 1.0f;
            if (end[k] > 0) other = pair[k];
        }
        track_light_at(pair[0], &from);
        track_light_at(other, &to);
        const RtVec3 *cn = track_normal[f];
        /* Boosts and weapon pads (other flags than road and flip) are lamps more than metal. */
        float metal = track_face_metal(face);
        /* The drawn points are the game's: the world's, moved by the camera's place (1d2a0). */
        track_rail_face = ref_handle && ref_face[f].rail;
        RtVec3 moved = rv3_sub(rt_tr_verts[((const WORD *)face)[0]], rv3(src[q * 4].x * 4096.0f, -src[q * 4].y * 4096.0f, src[q * 4].z * 4096.0f));
        for (UINT y = 0; y < wide; ++y) for (UINT x = 0; x < wide; ++x) {
            TrackPoint *p = track_grid + y * wide + x;
            float fu = (float)x / (float)cells[q], fv = (float)y / (float)cells[q];
            float w0 = (1 - fu) * (1 - fv), w1 = fu * (1 - fv), w2 = fu * fv, w3 = (1 - fu) * fv;
            p->p = rv3_add(moved, rv3(p->x * 4096.0f, -p->y * 4096.0f, p->z * 4096.0f));
            p->n = track_unit(rv3_add(rv3_add(rv3_mul(cn[0], w0), rv3_mul(cn[1], w1)), rv3_add(rv3_mul(cn[2], w2), rv3_mul(cn[3], w3))));
            p->rain = ref_handle ? ref_face[f].rain[0] * w0 + ref_face[f].rain[1] * w1 + ref_face[f].rain[2] * w2 + ref_face[f].rain[3] * w3 : 0;
            BYTE tone = tags[((y * RT_SUB + cells[q] / 2u) / cells[q]) * RT_GRID + (x * RT_SUB + cells[q] / 2u) / cells[q]];
            track_shade(p, &from, &to, end[0] * w0 + end[1] * w1 + end[2] * w2 + end[3] * w3, metal, tone == 0 ? 1.0f : (tone == 2 ? 0.5f : 0.08f), 1, face[15] & 1 ? 1.0f : 0.45f);
        }
        BOOL shines = (plan->has[q] & TRACK_SHINES) != 0, carved = (plan->has[q] & 128) != 0;
        if (shines) for (UINT i = 0; i < wide * wide; ++i) {
            const RefFace *r = ref_face + f;
            const TrackPoint *p = track_grid + i;
            float fu = (float)(i % wide) / (float)cells[q], fv = (float)(i / wide) / (float)cells[q];
            ref_point(shine + i, p->p, p->n, r, (r->w[0] * (1 - fu) + r->w[1] * fu) * (1 - fv) + (r->w[3] * (1 - fu) + r->w[2] * fu) * fv, p->rain,
                      (r->level[0] * (1 - fu) + r->level[1] * fu) * (1 - fv) + (r->level[3] * (1 - fu) + r->level[2] * fu) * fv, (plan->has[q] & 2) != 0, TRUE);
        }
        if (carved) { /* which way its page runs over it */
            const LitVertex *c = src + q * 4u;
            RtVec3 e1 = rv3_sub(rt_tr_verts[((const WORD *)face)[1]], rt_tr_verts[((const WORD *)face)[0]]), e2 = rv3_sub(rt_tr_verts[((const WORD *)face)[3]], rt_tr_verts[((const WORD *)face)[0]]);
            float u1 = c[1].u - c[0].u, v1 = c[1].v - c[0].v, u2 = c[3].u - c[0].u, v2 = c[3].v - c[0].v, det = u1 * v2 - u2 * v1;
            RtVec3 tu = rv3(0, 0, 0), tv = tu;
            if (rt_fabs(det) > 1e-7f) { float turn = det < 0 ? -1.0f : 1.0f; tu = rv3_norm(rv3_mul(rv3_sub(rv3_mul(e1, v2), rv3_mul(e2, v1)), turn)); tv = rv3_norm(rv3_mul(rv3_sub(rv3_mul(e2, u1), rv3_mul(e1, u2)), turn)); }
            const float (*lean)[2] = track_relief_face(f, &from, &to, end, tu, tv);
            for (UINT i = 0; i < wide * wide; ++i) {
                float fu = (float)(i % wide) / (float)cells[q], fv = (float)(i / wide) / (float)cells[q], w0 = (1 - fu) * (1 - fv), w1 = fu * (1 - fv), w2 = fu * fv, w3 = (1 - fu) * fv;
                if (!shines) rt_zero(shine + i, sizeof(shine[0]));
                float thrown = shines ? (shine[i].c[0] + shine[i].c[1]) * (0.55f / 255.0f) : 0;
                /* A dry road is seen to shine by its grain, and a rail by its own. */
                if (shines) thrown = ref_face[f].rail ? thrown + (shine[i].glint[0] + shine[i].glint[1] + shine[i].glint[2]) * 0.25f : thrown * (1.0f + TRACK_DRY_GRAIN * ref_dry);
                if (lean) track_relief_point(carve + i, track_grid + i, lean[0][0] * w0 + lean[1][0] * w1 + lean[2][0] * w2 + lean[3][0] * w3, lean[0][1] * w0 + lean[1][1] * w1 + lean[2][1] * w2 + lean[3][1] * w3, thrown, tu, tv);
                else rt_zero(carve + i, sizeof(carve[0]));
            }
        }
        if (finer) for (UINT y = 0; y < wide; ++y) for (UINT x = 0; x < wide; ++x) {
            TrackPoint *p = track_grid + y * wide + x;
            RefPoint *s = shine + y * wide + x;
            if (!((x | y) & 1u)) continue;
            /* Where the cut ends its points lie on the coarser one's lines: its edge,
             * shared with a coarser face, has no step in it. */
            RtVec3 d = rv3_sub(p->p, track_eye);
            float mine = 1.0f - light_smoothstep(own[q] * 0.62f, own[q] * 0.97f, light_sqrt(rv3_dot(d, d)));
            if (mine >= 1.0f) continue;
            UINT step = (x & 1u) && (y & 1u) ? wide + 1u : (x & 1u ? 1u : wide);
            track_ease(p, p - step, p + step, mine);
            if (shines) track_shine_ease(s, s - step, s + step, mine);
        }
        /* A face the bake cut already: towards the far track it becomes what that draws,
         * its corners' light over the baked colours, so it does not change in passing. */
        if (n > 1) {
            const TrackPoint *corner[4] = {track_grid, track_grid + cells[q], track_grid + wide * wide - 1u, track_grid + wide * cells[q]};
            float add[4][3];
            for (UINT k = 0; k < 4; ++k) for (UINT i = 0; i < 3; ++i) add[k][i] = corner[k]->base[i] - corner[k]->c[i];
            for (UINT y = 0; y < wide; ++y) for (UINT x = 0; x < wide; ++x) {
                TrackPoint *p = track_grid + y * wide + x;
                RtVec3 d = rv3_sub(p->p, track_eye);
                float far_share = light_smoothstep(0.55f * TRACK_CUT_2, 0.90f * TRACK_CUT_2, light_sqrt(rv3_dot(d, d)));
                if (far_share <= 0) continue;
                float fu = (float)x / (float)cells[q], fv = (float)y / (float)cells[q];
                for (UINT i = 0; i < 3; ++i) {
                    float flat = p->c[i] + (add[0][i] * (1 - fu) + add[1][i] * fu) * (1 - fv) + (add[3][i] * (1 - fu) + add[2][i] * fu) * fv;
                    p->base[i] += (light_clamp(flat, 0, 1) - p->base[i]) * far_share;
                }
                if (shines) {
                    RefPoint corners[4] = {shine[0], shine[cells[q]], shine[wide * wide - 1u], shine[wide * cells[q]]}, flat;
                    track_shine_between(&flat, corners, fu, fv);
                    for (UINT i = 0; i < sizeof(flat) / sizeof(float); ++i) ((float *)(shine + y * wide + x))[i] += (((float *)&flat)[i] - ((float *)(shine + y * wide + x))[i]) * far_share;
                }
            }
        }
        if (carved) for (UINT i = 0; i < wide * wide; ++i) { shine[i].lean[0] = carve[i].lean[0]; shine[i].lean[1] = carve[i].lean[1]; shine[i].cut = carve[i].cut; }
        for (UINT i = 0; i < wide * wide && plan->has[q]; ++i) {
            const TrackPoint *p = track_grid + i;
            LitVertex place;
            place.x = p->x; place.y = p->y; place.z = p->z; place.u = p->u; place.v = p->v;
            track_plan_put(plan, q, i, &place, shine + i, f, (float)(i % wide) / (float)cells[q], (float)(i / wide) / (float)cells[q]);
        }
        BOOL over = (plan->has[q] & 1) != 0;
        if (!mixed[q]) for (UINT i = 0; i < wide * wide; ++i)
            any |= track_emit(out + first[q] + i, gleam ? gleam + first[q] + i : 0, track_grid + i,
                              over ? track_over_tag(rt_tag_for_tier(tags[track_tone_at(i % wide, i / wide, cells[q])])) : rt_tag_for_tier(tags[track_tone_at(i % wide, i / wide, cells[q])]));
        else {
            /* Each baked triangle by itself, its tone the one its corners came to. */
            UINT part = cells[q] / n, span = part + 1u, at = first[q];
            for (UINT cy = 0; cy < n; ++cy) for (UINT cx = 0; cx < n; ++cx) for (UINT half = 0; half < 2; ++half) {
                UINT step = RT_SUB / n, sum = 0, corner[3][2] = {{cx, cy}, {cx + 1, cy + 1}, {half ? cx : cx + 1, half ? cy + 1 : cy}};
                for (UINT k = 0; k < 3; ++k) { BYTE t = tags[corner[k][1] * step * RT_GRID + corner[k][0] * step]; sum += t == 1 ? 0u : (t == 2 ? 1u : 2u); }
                DWORD tag = sum <= 1u ? RT_BAKED_SHADE_TAG : (sum <= 4u ? RT_BAKED_SUN_TAG : RT_BAKED_MID_TAG);
                if (over) tag = track_over_tag(tag);
                for (UINT y = 0; y < span; ++y) for (UINT x = 0; x < span; ++x, ++at)
                    any |= track_emit(out + at, gleam ? gleam + at : 0, track_grid + (cy * part + y) * wide + cx * part + x, tag);
            }
        }
    }
    ShadowList *side_lists = plan->split ? rt_frame_lists + rt_frame_sec_used++ * 32 : 0;
    for (UINT s = 0; s < 32; ++s) { out_lists[s].count = 0; out_lists[s].triangles = 0; if (side_lists) { side_lists[s].count = 0; side_lists[s].triangles = 0; } }
    for (UINT beside = 0; beside < (side_lists ? 2u : 1u); ++beside) for (UINT s = 0; s < sets; ++s) {
        ShadowTriangle *t = rt_frame_tris + own_tris;
        UINT n = 0;
        for (UINT q = 0; q < face_count; ++q) {
            if (bucket[q] != s || (side_lists && plan->side[q] != beside)) continue;
            UINT wide = cells[q] + 1u, baked = 1u << rt_track_level[face_start + q], part = cells[q] / baked;
            if (!mixed[q]) n = track_cell_triangles(t, n, first[q], wide, cells[q], 3, flags[q]);
            else for (UINT i = 0; i < baked * baked * 2u; ++i)
                n = track_cell_triangles(t, n, first[q] + i * (part + 1u) * (part + 1u), part + 1u, part, 1u + (i & 1u), flags[q]);
        }
        if (!n) continue;
        (beside ? side_lists : out_lists)[s].count = n; (beside ? side_lists : out_lists)[s].triangles = t;
        own_tris += n;
    }
    *(LitVertex **)(entry + 0x48) = out;
    *(UINT *)(entry + 0x4c) = verts;
    *(ShadowList **)(entry + 0x50) = out_lists;
    BYTE hull[96];
    copy(hull, entry, 96);
    if (planned) {
        track_plan_lists(plan, face_count, bucket, flags, cells);
        track_plan_queue(plan, entry);
    }
    if (side_lists) { /* those beside the road, and their light */
        TrackLayer own_sides = {out, side_lists, verts};
        queue_beside(*(int *)(game + 0x53f19c));
        track_layer_entry(hull, &own_sides, FALSE);
        for (UINT e = 0; planned && e < plan->overs; ++e) {
            TrackLayer l = {plan->entry[2 + e].v, plan->beside[e], plan->entry[2 + e].verts};
            queue_beside(*(int *)(game + 0x53f19c));
            track_layer_entry(hull, &l, FALSE);
        }
    }
    if (any) ship_metal_entry(entry, gleam, verts, out_lists);
    if (wet) puddle_section(hull, face_start, face_count, own_moved);
    if (flared && distance_active) track_flare_patches(hull, face_start, face_count, bucket, flags, src);
    return TRUE;
}
/* Scenery that stands where it was baked: walls, pipes, girders. Its own vertices are
 * lit, the near ones every frame, the far ones in turn. What an exhaust beside it adds
 * past full is not drawn: the halo is there. */
static void track_metal_scenery(UINT o, int before) {
    (void)before;
    if (!track_metal_begin() || o >= rt_scn_obj_count) return;
    const RtScnObjRef *r = rt_scn_objs + o;
    BOOL flared = FALSE; /* scenery that is not metal is still lit by an exhaust beside it */
    for (UINT i = 0; i < track_flares && !flared; ++i) {
        RtVec3 d = rv3_sub(track_flare[i].at, track_object_at[o]);
        float reach = track_object_size[o] + TRACK_FLARE_REACH;
        flared = rv3_dot(d, d) < reach * reach;
    }
    if (track_profile->rt_scene_metal <= 0 && !flared && !track_object_lit[o]) return;
    if (!track_metal_seen(track_object_at[o], track_object_size[o], TRACK_METAL_FAR)) return;
    RtVec3 d = rv3_sub(track_object_at[o], track_eye);
    float gone_by = light_sqrt(rv3_dot(d, d)) - track_object_size[o];
    DWORD since = ui_present_serial + 1u - track_object_serial[o], period = gone_by < 5000.0f ? 1u : (gone_by < 14000.0f ? 3u : (gone_by < 40000.0f ? 8u : 16u));
    if (track_object_serial[o] && !flared && !track_object_lit[o] && since <= period && (ui_present_serial + o) % period != 0) return;
    track_object_serial[o] = ui_present_serial + 1u;
    UINT s = track_object_section[o];
    TrackPair pair = {(WORD)s, track_next[s]};
    TrackLight light;
    track_light_at(pair, &light);
    for (UINT v = 0; v < r->vert_count; ++v) {
        UINT i = r->orig_offset + v;
        if (rt_scn_emissive[i]) continue;
        DWORD baked = track_scene_baked[i];
        TrackPoint p;
        p.p = rt_scn_world[i]; p.n = rt_scn_norms[i]; p.rain = 0;
        for (UINT q = 0; q < 3; ++q) p.c[q] = (float)((baked >> (16 - q * 8)) & 255) / 255.0f;
        DWORD tag = r->verts[v].reserved;
        track_shade(&p, &light, &light, 0, track_profile->rt_scene_metal, tag == RT_BAKED_MID_TAG ? 1.0f : (tag == RT_BAKED_SUN_TAG ? 0.5f : 0.08f), -1, 0);
        r->verts[v].color = (baked & 0xff000000u) | (track_colour(p.base) & 0xffffffu);
    }
    track_object_lit[o] = (BYTE)flared; /* once more after it has gone by, to be rid of its light */
}
