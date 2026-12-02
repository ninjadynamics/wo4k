/* The weapon and the speed pads, and the stretches that charge energy, are panels of light in the
 * road. What shines is the shape in their picture, and not the dark it is set in: the arrow, the
 * butterfly, the bright stripe. It is drawn over itself as light over light, as the lamps of the
 * start are, a little of it rises, and a rim of it glows close about its outline, never past the
 * panel. Like any panel it sends its light out ahead, which is up: a ship over one is lit from
 * below, a tunnel's ceiling a little, and the road beside it not at all.
 *
 * The game turns the weapon pads through their colours all the time (4265e0), and one that was
 * taken is grey for ten ticks. It does so thirty times a second; here they turn with the frames. */
#define PAD_WEAPON 0x02u
#define PAD_WEAPON2 0x08u
#define PAD_SPEED 0x20u
#define PAD_ENERGY 0x40u
#define PAD_ANY (PAD_WEAPON | PAD_WEAPON2 | PAD_SPEED | PAD_ENERGY)
#define PAD_LIST 64u
#define PAD_TICK 32.0f           /* of 4096, that they turn in one */
#define PAD_OVER 10.0f           /* drawn so far over the road */
#define PAD_CORE 1.0f            /* drawn over itself once more, so much of its light at its heart, */
#define PAD_WHITE 0.10f          /* so far gone to white: where a lamp is at its brightest it is hardly a colour any more; */
#define PAD_EDGE 0.40f           /* and so much of that at its outline */
#define PAD_FILL 0.95f           /* its glow between the dots, the same way */
#define PAD_THROWN 2.4f          /* what of it a ship over them gets */
#define PAD_RISE 6u              /* the light that rises from one: so many times its shape, */
#define PAD_RISE_FIRST 0.55f     /* the first so strong, */
#define PAD_RISE_KEPT 0.70f      /* and each so much of the one under it; */
#define PAD_RISE_STEP 9.0f       /* so far apart, and over what charges, a field, twice as far, */
#define PAD_RISE_IN 0.07f        /* and so much closer to its heart */
#define PAD_LAYERS (2u + PAD_RISE)
#define PAD_RIMS 2u
#define PAD_FAR 26000.0f         /* further off there is the panel alone */
/* The shapes, in their picture's 128 texels: the same on every track. Each piece has a heart, which
 * sees all of it: the brightest of it, and the light falls off from there to the outline. A
 * stripe's is a line. */
typedef struct PadPiece { BYTE corners, at[4][2], heart[2][2]; } PadPiece;
typedef struct PadShape { BYTE tile, pieces; PadPiece piece[4]; } PadShape;
static const PadShape pad_shape[3] = {
    {3, 4, {{4, {{2, 2}, {62, 32}, {62, 62}, {31, 62}}, {{46, 44}, {46, 44}}}, {4, {{126, 2}, {97, 62}, {66, 62}, {66, 32}}, {{82, 44}, {82, 44}}},
            {4, {{2, 126}, {31, 66}, {62, 66}, {62, 96}}, {{46, 84}, {46, 84}}}, {4, {{126, 126}, {66, 96}, {66, 66}, {97, 66}}, {{82, 84}, {82, 84}}}}},
    {4, 1, {{4, {{64, 3}, {125, 126}, {64, 96}, {3, 126}}, {{64, 72}, {64, 72}}}}},
    {5, 1, {{4, {{0, 63}, {128, 63}, {128, 128}, {0, 128}}, {{0, 96}, {128, 96}}}}}};
#define PAD_PIECE_POINTS 6u
#define PAD_PIECE_FACES 4u
static const float pad_rim[PAD_RIMS][2] = {{2.5f, 0.80f}, {5.5f, 0.35f}}; /* so wide, in those texels, and so much of the outline's */
static BYTE *pad_entry;          /* a face's, in the game's list: 1 and up */
static const BYTE *pad_track;
static DWORD pad_serial, pad_frame;
static float pad_turn[PAD_LIST], pad_level[PAD_LIST], pad_time;
static BOOL pads_on(void) { return rt_baked_valid && rt_ctx.prof && rt_ctx.prof->rt_screens > 0; }
static UINT pad_kind(const BYTE *face) { return face[15] & 1 ? face[15] & PAD_ANY : 0; }
/* In a race without weapons their pads are off: as the game asks it, where it colours them. */
static BOOL pads_weapons(int mode, const BYTE *config) { return mode == 2 || (mode != 1 && config && config[0x17]); }
/* The game's colours, of what is in `turn` of 4096: green, orange, purple and azure, half of them
 * grey. As lights their hues are kept, and they are as pure and as strong as a speed pad's. */
