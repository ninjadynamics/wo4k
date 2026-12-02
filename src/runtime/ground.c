/* Included by render_patch.c, after light_bake.c. What nature made is round, whatever its faces are:
 * rock, snow, grass. A corner's normal is that of the few faces that meet at it, and across a long
 * face it ran from one corner's to the next's in streaks; what lies further than a face off, and
 * what only touches an edge in its middle, it knew nothing of. Here a texel's normal is what all
 * the ground about it faces, weighed by how near it is, and so is how bright its picture may be
 * lit: that was a step where the pictures change, snow to rock. Neither knows of faces; nothing
 * of either ends at an edge. Told at points of a face (a few of its reach apart) and between them. */
#define GROUND_REACH 3200.0f /* the furthest; the cells' size */
#define GROUND_CELLS 16384u
#define GROUND_NODE 5u       /* normal, shown, most */
typedef struct GroundPoint { RtVec3 at, n; float area, shown, most; int next; } GroundPoint;
static GroundPoint *ground_point;
static UINT ground_points, ground_point_room;
static int *ground_cell;
static float *ground_value, *ground_reach; /* of a node; of a face's corners, four each */
static float *ground_level;                /* of a face's corners, four each: see below */
static UINT *ground_first;                 /* a face's first node; 0xffffffff, none */
static BYTE *ground_size;                  /* how many, across and down */
static void ground_forget(void) {
    if (ground_point) VirtualFree(ground_point, 0, MEM_RELEASE);
    if (ground_value) VirtualFree(ground_value, 0, MEM_RELEASE);
    if (ground_first) VirtualFree(ground_first, 0, MEM_RELEASE);
    if (ground_level) VirtualFree(ground_level, 0, MEM_RELEASE);
    ground_point = 0; ground_value = 0; ground_first = 0; ground_level = 0; ground_points = 0;
}
static UINT ground_at(int x, int y, int z) { return rt_hash((DWORD)x * 73856093u ^ (DWORD)y * 19349663u ^ (DWORD)z * 83492791u) & (GROUND_CELLS - 1u); }
static int ground_floor(float v) { int i = (int)v; return (float)i > v ? i - 1 : i; }
/* Where two pictures meet, one is as a rule darker, and the edge of the faces is seen for it. Their
 * light is levelled: at a corner what meets there is as bright as it all is on the mean, and a little
 * into the face it is what it was. Pictures keep their colours, and how dark they are elsewhere. */
