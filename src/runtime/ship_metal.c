/* Ships of coloured raw metal: the paint's colours are the metal's own, lit by rays
 * into the track around the ship; the canopy stays glass, mirroring a sky, in a
 * steel frame. No shader: each model is re-cut once into slightly curved panels,
 * lit at their points every frame, and drawn through the game's own render queue
 * in up to four layers:
 *  - the hull: the metal page (ship_metal_texture.c) times the light around it;
 *  - gleam: what the lamps and sun add, times the same page, added;
 *  - the canopy: the sky, per pixel, as screen + screen * sky; and what its panes
 *    mirror and how they shine, added through a page that is white where glass is.
 * All layers use the hull's own points, so their depths agree exactly. The light
 * may only change slowly: it is gathered over many frames, its lamps are one long
 * strip that keeps its place over the ship, and nothing in it switches. */
#define SHIP_METAL_VERTS 65536u
/* Colours are worked out three channels at a time, in the order one would be: the
 * same single-precision sums, the fourth lane unused. */
#include <emmintrin.h>
static __inline__ __m128 rgb_load(const float *c) { return _mm_setr_ps(c[0], c[1], c[2], 0); }
static __inline__ void rgb_store(float *c, __m128 v) {
    float t[4] __attribute__((aligned(16)));
    _mm_store_ps(t, v);
    c[0] = t[0]; c[1] = t[1]; c[2] = t[2];
}
static __inline__ __m128 rgb_clamp(__m128 v) { return _mm_min_ps(_mm_max_ps(v, _mm_setzero_ps()), _mm_set1_ps(1.0f)); }
static __inline__ DWORD rgb_colour(__m128 v) { /* as ship_colour */
    __m128i i = _mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(rgb_clamp(v), _mm_set1_ps(255.0f)), _mm_set1_ps(0.5f)));
    i = _mm_shuffle_epi32(i, _MM_SHUFFLE(3, 0, 1, 2));
    i = _mm_packs_epi32(i, i);
    return (DWORD)_mm_cvtsi128_si32(_mm_packus_epi16(i, i)) | 0xff000000u;
}
static LitVertex ship_metal_verts[SHIP_METAL_VERTS];
static UINT ship_metal_used;
static DWORD ship_metal_serial;
static UINT glow_aft_offset = 12, glow_up_offset = 8; /* the flare on the nozzle: exhaust_patch.c */
static BOOL ship_metal_owns(const void *vertices) {
    return (const BYTE *)vertices >= (const BYTE *)ship_metal_verts &&
           (const BYTE *)vertices < (const BYTE *)(ship_metal_verts + SHIP_METAL_VERTS);
}
/* Scratch vertices live until the next present, after the queue has drawn. */
static LitVertex *ship_metal_alloc(UINT count) {
    if (ship_metal_serial != ui_present_serial) { ship_metal_serial = ui_present_serial; ship_metal_used = 0; }
    if (!count || count > SHIP_METAL_VERTS - ship_metal_used) return 0;
    LitVertex *v = ship_metal_verts + ship_metal_used;
    ship_metal_used += count;
    return v;
}

/* --- Meshes --- twelve points a triangle: its corners; on each edge a point near
 * either end; three inside, a border away from the edges. Towards its edges a panel
 * turns to meet its neighbours, by rt_ship_round: shallow creases shade as one
 * rounded surface, right-angled ones stay edges that catch light. Points on
 * an edge depend on that edge alone: both its panels have the same ones, no gaps. */
#define SHIP_PTS 12u
#define SHIP_CUTS 13u
#define SHIP_EDGE_AT 0.22f
#define SHIP_BORDER 0.14f
#define SHIP_MESH_MODELS 56u
#define SHIP_MESH_TRIS 200u  /* a ship's; */
#define ICON_MESH_TRIS 416u  /* a menu icon's */
#define SHIP_MESH_CANOPY 40u
#define SHIP_MESH_POINTS (ICON_MESH_TRIS * SHIP_PTS)
#define ICON_LIST_TRIS 130u  /* cut finely, what a native bucket holds */
typedef struct ShipMesh {
    const ShadowList *model;
    const LitVertex *verts;
    UINT count;
    DWORD sum, used;
    float round;
    BOOL usable, fine_fits, icon, prop;
    UINT tris, canopy_count, sets, glass_slot;
    float reach; /* of its farthest point */
    RtVec3 mid; float radius; /* a prop's; and what of it is no metal, with the model's own points: */
    UINT rest;
    ShadowTriangle rest_tris[ICON_MESH_TRIS];
    ShadowList rest_lists[32];
    RtVec3 face[ICON_MESH_TRIS];
    BYTE slot[ICON_MESH_TRIS], canopy[ICON_MESH_TRIS];
    WORD canopy_tri[SHIP_MESH_CANOPY];
    RtVec3 pos[SHIP_MESH_POINTS], normal[SHIP_MESH_POINTS];
    float uv[SHIP_MESH_POINTS][2], open[SHIP_MESH_POINTS];
    BYTE paint[SHIP_MESH_POINTS][3]; /* an icon's colours */
    RtVec3 ways[ICON_MESH_TRIS][2]; /* the ways its page runs over it, along and down; none where it does not */
    ShadowTriangle coarse[ICON_MESH_TRIS], fine[ICON_MESH_TRIS * SHIP_CUTS];
    ShadowTriangle canopy_coarse[SHIP_MESH_CANOPY], canopy_fine[SHIP_MESH_CANOPY * SHIP_CUTS];
    ShadowList lists[2][32], canopy_lists[2][32], glass_lists[2][32];
} ShipMesh;
static ShipMesh ship_meshes[SHIP_MESH_MODELS];
static DWORD ship_mesh_built;
static RtVec3 ship_lit_pos(const LitVertex *v) { return rv3(v->x, v->y, v->z); }
/* Does a ray run into the model? Through a tree over the triangles of the mesh being
 * built, and only then; the test itself is per triangle, the tree just finds which. */
typedef struct ShipNode { float lo[3], hi[3]; WORD first, count; WORD right; } ShipNode; /* leaf: count; else children at +1 and right */
static ShipNode ship_nodes[ICON_MESH_TRIS * 2u];
static WORD ship_node_tris[ICON_MESH_TRIS];
static UINT ship_node_count;
static UINT ship_node_build(const ShipMesh *m, UINT first, UINT count) {
    UINT at = ship_node_count++;
    ShipNode *n = ship_nodes + at;
    for (UINT q = 0; q < 3; ++q) { n->lo[q] = 1e9f; n->hi[q] = -1e9f; }
    for (UINT i = 0; i < count; ++i) for (UINT k = 0; k < 3; ++k) {
        const float *p = &m->pos[ship_node_tris[first + i] * SHIP_PTS + k].x;
        for (UINT q = 0; q < 3; ++q) { if (p[q] < n->lo[q]) n->lo[q] = p[q]; if (p[q] > n->hi[q]) n->hi[q] = p[q]; }
    }
    UINT axis = 0;
    float most = -1;
    for (UINT q = 0; q < 3; ++q) {
        if (n->hi[q] - n->lo[q] > most) { most = n->hi[q] - n->lo[q]; axis = q; }
        n->lo[q] -= 1e-4f; n->hi[q] += 1e-4f;
    }
    n->first = (WORD)first; n->count = (WORD)count; n->right = 0;
    if (count <= 4) return at;
    /* Half on either side of the middle triangle along the longest axis. */
    for (UINT gap = count / 2u; gap; gap /= 2u) for (UINT i = gap; i < count; ++i) {
        WORD t = ship_node_tris[first + i];
        const RtVec3 *a = m->pos + t * SHIP_PTS;
        float key = rv3_at(a[0], axis) + rv3_at(a[1], axis) + rv3_at(a[2], axis);
        UINT j = i;
        while (j >= gap) {
            const RtVec3 *b = m->pos + ship_node_tris[first + j - gap] * SHIP_PTS;
            if (rv3_at(b[0], axis) + rv3_at(b[1], axis) + rv3_at(b[2], axis) <= key) break;
            ship_node_tris[first + j] = ship_node_tris[first + j - gap];
            j -= gap;
        }
        ship_node_tris[first + j] = t;
    }
    ship_node_build(m, first, count / 2u);
    UINT right = ship_node_build(m, first + count / 2u, count - count / 2u);
    ship_nodes[at].count = 0;
    ship_nodes[at].right = (WORD)right;
    return at;
}
static BOOL ship_ray_hits(const ShipMesh *m, RtVec3 o, RtVec3 d, UINT skip) {
    float inverse[3];
    const float *op = &o.x, *dp = &d.x;
    for (UINT q = 0; q < 3; ++q) inverse[q] = rt_fabs(dp[q]) > 1e-9f ? 1.0f / dp[q] : 0;
    WORD stack[32];
    UINT deep = 0;
    stack[deep++] = 0;
    while (deep) {
        const ShipNode *n = ship_nodes + stack[--deep];
        float enter = 0, leave = 1e9f;
        BOOL miss = FALSE;
        for (UINT q = 0; q < 3; ++q) {
            if (inverse[q] == 0) { if (op[q] < n->lo[q] || op[q] > n->hi[q]) { miss = TRUE; break; } continue; }
            float t0 = (n->lo[q] - op[q]) * inverse[q], t1 = (n->hi[q] - op[q]) * inverse[q];
            if (t0 > t1) { float t = t0; t0 = t1; t1 = t; }
            if (t0 > enter) enter = t0;
            if (t1 < leave) leave = t1;
            if (enter > leave) { miss = TRUE; break; }
        }
        if (miss) continue;
        if (!n->count) {
            stack[deep++] = n->right;
            stack[deep++] = (WORD)(n - ship_nodes + 1);
            continue;
        }
        for (UINT i = 0; i < n->count; ++i) {
            UINT t = ship_node_tris[n->first + i];
            if (t == skip) continue;
            RtVec3 p0 = m->pos[t * SHIP_PTS], e1 = rv3_sub(m->pos[t * SHIP_PTS + 1], p0), e2 = rv3_sub(m->pos[t * SHIP_PTS + 2], p0);
            RtVec3 pv = rv3_cross(d, e2);
            float det = rv3_dot(e1, pv);
            if (rt_fabs(det) < 1e-12f) continue;
            float inv = 1.0f / det;
            RtVec3 tv = rv3_sub(o, p0);
            float u = rv3_dot(tv, pv) * inv;
            if (u < 0 || u > 1) continue;
            RtVec3 q = rv3_cross(tv, e1);
            float v = rv3_dot(d, q) * inv;
            if (v < 0 || u + v > 1) continue;
            if (rv3_dot(e2, q) * inv > 0.0008f) return TRUE;
        }
    }
    return FALSE;
}
/* Which corners of the mesh being built are in one place, in order: a chain through
 * the corners (triangle * 3 + corner) of each place. */