static void pad_weapon_colour(float turn, float *rgb) {
    float s, c, low, top;
    rt_sincos(turn * (6.2831853f / 4096.0f), &s, &c);
    rgb[0] = s; rgb[1] = c; rgb[2] = -s;
    low = s < -s ? s : -s; if (c < low) low = c;
    top = s > -s ? s : -s; if (c > top) top = c;
    for (UINT q = 0; q < 3; ++q) rgb[q] = (rgb[q] - low) / (top - low); /* (they are never all the same) */
}
/* Which face each of the game's list is of. */
static void pads_find(const BYTE *track, const BYTE *list) {
    const BYTE *faces = *(const BYTE *const *)(track + 16), *sections = *(const BYTE *const *)(track + 0x14);
    UINT count = (UINT)*(const LONG *)(track + 4), of = (UINT)*(const LONG *)(track + 8);
    for (UINT f = 0; f < SCENE_TRACK_MAX_FACES; ++f) pad_entry[f] = 0;
    for (UINT i = 0; list && i < PAD_LIST; ++i) {
        const BYTE *e = list + i * 16u, *section = *(const BYTE *const *)e;
        UINT at = (UINT)(section - sections);
        if (section < sections || at >= of * 156u || at % 156u) break;
        UINT f = (UINT)*(const WORD *)(section + 0x8e), end = f + 16u;
        while (f < count && f < end && !(faces[f * 20u + 15] & 1)) ++f;
        if (*(const WORD *)(e + 4) & PAD_WEAPON2) ++f;
        if (f < count && f < SCENE_TRACK_MAX_FACES && faces[f * 20u + 15] & (PAD_WEAPON | PAD_WEAPON2)) pad_entry[f] = (BYTE)(i + 1u);
    }
}
static void pads_step(const BYTE *list, float seconds) {
    for (UINT i = 0; i < PAD_LIST; ++i) {
        const BYTE *e = list + i * 16u;
        float to = (float)*(const WORD *)(e + 6) - PAD_TICK, off, lit = *(const int *)(e + 8) < 0 ? 0 : 1.0f;
        pad_turn[i] += PAD_TICK * 30.0f * seconds;
        off = rt_fmod1((to - pad_turn[i]) * (1.0f / 4096.0f) + 1.5f) * 4096.0f - 2048.0f;
        pad_turn[i] += rt_fabs(off) > 4.0f * PAD_TICK ? off : off * light_clamp(seconds * 8.0f, 0, 1);
        if (pad_turn[i] >= 4096.0f) pad_turn[i] -= 4096.0f;
        if (pad_turn[i] < 0) pad_turn[i] += 4096.0f;
        pad_level[i] += (lit - pad_level[i]) * light_clamp(seconds * 16.0f, 0, 1);
    }
}
static void pads_begin(void) { /* once a frame */
    if (pad_frame == ui_present_serial + 1u) return;
    pad_frame = ui_present_serial + 1u;
    const BYTE *track = *(const BYTE *const *)(game + 0x65f794), *list = *(const BYTE *const *)(game + 0x518044);
    if (!pad_entry) pad_entry = (BYTE *)rt_valloc(SCENE_TRACK_MAX_FACES);
    if (!pad_entry || !track) return;
    pad_time += ship_frame_seconds;
    if (pad_time > 6283.1853f) pad_time -= 6283.1853f;
    if (pad_serial != lb_lamp_serial + 1u || pad_track != track) {
        pad_serial = lb_lamp_serial + 1u; pad_track = track;
        pads_find(track, list);
        for (UINT i = 0; list && i < PAD_LIST; ++i) { pad_turn[i] = (float)*(const WORD *)(list + i * 16u + 6); pad_level[i] = 1.0f; }
    }
    if (list) pads_step(list, ship_frame_seconds);
}
/* A pad's light now, as shown, and how much there is of it: 0, none. */
static float pad_light(UINT f, float *rgb) {
    UINT kind = f < rt_baked_face_count ? pad_kind(rt_baked_track_ptr + f * 20u) : 0;
    if (!kind) return 0;
    if (kind & (PAD_WEAPON | PAD_WEAPON2)) {
        UINT e = pad_entry ? pad_entry[f] : 0;
        if (!e || !pads_weapons(*(const int *)(game + 0x65c364), *(const BYTE *const *)(game + 0x517dd8))) return 0;
        pad_weapon_colour(pad_turn[e - 1u], rgb);
        return pad_level[e - 1u];
    }
    if (kind & PAD_SPEED) { rgb[0] = 0; rgb[1] = 0.12f; rgb[2] = 1.0f; } /* (the game's, 43e54b, is 35 35 255: lit up, that is violet; neon is wanted) */
    else { rgb[0] = 1.0f; rgb[1] = rgb[2] = 0; } /* (43e55f: half of it, as the PlayStation has full) */
    return 1.0f;
}
/* What a pad gives a ship that is over it, linear. */
static void pad_throws(UINT f, float *rgb) {
    float own[3], level = pads_on() ? pad_light(f, own) : 0;
    if (level <= 0) return;
    for (UINT q = 0; q < 3; ++q) rgb[q] += own[q] * own[q] * level * PAD_THROWN;
}
/* What charges is a field: it ripples, slowly, along the road. */
static float pad_ripple(UINT kind, const BYTE *face, UINT k, UINT layer) {
    if (!(kind & PAD_ENERGY)) return 1.0f;
    RtVec3 p = rt_tr_verts[*(const WORD *)(face + k * 2u)];
    float s, c;
    rt_sincos((p.x + p.z) * (1.0f / 520.0f) + (float)layer * 0.45f - pad_time * 3.0f, &s, &c);
    return layer < 2u ? 0.90f + 0.10f * s : 0.70f + 0.30f * s;
}
static DWORD pad_shown(const float *rgb, float white, float level) {
    DWORD colour = 0xff000000u;
    for (UINT k = 0; k < 3; ++k) colour |= (DWORD)(light_clamp((rgb[k] + (1.0f - rgb[k]) * white) * level, 0, 1) * 255.0f + 0.5f) << (16 - k * 8);
    return colour;
}
static void pad_lift(LitVertex *v, const BYTE *face, float up) {
    v->x += (float)*(const SHORT *)(face + 8) * up * (1.0f / (4096.0f * 4096.0f));
    v->y += (float)*(const SHORT *)(face + 10) * up * (1.0f / (4096.0f * 4096.0f));
    v->z += (float)*(const SHORT *)(face + 12) * up * (1.0f / (4096.0f * 4096.0f));
}
static const PadShape *pad_shape_of(const BYTE *face) {
    for (UINT i = 0; i < 3; ++i) if (pad_shape[i].tile == face[14]) return pad_shape + i;
    return 0;
}
/* A face's picture, as it lies on it: from a place in the picture to one on the face. */
typedef struct PadSheet { const LitVertex *c; float u, v, wide, high, a[3], b[3]; } PadSheet;
static BOOL pad_sheet(PadSheet *t, const LitVertex *c) {
    float lo[2] = {c[0].u, c[0].v}, hi[2] = {c[0].u, c[0].v}, s[4][2];
    for (UINT k = 1; k < 4; ++k) {
        if (c[k].u < lo[0]) lo[0] = c[k].u;
        if (c[k].u > hi[0]) hi[0] = c[k].u;
        if (c[k].v < lo[1]) lo[1] = c[k].v;
        if (c[k].v > hi[1]) hi[1] = c[k].v;
    }
    t->c = c; t->u = lo[0]; t->v = lo[1]; t->wide = hi[0] - lo[0]; t->high = hi[1] - lo[1];
    if (t->wide < 1e-5f || t->high < 1e-5f) return FALSE;
    for (UINT k = 0; k < 4; ++k) { s[k][0] = (c[k].u - t->u) / t->wide; s[k][1] = (c[k].v - t->v) / t->high; }
    float x0 = s[1][0] - s[0][0], x1 = s[3][0] - s[0][0], y0 = s[1][1] - s[0][1], y1 = s[3][1] - s[0][1], det = x0 * y1 - x1 * y0;
    if (rt_fabs(det) < 0.25f) return FALSE;
    /* (how far from corner 0 to 1, and from 0 to 3) */
    t->a[0] = y1 / det; t->a[1] = -x1 / det; t->a[2] = -(s[0][0] * y1 - s[0][1] * x1) / det;
    t->b[0] = -y0 / det; t->b[1] = x0 / det; t->b[2] = -(s[0][1] * x0 - s[0][0] * y0) / det;
    return TRUE;
}
static void pad_point(const PadSheet *t, const BYTE *face, float x, float y, float up, LitVertex *o) { /* in the picture's texels, never out of it */
    x = light_clamp(x * (1.0f / 128.0f), 0, 1); y = light_clamp(y * (1.0f / 128.0f), 0, 1);
    float a = light_clamp(t->a[0] * x + t->a[1] * y + t->a[2], 0, 1), b = light_clamp(t->b[0] * x + t->b[1] * y + t->b[2], 0, 1), w[4] = {(1 - a) * (1 - b), a * (1 - b), a * b, (1 - a) * b};
    *o = t->c[0];
    o->x = o->y = o->z = 0;
    for (UINT k = 0; k < 4; ++k) { o->x += t->c[k].x * w[k]; o->y += t->c[k].y * w[k]; o->z += t->c[k].z * w[k]; }
    o->u = t->u + t->wide * x; o->v = t->v + t->high * y;
    o->specular = 0;
    pad_lift(o, face, up);
}
/* A piece's corner, so far out: as far from both its edges, but where they meet too sharply. */
static void pad_out(const PadPiece *p, UINT k, float by, float *at) {
    const BYTE *q = p->at[k], *before = p->at[(k + p->corners - 1u) % p->corners], *after = p->at[(k + 1u) % p->corners];
    float area = 0, n[2][2], l, m[2], d;
    for (UINT i = 0; i < p->corners; ++i) { const BYTE *e = p->at[i], *f = p->at[(i + 1u) % p->corners]; area += (float)e[0] * f[1] - (float)f[0] * e[1]; }
    float turn = area > 0 ? 1.0f : -1.0f;
    for (UINT i = 0; i < 2; ++i) {
        const BYTE *e = i ? q : before, *f = i ? after : q;
        float x = (float)f[0] - e[0], y = (float)f[1] - e[1];
        l = light_sqrt(x * x + y * y);
        n[i][0] = y / l * turn; n[i][1] = -x / l * turn;
    }
    m[0] = n[0][0] + n[1][0]; m[1] = n[0][1] + n[1][1];
    l = light_sqrt(m[0] * m[0] + m[1] * m[1]);
    if (l < 1e-3f) { m[0] = n[0][0]; m[1] = n[0][1]; l = 1.0f; }
    d = (m[0] * n[0][0] + m[1] * n[0][1]) / l;
    by /= d > 0.40f ? d : 0.40f;
    at[0] = (float)q[0] + m[0] / l * by; at[1] = (float)q[1] + m[1] / l * by;
}
/* A piece: its corners, then its heart. `in`: so much of the way there. */
static UINT pad_piece(const PadPiece *p, const PadSheet *t, const BYTE *face, float up, float in, DWORD edge, DWORD heart, DWORD tag, LitVertex *v, UINT first, ShadowTriangle *to, UINT *tris) {
    BOOL line = p->heart[0][0] != p->heart[1][0];
    UINT n = p->corners;
    for (UINT k = 0; k < p->corners; ++k) {
        const BYTE *h = p->heart[line && (k == 1u || k == 2u)];
        float x = (float)p->at[k][0], y = (float)p->at[k][1];
        pad_point(t, face, x + ((float)h[0] - x) * in, y + ((float)h[1] - y) * in, up, v + k);
        v[k].color = edge; v[k].reserved = tag;
    }
    for (UINT k = 0; k < (line ? 2u : 1u); ++k, ++n) { pad_point(t, face, p->heart[k][0], p->heart[k][1], up, v + n); v[n].color = heart; v[n].reserved = tag; }
    if (line) {
        static const BYTE of[4][3] = {{0, 1, 5}, {0, 5, 4}, {4, 5, 2}, {4, 2, 3}};
        for (UINT k = 0; k < 4; ++k) to[(*tris)++] = (ShadowTriangle){(WORD)(first + of[k][0]), (WORD)(first + of[k][1]), (WORD)(first + of[k][2]), 0x700};
    } else for (UINT k = 0; k < p->corners; ++k) to[(*tris)++] = (ShadowTriangle){(WORD)(first + p->corners), (WORD)(first + k), (WORD)(first + (k + 1u) % p->corners), 0x700};
    return n;
}
/* The shapes of a section's pads, over themselves: the panel's light and its core, and what rises,
 * in its picture. All of it is drawn with what is blended: among the road's own layers a kind that
 * has no place in their order would break up the whole road's. */