#define GROUND_LEVEL 0.85f
/* A corner's place on its page: the scenery's by its points, the track's by its tile. */
static BOOL ground_uv(const LmFace *f, UINT k, UINT *slot, float *uv) {
    if (f->object != 0xffff) { const LitVertex *v = rt_scn_objs[f->object].verts + f->v[k]; *slot = f->slot; uv[0] = v->u; uv[1] = v->v; return TRUE; }
    static const BYTE round[4] = {0, 1, 3, 2};
    float tile[4][2];
    if (!lb_tile(rt_ctx.faces + (UINT)f->v[0] * 20, slot, tile)) return FALSE;
    uv[0] = tile[round[k]][0]; uv[1] = tile[round[k]][1];
    return TRUE;
}
static float ground_shade(const LmFace *f, UINT k) { /* how bright its picture is by a corner, as it is shown */
    UINT slot, s2, s3;
    float o[2], p[2], q[2];
    if (!ground_uv(f, k, &slot, o) || !ground_uv(f, f->corners == 4 ? (k == 0 || k == 3 ? 1 : 0) : (k + 1) % 3, &s2, p) || !ground_uv(f, f->corners == 4 ? (k == 0 || k == 3 ? 2 : 3) : (k + 2) % 3, &s3, q)) return 100.0f;
    float sum = 0;
    UINT n = 0;
    for (UINT i = 0; i < 7; ++i) for (UINT j = 0; i + j < 7; ++j) {
        float a = ((float)i + 0.3f) / 7.0f * 0.45f, b = ((float)j + 0.3f) / 7.0f * 0.45f, r = 1.0f - a - b;
        const BYTE *c;
        if (!lb_texel(slot, o[0] * r + p[0] * a + q[0] * b, o[1] * r + p[1] * a + q[1] * b, &c)) continue;
        sum += 0.30f * (float)c[2] + 0.59f * (float)c[1] + 0.11f * (float)c[0]; ++n;
    }
    return n ? sum / (float)n + 4.0f : 100.0f;
}
static BOOL ground_is(const LmFace *f) { return f->round == 1; } /* (the track's own rock too: lb_road_natural) */
/* Along each of a triangle's sides. */
static UINT ground_steps(RtVec3 a, RtVec3 b, RtVec3 c, float reach) {
    RtVec3 u = rv3_sub(b, a), v = rv3_sub(c, a), w = rv3_sub(c, b);
    float l = rv3_dot(u, u), m = rv3_dot(v, v), o = rv3_dot(w, w);
    if (m > l) l = m;
    if (o > l) l = o;
    UINT n = (UINT)(light_sqrt(l) / (0.30f * reach)) + 1u;
    return n > 8u ? 8u : n;
}
static UINT ground_sample(const LmFace *f, float reach, float shown, float most, GroundPoint *to) {
    UINT n = 0;
    for (UINT half = 0; half < (f->corners == 4 ? 2u : 1u); ++half) {
        RtVec3 a = f->p[half ? 1 : 0], b = f->p[half ? 3 : 1], c = f->p[2], x = rv3_cross(rv3_sub(b, a), rv3_sub(c, a));
        float area = 0.5f * light_sqrt(rv3_dot(x, x));
        if (area < 1.0f) continue;
        UINT m = ground_steps(a, b, c, reach);
        for (UINT i = 0; i < m; ++i) for (UINT j = 0; j + i < m; ++j) for (UINT up = 0; up < 2; ++up) {
            if (up && i + j + 1u >= m) continue;
            if (to) {
                float s = ((float)i + (up ? 2.0f : 1.0f) / 3.0f) / (float)m, t = ((float)j + (up ? 2.0f : 1.0f) / 3.0f) / (float)m;
                GroundPoint *p = to + n;
                p->at = rv3_add(a, rv3_add(rv3_mul(rv3_sub(b, a), s), rv3_mul(rv3_sub(c, a), t)));
                p->n = f->n; p->area = area / (float)(m * m); p->shown = shown; p->most = most;
            }
            ++n;
        }
    }
    return n;
}
/* What is about a place: what it faces as a whole. `facing` is what it faces by the corners about
 * it; what turns away from that is another side of things, and none of its business. Of two
 * pictures the darker light is the one that does for both: the mean of the fourths. */