#define SHIP_NO_CORNER 0xffffu
static WORD ship_corner_first[ICON_MESH_TRIS * 3u], ship_corner_next[ICON_MESH_TRIS * 3u], ship_corner_slot[4096];
static void ship_corners_join(const ShipMesh *m) {
    static WORD last[ICON_MESH_TRIS * 3u]; /* of the chain a corner heads */
    for (UINT i = 0; i < 4096; ++i) ship_corner_slot[i] = SHIP_NO_CORNER;
    for (UINT c = 0; c < m->tris * 3u; ++c) {
        RtVec3 p = m->pos[c / 3u * SHIP_PTS + c % 3u];
        float key[3] = {p.x + 0.0f, p.y + 0.0f, p.z + 0.0f}; /* one zero */
        DWORD h = 2166136261u;
        for (UINT q = 0; q < 3; ++q) h = (h ^ *(const DWORD *)(const void *)(key + q)) * 16777619u;
        UINT slot = (h ^ h >> 15) & 4095u;
        ship_corner_next[c] = SHIP_NO_CORNER;
        for (;; slot = (slot + 1u) & 4095u) {
            UINT head = ship_corner_slot[slot];
            if (head == SHIP_NO_CORNER) { ship_corner_slot[slot] = (WORD)c; ship_corner_first[c] = last[c] = (WORD)c; break; }
            RtVec3 e = m->pos[head / 3u * SHIP_PTS + head % 3u];
            if (e.x != p.x || e.y != p.y || e.z != p.z) continue;
            ship_corner_first[c] = (WORD)head;
            ship_corner_next[last[head]] = (WORD)c;
            last[head] = (WORD)c;
            break;
        }
    }
}
static void ship_split(ShadowTriangle *coarse, ShadowTriangle *fine, UINT base) {
    static const BYTE cut[SHIP_CUTS][3] = {{0,3,9},{0,9,8},{1,5,10},{1,10,4},{2,7,11},{2,11,6},
                                           {3,4,10},{3,10,9},{5,6,11},{5,11,10},{7,8,9},{7,9,11},{9,10,11}};
    /* Drawn coarsely, a triangle has its corners alone. */
    WORD first = (WORD)(base / SHIP_PTS * 3u);
    coarse->a = first; coarse->b = (WORD)(first + 1); coarse->c = (WORD)(first + 2); coarse->flags = 0x700;
    for (UINT k = 0; k < SHIP_CUTS; ++k) {
        fine[k].a = (WORD)(base + cut[k][0]); fine[k].b = (WORD)(base + cut[k][1]);
        fine[k].c = (WORD)(base + cut[k][2]); fine[k].flags = 0x700;
    }
}
/* Point `to` of a triangle from its corners, weighted. */
static void ship_mix(ShipMesh *m, UINT base, UINT to, float a, float b, float c) {
    float w[3] = {a, b, c};
    m->uv[base + to][0] = m->uv[base + to][1] = 0;
    for (UINT k = 0; k < 3; ++k) for (UINT q = 0; q < 2; ++q) m->uv[base + to][q] += m->uv[base + k][q] * w[k];
    if (m->icon) for (UINT q = 0; q < 3; ++q)
        m->paint[base + to][q] = (BYTE)((float)m->paint[base][q] * a + (float)m->paint[base + 1][q] * b + (float)m->paint[base + 2][q] * c + 0.5f);
    m->pos[base + to] = rv3_add(rv3_mul(m->pos[base], a), rv3_add(rv3_mul(m->pos[base + 1], b), rv3_mul(m->pos[base + 2], c)));
}
/* How far two panels meet as one surface, by the cosine between them: wholly up
 * to about 40 degrees, less and less beyond, hardly past a right angle. */
static float ship_meets(float c) { return 0.12f + 0.88f * light_smoothstep(-0.15f, 0.76f, c); }
/* An untextured triangle's colours, lifted as the ships' pages are, and grit laid flat on it. */
static void icon_paint(ShipMesh *m, UINT b, const LitVertex *const *c, BOOL plain, float scale) {
    RtVec3 n = rv3_cross(rv3_sub(m->pos[b + 1], m->pos[b]), rv3_sub(m->pos[b + 2], m->pos[b]));
    float ax = rt_fabs(n.x), ay = rt_fabs(n.y), az = rt_fabs(n.z);
    for (UINT k = 0; k < 3; ++k) {
        DWORD colour = c[k]->color;
        float hi = 0, l[3];
        for (UINT q = 0; q < 3; ++q) { float v = (float)(colour >> (16 - q * 8) & 255) * (1.0f / 255.0f); l[q] = v; if (v > hi) hi = v; }
        float lift = plain ? light_pow(hi, 0.78f) * 1.10f : hi;
        if (lift > 0.98f) lift = 0.98f;
        for (UINT q = 0; q < 3; ++q) m->paint[b + k][q] = (BYTE)((hi > 0 ? l[q] / hi * lift : 0) * 255.0f + 0.5f);
        if (!plain) continue;
        RtVec3 p = rv3_mul(m->pos[b + k], scale);
        m->uv[b + k][0] = ax >= ay && ax >= az ? p.y : p.x;
        m->uv[b + k][1] = az >= ax && az >= ay ? p.y : p.z;
    }
}
static const RtScnObjRef *ship_prop_ref; /* whose mesh is being cut */
static BOOL prop_takes(const RtScnObjRef *ref, UINT slot, UINT sets, const LitVertex *const *c, const WORD *v);
static BOOL ship_mesh_geometry(ShipMesh *m) {
    const ShadowList *lists = m->model;
    float scale = 1;
    m->tris = m->canopy_count = m->rest = 0;
    m->usable = FALSE;
    m->fine_fits = TRUE;
    m->sets = *(const WORD *)(game + 0xc8620) + 1u;
    if (!lists || m->sets > 32) return FALSE;
    if (m->icon || m->prop) {
        float far_off = 0.0001f;
        for (UINT v = 0; v < m->count; ++v) { RtVec3 p = ship_lit_pos(m->verts + v); float d = rv3_dot(p, p); if (d > far_off) far_off = d; }
        scale = 1.6f / light_sqrt(far_off);
    }
    for (UINT k = 0; k < 2; ++k) for (UINT s = 0; s < 32; ++s) {
        m->lists[k][s].count = 0; m->lists[k][s].triangles = 0;
        m->canopy_lists[k][s].count = 0; m->canopy_lists[k][s].triangles = 0;
        m->glass_lists[k][s].count = 0; m->glass_lists[k][s].triangles = 0;
    }
    for (UINT s = 0; s < 32; ++s) { m->rest_lists[s].count = 0; m->rest_lists[s].triangles = 0; }
    for (UINT s = 0; s < m->sets; ++s) {
        const ShadowTriangle *t = lists[s].triangles;
        UINT first = m->tris;
        m->rest_lists[s].triangles = m->rest_tris + m->rest;
        for (UINT i = 0; t && i < lists[s].count; ++i) {
            if (t[i].a >= m->count || t[i].b >= m->count || t[i].c >= m->count) continue;
            const LitVertex *c[3] = {m->verts + t[i].a, m->verts + t[i].b, m->verts + t[i].c};
            WORD corners[3] = {t[i].a, t[i].b, t[i].c};
            if (m->prop && !prop_takes(ship_prop_ref, s, m->sets, c, corners)) {
                if (m->rest >= ICON_MESH_TRIS) return FALSE;
                m->rest_tris[m->rest++] = t[i]; ++m->rest_lists[s].count;
                continue;
            }
            if (m->tris >= (m->icon || m->prop ? ICON_MESH_TRIS : SHIP_MESH_TRIS)) return FALSE; /* not a ship: leave it as it is */
            UINT n = m->tris, b = n * SHIP_PTS;
            float cu = 0, cv = 0;
            for (UINT k = 0; k < 3; ++k) {
                m->pos[b + k] = ship_lit_pos(c[k]);
                m->uv[b + k][0] = c[k]->u; m->uv[b + k][1] = c[k]->v;
                cu += c[k]->u / 3.0f; cv += c[k]->v / 3.0f;
            }
            if (m->icon || (m->prop && s + 1 == m->sets)) icon_paint(m, b, c, s + 1 == m->sets, scale);
            for (UINT k = 0; k < 3; ++k) {
                UINT e = (k + 1) % 3, o = (k + 2) % 3;
                float w[3];
                w[k] = 1.0f - SHIP_EDGE_AT; w[e] = SHIP_EDGE_AT; w[o] = 0;
                ship_mix(m, b, 3 + k * 2, w[0], w[1], w[2]);
                w[k] = SHIP_EDGE_AT; w[e] = 1.0f - SHIP_EDGE_AT;
                ship_mix(m, b, 4 + k * 2, w[0], w[1], w[2]);
                w[k] = 1.0f - 2.0f * SHIP_BORDER; w[e] = w[o] = SHIP_BORDER;
                ship_mix(m, b, 9 + k, w[0], w[1], w[2]);
                /* On an edge to the last bit, whichever panel asks. */
                m->pos[b + 3 + k * 2] = rv3_add(m->pos[b + k], rv3_mul(rv3_sub(m->pos[b + e], m->pos[b + k]), SHIP_EDGE_AT));
                m->pos[b + 4 + k * 2] = rv3_add(m->pos[b + e], rv3_mul(rv3_sub(m->pos[b + k], m->pos[b + e]), SHIP_EDGE_AT));
            }
            m->slot[n] = (BYTE)s;
            m->canopy[n] = !m->icon && !m->prop && ship_slot_canopy(s, cu, cv) ? 1 : 0;
            ship_split(m->coarse + n, m->fine + n * SHIP_CUTS, b);
            if (m->canopy[n] && m->canopy_count < SHIP_MESH_CANOPY) {
                UINT g = m->canopy_count++;
                m->canopy_tri[g] = (WORD)n;
                ship_split(m->canopy_coarse + g, m->canopy_fine + g * SHIP_CUTS, g * SHIP_PTS);
            }
            ++m->tris;
        }
        UINT n = m->tris - first;
        m->lists[0][s].count = n; m->lists[0][s].triangles = m->coarse + first;
        m->lists[1][s].count = n * SHIP_CUTS; m->lists[1][s].triangles = m->fine + first * SHIP_CUTS;
        if (n * SHIP_CUTS > 1700) { /* the native bucket holds 1800 */
            m->fine_fits = FALSE;
            if (!m->icon || s + 1 != m->sets) continue;
            /* An icon's plain metal has a texture of its own (its tag): it may lie in any bucket. */
            UINT left = n, at = first, use = s + 1;
            m->lists[1][s].count = 0;
            while (left && use--) {
                UINT part = left > ICON_LIST_TRIS ? ICON_LIST_TRIS : left;
                if (m->lists[1][use].count) continue;
                m->lists[1][use].count = part * SHIP_CUTS; m->lists[1][use].triangles = m->fine + at * SHIP_CUTS;
                left -= part; at += part;
            }
            m->fine_fits = !left;
        }
    }
    if (!m->tris) return FALSE;
    m->canopy_lists[0][0].count = m->canopy_count; m->canopy_lists[0][0].triangles = m->canopy_coarse;
    m->canopy_lists[1][0].count = m->canopy_count * SHIP_CUTS; m->canopy_lists[1][0].triangles = m->canopy_fine;
    /* The panes are found through their own sheet: a canopy is painted on one. */
    m->glass_slot = m->canopy_count ? m->slot[m->canopy_tri[0]] : 0;
    m->glass_lists[0][m->glass_slot] = m->canopy_lists[0][0];
    m->glass_lists[1][m->glass_slot] = m->canopy_lists[1][0];
    return TRUE;
}
/* The models are drawn without culling, so their winding says nothing: a
     * panel's outside is the side from which fewer rays run into the ship itself. */
