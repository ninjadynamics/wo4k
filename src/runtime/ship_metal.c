/* Ships of coloured raw metal: the paint's colours are the metal's own, lit by rays
 * into the track around the ship; the canopy stays glass, mirroring a sky, in a
 * steel frame. No shader: each model is re-cut once into slightly curved panels,
 * lit at their points every frame, and drawn through the game's own render queue
 * in up to three layers:
 *  - the hull: the metal page (ship_metal_texture.c) times the light around it;
 *  - gleam: what the lamps and sun add, times the same page, added;
 *  - the canopy: the sky, per pixel, as screen + screen * sky.
 * All layers use the hull's own points, so their depths agree exactly. The light
 * may only change slowly: it is gathered over many frames, its lamps are one long
 * strip that keeps its place over the ship, and nothing in it switches. */
#define SHIP_METAL_VERTS 49152u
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
#define SHIP_MESH_MODELS 24u
#define SHIP_MESH_TRIS 200u
#define SHIP_MESH_CANOPY 40u
#define SHIP_MESH_POINTS (SHIP_MESH_TRIS * SHIP_PTS)
typedef struct ShipMesh {
    const BYTE *object;
    const LitVertex *verts;
    UINT count;
    DWORD sum, used;
    float round;
    BOOL usable, fine_fits;
    UINT tris, canopy_count, sets;
    RtVec3 face[SHIP_MESH_TRIS];
    BYTE slot[SHIP_MESH_TRIS], canopy[SHIP_MESH_TRIS];
    WORD canopy_tri[SHIP_MESH_CANOPY];
    RtVec3 pos[SHIP_MESH_POINTS], normal[SHIP_MESH_POINTS];
    float uv[SHIP_MESH_POINTS][2], open[SHIP_MESH_POINTS];
    ShadowTriangle coarse[SHIP_MESH_TRIS], fine[SHIP_MESH_TRIS * SHIP_CUTS];
    ShadowTriangle canopy_coarse[SHIP_MESH_CANOPY], canopy_fine[SHIP_MESH_CANOPY * SHIP_CUTS];
    ShadowList lists[2][32], canopy_lists[2][32];
} ShipMesh;
static ShipMesh ship_meshes[SHIP_MESH_MODELS];
static DWORD ship_mesh_built;
static RtVec3 ship_lit_pos(const LitVertex *v) { return rv3(v->x, v->y, v->z); }
static BOOL ship_ray_hits(const ShipMesh *m, RtVec3 o, RtVec3 d, UINT skip) {
    for (UINT t = 0; t < m->tris; ++t) {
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
    return FALSE;
}
static void ship_split(ShadowTriangle *coarse, ShadowTriangle *fine, UINT base) {
    static const BYTE cut[SHIP_CUTS][3] = {{0,3,9},{0,9,8},{1,5,10},{1,10,4},{2,7,11},{2,11,6},
                                           {3,4,10},{3,10,9},{5,6,11},{5,11,10},{7,8,9},{7,9,11},{9,10,11}};
    coarse->a = (WORD)base; coarse->b = (WORD)(base + 1); coarse->c = (WORD)(base + 2); coarse->flags = 0x700;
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
    m->pos[base + to] = rv3_add(rv3_mul(m->pos[base], a), rv3_add(rv3_mul(m->pos[base + 1], b), rv3_mul(m->pos[base + 2], c)));
}
/* How far two panels meet as one surface, by the cosine between them: wholly up
 * to about 40 degrees, less and less beyond, hardly past a right angle. */
static float ship_meets(float c) { return 0.12f + 0.88f * light_smoothstep(-0.15f, 0.76f, c); }
static void ship_mesh_build(ShipMesh *m) {
    const ShadowList *lists = *(const ShadowList *const *)(m->object + 0x1c);
    m->tris = m->canopy_count = 0;
    m->usable = FALSE;
    m->fine_fits = TRUE;
    m->sets = *(const WORD *)(game + 0xc8620) + 1u;
    if (!lists || m->sets > 32) return;
    for (UINT k = 0; k < 2; ++k) for (UINT s = 0; s < 32; ++s) {
        m->lists[k][s].count = 0; m->lists[k][s].triangles = 0;
        m->canopy_lists[k][s].count = 0; m->canopy_lists[k][s].triangles = 0;
    }
    for (UINT s = 0; s < m->sets; ++s) {
        const ShadowTriangle *t = lists[s].triangles;
        UINT first = m->tris;
        for (UINT i = 0; t && i < lists[s].count; ++i) {
            if (t[i].a >= m->count || t[i].b >= m->count || t[i].c >= m->count) continue;
            if (m->tris >= SHIP_MESH_TRIS) return; /* not a ship: leave it as it is */
            const LitVertex *c[3] = {m->verts + t[i].a, m->verts + t[i].b, m->verts + t[i].c};
            UINT n = m->tris, b = n * SHIP_PTS;
            float cu = 0, cv = 0;
            for (UINT k = 0; k < 3; ++k) {
                m->pos[b + k] = ship_lit_pos(c[k]);
                m->uv[b + k][0] = c[k]->u; m->uv[b + k][1] = c[k]->v;
                cu += c[k]->u / 3.0f; cv += c[k]->v / 3.0f;
            }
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
            m->canopy[n] = ship_slot_canopy(s, cu, cv) ? 1 : 0;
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
        if (n * SHIP_CUTS > 1700) m->fine_fits = FALSE; /* the native bucket holds 1800 */
    }
    if (!m->tris) return;
    m->canopy_lists[0][0].count = m->canopy_count; m->canopy_lists[0][0].triangles = m->canopy_coarse;
    m->canopy_lists[1][0].count = m->canopy_count * SHIP_CUTS; m->canopy_lists[1][0].triangles = m->canopy_fine;
    /* The models are drawn without culling, so their winding says nothing: a
     * panel's outside is the side from which fewer rays run into the ship itself. */
    RtVec3 *face = m->face;
    static const float spread[5][2] = {{0,0},{0.6f,0},{-0.6f,0},{0,0.6f},{0,-0.6f}};
    for (UINT t = 0; t < m->tris; ++t) {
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
    for (UINT t = 0; t < m->tris; ++t) for (UINT k = 0; k < 3; ++k) {
        RtVec3 p = m->pos[t * SHIP_PTS + k], near_by = face[t], all = face[t];
        for (UINT o = 0; o < m->tris; ++o) for (UINT q = 0; q < 3 && o != t; ++q) {
            RtVec3 e = m->pos[o * SHIP_PTS + q];
            if (e.x != p.x || e.y != p.y || e.z != p.z) continue;
            float c = rv3_dot(face[o], face[t]);
            if (c > 0.90f) near_by = rv3_add(near_by, face[o]);
            all = rv3_add(all, rv3_mul(face[o], ship_meets(c)));
        }
        /* At the corner fully with its neighbours; inside, part of the way. */
        near_by = rv3_norm(near_by); all = rv3_norm(all);
        m->normal[t * SHIP_PTS + k] = rv3_norm(rv3_add(near_by, rv3_mul(all, 0.6f + m->round * 2.4f)));
        m->normal[t * SHIP_PTS + 9 + k] = rv3_norm(rv3_add(near_by, rv3_mul(all, 0.15f + m->round * 0.75f)));
        /* How much of the sky side a corner sees past the ship's own parts. */
        RtVec3 ctr = rv3_mul(rv3_add(m->pos[t * SHIP_PTS], rv3_add(m->pos[t * SHIP_PTS + 1], m->pos[t * SHIP_PTS + 2])), 1.0f / 3.0f);
        RtVec3 a, b, from = rv3_add(p, rv3_mul(rv3_sub(ctr, p), 0.12f));
        rt_onb(face[t], &a, &b);
        UINT seen = 0;
        for (UINT r = 0; r < 14; ++r) {
            float sn, cs, rad = light_sqrt(rt_halton(r + 1, 2)), z = light_sqrt(1.0f - rad * rad);
            rt_sincos(6.2831853f * rt_halton(r + 1, 3), &sn, &cs);
            RtVec3 d = rv3_add(rv3_mul(face[t], z + 0.05f), rv3_add(rv3_mul(a, rad * cs), rv3_mul(b, rad * sn)));
            if (!ship_ray_hits(m, from, d, t)) ++seen;
        }
        m->open[t * SHIP_PTS + k] = 0.30f + 0.70f * (float)seen / 14.0f;
    }
    for (UINT t = 0; t < m->tris; ++t) for (UINT k = 0; k < 3; ++k) {
        UINT base = t * SHIP_PTS, e = (k + 1) % 3;
        RtVec3 a = m->pos[base + k], b = m->pos[base + e], n = face[t];
        for (UINT o = 0; o < m->tris; ++o) {
            UINT shared = 0;
            for (UINT q = 0; q < 3 && o != t; ++q) {
                RtVec3 c = m->pos[o * SHIP_PTS + q];
                shared += (c.x == a.x && c.y == a.y && c.z == a.z) || (c.x == b.x && c.y == b.y && c.z == b.z);
            }
            float turn = rv3_dot(face[o], face[t]);
            if (shared == 2) n = rv3_add(n, rv3_mul(face[o], ship_meets(turn) * (0.4f + 0.6f * light_clamp(m->round * 2.0f, 0, 1))));
        }
        n = rv3_norm(n);
        for (UINT q = 0; q < 2; ++q) {
            UINT near_corner = q ? e : k, far_corner = q ? k : e;
            m->normal[base + 3 + k * 2 + q] = rv3_norm(rv3_add(n, rv3_mul(m->normal[base + near_corner], 0.35f)));
            m->open[base + 3 + k * 2 + q] = m->open[base + near_corner] * (1.0f - SHIP_EDGE_AT) + m->open[base + far_corner] * SHIP_EDGE_AT;
        }
        m->open[base + 9 + k] = m->open[base + k] * (1.0f - 2.0f * SHIP_BORDER) + (m->open[base + e] + m->open[base + (k + 2) % 3]) * SHIP_BORDER;
    }
    m->usable = TRUE;
}
/* The model's mesh; at most one is cut per frame, the others draw as before meanwhile. */
static ShipMesh *ship_mesh(const BYTE *object, const LitVertex *verts, UINT count, float round) {
    DWORD sum = count;
    for (UINT v = 0; v < count; ++v) {
        const DWORD *w = (const DWORD *)(verts + v);
        sum = (sum ^ w[0] ^ w[1] * 3u ^ w[2] * 7u ^ w[6] * 11u) * 16777619u;
    }
    ShipMesh *m = 0;
    for (UINT i = 0; i < SHIP_MESH_MODELS; ++i) {
        ShipMesh *e = ship_meshes + i;
        if (e->object == object && e->verts == verts && e->count == count && e->sum == sum && e->round == round) {
            e->used = ui_present_serial;
            return e->usable ? e : 0;
        }
        if (!m || (m->count && (!e->count || ui_present_serial - e->used > ui_present_serial - m->used))) m = e;
    }
    if (ship_mesh_built == ui_present_serial + 1u) return 0;
    ship_mesh_built = ui_present_serial + 1u;
    m->object = object; m->verts = verts; m->count = count; m->sum = sum; m->round = round; m->used = ui_present_serial;
    ship_mesh_build(m);
    return m->usable ? m : 0;
}
static BOOL ship_mesh_pages(const ShipMesh *m) {
    for (UINT s = 0; s < m->sets; ++s) if (m->lists[0][s].count && !ship_metal_ready(s)) return FALSE;
    return TRUE;
}

/* --- The light around a ship --- 64 directions into the real track, some of them
 * each frame, fitted to spherical harmonics of the second band (a rough metal's
 * broad reflection) and followed slowly: no single ray, face or lamp passing by
 * shows as a step. */
#define SHIP_RAYS 64u
#define SHIP_SH 9u
typedef struct ShipProbe { float light[SHIP_RAYS][3], sh[SHIP_SH][3], sun; UINT at; DWORD serial; BOOL valid; RtVec3 pos; } ShipProbe;
static ShipProbe ship_probe[16]; /* 15: the menus' ship */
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
static void ship_probe_light(const ShipProbe *p, RtVec3 d, float *rgb) {
    float y[SHIP_SH];
    ship_sh_basis(d, y);
    for (UINT q = 0; q < 3; ++q) {
        float sum = 0;
        for (UINT k = 0; k < SHIP_SH; ++k) sum += p->sh[k][q] * y[k];
        /* Eased, not cut, where the fit dips under nothing. */
        rgb[q] = sum > 0.10f ? sum : 0.05f + (sum > -0.10f ? (sum + 0.10f) * (sum + 0.10f) * 1.25f : 0);
    }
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
static void ship_scenery_colours(void) {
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
    }
}
static void ship_probes_reset(void) {
    for (UINT i = 0; i < 15; ++i) ship_probe[i].valid = FALSE;
    for (UINT f = 0; ship_face_tint && f < SCENE_TRACK_MAX_FACES; ++f) ship_face_tint[f][0] = -1.0f;
}
static void ship_radiance(const SceneTrackProfile *p, RtVec3 o, RtVec3 d, float *rgb) {
    float t; int tri;
    if (rt_bvh_closest(o, d, 60.0f, 40000.0f, &t, &tri)) {
        const RtTriSource *s = rt_tri_source + tri;
        if (s->face != 0xffffffffu) {
            static const float plain[3] = {0.10f, 0.10f, 0.12f};
            const float *tint = ship_face_tint && s->face < SCENE_TRACK_MAX_FACES && ship_face_tint[s->face][0] >= 0 ? ship_face_tint[s->face] : plain;
            ship_surface_light(tint, rt_track_colors[s->face * RT_GRID_VERTS + 12], rgb);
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
static const ShipProbe *ship_probe_update(int ship, const SceneTrackProfile *p, RtVec3 from, float sun,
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
    b->sun = fresh ? sun : b->sun + (sun - b->sun) * 0.035f;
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
    BYTE away[SHIP_MESH_TRIS]; /* panels seen from behind */
    float metal, shine, exhaust;
} ShipShade;
static RtVec3 ship_to_world(const ShipShade *s, RtVec3 v) { /* camera space, Y-down, to the world, Y-up */
    const float *t = s->turn;
    return rv3(v.x * t[0] + v.y * t[1] + v.z * t[2], -(v.x * t[3] + v.y * t[4] + v.z * t[5]), v.x * t[6] + v.y * t[7] + v.z * t[8]);
}
static void ship_shade_setup(ShipShade *s, const BYTE *entry, const float *view, const BYTE *camera) {
    float cam[16];
    s->m = (const float *)entry;
    s->eye_z = view[10] != 0 ? -view[14] / view[10] : 0;
    BOOL turned = camera && precise_transform(cam, camera, 0) && cam[0] * cam[0] + cam[1] * cam[1] + cam[2] * cam[2] > 0.25f;
    for (UINT r = 0; r < 3; ++r) for (UINT c = 0; c < 3; ++c) s->turn[r * 3 + c] = turned ? cam[r * 4 + c] : (r == c ? 1.0f : 0.0f);
}
static DWORD ship_colour(const float *c) {
    return 0xff000000u | (DWORD)(light_clamp(c[0], 0, 1) * 255.0f + 0.5f) << 16 |
           (DWORD)(light_clamp(c[1], 0, 1) * 255.0f + 0.5f) << 8 | (DWORD)(light_clamp(c[2], 0, 1) * 255.0f + 0.5f);
}
/* The exhaust's light on the hull: its colour, linear, and how far it carries. */
#define SHIP_EXHAUST_REACH 900.0f
static const float ship_exhaust_rgb[3] = {0.030f, 0.17f, 1.0f};
/* Encoded as the screen is, past full: up to 2.57 at eight times full. */
static float ship_shown_table[1026];
static float ship_shown(float l) {
    if (ship_shown_table[1024] == 0)
        for (UINT i = 0; i <= 1025; ++i) { float q = (float)i / 1024.0f; ship_shown_table[i] = light_pow(q * q, 1.0f / 2.2f) * 2.5733f; }
    float q = light_sqrt(light_clamp(l * 0.125f, 0, 1)) * 1024.0f;
    UINT i = (UINT)q;
    return ship_shown_table[i] + (ship_shown_table[i + 1] - ship_shown_table[i]) * (q - (float)i);
}
static BOOL ship_shade_point(const ShipShade *s, const ShipMesh *m, UINT v, LitVertex *hull, LitVertex *gleam, LitVertex *mirror) {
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
    float env[3], l[3], lit[3] = {0, 0, 0};
    ship_probe_light(s->probe, R, env);
    float graze = 1.0f - ndv, rim = 1.0f + 0.5f * graze * graze * graze;
    /* Metal shows where it looks: up into the lit roof or sky, across at a darker
     * horizon, down at the track. Smooth in the mirrored direction, so it slides. */
    float across = R.y * R.y, look = 0.45f + 1.35f * light_smoothstep(-0.05f, 0.90f, R.y) - 0.24f / (1.0f + across * 40.0f);
    for (UINT q = 0; q < 3; ++q) l[q] = (0.05f + env[q] * look) * s->metal * (0.30f + 0.70f * open) * rim;
    /* Highlights as a rough metal shows them: broad, with a brighter heart. */
    for (UINT i = 0; i < s->light_count; ++i) {
        const ShipLight *k = s->lights + i;
        RtVec3 to = k->at;
        float e = 1;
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
        float q2 = 1.0f - nh * nh * (1.0f - 0.06f);
        float spec = ndl * (0.06f * 0.318310f / (q2 * q2)) / (4.0f * lh * lh + 0.35f);
        float q3 = 1.0f - nh * nh * (1.0f - 0.018f);
        spec += ndl * (0.018f * 0.318310f / (q3 * q3)) / (4.0f * lh * lh + 0.35f) * 0.42f; /* a small bright heart */
        spec *= e * s->shine * (0.25f + 0.75f * open);
        for (UINT q = 0; q < 3; ++q) lit[q] += k->rgb[q] * spec;
    }
    float blue[3] = {0, 0, 0};
    if (s->exhaust > 0) {
        /* The flare's light, where project_ship_glow puts it: a big, close blue light,
         * so it wraps round edges. Paint would swallow blue (yellow and black metal
         * have none to show), so part of it lies on top, as a sheen of its own. */
        RtVec3 d = rv3(-p.x * 4096.0f, -(15.0f + (float)glow_up_offset) - p.y * 4096.0f,
                       -(420.0f + (float)glow_aft_offset) - p.z * 4096.0f);
        float d2 = rv3_dot(d, d);
        if (d2 < SHIP_EXHAUST_REACH * SHIP_EXHAUST_REACH) {
            float dist = light_sqrt(d2 > 1.0f ? d2 : 1.0f), side = s->away[v / SHIP_PTS] ? -1.0f : 1.0f;
            float facing = light_clamp((rv3_dot(n, d) * side / dist + 0.30f) / 1.30f, 0, 1);
            float edge = 1.0f - d2 / (SHIP_EXHAUST_REACH * SHIP_EXHAUST_REACH);
            float k = s->exhaust * facing * edge * edge / (1.0f + d2 * (1.0f / (120.0f * 120.0f)));
            for (UINT q = 0; q < 3; ++q) {
                l[q] += ship_exhaust_rgb[q] * k * 6.0f;
                blue[q] = 0.50f * ship_shown(ship_exhaust_rgb[q] * k);
            }
        }
    }
    if (m->canopy[v / SHIP_PTS]) for (UINT q = 0; q < 3; ++q) l[q] = 0.36f + l[q] * 0.5f; /* glass carries light of its own */
    float base[3], over[3], most = 0;
    for (UINT q = 0; q < 3; ++q) {
        base[q] = ship_shown(light_clamp(l[q], 0, 1));
        over[q] = light_clamp(ship_shown(l[q] + lit[q]) - base[q], 0, 1);
        if (over[q] > most) most = over[q];
    }
    hull->x = p.x; hull->y = p.y; hull->z = p.z;
    hull->reserved = SHIP_METAL_TAG;
    hull->specular = 0;
    hull->u = m->uv[v][0]; hull->v = m->uv[v][1];
    hull->color = ship_colour(base);
    *gleam = *hull;
    /* Added after the texture (SPECULARENABLE, for hulls only). A screen fade
     * darkens diffuse alone: the sheen would shine through it. */
    if (!game[0x519290]) hull->specular = ship_colour(blue) & 0xffffffu;
    gleam->reserved = SHIP_GLEAM_TAG;
    gleam->color = ship_colour(over);
    if (mirror) {
        float k = (0.50f + 0.50f * graze * graze) * (0.45f + 0.55f * light_smoothstep(-0.50f, 0.40f, R.y));
        for (UINT q = 0; q < 3; ++q) over[q] = k * light_clamp(0.55f + env[q], 0, 1);
        *mirror = *hull;
        mirror->reserved = SHIP_MIRROR_TAG;
        mirror->color = ship_colour(over);
        mirror->u = 0.5f + 0.5f * light_clamp(R.x, -1, 1);
        mirror->v = 0.5f + 0.5f * light_clamp(R.z, -1, 1);
    }
    return most > 0.012f;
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
    UINT count = m->tris * SHIP_PTS, step = fine ? SHIP_PTS : 3;
    LitVertex *hull = ship_metal_alloc(count * 2 + m->canopy_count * SHIP_PTS);
    if (!hull) return FALSE;
    LitVertex *gleam = hull + count, *mirror = gleam + count;
    BOOL any = FALSE;
    for (UINT t = 0, g = 0; t < m->tris; ++t) {
        LitVertex *own = 0;
        if (g < m->canopy_count && m->canopy_tri[g] == t) own = mirror + g++ * SHIP_PTS;
        for (UINT k = 0; k < step; ++k)
            any |= ship_shade_point(s, m, t * SHIP_PTS + k, hull + t * SHIP_PTS + k, gleam + t * SHIP_PTS + k, own ? own + k : 0);
    }
    *(LitVertex **)(entry + 0x48) = hull;
    *(UINT *)(entry + 0x4c) = count;
    *(const ShadowList **)(entry + 0x50) = m->lists[fine ? 1 : 0];
    *(UINT *)(entry + 0x58) = 0; /* the track's flat colour: the light above replaces it */
    if (!distance_active) return TRUE;
    if (any) ship_metal_entry(entry, gleam, count, m->lists[fine ? 1 : 0]);
    if (ship_sky_handle && m->canopy_count) ship_metal_entry(entry, mirror, m->canopy_count * SHIP_PTS, m->canopy_lists[fine ? 1 : 0]);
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
                            RtVec3 from, float sun_vis, const RtVec3 *lamp_dir, float (*lamp_rgb)[3], UINT lamps) {
    RtVec3 eye;
    if (p->rt_ship_metal <= 0 || ship < 0 || ship >= 15 || scene_light_capture || !ship_shine_eye(&eye)) return FALSE;
    RtVec3 away = rv3_sub(from, eye);
    float d = light_sqrt(rv3_dot(away, away));
    if (d > SHIP_METAL_FAR) return FALSE;
    const ShipMesh *m = ship_mesh(object, verts, count, p->rt_ship_round);
    if (!m || !ship_mesh_pages(m)) return FALSE;
    ShipLight lights[2];
    ShipShade s;
    s.lights = lights;
    s.light_count = 0;
    float lamp[6][3];
    for (UINT i = 0; i < lamps && i < 6; ++i) for (UINT q = 0; q < 3; ++q) lamp[i][q] = lamp_rgb[i][q] * 0.85f;
    ship_shade_setup(&s, render_entries + before * 96, (const float *)(game + 0x8b210), refresh_camera());
    BOOL night = p->rt_mode == SCENE_RT_NIGHT_LOCAL;
    s.probe = ship_probe_update(ship, p, from, night ? 0 : sun_vis, lamp_dir, lamp, night ? lamps : 0, d < 3000.0f ? 16 : (d < 7000.0f ? 8 : 4));
    if (!night) {
        float k = s.probe->sun * p->rt_sun_boost * (p->rt_mode == SCENE_RT_DAY_PRESERVE ? 0.5f : 1.7f);
        ShipLight *l = lights + s.light_count++;
        l->at = rt_ctx.sun_dir; l->sun = TRUE;
        l->rgb[0] = k; l->rgb[1] = k * 0.96f; l->rgb[2] = k * 0.88f;
    }
    if (p->rt_mode != SCENE_RT_DAY_FULL) {
        RtVec3 heading = ship_to_world(&s, rv3(s.m[8], s.m[9], s.m[10]));
        if (night) ship_strip(lights + s.light_count++, away, heading, 0.9f, 1.0f, 1.2f);
        else ship_strip(lights + s.light_count++, away, heading, 3.3f, 3.4f, 3.5f);
    }
    s.metal = p->rt_ship_metal;
    s.shine = p->rt_ship_shine;
    s.exhaust = p->rt_ship_exhaust * ship_exhaust_level(ship);
    return ship_metal_submit(before, m, &s, d < 2400.0f);
}
