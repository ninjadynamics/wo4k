/* What the road throws back. Along the track, at every other joint of its sections, hangs
 * a picture of everything round it there, traced when the level loads: its scenery as it
 * is lit, its lamps and boards, its sky. A face lies between two of them and shows both,
 * the one giving way to the other along it, each from where the mirrored ray leaves it. So
 * the picture slides as the eye moves, the way a real one does.
 *
 * How much of it shows is not the points' to say, which lie close together near by and far
 * apart far off: what they say would come into being on the way. It is in textures, as fine
 * at any distance as the screen: clouds over the world (track_materials.c), which hold the
 * weather, and the gloss of what each tile is made of. The points only say how it is looked
 * at, and how far it lies in the weather, which changes slowly along a track. */
#define REF_ACROSS 16u       /* pictures beside one another on their page */
#define REF_MOST 256u
#define REF_RIM 1.16f        /* the horizon lies at 1 in it: a little of what is below it too */
#define REF_REACH 90000.0f
#define REF_NEAR_CELLS 16u
#define REF_HEADROOM 0.70f   /* of full: what is mirrored along the ground is put back to it */
#define REF_BRIGHT 16.0f     /* as light, the brightest there is: a lamp, before it is drawn out */
#define REF_RANGE 4.0f       /* and the brightest a picture holds: a faint mirror shows a lamp yet */
#define REF_RANGE_SHOWN 1.8779f /* REF_RANGE ^ (1 / 2.2) */
#define REF_LAMP_LIGHT 8.0f /* what lights the level is as bright as it is, not as its picture can be shown: a lamp, */
#define REF_PANE_LIGHT 2.2f  /* a lit window, */
#define REF_BOARD_LIGHT 2.0f /* a board, neon */
#define REF_VEIL 0.42f       /* the rest is held back, or it lies on the road as a veil */
#define REF_RAYS 4u          /* to a texel: lamps are small */
#define REF_SKY_WIDE 256u
#define REF_SKY_TALL 64u
static RtVec3 ref_at[REF_MOST];
static UINT ref_count, ref_high, ref_size = 128, ref_wide = 2048; /* a picture, and their page */
static float (*ref_near)[REF_NEAR_CELLS * REF_NEAR_CELLS]; /* 1 / how far, eased */
static BYTE *ref_raw, *ref_pixels;
static UiHdPage ref_page, ref_spare, ref_water, ref_rough; /* (the last two: as standing water shows them, and rough metal) */
static DWORD ref_spare_serial;
static void *ref_device;
static BYTE *ref_sheet[32];   /* the pages, while the pictures are made */
static float (*ref_sky)[3];   /* round it and up it, as shown */
static int *ref_lit;          /* each triangle's face in scene_lightmap.c, or -1 */
static const SceneTrackProfile *ref_profile;
/* A patch's own light (light_bake.c): how, with 1 for a lamp, and how bright its texels are from. */
static BYTE (*ref_own)[2];
typedef struct RefTile { BYTE slot; float uv[4][2]; } RefTile;
static RefTile *ref_tile;     /* a track face's picture */
static BYTE ref_holes[SCENE_TRACK_MAX_FACES]; /* 0 not looked at, 1 whole, 2 cut out */
static BOOL ref_skyless;      /* made before a sky had been drawn: made again once it has */
static float ref_radial, ref_round, ref_exposure, ref_black, ref_dry; /* (the last: how far the track is a dry one, which shines along the view) */
#ifndef REF_FINE_WET
#define REF_FINE_WET 45000.0f
#define REF_FINE_DRY 26000.0f
#endif
static float ref_fine_from; /* farther off where water shows them more */
static WORD ref_follows[REF_MOST];
static UINT ref_rough_tall = 512;
static float ref_drawn[REF_MOST]; /* how far a picture is drawn out: less, the wetter it is there */