static void ship_mesh_faces(ShipMesh *m, UINT t) {
    RtVec3 *face = m->face;
    static const float spread[5][2] = {{0,0},{0.6f,0},{-0.6f,0},{0,0.6f},{0,-0.6f}};
    {
        RtVec3 p0 = m->pos[t * SHIP_PTS], n = rv3_norm(rv3_cross(rv3_sub(m->pos[t * SHIP_PTS + 1], p0), rv3_sub(m->pos[t * SHIP_PTS + 2], p0)));
        RtVec3 ctr = rv3_mul(rv3_add(p0, rv3_add(m->pos[t * SHIP_PTS + 1], m->pos[t * SHIP_PTS + 2])), 1.0f / 3.0f), a, b;
        rt_onb(n, &a, &b);
        int hits[2] = {0, 0};
        for (UINT side = 0; side < 2; ++side) for (UINT k = 0; k < 5; ++k) {
            RtVec3 d = rv3_add(rv3_mul(n, side ? -1.0f : 1.0f), rv3_add(rv3_mul(a, spread[k][0]), rv3_mul(b, spread[k][1])));
            hits[side] += ship_ray_hits(m, ctr, d, t);
        }
        if (hits[0] > hits[1] || (hits[0] == hits[1] && n.y > 0)) n = rv3_mul(n, -1.0f); /* -y is up */
        face[t] = n;
    }
}
static void ship_mesh_corners(ShipMesh *m, UINT t) {
    const RtVec3 *face = m->face;
    for (UINT k = 0; k < 3; ++k) {
        RtVec3 p = m->pos[t * SHIP_PTS + k], near_by = face[t], all = face[t];
        for (UINT i = ship_corner_first[t * 3u + k]; i != SHIP_NO_CORNER; i = ship_corner_next[i]) {
            UINT o = i / 3u;
            if (o == t) continue;
            float c = rv3_dot(face[o], face[t]);
            if (c > 0.90f) near_by = rv3_add(near_by, face[o]);
            all = rv3_add(all, rv3_mul(face[o], ship_meets(c)));
        }
        /* At the corner fully with its neighbours; inside, part of the way. */
        near_by = rv3_norm(near_by); all = rv3_mul(rv3_norm(all), m->icon ? 0.30f : 1.0f); /* letters and signs: flat faces, with edges */
        m->normal[t * SHIP_PTS + k] = rv3_norm(rv3_add(near_by, rv3_mul(all, 0.6f + m->round * 2.4f)));
        m->normal[t * SHIP_PTS + 9 + k] = rv3_norm(rv3_add(near_by, rv3_mul(all, 0.15f + m->round * 0.75f)));
        /* How much of the sky side a corner sees past the ship's own parts. */
        RtVec3 ctr = rv3_mul(rv3_add(m->pos[t * SHIP_PTS], rv3_add(m->pos[t * SHIP_PTS + 1], m->pos[t * SHIP_PTS + 2])), 1.0f / 3.0f);
        RtVec3 a, b, from = rv3_add(p, rv3_mul(rv3_sub(ctr, p), 0.12f));
        rt_onb(face[t], &a, &b);
        UINT seen = 0, rays = m->icon ? 8u : 14u;
        static float way[14][4]; /* sine, cosine, out, up */
        for (UINT r = 0; way[13][2] == 0 && r < 14; ++r) {
            float *w = way[r];
            w[2] = light_sqrt(rt_halton(r + 1, 2)); w[3] = light_sqrt(1.0f - w[2] * w[2]);
            rt_sincos(6.2831853f * rt_halton(r + 1, 3), w, w + 1);
        }
        for (UINT r = 0; r < rays; ++r) {
            float sn = way[r][0], cs = way[r][1], rad = way[r][2], z = way[r][3];
            RtVec3 d = rv3_add(rv3_mul(face[t], z + 0.05f), rv3_add(rv3_mul(a, rad * cs), rv3_mul(b, rad * sn)));
            if (!ship_ray_hits(m, from, d, t)) ++seen;
        }
        m->open[t * SHIP_PTS + k] = 0.30f + 0.70f * (float)seen / (float)rays;
    }
}
static void ship_mesh_edges(ShipMesh *m, UINT t) {
    const RtVec3 *face = m->face;
    for (UINT k = 0; k < 3; ++k) {
        UINT base = t * SHIP_PTS, e = (k + 1) % 3;
        RtVec3 n = face[t];
        /* The triangles with two corners on the edge, in order: both ends' chains side by side. */
        UINT i = ship_corner_first[t * 3u + k], j = ship_corner_first[t * 3u + e];
        if (i == j) j = SHIP_NO_CORNER;
        while (i != SHIP_NO_CORNER || j != SHIP_NO_CORNER) {
            UINT o = i < j ? i / 3u : j / 3u, shared = 0;
            while (i != SHIP_NO_CORNER && i / 3u == o) { ++shared; i = ship_corner_next[i]; }
            while (j != SHIP_NO_CORNER && j / 3u == o) { ++shared; j = ship_corner_next[j]; }
            if (o == t) continue;
            float turn = rv3_dot(face[o], face[t]);
            if (shared == 2) n = rv3_add(n, rv3_mul(face[o], ship_meets(turn) * (m->icon ? 0.35f : 0.4f + 0.6f * light_clamp(m->round * 2.0f, 0, 1))));
        }
        n = rv3_norm(n);
        for (UINT q = 0; q < 2; ++q) {
            UINT near_corner = q ? e : k, far_corner = q ? k : e;
            m->normal[base + 3 + k * 2 + q] = rv3_norm(rv3_add(n, rv3_mul(m->normal[base + near_corner], 0.35f)));
            m->open[base + 3 + k * 2 + q] = m->open[base + near_corner] * (1.0f - SHIP_EDGE_AT) + m->open[base + far_corner] * SHIP_EDGE_AT;
        }
        m->open[base + 9 + k] = m->open[base + k] * (1.0f - 2.0f * SHIP_BORDER) + (m->open[base + e] + m->open[base + (k + 2) % 3]) * SHIP_BORDER;
    }
}
/* Along a panel, the way its picture's u and v grow. */
static void ship_mesh_ways(ShipMesh *m, UINT t) {
    UINT b = t * SHIP_PTS;
    RtVec3 e1 = rv3_sub(m->pos[b + 1], m->pos[b]), e2 = rv3_sub(m->pos[b + 2], m->pos[b]);
    float u1 = m->uv[b + 1][0] - m->uv[b][0], v1 = m->uv[b + 1][1] - m->uv[b][1], u2 = m->uv[b + 2][0] - m->uv[b][0], v2 = m->uv[b + 2][1] - m->uv[b][1];
    float det = u1 * v2 - u2 * v1;
    m->ways[t][0] = m->ways[t][1] = rv3(0, 0, 0);
    if (rt_fabs(det) < 1e-7f) return;
    float turn = det < 0 ? -1.0f : 1.0f;
    m->ways[t][0] = rv3_norm(rv3_mul(rv3_sub(rv3_mul(e1, v2), rv3_mul(e2, v1)), turn));
    m->ways[t][1] = rv3_norm(rv3_mul(rv3_sub(rv3_mul(e2, u1), rv3_mul(e1, u2)), turn));
}
static void ship_mesh_build(ShipMesh *m) {
    if (!ship_mesh_geometry(m)) return;
    for (UINT t = 0; t < m->tris; ++t) ship_node_tris[t] = (WORD)t;
    ship_node_count = 0;
    ship_node_build(m, 0, m->tris);
    ship_corners_join(m);
    for (UINT t = 0; t < m->tris; ++t) ship_mesh_faces(m, t);
    for (UINT t = 0; t < m->tris; ++t) ship_mesh_corners(m, t);
    for (UINT t = 0; t < m->tris; ++t) ship_mesh_edges(m, t);
    for (UINT t = 0; t < m->tris; ++t) ship_mesh_ways(m, t);
    float reach = 0;
    for (UINT i = 0; i < m->tris * SHIP_PTS; ++i) { float d = rv3_dot(m->pos[i], m->pos[i]); if (d > reach) reach = d; }
    m->reach = light_sqrt(reach);
    m->usable = TRUE;
}
/* The model's mesh. Of ships at most one is cut per frame, the others draw as before
 * meanwhile; the menus' icons are cut while the menu loads (icon_preload), any other
 * when asked for: none is ever seen as it was. */
static ShipMesh *ship_mesh_of(const BYTE *object, const LitVertex *verts, UINT count, float round, BOOL icon) {
    const ShadowList *model = *(const ShadowList *const *)(object + 0x1c); /* shared by every copy of the model */
    DWORD sum = count;
    for (UINT v = 0; v < count; ++v) {
        const DWORD *w = (const DWORD *)(verts + v);
        sum = (sum ^ w[0] ^ w[1] * 3u ^ w[2] * 7u ^ w[6] * 11u) * 16777619u;
    }
    ShipMesh *m = 0;
    for (UINT i = 0; i < SHIP_MESH_MODELS; ++i) {
        ShipMesh *e = ship_meshes + i;
        if (e->model == model && e->verts == verts && e->count == count && e->sum == sum && e->round == round && e->icon == icon && !e->prop) {
            e->used = ui_present_serial;
            return e->usable ? e : 0;
        }
        if (!m || (m->count && (!e->count || ui_present_serial - e->used > ui_present_serial - m->used))) m = e;
    }
    if (!icon) {
        if (ship_mesh_built == ui_present_serial + 1u) return 0;
        ship_mesh_built = ui_present_serial + 1u;
    }
    m->model = model; m->verts = verts; m->count = count; m->sum = sum; m->round = round; m->used = ui_present_serial;
    m->icon = icon; m->prop = FALSE;
    ship_mesh_build(m);
    return m->usable ? m : 0;
}
/* A prop's: one for all that are alike, wherever their points lie. */
static ShipMesh *ship_mesh_prop(const BYTE *object, const LitVertex *verts, UINT count, const RtScnObjRef *ref, BOOL now) {
    const ShadowList *model = *(const ShadowList *const *)(object + 0x1c);
    UINT sets = *(const WORD *)(game + 0xc8620) + 1u;
    DWORD sum = count;
    if (!model || sets > 32) return 0;
    for (UINT v = 0; v < count; ++v) {
        const DWORD *w = (const DWORD *)(verts + v);
        sum = (sum ^ w[0] ^ w[1] * 3u ^ w[2] * 7u ^ w[6] * 11u ^ w[7] * 13u) * 16777619u;
    }
    for (UINT s = 0; s < sets; ++s) sum = (sum ^ model[s].count) * 16777619u;
    ShipMesh *m = 0;
    for (UINT i = 0; i < SHIP_MESH_MODELS; ++i) {
        ShipMesh *e = ship_meshes + i;
        if (e->prop && e->count == count && e->sum == sum) { e->used = ui_present_serial; return e->usable ? e : 0; }
        if (!m || (m->count && (!e->count || ui_present_serial - e->used > ui_present_serial - m->used))) m = e;
    }
    if (!now) {
        if (ship_mesh_built == ui_present_serial + 1u) return 0;
        ship_mesh_built = ui_present_serial + 1u;
    }
    m->model = model; m->verts = verts; m->count = count; m->sum = sum; m->round = 0.6f; m->used = ui_present_serial;
    m->icon = FALSE; m->prop = TRUE;
    ship_prop_ref = ref;
    ship_mesh_build(m);
    ship_prop_ref = 0;
    if (!m->usable) return 0;
    RtVec3 lo = rv3(1e30f, 1e30f, 1e30f), hi = rv3(-1e30f, -1e30f, -1e30f);
    for (UINT t = 0; t < m->tris * SHIP_PTS; ++t) { lo = rv3_min(lo, m->pos[t]); hi = rv3_max(hi, m->pos[t]); }
    RtVec3 half = rv3_mul(rv3_sub(hi, lo), 0.5f);
    m->mid = rv3_mul(rv3_add(lo, hi), 0.5f);
    m->radius = light_sqrt(rv3_dot(half, half));
    return m;
}
static void ship_mesh_forget_props(void) { for (UINT i = 0; i < SHIP_MESH_MODELS; ++i) if (ship_meshes[i].prop) { ship_meshes[i].prop = FALSE; ship_meshes[i].count = 0; ship_meshes[i].model = 0; ship_meshes[i].usable = FALSE; } }
static ShipMesh *ship_mesh(const BYTE *object, const LitVertex *verts, UINT count, float round) {
    return ship_mesh_of(object, verts, count, round, FALSE);
}
static BOOL ship_mesh_pages(const ShipMesh *m) {
    for (UINT s = 0; s < m->sets; ++s) if (m->lists[0][s].count && !((m->icon || m->prop) && s + 1 == m->sets ? ship_icon_handle != 0 : ship_metal_ready(s))) return FALSE;
    return TRUE;
}