static void ground_about(RtVec3 p, RtVec3 facing, float reach, float *out) {
    RtVec3 sum = rv3(0, 0, 0);
    float all = 0, shown = 0, most = 0, within = reach * reach;
    int lo[3], hi[3];
    const float at[3] = {p.x, p.y, p.z};
    for (UINT q = 0; q < 3; ++q) { lo[q] = ground_floor((at[q] - reach) / GROUND_REACH); hi[q] = ground_floor((at[q] + reach) / GROUND_REACH); }
    for (int x = lo[0]; x <= hi[0]; ++x) for (int y = lo[1]; y <= hi[1]; ++y) for (int z = lo[2]; z <= hi[2]; ++z)
        for (int i = ground_cell[ground_at(x, y, z)]; i >= 0; i = ground_point[i].next) {
            const GroundPoint *g = ground_point + i;
            RtVec3 d = rv3_sub(g->at, p);
            float d2 = rv3_dot(d, d), turned, w;
            if (d2 >= within || ground_floor(g->at.x / GROUND_REACH) != x || ground_floor(g->at.y / GROUND_REACH) != y || ground_floor(g->at.z / GROUND_REACH) != z) continue; /* (two cells may share a list) */
            turned = light_clamp((rv3_dot(g->n, facing) - 0.05f) * 2.0f, 0, 1);
            if (turned <= 0) continue;
            w = 1.0f - d2 / within;
            w *= w * g->area * turned;
            sum = rv3_add(sum, rv3_mul(g->n, w));
            all += w; shown += w * g->shown; w /= g->most * g->most * g->most * g->most; most += w;
        }
    if (all > 0 && rv3_dot(sum, sum) > 1e-12f * all * all) sum = rv3_norm(sum); else sum = facing;
    out[0] = sum.x; out[1] = sum.y; out[2] = sum.z;
    out[3] = all > 0 ? shown / all : 1.0f;
    out[4] = most > 0 ? 1.0f / light_sqrt(light_sqrt(most / all)) : 2.0f;
}
static void ground_face(UINT i, void *arg) {
    (void)arg;
    const LmFace *f = lm_faces + i;
    if (ground_first[i] == 0xffffffffu) return;
    UINT wide = ground_size[i * 2], high = ground_size[i * 2 + 1];
    float *to = ground_value + ground_first[i] * GROUND_NODE;
    for (UINT y = 0; y < high; ++y) for (UINT x = 0; x < wide; ++x, to += GROUND_NODE) {
        float w[4], reach = 0;
        RtVec3 p = rv3(0, 0, 0), n = p;
        lb_patch_weights(f, (float)x / (float)(wide - 1u), (float)y / (float)(high - 1u), w);
        for (UINT k = 0; k < f->corners; ++k) { p = rv3_add(p, rv3_mul(f->p[k], w[k])); n = rv3_add(n, rv3_mul(f->cn[k], w[k])); reach += ground_reach[i * 4u + k] * w[k]; }
        ground_about(p, rv3_norm(n), reach < GROUND_REACH ? reach : GROUND_REACH, to);
    }
}
static UINT ground_count(float length, float reach, UINT texels) {
    UINT n = (UINT)(length / (0.14f * reach)) + 2u;
    if (n > texels) n = texels;
    return n < 2 ? 2 : (n > 24u ? 24u : n);
}
static void ground_make(void) {
    ground_forget();
    if (lm_round <= 0 || !lm_face_count) return;
    ground_first = (UINT *)rt_valloc(lm_face_count * (sizeof(UINT) + 2u + 16u) + GROUND_CELLS * sizeof(int) + 64u);
    if (!ground_first) return;
    ground_reach = (float *)(ground_first + lm_face_count);
    ground_cell = (int *)(ground_reach + lm_face_count * 4u);
    ground_size = (BYTE *)(ground_cell + GROUND_CELLS);
    BOOL met = lm_meet();
    UINT nodes = 0;
    ground_point_room = 0;
    for (UINT i = 0; i < GROUND_CELLS; ++i) ground_cell[i] = -1;
    /* How far about a corner: as large as the faces there are. */
    for (UINT i = 0; i < lm_face_count; ++i) {
        const LmFace *f = lm_faces + i;
        ground_first[i] = 0xffffffffu;
        if (!ground_is(f)) continue;
        for (UINT k = 0; k < f->corners; ++k) {
            float sum = light_sqrt(f->rough), n = 1.0f;
            for (int j = met ? lm_head[lm_spot[i * 4u + k]] : -1; j >= 0; j = lm_next[j]) if ((UINT)(j / 4) != i && ground_is(lm_faces + j / 4)) { sum += light_sqrt(lm_faces[j / 4].rough); n += 1.0f; }
            ground_reach[i * 4u + k] = light_clamp(2.2f * sum / n, 600.0f, GROUND_REACH);
        }
        float reach = 0;
        for (UINT k = 0; k < f->corners; ++k) reach += ground_reach[i * 4u + k] / (float)f->corners;
        RtVec3 across = rv3_sub(f->p[1], f->p[0]), down = rv3_sub(f->p[2], f->p[0]);
        ground_point_room += ground_sample(f, reach, 1.0f, 1.0f, 0);
        ground_size[i * 2] = (BYTE)ground_count(light_sqrt(rv3_dot(across, across)), reach, f->w);
        ground_size[i * 2 + 1] = (BYTE)ground_count(light_sqrt(rv3_dot(down, down)), reach, f->h);
        ground_first[i] = nodes;
        nodes += (UINT)ground_size[i * 2] * ground_size[i * 2 + 1];
    }
    if (met && (ground_level = (float *)rt_valloc(lm_face_count * 8u * sizeof(float))) != 0) {
        float *own = ground_level + lm_face_count * 4u;
        for (UINT i = 0; i < lm_face_count; ++i) for (UINT k = 0; k < 4; ++k) {
            ground_level[i * 4u + k] = 1.0f;
            own[i * 4u + k] = ground_is(lm_faces + i) && k < lm_faces[i].corners ? ground_shade(lm_faces + i, k) : 0;
        }
        for (UINT i = 0; i < lm_face_count; ++i) for (UINT k = 0; own[i * 4u + k] > 0 && k < lm_faces[i].corners; ++k) {
            const LmFace *f = lm_faces + i;
            float sum = 0, all = 0;
            for (int j = lm_head[lm_spot[i * 4u + k]]; j >= 0; j = lm_next[j]) {
                const LmFace *g = lm_faces + j / 4;
                if (own[j] <= 0 || rv3_dot(g->cn[j % 4], f->cn[k]) < 0.95f) continue; /* bends into it, there */
                sum += own[j] * light_sqrt(g->rough); all += light_sqrt(g->rough);
            }
            if (all > 0) ground_level[i * 4u + k] = light_clamp(light_pow(sum / all / own[i * 4u + k], GROUND_LEVEL), 0.70f, 1.45f);
        }
    }
    if (met) VirtualFree(lm_head, 0, MEM_RELEASE);
    if (nodes) {
        ground_point = (GroundPoint *)rt_valloc(ground_point_room * sizeof(GroundPoint) + 64u);
        ground_value = (float *)rt_valloc(nodes * GROUND_NODE * sizeof(float));
    }
    if (!ground_point || !ground_value) { ground_forget(); return; }
    for (UINT i = 0; i < lm_face_count; ++i) if (ground_first[i] != 0xffffffffu) {
        const LmFace *f = lm_faces + i;
        float reach = 0, u = 0, v = 0, most = 2.0f, uv[2];
        UINT slot = f->slot;
        for (UINT k = 0; k < f->corners; ++k) {
            reach += ground_reach[i * 4u + k] / (float)f->corners;
            if (ground_uv(f, k, &slot, uv)) { u += uv[0] / (float)f->corners; v += uv[1] / (float)f->corners; }
        }
        const MatRect *picture = lb_picture(slot, u, v);
        if (picture) most = light_clamp(1.06f / lb_picture_bright(picture, slot), 1.0f, 2.0f);
        ground_points += ground_sample(f, reach, f->object == 0xffff ? 1.0f : lb_picture_gain(slot, u, v), most, ground_point + ground_points); /* (the track's pictures are shown as they are) */
    }
    for (UINT i = 0; i < ground_points; ++i) {
        GroundPoint *g = ground_point + i;
        UINT cell = ground_at(ground_floor(g->at.x / GROUND_REACH), ground_floor(g->at.y / GROUND_REACH), ground_floor(g->at.z / GROUND_REACH));
        g->next = ground_cell[cell]; ground_cell[cell] = (int)i;
    }
    work_run(ground_face, 0, lm_face_count, 4);
    wo_render_event("light_ground", ground_points);
}
static float *ground_of(const LmFace *f) { /* its nodes, or none */
    UINT i = (UINT)(f - lm_faces);
    return ground_value && i < lm_face_count && ground_first[i] != 0xffffffffu ? ground_value + ground_first[i] * GROUND_NODE : 0;
}
static BOOL ground_texel(const LmFace *f, UINT x, UINT y, float *out) {
    const float *from = ground_of(f);
    if (!from) return FALSE;
    UINT i = (UINT)(f - lm_faces), wide = ground_size[i * 2], high = ground_size[i * 2 + 1];
    float s = (float)x / (float)(f->w - 1u) * (float)(wide - 1u), t = (float)y / (float)(f->h - 1u) * (float)(high - 1u);
    UINT ix = (UINT)s, iy = (UINT)t;
    if (ix > wide - 2u) ix = wide - 2u;
    if (iy > high - 2u) iy = high - 2u;
    s -= (float)ix; t -= (float)iy;
    from += (iy * wide + ix) * GROUND_NODE;
    for (UINT q = 0; q < GROUND_NODE; ++q) {
        float up = from[q] + (from[q + GROUND_NODE] - from[q]) * s, down = from[q + wide * GROUND_NODE] + (from[q + (wide + 1u) * GROUND_NODE] - from[q + wide * GROUND_NODE]) * s;
        out[q] = up + (down - up) * t;
    }
    return TRUE;
}
static BOOL ground_normal(const LmFace *f, UINT x, UINT y, RtVec3 *n) {
    float v[GROUND_NODE];
    if (!ground_texel(f, x, y, v)) return FALSE;
    *n = rv3_norm(rv3(v[0], v[1], v[2]));
    return TRUE;
}
static float ground_levelled(const LmFace *f, float a, float b) {
    float w[4], k = 1.0f;
    UINT i = (UINT)(f - lm_faces);
    if (!ground_level || !ground_of(f)) return 1.0f;
    lb_patch_weights(f, a, b, w);
    for (UINT q = 0; q < f->corners; ++q) k += (ground_level[i * 4u + q] - 1.0f) * w[q] * w[q] * (3.0f - 2.0f * w[q]);
    return k;
}