static UINT ref_scene_verts;
static void ref_release(void) {
    ui_hd_release(&ref_page); ui_hd_release(&ref_spare);
    ui_hd_release(&cloud_page); ui_hd_release(&cloud_spare); ui_hd_release(&ref_water); ui_hd_release(&ref_rough);
}
static void puddle_forget(void);
static BOOL puddle_rains(void);
static BOOL puddle_water(void); /* (rain's pools, or frozen sheets) */
static void ref_forget(void) { ref_handle = cloud_handle = water_handle = rough_handle = 0; ref_count = ref_scene_verts = 0; puddle_forget(); }
static BOOL ref_pools(void) {
    if (!ref_face) ref_face = (RefFace *)rt_valloc(SCENE_TRACK_MAX_FACES * sizeof(RefFace));
    if (!ref_near) ref_near = (float (*)[REF_NEAR_CELLS * REF_NEAR_CELLS])rt_valloc(REF_MOST * REF_NEAR_CELLS * REF_NEAR_CELLS * sizeof(float));
    if (!ref_sky) ref_sky = (float (*)[3])rt_valloc(REF_SKY_WIDE * REF_SKY_TALL * 3u * sizeof(float));
    return ref_face && ref_near && ref_sky;
}
static __inline__ void ref_place(RtVec3 d, float *a, float *b) { /* -1..1 each way, over the rim */
    float up = d.y < -0.14f ? -0.14f : d.y, k = 1.0f / ((1.0f + up) * REF_RIM);
    *a = d.x * k; *b = d.z * k;
}
static RtVec3 ref_direction(float a, float b) {
    a *= REF_RIM; b *= REF_RIM;
    float r2 = a * a + b * b;
    if (r2 > REF_RIM * REF_RIM) { float k = REF_RIM / light_sqrt(r2); a *= k; b *= k; r2 = REF_RIM * REF_RIM; }
    float k = 1.0f / (1.0f + r2);
    return rv3(2.0f * a * k, (1.0f - r2) * k, 2.0f * b * k);
}
/* --- Where the pictures hang, and which a face is between --- */
static BOOL ref_hang(void) {
    const BYTE *track = *(const BYTE *const *)(game + 0x65f794);
    const BYTE *sections = *(const BYTE *const *)(track + 0x14);
    UINT count = *(const UINT *)(track + 8), faces = rt_ctx.face_count, vertices = *(const UINT *)track;
    ref_count = 0;
    if (!sections || !count || count > TRACK_SECTIONS || vertices > 16384) return FALSE;
    static WORD next[TRACK_SECTIONS], group[TRACK_SECTIONS], before[TRACK_SECTIONS];
    static BYTE part[TRACK_SECTIONS], parts[REF_MOST];
    static RtVec3 centre[TRACK_SECTIONS];
    for (UINT s = 0; s < count; ++s) { before[s] = TRACK_NO_SECTION; group[s] = 0xffff; }
    for (UINT s = 0; s < count; ++s) {
        const BYTE *x = sections + s * 156, *n = *(const BYTE *const *)(x + 8);
        const LONG *c = (const LONG *)(x + 12);
        centre[s] = rv3((float)c[0], -(float)c[1], (float)c[2]);
        next[s] = (WORD)(n >= sections && n < sections + count * 156 ? (UINT)(n - sections) / 156u : s);
    }
    for (UINT s = 0; s < count; ++s) if (next[s] != s && before[next[s]] == TRACK_NO_SECTION) before[next[s]] = (WORD)s;
    for (UINT from = 0; from < count; ++from) {
        if (group[from] != 0xffff) continue;
        UINT s = from, g = REF_MOST, first = ref_count;
        while (group[s] == 0xffff) {
            if (g == REF_MOST || parts[g] >= 2) {
                if (ref_count >= REF_MOST) return FALSE;
                UINT made = ref_count++;
                if (g != REF_MOST) ref_follows[g] = (WORD)made;
                g = made; parts[g] = 0; ref_follows[g] = (WORD)g;
                RtVec3 at = before[s] != TRACK_NO_SECTION ? rv3_mul(rv3_add(centre[s], centre[before[s]]), 0.5f) : centre[s];
                ref_at[g] = rv3_add(at, rv3(0, 300.0f, 0));
            }
            group[s] = (WORD)g; part[s] = parts[g]++;
            s = next[s];
        }
        ref_follows[g] = group[s] != 0xffff && (group[s] >= first || part[s] == 0) ? group[s] : (WORD)g;
    }
    static WORD owner[16384][2];
    for (UINT v = 0; v < vertices; ++v) owner[v][0] = owner[v][1] = TRACK_NO_SECTION;
    for (UINT s = 0; s < count; ++s) {
        UINT first = *(const WORD *)(sections + s * 156 + 0x8e), n = *(const WORD *)(sections + s * 156 + 0x90);
        for (UINT f = first; f < first + n && f < faces; ++f) for (UINT k = 0; k < 4; ++k) {
            UINT v = ((const WORD *)(rt_ctx.faces + f * 20))[k];
            if (v >= vertices) continue;
            if (owner[v][0] == TRACK_NO_SECTION) owner[v][0] = (WORD)s;
            else if (owner[v][0] != s && owner[v][1] == TRACK_NO_SECTION) owner[v][1] = (WORD)s;
        }
    }
    for (UINT f = 0; f < faces; ++f) ref_face[f].shiny = 0;
    /* Out in the weather, or how far inside: dry well within a tunnel, not at its mouth. */
    static float open[TRACK_SECTIONS], rain[TRACK_SECTIONS], keep[TRACK_SECTIONS], walls[TRACK_SECTIONS];
    for (UINT s = 0; s < count; ++s) {
        UINT seen = 0;
        RtVec3 at = rv3_add(centre[s], rv3(0, 500.0f, 0));
        for (UINT k = 0; k < 24; ++k) {
            float y = 0.25f + 0.72f * rt_halton(k, 2), sn, cs, r = light_sqrt(1.0f - y * y);
            rt_sincos(6.2831853f * rt_halton(k, 3), &sn, &cs);
            if (!rt_bvh_occluded(at, rv3(r * cs, y, r * sn), 60.0f, 40000.0f)) ++seen;
        }
        open[s] = light_smoothstep(0.06f, 0.42f, (float)seen / 24.0f);
        /* Where it rains the game knows itself what is covered (RVA 0x231a0): no drop of its falls there. */
        if (ref_profile->rt_track_rain > 0 && sections[s * 156 + 0x9b]) open[s] = 0;
        rain[s] = open[s];
        /* Ice is not carried up the walls: a tunnel is as dry inside however short it is. */
        walls[s] = light_smoothstep(0.18f, 0.72f, open[s]); walls[s] += (1.0f - walls[s]) * ref_profile->rt_track_under;
    }
    for (UINT pass = 0; pass < 8; ++pass) { /* it is carried in, and runs in, from section to section */
        for (UINT s = 0; s < count; ++s) keep[s] = rain[s];
        for (UINT s = 0; s < count; ++s) {
            UINT b = before[s] != TRACK_NO_SECTION ? before[s] : s;
            float from = keep[next[s]] > keep[b] ? keep[next[s]] : keep[b];
            if (from * 0.80f > rain[s]) rain[s] = from * 0.80f;
        }
    }
    for (UINT s = 0; s < count; ++s) { float x = light_smoothstep(0.18f, 0.72f, rain[s]); rain[s] = x + (1.0f - x) * ref_profile->rt_track_under; }
    for (UINT s = 0; s < count; ++s) {
        UINT first = *(const WORD *)(sections + s * 156 + 0x8e), n = *(const WORD *)(sections + s * 156 + 0x90), g = group[s];
        for (UINT f = first; f < first + n && f < faces; ++f) {
            const BYTE *face = rt_ctx.faces + f * 20;
            RefFace *r = ref_face + f;
            r->a = (WORD)g; r->b = ref_follows[g];
            r->shiny = 1;
            r->rail = FALSE; /* (ref_collect_own) */
            float ax = rt_fabs((float)*(const SHORT *)(face + 8)), ay = rt_fabs((float)*(const SHORT *)(face + 10)), az = rt_fabs((float)*(const SHORT *)(face + 12));
            r->axis = (BYTE)(ay > 1900.0f ? 1 : (ax > az ? 0 : 2));
            for (UINT k = 0; k < 4; ++k) {
                UINT v = ((const WORD *)face)[k], other = v < vertices ? (owner[v][0] == s ? owner[v][1] : owner[v][0]) : TRACK_NO_SECTION;
                float at = (float)part[s] + (other == TRACK_NO_SECTION ? 0.5f : (other == next[s] ? 1.0f : 0.0f));
                r->w[k] = light_clamp(at - (float)(parts[g] - 1u), 0, 1); /* in its last section */
                const float *of = ref_profile->rt_track_ice > 0 && !(face[15] & 1) ? walls : rain;
                r->rain[k] = other == TRACK_NO_SECTION ? of[s] : 0.5f * (of[s] + of[other]);
            }
            r->second = r->w[0] + r->w[1] + r->w[2] + r->w[3] >= 2.0f;
        }
    }
    for (UINT g = 0; g < ref_count; ++g) ref_drawn[g] = 0;
    for (UINT s = 0; s < count; ++s) ref_drawn[group[s]] += (1.0f - 0.72f * rain[s] * light_smoothstep(0, 1, ref_profile->rt_track_wet)) / (float)parts[group[s]];
    return ref_count > 1;
}
/* --- The sky, as it is drawn: the faces of its own model --- */
static void ref_sky_row(UINT y, void *arg) {
    (void)arg;
    float e = -0.14f + 1.71f * ((float)y + 0.5f) / (float)REF_SKY_TALL, se, ce;
    rt_sincos(e, &se, &ce);
    for (UINT x = 0; x < REF_SKY_WIDE; ++x) {
        float sn, cs, *out = ref_sky[y * REF_SKY_WIDE + x];
        rt_sincos(6.2831853f * ((float)x + 0.5f) / (float)REF_SKY_WIDE, &sn, &cs);
        RtVec3 d = rv3(ce * cs, se, ce * sn);
        BOOL found = FALSE;
        float best = 1e30f;
        for (UINT s = 0; backdrop_lists && s < 32 && s <= *(const WORD *)(game + 0xc8620); ++s) {
            const ShadowList *l = backdrop_lists + s;
            for (UINT t = 0; l->triangles && t < l->count && t < 4096; ++t) {
                const ShadowTriangle *q = l->triangles + t;
                if (q->a >= backdrop_count || q->b >= backdrop_count || q->c >= backdrop_count) continue;
                const LitVertex *v[3] = {backdrop_vertices + q->a, backdrop_vertices + q->b, backdrop_vertices + q->c};
                RtVec3 p0 = rv3(v[0]->x, -v[0]->y, v[0]->z), e1 = rv3_sub(rv3(v[1]->x, -v[1]->y, v[1]->z), p0), e2 = rv3_sub(rv3(v[2]->x, -v[2]->y, v[2]->z), p0);
                RtVec3 h = rv3_cross(d, e2);
                float det = rv3_dot(e1, h);
                if (det > -1e-12f && det < 1e-12f) continue;
                float inv = 1.0f / det, u = -rv3_dot(p0, h) * inv;
                if (u < -0.001f || u > 1.001f) continue;
                RtVec3 k = rv3_cross(rv3_mul(p0, -1.0f), e1);
                float w = rv3_dot(d, k) * inv, at = rv3_dot(e2, k) * inv;
                if (w < -0.001f || u + w > 1.001f || at <= 0 || at >= best) continue;
                best = at; found = TRUE;
                float a = 1.0f - u - w, tu = v[0]->u * a + v[1]->u * u + v[2]->u * w, tv = v[0]->v * a + v[1]->v * u + v[2]->v * w;
                const BYTE *page = s < 32 ? ref_sheet[s] : 0;
                UINT px = (UINT)(light_clamp(tu, 0, 0.9999f) * 256.0f), py = (UINT)(light_clamp(tv, 0, 0.9999f) * 256.0f);
                for (UINT c = 0; c < 3; ++c) {
                    float shade = (float)((v[0]->color >> (16 - c * 8)) & 255) * a + (float)((v[1]->color >> (16 - c * 8)) & 255) * u + (float)((v[2]->color >> (16 - c * 8)) & 255) * w;
                    out[c] = (page ? (float)page[(py * 256 + px) * 4 + 2 - c] / 255.0f : 0.0f) * light_clamp(shade / 255.0f, 0, 1) * ref_profile->sky_exposure;
                }
            }
        }
        if (!found) { /* above its ring, or without it: what the ships find there */
            float u = light_smoothstep(-0.05f, 0.55f, d.y);
            if (ref_profile->rt_mode == SCENE_RT_NIGHT_LOCAL) { out[0] = 0.05f; out[1] = 0.06f; out[2] = 0.10f; }
            else if (backdrop_count || ref_profile->rt_mode == SCENE_RT_DAY_PRESERVE) out[0] = out[1] = out[2] = 0.04f;
            else { out[0] = 0.75f - 0.30f * u; out[1] = 0.79f - 0.18f * u; out[2] = 0.84f; }
        }
        for (UINT c = 0; c < 3; ++c) out[c] *= 0.62f; /* evenly bright, it would be a veil over what else is mirrored */
        if (ref_profile->rt_mode != SCENE_RT_DAY_PRESERVE) { /* the sun itself, or the moon */
            float near_sun = rv3_dot(d, rt_ctx.sun_dir), night = ref_profile->rt_mode == SCENE_RT_NIGHT_LOCAL ? 1.0f : 0.0f;
            float disc = light_smoothstep(0.9962f, 0.9994f, near_sun), glow = light_smoothstep(0.86f, 1.0f, near_sun);
            static const float day[3] = {1.0f, 0.86f, 0.62f}, moon[3] = {0.70f, 0.80f, 1.0f};
            static const float white[3] = {1.0f, 0.97f, 0.91f};
            float spark = lb_sun_spark(); /* a track's sun that is to be seen in its ice and metal */
            for (UINT c = 0; c < 3; ++c) out[c] += (disc * (night > 0 ? 0.9f : 1.3f + 2.7f * spark) + glow * glow * (night > 0 ? 0.10f : 0.34f + 0.36f * spark)) * (night > 0 ? moon[c] : (spark > 0 ? white[c] : day[c]));
        }
    }
}
static void ref_sky_at(RtVec3 d, float *rgb) {
    float turn = 0, up = d.y, ax = rt_fabs(d.x), az = rt_fabs(d.z);
    /* atan2 to a fraction of a degree, round from +x to +z */
    float q = ax + az < 1e-6f ? 0 : (ax > az ? az / ax : ax / az), a = q * (0.78539816f + 0.273f * (1.0f - q));
    if (az > ax) a = 1.5707963f - a;
    if (d.x < 0) a = 3.1415927f - a;
    if (d.z < 0) a = 6.2831853f - a;
    turn = a * (1.0f / 6.2831853f) * (float)REF_SKY_WIDE - 0.5f;
    if (turn < 0) turn += (float)REF_SKY_WIDE;
    /* asin, likewise */
    float y = rt_fabs(up) > 1 ? 1 : rt_fabs(up), e = 1.5707963f - light_sqrt(1.0f - y) * (1.5707288f + y * (-0.2121144f + y * (0.0742610f - 0.0187293f * y)));
    if (up < 0) e = -e;
    float v = light_clamp((e + 0.14f) * (1.0f / 1.71f) * (float)REF_SKY_TALL - 0.5f, 0, (float)(REF_SKY_TALL - 1u) - 0.01f);
    UINT x = (UINT)turn, yy = (UINT)v;
    float fx = turn - (float)x, fy = v - (float)yy;
    if (x >= REF_SKY_WIDE) x -= REF_SKY_WIDE;
    UINT x1 = x + 1u >= REF_SKY_WIDE ? 0 : x + 1u;
    const float *c00 = ref_sky[yy * REF_SKY_WIDE + x], *c10 = ref_sky[yy * REF_SKY_WIDE + x1], *c01 = ref_sky[(yy + 1u) * REF_SKY_WIDE + x], *c11 = ref_sky[(yy + 1u) * REF_SKY_WIDE + x1];
    for (UINT c = 0; c < 3; ++c) rgb[c] = (c00[c] * (1 - fx) + c10[c] * fx) * (1 - fy) + (c01[c] * (1 - fx) + c11[c] * fx) * fy;
}
/* --- What a ray finds, as light --- */
/* What gives light: of the colour it is shown, and as bright as it is. */
static void ref_own_light(const float *shown, float light, float *rgb) {
    float top = 0.004f;
    for (UINT q = 0; q < 3; ++q) if (shown[q] > top) top = shown[q];
    for (UINT q = 0; q < 3; ++q) rgb[q] = track_decoded(shown[q] / top) * light;
}
static BOOL ref_lights(int patch, const BYTE *bgra, float *light) {
    if (patch < 0 || !ref_own || !ref_own[patch][0]) return FALSE;
    BYTE how = ref_own[patch][0], top = bgra[0] > bgra[1] ? bgra[0] : bgra[1];
    if (bgra[2] > top) top = bgra[2];
    if (how != 2 && (!bgra[3] || top < ref_own[patch][1])) return FALSE;
    *light = how == 1 ? REF_LAMP_LIGHT : (how == 2 ? REF_BOARD_LIGHT : REF_PANE_LIGHT);
    return TRUE;
}
/* The road and its walls: their picture, as it is lit there. */
static void ref_look_track(UINT face, int tri, RtVec3 at, float *rgb) {
    const RtTri *tr = rt_tris + tri;
    const WORD *v = (const WORD *)(rt_ctx.faces + face * 20);
    RtVec3 w = rv3_sub(at, tr->v0);
    float d11 = rv3_dot(tr->e1, tr->e1), d12 = rv3_dot(tr->e1, tr->e2), d22 = rv3_dot(tr->e2, tr->e2), w1 = rv3_dot(w, tr->e1), w2 = rv3_dot(w, tr->e2);
    float det = d11 * d22 - d12 * d12, inv = det > 1e-3f ? 1.0f / det : 0;
    float b1 = light_clamp((d22 * w1 - d12 * w2) * inv, 0, 1), b2 = light_clamp((d11 * w2 - d12 * w1) * inv, 0, 1);
    RtVec3 off = rv3_sub(tr->e1, rv3_sub(rt_tr_verts[v[1]], rt_tr_verts[v[0]]));
    BOOL first = rv3_dot(off, off) < 1.0f; /* of its two halves */
    float s = light_clamp(first ? b1 + b2 : b1, 0, 1), k = light_clamp(first ? b2 : b1 + b2, 0, 1), lit[3], picture[3] = {0.34f, 0.34f, 0.34f}, light;
    int patch = lm_road && lm_lit ? lm_road[face] : -1;
    if (patch >= 0) lb_road_sample(lm_faces + patch, s, k, lit);
    else {
        DWORD c = rt_track_colors[face * RT_GRID_VERTS + 12];
        for (UINT q = 0; q < 3; ++q) lit[q] = (float)((c >> (16 - q * 8)) & 255) / 255.0f;
    }
    const RefTile *x = ref_tile ? ref_tile + face : 0;
    const BYTE *c = 0;
    if (x && x->slot < SHIP_SLOTS && lb_page[x->slot]) {
        float a[2];
        for (UINT q = 0; q < 2; ++q) a[q] = (x->uv[0][q] * (1 - s) + x->uv[1][q] * s) * (1 - k) + (x->uv[3][q] * (1 - s) + x->uv[2][q] * s) * k;
        lb_texel(x->slot, a[0], a[1], &c);
    }
    if (c) for (UINT q = 0; q < 3; ++q) picture[q] = (float)c[2 - q] / 255.0f;
    for (UINT q = 0; q < 3; ++q) lit[q] *= picture[q];
    if (c && ref_lights(patch, c, &light)) { ref_own_light(lit, light, rgb); return; }
    for (UINT q = 0; q < 3; ++q) rgb[q] = track_decoded(lit[q] < 1.0f ? lit[q] : 1.0f) * REF_VEIL;
}
static void ref_look(RtVec3 o, RtVec3 d, float *rgb, float *near_by) {
    float t; int tri;
    if (!rt_bvh_closest(o, d, 40.0f, REF_REACH, &t, &tri)) {
        ref_sky_at(d, rgb);
        for (UINT q = 0; q < 3; ++q) { float over = rgb[q] > 1.0f ? rgb[q] : 1.0f; rgb[q] = track_decoded(rgb[q]) * over * over * REF_VEIL; }
        *near_by = 0;
        return;
    }
    *near_by = 1.0f / (t > 200.0f ? t : 200.0f);
    const RtTriSource *s = rt_tri_source + tri;
    RtVec3 at = rv3_add(o, rv3_mul(d, t));
    if (s->face != 0xffffffffu) {
        ref_look_track(s->face, tri, at, rgb);
        return;
    }
    const RtTri *tr = rt_tris + tri;
    const RtScnObjRef *ref = rt_scn_objs + s->object;
    const LitVertex *v[3] = {ref->verts + s->a, ref->verts + s->b, ref->verts + s->c};
    /* Where in the triangle */
    RtVec3 w = rv3_sub(at, tr->v0);
    float d11 = rv3_dot(tr->e1, tr->e1), d12 = rv3_dot(tr->e1, tr->e2), d22 = rv3_dot(tr->e2, tr->e2), w1 = rv3_dot(w, tr->e1), w2 = rv3_dot(w, tr->e2);
    float det = d11 * d22 - d12 * d12, inv = det > 1e-3f ? 1.0f / det : 0;
    float b1 = light_clamp((d22 * w1 - d12 * w2) * inv, 0, 1), b2 = light_clamp((d11 * w2 - d12 * w1) * inv, 0, 1), b0 = light_clamp(1.0f - b1 - b2, 0, 1);
    float picture[3] = {0.8f, 0.8f, 0.8f}, small[3];
    float u = v[0]->u * b0 + v[1]->u * b1 + v[2]->u * b2, x = v[0]->v * b0 + v[1]->v * b1 + v[2]->v * b2;
    const BYTE *texel = 0;
    if (s->slot < 32 && ref_sheet[s->slot]) {
        const BYTE *c = ref_sheet[s->slot] + ((UINT)(light_clamp(x, 0, 0.9999f) * 256.0f) * 256u + (UINT)(light_clamp(u, 0, 0.9999f) * 256.0f)) * 4u;
        float far_off = light_smoothstep(2500.0f, 9000.0f, t);
        texel = c;
        for (UINT q = 0; q < 3; ++q) picture[q] = (float)c[2 - q] / 255.0f;
        if (far_off > 0 && ship_page_colour(s->slot, u, x, small)) /* farther than it has detail for */
            for (UINT q = 0; q < 3; ++q) picture[q] += (light_sqrt(small[q]) - picture[q]) * far_off;
    }
    BOOL lamp = ref->is_sign || (rt_scn_emissive[ref->orig_offset + s->a] && rt_scn_emissive[ref->orig_offset + s->b] && rt_scn_emissive[ref->orig_offset + s->c]);
    const float *lit = 0;
    int lf = ref_lit ? ref_lit[tri] : -1;
    UINT lf_tex = 0;
    if (lf >= 0) {
        const LmFace *f = lm_faces + lf;
        float part[4] = {0, 0, 0, 0};
        for (UINT k = 0; k < f->corners; ++k) part[k] = f->v[k] == s->a ? b0 : (f->v[k] == s->b ? b1 : (f->v[k] == s->c ? b2 : 0));
        float fs = part[1] + part[3], ft = part[2] + part[3];
        UINT px = (UINT)(light_clamp(fs, 0, 1) * (float)(f->w - 1u) + 0.5f), py = (UINT)(light_clamp(ft, 0, 1) * (float)(f->h - 1u) + 0.5f);
        lf_tex = ((UINT)f->at + py * f->w + px) * 3u;
        lit = lm_lit + lf_tex;
        lamp = FALSE;
    }
    if (s->slot < SHIP_SLOTS && mat_lamp[s->slot].handle && picture[0] + picture[1] + picture[2] > 1.8f && ship_page_source[s->slot].known &&
        mat_at(track_page_slot(ship_page_source[s->slot].name), ship_page_source[s->slot].page, u, x) == MAT_WALL_LAMPS) { /* one of a wall's own lamps */
        float paint[3], top = 0.004f;
        for (UINT q = 0; q < 3; ++q) { paint[q] = (float)(rt_scn_orig_rgb[ref->orig_offset + s->a] >> (16 - q * 8) & 255u) / 255.0f; if (paint[q] > top) top = paint[q]; }
        for (UINT q = 0; q < 3; ++q) rgb[q] = 6.0f * track_decoded(picture[q]) * track_decoded(paint[q] / top);
        return;
    }
    for (UINT q = 0; q < 3; ++q) {
        float c = lit ? lit[q] : ((float)((v[0]->color >> (16 - q * 8)) & 255) * b0 + (float)((v[1]->color >> (16 - q * 8)) & 255) * b1 + (float)((v[2]->color >> (16 - q * 8)) & 255) * b2) / 255.0f;
        rgb[q] = track_decoded(picture[q] * c) * (lamp ? (ref->is_sign ? 2.6f : 7.0f) : REF_VEIL);
    }
    if (lf >= 0 && lb_ref_glow && lb_now && lb_now->refred > 0) {
        const float *rg = lb_ref_glow + lf_tex;
        for (UINT q = 0; q < 3; ++q) rgb[q] += rg[q] * lb_now->refred * (0.30f + 0.70f * picture[q]);
    }
    float light;
    if (texel && lit && ref_lights(lf, texel, &light)) {
        float shown[3];
        for (UINT q = 0; q < 3; ++q) shown[q] = (float)texel[2 - q] / 255.0f * lit[q];
        ref_own_light(shown, light, rgb);
    }
}
static void ref_trace_row(UINT i, void *arg) {
    (void)arg;
    UINT p = i / ref_size, y = i % ref_size;
    for (UINT x = 0; x < ref_size; ++x) {
        float a = ((float)x + 0.5f) * (2.0f / (float)ref_size) - 1.0f, b = ((float)y + 0.5f) * (2.0f / (float)ref_size) - 1.0f, rgb[3], near_by = 0, sum[3] = {0, 0, 0};
        BYTE *out = ref_raw + (i * ref_size + x) * 4u;
        if (a * a + b * b > 1.06f) { out[0] = out[1] = out[2] = out[3] = 0; continue; }
        for (UINT k = 0; k < REF_RAYS; ++k) { /* a square, turned */
            static const float at[4][2] = {{-0.125f, -0.375f}, {0.375f, -0.125f}, {0.125f, 0.375f}, {-0.375f, 0.125f}};
            float n = 0;
            ref_look(ref_at[p], ref_direction(a + at[k][0] * 2.0f / (float)ref_size, b + at[k][1] * 2.0f / (float)ref_size), rgb, &n);
            for (UINT q = 0; q < 3; ++q) sum[q] += rgb[q] * (1.0f / (float)REF_RAYS);
            near_by += n * (1.0f / (float)REF_RAYS);
        }
        for (UINT q = 0; q < 3; ++q) out[q] = (BYTE)(light_sqrt(light_clamp(sum[q] * (1.0f / REF_BRIGHT), 0, 1)) * 255.0f + 0.5f);
        out[3] = (BYTE)(light_clamp(near_by * 12000.0f, 0, 1) * 255.0f); /* 255: 12000 or nearer; eased below */
    }
}
static float ref_square[256]; /* as light */
static BYTE ref_encoded[2048]; /* as shown, by its root */
static void ref_raw_at(UINT p, float a, float b, float *sum, float weight) {
    float r2 = a * a + b * b;
    if (r2 > 0.98f) { float k = light_sqrt(0.98f / r2); a *= k; b *= k; }
    float x = light_clamp((a + 1.0f) * 0.5f * (float)ref_size - 0.5f, 0, (float)(ref_size - 1u) - 0.01f), y = light_clamp((b + 1.0f) * 0.5f * (float)ref_size - 0.5f, 0, (float)(ref_size - 1u) - 0.01f);
    UINT ix = (UINT)x, iy = (UINT)y;
    float fx = x - (float)ix, fy = y - (float)iy;
    const BYTE *c = ref_raw + ((p * ref_size + iy) * ref_size + ix) * 4u;
    for (UINT q = 0; q < 3; ++q)
        sum[q] += weight * ((ref_square[c[q]] * (1 - fx) + ref_square[c[4 + q]] * fx) * (1 - fy) + (ref_square[c[ref_size * 4 + q]] * (1 - fx) + ref_square[c[ref_size * 4 + 4 + q]] * fx) * fy);
}
/* As an eye does, each place is seen at its own brightness: a tunnel's few lamps shine in
 * its road as a city's do in a street. Evened out along the track. */