/* --- The light around a ship --- 64 directions into the real track, some of them
 * each frame, fitted to spherical harmonics of the second band (a rough metal's
 * broad reflection) and followed slowly: no single ray, face or lamp passing by
 * shows as a step. */
#define SHIP_RAYS 64u
#define SHIP_SH 9u
typedef struct ShipProbe { float light[SHIP_RAYS][3], sh[SHIP_SH][4]; UINT at; DWORD serial; BOOL valid; RtVec3 pos; } ShipProbe;
#define PROP_SLOTS 24u
static ShipProbe ship_probe[17 + PROP_SLOTS]; /* 15: the menus' ship, 16: their icons, then what else moves (prop_metal.c) */
static RtVec3 ship_ray[SHIP_RAYS];
static float ship_ray_sh[SHIP_RAYS][SHIP_SH];
static const float ship_band[SHIP_SH] = {1, 0.88f, 0.88f, 0.88f, 0.62f, 0.62f, 0.62f, 0.62f, 0.62f};
static void ship_sh_basis(RtVec3 d, float *y) {
    float x = d.x, v = d.y, z = d.z;
    y[0] = 0.282095f;
    y[1] = 0.488603f * v; y[2] = 0.488603f * z; y[3] = 0.488603f * x;
    y[4] = 1.092548f * x * v; y[5] = 1.092548f * v * z; y[6] = 0.315392f * (3.0f * z * z - 1.0f);
    y[7] = 1.092548f * x * z; y[8] = 0.546274f * (x * x - v * v);
}
static void ship_rays_init(void) {
    if (ship_ray[0].y != 0) return;
    for (UINT i = 0; i < SHIP_RAYS; ++i) {
        float y = 1.0f - 2.0f * ((float)i + 0.5f) / (float)SHIP_RAYS, r = light_sqrt(1.0f - y * y), sn, cs;
        rt_sincos(rt_fmod1((float)i * 0.61803399f) * 6.2831853f, &sn, &cs);
        ship_ray[i] = rv3(r * cs, y, r * sn);
        ship_sh_basis(ship_ray[i], ship_ray_sh[i]);
    }
}
/* The harmonics move a `share` of the way to what the rays, and any lamps, say now. */
static void ship_probe_fit(ShipProbe *p, const RtVec3 *lamp, float (*rgb)[3], UINT lamps, float share) {
    float lamp_sh[6][SHIP_SH];
    for (UINT i = 0; i < lamps; ++i) ship_sh_basis(lamp[i], lamp_sh[i]);
    for (UINT k = 0; k < SHIP_SH; ++k) for (UINT q = 0; q < 3; ++q) {
        float sum = 0;
        for (UINT i = 0; i < SHIP_RAYS; ++i) sum += p->light[i][q] * ship_ray_sh[i][k];
        sum *= 12.566371f / (float)SHIP_RAYS;
        for (UINT i = 0; i < lamps; ++i) sum += rgb[i][q] * lamp_sh[i][k];
        sum *= ship_band[k];
        p->sh[k][q] += (sum - p->sh[k][q]) * share;
    }
}
static __inline__ __m128 ship_probe_light(const ShipProbe *p, RtVec3 d) {
    float y[SHIP_SH];
    ship_sh_basis(d, y);
    __m128 sum = _mm_setzero_ps();
    for (UINT k = 0; k < SHIP_SH; ++k) sum = _mm_add_ps(sum, _mm_mul_ps(_mm_loadu_ps(p->sh[k]), _mm_set1_ps(y[k])));
    /* Eased, not cut, where the fit dips under nothing. */
    __m128 tenth = _mm_set1_ps(0.10f), up = _mm_add_ps(sum, tenth);
    __m128 low = _mm_and_ps(_mm_cmpgt_ps(sum, _mm_set1_ps(-0.10f)), _mm_mul_ps(_mm_mul_ps(up, up), _mm_set1_ps(1.25f)));
    low = _mm_add_ps(_mm_set1_ps(0.05f), low);
    __m128 high = _mm_cmpgt_ps(sum, tenth);
    return _mm_or_ps(_mm_and_ps(high, sum), _mm_andnot_ps(high, low));
}
/* What a surface shows, as light: its picture times its baked light, with its
 * bright parts as the lamps they are. */
static void ship_surface_light(const float *tint, DWORD baked, float *rgb) {
    float hi = 0;
    for (UINT q = 0; q < 3; ++q) {
        float b = (float)((baked >> (16 - q * 8)) & 255) / 255.0f;
        rgb[q] = tint[q] * b * b;
        if (rgb[q] > hi) hi = rgb[q];
    }
    float k = 2.2f + 2.6f * light_clamp((hi - 0.30f) / 0.60f, 0, 1), grey = (rgb[0] + rgb[1] + rgb[2]) * (0.35f / 3.0f);
    for (UINT q = 0; q < 3; ++q) rgb[q] = (rgb[q] * 0.65f + grey) * k; /* the hull keeps its own hue */
}
static void ship_track_tints(const BYTE *entry, UINT face_start, UINT face_count) {
    if (!ship_face_tint || face_start + face_count > SCENE_TRACK_MAX_FACES) return;
    UINT missing = 0;
    for (UINT q = 0; q < face_count; ++q) if (ship_face_tint[face_start + q][0] < 0) ++missing;
    if (!missing) return;
    const LitVertex *v = *(const LitVertex *const *)(entry + 0x48);
    const ShadowList *lists = *(const ShadowList *const *)(entry + 0x50);
    UINT sets = *(const WORD *)(game + 0xc8620) + 1u, vc = *(const UINT *)(entry + 0x4c);
    if (!v || !lists || sets > 32) return;
    for (UINT s = 0; s < sets; ++s) for (UINT t = 0; lists[s].triangles && t < lists[s].count; ++t) {
        UINT q = lists[s].triangles[t].c >> 2;
        if (q >= face_count || q * 4 + 3 >= vc || ship_face_tint[face_start + q][0] >= 0) continue;
        float sum[3] = {0, 0, 0}, c[3];
        UINT n = 0;
        for (UINT k = 0; k < 9; ++k) { /* over the whole tile: it may be striped */
            float a = 0.18f + 0.32f * (float)(k % 3), b = 0.18f + 0.32f * (float)(k / 3);
            float u = (v[q * 4].u * (1 - a) + v[q * 4 + 1].u * a) * (1 - b) + (v[q * 4 + 3].u * (1 - a) + v[q * 4 + 2].u * a) * b;
            float w = (v[q * 4].v * (1 - a) + v[q * 4 + 1].v * a) * (1 - b) + (v[q * 4 + 3].v * (1 - a) + v[q * 4 + 2].v * a) * b;
            if (ship_page_colour(s, u, w, c)) { ++n; for (UINT x = 0; x < 3; ++x) sum[x] += c[x]; }
        }
        for (UINT x = 0; x < 3; ++x) ship_face_tint[face_start + q][x] = n ? sum[x] / (float)n : 0.12f;
    }
}
/* After a bake: what each scenery triangle shows; track faces wait for their first draw. */
static void ship_scenery_colours(const SceneTrackProfile *p) {
    for (UINT t = 0; t < rt_tri_count; ++t) {
        RtTriSource *s = rt_tri_source + t;
        if (s->face != 0xffffffffu || s->object >= rt_scn_obj_count) continue;
        const LitVertex *v = rt_scn_objs[s->object].verts, *c[3] = {v + s->a, v + s->b, v + s->c};
        float tint[3] = {0, 0, 0}, rgb[3];
        UINT n = 0, sum[3] = {0, 0, 0};
        for (UINT k = 0; k < 7; ++k) { /* corners, edges and middle, drawn in from the rim */
            static const float w[7][3] = {{.8f,.1f,.1f},{.1f,.8f,.1f},{.1f,.1f,.8f},{.45f,.45f,.1f},{.1f,.45f,.45f},{.45f,.1f,.45f},{.334f,.333f,.333f}};
            float u = c[0]->u * w[k][0] + c[1]->u * w[k][1] + c[2]->u * w[k][2], x = c[0]->v * w[k][0] + c[1]->v * w[k][1] + c[2]->v * w[k][2];
            if (ship_page_colour(s->slot, u, x, rgb)) { ++n; for (UINT q = 0; q < 3; ++q) tint[q] += rgb[q]; }
        }
        for (UINT q = 0; q < 3; ++q) {
            tint[q] = n ? tint[q] / (float)n : 0.25f;
            for (UINT k = 0; k < 3; ++k) sum[q] += (c[k]->color >> (16 - q * 8)) & 255;
        }
        ship_surface_light(tint, (sum[0] / 3) << 16 | (sum[1] / 3) << 8 | sum[2] / 3, s->light);
        if (lb_baked_active && !rt_scn_objs[s->object].is_sign) {
            for (UINT q = 0; q < 3; ++q) s->light[q] = rt_tri_emit[t * 3 + q] * (0.28f + 0.72f * tint[q]) * p->rt_ship_bounce; /* (rt_ship_bounce: the bake's light comes out dimmer than the scenery's own) */
        }
    }
}
/* The light where a ship flies, at twelve places across its hull: the road's own under
 * each, as it was traced and baked - its hue, the lamps and the shadows it lies in - and
 * whether the sun gets there. It is the game's trademark that a ship takes the colour of
 * where it is; the game takes it from one face, whole. */
#define FIELD_ACROSS 3u
#define FIELD_ALONG 4u
#define FIELD_CELLS (FIELD_ACROSS * FIELD_ALONG)
#define FIELD_HALF_WIDTH 250.0f
#define FIELD_HALF_LENGTH 380.0f
typedef struct ShipField { float light[FIELD_CELLS][4], near_by[FIELD_CELLS][4], now[FIELD_CELLS][4]; UINT at; BOOL valid; RtVec3 pos; } ShipField; /* tints, and the sun; followed in two steps, so it sets off gently */
static ShipField ship_field[15 + PROP_SLOTS];
static void ship_probes_reset(void) {
    for (UINT i = 0; i < 15; ++i) ship_probe[i].valid = ship_field[i].valid = FALSE;
    for (UINT i = 0; i < PROP_SLOTS; ++i) ship_probe[17 + i].valid = ship_field[15 + i].valid = FALSE;
    for (UINT f = 0; ship_face_tint && f < SCENE_TRACK_MAX_FACES; ++f) ship_face_tint[f][0] = -1.0f;
}
static void pad_throws(UINT f, float *rgb); /* pads.c */
static void ship_radiance(const SceneTrackProfile *p, RtVec3 o, RtVec3 d, float *rgb) {
    float t; int tri;
    if (rt_bvh_closest(o, d, 60.0f, 40000.0f, &t, &tri)) {
        const RtTriSource *s = rt_tri_source + tri;
        if (s->face != 0xffffffffu) {
            static const float plain[3] = {0.10f, 0.10f, 0.12f};
            const float *tint = ship_face_tint && s->face < SCENE_TRACK_MAX_FACES && ship_face_tint[s->face][0] >= 0 ? ship_face_tint[s->face] : plain;
            ship_surface_light(tint, rt_track_colors[s->face * RT_GRID_VERTS + 12], rgb);
            pad_throws(s->face, rgb);
        } else for (UINT q = 0; q < 3; ++q) rgb[q] = s->light[q];
        return;
    }
    if (p->rt_mode == SCENE_RT_DAY_PRESERVE) { /* Talon's Reach: its own lamp-lit hall */
        ship_sky_at(d.x, d.z, rgb);
        for (UINT q = 0; q < 3; ++q) rgb[q] *= d.y > 0 ? 1.3f : 0.4f;
    } else if (p->rt_mode == SCENE_RT_NIGHT_LOCAL) {
        float u = 0.5f + 0.5f * d.y;
        rgb[0] = 0.016f + 0.012f * u; rgb[1] = 0.020f + 0.018f * u; rgb[2] = 0.034f + 0.036f * u;
    } else {
        float u = light_smoothstep(-0.05f, 0.55f, d.y), k = p->rt_sky_fill * (d.y < -0.05f ? 0.25f : 1.0f);
        rgb[0] = (0.66f - 0.36f * u) * k; rgb[1] = (0.70f - 0.24f * u) * k; rgb[2] = 0.74f * k;
    }
}
static const ShipProbe *ship_probe_update(int ship, const SceneTrackProfile *p, RtVec3 from,
                                          const RtVec3 *lamp, float (*rgb)[3], UINT lamps, UINT rays) {
    ShipProbe *b = ship_probe + ship;
    RtVec3 moved = rv3_sub(from, b->pos);
    ship_rays_init();
    BOOL fresh = !b->valid || rv3_dot(moved, moved) > 2500.0f * 2500.0f;
    if (fresh) rays = SHIP_RAYS;
    for (UINT i = 0; i < rays; ++i) {
        UINT r = b->at;
        float c[3];
        b->at = (r + 23u) % SHIP_RAYS; /* spread over the sphere, every ray in turn */
        ship_radiance(p, from, ship_ray[r], c);
        for (UINT q = 0; q < 3; ++q) b->light[r][q] = fresh ? c[q] : b->light[r][q] + (c[q] - b->light[r][q]) * 0.30f;
    }
    b->pos = from;
    b->valid = TRUE;
    ship_probe_fit(b, lamp, rgb, lamps, fresh ? 1.0f : 0.045f);
    return b;
}

