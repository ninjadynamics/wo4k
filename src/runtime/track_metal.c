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
#define TRACK_CUT_8 3600.0f
#define TRACK_CUT_4 9500.0f
#define TRACK_CUT_2 20000.0f
#define TRACK_DAY_SKY 0.48f
#define TRACK_FLARE_REACH 1500.0f /* how far a ship's exhaust lights the track */
#define TRACK_SECTIONS 1024u
#define TRACK_NO_SECTION 0xffffu
#define TRACK_GRID 9u
typedef struct TrackProbe { float light[SHIP_SH][4]; BOOL ready; } TrackProbe;
typedef struct TrackPair { WORD a, b; } TrackPair; /* the sections a vertex belongs to */
typedef struct TrackFlare { RtVec3 at; float level; } TrackFlare;
typedef struct TrackPoint { RtVec3 p, n; float x, y, z, u, v, c[3], base[3], over[3], sheen[3], damp; } TrackPoint;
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
typedef struct RefFace { WORD a, b; float w[4]; BOOL wet; } RefFace; /* its pictures, and b's share at its corners */
static RefFace *ref_face;
static BOOL ref_frame(void);
static void ref_point(LitVertex *one, LitVertex *two, const LitVertex *place, RtVec3 at, RtVec3 n, const RefFace *f, float w, float damp, BOOL moves);
static BOOL lm_road_uv(UINT face, float fu, float fv, float *u, float *v);
static BOOL lm_road_lit(UINT face);