static float ref_shown[REF_MOST];
static void ref_expose(const WORD *follows) {
    static float own[REF_MOST], keep[REF_MOST];
    for (UINT p = 0; p < ref_count; ++p) {
        float sum = 0, all = 0;
        for (UINT y = 0; y < ref_size; y += 2) for (UINT x = 0; x < ref_size; x += 2) {
            float a = ((float)x + 0.5f) * (2.0f / (float)ref_size) - 1.0f, b = ((float)y + 0.5f) * (2.0f / (float)ref_size) - 1.0f, r2 = a * a + b * b;
            if (r2 > 0.72f) continue; /* above the horizon */
            const BYTE *c = ref_raw + ((p * ref_size + y) * ref_size + x) * 4u;
            float l = 0.30f * ref_square[c[0]] + 0.59f * ref_square[c[1]] + 0.11f * ref_square[c[2]];
            sum += l < 0.12f ? l : 0.12f; all += 1.0f; /* its lamps are not what it is exposed for */
        }
        own[p] = sum / all;
    }
    for (UINT pass = 0; pass < 6; ++pass) {
        for (UINT p = 0; p < ref_count; ++p) keep[p] = own[p];
        for (UINT p = 0; p < ref_count; ++p) { own[p] += 0.25f * keep[p] + 0.25f * keep[follows[p]] - 0.5f * keep[p]; own[follows[p]] += 0.25f * (keep[p] - keep[follows[p]]); }
    }
    for (UINT p = 0; p < ref_count; ++p) ref_shown[p] = ref_exposure * light_clamp(0.030f / (own[p] > 1e-4f ? own[p] : 1e-4f), 0.8f, 1.35f);
}
/* Rough water: drawn out up and down, a little to the sides. */
static void ref_soften_row(UINT i, void *arg) {
    (void)arg;
    UINT p = i / ref_size, y = i % ref_size, left = (p % REF_ACROSS) * ref_size, top = (p / REF_ACROSS) * ref_size;
    /* No more samples than it has texels to find. */
    int taps = (int)(ref_radial * ref_drawn[p] * 0.5f * (float)ref_size + 0.99f), across = ref_round * ref_drawn[p] * 0.5f * (float)ref_size > 0.6f;
    if (ref_round * ref_drawn[p] * 0.5f * (float)ref_size > 1.2f) across = 2;
    taps = taps < 1 ? 1 : (taps > 5 ? 5 : taps);
    for (UINT x = 0; x < ref_size; ++x) {
        float a = ((float)x + 0.5f) * (2.0f / (float)ref_size) - 1.0f, b = ((float)y + 0.5f) * (2.0f / (float)ref_size) - 1.0f, sum[3] = {0, 0, 0}, all = 0;
        float r = light_sqrt(a * a + b * b);
        BYTE *out = ref_pixels + ((top + y) * ref_wide + left + x) * 4u;
        float da = r > 1e-3f ? a / r : 1.0f, db = r > 1e-3f ? b / r : 0.0f;
        for (int k = -taps; k <= taps; ++k) for (int j = -across; j <= across; ++j) {
            float far_out = (float)k / (float)taps, w = (1.0f - 0.7f * far_out * far_out) * (j ? 0.5f : 1.0f), along = far_out * ref_radial * ref_drawn[p], side = (float)j * (across > 1 ? 0.5f : 1.0f) * ref_round * ref_drawn[p];
            ref_raw_at(p, a + da * along - db * side, b + db * along + da * side, sum, w);
            all += w;
        }
        /* The picture's own edge is never drawn past the next one's. */
        float top = 1e-6f, shown[3];
        for (UINT q = 0; q < 3; ++q) { shown[q] = ref_shown[p] * sum[q] / all; if (shown[q] > top) top = shown[q]; }
        /* What is dark is not thrown back by what is dry; past full it keeps its colour. */
        float part = top * (1.0f / REF_RANGE), less = (top / (top + ref_black)) * (part > 0.5f ? (0.5f + 0.5f * (1.0f - 1.0f / (1.0f + (part - 0.5f) * 2.0f))) / part : 1.0f) * (1.0f / REF_RANGE);
        for (UINT q = 0; q < 3; ++q) out[2u - q] = ref_encoded[(UINT)(light_sqrt(light_clamp(shown[q] * less, 0, 1)) * 2047.0f + 0.5f)];
        out[3] = 255;
    }
}
/* Standing water shows them as they are seen: nothing is held back, and only so much drawn
 * out as a picture of this size needs. */
static void ref_water_row(UINT i, void *arg) {
    (void)arg;
    UINT p = i / ref_size, y = i % ref_size, left = (p % REF_ACROSS) * ref_size, top = (p / REF_ACROSS) * ref_size;
    for (UINT x = 0; x < ref_size; ++x) {
        float a = ((float)x + 0.5f) * (2.0f / (float)ref_size) - 1.0f, b = ((float)y + 0.5f) * (2.0f / (float)ref_size) - 1.0f, sum[3] = {0, 0, 0}, most = 1e-6f;
        float r = light_sqrt(a * a + b * b), step = 1.2f / (float)ref_size;
        BYTE *out = ref_pixels + ((top + y) * ref_wide + left + x) * 4u;
        float da = r > 1e-3f ? a / r : 1.0f, db = r > 1e-3f ? b / r : 0.0f;
        for (int k = -1; k <= 1; ++k) ref_raw_at(p, a + da * step * (float)k, b + db * step * (float)k, sum, k ? 0.25f : 0.50f);
        for (UINT q = 0; q < 3; ++q) if (sum[q] > most) most = sum[q];
        float full = most < REF_VEIL ? most * (1.0f / REF_VEIL) : 1.0f + 0.5f * (most - REF_VEIL); /* past full it keeps its colour, and goes white at last */
        for (UINT q = 0; q < 3; ++q) {
            float c = sum[q] / most * full;
            out[2u - q] = ref_encoded[(UINT)(light_sqrt(light_clamp(c + 0.06f * (full > 2.0f ? full - 2.0f : 0), 0, 1)) * 2047.0f + 0.5f)];
        }
        out[3] = 255;
    }
}
/* Rough metal shows each of them as one blurred light: small, and of a wide lobe. A lamp is
 * as bright in it as it is large. */
#define REF_ROUGH_SIZE 32u
#define REF_ROUGH_RANGE 1.2f
#define REF_ROUGH_SHOWN 1.0864f /* REF_ROUGH_RANGE ^ (1 / 2.2) */
static float (*ref_lobe)[REF_ROUGH_SIZE * REF_ROUGH_SIZE][3];
static float ref_mean[REF_MOST][3]; /* what there is round a picture, all in all */
static void ref_rough_small(UINT p, void *arg) {
    (void)arg;
    UINT each = ref_size / REF_ROUGH_SIZE;
    for (UINT i = 0; i < REF_ROUGH_SIZE * REF_ROUGH_SIZE; ++i) {
        float *out = ref_lobe[p][i], sum[3] = {0, 0, 0}, a = ((float)(i % REF_ROUGH_SIZE) + 0.5f) * (2.0f / REF_ROUGH_SIZE) - 1.0f, b = ((float)(i / REF_ROUGH_SIZE) + 0.5f) * (2.0f / REF_ROUGH_SIZE) - 1.0f;
        if (a * a + b * b > 0.94f) { out[0] = -1.0f; continue; } /* past what it holds */
        for (UINT y = 0; y < each; ++y) for (UINT x = 0; x < each; ++x) {
            const BYTE *c = ref_raw + ((p * ref_size + (i / REF_ROUGH_SIZE) * each + y) * ref_size + (i % REF_ROUGH_SIZE) * each + x) * 4u;
            float l[3] = {ref_square[c[0]], ref_square[c[1]], ref_square[c[2]]}, most = l[0] > l[1] ? l[0] : l[1];
            if (l[2] > most) most = l[2];
            float full = most < REF_VEIL ? 1.0f / REF_VEIL : 1.0f;
            for (UINT q = 0; q < 3; ++q) sum[q] += l[q] * full;
        }
        for (UINT q = 0; q < 3; ++q) out[q] = sum[q] / (float)(each * each);
    }
}
static void ref_rough_row(UINT p, void *arg) {
    BYTE *pixels = (BYTE *)arg;
    float all_round[4] = {0, 0, 0, 1e-6f};
    for (UINT i = 0; i < REF_ROUGH_SIZE * REF_ROUGH_SIZE; ++i) { const float *c = ref_lobe[p][i]; if (c[0] < 0) continue; for (UINT q = 0; q < 3; ++q) all_round[q] += c[q]; all_round[3] += 1.0f; }
    for (UINT q = 0; q < 3; ++q) ref_mean[p][q] = all_round[q] / all_round[3];
    static const float w[7] = {0.06f, 0.24f, 0.65f, 1.0f, 0.65f, 0.24f, 0.06f};
    for (int y = 0; y < (int)REF_ROUGH_SIZE; ++y) for (int x = 0; x < (int)REF_ROUGH_SIZE; ++x) {
        float sum[3] = {0, 0, 0}, all = 1e-6f;
        for (int j = -3; j <= 3; ++j) for (int i = -3; i <= 3; ++i) {
            int sx = x + i, sy = y + j;
            if (sx < 0 || sy < 0 || sx >= (int)REF_ROUGH_SIZE || sy >= (int)REF_ROUGH_SIZE) continue;
            const float *c = ref_lobe[p][(UINT)sy * REF_ROUGH_SIZE + (UINT)sx];
            if (c[0] < 0) continue;
            float k = w[i + 3] * w[j + 3];
            for (UINT q = 0; q < 3; ++q) sum[q] += c[q] * k;
            all += k;
        }
        BYTE *out = pixels + (((p / REF_ACROSS) * REF_ROUGH_SIZE + (UINT)y) * REF_ACROSS * REF_ROUGH_SIZE + (p % REF_ACROSS) * REF_ROUGH_SIZE + (UINT)x) * 4u;
        float top = 1.0f;
        for (UINT q = 0; q < 3; ++q) if (sum[q] / all * (1.0f / REF_ROUGH_RANGE) > top) top = sum[q] / all * (1.0f / REF_ROUGH_RANGE);
        for (UINT q = 0; q < 3; ++q) out[2u - q] = (BYTE)(light_pow(light_clamp(sum[q] / all * (1.0f / REF_ROUGH_RANGE) / top, 0, 1), 1.0f / 2.2f) * 255.0f + 0.5f);
        out[3] = 255;
    }
}
static void ref_rough_make(UINT high) {
    ui_hd_release(&ref_rough);
    if (ref_size < REF_ROUGH_SIZE) return;
    UINT wide = REF_ACROSS * REF_ROUGH_SIZE, tall = high / (ref_size / REF_ROUGH_SIZE);
    while (tall < 128) tall *= 2; /* (then its pictures lie higher up: ref_rough_tall) */
    BYTE *pixels = (BYTE *)rt_valloc(wide * tall * 4u);
    ref_lobe = (float (*)[REF_ROUGH_SIZE * REF_ROUGH_SIZE][3])rt_valloc(ref_count * sizeof(*ref_lobe));
    if (pixels && ref_lobe) {
        work_run(ref_rough_small, 0, ref_count, 4);
        work_run(ref_rough_row, pixels, ref_count, 4);
        if (ui_hd_upload(pixels, wide, tall, &ref_rough)) { rough_handle = ref_rough.handle; ref_rough_tall = tall; }
    }
    if (ref_lobe) VirtualFree(ref_lobe, 0, MEM_RELEASE);
    if (pixels) VirtualFree(pixels, 0, MEM_RELEASE);
    ref_lobe = 0;
}
/* How far things are, roughly: where a mirrored ray from beside the picture's own place
 * finds what the picture shows. */