/* --- Lighting the points --- */
/* A lamp strip: a line through `at` (from the eye) along `along`. A sun: `at` is its direction. */
typedef struct ShipLight { RtVec3 at, along; float rgb[3]; BOOL sun; } ShipLight;
typedef struct ShipShade {
    const float *m;     /* the queue matrix the hull is drawn with */
    float eye_z, turn[9];
    const ShipProbe *probe;
    const ShipLight *lights;
    UINT light_count;
    BYTE away[ICON_MESH_TRIS]; /* panels seen from behind */
    float metal, shine, exhaust;
    float horizon;      /* the least its mirrored horizon falls to (rt_ship_horizon; 0: as it falls) */
    float cell[FIELD_CELLS][4]; /* the light across the hull, and the sun: ship_field_update */
    float sun_weight;   /* how far the sun and its shadows show on the metal */
    RtVec3 sun_dir;
    float relief;       /* how deep its panels are cut */
    float lean[2];      /* the light at the point last shaded, along its page */
    float glances;      /* and how much of what is seen there is thrown back by it, and not its paint */
} ShipShade;
static RtVec3 ship_to_world(const ShipShade *s, RtVec3 v) { /* camera space, Y-down, to the world, Y-up */
    const float *t = s->turn;
    return rv3(v.x * t[0] + v.y * t[1] + v.z * t[2], -(v.x * t[3] + v.y * t[4] + v.z * t[5]), v.x * t[6] + v.y * t[7] + v.z * t[8]);
}
static float ship_frame_seconds = 1.0f / 60.0f;
/* The baked light at a point of a track face. */
static void ship_face_light(UINT f, RtVec3 at, float *rgb) {
    const BYTE *fp = rt_baked_track_ptr + f * 20;
    RtVec3 a = rt_tr_verts[*(const WORD *)fp], b = rt_tr_verts[*(const WORD *)(fp + 2)], c = rt_tr_verts[*(const WORD *)(fp + 4)], d = rt_tr_verts[*(const WORD *)(fp + 6)];
    RtVec3 u = rv3_mul(rv3_add(rv3_sub(b, a), rv3_sub(c, d)), 0.5f), w = rv3_mul(rv3_add(rv3_sub(d, a), rv3_sub(c, b)), 0.5f);
    RtVec3 off = rv3_sub(at, rv3_mul(rv3_add(rv3_add(a, b), rv3_add(c, d)), 0.25f));
    float uu = rv3_dot(u, u), uw = rv3_dot(u, w), ww = rv3_dot(w, w), ou = rv3_dot(off, u), ow = rv3_dot(off, w), det = uu * ww - uw * uw;
    float x = 0.5f, y = 0.5f;
    if (det > 1.0f) { x += (ou * ww - ow * uw) / det; y += (ow * uu - ou * uw) / det; }
    x = light_clamp(x, 0, 0.9999f) * (float)RT_SUB; y = light_clamp(y, 0, 0.9999f) * (float)RT_SUB;
    UINT ix = (UINT)x, iy = (UINT)y;
    float fx = x - (float)ix, fy = y - (float)iy;
    const DWORD *g = rt_track_colors + f * RT_GRID_VERTS + iy * RT_GRID + ix;
    for (UINT q = 0; q < 3; ++q) {
        UINT shift = 16 - q * 8;
        float top = (float)(g[0] >> shift & 255) * (1 - fx) + (float)(g[1] >> shift & 255) * fx;
        float low = (float)(g[RT_GRID] >> shift & 255) * (1 - fx) + (float)(g[RT_GRID + 1] >> shift & 255) * fx;
        float v = (top * (1 - fy) + low * fy) * (1.0f / 255.0f);
        rgb[q] = v * v; /* as light, near enough */
    }
    pad_throws(f, rgb);
}
/* As it tints a hull: its hue - whole where it is a strong one, part of the way where it
 * is nearly white - and how bright, so that a ship still shows between the lamps. */