static BOOL track_metal_owns(const void *vertices) {
    return rt_frame_verts && (const LitVertex *)vertices >= rt_frame_verts && (const LitVertex *)vertices < rt_frame_verts + RT_FRAME_MAX_VERTS;
}
static UINT track_metal_waited;
static void track_metal_forget(void) { track_metal_built = track_metal_ready = FALSE; track_metal_share = 0; track_metal_serial = 0; track_metal_waited = 0; }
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
        (track_profile->rt_track_metal <= 0 && track_profile->rt_scene_metal <= 0) || !ship_shine_eye(&track_eye)) return FALSE;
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
    for (int ship = 0; ship < 15 && track_profile->rt_ship_exhaust > 0; ++ship) {
        float level = ship_exhaust_level(ship) * track_profile->rt_ship_exhaust, at[3], nose[3], wing[3];
        if (level < 0.01f || !refresh_ship_pose(ship, at, nose, wing)) continue;
        for (UINT q = 0; q < 3; ++q) at[q] -= nose[q] * ((470.0f + (float)glow_aft_offset) / 4096.0f);
        RtVec3 p = rv3(at[0], -at[1] + 15.0f, at[2]), d = rv3_sub(p, track_eye);
        float far_off = light_sqrt(rv3_dot(d, d));
        level *= 1.0f - light_smoothstep(9000.0f, 14000.0f, far_off);
        if (level < 0.01f || track_flares >= 6) continue;
        track_flare[track_flares].at = p;
        track_flare[track_flares++].level = level;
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
/* Rough ground is not evenly damp: soft patches, fixed in the world, about 1. */
static float track_cell(int x, int z) { return (float)(rt_hash((DWORD)x * 374761393u + (DWORD)z * 668265263u) & 1023u) * (1.0f / 1023.0f); }
static float track_damp(RtVec3 p) {
    float x = (p.x + p.y * 0.37f) * (1.0f / 620.0f) + 4096.0f, z = (p.z - p.y * 0.29f) * (1.0f / 620.0f) + 4096.0f;
    int cx = (int)x, cz = (int)z;
    float fx = x - (float)cx, fz = z - (float)cz;
    fx = fx * fx * (3.0f - 2.0f * fx); fz = fz * fz * (3.0f - 2.0f * fz);
    float a = track_cell(cx, cz), b = track_cell(cx + 1, cz), c = track_cell(cx, cz + 1), d = track_cell(cx + 1, cz + 1);
    float n = (a + (b - a) * fx) * (1.0f - fz) + (c + (d - c) * fx) * fz;
    return 0.14f + 1.72f * n;
}
/* One point: its light, what is past full, and the untextured sheen, all as shown.
 * `sun` is how much of the sun's light reaches it, `metal` how far it is metal. */
static UINT track_shaded; /* points this frame, for the tests */
static __attribute__((flatten)) void track_shade(TrackPoint *t, const TrackLight *a, const TrackLight *b, float w, float metal, float sun, int rows, float lamps) {
    ++track_shaded;
    RtVec3 rel = rv3_sub(t->p, track_eye);
    float d2 = rv3_dot(rel, rel), near_rel = track_rsqrt(d2 > 1.0f ? d2 : 1.0f), dist = 1.0f / near_rel;
    float m = metal * track_metal_share * (1.0f - light_smoothstep(TRACK_METAL_NEAR, TRACK_METAL_FAR, dist));
    for (UINT q = 0; q < 3; ++q) { t->base[q] = t->c[q]; t->over[q] = t->sheen[q] = 0; }
    BOOL flared = FALSE;
    for (UINT i = 0; i < track_flares && !flared; ++i) {
        RtVec3 d = rv3_sub(track_flare[i].at, t->p);
        flared = rv3_dot(d, d) < TRACK_FLARE_REACH * TRACK_FLARE_REACH;
    }
    t->damp = -1.0f;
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
    float graze = 1.0f - ndv, fresnel = 0.42f + 0.30f * graze * graze * graze, damp = t->damp = rows >= 0 ? track_damp(t->p) : 1.0f;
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
    float dark = rows >= 0 && ref_handle ? 1.0f - (0.20f + 0.40f * graze * graze * graze) * track_profile->rt_track_wet * m : 1.0f; /* wet stone is darker, under what it mirrors */
    for (UINT q = 0; q < 3; ++q) {
        float env = bright * 1.08f * (own[q] / most) * (0.85f + 0.15f * (own[q] / most));
        l[q] = own[q] * (1.0f - (lifted ? 0.54f : 0.50f) * m) * dark + env * look * fresnel * (0.75f + 0.25f * damp) * (0.25f + 0.75f * t->c[q]) * m * (lifted ? 0.52f : 0.7f) * (rows >= 0 ? track_profile->rt_track_wet : 1.0f);
    }
    float shine = track_profile->rt_track_shine * m * (rows >= 0 ? 0.5f + 0.5f * track_profile->rt_track_wet : 1.0f), lamp_hue[3];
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
    for (UINT i = 0; i < track_flares; ++i) {
        /* A ship's exhaust: a pool of blue under it, and its broken mirror image. */
        RtVec3 to = rv3_sub(track_flare[i].at, t->p);
        float f2 = rv3_dot(to, to);
        if (f2 > TRACK_FLARE_REACH * TRACK_FLARE_REACH) continue;
        float edge = 1.0f - f2 / (TRACK_FLARE_REACH * TRACK_FLARE_REACH);
        to = rv3_mul(to, track_rsqrt(f2 > 1.0f ? f2 : 1.0f));
        RtVec3 H = track_unit(rv3_add(to, V));
        float nl = 0.25f + 0.75f * light_clamp((rv3_dot(N, to) + 0.30f) / 1.30f, 0, 1), nh = rv3_dot(N, H);
        if (nh < 0) nh = 0;
        float e1 = 1.0f - nh * nh * (1.0f - 0.08f), near_by = edge * edge / (1.0f + f2 * (1.0f / (330.0f * 330.0f)));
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
    p.p = rt_tr_verts[((const WORD *)face)[k]]; p.n = track_normal[f][k];
    for (UINT q = 0; q < 3; ++q) p.c[q] = (float)((c >> (16 - q * 8)) & 255u) / 255.0f;
    BYTE tone = rt_track_tags[f * RT_GRID_VERTS + sample[k]];
    track_shade(&p, l, l, 0, metal, tone == 0 ? 1.0f : (tone == 2 ? 0.5f : 0.08f), 1, lamps);
    for (UINT q = 0; q < 3; ++q) out[q] = p.base[q] - p.c[q];
}
static float track_face_metal(const BYTE *face) { return track_profile->rt_track_metal * (face[15] & 0x3a ? 0.35f : 1.0f); }
/* A section too far off to be cut: its corners, every few frames. */
static void track_metal_far(UINT section, UINT face_start, UINT face_count, float dist) {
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
static void track_light_point(LitVertex *v, const LitVertex *place, UINT face, float fu, float fv) {
    v->x = place->x; v->y = place->y; v->z = place->z;
    v->reserved = SCENE_LIGHT_TAG;
    v->specular = 0;
    v->color = 0xffffffffu;
    lm_road_uv(face, fu, fv, &v->u, &v->v);
}
/* The same for a section drawn by the bake's own path. Its light lies on its very points;
 * what it mirrors needs no more than its corners, drawn a hair nearer to the eye, which
 * is where the points' own space begins. src: those corners, in their order round a face. */
static void track_far_layers(const BYTE *entry, UINT face_start, UINT face_count, RtVec3 moved, const LitVertex *src, const LitVertex *v, const WORD *voff, const BYTE *bucket, const WORD *flags) {
    if (track_metal_serial != ui_present_serial + 1u || !track_metal_frame || track_profile->rt_track_metal <= 0 || !distance_active) return;
    UINT section = track_face_section[face_start];
    if (section >= track_sections) return;
    RtVec3 gone = rv3_sub(track_centre[section], track_eye);
    float gone_by = light_sqrt(rv3_dot(gone, gone)) - track_size[section];
    BOOL wet = ref_frame(), both = gone_by < 60000.0f;
    UINT wet_faces = 0, lit_verts = 0, lit_tris = 0;
    for (UINT q = 0; q < face_count; ++q) {
        if (bucket && bucket[q] == 255) continue;
        UINT n = voff ? 1u << rt_track_level[face_start + q] : 1u;
        if (wet && ref_face[face_start + q].wet) ++wet_faces;
        if (voff && n > 1 && gone_by < 42000.0f && lm_road_lit(face_start + q)) { lit_verts += (n + 1u) * (n + 1u); lit_tris += n * n * 2u; }
    }
    TrackLayer light, mirror;
    if (track_layer(&light, lit_verts, lit_tris)) {
        UINT at = 0;
        static WORD first[256];
        for (UINT q = 0; q < face_count; ++q) {
            if (bucket[q] == 255) continue;
            UINT f = face_start + q, n = 1u << rt_track_level[f];
            if (n < 2 || !lm_road_lit(f)) continue;
            first[q] = (WORD)at;
            for (UINT i = 0; i < (n + 1u) * (n + 1u); ++i)
                track_light_point(light.v + at + i, v + voff[q] + i, f, (float)(i % (n + 1u)) / (float)n, (float)(i / (n + 1u)) / (float)n);
            at += (n + 1u) * (n + 1u);
        }
        for (UINT s = 0; s < 32; ++s) {
            ShadowTriangle *t = rt_frame_tris + rt_frame_tri_used;
            UINT made = 0;
            for (UINT q = 0; q < face_count; ++q) {
                UINT f = face_start + q, n = 1u << rt_track_level[f];
                if (bucket[q] != s || n < 2 || !lm_road_lit(f)) continue;
                made = track_cell_triangles(t, made, first[q], n + 1u, n, 3, flags[q]);
            }
            light.lists[s].count = made; light.lists[s].triangles = t;
            rt_frame_tri_used += made;
        }
        track_layer_entry(entry, &light, FALSE);
    }
    UINT passes = both ? 2u : 1u;
    if (wet && track_layer(&mirror, wet_faces * 8u, wet_faces * 4u)) {
        ShadowTriangle *t = rt_frame_tris + rt_frame_tri_used;
        UINT made = 0, at = 0;
        for (UINT q = 0; q < face_count; ++q) {
            UINT f = face_start + q;
            if ((bucket && bucket[q] == 255) || !ref_face[f].wet) continue;
            const RefFace *r = ref_face + f;
            RefFace alone = *r;
            if (!both) { float sum = r->w[0] + r->w[2]; alone.a = sum > 1.0f ? r->b : r->a; } /* that far off one will do: always the same */
            for (UINT i = 0; i < 4; ++i) {
                const LitVertex *c = src + q * 4u + i;
                RtVec3 p = rv3_add(moved, rv3(c->x * 4096.0f, -c->y * 4096.0f, c->z * 4096.0f));
                LitVertex place;
                place.x = c->x * 0.9985f; place.y = c->y * 0.9985f; place.z = c->z * 0.9985f;
                ref_point(mirror.v + at + i, mirror.v + at + 4u + i, &place, p, track_normal[f][i], both ? r : &alone, both ? r->w[i] : 0, track_damp(p), FALSE);
            }
            for (UINT k = 0; k < passes; ++k) {
                t[made++] = (ShadowTriangle){(WORD)(at + 2), (WORD)(at + 1), (WORD)at, 0x700};
                t[made++] = (ShadowTriangle){(WORD)(at + 3), (WORD)(at + 2), (WORD)at, 0x700};
                at += 4u;
            }
            if (!both) at += 4u;
        }
        mirror.lists[0].count = made; mirror.lists[0].triangles = t;
        rt_frame_tri_used += made;
        track_layer_entry(entry, &mirror, TRUE);
    }
}
/* Draw a section as metal instead. FALSE: it is left to its baked colours. */
static BOOL track_metal_section(BYTE *entry, UINT face_start, UINT face_count) {
    track_far_face = 0;
    if (!track_metal_begin() || track_profile->rt_track_metal <= 0 || !face_count || face_count > 64 ||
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
    /* How fine: by distance, never coarser than the bake. */
    UINT verts = 0, tris = 0;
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
        if (dist < TRACK_CUT_8) { want = 8; limit = TRACK_CUT_8; }
        else if (dist < TRACK_CUT_4) { want = 4; limit = TRACK_CUT_4; }
        else if (dist < TRACK_CUT_2) { want = 2; limit = TRACK_CUT_2; }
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
    if (!verts || verts > 4000 || tris > 1600 || rt_frame_vert_used + verts * 2u > RT_FRAME_MAX_VERTS || rt_frame_tri_used + tris > RT_FRAME_MAX_TRIS) return FALSE;
    BOOL wet = distance_active && ref_frame();
    static WORD mirror_first[64], light_first[64];
    UINT wet_verts = 0, wet_tris = 0, lit_verts = 0, lit_tris = 0;
    for (UINT q = 0; q < face_count; ++q) {
        if (bucket[q] == 255) continue;
        UINT points = (cells[q] + 1u) * (cells[q] + 1u);
        if (wet && ref_face[face_start + q].wet) { mirror_first[q] = (WORD)wet_verts; wet_verts += points * 2u; wet_tris += cells[q] * cells[q] * 4u; }
        if (distance_active && lm_road_lit(face_start + q)) { light_first[q] = (WORD)lit_verts; lit_verts += points; lit_tris += cells[q] * cells[q] * 2u; }
    }
    UINT own_verts = rt_frame_vert_used;
    rt_frame_vert_used += verts * 2u; /* its own two, then what lies over them */
    TrackLayer light, mirror;
    BOOL room = rt_frame_tri_used + tris + lit_tris + wet_tris <= RT_FRAME_MAX_TRIS;
    BOOL lighted = room && track_layer(&light, lit_verts, lit_tris), mirrored = room && track_layer(&mirror, wet_verts, wet_tris);
    rt_frame_vert_used = own_verts;
    LitVertex *out = rt_frame_verts + rt_frame_vert_used, *gleam = distance_active ? out + verts : 0;
    ShadowList *out_lists = rt_frame_lists + rt_frame_sec_used++ * 32;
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
        RtVec3 moved = rv3_sub(rt_tr_verts[((const WORD *)face)[0]], rv3(src[q * 4].x * 4096.0f, -src[q * 4].y * 4096.0f, src[q * 4].z * 4096.0f));
        for (UINT y = 0; y < wide; ++y) for (UINT x = 0; x < wide; ++x) {
            TrackPoint *p = track_grid + y * wide + x;
            float fu = (float)x / (float)cells[q], fv = (float)y / (float)cells[q];
            float w0 = (1 - fu) * (1 - fv), w1 = fu * (1 - fv), w2 = fu * fv, w3 = (1 - fu) * fv;
            p->p = rv3_add(moved, rv3(p->x * 4096.0f, -p->y * 4096.0f, p->z * 4096.0f));
            p->n = track_unit(rv3_add(rv3_add(rv3_mul(cn[0], w0), rv3_mul(cn[1], w1)), rv3_add(rv3_mul(cn[2], w2), rv3_mul(cn[3], w3))));
            BYTE tone = tags[((y * RT_SUB + cells[q] / 2u) / cells[q]) * RT_GRID + (x * RT_SUB + cells[q] / 2u) / cells[q]];
            track_shade(p, &from, &to, end[0] * w0 + end[1] * w1 + end[2] * w2 + end[3] * w3, metal, tone == 0 ? 1.0f : (tone == 2 ? 0.5f : 0.08f), 1, face[15] & 1 ? 1.0f : 0.45f);
        }
        if (finer) for (UINT y = 0; y < wide; ++y) for (UINT x = 0; x < wide; ++x) {
            TrackPoint *p = track_grid + y * wide + x;
            if (!((x | y) & 1u)) continue;
            /* Where the cut ends its points lie on the coarser one's lines: its edge,
             * shared with a coarser face, has no step in it. */
            RtVec3 d = rv3_sub(p->p, track_eye);
            float mine = 1.0f - light_smoothstep(own[q] * 0.62f, own[q] * 0.97f, light_sqrt(rv3_dot(d, d)));
            if (mine >= 1.0f) continue;
            if ((x & 1u) && (y & 1u)) track_ease(p, p - wide - 1, p + wide + 1, mine);
            else if (x & 1u) track_ease(p, p - 1, p + 1, mine);
            else track_ease(p, p - wide, p + wide, mine);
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
            }
        }
        for (UINT i = 0; i < wide * wide && (lighted || mirrored); ++i) {
            const TrackPoint *p = track_grid + i;
            float fu = (float)(i % wide) / (float)cells[q], fv = (float)(i / wide) / (float)cells[q];
            LitVertex place;
            place.x = p->x; place.y = p->y; place.z = p->z;
            if (lighted && lm_road_lit(f)) track_light_point(light.v + light_first[q] + i, &place, f, fu, fv);
            if (mirrored && ref_face[f].wet) {
                const RefFace *r = ref_face + f;
                float w = (r->w[0] * (1 - fu) + r->w[1] * fu) * (1 - fv) + (r->w[3] * (1 - fu) + r->w[2] * fu) * fv;
                ref_point(mirror.v + mirror_first[q] + i, mirror.v + mirror_first[q] + wide * wide + i, &place, p->p, p->n, r, w, p->damp < 0 ? track_damp(p->p) : p->damp, TRUE);
            }
        }
        if (!mixed[q]) for (UINT i = 0; i < wide * wide; ++i)
            any |= track_emit(out + first[q] + i, gleam ? gleam + first[q] + i : 0, track_grid + i,
                              rt_tag_for_tier(tags[track_tone_at(i % wide, i / wide, cells[q])]));
        else {
            /* Each baked triangle by itself, its tone the one its corners came to. */
            UINT part = cells[q] / n, span = part + 1u, at = first[q];
            for (UINT cy = 0; cy < n; ++cy) for (UINT cx = 0; cx < n; ++cx) for (UINT half = 0; half < 2; ++half) {
                UINT step = RT_SUB / n, sum = 0, corner[3][2] = {{cx, cy}, {cx + 1, cy + 1}, {half ? cx : cx + 1, half ? cy + 1 : cy}};
                for (UINT k = 0; k < 3; ++k) { BYTE t = tags[corner[k][1] * step * RT_GRID + corner[k][0] * step]; sum += t == 1 ? 0u : (t == 2 ? 1u : 2u); }
                DWORD tag = sum <= 1u ? RT_BAKED_SHADE_TAG : (sum <= 4u ? RT_BAKED_SUN_TAG : RT_BAKED_MID_TAG);
                for (UINT y = 0; y < span; ++y) for (UINT x = 0; x < span; ++x, ++at)
                    any |= track_emit(out + at, gleam ? gleam + at : 0, track_grid + (cy * part + y) * wide + cx * part + x, tag);
            }
        }
    }
    for (UINT s = 0; s < 32; ++s) { out_lists[s].count = 0; out_lists[s].triangles = 0; }
    for (UINT s = 0; s < sets; ++s) {
        ShadowTriangle *t = rt_frame_tris + rt_frame_tri_used;
        UINT n = 0;
        for (UINT q = 0; q < face_count; ++q) {
            if (bucket[q] != s) continue;
            UINT wide = cells[q] + 1u, baked = 1u << rt_track_level[face_start + q], part = cells[q] / baked;
            if (!mixed[q]) n = track_cell_triangles(t, n, first[q], wide, cells[q], 3, flags[q]);
            else for (UINT i = 0; i < baked * baked * 2u; ++i)
                n = track_cell_triangles(t, n, first[q] + i * (part + 1u) * (part + 1u), part + 1u, part, 1u + (i & 1u), flags[q]);
        }
        if (!n) continue;
        out_lists[s].count = n; out_lists[s].triangles = t;
        rt_frame_tri_used += n;
    }
    for (UINT s = 0; s < 32 && lighted; ++s) {
        ShadowTriangle *t = rt_frame_tris + rt_frame_tri_used;
        UINT n = 0;
        for (UINT q = 0; q < face_count; ++q) if (bucket[q] == s && lm_road_lit(face_start + q))
            n = track_cell_triangles(t, n, light_first[q], cells[q] + 1u, cells[q], 3, flags[q]);
        light.lists[s].count = n; light.lists[s].triangles = t;
        rt_frame_tri_used += n;
    }
    if (mirrored) {
        ShadowTriangle *t = rt_frame_tris + rt_frame_tri_used;
        UINT n = 0;
        for (UINT q = 0; q < face_count; ++q) if (bucket[q] != 255 && ref_face[face_start + q].wet) for (UINT k = 0; k < 2; ++k)
            n = track_cell_triangles(t, n, mirror_first[q] + k * (cells[q] + 1u) * (cells[q] + 1u), cells[q] + 1u, cells[q], 3, 0x700);
        mirror.lists[0].count = n; mirror.lists[0].triangles = t;
        rt_frame_tri_used += n;
    }
    rt_frame_vert_used = own_verts + verts * 2u + (lighted ? lit_verts : 0) + (mirrored ? wet_verts : 0);
    *(LitVertex **)(entry + 0x48) = out;
    *(UINT *)(entry + 0x4c) = verts;
    *(ShadowList **)(entry + 0x50) = out_lists;
    if (lighted) track_layer_entry(entry, &light, FALSE);
    if (any) ship_metal_entry(entry, gleam, verts, out_lists);
    if (mirrored) track_layer_entry(entry, &mirror, TRUE);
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
        p.p = rt_scn_world[i]; p.n = rt_scn_norms[i];
        for (UINT q = 0; q < 3; ++q) p.c[q] = (float)((baked >> (16 - q * 8)) & 255) / 255.0f;
        DWORD tag = r->verts[v].reserved;
        track_shade(&p, &light, &light, 0, track_profile->rt_scene_metal, tag == RT_BAKED_MID_TAG ? 1.0f : (tag == RT_BAKED_SUN_TAG ? 0.5f : 0.08f), -1, 0);
        r->verts[v].color = (baked & 0xff000000u) | (track_colour(p.base) & 0xffffffu);
    }
    track_object_lit[o] = (BYTE)flared; /* once more after it has gone by, to be rid of its light */
}