static void ref_near_probe(UINT p, void *arg) {
    (void)arg;
    float *out = ref_near[p], keep[REF_NEAR_CELLS * REF_NEAR_CELLS];
    UINT each = ref_size / REF_NEAR_CELLS;
    for (UINT i = 0; i < REF_NEAR_CELLS * REF_NEAR_CELLS; ++i) {
        float sum = 0;
        for (UINT y = 0; y < each; ++y) for (UINT x = 0; x < each; ++x)
            sum += (float)ref_raw[((p * ref_size + (i / REF_NEAR_CELLS) * each + y) * ref_size + (i % REF_NEAR_CELLS) * each + x) * 4u + 3u];
        out[i] = sum / (float)(each * each) / (255.0f * 12000.0f);
    }
    for (UINT pass = 0; pass < 4; ++pass) {
        for (UINT i = 0; i < REF_NEAR_CELLS * REF_NEAR_CELLS; ++i) keep[i] = out[i];
        for (int y = 0; y < (int)REF_NEAR_CELLS; ++y) for (int x = 0; x < (int)REF_NEAR_CELLS; ++x) {
            float sum = 0, all = 0;
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                int sx = x + dx, sy = y + dy;
                if (sx < 0 || sy < 0 || sx >= (int)REF_NEAR_CELLS || sy >= (int)REF_NEAR_CELLS) continue;
                sum += keep[sy * (int)REF_NEAR_CELLS + sx]; all += 1.0f;
            }
            out[y * (int)REF_NEAR_CELLS + x] = sum / all;
        }
    }
}
/* The lamps a rail sees, from the middle of a face of it, and the sun. */
#define RAIL_LIGHTS 6144u
typedef struct RailLight { RtVec3 dir[3]; float rgb[3][3]; } RailLight;
static RailLight *rail_light;
static UINT rail_lights;
static struct { int x, y, z; WORD light; BYTE known; } rail_place[1024]; /* what is near one another sees the same */
static WORD rail_light_at(RtVec3 at, RtVec3 n) { /* 1 + its number, or 0 */
    if (!rail_light) rail_light = (RailLight *)rt_valloc(RAIL_LIGHTS * sizeof(RailLight));
    if (!rail_light || rail_lights >= RAIL_LIGHTS || !lb_valid) return 0;
    int x = (int)((at.x + 4e6f) * (1.0f / 1100.0f)), y = (int)((at.y + 4e6f) * (1.0f / 1100.0f)), z = (int)((at.z + 4e6f) * (1.0f / 1100.0f));
    UINT slot = rt_hash(rt_hash((UINT)x * 73856093u + (UINT)y * 19349663u) + (UINT)z) & 1023u;
    if (rail_place[slot].known && rail_place[slot].x == x && rail_place[slot].y == y && rail_place[slot].z == z) return rail_place[slot].light;
    rail_place[slot].known = TRUE; rail_place[slot].x = x; rail_place[slot].y = y; rail_place[slot].z = z; rail_place[slot].light = 0;
    RailLight *l = rail_light + rail_lights;
    RtVec3 dir[4];
    float rgb[4][3];
    rt_zero(l, sizeof(*l));
    RtVec3 from = rv3_add(at, rv3_mul(n, 60.0f));
    UINT have = lb_near_lamps(from, 3, dir, rgb);
    const SceneTrackProfile *p = ref_profile;
    if (p->rt_mode == SCENE_RT_DAY_FULL) {
        RtVec3 sun = rv3_norm(rv3(p->sun_dir[0], p->sun_dir[1], p->sun_dir[2]));
        if (!rt_bvh_occluded(from, sun, 60.0f, 60000.0f)) {
            if (have == 3) have = 2;
            dir[have] = sun;
            rgb[have][0] = 1.10f; rgb[have][1] = 1.04f; rgb[have][2] = 0.94f;
            ++have;
        }
    }
    for (UINT k = 0; k < have && k < 3; ++k) { l->dir[k] = dir[k]; for (UINT q = 0; q < 3; ++q) l->rgb[k][q] = rgb[k][q]; }
    if (have) rail_place[slot].light = (WORD)(++rail_lights);
    return rail_place[slot].light;
}
/* What they are on it, as shown: a wide glint that goes by as the eye does. */
#ifndef RAIL_ROUGH
#define RAIL_ROUGH 0.17f
#define RAIL_BRIGHT 0.52f
#endif
#ifndef RAIL_BARE
#define RAIL_BARE 0.06f /* of a scenery face's glint, what is of no picture's colour */
#endif
static void rail_glint(UINT number, RtVec3 n, RtVec3 look, float fade, float *out) {
    out[0] = out[1] = out[2] = 0;
    if (!number || !rail_light || number > rail_lights) return;
    const RailLight *l = rail_light + number - 1u;
    float sum[3] = {0, 0, 0};
    for (UINT k = 0; k < 3; ++k) {
        if (l->rgb[k][0] + l->rgb[k][1] + l->rgb[k][2] <= 0) break;
        float nl = rv3_dot(n, l->dir[k]);
        if (nl <= 0) continue;
        RtVec3 h = track_unit(rv3_sub(l->dir[k], look));
        float nh = rv3_dot(n, h), d = nh > 0 ? nh * nh * (RAIL_ROUGH - 1.0f) + 1.0f : 1.0f; /* GGX: rough metal, as the hulls */
        float s = RAIL_ROUGH / (d * d) * RAIL_BRIGHT * light_sqrt(nl) * fade;
        for (UINT q = 0; q < 3; ++q) sum[q] += l->rgb[k][q] * s;
    }
    rgb_store(out, ship_shown_rgb(rgb_clamp(rgb_load(sum))));
}
/* --- The scenery that is metal or glass --- its faces as scene_lightmap.c has them, each
 * with the picture nearest to it, screened over its own. */
#define REF_SCENE_VERTS 24576u
#ifndef REF_SCENE_FAR
#define REF_SCENE_FAR 120000.0f
#endif
typedef struct RefScene { RtVec3 at, n; float rgb[3], straight; WORD pic, rough, light; } RefScene; /* rough: 1 what rough metal shows, 2 what its lamps are on it */ /* straight: the share of it seen from straight ahead */
static RefScene *ref_scene;
static LitVertex *ref_scene_v;
static ShadowTriangle *ref_scene_t;
static ShadowList *ref_scene_l; /* RT_MAX_SCN_OBJS * 32 */
static struct { UINT first, count, lamps, shown, screens; DWORD serial; } ref_object[RT_MAX_SCN_OBJS]; /* screens: corners of its screens' lines */
#define REF_LAMP 0xffffu /* in place of a picture */
#define REF_BOARD 0.35f
#define REF_BOARD_STRAIGHT 0.05f
#define REF_COAT 0.11f /* how strong the streaks are, seen straight on by day */
/* What lies over a face of a material, layer by layer. */
enum { ROLE_MIRROR = 0, ROLE_ROUGH = 1, ROLE_GLINT = 2, ROLE_GRAIN = 3, ROLE_COAT = 4, ROLE_GRIT = 5, ROLE_DENT = 6, ROLE_BUMP = 7, ROLE_SCAN = 8, ROLE_NONE = 9 };
static UINT ref_role(const SceneTrackProfile *p, UINT what, UINT layer) {
    static const BYTE board[4] = {ROLE_GRAIN, ROLE_MIRROR, ROLE_COAT, ROLE_NONE}, rust[4] = {ROLE_GRAIN, ROLE_DENT, ROLE_BUMP, ROLE_ROUGH}, rail[4] = {ROLE_MIRROR, ROLE_ROUGH, ROLE_GLINT, ROLE_NONE};
    UINT role = what == MAT_BOARD ? board[layer] : what == MAT_RUST ? rust[layer] : what == MAT_RAIL ? rail[layer] : layer ? ROLE_NONE : ROLE_MIRROR;
    if ((what == MAT_BOARD || what == MAT_RUST) && p->rt_board_gloss <= 0) return ROLE_NONE;
    if ((role == ROLE_GRAIN || role == ROLE_GRIT) && !grain_handle) return ROLE_NONE;
    if (role == ROLE_COAT && !coat_handle) return ROLE_NONE;
    if ((role == ROLE_ROUGH || role == ROLE_GLINT) && (!rough_handle || p->rt_track_rails <= 0)) return ROLE_NONE;
    return role;
}
static const DWORD ref_role_tag[9] = {SCENE_MIRROR_TAG, TRACK_RAIL_TAG, TRACK_GLEAM_TAG, SCENE_GRAIN_TAG, SCENE_COAT_TAG, SCENE_GRAIN_TAG, SHIP_DENT_TAG, SHIP_BUMP_TAG, SCENE_SCAN_TAG};
/* A screen (Bruno, 2026-12-05): its lines and its flicker are of the screen, over what it shows, under its
 * glass (the layer after the picture and its light, before what the glass mirrors). A screen is a sign's
 * face whose picture lights all of itself (lights.txt "glow", as light_bake.c's lb_screens has them). */
/* (Frozen, 2026-12-05: off whatever the keys say. Its layer needs a kind of its own in shadow_patch.c first: it had
 * 1, which is the ships' shadows' (drawn by their page, kind=1), and took them over: a black square, then none.) */
#define REF_SCAN_FROZEN 1
static BOOL ref_scan_wanted(const SceneTrackProfile *p) { return !REF_SCAN_FROZEN && p->rt_screens > 0 && (p->rt_board_scan > 0 || p->rt_board_flicker > 0) && scan_handle; }
static BOOL ref_screen_face(const SceneTrackProfile *p, const RtScnObjRef *ref, UINT slot, float u, float v) {
    if (!ref_scan_wanted(p) || !ref->is_sign || ref->prop || ref->is_translucent || slot >= SHIP_SLOTS) return FALSE;
    const LbSource *s = lb_source_of(lb_picture(slot, u, v));
    return s && s->how == 1;
}
/* Its lines as many to a screen as rt_board_scan_lines, whatever its size (Bruno: "relative to the screen"):
 * a screen is its faces that meet, its lines across its own up from its top. Laid once its faces are all in. */