static void ship_field_tint(const float *light, float *out) {
    float top = light[0] > light[1] ? light[0] : light[1], low = light[0] < light[1] ? light[0] : light[1];
    if (light[2] > top) top = light[2];
    if (light[2] < low) low = light[2];
    float sat = top > 0.0001f ? 1.0f - low / top : 0, w = (0.55f + 0.45f * light_smoothstep(0.35f, 0.90f, sat)) * light_smoothstep(0, 0.0016f, top);
    float strong = light_smoothstep(0.55f, 0.95f, sat), pure = 1.0f + 0.6f * strong; /* the bake's haze taken back out of a strong colour */
    /* Plain light with its shadows; a coloured lamp's, dim as it is, fills a tunnel. */
    float plain = 0.04f + 0.96f * light_pow(top, 0.45f), lamp = 0.08f + 1.36f * top / (top + 0.03f), hue[3], lum;
    float bright = plain + (lamp - plain) * strong;
    for (UINT q = 0; q < 3; ++q) hue[q] = top > 0.0001f ? 1.0f - w * (1.0f - light_pow(light[q] / top, pure)) : 1.0f;
    lum = 0.30f * hue[0] + 0.59f * hue[1] + 0.11f * hue[2];
    float gain = 1.0f / light_sqrt(lum > 0.50f ? lum : 0.50f); /* a colour is darker than white: the eye makes up for half */
    for (UINT q = 0; q < 3; ++q) out[q] = (0.004f + 0.996f * hue[q]) * bright * gain;
}
static void ship_field_update(int ship, ShipShade *s, const BYTE *entry, RtVec3 from, BOOL sun, UINT places) {
    ShipField *f = ship_field + ship;
    RtVec3 moved = rv3_sub(from, f->pos);
    BOOL fresh = !f->valid || rv3_dot(moved, moved) > 2500.0f * 2500.0f;
    RtVec3 wing = ship_to_world(s, rv3(s->m[0], s->m[1], s->m[2])), down = ship_to_world(s, rv3(s->m[4], s->m[5], s->m[6])), nose = ship_to_world(s, rv3(s->m[8], s->m[9], s->m[10]));
    if (rv3_dot(wing, wing) < 0.0001f || rv3_dot(down, down) < 0.0001f || rv3_dot(nose, nose) < 0.0001f) return;
    wing = rv3_norm(wing); down = rv3_norm(down); nose = rv3_norm(nose);
    if (fresh || places > FIELD_CELLS) places = FIELD_CELLS;
    for (UINT i = 0; i < places; ++i) {
        UINT k = f->at, x = k % FIELD_ACROSS, z = k / FIELD_ACROSS, q;
        f->at = (k + 5u) % FIELD_CELLS;
        RtVec3 o = rv3_add(from, rv3_add(rv3_mul(wing, ((float)x * (2.0f / (float)(FIELD_ACROSS - 1u)) - 1.0f) * FIELD_HALF_WIDTH),
                                         rv3_mul(nose, ((float)z * (2.0f / (float)(FIELD_ALONG - 1u)) - 1.0f) * FIELD_HALF_LENGTH)));
        float t, rgb[3]; int tri;
        if (rt_bvh_closest(o, down, 20.0f, 6000.0f, &t, &tri) && rt_tri_source[tri].face < rt_baked_face_count)
            ship_face_light(rt_tri_source[tri].face, rv3_add(o, rv3_mul(down, t)), rgb);
        else for (q = 0; q < 3; ++q) { /* over nothing: the game's own, brought to the bake's level */
            float v = *(const UINT *)(entry + 0x58) ? (float)entry[0x5c + q] * (1.5f / 255.0f) : 1.0f;
            rgb[q] = v < 1.0f ? v * v : 1.0f;
        }
        ship_field_tint(rgb, f->light[k]);
        f->light[k][3] = sun && !rt_bvh_occluded(o, rt_ctx.sun_dir, 60.0f, 120000.0f) ? 1.0f : 0;
    }
    float share = fresh ? 1.0f : ship_frame_seconds / (ship_frame_seconds + 0.065f);
    f->pos = from;
    f->valid = TRUE;
    for (UINT k = 0; k < FIELD_CELLS; ++k) {
        for (UINT q = 0; q < 4; ++q) {
            f->near_by[k][q] += (f->light[k][q] - f->near_by[k][q]) * share;
            f->now[k][q] += (f->near_by[k][q] - f->now[k][q]) * share;
            s->cell[k][q] = f->now[k][q];
        }
    }
}
/* What falls on a point of the hull, between the places. */
static __inline__ __m128 ship_field_at(const ShipShade *s, RtVec3 p) {
    float x = (light_clamp(p.x * (4096.0f / FIELD_HALF_WIDTH), -1, 1) + 1.0f) * 0.5f * (float)(FIELD_ACROSS - 1u);
    float z = (light_clamp(p.z * (4096.0f / FIELD_HALF_LENGTH), -1, 1) + 1.0f) * 0.5f * (float)(FIELD_ALONG - 1u);
    UINT ix = (UINT)x, iz = (UINT)z;
    if (ix > FIELD_ACROSS - 2u) ix = FIELD_ACROSS - 2u;
    if (iz > FIELD_ALONG - 2u) iz = FIELD_ALONG - 2u;
    float fx = x - (float)ix, fz = z - (float)iz;
    fx = fx * fx * (3.0f - 2.0f * fx); fz = fz * fz * (3.0f - 2.0f * fz); /* no creases at the places */
    const float *a = s->cell[iz * FIELD_ACROSS + ix], *b = a + FIELD_ACROSS * 4u;
    __m128 a0 = _mm_loadu_ps(a), b0 = _mm_loadu_ps(b), wx = _mm_set1_ps(fx);
    __m128 c = _mm_add_ps(a0, _mm_mul_ps(_mm_sub_ps(_mm_loadu_ps(a + 4), a0), wx));
    __m128 d = _mm_add_ps(b0, _mm_mul_ps(_mm_sub_ps(_mm_loadu_ps(b + 4), b0), wx));
    return _mm_add_ps(c, _mm_mul_ps(_mm_sub_ps(d, c), _mm_set1_ps(fz)));
}
static void ship_shade_setup(ShipShade *s, const BYTE *entry, const float *view, const BYTE *camera) {
    float cam[16];
    s->m = (const float *)entry;
    s->eye_z = view[10] != 0 ? -view[14] / view[10] : 0;
    BOOL turned = camera && precise_transform(cam, camera, 0) && cam[0] * cam[0] + cam[1] * cam[1] + cam[2] * cam[2] > 0.25f;
    for (UINT k = 0; k < FIELD_CELLS; ++k) for (UINT q = 0; q < 4; ++q) s->cell[k][q] = 1.0f;
    s->sun_weight = 0;
    s->sun_dir = rv3(0, 1, 0);
    for (UINT r = 0; r < 3; ++r) for (UINT c = 0; c < 3; ++c) s->turn[r * 3 + c] = turned ? cam[r * 4 + c] : (r == c ? 1.0f : 0.0f);
}
static DWORD ship_colour(const float *c) {
    return 0xff000000u | (DWORD)(light_clamp(c[0], 0, 1) * 255.0f + 0.5f) << 16 |
           (DWORD)(light_clamp(c[1], 0, 1) * 255.0f + 0.5f) << 8 | (DWORD)(light_clamp(c[2], 0, 1) * 255.0f + 0.5f);
}
/* The exhaust's light on the hull: its colour, linear, and how far it carries. */
#define SHIP_EXHAUST_REACH 480.0f
static const float ship_exhaust_rgb[3] = {0.06f, 0.22f, 1.0f}; /* not pure: a light shows the colours it falls on */
/* Encoded as the screen is, past full: up to 2.57 at eight times full. */
static float ship_shown_table[1026];
static float ship_shown(float l) {
    if (ship_shown_table[1024] == 0)
        for (UINT i = 0; i <= 1025; ++i) { float q = (float)i / 1024.0f; ship_shown_table[i] = light_pow(q * q, 1.0f / 2.2f) * 2.5733f; }
    float q = light_sqrt(light_clamp(l * 0.125f, 0, 1)) * 1024.0f;
    UINT i = (UINT)q;
    return ship_shown_table[i] + (ship_shown_table[i + 1] - ship_shown_table[i]) * (q - (float)i);
}
static __inline__ __m128 ship_shown_rgb(__m128 l) { /* ship_shown of each */
    __m128 q = _mm_mul_ps(_mm_sqrt_ps(rgb_clamp(_mm_mul_ps(l, _mm_set1_ps(0.125f)))), _mm_set1_ps(1024.0f));
    __m128i i = _mm_cvttps_epi32(q);
    int n[4] __attribute__((aligned(16)));
    _mm_store_si128((__m128i *)n, i);
    const float *t = ship_shown_table;
    __m128 a = _mm_setr_ps(t[n[0]], t[n[1]], t[n[2]], 0), b = _mm_setr_ps(t[n[0] + 1], t[n[1] + 1], t[n[2] + 1], 0);
    return _mm_add_ps(a, _mm_mul_ps(_mm_sub_ps(b, a), _mm_sub_ps(q, _mm_cvtepi32_ps(i))));
}
static void ship_shown_ready(void) { if (ship_shown_table[1024] == 0) ship_shown(0); }
#ifndef SHIP_ROUGH
#define SHIP_ROUGH 0.22f     /* how broad its highlights are */
#define SHIP_BRIGHT 1.30f
#define SHIP_LIFT 0.15f      /* of their own colour, not the paint's */
#define SHIP_LIFT_MOST 0.13f
#define SHIP_ALONG 0.07f
#endif
static BOOL ship_shade_point(ShipShade *s, const ShipMesh *m, UINT v, LitVertex *hull, LitVertex *gleam, LitVertex *mirror, LitVertex *glass) {
    const float *x = s->m;
    RtVec3 p = m->pos[v], n = m->normal[v];
    RtVec3 rel = rv3_mul(ship_to_world(s, rv3(p.x * x[0] + p.y * x[4] + p.z * x[8] + x[12],
                                              p.x * x[1] + p.y * x[5] + p.z * x[9] + x[13],
                                              p.x * x[2] + p.y * x[6] + p.z * x[10] + x[14] - s->eye_z)), 4096.0f);
    RtVec3 N = rv3_norm(ship_to_world(s, rv3(n.x * x[0] + n.y * x[4] + n.z * x[8], n.x * x[1] + n.y * x[5] + n.z * x[9],
                                             n.x * x[2] + n.y * x[6] + n.z * x[10])));
    RtVec3 V = rv3_norm(rv3_mul(rel, -1.0f));
    /* The side of the panel that faces the eye, decided for the whole panel: only
     * edge-on, where nothing shows, can it turn over. A bowed corner that would
     * look away from the eye is eased back to it. */
    float open = m->open[v];
    if (s->away[v / SHIP_PTS]) N = rv3_mul(N, -1.0f);
    float ndv = rv3_dot(N, V);
    if (ndv < 0.12f) {
        float lean = 0.12f - ndv;
        N = rv3_norm(rv3_add(N, rv3_mul(V, lean > 0.5f ? 0.5f : lean)));
        ndv = rv3_dot(N, V);
        if (ndv < 0.02f) ndv = 0.02f;
    }
    RtVec3 R = rv3_sub(rv3_mul(N, 2.0f * ndv), V);
    __m128 env, l, lit = _mm_setzero_ps(), pane = _mm_setzero_ps(), along = _mm_setzero_ps(), tint = ship_field_at(s, p);
    float sun_here = _mm_cvtss_f32(_mm_shuffle_ps(tint, tint, _MM_SHUFFLE(3, 3, 3, 3)));
    env = ship_probe_light(s->probe, R);
    float graze = 1.0f - ndv;
    BOOL is_hull = lb_baked_active && !m->icon && !m->prop && !m->canopy[v / SHIP_PTS];
    float rim = 1.0f + (is_hull ? 0.24f : 0.18f) * graze * graze * graze;
    /* Metal shows where it looks: up into the lit roof or sky, across at a darker
     * horizon, down at the track. Smooth in the mirrored direction, so it slides. */
    float across = R.y * R.y;
    float look = (m->prop ? 1.05f : (is_hull ? 0.36f : 0.45f))
               + (is_hull ? 1.55f : 1.35f) * s->shine * light_smoothstep(-0.05f, 0.90f, R.y)
               - (is_hull ? 0.32f : 0.24f) * s->shine / (1.0f + across * 44.0f); /* shinier: what it mirrors stands out more, its paint is as bright */
    if (is_hull && s->horizon > 0 && look < s->horizon) look = s->horizon; /* (shinier than 1.125 it went below nothing: black, on the side away from the sun in open snow) */
    /* (what hangs over the road is seen from below: it mirrors that.) */
    if (m->icon) look = 1.12f + 0.75f * light_smoothstep(-0.30f, 0.95f, R.y); /* there is no horizon in a studio */
    l = _mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_add_ps(_mm_set1_ps(is_hull ? 0.025f : 0.05f), _mm_mul_ps(env, _mm_set1_ps(look))), _mm_set1_ps(s->metal)), _mm_set1_ps(0.30f + 0.70f * open)), _mm_set1_ps(rim)), _mm_set1_ps(1.48f)); /* its page is as dark as the paint: the light is not */
    /* And looked at along, it mirrors what is round it, its paint the less. */
    if (!m->icon && !is_hull) along = _mm_mul_ps(env, _mm_set1_ps(SHIP_ALONG * s->metal * s->shine * graze * graze * graze * open * light_smoothstep(-0.15f, 0.75f, R.y + 0.35f)));
    RtVec3 from_light = rv3(0, 0.30f + 0.70f * _mm_cvtss_f32(_mm_shuffle_ps(env, env, _MM_SHUFFLE(1, 1, 1, 1))), 0); /* most of it is overhead */
    /* Highlights as a rough metal shows them: crisp conductor specular modulated by the metal texture itself. */
    for (UINT i = 0; i < s->light_count; ++i) {
        const ShipLight *k = s->lights + i;
        RtVec3 to = k->at;
        float e = 1;
        BOOL local_dir = k->sun && k->along.x > 0.5f;
        if (!k->sun) {
            /* The point of the strip nearest the mirrored ray. */
            RtVec3 c = rv3_sub(k->at, rel);
            float ra = rv3_dot(R, k->along), rc = rv3_dot(R, c), ac = rv3_dot(k->along, c), under = 1.0f - ra * ra;
            /* A ray along the strip has no nearest point: eased to the strip's middle. */
            float t = (ra * rc - ac) * under / (under * under + 0.06f);
            t = t / (1.0f + rt_fabs(t) * (1.0f / 5200.0f));
            to = rv3_add(c, rv3_mul(k->along, t));
            float d2 = rv3_dot(to, to);
            to = rv3_mul(to, 1.0f / light_sqrt(d2 > 1.0f ? d2 : 1.0f));
            e = 9.0e6f / (d2 + 4.0e6f);
        }
        float ndl = rv3_dot(N, to) * 0.9f + 0.1f; /* wrapped: rolls off, never snaps off */
        if (ndl <= 0) continue;
        RtVec3 H = rv3_norm(rv3_add(to, V));
        float nh = rv3_dot(N, H), lh = rv3_dot(to, H);
        if (nh < 0) nh = 0;
        /* Conductor brushed-metal lobe: tighter peak modulated by metal albedo texture (never unmodulated leather sheen). */
        float rough = m->icon ? 0.15f : (is_hull ? 0.135f : SHIP_ROUGH), q2 = 1.0f - nh * nh * (1.0f - rough);
        float bright = m->icon ? 0.85f : (is_hull ? SHIP_BRIGHT * 1.48f : SHIP_BRIGHT);
        float spec = ndl * (rough * 0.318310f / (q2 * q2)) / (4.0f * lh * lh + 0.55f) * bright;
        spec *= e * s->shine * (0.25f + 0.75f * open);
        if (k->sun && !local_dir) { spec *= sun_here; e = sun_here; }
        __m128 rgb = rgb_load(k->rgb);
        if (!local_dir || is_hull) {
            lit = _mm_add_ps(lit, _mm_mul_ps(rgb, _mm_set1_ps(spec)));
            from_light = rv3_add(from_light, rv3_mul(to, (k->rgb[0] * 0.35f + k->rgb[1] * 0.50f + k->rgb[2] * 0.15f) * e * (k->sun ? 1.0f : 0.7f)));
        }
        if (glass && !local_dir) { /* a pane's own: small and bright (glass cockpit untouched) */
            float g2 = 1.0f - nh * nh * (1.0f - 0.03f); /* (broad enough that the panels' points all see it come and go together: no flicker) */
            float shine = ndl * (0.03f * 0.318310f / (g2 * g2)) * 0.0055f * e * s->shine;
            pane = _mm_add_ps(pane, _mm_mul_ps(rgb, _mm_set1_ps(shine)));
        }
    }
    if (s->relief > 0) {
        float thrown[4], paint[4];
        _mm_storeu_ps(thrown, lit); _mm_storeu_ps(paint, l);
        float a = thrown[0] + 2.0f * thrown[1] + thrown[2], b = paint[0] + 2.0f * paint[1] + paint[2];
        s->glances = a / (a + 0.55f * b + 0.02f);
        /* What leans to the light mirrors more of it: which way that is, on the page. */
        const RtVec3 *way = m->ways[v / SHIP_PTS];
        RtVec3 to = rv3_norm(from_light);
        for (UINT q = 0; q < 2; ++q) {
            RtVec3 w = way[q];
            w = ship_to_world(s, rv3(w.x * x[0] + w.y * x[4] + w.z * x[8], w.x * x[1] + w.y * x[5] + w.z * x[9], w.x * x[2] + w.y * x[6] + w.z * x[10]));
            float l2 = rv3_dot(w, w);
            s->lean[q] = l2 > 1e-12f ? rv3_dot(w, to) / light_sqrt(l2) : 0;
        }
    }
    /* The sun on the sides that face it, and the shadows across them. */
    float shade = 1;
    if (s->sun_weight > 0) {
        float ndl = light_clamp((rv3_dot(N, s->sun_dir) + 0.25f) / 1.25f, 0, 1);
        shade = 1.0f - 0.65f * s->sun_weight + 1.30f * s->sun_weight * ndl * sun_here;
    }
    /* It takes the colour of where it is. Its engine's light does not. */
    l = _mm_mul_ps(l, _mm_mul_ps(tint, _mm_set1_ps(shade)));
    lit = _mm_mul_ps(lit, tint); along = _mm_mul_ps(along, tint); pane = _mm_mul_ps(pane, tint); env = _mm_mul_ps(env, tint);
    if (s->exhaust > 0) {
        /* The flare's light, where project_ship_glow puts it: a big, close blue light,
         * so it wraps round edges. It lights the paint, and is not laid over it: only
         * round the nozzle itself does the air seem to glow. */
        RtVec3 d = rv3(-p.x * 4096.0f, -(15.0f + (float)glow_up_offset) - p.y * 4096.0f,
                       -(420.0f + (float)glow_aft_offset) - p.z * 4096.0f);
        float d2 = rv3_dot(d, d);
        if (d2 < SHIP_EXHAUST_REACH * SHIP_EXHAUST_REACH) {
            float dist = light_sqrt(d2 > 1.0f ? d2 : 1.0f), side = s->away[v / SHIP_PTS] ? -1.0f : 1.0f;
            /* A glow as wide as the tail lights all that is near it, not one panel and not
             * the next: the hull's own roundness counts for more than each panel's tilt. */
            RtVec3 round = rv3_norm(rv3_add(rv3_mul(n, side * 0.45f), rv3_norm(p)));
            float facing = 0.14f + 0.86f * light_clamp((rv3_dot(round, d) / dist + 0.35f) / 1.35f, 0, 1);
            float edge = 1.0f - d2 / (SHIP_EXHAUST_REACH * SHIP_EXHAUST_REACH);
            float k = s->exhaust * facing * edge * edge / (1.0f + d2 * (1.0f / (66.0f * 66.0f)));
            l = _mm_add_ps(l, _mm_mul_ps(_mm_mul_ps(rgb_load(ship_exhaust_rgb), _mm_set1_ps(k)), _mm_set1_ps(2.2f))); /* on the paint, as any light; the halo is the glow */
        }
    }
    if (m->canopy[v / SHIP_PTS]) l = _mm_add_ps(_mm_mul_ps(_mm_set1_ps(0.14f), tint), _mm_mul_ps(l, _mm_set1_ps(0.55f))); /* the cockpit behind its panes; what they mirror is added */
    __m128 base = ship_shown_rgb(rgb_clamp(l)), over = rgb_clamp(_mm_sub_ps(ship_shown_rgb(_mm_add_ps(l, lit)), base));
    BOOL plain = (m->icon || m->prop) && m->slot[v / SHIP_PTS] + 1u == m->sets;
    if (m->icon || plain) {
        const BYTE *c = m->paint[v];
        __m128 paint = _mm_mul_ps(_mm_setr_ps((float)c[0], (float)c[1], (float)c[2], 0), _mm_set1_ps(1.0f / 255.0f));
        base = _mm_mul_ps(base, paint); over = _mm_mul_ps(over, paint);
    }
    BOOL most = (_mm_movemask_ps(_mm_cmpgt_ps(over, _mm_set1_ps(0.012f))) & 7) != 0;
    /* A little of it is the light's own colour, whatever the paint's (off for baked rough-metal hulls so dark engine parts never turn leathery). */
    __m128 lifts = is_hull ? _mm_setzero_ps() : _mm_min_ps(_mm_mul_ps(ship_shown_rgb(rgb_clamp(_mm_mul_ps(_mm_add_ps(lit, along), _mm_set1_ps(0.5f)))), _mm_set1_ps(SHIP_LIFT)), _mm_set1_ps(SHIP_LIFT_MOST));
    if (m->icon && glass) { /* an icon's studio */
        RtVec3 half = rv3_add(R, rv3(0, 0, -1.0f));
        float n2 = rv3_dot(half, half), k = s->shine * (0.35f + 0.65f * open) * (plain ? 0.80f : 0.30f);
        half = n2 > 0.0025f ? rv3_mul(half, 1.0f / light_sqrt(n2)) : rv3(N.x, N.y, 0);
        float shown[3];
        for (UINT q = 0; q < 3; ++q) shown[q] = k * (float)m->paint[v][q] * (1.0f / 255.0f);
        *glass = (LitVertex){0};
        glass->x = p.x; glass->y = p.y; glass->z = p.z;
        glass->reserved = ICON_SHINE_TAG;
        glass->u = 0.5f + 0.5f * half.x; glass->v = 0.5f - 0.5f * half.y;
        glass->color = ship_colour(shown);
        glass = 0;
    }
    hull->x = p.x; hull->y = p.y; hull->z = p.z;
    hull->reserved = plain ? ICON_METAL_TAG : SHIP_METAL_TAG;
    hull->specular = 0;
    hull->u = m->uv[v][0]; hull->v = m->uv[v][1];
    hull->color = rgb_colour(base);
    *gleam = *hull;
    gleam->reserved = plain ? ICON_GLEAM_TAG : SHIP_GLEAM_TAG;
    gleam->color = rgb_colour(over);
    gleam->specular = m->icon || plain || m->canopy[v / SHIP_PTS] || game[0x519290] ? 0 : rgb_colour(lifts) & 0xffffffu; /* not in a screen fade */
    if (gleam->specular & 0xfcfcfcu) most = TRUE;
    if (mirror) {
        float k = (0.35f + 0.50f * graze * graze) * (0.45f + 0.55f * light_smoothstep(-0.50f, 0.40f, R.y));
        over = _mm_mul_ps(_mm_set1_ps(k), rgb_clamp(_mm_add_ps(_mm_set1_ps(0.55f), env)));
        *mirror = *hull;
        mirror->reserved = SHIP_MIRROR_TAG;
        mirror->color = rgb_colour(over);
        mirror->u = 0.5f + 0.5f * light_clamp(R.x, -1, 1);
        mirror->v = 0.5f + 0.5f * light_clamp(R.z, -1, 1);
    }
    if (glass) {
        float sky[3], g = 1.0f - ndv, fresnel = 0.18f + 0.82f * g * g * g * g, up = light_smoothstep(-0.25f, 0.35f, R.y);
        ship_sky_at(R.x, R.z, sky);
        __m128 there = _mm_add_ps(_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(rgb_load(sky), tint), _mm_set1_ps(up)), _mm_set1_ps(0.54f)), _mm_mul_ps(env, _mm_set1_ps(0.10f))); /* glass: more of the sky than paint gives back; of the track rushing by, little, or it flickers */
        over = _mm_sub_ps(ship_shown_rgb(_mm_add_ps(_mm_mul_ps(_mm_set1_ps(fresnel), there), pane)), _mm_set1_ps(0.05f));
        over = _mm_min_ps(_mm_max_ps(over, _mm_setzero_ps()), _mm_set1_ps(0.95f));
        *glass = *hull;
        glass->specular = 0;
        glass->reserved = SHIP_GLASS_TAG;
        glass->color = rgb_colour(over);
    }
    return most;
}
static void ship_metal_entry(const BYTE *entry, const LitVertex *verts, UINT count, const ShadowList *lists) {
    int at = *(int *)(game + 0x53f19c);
    if (at < 1 || at + 1 > 4096) return;
    BYTE *extra = render_entries + at * 96;
    copy(extra, entry, 96);
    *(UINT *)(extra + 0x40) = 0;
    *(const LitVertex **)(extra + 0x48) = verts;
    *(UINT *)(extra + 0x4c) = count;
    *(const ShadowList **)(extra + 0x50) = lists;
    *(UINT *)(extra + 0x54) = 1; /* the blended half of the native buckets */
    *(UINT *)(extra + 0x58) = 0;
    *(int *)(game + 0x53f19c) = at + 1;
}
/* The exhaust's light as it is seen: a round, soft halo at the nozzle, facing the eye
 * and screened over everything behind it, so it has no panels, edges or paint of its
 * own. A small white heart and a fast fall: an even blue disc would be smoke. */
