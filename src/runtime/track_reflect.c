/* What a wet road mirrors. Along the track, at every other joint of its sections, hangs a
 * picture of everything above the road there, traced when the level loads: its scenery as
 * it is lit, its lamps and boards, its sky. A road face lies between two of them and shows
 * both, the one giving way to the other along it, each from where the mirrored ray leaves
 * the road. So the picture slides as the eye moves, the way a real one does, and it is
 * there from the first frame to the last of the road that can be seen: a mirror is
 * strongest far off, where it is looked at along, and nothing about it arrives. */
#define REF_SIZE 128u        /* a picture */
#define REF_WIDE 2048u
#define REF_ACROSS (REF_WIDE / REF_SIZE)
#define REF_MOST 256u
#define REF_RIM 1.16f        /* the horizon lies at 1 in it: a little of what is below it too */
#define REF_REACH 90000.0f
#define REF_NEAR_CELLS 16u
#define REF_HEADROOM 0.66f   /* of full, to leave room for lamps */
#define REF_SKY_WIDE 256u
#define REF_SKY_TALL 64u
static RtVec3 ref_at[REF_MOST];
static UINT ref_count, ref_high;
static float (*ref_near)[REF_NEAR_CELLS * REF_NEAR_CELLS]; /* 1 / how far, eased */
static BYTE *ref_raw, *ref_pixels;
static UiHdPage ref_page, ref_spare;
static DWORD ref_spare_serial;
static void *ref_device;
static BYTE *ref_sheet[32];   /* the pages, while the pictures are made */
static float (*ref_sky)[3];   /* round it and up it, as shown */
static int *ref_lit;          /* each triangle's face in scene_lightmap.c, or -1 */
static const SceneTrackProfile *ref_profile;
static BOOL ref_skyless;      /* made before a sky had been drawn: made again once it has */
static float ref_radial, ref_round;