static void ref_scan_lay(const SceneTrackProfile *p) {
    static WORD root[5000];
    const float lines = p->rt_board_scan_lines >= 1.0f ? p->rt_board_scan_lines : 48.0f;
    UINT laid = 0;
    for (UINT o = 0; o < rt_scn_obj_count; ++o) {
        const UINT first = ref_object[o].first, count = ref_object[o].count;
        if (!ref_object[o].screens || count > 5000u) continue;
        for (UINT i = 0; i < count; ++i) root[i] = (WORD)i;
        #define REF_ROOT(x) ({ UINT r_ = (x); while (root[r_] != r_) r_ = root[r_] = root[root[r_]]; r_; })
        /* What meets: the corners of a face, and corners at one place (each face has its own). */
        for (UINT k = 0; k < 32u; ++k) {
            const ShadowList *l = ref_scene_l + o * 32u + k;
            for (UINT t = 0; l->triangles && t < l->count; ++t) {
                const ShadowTriangle *q = l->triangles + t;
                if (q->a >= count || q->b >= count || q->c >= count || ref_scene[first + q->a].rough != ROLE_SCAN) continue;
                const UINT a = REF_ROOT(q->a), b = REF_ROOT(q->b), c = REF_ROOT(q->c);
                root[b] = (WORD)a; root[c] = (WORD)a;
            }
        }
        static WORD mine[5000];
        UINT mines = 0;
        for (UINT i = 0; i < count; ++i) if (ref_scene[first + i].rough == ROLE_SCAN) mine[mines++] = (WORD)i;
        for (UINT x = 0; x < mines; ++x) for (UINT y = x + 1u; y < mines; ++y) {
            const RtVec3 d = rv3_sub(ref_scene[first + mine[x]].at, ref_scene[first + mine[y]].at);
            if (rv3_dot(d, d) < 1.0f) { const UINT a = REF_ROOT(mine[x]), b = REF_ROOT(mine[y]); if (a != b) root[b] = (WORD)a; }
        }
        /* Each screen: which way is up on it, and how far it goes that way. */
        for (UINT i = 0; i < count; ++i) {
            if (ref_scene[first + i].rough != ROLE_SCAN || REF_ROOT(i) != i) continue;
            RtVec3 n = rv3(0, 0, 0);
            for (UINT j = 0; j < count; ++j) if (ref_scene[first + j].rough == ROLE_SCAN && REF_ROOT(j) == i) n = rv3_add(n, ref_scene[first + j].n);
            if (rv3_dot(n, n) < 1e-12f) continue;
            n = rv3_norm(n);
            const RtVec3 side = rt_fabs(n.y) > 0.95f ? rv3(1, 0, 0) : rv3_norm(rv3_cross(rv3(0, 1, 0), n)), up = rv3_norm(rv3_cross(n, side));
            float top = -1e30f, bottom = 1e30f, left = 1e30f;
            for (UINT j = 0; j < count; ++j) if (ref_scene[first + j].rough == ROLE_SCAN && REF_ROOT(j) == i) {
                const float h = rv3_dot(ref_scene[first + j].at, up), w = rv3_dot(ref_scene[first + j].at, side);
                top = h > top ? h : top; bottom = h < bottom ? h : bottom; left = w < left ? w : left;
            }
            if (top - bottom < 1.0f) continue;
            const float pitch = (top - bottom) / lines;
            for (UINT j = 0; j < count; ++j) if (ref_scene[first + j].rough == ROLE_SCAN && REF_ROOT(j) == i) {
                LitVertex *d = ref_scene_v + first + j;
                d->u = (rv3_dot(ref_scene[first + j].at, side) - left) / pitch;
                d->v = (top - rv3_dot(ref_scene[first + j].at, up)) / pitch;
            }
            ++laid;
        }
        #undef REF_ROOT
    }
    wo_render_event("scene_screens", laid);
}
/* Rust is rougher than a rail, and paint is on it. */
static float ref_role_share(UINT what, UINT role) { return role == ROLE_ROUGH ? (what == MAT_RUST ? 0.16f : 1.0f) : role == ROLE_GLINT ? (what == MAT_RUST ? 0.45f : 1.0f) : what == MAT_RAIL ? 0.50f : what == 1 || what == 2 ? 0.34f : what == MAT_BOARD ? REF_BOARD_STRAIGHT : 0.07f; } /* metal; paint and glass mirror along them */
#define REF_RELIEF 0.56f /* how deep a plate's flakes and pits are */
/* A plate's relief: its page is the picture's own, so are its places on it; what is dark is a hair
 * towards the light: the sun, or from above where it does not come. p, uv: three of its corners. */
static void ref_relief_lean(const RtVec3 *p, const float (*uv)[2], RtVec3 n, float *lean) {
    float u1 = uv[1][0] - uv[0][0], u2 = uv[2][0] - uv[0][0], v1 = uv[1][1] - uv[0][1], v2 = uv[2][1] - uv[0][1], det = u1 * v2 - u2 * v1;
    lean[0] = lean[1] = 0;
    if (rt_fabs(det) < 1e-9f) return;
    RtVec3 e = rv3_sub(p[1], p[0]), f = rv3_sub(p[2], p[0]), du = rv3_mul(rv3_sub(rv3_mul(e, v2), rv3_mul(f, v1)), 1.0f / det), dv = rv3_mul(rv3_sub(rv3_mul(f, u1), rv3_mul(e, u2)), 1.0f / det);
    float sun = rv3_dot(n, rt_ctx.sun_dir) > 0 ? 0.8f : 0.15f;
    RtVec3 from = rv3_norm(rv3_add(rv3_mul(rt_ctx.sun_dir, sun), rv3(0, 0.7f, 0)));
    lean[0] = rv3_dot(from, rv3_norm(du)) * (1.15f / 256.0f); lean[1] = rv3_dot(from, rv3_norm(dv)) * (1.15f / 256.0f);
}
static void ref_grain_uv(RtVec3 at, RtVec3 n, RtVec3 mid, float *u, float *v) {
    RtVec3 side = rt_fabs(n.y) > 0.95f ? rv3(1, 0, 0) : rv3_norm(rv3_cross(rv3(0, 1, 0), n)), up = rv3_norm(rv3_cross(n, side));
    float u0 = rv3_dot(mid, side) * (1.0f / GRAIN_UNITS), v0 = rv3_dot(mid, up) * (1.0f / GRAIN_UNITS); /* small numbers */
    *u = rv3_dot(at, side) * (1.0f / GRAIN_UNITS) - (float)(int)u0; *v = rv3_dot(at, up) * (1.0f / GRAIN_UNITS) - (float)(int)v0;
}
/* WO4K_BOARD_DUMP=<folder>: screens-nraceNN.txt, each object with screens and a free camera pose before its
 * first (x,y,z,heading,up as WO2097_FREECAM takes them: the game keeps its camera's place negated, upside down). */