#define SHIP_HALO_SPOKES 16u
#define SHIP_HALO_RINGS 7u
static const float ship_halo_at[SHIP_HALO_RINGS] = {0.035f, 0.08f, 0.15f, 0.26f, 0.42f, 0.66f, 1.0f};
static ShadowTriangle ship_halo_triangles[SHIP_HALO_SPOKES * (2u * SHIP_HALO_RINGS - 1u)];
static ShadowList ship_halo_lists[32];
static DWORD ship_halo_serial[15]; /* when each ship was last drawn as metal: ship_trail.c */
static void ship_halo(const BYTE *entry, const ShipShade *s) {
    const float *x = s->m;
    float level = s->exhaust, p[3], local[3] = {0, -(15.0f + (float)glow_up_offset) / 4096.0f, -(430.0f + (float)glow_aft_offset) / 4096.0f};
    if (level < 0.02f) return;
    for (UINT q = 0; q < 3; ++q) p[q] = local[1] * x[4 + q] + local[2] * x[8 + q] + x[12 + q];
    float deep = p[2] - s->eye_z;
    if (deep < 0.03f || deep > 4.0f) return;
    if (!ship_halo_lists[0].count) {
        UINT n = 0;
        for (UINT k = 0; k < SHIP_HALO_SPOKES; ++k) {
            UINT j = (k + 1u) % SHIP_HALO_SPOKES;
            ship_halo_triangles[n++] = (ShadowTriangle){(WORD)(1 + k), (WORD)(1 + j), 0, 0};
            for (UINT r = 0; r + 1 < SHIP_HALO_RINGS; ++r) {
                WORD a = (WORD)(1 + r * SHIP_HALO_SPOKES + k), b = (WORD)(1 + r * SHIP_HALO_SPOKES + j), c = (WORD)(b + SHIP_HALO_SPOKES), d = (WORD)(a + SHIP_HALO_SPOKES);
                ship_halo_triangles[n++] = (ShadowTriangle){c, b, a, 0};
                ship_halo_triangles[n++] = (ShadowTriangle){d, c, a, 0};
            }
        }
        ship_halo_lists[0].triangles = ship_halo_triangles;
        ship_halo_lists[0].count = n;
    }
    UINT count = 1u + SHIP_HALO_SPOKES * SHIP_HALO_RINGS;
    LitVertex *v = ship_metal_alloc(count);
    if (!v) return;
    /* A little nearer than the nozzle, along the line of sight: in front of the tail. */
    float nearer = 1.0f - (90.0f / 4096.0f) / deep, size = (0.30f + 0.70f * level) * 420.0f / 4096.0f * nearer;
    if (nearer < 0.5f) nearer = 0.5f;
    float at[3] = {p[0] * nearer, p[1] * nearer, s->eye_z + deep * nearer};
    for (UINT i = 0; i < count; ++i) {
        float r = 0, sn = 0, cs = 1, c[3];
        if (i) {
            r = ship_halo_at[(i - 1u) / SHIP_HALO_SPOKES];
            rt_sincos((float)((i - 1u) % SHIP_HALO_SPOKES) * (6.2831853f / (float)SHIP_HALO_SPOKES), &sn, &cs);
        }
        float edge = 1.0f - r * r, k = light_sqrt(level) * edge * edge * (0.90f / (1.0f + r * r * (1.0f / (0.060f * 0.060f))) + 0.30f / (1.0f + r * r * (1.0f / (0.20f * 0.20f))));
        c[0] = 0.015f * k + 0.50f * k * k * k * k; c[1] = 0.12f * k + 0.50f * k * k * k; c[2] = 1.25f * k; /* white only at the heart */
        rt_zero(v + i, sizeof(*v));
        v[i].x = at[0] + cs * r * size; v[i].y = at[1] + sn * r * size; v[i].z = at[2];
        v[i].reserved = SHIP_HALO_TAG;
        v[i].color = ship_colour(c);
    }
    int at_entry = *(int *)(game + 0x53f19c);
    ship_metal_entry(entry, v, count, ship_halo_lists);
    if (*(int *)(game + 0x53f19c) == at_entry) return;
    float *m = (float *)(render_entries + at_entry * 96);
    for (UINT i = 0; i < 16; ++i) m[i] = i % 5u ? 0.0f : 1.0f; /* its points are the camera's already */
}
static BOOL ship_mesh_relief(const ShipMesh *m) { /* is there any for its pages? */
    for (UINT t = 0; t < m->tris; ++t) if (ship_relief_ready(m->slot[t])) return TRUE;
    return FALSE;
}
/* A hull's relief: its height brightens it, and a hair towards the light darkens it as much.
 * Where it is flat the two are the same and nothing is left of them; what leans to the
 * light comes out lighter, and what leans away darker. */