static void ref_forget(void) { ref_handle = 0; ref_count = 0; }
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
    static WORD follows[REF_MOST];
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
                if (g != REF_MOST) follows[g] = (WORD)made;
                g = made; parts[g] = 0; follows[g] = (WORD)g;
                RtVec3 at = before[s] != TRACK_NO_SECTION ? rv3_mul(rv3_add(centre[s], centre[before[s]]), 0.5f) : centre[s];
                ref_at[g] = rv3_add(at, rv3(0, 300.0f, 0));
            }
            group[s] = (WORD)g; part[s] = parts[g]++;
            s = next[s];
        }
        follows[g] = group[s] != 0xffff && (group[s] >= first || part[s] == 0) ? group[s] : (WORD)g;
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
    for (UINT f = 0; f < faces; ++f) ref_face[f].wet = FALSE;
    for (UINT s = 0; s < count; ++s) {
        UINT first = *(const WORD *)(sections + s * 156 + 0x8e), n = *(const WORD *)(sections + s * 156 + 0x90), g = group[s];
        for (UINT f = first; f < first + n && f < faces; ++f) {
            const BYTE *face = rt_ctx.faces + f * 20;
            RefFace *r = ref_face + f;
            r->a = (WORD)g; r->b = follows[g];
            r->wet = *(const SHORT *)(face + 10) < -1900; /* it looks up */
            for (UINT k = 0; k < 4; ++k) {
                UINT v = ((const WORD *)face)[k], other = v < vertices ? (owner[v][0] == s ? owner[v][1] : owner[v][0]) : TRACK_NO_SECTION;
                float at = (float)part[s] + (other == TRACK_NO_SECTION ? 0.5f : (other == next[s] ? 1.0f : 0.0f));
                r->w[k] = light_clamp(at / (float)parts[g], 0, 1);
            }
        }
    }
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
            for (UINT c = 0; c < 3; ++c) out[c] += (disc * (night > 0 ? 0.9f : 1.3f) + glow * glow * (night > 0 ? 0.10f : 0.34f)) * (night > 0 ? moon[c] : day[c]);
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
/* --- What a ray finds, as it is shown --- */
static void ref_look(RtVec3 o, RtVec3 d, float *rgb, float *near_by) {
    float t; int tri;
    if (!rt_bvh_closest(o, d, 40.0f, REF_REACH, &t, &tri)) { ref_sky_at(d, rgb); *near_by = 0; return; }
    *near_by = 1.0f / (t > 200.0f ? t : 200.0f);
    const RtTriSource *s = rt_tri_source + tri;
    RtVec3 at = rv3_add(o, rv3_mul(d, t));
    if (s->face != 0xffffffffu) {
        DWORD c = rt_track_colors[s->face * RT_GRID_VERTS + 12];
        for (UINT q = 0; q < 3; ++q) rgb[q] = 0.34f * (float)((c >> (16 - q * 8)) & 255) / 255.0f;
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
    if (s->slot < 32 && ref_sheet[s->slot]) {
        const BYTE *c = ref_sheet[s->slot] + ((UINT)(light_clamp(x, 0, 0.9999f) * 256.0f) * 256u + (UINT)(light_clamp(u, 0, 0.9999f) * 256.0f)) * 4u;
        float far_off = light_smoothstep(2500.0f, 9000.0f, t);
        for (UINT q = 0; q < 3; ++q) picture[q] = (float)c[2 - q] / 255.0f;
        if (far_off > 0 && ship_page_colour(s->slot, u, x, small)) /* farther than it has detail for */
            for (UINT q = 0; q < 3; ++q) picture[q] += (light_sqrt(small[q]) - picture[q]) * far_off;
    }
    BOOL lamp = ref->is_sign || (rt_scn_emissive[ref->orig_offset + s->a] && rt_scn_emissive[ref->orig_offset + s->b] && rt_scn_emissive[ref->orig_offset + s->c]);
    const float *lit = 0;
    int lf = ref_lit ? ref_lit[tri] : -1;
    if (lf >= 0) {
        const LmFace *f = lm_faces + lf;
        float part[4] = {0, 0, 0, 0};
        for (UINT k = 0; k < f->corners; ++k) part[k] = f->v[k] == s->a ? b0 : (f->v[k] == s->b ? b1 : (f->v[k] == s->c ? b2 : 0));
        float fs = part[1] + part[3], ft = part[2] + part[3];
        UINT px = (UINT)(light_clamp(fs, 0, 1) * (float)(f->w - 1u) + 0.5f), py = (UINT)(light_clamp(ft, 0, 1) * (float)(f->h - 1u) + 0.5f);
        lit = lm_lit + ((UINT)f->at + py * f->w + px) * 3u;
        lamp = FALSE;
    }
    for (UINT q = 0; q < 3; ++q) {
        float c = lit ? lit[q] : ((float)((v[0]->color >> (16 - q * 8)) & 255) * b0 + (float)((v[1]->color >> (16 - q * 8)) & 255) * b1 + (float)((v[2]->color >> (16 - q * 8)) & 255) * b2) / 255.0f;
        rgb[q] = picture[q] * c * (lamp ? 1.50f : 1.15f);
    }
}
static void ref_trace_row(UINT i, void *arg) {
    (void)arg;
    UINT p = i / REF_SIZE, y = i % REF_SIZE;
    for (UINT x = 0; x < REF_SIZE; ++x) {
        float a = ((float)x + 0.5f) * (2.0f / (float)REF_SIZE) - 1.0f, b = ((float)y + 0.5f) * (2.0f / (float)REF_SIZE) - 1.0f, rgb[3], near_by;
        BYTE *out = ref_raw + (i * REF_SIZE + x) * 4u;
        if (a * a + b * b > 1.06f) { out[0] = out[1] = out[2] = out[3] = 0; continue; }
        ref_look(ref_at[p], ref_direction(a, b), rgb, &near_by);
        for (UINT q = 0; q < 3; ++q) out[q] = (BYTE)(light_clamp(rgb[q] * REF_HEADROOM, 0, 1) * 255.0f + 0.5f);
        out[3] = (BYTE)(light_clamp(near_by * 12000.0f, 0, 1) * 255.0f); /* 255: 12000 or nearer; eased below */
    }
}
static void ref_raw_at(UINT p, float a, float b, float *sum, float weight) {
    float r2 = a * a + b * b;
    if (r2 > 0.98f) { float k = light_sqrt(0.98f / r2); a *= k; b *= k; }
    float x = light_clamp((a + 1.0f) * 0.5f * (float)REF_SIZE - 0.5f, 0, (float)(REF_SIZE - 1u) - 0.01f), y = light_clamp((b + 1.0f) * 0.5f * (float)REF_SIZE - 0.5f, 0, (float)(REF_SIZE - 1u) - 0.01f);
    UINT ix = (UINT)x, iy = (UINT)y;
    float fx = x - (float)ix, fy = y - (float)iy;
    const BYTE *c = ref_raw + ((p * REF_SIZE + iy) * REF_SIZE + ix) * 4u;
    for (UINT q = 0; q < 3; ++q)
        sum[q] += weight * (((float)c[q] * (1 - fx) + (float)c[4 + q] * fx) * (1 - fy) + ((float)c[REF_SIZE * 4 + q] * (1 - fx) + (float)c[REF_SIZE * 4 + 4 + q] * fx) * fy);
}
/* Rough water: drawn out up and down, a little to the sides. */
static void ref_soften_row(UINT i, void *arg) {
    (void)arg;
    UINT p = i / REF_SIZE, y = i % REF_SIZE, left = (p % REF_ACROSS) * REF_SIZE, top = (p / REF_ACROSS) * REF_SIZE;
    for (UINT x = 0; x < REF_SIZE; ++x) {
        float a = ((float)x + 0.5f) * (2.0f / (float)REF_SIZE) - 1.0f, b = ((float)y + 0.5f) * (2.0f / (float)REF_SIZE) - 1.0f, sum[3] = {0, 0, 0}, all = 0;
        float r = light_sqrt(a * a + b * b);
        BYTE *out = ref_pixels + ((top + y) * REF_WIDE + left + x) * 4u;
        float da = r > 1e-3f ? a / r : 1.0f, db = r > 1e-3f ? b / r : 0.0f;
        for (int k = -5; k <= 5; ++k) for (int j = -1; j <= 1; ++j) {
            float w = (1.0f - 0.028f * (float)(k * k)) * (j ? 0.5f : 1.0f), along = (float)k * 0.2f * ref_radial, side = (float)j * ref_round;
            ref_raw_at(p, a + da * along - db * side, b + db * along + da * side, sum, w);
            all += w;
        }
        /* The picture's own edge is never drawn past the next one's. */
        for (UINT q = 0; q < 3; ++q) out[2u - q] = (BYTE)(light_clamp(sum[q] / all, 0, 255.0f) + 0.5f);
        out[3] = 255;
    }
}
/* How far things are, roughly: where a mirrored ray from beside the picture's own place
 * finds what the picture shows. */
static void ref_near_probe(UINT p, void *arg) {
    (void)arg;
    float *out = ref_near[p], keep[REF_NEAR_CELLS * REF_NEAR_CELLS];
    UINT each = REF_SIZE / REF_NEAR_CELLS;
    for (UINT i = 0; i < REF_NEAR_CELLS * REF_NEAR_CELLS; ++i) {
        float sum = 0;
        for (UINT y = 0; y < each; ++y) for (UINT x = 0; x < each; ++x)
            sum += (float)ref_raw[((p * REF_SIZE + (i / REF_NEAR_CELLS) * each + y) * REF_SIZE + (i % REF_NEAR_CELLS) * each + x) * 4u + 3u];
        out[i] = sum / (float)(each * each) / (255.0f * 12000.0f);
    }
    for (UINT pass = 0; pass < 2; ++pass) {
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
/* After the scenery is lit (scene_lightmap.c), while what it came to is still at hand. */
static void ref_bake(const SceneTrackProfile *p) {
    ref_forget();
    if (p->rt_track_wet <= 0 || p->rt_track_metal <= 0 || !distance_active || !*(void **)(game + 0xc8d10) || !ref_pools()) return;
    ref_profile = p;
    ref_skyless = !backdrop_count;
    if (!ref_hang()) { ref_count = 0; return; }
    UINT rows = (ref_count + REF_ACROSS - 1u) / REF_ACROSS * REF_SIZE, high = 128;
    while (high < rows) high *= 2;
    ref_high = high;
    ref_raw = (BYTE *)rt_valloc(ref_count * REF_SIZE * REF_SIZE * 4u);
    ref_pixels = (BYTE *)rt_valloc(REF_WIDE * high * 4u);
    ref_lit = (int *)rt_valloc(RT_MAX_TRIS * sizeof(int));
    if (ref_raw && ref_pixels && ref_lit) {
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
        ref_radial = 0.02f + 0.20f * p->rt_track_rough; ref_round = 0.004f + 0.016f * p->rt_track_rough;
        work_run(ref_sky_row, 0, REF_SKY_TALL, 1);
        work_run(ref_trace_row, 0, ref_count * REF_SIZE, 4);
        work_run(ref_soften_row, 0, ref_count * REF_SIZE, 8);
        work_run(ref_near_probe, 0, ref_count, 4);
        for (UINT s = 0; s < 32; ++s) if (ref_sheet[s]) { VirtualFree(ref_sheet[s], 0, MEM_RELEASE); ref_sheet[s] = 0; }
        ui_hd_release(&ref_spare);
        ref_spare = ref_page; ref_spare_serial = ui_present_serial;
        rt_zero(&ref_page, sizeof(ref_page));
        if (ui_hd_upload(ref_pixels, REF_WIDE, high, &ref_page)) { ref_handle = ref_page.handle; ref_device = *(void **)(game + 0xc8d10); }
    }
    if (ref_raw) VirtualFree(ref_raw, 0, MEM_RELEASE);
    if (ref_pixels) VirtualFree(ref_pixels, 0, MEM_RELEASE);
    if (ref_lit) VirtualFree(ref_lit, 0, MEM_RELEASE);
    ref_raw = ref_pixels = 0; ref_lit = 0;
    wo_render_event("track_mirror_pictures", ref_handle ? ref_count : 0);
}
/* --- In a frame --- */
static float ref_wave[3];
static BOOL ref_frame(void) { /* once a section */
    if (!ref_handle || !ref_profile || ref_profile->rt_track_wet <= 0) return FALSE;
    if (*(void **)(game + 0xc8d10) != ref_device) { ref_forget(); rt_baked_valid = FALSE; return FALSE; }
    if (ref_skyless && backdrop_count) { rt_baked_valid = FALSE; return FALSE; }
    if (ref_spare.surface && ui_present_serial - ref_spare_serial > 4u) ui_hd_release(&ref_spare);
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
    float edge = 1.0f - 2.0f / (float)REF_SIZE, r2 = a * a + b * b;
    if (r2 > edge * edge) { float k = edge * track_rsqrt(r2); a *= k; b *= k; }
    *u = ((float)(p % REF_ACROSS) + (a + 1.0f) * 0.5f) * ((float)REF_SIZE / (float)REF_WIDE);
    *v = ((float)(p / REF_ACROSS) + (b + 1.0f) * 0.5f) * (float)REF_SIZE / (float)ref_high;
}
/* One point of the road, in both its pictures: `at` in the world, its place as the game
 * has it, `w` the second's share. */
static void ref_point(LitVertex *one, LitVertex *two, const LitVertex *place, RtVec3 at, RtVec3 n, const RefFace *f, float w, float damp, BOOL moves) {
    RtVec3 away = rv3_sub(at, track_eye);
    float d2 = rv3_dot(away, away);
    RtVec3 look = rv3_mul(away, track_rsqrt(d2 > 1.0f ? d2 : 1.0f));
    if (moves && ref_profile->rt_track_ripple > 0) n = ref_rippled(at, n, ref_profile->rt_track_ripple);
    n = track_unit(n);
    float facing = -rv3_dot(look, n);
    if (facing < 0.015f) { n = track_unit(rv3_add(n, rv3_mul(look, -(0.015f - facing)))); facing = 0.015f; }
    RtVec3 r = rv3_add(look, rv3_mul(n, 2.0f * facing));
    float graze = 1.0f - facing, g2 = graze * graze, sheen = 0.17f + 1.40f * g2 * graze; /* little from above, or it lies on the road like milk */
    /* Wet, and wetter in its hollows, which are mirrors. */
    float pool = light_smoothstep(0.75f, 1.55f, damp);
    float k = ref_profile->rt_track_wet * sheen * (0.46f + 0.54f * pool) * (1.0f / REF_HEADROOM) * track_metal_share;
    for (UINT i = 0; i < 2; ++i) {
        LitVertex *v = i ? two : one;
        float mine = light_clamp(k * (i ? w : 1.0f - w), 0, 1);
        DWORD c = (DWORD)(mine * 255.0f + 0.5f);
        v->x = place->x; v->y = place->y; v->z = place->z;
        v->reserved = TRACK_MIRROR_TAG;
        v->specular = 0;
        v->color = 0xff000000u | c << 16 | c << 8 | c;
        if (c) ref_uv(i ? f->b : f->a, at, r, &v->u, &v->v); else { v->u = v->v = 0; }
    }
}