static void ref_screens_dump(void) {
    WCHAR path[MAX_PATH];
    UINT n = GetEnvironmentVariableW(L"WO4K_BOARD_DUMP", path, MAX_PATH - 40), slot = scene_current_track_slot();
    if (!n || n >= MAX_PATH - 40) return;
    static const WCHAR name[] = L"\\screens-nrace";
    for (UINT i = 0; name[i]; ++i) path[n++] = name[i];
    path[n++] = (WCHAR)(L'0' + slot / 10u % 10u); path[n++] = (WCHAR)(L'0' + slot % 10u);
    path[n++] = L'.'; path[n++] = L't'; path[n++] = L'x'; path[n++] = L't'; path[n] = 0;
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return;
    scene_weld_put(f, "# x y z heading up, corners, object"); scene_weld_put(f, line_end);
    for (UINT o = 0; o < rt_scn_obj_count; ++o) {
        if (!ref_object[o].screens) continue;
        RtVec3 mid = rv3(0, 0, 0), nn = rv3(0, 0, 0);
        UINT k = 0;
        for (UINT i = ref_object[o].first; i < ref_object[o].first + ref_object[o].count; ++i) if (ref_scene[i].rough == ROLE_SCAN) { mid = rv3_add(mid, ref_scene[i].at); nn = rv3_add(nn, ref_scene[i].n); ++k; }
        if (!k) continue;
        mid = rv3_mul(mid, 1.0f / (float)k); nn = rv3_norm(nn);
        const RtVec3 eye = rv3_add(mid, rv3_mul(nn, 1800.0f)), look = rv3_sub(mid, eye);
        float heading = refresh_atan2(look.x, look.z) * (180.0f / 3.14159265f), up = refresh_atan2(look.y, light_sqrt(look.x * look.x + look.z * look.z)) * (180.0f / 3.14159265f);
        if (heading < 0) heading += 360.0f;
        scene_weld_number(f, (float)(LONG)-eye.x, FALSE); scene_weld_number(f, (float)(LONG)eye.y, FALSE); scene_weld_number(f, (float)(LONG)-eye.z, FALSE);
        scene_weld_number(f, (float)(LONG)(heading + 0.5f), FALSE); scene_weld_number(f, (float)(LONG)(up < 0 ? up - 0.5f : up + 0.5f), FALSE);
        scene_weld_number(f, (float)ref_object[o].screens, FALSE);
        char obj[17]; for (UINT c = 0; c < 16; ++c) obj[c] = (char)(rt_scn_objs[o].obj[c] >= 32 && rt_scn_objs[o].obj[c] < 127 ? rt_scn_objs[o].obj[c] : 0); obj[16] = 0;
        scene_weld_put(f, obj); scene_weld_put(f, line_end);
    }
    CloseHandle(f);
}
static void ref_scene_collect(const SceneTrackProfile *p) {
    grain_ready(p->rt_board_gloss);
    if (!REF_SCAN_FROZEN && p->rt_screens > 0 && (p->rt_board_scan > 0 || p->rt_board_flicker > 0)) scan_ready(p->rt_board_scan); else scan_handle = 0; /* (no screens, no page for their lines) */
    UINT tris = 0;
    ref_scene_verts = 0;
    if (!lm_lit) return; /* (scene_lightmap.c has no faces) */
    if (!ref_scene) ref_scene = (RefScene *)rt_valloc(REF_SCENE_VERTS * sizeof(RefScene));
    if (!ref_scene_v) ref_scene_v = (LitVertex *)rt_valloc(REF_SCENE_VERTS * sizeof(LitVertex));
    if (!ref_scene_t) ref_scene_t = (ShadowTriangle *)rt_valloc(REF_SCENE_VERTS * sizeof(ShadowTriangle));
    if (!ref_scene_l) ref_scene_l = (ShadowList *)rt_valloc(RT_MAX_SCN_OBJS * 32u * sizeof(ShadowList));
    if (!ref_scene || !ref_scene_v || !ref_scene_t || !ref_scene_l) return;
    mat_load();
    for (UINT i = 0; i < rt_scn_obj_count * 32u; ++i) { ref_scene_l[i].count = 0; ref_scene_l[i].triangles = 0; }
    for (UINT o = 0; o < rt_scn_obj_count; ++o) {
        const RtScnObjRef *ref = rt_scn_objs + o;
        const ShadowList *own = *(const ShadowList *const *)(ref->obj + 0x1c);
        ref_object[o].first = ref_scene_verts; ref_object[o].count = ref_object[o].lamps = ref_object[o].shown = ref_object[o].screens = 0; ref_object[o].serial = 0;
        /* A rail has two layers, one after the other, page by page. */
        for (UINT from = lm_object[o].face, end = from + lm_object[o].faces, to; from < end; from = to) {
        for (to = from + 1u; to < end && lm_faces[to].slot == lm_faces[from].slot; ++to) {}
        for (UINT layer = 0; layer < 4; ++layer) for (UINT i = from; i < to; ++i) {
            const LmFace *f = lm_faces + i;
            float u = 0, v = 0, small[3];
            UINT sheet = f->slot < SHIP_SLOTS && ship_page_source[f->slot].known ? track_page_slot(ship_page_source[f->slot].name) : 0;
            if (!sheet || ref_scene_verts + f->corners > REF_SCENE_VERTS || ref_object[o].count + f->corners > 5000 || ref_scene_l[o * 32u + f->slot].count > 1700) continue;
            for (UINT k = 0; k < f->corners; ++k) { u += ref->verts[f->v[k]].u / (float)f->corners; v += ref->verts[f->v[k]].v / (float)f->corners; }
            UINT what = mat_at(sheet, ship_page_source[f->slot].page, u, v);
            BOOL lamps = what == MAT_WALL_LAMPS && !lb_valid; /* (light_bake.c has them in the light) */
            UINT role = lamps ? (layer ? ROLE_NONE : ROLE_MIRROR) : ref_role(p, what, layer);
            const BOOL scan = layer == 3 && !lamps && ref_screen_face(p, ref, f->slot, u, v);
            if (scan) role = ROLE_SCAN;
            if (role == ROLE_NONE || ((role == ROLE_DENT || role == ROLE_BUMP) && !ship_relief_ready(f->slot))) continue;
            float lean[2] = {0, 0};
            if (role == ROLE_DENT) { float uv[3][2]; for (UINT k = 0; k < 3; ++k) { uv[k][0] = ref->verts[f->v[k]].u; uv[k][1] = ref->verts[f->v[k]].v; } ref_relief_lean(f->p, (const float (*)[2])uv, f->n, lean); }
            if (!own || (!lamps && !scan && (!(mat_mirrors(what) || what == MAT_BOARD || what == MAT_RUST) || p->rt_scene_gloss <= 0 || !ref_handle))) continue;
            if (lamps && !layer) ++ref_object[o].lamps;
            RtVec3 mid = rv3(0, 0, 0);
            for (UINT k = 0; k < f->corners; ++k) mid = rv3_add(mid, rv3_mul(f->p[k], 1.0f / (float)f->corners));
            UINT pic = 0;
            float best = 1e30f;
            for (UINT q = 0; q < ref_count; ++q) { RtVec3 d = rv3_sub(ref_at[q], mid); float d2 = rv3_dot(d, d); if (d2 < best) { best = d2; pic = q; } }
            WORD light = role == ROLE_GLINT ? rail_light_at(mid, f->n) : 0;
            if (role == ROLE_GLINT && !light) continue;
            ShadowList *l = ref_scene_l + o * 32u + f->slot;
            if (tris + 2u > REF_SCENE_VERTS) continue;
            WORD a = (WORD)ref_object[o].count, flags = own[f->slot].triangles ? own[f->slot].triangles[0].flags : 0;
            if (!l->count) l->triangles = ref_scene_t + tris;
            for (UINT k = 0; k < f->corners; ++k) {
                const LitVertex *c = ref->verts + f->v[k];
                RefScene *s = ref_scene + ref_scene_verts + k;
                LitVertex *d = ref_scene_v + ref_scene_verts + k;
                RtVec3 n = rt_scn_norms[ref->orig_offset + f->v[k]];
                float rgb[3] = {0.5f, 0.5f, 0.5f};
                /* Its own tone there: a dark one mirrors little. */
                if (ship_page_colour(f->slot, c->u + (u - c->u) * 0.3f, c->v + (v - c->v) * 0.3f, small)) for (UINT q = 0; q < 3; ++q) rgb[q] = light_pow(small[q], 1.0f / 2.2f);
                mat_gloss_of(what, rgb[0], rgb[1], rgb[2], s->rgb);
                if (what == MAT_BOARD) s->rgb[0] = s->rgb[1] = s->rgb[2] = (lb_baked_active ? 0.62f : REF_BOARD) * p->rt_board_gloss; /* a clear coat, over whatever is printed */
                s->at = f->p[k];
                s->n = rv3_dot(n, f->n) > 0.75f ? n : f->n; /* round where it is smooth */
                s->pic = (WORD)pic; s->rough = (WORD)role; s->light = light;
                s->straight = (lb_baked_active && what == MAT_BOARD && role == ROLE_MIRROR) ? 0.11f : ref_role_share(what, role);
                *d = *c;
                d->reserved = lamps ? SCENE_LAMP_TAG : ref_role_tag[role]; /* (what its lamps are on it, through its picture: colours alone were even grey over a post, or a hull) */
                d->specular = 0;
                if (role == ROLE_GRAIN || role == ROLE_GRIT) { d->color = 0xffffffffu; ref_grain_uv(s->at, f->n, mid, &d->u, &d->v); if (role == ROLE_GRIT) { d->u *= 2.7f; d->v *= 2.7f; } }
                if (role == ROLE_SCAN) { d->color = 0xffffffffu; d->u = d->v = 0; ++ref_object[o].screens; } /* (its lines: ref_scan_lay) */
                if (role == ROLE_DENT || role == ROLE_BUMP) { UINT c8 = (UINT)((role == ROLE_DENT ? REF_RELIEF : REF_RELIEF / (1.0f - 0.5f * REF_RELIEF)) * 255.0f); /* even at middle height */ d->color = 0xff000000u | c8 << 16 | c8 << 8 | c8; d->u += lean[0]; d->v += lean[1]; }
                if (lamps) { /* as the wall was painted there, and full on: what lights the wall is nothing to them */
                    DWORD paint = rt_scn_orig_rgb[ref->orig_offset + f->v[k]], top = 1;
                    for (UINT q = 0; q < 24; q += 8) if ((paint >> q & 255u) > top) top = paint >> q & 255u;
                    s->pic = REF_LAMP;
                    d->color = 0xff000000u | (paint >> 16 & 255u) * 255u / top << 16 | (paint >> 8 & 255u) * 255u / top << 8 | (paint & 255u) * 255u / top;
                }
            }
            ref_scene_t[tris++] = (ShadowTriangle){(WORD)(a + 0), (WORD)(a + 1), (WORD)(a + 2), flags};
            ++l->count;
            if (f->corners == 4) { ref_scene_t[tris++] = (ShadowTriangle){(WORD)(a + 1), (WORD)(a + 3), (WORD)(a + 2), flags}; ++l->count; }
            ref_scene_verts += f->corners;
            ref_object[o].count += f->corners;
        }
        }
    }
    /* Boards that are no part of the light (signs): their pictures and glass side bars. */
    const BOOL glass = p->rt_board_gloss > 0 && p->rt_scene_gloss > 0 && ref_handle;
    for (UINT o = 0; o < rt_scn_obj_count && (glass || ref_scan_wanted(p)); ++o) {
        const RtScnObjRef *ref = rt_scn_objs + o;
        const ShadowList *own = *(const ShadowList *const *)(ref->obj + 0x1c);
        if (!ref->is_sign || ref->prop || ref->is_translucent || !own || ref_object[o].count) continue;
        BOOL has_board = FALSE;
        for (UINT k = 0; !has_board && k < 32 && k < SHIP_SLOTS; ++k) {
            UINT sheet = ship_page_source[k].known ? track_page_slot(ship_page_source[k].name) : 0;
            for (UINT t = 0; !has_board && sheet && own[k].triangles && own[k].count <= 4096 && t < own[k].count; ++t) {
                const ShadowTriangle *q = own[k].triangles + t;
                if (q->a >= ref->vert_count || q->b >= ref->vert_count || q->c >= ref->vert_count) continue;
                float u = (ref->verts[q->a].u + ref->verts[q->b].u + ref->verts[q->c].u) * (1.0f / 3.0f);
                float v = (ref->verts[q->a].v + ref->verts[q->b].v + ref->verts[q->c].v) * (1.0f / 3.0f);
                if (mat_at(sheet, ship_page_source[k].page, u, v) == MAT_BOARD) has_board = TRUE;
            }
        }
        ref_object[o].first = ref_scene_verts;
        for (UINT k = 0; k < 32 && k < lm_sets; ++k) for (UINT layer = 0; layer < 4; ++layer) {
            BOOL untex_bar = has_board && lb_baked_active && k + 1u == lm_sets;
            UINT sheet = (!untex_bar && k < SHIP_SLOTS && ship_page_source[k].known) ? track_page_slot(ship_page_source[k].name) : 0;
            for (UINT t = 0; (sheet || untex_bar) && own[k].triangles && own[k].count <= 4096 && t < own[k].count; ++t) {
                const ShadowTriangle *q = own[k].triangles + t;
                if (q->a >= ref->vert_count || q->b >= ref->vert_count || q->c >= ref->vert_count || ref_scene_verts + 3u > REF_SCENE_VERTS || tris >= REF_SCENE_VERTS || ref_object[o].count + 3u > 5000 || ref_scene_l[o * 32u + k].count > 1700) continue;
                const WORD id[3] = {q->a, q->b, q->c};
                UINT what = MAT_BOARD, role;
                float u = 0, v = 0;
                for (UINT j = 0; j < 3; ++j) { u += ref->verts[id[j]].u * (1.0f / 3.0f); v += ref->verts[id[j]].v * (1.0f / 3.0f); }
                if (untex_bar) {
                    /* Untextured glass side bars share the screen's mirror + clear coat (no paper grain) */
                    role = ref_role(p, MAT_BOARD, layer);
                    if (role == ROLE_GRAIN || role == ROLE_GRIT) role = ROLE_NONE;
                } else {
                    what = mat_at(sheet, ship_page_source[k].page, u, v);
                    role = what == MAT_BOARD || what == MAT_RUST ? ref_role(p, what, layer) : ROLE_NONE;
                }
                const BOOL scan = layer == 3 && !untex_bar && ref_screen_face(p, ref, k, u, v);
                if (scan) role = ROLE_SCAN;
                else if (!glass) continue;
                if (role == ROLE_NONE || ((role == ROLE_DENT || role == ROLE_BUMP) && (k >= SHIP_SLOTS || !ship_relief_ready(k)))) continue;
                RtVec3 w[3], mid = rv3(0, 0, 0);
                for (UINT j = 0; j < 3; ++j) { w[j] = rt_scn_world[ref->orig_offset + id[j]]; mid = rv3_add(mid, rv3_mul(w[j], 1.0f / 3.0f)); }
                RtVec3 n = rv3_norm(rv3_cross(rv3_sub(w[1], w[0]), rv3_sub(w[2], w[0])));
                if (rv3_dot(n, rv3_add(rv3_sub(lb_road_near(mid), mid), rv3(0, 650.0f, 0))) < 0) n = rv3_mul(n, -1.0f);
                float lean[2] = {0, 0};
                if (role == ROLE_DENT) { float uv[3][2]; for (UINT j = 0; j < 3; ++j) { uv[j][0] = ref->verts[id[j]].u; uv[j][1] = ref->verts[id[j]].v; } ref_relief_lean(w, (const float (*)[2])uv, n, lean); }
                WORD light = role == ROLE_GLINT ? rail_light_at(mid, n) : 0;
                if (role == ROLE_GLINT && !light) continue;
                UINT pic = 0;
                float best = 1e30f;
                for (UINT r = 0; r < ref_count; ++r) { RtVec3 d = rv3_sub(ref_at[r], mid); float d2 = rv3_dot(d, d); if (d2 < best) { best = d2; pic = r; } }
                ShadowList *l = ref_scene_l + o * 32u + k;
                WORD a = (WORD)ref_object[o].count;
                if (!l->count) l->triangles = ref_scene_t + tris;
                for (UINT j = 0; j < 3; ++j) {
                    RefScene *s = ref_scene + ref_scene_verts + j;
                    LitVertex *d = ref_scene_v + ref_scene_verts + j;
                    s->at = w[j]; s->n = n; s->pic = (WORD)pic; s->rough = (WORD)role; s->light = light;
                    s->straight = (lb_baked_active && what == MAT_BOARD && role == ROLE_MIRROR) ? 0.11f : ref_role_share(what, role);
                    s->rgb[0] = s->rgb[1] = s->rgb[2] = (lb_baked_active && what == MAT_BOARD ? 0.62f : REF_BOARD) * p->rt_board_gloss;
                    *d = ref->verts[id[j]];
                    d->reserved = ref_role_tag[role]; d->specular = 0;
                    if (role == ROLE_DENT || role == ROLE_BUMP) { UINT c8 = (UINT)((role == ROLE_DENT ? REF_RELIEF : REF_RELIEF / (1.0f - 0.5f * REF_RELIEF)) * 255.0f); /* even at middle height */ d->color = 0xff000000u | c8 << 16 | c8 << 8 | c8; d->u += lean[0]; d->v += lean[1]; }
                    if (role == ROLE_GRAIN || role == ROLE_GRIT) { d->color = 0xffffffffu; ref_grain_uv(w[j], n, mid, &d->u, &d->v); if (role == ROLE_GRIT) { d->u *= 2.7f; d->v *= 2.7f; } }
                    if (role == ROLE_SCAN) { d->color = 0xffffffffu; d->u = d->v = 0; ++ref_object[o].screens; } /* (its lines: ref_scan_lay) */
                }
                ref_scene_t[tris++] = (ShadowTriangle){(WORD)(a + 0), (WORD)(a + 1), (WORD)(a + 2), q->flags};
                ++l->count;
                ref_scene_verts += 3; ref_object[o].count += 3;
            }
        }
    }
    wo_render_event("scene_mirror_points", ref_scene_verts);
    UINT scans = 0;
    for (UINT o = 0; o < rt_scn_obj_count; ++o) scans += ref_object[o].screens;
    wo_render_event("scene_screen_points", scans);
    if (scans) ref_scan_lay(p);
    ref_screens_dump();
}
/* What the pictures are made in: two blocks of sixteen megabytes and more. A process of two
 * gigabytes that has been through a level has no such room in one piece; the addresses are
 * kept for it from the start, and are given memory only while they are used. */