#define RELIEF_STEP (2.00f / 512.0f) /* of its page */
static void ship_relief_point(const ShipShade *s, float open, const LitVertex *hull, LitVertex *bump, LitVertex *dent) {
    float along = s->lean[0], down = s->lean[1], far_over = light_sqrt(along * along + down * down);
    /* A normal map is seen by what light does on it: where none glances off, the paint is as it is. */
    float k = light_clamp(s->relief * (lb_baked_active ? 1.24f : 1.15f) * (0.35f + 0.65f * open) * light_clamp(far_over, 0, 1) * light_smoothstep(0.04f, 0.55f, s->glances), 0, lb_baked_active ? 0.66f : 0.62f); /* (what is more could not be made up for) */
    if (open <= 0) k = 0;
    UINT less = (UINT)(k * 255.0f + 0.5f), more = (UINT)(light_clamp(k / (1.0f - 0.5f * k), 0, 1) * 255.0f + 0.5f); /* even at middle height */
    *bump = *hull;
    bump->reserved = SHIP_BUMP_TAG;
    bump->color = 0xff000000u | more * 0x10101u;
    *dent = *hull;
    dent->reserved = SHIP_DENT_TAG;
    dent->color = 0xff000000u | less * 0x10101u;
    dent->u += along * RELIEF_STEP;
    dent->v += down * RELIEF_STEP;
}
/* Replace the queued hull by its metal, and queue its other layers. */
static BOOL ship_metal_submit(int before, const ShipMesh *m, ShipShade *s, BOOL fine) {
    BYTE *entry = render_entries + before * 96;
    const float *x = s->m;
    for (UINT t = 0; t < m->tris; ++t) {
        RtVec3 p = m->pos[t * SHIP_PTS], n = m->face[t];
        float vx = p.x * x[0] + p.y * x[4] + p.z * x[8] + x[12], vy = p.x * x[1] + p.y * x[5] + p.z * x[9] + x[13];
        float vz = p.x * x[2] + p.y * x[6] + p.z * x[10] + x[14] - s->eye_z;
        s->away[t] = (n.x * x[0] + n.y * x[4] + n.z * x[8]) * vx + (n.x * x[1] + n.y * x[5] + n.z * x[9]) * vy +
                     (n.x * x[2] + n.y * x[6] + n.z * x[10]) * vz > 0;
    }
    if (!m->fine_fits) fine = FALSE;
    ship_shown_ready();
    UINT step = fine ? SHIP_PTS : 3, count = m->tris * step, panes = m->canopy_count * step;
    BOOL relief = s->relief > 0 && fine && !m->icon && distance_active && ship_mesh_relief(m);
    if (!relief) s->relief = 0;
    LitVertex *hull = ship_metal_alloc(count * (m->icon ? 3 : 2) + panes * 2);
    if (!hull) return FALSE;
    LitVertex *bump = relief ? ship_metal_alloc(count * 2) : 0, *dent = bump + count;
    if (!bump) relief = FALSE;
    LitVertex *gleam = hull + count, *mirror = gleam + count, *glass = mirror + panes;
    BOOL any = FALSE;
    for (UINT t = 0, g = 0; t < m->tris; ++t) {
        LitVertex *own = 0, *pane = 0;
        if (m->icon) pane = mirror + t * step;
        if (g < m->canopy_count && m->canopy_tri[g] == t) { own = mirror + g * step; pane = glass + g++ * step; }
        for (UINT k = 0; k < step; ++k) {
            UINT i = t * step + k;
            any |= ship_shade_point(s, m, t * SHIP_PTS + k, hull + i, gleam + i, own ? own + k : 0, pane ? pane + k : 0);
            if (relief) ship_relief_point(s, m->canopy[t] ? 0 : m->open[t * SHIP_PTS + k], hull + i, bump + i, dent + i);
        }
    }
    *(LitVertex **)(entry + 0x48) = hull;
    *(UINT *)(entry + 0x4c) = count;
    *(const ShadowList **)(entry + 0x50) = m->lists[fine ? 1 : 0];
    *(UINT *)(entry + 0x58) = 0; /* the game's one colour for it: the light above has it, and the rest */
    if (!distance_active) return TRUE;
    if (any) ship_metal_entry(entry, gleam, count, m->lists[fine ? 1 : 0]);
    if (relief) { /* the darker first: what is light already is not cut off at white */
        ship_metal_entry(entry, dent, count, m->lists[1]);
        ship_metal_entry(entry, bump, count, m->lists[1]);
    }
    if (ship_sky_handle && m->canopy_count) ship_metal_entry(entry, mirror, panes, m->canopy_lists[fine ? 1 : 0]);
    if (m->canopy_count && ship_glass_ready(m->glass_slot)) ship_metal_entry(entry, glass, panes, m->glass_lists[fine ? 1 : 0]);
    if (m->icon && ship_studio_handle) ship_metal_entry(entry, mirror, count, m->lists[fine ? 1 : 0]);
    if (s->exhaust > 0) ship_halo(entry, s);
    return TRUE;
}

/* --- Race ships --- */
#define SHIP_METAL_FAR 16000.0f
/* A strip of lamps high over a hull, level, along its own heading: in Talon's
 * Reach's hall the lamps run over the track. Fixed lamps would strobe at speed. */
static void ship_strip(ShipLight *l, RtVec3 over, RtVec3 heading, float r, float g, float b) {
    heading.y *= 0.35f;
    l->at = rv3_add(over, rv3(0, 2300.0f, 0));
    l->along = rv3_dot(heading, heading) > 0.0001f ? rv3_norm(heading) : rv3(0, 0, 1);
    l->rgb[0] = r; l->rgb[1] = g; l->rgb[2] = b;
    l->sun = FALSE;
}
static BOOL ship_metal_draw(int before, const BYTE *object, int ship, const LitVertex *verts, UINT count, const SceneTrackProfile *p,
                            RtVec3 from, const RtVec3 *lamp_dir, float (*lamp_rgb)[3], UINT lamps) {
    RtVec3 eye;
    if (p->rt_ship_metal <= 0 || ship < 0 || ship >= 15 || scene_light_capture || !ship_shine_eye(&eye)) return FALSE;
    RtVec3 away = rv3_sub(from, eye);
    float d = light_sqrt(rv3_dot(away, away));
    if (d > SHIP_METAL_FAR) return FALSE;
    const ShipMesh *m = ship_mesh(object, verts, count, p->rt_ship_round);
    if (!m || !ship_mesh_pages(m)) return FALSE;
    ShipLight lights[6];
    ShipShade s;
    s.lights = lights;
    s.light_count = 0;
    float lamp[6][3];
    for (UINT i = 0; i < lamps && i < 6; ++i) for (UINT q = 0; q < 3; ++q) lamp[i][q] = lamp_rgb[i][q] * 0.85f;
    ship_shade_setup(&s, render_entries + before * 96, (const float *)(game + 0x8b210), refresh_camera());
    BOOL night = p->rt_mode == SCENE_RT_NIGHT_LOCAL;
    float reach = m->reach > 0.24f ? m->reach : 0.24f; /* the halo's too */
    view_cull_now();
    BOOL hidden = distance_active && view_misses(s.m[12], s.m[13], s.m[14], reach * 1.1f);
    s.probe = ship_probe_update(ship, p, from, lamp_dir, lamp, (night || lb_baked_active) ? lamps : 0, d < 3000.0f && !hidden ? 16 : (d < 7000.0f && !hidden ? 8 : 4));
    if (!night) {
        float k = p->rt_sun_boost * (p->rt_mode == SCENE_RT_DAY_PRESERVE ? 0.5f : 1.7f);
        ShipLight *l = lights + s.light_count++;
        l->at = rt_ctx.sun_dir; l->along = rv3(0, 0, 0); l->sun = TRUE;
        l->rgb[0] = k; l->rgb[1] = k * 0.96f; l->rgb[2] = k * 0.88f;
    }
    if (p->rt_mode != SCENE_RT_DAY_FULL) {
        RtVec3 heading = ship_to_world(&s, rv3(s.m[8], s.m[9], s.m[10]));
        if (lb_baked_active) ship_strip(lights + s.light_count++, away, heading, 1.25f, 1.30f, 1.45f);
        else if (night) ship_strip(lights + s.light_count++, away, heading, 0.9f, 1.0f, 1.2f);
        else ship_strip(lights + s.light_count++, away, heading, 3.3f, 3.4f, 3.5f);
    }
    if (lb_baked_active && !hidden && d < 4000.0f) {
        /* Feed only the single strongest nearby track light into the sharp conductor specular lobe (hull & engine highlights only) */
        int best_i = -1;
        float best_pk = 0.12f;
        for (UINT i = 0; i < lamps && i < 6; ++i) {
            float pk = lamp_rgb[i][0] > lamp_rgb[i][1] ? lamp_rgb[i][0] : lamp_rgb[i][1];
            if (lamp_rgb[i][2] > pk) pk = lamp_rgb[i][2];
            if (pk > best_pk) { best_pk = pk; best_i = (int)i; }
        }
        if (best_i >= 0 && s.light_count < 6u) {
            float scale = 0.95f / (1.0f + best_pk * 0.75f);
            ShipLight *l = lights + s.light_count++;
            l->at = lamp_dir[best_i];
            l->along = rv3(1.0f, 0, 0); /* marks local directional glint */
            l->sun = TRUE;
            for (UINT q = 0; q < 3; ++q) l->rgb[q] = lamp_rgb[best_i][q] * scale;
        }
    }
    s.metal = p->rt_ship_metal;
    s.shine = p->rt_ship_shine;
    s.horizon = p->rt_ship_horizon;
    s.relief = p->rt_ship_relief * (1.0f - light_smoothstep(2200.0f, 4200.0f, d));
    s.exhaust = p->rt_ship_exhaust * ship_exhaust_level(ship);
    s.sun_dir = rt_ctx.sun_dir;
    s.sun_weight = night ? 0 : (p->rt_mode == SCENE_RT_DAY_PRESERVE ? 0.25f : 0.45f);
    ship_field_update(ship, &s, render_entries + before * 96, from, !night, d < 3000.0f && !hidden ? FIELD_CELLS : (d < 7000.0f && !hidden ? 4u : 2u));
    if (hidden) { /* out of view, hull, halo and all: its light keeps up, at little cost */
        *(int *)(game + 0x53f19c) = before;
        ship_halo_serial[ship] = ui_present_serial;
        return TRUE;
    }
    if (!ship_metal_submit(before, m, &s, d < 2400.0f)) return FALSE;
    ship_halo_serial[ship] = ui_present_serial;
    return TRUE;
}