static void pads_panels(const BYTE *entry, UINT face_start, UINT face_count, UINT pads, float near_by) {
    const LitVertex *src = *(const LitVertex *const *)(entry + 0x48);
    const ShadowList *lists = *(const ShadowList *const *)(entry + 0x50);
    UINT sets = *(const WORD *)(game + 0xc8620) + 1u, n = 0, tris = 0, layers = near_by > 0.02f ? PAD_LAYERS : 2u;
    TrackLayer layer;
    if (!track_layer(&layer, pads * layers * 4u * PAD_PIECE_POINTS, pads * layers * 4u * PAD_PIECE_FACES)) return;
    for (UINT s = 0; s < sets; ++s) {
        layer.lists[s].triangles = rt_frame_tris + rt_frame_tri_used + tris;
        UINT done = 0xffffffffu, here = 0;
        for (UINT t = 0; lists[s].triangles && t < lists[s].count; ++t) {
            UINT q = lists[s].triangles[t].c >> 2;
            if (q >= face_count || q == done) continue;
            done = q; /* (a face's two triangles come one after the other) */
            const BYTE *face = rt_baked_track_ptr + (face_start + q) * 20u;
            UINT kind = pad_kind(face);
            const PadShape *shape = kind ? pad_shape_of(face) : 0;
            float rgb[3], level = shape ? pad_light(face_start + q, rgb) : 0, strong = PAD_RISE_FIRST * near_by;
            PadSheet sheet;
            if (level <= 0.004f || n + layers * 4u * PAD_PIECE_POINTS > layer.verts || !pad_sheet(&sheet, src + q * 4u)) continue;
            for (UINT i = 0; i < layers; ++i) {
                float up = PAD_OVER + (i < 2u ? 0 : (float)(i - 1u) * PAD_RISE_STEP * (kind & PAD_ENERGY ? 2.0f : 1.0f)), much = (i == 0 ? level : (i == 1 ? level * PAD_CORE : level * strong)) * pad_ripple(kind, face, 0, i);
                DWORD heart = pad_shown(rgb, i == 1 ? PAD_WHITE : 0, much), edge = i == 0 ? heart : pad_shown(rgb, 0, much * PAD_EDGE);
                if (i >= 2u) strong *= PAD_RISE_KEPT;
                for (UINT j = 0; j < shape->pieces; ++j) n += pad_piece(shape->piece + j, &sheet, face, up, i < 2u ? 0 : (float)(i - 1u) * PAD_RISE_IN, edge, heart, PS1_ADD_VERTEX_TAG, layer.v + n, n, layer.lists[s].triangles, &here);
            }
        }
        layer.lists[s].count = here;
        tris += here;
    }
    rt_frame_tri_used += tris;
    layer.verts = n;
    if (n && tris) track_layer_entry(entry, &layer, TRUE);
}
/* And its glow, in no picture: all over the shape, the most at its heart, and a rim close about it. */
static void pads_glow(const BYTE *entry, UINT face_start, UINT face_count, UINT pads, float near_by) {
    const LitVertex *src = *(const LitVertex *const *)(entry + 0x48);
    const UINT each = 4u * (PAD_PIECE_POINTS + PAD_RIMS * 8u);
    UINT n = 0, tris = 0;
    TrackLayer layer;
    if (!track_layer(&layer, pads * each, pads * 4u * (PAD_PIECE_FACES + PAD_RIMS * 8u))) return;
    ShadowTriangle *to = layer.lists[0].triangles = rt_frame_tris + rt_frame_tri_used;
    for (UINT q = 0; q < face_count && n + each <= layer.verts; ++q) {
        const BYTE *face = rt_baked_track_ptr + (face_start + q) * 20u;
        UINT kind = pad_kind(face);
        const PadShape *shape = kind ? pad_shape_of(face) : 0;
        float rgb[3], level = shape ? pad_light(face_start + q, rgb) * near_by : 0;
        PadSheet sheet;
        if (level <= 0.004f || !pad_sheet(&sheet, src + q * 4u)) continue;
        level *= PAD_FILL * pad_ripple(kind, face, 0, 0);
        for (UINT j = 0; j < shape->pieces; ++j) {
            const PadPiece *p = shape->piece + j;
            n += pad_piece(p, &sheet, face, PAD_OVER + 4.0f, 0, pad_shown(rgb, 0, level * PAD_EDGE), pad_shown(rgb, 0, level), SHIP_HALO_TAG, layer.v + n, n, to, &tris);
            for (UINT r = 0; r < PAD_RIMS; ++r) {
                UINT first = n;
                for (UINT k = 0; k < p->corners * 2u; ++k, ++n) {
                    UINT at = k % p->corners;
                    float out[2] = {p->at[at][0], p->at[at][1]};
                    if (k >= p->corners) pad_out(p, at, pad_rim[r][0], out);
                    pad_point(&sheet, face, out[0], out[1], PAD_OVER + 4.0f, layer.v + n);
                    layer.v[n].color = k >= p->corners ? 0xff000000u : pad_shown(rgb, 0, level * PAD_EDGE * pad_rim[r][1]); layer.v[n].reserved = SHIP_HALO_TAG;
                }
                for (UINT k = 0; k < p->corners; ++k) {
                    UINT l = (k + 1u) % p->corners;
                    to[tris++] = (ShadowTriangle){(WORD)(first + k), (WORD)(first + l), (WORD)(first + p->corners + l), 0x700};
                    to[tris++] = (ShadowTriangle){(WORD)(first + k), (WORD)(first + p->corners + l), (WORD)(first + p->corners + k), 0x700};
                }
            }
        }
    }
    layer.lists[0].count = tris;
    rt_frame_tri_used += tris;
    layer.verts = n;
    if (n && tris) track_layer_entry(entry, &layer, TRUE);
}
static void pads_section(const BYTE *entry, UINT face_start, UINT face_count) {
    if (!pads_on() || face_start + face_count > rt_baked_face_count || !face_count || face_count > 256u || !distance_active) return;
    UINT pads = 0;
    for (UINT q = 0; q < face_count; ++q) if (pad_kind(rt_baked_track_ptr + (face_start + q) * 20u)) ++pads;
    if (!pads) return;
    pads_begin();
    const LitVertex *src = *(const LitVertex *const *)(entry + 0x48);
    if (!src || !*(void *const *)(entry + 0x50) || *(const WORD *)(game + 0xc8620) > 31 || *(const UINT *)(entry + 0x4c) != face_count * 4u) return;
    float far_off = 4096.0f * light_sqrt(src[0].x * src[0].x + src[0].y * src[0].y + src[0].z * src[0].z), near_by = 1.0f - light_smoothstep(0.65f * PAD_FAR, PAD_FAR, far_off);
    pads_panels(entry, face_start, face_count, pads, near_by);
    if (near_by > 0.02f) pads_glow(entry, face_start, face_count, pads, near_by);
}