#define REF_ROOM (18u << 20)
static BYTE *ref_room;
static void ref_reserve(void) { if (!ref_room) ref_room = (BYTE *)VirtualAlloc(0, 2u * REF_ROOM, MEM_RESERVE, PAGE_READWRITE); }
static BYTE *ref_block(UINT which, UINT bytes) {
    if (ref_room && bytes <= REF_ROOM) return (BYTE *)VirtualAlloc(ref_room + which * REF_ROOM, bytes, MEM_COMMIT, PAGE_READWRITE);
    return (BYTE *)rt_valloc(bytes);
}
static void ref_unblock(BYTE *block) {
    if (!block) return;
    if (ref_room && block >= ref_room && block < ref_room + 2u * REF_ROOM) VirtualFree(block, REF_ROOM, MEM_DECOMMIT);
    else VirtualFree(block, 0, MEM_RELEASE);
}
static BOOL ref_make(UINT size) {
    ref_size = size;
    ref_wide = size * REF_ACROSS;
    UINT rows = (ref_count + REF_ACROSS - 1u) / REF_ACROSS * size, high = 128;
    while (high < rows) high *= 2;
    ref_high = high;
    ref_raw = ref_block(0, ref_count * size * size * 4u);
    ref_pixels = ref_block(1, ref_wide * high * 4u);
    if (!ref_raw || !ref_pixels) wo_render_event("track_mirror_no_room", ref_count);
    if (ref_raw && ref_pixels) {
        work_run(ref_trace_row, 0, ref_count * size, 4);
        ref_expose(ref_follows);
        work_run(ref_soften_row, 0, ref_count * size, 8);
        work_run(ref_near_probe, 0, ref_count, 4);
        if (ui_hd_upload(ref_pixels, ref_wide, high, &ref_page)) { ref_handle = ref_page.handle; ref_device = *(void **)(game + 0xc8d10); }
        if (ref_handle) ref_rough_make(high);
        ui_hd_release(&ref_water);
        if (ref_handle && puddle_water()) {
            work_run(ref_water_row, 0, ref_count * size, 8);
            if (ui_hd_upload(ref_pixels, ref_wide, high, &ref_water)) water_handle = ref_water.handle;
        }
    }
    ref_unblock(ref_raw); ref_unblock(ref_pixels);
    ref_raw = ref_pixels = 0;
    return ref_handle != 0;
}
/* Which patches are lamps, boards or lit windows, and what picture each face of the track has. */
static void ref_collect_own(void) {
    rail_lights = 0;
    for (UINT i = 0; i < 1024; ++i) rail_place[i].known = FALSE;
    if (!ref_own) ref_own = (BYTE (*)[2])rt_valloc(LM_FACES * 2u);
    if (!ref_tile) ref_tile = (RefTile *)rt_valloc(SCENE_TRACK_MAX_FACES * sizeof(RefTile));
    for (UINT i = 0; ref_own && i < lm_face_count; ++i) {
        UINT slot;
        float uv[4][2];
        const LbSource *s = lb_valid ? lb_face_source(lm_faces + i, &slot, uv) : 0;
        ref_own[i][0] = !s || s->how == 2 || s->how == 4 ? 0 : (s->how == 0 ? 1 : (s->how == 1 ? 2 : 3));
        ref_own[i][1] = s ? s->lo : 0;
    }
    for (UINT f = 0; ref_tile && f < rt_ctx.face_count && f < SCENE_TRACK_MAX_FACES; ++f) {
        UINT slot = SHIP_SLOTS;
        ref_tile[f].slot = lb_valid && lb_tile(rt_ctx.faces + f * 20, &slot, ref_tile[f].uv) ? (BYTE)slot : 255;
        /* A rail is what is listed as one: the metal beside the road. A curb is not. */
        ref_face[f].rail = FALSE; ref_face[f].light = 0;
        if (ref_tile[f].slot < SHIP_SLOTS && !((rt_ctx.faces + f * 20)[15] & 1) && ship_page_source[slot].known) {
            float u = 0, v = 0;
            for (UINT k = 0; k < 4; ++k) { u += 0.25f * ref_tile[f].uv[k][0]; v += 0.25f * ref_tile[f].uv[k][1]; }
            ref_face[f].rail = mat_at(track_page_slot(ship_page_source[slot].name), ship_page_source[slot].page, u, v) == MAT_RAIL;
            if (ref_face[f].rail) { /* the lamps it sees */
                const BYTE *t = rt_ctx.faces + f * 20;
                RtVec3 mid = rv3(0, 0, 0);
                for (UINT k = 0; k < 4; ++k) mid = rv3_add(mid, rv3_mul(rt_tr_verts[((const WORD *)t)[k]], 0.25f));
                ref_face[f].light = rail_light_at(mid, track_face_normal(t));
            }
        }
    }
}
/* After the scenery is lit (scene_lightmap.c), while what it came to is still at hand. */
static void ref_bake(const SceneTrackProfile *p) {
    ref_forget();
    if ((p->rt_track_wet <= 0 && p->rt_track_dry <= 0) || p->rt_track_metal <= 0 || !distance_active || !*(void **)(game + 0xc8d10) || !ref_pools()) return;
    ref_profile = p;
    ref_skyless = !backdrop_count;
    ref_fine_from = p->rt_track_wet > 0.1f ? REF_FINE_WET : REF_FINE_DRY;
    for (UINT f = 0; f < SCENE_TRACK_MAX_FACES; ++f) ref_holes[f] = 0;
    cloud_bake(p);
    if (!ref_hang()) { ref_count = 0; return; }
    ref_lit = (int *)rt_valloc(RT_MAX_TRIS * sizeof(int));
    if (ref_lit) {
        BOOL need[32];
        for (UINT s = 0; s < 32; ++s) need[s] = backdrop_lists && s <= *(const WORD *)(game + 0xc8620) && backdrop_lists[s].count;
        for (UINT t = 0; t < rt_tri_count; ++t) {
            const RtTriSource *s = rt_tri_source + t;
            ref_lit[t] = -1;
            if (s->face != 0xffffffffu) continue;
            if (s->slot < 32) need[s->slot] = TRUE;
            if (!lm_lit || s->object >= rt_scn_obj_count) continue;
            for (UINT f = lm_object[s->object].face; f < lm_object[s->object].face + lm_object[s->object].faces; ++f) {
                UINT met = 0;
                const LmFace *l = lm_faces + f;
                for (UINT k = 0; k < l->corners; ++k) met += l->v[k] == s->a || l->v[k] == s->b || l->v[k] == s->c;
                if (met == 3 && l->slot == s->slot) { ref_lit[t] = (int)f; break; }
            }
        }
        for (UINT s = 0; s < 32; ++s) {
            float rgb[3];
            ref_sheet[s] = 0;
            if (need[s] && s < SHIP_SLOTS && ship_page_source[s].known) {
                ref_sheet[s] = hd_native_page(ship_page_source[s].name, ship_page_source[s].page, ship_page_source[s].pages, 256);
                ship_page_colour(s, 0, 0, rgb);
            }
        }
        for (UINT i = 0; i < 256; ++i) ref_square[i] = (float)(i * i) * (REF_BRIGHT / 65025.0f);
        for (UINT i = 0; i < 2048; ++i) ref_encoded[i] = (BYTE)(light_pow((float)i / 2047.0f, 2.0f / 2.2f) * REF_HEADROOM * 255.0f + 0.5f);
        ref_exposure = p->rt_track_expose;
        ref_dry = light_clamp(1.0f - 2.0f * ref_wetness(p->rt_track_wet), 0, 1) * light_clamp((p->rt_track_dry - 0.6f) * 2.5f, 0, 1);
        ref_black = 0.014f + (0.10f - 0.075f * ref_dry) * (1.0f - ref_wetness(p->rt_track_wet));
        ref_collect_own();
        ref_radial = 0.02f + 0.20f * p->rt_track_rough; ref_round = 0.004f + 0.016f * p->rt_track_rough + 0.028f * ref_dry; /* (dry, it is wider as well) */
        work_run(ref_sky_row, 0, REF_SKY_TALL, 1);
        ui_hd_release(&ref_spare);
        ref_spare = ref_page; ref_spare_serial = ui_present_serial;
        rt_zero(&ref_page, sizeof(ref_page));
        if (!ref_make(128) && ref_count) ref_make(64); /* (at twice the first they are 64 MB, and the pages of some tracks have no room left) */
        ref_scene_collect(p);
        for (UINT s = 0; s < 32; ++s) if (ref_sheet[s]) { VirtualFree(ref_sheet[s], 0, MEM_RELEASE); ref_sheet[s] = 0; }
        VirtualFree(ref_lit, 0, MEM_RELEASE);
    }
    ref_lit = 0;
    wo_render_event("track_mirror_pictures", ref_handle ? ref_count : 0);
}
/* --- In a frame --- */
static float ref_wave[3];
static BOOL ref_frame(void) { /* once a section */
    if (!ref_handle || !ref_profile) return FALSE;
    if (*(void **)(game + 0xc8d10) != ref_device) { wo_render_event("rt_invalid_ref_device", 1); ref_forget(); rt_baked_valid = FALSE; return FALSE; }
    if (ref_skyless && backdrop_count) { wo_render_event("rt_invalid_ref_skyless", 1); rt_baked_valid = FALSE; return FALSE; }
    if (ref_spare.surface && ui_present_serial - ref_spare_serial > 4u) ui_hd_release(&ref_spare);
    if (ui_present_serial - cloud_spare_serial > 4u && cloud_spare.surface) ui_hd_release(&cloud_spare);
    float t = (float)ship_trail_clock;
    ref_wave[0] = rt_fmod1(t * 0.37f); ref_wave[1] = rt_fmod1(t * 0.53f); ref_wave[2] = rt_fmod1(t * 0.91f);
    return TRUE;
}
/* The road's water moves a little, so what is mirrored in it does. */
static __inline__ float ref_swing(float x) { /* a wave of period 1, near enough a sine */
    x -= (float)(int)x;
    if (x < 0) x += 1.0f;
    float u = x * 4.0f - 2.0f;
    return u * (2.0f - rt_fabs(u));
}
static __inline__ RtVec3 ref_rippled(RtVec3 p, RtVec3 n, float k) {
    float a = ref_swing(p.x * 0.00097f + p.z * 0.00037f + ref_wave[0]), b = ref_swing(p.z * 0.00124f - p.x * 0.00049f + ref_wave[1]), c = ref_swing((p.x + p.z) * 0.00275f + ref_wave[2]);
    return rv3(n.x + k * (0.010f * a + 0.006f * c), n.y, n.z + k * (0.010f * b + 0.006f * c));
}
static __inline__ void ref_uv(UINT p, RtVec3 at, RtVec3 r, float *u, float *v) {
    float a, b;
    ref_place(r, &a, &b);
    float x = light_clamp((a + 1.0f) * 0.5f * (float)REF_NEAR_CELLS - 0.5f, 0, (float)(REF_NEAR_CELLS - 1u) - 0.01f);
    float y = light_clamp((b + 1.0f) * 0.5f * (float)REF_NEAR_CELLS - 0.5f, 0, (float)(REF_NEAR_CELLS - 1u) - 0.01f);
    UINT ix = (UINT)x, iy = (UINT)y;
    float fx = x - (float)ix, fy = y - (float)iy;
    const float *c = ref_near[p] + iy * REF_NEAR_CELLS + ix;
    float near_by = (c[0] * (1 - fx) + c[1] * fx) * (1 - fy) + (c[REF_NEAR_CELLS] * (1 - fx) + c[REF_NEAR_CELLS + 1u] * fx) * fy;
    if (near_by > 1e-6f) { /* from the picture's place to where the ray ends up */
        RtVec3 q = rv3_add(r, rv3_mul(rv3_sub(at, ref_at[p]), near_by));
        r = track_unit(q);
        ref_place(r, &a, &b);
    }
    float edge = 1.0f - 2.0f / (float)ref_size, r2 = a * a + b * b;
    if (r2 > edge * edge) { float k = edge * track_rsqrt(r2); a *= k; b *= k; }
    *u = ((float)(p % REF_ACROSS) + (a + 1.0f) * 0.5f) * ((float)ref_size / (float)ref_wide);
    *v = ((float)(p / REF_ACROSS) + (b + 1.0f) * 0.5f) * (float)ref_size / (float)ref_high;
}
/* What of the water stays where it is as steep as that (the normal's height): all of it on the
 * level, and none, for it runs off, from 16 degrees on. */
static float ref_mirrored(float share);
static float ref_stays(float up) {
    if (up < 0.95f) return 0;
    return 1.0f - light_smoothstep(0.035f, 0.28f, light_sqrt(up < 1.0f ? 2.0f * (1.0f - up) : 0));
}
/* A rail: painted metal beside the road, rough. Nothing of the rain stays on it. */
#define REF_RAIL_FROM 16000.0f
#define REF_RAIL_FAR 34000.0f
/* A place on the smaller page, where a picture is kept a texel further from the next. */
static void ref_rough_uv(UINT p, RtVec3 at, RtVec3 r, float *u, float *v) {
    ref_uv(p, at, r, u, v);
    float cu = ((float)(p % REF_ACROSS) + 0.5f) / (float)REF_ACROSS, cv = ((float)(p / REF_ACROSS) + 0.5f) * (float)ref_size / (float)ref_high, half_u = 0.5f / (float)REF_ACROSS, half_v = 0.5f * (float)ref_size / (float)ref_high;
    float a = (*u - cu) / half_u, b = (*v - cv) / half_v, r2 = a * a + b * b, k = r2 > 0.90f * 0.90f ? 0.90f * track_rsqrt(r2) : 1.0f;
    *u = cu + a * k * half_u; *v = (cv + b * k * half_v) * (float)ref_high / (float)ref_size * (float)REF_ROUGH_SIZE / (float)ref_rough_tall;
}
/* How much of it rough metal shows, as it multiplies its picture: nearly all, and all along it. */
static float ref_rail_share(float graze, float dist) {
    float k = ref_profile->rt_track_rails * (0.42f + 0.50f * graze * graze * graze) * (1.0f - light_smoothstep(REF_RAIL_FROM, REF_RAIL_FAR, dist));
    return light_clamp(ref_mirrored(light_clamp(k, 0, 1)) * (REF_ROUGH_SHOWN / REF_RANGE_SHOWN) * 255.0f * track_metal_share, 0, 255.0f);
}
static void ref_rail(RefPoint *o, RtVec3 at, RtVec3 n, const RefFace *f) {
    RtVec3 away = rv3_sub(at, track_eye);
    float d2 = rv3_dot(away, away), near_by = track_rsqrt(d2 > 1.0f ? d2 : 1.0f);
    RtVec3 look = rv3_mul(away, near_by);
    float facing = -rv3_dot(look, n);
    if (facing < 0.03f) { n = track_unit(rv3_add(n, rv3_mul(look, -(0.03f - facing)))); facing = 0.03f; }
    rt_zero(o, sizeof(*o));
    /* One picture to a face: between two its points would lie all over the page. */
    ref_rough_uv((UINT)(f->second ? f->b : f->a), at, rv3_add(look, rv3_mul(n, 2.0f * facing)), o->u, o->v);
    o->c[0] = ref_rail_share(1.0f - facing, d2 * near_by);
    o->dull = 1.0f;
    rail_glint(f->light, n, look, ref_profile->rt_track_rails * track_metal_share * (1.0f - light_smoothstep(REF_RAIL_FROM, REF_RAIL_FAR, d2 * near_by)), o->glint);
    /* It is laid on the rail's own paint, which has its colour already: of the lamp's, some. */
    float white = (o->glint[0] + o->glint[1] + o->glint[2]) * (1.0f / 3.0f);
    for (UINT q = 0; q < 3; ++q) o->glint[q] = 0.90f * (white + (o->glint[q] - white) * 0.40f);
}
/* One point's share in its face's layers. `w`: how far it is the second picture's; `rain`:
 * how far out in the weather; both: does its face show both pictures? */
#ifndef REF_ONE_NEAR
#define REF_ONE_NEAR 20000.0f  /* from here to there a face comes to one picture, */
#define REF_ONE_FAR 30000.0f
#endif
#define REF_FINE 12000.0f      /* and in this, from ref_fine_from, the clouds and its material to what they are on the whole */
#define REF_DRY_SHARE 0.92f
static float ref_textured(float dry) { return dry > 0.42f ? (dry - 0.42f) * (1.0f / 0.58f) : 0; } /* dry enough for its material to be seen in its shine */
/* Looked at along, what a dry road is made of and how dark it is painted matters less and
 * less: asphalt seen from low down throws a lamp back as a pale, soft streak, and from above
 * next to nothing. So it is on a track that is dry (rt_track_dry 1; below 0.6 none of it). */
#define DRY_OPEN 0.60f  /* of what its material keeps back: the rest is seen as its grain, */
#define DRY_MADE_UP 0.42f /* and made up for, so it is as bright as a whole */
#define DRY_CLEAR 0.75f /* and of what the clouds do */
static float ref_open(float facing, float up, float own) { return ref_dry <= 0 ? 0 : ref_dry * light_smoothstep(0.50f, 0.92f, 1.0f - facing) * light_smoothstep(0.45f, 0.85f, up) * ref_textured(own); } /* (the road; not its walls, nor what is over it) */
/* The share of light that is thrown back, by how much along it is looked at: next to nothing
 * of it from above, nearly all along it. Standing water and ice are smooth; what is damp, and
 * still more what is dry, is rough, and throws back little even along it. */
static float ref_share(float graze, float track_wet, float wet, float dry) {
    float g2 = graze * graze, g5 = g2 * g2 * graze, rains = light_smoothstep(0.40f, 1.0f, track_wet);
    float damp = 0.016f + 0.38f * g5, stands = light_clamp(0.030f + 1.10f * g5, 0, 0.72f), water = damp + (stands - damp) * rains;
    float own = dry * (0.035f + 0.22f * g5);
    own += (dry * (0.020f + 0.46f * g2 * graze) - own) * ref_dry;
    return own + (water - own) * wet;
}
/* As it multiplies a picture that holds REF_RANGE and is shown as the screen is. */
static float ref_mirrored(float share) {
    static float table[258]; /* to a share of 1 */
    if (table[256] == 0) for (UINT i = 0; i < 258; ++i) {
        float x = (float)i * (REF_RANGE / 256.0f);
        table[i] = x < 1.0f ? light_pow(x, 1.0f / 2.2f) : light_sqrt(x);
    }
    if (share < 1.0f / 256.0f) { float x = light_clamp(share, 0, 1) * 256.0f; return table[1] * light_sqrt(x); } /* steep there */
    float at = light_clamp(share, 0, 1) * 256.0f;
    UINT i = (UINT)at;
    return table[i] + (table[i + 1u] - table[i]) * (at - (float)i);
}
static void ref_point(RefPoint *o, RtVec3 at, RtVec3 n, const RefFace *f, float w, float rain, float level, BOOL both, BOOL moves) {
    if (f->rail) { ref_rail(o, at, n, f); return; }
    RtVec3 away = rv3_sub(at, track_eye);
    float d2 = rv3_dot(away, away), near_by = track_rsqrt(d2 > 1.0f ? d2 : 1.0f), dist = 1.0f / near_by;
    RtVec3 look = rv3_mul(away, near_by);
    const SceneTrackProfile *p = ref_profile;
    /* On a slope water runs off; ice stays. */
    float frozen = p->rt_track_ice, stays = level + (1.0f - level) * frozen, wet = ref_wetness(p->rt_track_wet * rain) * stays;
    if (moves && p->rt_track_ripple > 0 && wet > 0 && dist < 8000.0f) n = ref_rippled(at, n, p->rt_track_ripple * 0.1f * wet * (1.0f - light_smoothstep(3500.0f, 8000.0f, dist))); /* (a tenth: Bruno's choice, 2026-12-04) */
    n = track_unit(n);
    float facing = -rv3_dot(look, n);
    if (facing < 0.015f) { n = track_unit(rv3_add(n, rv3_mul(look, -(0.015f - facing)))); facing = 0.015f; }
    RtVec3 r = rv3_add(look, rv3_mul(n, 2.0f * facing));
    float k = ref_share(1.0f - facing, p->rt_track_wet, wet, p->rt_track_dry);
    float fine_near = lb_baked_active ? 12000.0f : ref_fine_from, fine_far = lb_baked_active ? 20000.0f : (ref_fine_from + REF_FINE);
    float one_near = lb_baked_active ? 10000.0f : REF_ONE_NEAR, one_far = lb_baked_active ? 16000.0f : REF_ONE_FAR;
    float fine = 1.0f - light_smoothstep(fine_near, fine_far, dist), own = 1.0f - REF_DRY_SHARE * wet, open = ref_open(facing, n.y, own), dull = own * (1.0f - DRY_OPEN * open), shown = dull * ref_textured(own) * fine, clouds = 1.0f - DRY_CLEAR * open;
    k = ref_mirrored(k) * (1.0f - (1.0f - fine) * clouds * cloud_keeps) * (1.0f - (dull - shown) * (1.0f - f->gloss)) * (1.0f + DRY_MADE_UP * open) * track_metal_share * (255.0f / REF_HEADROOM);
    float second = f->second ? 1.0f - w : w;
    second *= 1.0f - light_smoothstep(one_near, one_far, dist);
    for (UINT i = 0; i < 2; ++i) {
        o->c[i] = light_clamp(k * (i ? second : 1.0f - second), 0, 255.0f);
        if (!i || both) ref_uv((UINT)(i != f->second ? f->b : f->a), at, r, o->u + i, o->v + i); else o->u[1] = o->v[1] = 0;
    }
    o->tint = frozen * wet;
    /* The clouds lie over the world, on a wall along it. */
    o->cu = (f->axis == 0 ? at.z : at.x) * (1.0f / CLOUD_SPAN);
    o->cv = (f->axis == 1 ? at.z : at.y * 2.0f) * (1.0f / CLOUD_SPAN);
    o->mask = fine * clouds; o->dull = shown;
    float damp = p->rt_track_wet > 0 ? light_clamp(rain * stays, 0, 1) : 0;
    o->damp = damp * fine; o->rest = damp * (1.0f - fine) * cloud_darkens;
}
/* Which layers a face has, as track_plan says. One with holes in it may not shine: what is
 * behind it shows there; nor one that turns its back. */
static BYTE ref_layers(UINT face, UINT slot, const LitVertex *quad) {
    RefFace *r = ref_face + face;
    if (!r->shiny) return 0;
    if (!ref_holes[face]) {
        float lo[2] = {1, 1}, hi[2] = {0, 0};
        for (UINT k = 0; k < 4; ++k) {
            if (quad[k].u < lo[0]) lo[0] = quad[k].u;
            if (quad[k].u > hi[0]) hi[0] = quad[k].u;
            if (quad[k].v < lo[1]) lo[1] = quad[k].v;
            if (quad[k].v > hi[1]) hi[1] = quad[k].v;
        }
        ref_holes[face] = ship_page_holes(slot, lo[0], lo[1], hi[0], hi[1]) ? 2 : 1;
        r->gloss = mat_mean_gloss(slot, lo, hi);
        for (UINT k = 0; k < 4; ++k) r->level[k] = ref_stays(track_normal[face][k].y);
    }
    if (ref_holes[face] != 1) return 0;
    const BYTE *t = rt_baked_track_ptr + face * 20;
    RtVec3 n = track_face_normal(t);
    const float wet_track = ref_profile->rt_track_wet;
    float nearest = 1e30f;
    BOOL seen = FALSE, dry = FALSE, rained = FALSE;
    for (UINT k = 0; k < 4; ++k) {
        RtVec3 d = rv3_sub(track_eye, rt_tr_verts[((const WORD *)t)[k]]);
        float d2 = rv3_dot(d, d);
        if (rv3_dot(d, n) > 0) seen = TRUE;
        if (d2 < nearest) nearest = d2;
        float stays = r->level[k] + (1.0f - r->level[k]) * ref_profile->rt_track_ice;
        if (1.0f - REF_DRY_SHARE * ref_wetness(wet_track * r->rain[k]) * stays > 0.425f) dry = TRUE;
        if (r->rain[k] * stays > 0.01f) rained = TRUE;
    }
    if (!seen) return 0;
    float reach = light_sqrt(nearest);
    if (r->rail) return rough_handle && ref_profile->rt_track_rails > 0 && reach < REF_RAIL_FAR ? 64 : 0;
    BYTE has = 1;
    float one_far = lb_baked_active ? 16000.0f : REF_ONE_FAR;
    float fine_far = lb_baked_active ? 20000.0f : (ref_fine_from + REF_FINE);
    if (reach < one_far && (r->w[0] > 0 || r->w[1] > 0 || r->w[2] > 0 || r->w[3] > 0) && (r->w[0] < 1 || r->w[1] < 1 || r->w[2] < 1 || r->w[3] < 1)) has |= 2;
    if (reach < fine_far) {
        has |= 4;
        if (dry) has |= 8;
        if (rained && wet_track > 0) has |= 16;
    }
    return has;
}
static void ref_scene_draw(UINT o, int before) {
    if (!ref_scene_verts || o >= rt_scn_obj_count || !ref_object[o].count || !track_metal_begin()) return;
    BOOL mirrors = track_metal_ready && ref_frame();
    if (!ref_scene_verts) return; /* (made anew: ref_frame) */
    RtVec3 gone = rv3_sub(track_object_at[o], track_eye);
    int at = *(int *)(game + 0x53f19c);
    if (at < 1 || at + 1 > 4096) return;
    float scene_far = lb_baked_active ? 42000.0f : REF_SCENE_FAR;
    if (light_sqrt(rv3_dot(gone, gone)) - track_object_size[o] > scene_far || !track_metal_seen(track_object_at[o], track_object_size[o], scene_far)) mirrors = FALSE;
    if (!mirrors && !ref_object[o].lamps && !ref_object[o].screens) return;
    UINT shown = 0;
    if (ref_object[o].screens) { /* its screens' brightness, every frame (and at any distance: their lines are of them) */
        const DWORD c = scan_colour(screen_brightness(ref_profile));
        for (UINT i = ref_object[o].first; i < ref_object[o].first + ref_object[o].count; ++i) if (ref_scene[i].rough == ROLE_SCAN) ref_scene_v[i].color = 0xff000000u | c * 0x010101u;
    }
    /* The far ones in turn. */
    float gone_by = light_sqrt(rv3_dot(gone, gone)) - track_object_size[o];
    UINT period = gone_by < 9000.0f ? 1u : (gone_by < 22000.0f ? 3u : 8u);
    if (mirrors && period > 1 && ref_object[o].serial && ui_present_serial + 1u - ref_object[o].serial <= period && (ui_present_serial + o) % period) {
        shown = ref_object[o].shown;
        goto queue;
    }
    float all = ref_profile->rt_scene_gloss * track_metal_share * (255.0f / REF_HEADROOM) * REF_RANGE_SHOWN;
    for (UINT i = ref_object[o].first; i < ref_object[o].first + ref_object[o].count; ++i) {
        const RefScene *s = ref_scene + i;
        LitVertex *v = ref_scene_v + i;
        if (s->pic == REF_LAMP) { ++shown; continue; }
        if (s->rough == ROLE_GRAIN || s->rough == ROLE_GRIT || s->rough == ROLE_DENT || s->rough == ROLE_BUMP || s->rough == ROLE_SCAN) { ++shown; continue; } /* (a grain is as it is; a screen's lines, as above) */
        if (!mirrors) { v->color = 0xff000000u; continue; }
        if (s->rough == 4) { /* the streaks in a clear coat: where the mirrored ray goes says which of them */
            RtVec3 to = rv3_sub(s->at, track_eye);
            float dd = rv3_dot(to, to), rr = track_rsqrt(dd > 1.0f ? dd : 1.0f), f2;
            to = rv3_mul(to, rr);
            f2 = -rv3_dot(to, s->n);
            if (f2 < 0) f2 = 0;
            RtVec3 thrown = rv3_add(to, rv3_mul(s->n, 2.0f * f2)), side = rt_fabs(s->n.y) > 0.95f ? rv3(1, 0, 0) : rv3_norm(rv3_cross(rv3(0, 1, 0), s->n));
            v->u = rv3_dot(thrown, side) * 0.80f; v->v = thrown.y * 0.80f;
            float coat_night = lb_baked_active ? 0.85f : (ref_profile->rt_mode == SCENE_RT_NIGHT_LOCAL ? 0.40f : 1.0f);
            float k = 255.0f * REF_COAT * ref_profile->rt_board_gloss * track_metal_share * coat_night * (0.55f + 0.45f * (1.0f - f2) * (1.0f - f2)) * light_smoothstep(0, 0.10f, f2) * (1.0f - light_smoothstep(9000.0f, 24000.0f, dd * rr));
            DWORD c = (DWORD)light_clamp(k, 0, 255.0f);
            v->color = 0xff000000u | c << 16 | c << 8 | c;
            if (c > 7u) ++shown;
            continue;
        }
        RtVec3 away = rv3_sub(s->at, track_eye);
        float d2 = rv3_dot(away, away), near_by = track_rsqrt(d2 > 1.0f ? d2 : 1.0f);
        RtVec3 look = rv3_mul(away, near_by);
        float facing = -rv3_dot(look, s->n), far_off = light_smoothstep(0.55f * scene_far, scene_far, d2 * near_by);
        if (facing < 0) facing = 0;
        if (s->rough == 2) {
            float lit[3];
            rail_glint(s->light, s->n, look, s->straight * ref_profile->rt_track_rails * track_metal_share * (1.0f - light_smoothstep(REF_RAIL_FROM, REF_RAIL_FAR, d2 * near_by)), lit);
            v->color = track_colour(lit);
            for (UINT q = 0; q < 3; ++q) lit[q] *= RAIL_BARE;
            v->specular = game[0x519290] ? 0 : track_colour(lit) & 0xffffffu; /* (as a hull's: not in a screen fade) */
            if (v->color & 0xf0f0f0u) ++shown;
            continue;
        }
        if (s->rough) {
            DWORD g = (DWORD)(s->straight * ref_rail_share(1.0f - facing, d2 * near_by)) & 255u;
            ref_rough_uv(s->pic, s->at, rv3_add(look, rv3_mul(s->n, 2.0f * facing)), &v->u, &v->v);
            v->color = 0xff000000u | g << 16 | g << 8 | g;
            if (g > 7u) ++shown;
            continue;
        }
        float graze = 1.0f - facing, k = all * (1.0f - far_off) * (s->straight + (1.0f - s->straight) * graze * graze * graze) * light_smoothstep(0, 0.06f, facing);
        ref_uv(s->pic, s->at, rv3_add(look, rv3_mul(s->n, 2.0f * facing)), &v->u, &v->v);
        v->color = 0xff000000u | (DWORD)light_clamp(s->rgb[0] * k, 0, 255.0f) << 16 | (DWORD)light_clamp(s->rgb[1] * k, 0, 255.0f) << 8 | (DWORD)light_clamp(s->rgb[2] * k, 0, 255.0f);
        if ((v->color & 0xf8f8f8u)) ++shown; /* (no more than nothing is not drawn) */
    }
    ref_object[o].shown = shown; ref_object[o].serial = mirrors ? ui_present_serial + 1u : 0;
queue:
    if (!shown) return;
    BYTE *extra = render_entries + at * 96;
    copy(extra, render_entries + before * 96, 96);
    *(UINT *)(extra + 0x40) = 0;
    *(const LitVertex **)(extra + 0x48) = ref_scene_v + ref_object[o].first;
    *(UINT *)(extra + 0x4c) = ref_object[o].count;
    *(const ShadowList **)(extra + 0x50) = ref_scene_l + o * 32u;
    *(int *)(game + 0x53f19c) = at + 1;
}
