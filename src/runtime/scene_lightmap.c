/* Scenery's light by the texel. A scenery face has one colour to a corner, so a bake that
 * writes those can neither lay a shadow across a wall nor turn a tower from its lit side
 * to its dark one. Here every face of it has a patch of one light texture, traced texel by
 * texel: the sun or the moon with soft shadows, the open sky, the dark of corners, and
 * what the faces around send back, in their colours. It lies over the scenery as
 * twice its light: the corners keep the face's mean, so whatever else reads them (the
 * ships' surroundings, an exhaust beside them) finds the scenery as bright as it is. */
#define LM_LAMPS_HERE 6u
#define LM_WIDE 2048u
#define LM_TALL 2048u
#define LM_FACES 16384u
#define LM_VERTS 65535u
#define LM_TRIS 32768u
#define LM_MOST 96u          /* texels along a patch, at most */
#ifdef LB_SAVE /* what is to be kept is worked out better */
#define LM_RAYS 144u
#define LM_SUN_RAYS 24u
#else
#define LM_RAYS 24u          /* to the sky and the faces around, for a texel */
#define LM_SUN_RAYS 4u
#endif
#define LM_REACH 24000.0f    /* of those rays */
#define LM_INDOORS (lm_lamp_count ? 0.95f : 1.75f)     /* what a tunnel's own light comes to, next to the sky's */
#define LM_NEAR 2600.0f      /* closer than this a face darkens what it stands over */
typedef struct LmFace {
    WORD object, v[4];       /* the corners: 1 and 2 are the diagonal's; 3 is for a quad */
    BYTE slot, corners, round; /* round: lit as part of a round thing (lm_smooth) */
    WORD x, y, w, h;         /* its patch */
    UINT first, at;          /* its corners drawn; its texels in the workings */
    float open, opens[4];    /* 1, under the sky; 0, inside a tunnel; and at the corners */
    float side;              /* which side of it is seen, and how surely */
    RtVec3 p[4], n, cn[4];   /* world, Y up */
    float lift[4];           /* how far over the corners a round thing's sun begins (lm_bulge) */
    float c[4][3];           /* the corners' own colours */
    float mean[3], most[3], rough, shown, near_by; /* what it came to, and how much it is looked at */
} LmFace;
static LmFace *lm_faces;
static UINT lm_face_count, lm_vert_count, lm_tri_count, lm_texels, lm_scene_texels, lm_high;
static LitVertex *lm_verts;
static ShadowTriangle *lm_tris;
static ShadowList *lm_lists;     /* RT_MAX_SCN_OBJS * 32 */
static struct { UINT first, count, face, faces; } lm_object[RT_MAX_SCN_OBJS];
static int *lm_road;             /* a track face's patch, or -1 */
static UINT lm_scene_faces;      /* the road's come after them */
static float *lm_work;           /* eight to a texel: light come back, sky, sun, lamps */
static float *lm_lit;            /* three to a texel: the colour shown */
static float (*lm_radiance)[3];  /* what each triangle of the tree sends back, linear */
static BYTE *lm_pixels;
static UiHdPage lm_page, lm_spare; /* the one before: the frame being finished may still draw with it */
static DWORD lm_spare_serial;
static void *lm_device;
static DWORD lm_handle;
static BOOL lm_valid;
static float lm_winding;
static const SceneTrackProfile *lm_profile;
static float lm_stop[2]; /* exposure, under the sky and inside */
static float lm_ambient, lm_sun, lm_sky, lm_bounce, lm_lamps, lm_day;
static float lm_sun_rgb[3], lm_sky_rgb[3];
static RtVec3 lm_halton[LM_RAYS];
/* At night, the lamps the road is painted as lying under. */
#define LM_LAMPS 512u
#define LM_LAMP_APART 3400.0f
#define LM_LAMP_REACH 11000.0f
typedef struct LmLamp { RtVec3 at; float rgb[3], count; } LmLamp;
static LmLamp lm_lamp[LM_LAMPS];
static UINT lm_lamp_count;

static void lm_release(void) { ui_hd_release(&lm_page); ui_hd_release(&lm_spare); }
static UINT lb_pasts; /* light_bake.c */
static void lm_forget(void) {
    lb_pasts = 0;
    lm_valid = FALSE;
    lm_handle = 0;
    lm_face_count = lm_scene_faces = 0;
    for (UINT f = 0; lm_road && f < SCENE_TRACK_MAX_FACES; ++f) lm_road[f] = -1;
}
static BOOL lm_pools(void) {
    if (!lm_faces) lm_faces = (LmFace *)rt_valloc(LM_FACES * sizeof(LmFace));
    if (!lm_verts) lm_verts = (LitVertex *)rt_valloc((LM_VERTS + 1u) * sizeof(LitVertex));
    if (!lm_tris) lm_tris = (ShadowTriangle *)rt_valloc(LM_TRIS * sizeof(ShadowTriangle));
    if (!lm_lists) lm_lists = (ShadowList *)rt_valloc(RT_MAX_SCN_OBJS * 32u * sizeof(ShadowList));
    if (!lm_road) lm_road = (int *)rt_valloc(SCENE_TRACK_MAX_FACES * sizeof(int));
    if (!lm_radiance) lm_radiance = (float (*)[3])rt_valloc(RT_MAX_TRIS * 3u * sizeof(float));
    return lm_faces && lm_verts && lm_tris && lm_lists && lm_radiance && lm_road;
}
/* Does a face's picture have holes? Those show what is behind them, which its light must
 * not fall on. */
static BOOL lm_holes(UINT slot, const LitVertex *const *v, UINT corners) {
    float lo[2] = {1, 1}, hi[2] = {0, 0};
    for (UINT k = 0; k < corners; ++k) {
        if (v[k]->u < lo[0]) lo[0] = v[k]->u;
        if (v[k]->u > hi[0]) hi[0] = v[k]->u;
        if (v[k]->v < lo[1]) lo[1] = v[k]->v;
        if (v[k]->v > hi[1]) hi[1] = v[k]->v;
    }
    return ship_page_holes(slot, lo[0], lo[1], hi[0], hi[1]);
}
/* The faces, with the side of each that can be seen from the road outwards. */
static void lm_collect(UINT slot_sets) {
    lm_face_count = lm_vert_count = lm_tri_count = 0;
    float winding = 0;
    UINT at = 0;
    for (UINT oi = 0; oi < rt_scn_obj_count; ++oi) {
        RtScnObjRef *ref = rt_scn_objs + oi;
        lm_object[oi].first = lm_object[oi].count = 0;
        char name[20];
        copy((BYTE *)name, ref->obj, 16); name[16] = 0;
        if (ref->is_sign || ref->is_translucent || ref->vert_count > RT_SHIP_NORM_MAXV || rt_is_non_caster(name)) continue;
        const ShadowList *lists = *(const ShadowList *const *)(ref->obj + 0x1c);
        if (!lists || !*(const BYTE *const *)(ref->obj + 0x30)) continue;
        for (UINT s = 0; s < slot_sets; ++s) {
            const ShadowTriangle *t = lists[s].triangles;
            UINT n = lists[s].count;
            if (!t || n > 4096) continue;
            for (UINT i = 0; i < n; ++i) {
                WORD c[3] = {t[i].a, t[i].b, t[i].c};
                if (c[0] >= ref->vert_count || c[1] >= ref->vert_count || c[2] >= ref->vert_count || at >= LM_FACES) continue;
                LmFace *f = lm_faces + at;
                f->object = (WORD)oi; f->slot = (BYTE)s; f->corners = 3;
                f->v[0] = c[0]; f->v[1] = c[1]; f->v[2] = c[2]; f->v[3] = 0xffff;
                if (i + 1 < n) { /* the other half of a quad? */
                    WORD d[3] = {t[i + 1].a, t[i + 1].b, t[i + 1].c};
                    UINT shared = 0, lone = 3, other = 3;
                    for (UINT k = 0; k < 3; ++k) {
                        if (c[k] == d[0] || c[k] == d[1] || c[k] == d[2]) ++shared; else lone = k;
                        if (d[k] != c[0] && d[k] != c[1] && d[k] != c[2]) other = k;
                    }
                    if (shared == 2 && lone < 3 && other < 3 && d[other] < ref->vert_count) {
                        RtVec3 q[4] = {rt_scn_world[ref->orig_offset + c[lone]], rt_scn_world[ref->orig_offset + c[(lone + 1) % 3]],
                                       rt_scn_world[ref->orig_offset + c[(lone + 2) % 3]], rt_scn_world[ref->orig_offset + d[other]]};
                        RtVec3 n0 = rv3_cross(rv3_sub(q[1], q[0]), rv3_sub(q[2], q[0])), n1 = rv3_cross(rv3_sub(q[2], q[3]), rv3_sub(q[1], q[3]));
                        if (rv3_dot(rv3_norm(n0), rv3_norm(n1)) > 0.80f) { /* folded ones are lit as two */
                            f->v[0] = c[lone]; f->v[1] = c[(lone + 1) % 3]; f->v[2] = c[(lone + 2) % 3]; f->v[3] = d[other];
                            f->corners = 4;
                        }
                    }
                }
                if (f->corners == 4) ++i;
                const LitVertex *v[4];
                RtVec3 sum = rv3(0, 0, 0);
                UINT lamps = 0;
                for (UINT k = 0; k < f->corners; ++k) {
                    UINT g = ref->orig_offset + f->v[k];
                    v[k] = ref->verts + f->v[k];
                    f->p[k] = rt_scn_world[g];
                    for (UINT q = 0; q < 3; ++q) f->c[k][q] = (float)((rt_scn_orig_rgb[g] >> (16 - q * 8)) & 255) / 255.0f;
                    if (rt_scn_emissive[g]) ++lamps;
                }
                sum = rv3_cross(rv3_sub(f->p[1], f->p[0]), rv3_sub(f->p[2], f->p[0]));
                if (f->corners == 4) sum = rv3_add(sum, rv3_cross(rv3_sub(f->p[2], f->p[3]), rv3_sub(f->p[1], f->p[3])));
                float area = light_sqrt(rv3_dot(sum, sum)) * 0.5f;
                if (area < 400.0f) continue;
                if (lamps == f->corners && area < 700.0f * 700.0f) continue; /* a lamp is what it is */
                if (lm_holes(s, v, f->corners)) continue;
                f->n = rv3_mul(sum, 0.5f / area);
                f->rough = area;
                /* Winding: what is usual, for faces nothing can be seen of. */
                RtVec3 mid = rv3_mul(rv3_add(f->p[0], f->p[2]), 0.5f), hint = rv3(0, 1, 0);
                float best = 1e30f;
                for (UINT r = 0; r < rt_road_count; r += 8) {
                    RtVec3 e = rv3_sub(rt_road_ctrs[r], mid);
                    float e2 = rv3_dot(e, e);
                    if (e2 < best) { best = e2; hint = e; }
                }
                winding += area * rv3_dot(f->n, rv3_norm(hint));
                f->open = light_sqrt(best); /* its distance, for now */
                ++at;
            }
        }
    }
    lm_face_count = at;
    lm_winding = winding < 0 ? -1.0f : 1.0f;
}
/* Which side is seen: rays to places over the road. */
static void lm_face_side(UINT i, void *arg) {
    (void)arg;
    LmFace *f = lm_faces + i;
    RtVec3 mid = f->corners == 4 ? rv3_mul(rv3_add(rv3_add(f->p[0], f->p[3]), rv3_add(f->p[1], f->p[2])), 0.25f)
                                 : rv3_mul(rv3_add(f->p[0], rv3_add(f->p[1], f->p[2])), 1.0f / 3.0f);
    float side[2] = {0, 0}, dist = f->open, tall = dist * 1.8f + 9000.0f;
    UINT step = rt_road_count / 160u + 1u;
    for (UINT r = i % step; r < rt_road_count; r += step) {
        RtVec3 e = rv3_sub(rv3_add(rt_road_ctrs[r], rv3(0, 420.0f, 0)), mid);
        float e2 = rv3_dot(e, e);
        if (e2 > tall * tall || e2 < 400.0f) continue;
        float l = light_sqrt(e2), c = rv3_dot(e, f->n) / l;
        UINT k = c > 0 ? 0 : 1;
        if (rt_fabs(c) < 0.02f) continue;
        RtVec3 o = rv3_add(mid, rv3_mul(f->n, k ? -20.0f : 20.0f));
        if (!rt_bvh_occluded(o, rv3_mul(e, 1.0f / l), 30.0f, l - 200.0f)) side[k] += rt_fabs(c) / (1.0f + e2 * (1.0f / (6000.0f * 6000.0f)));
    }
    f->side = side[0] - side[1] + lm_winding * 1e-3f;
    /* How far it is out of doors: the sky over the road beside it, or over itself. */
    RtVec3 at = rv3(0, 0, 0);
    float best = 1e30f;
    for (UINT r = 0; r < rt_road_count; r += 2) {
        RtVec3 e = rv3_sub(rt_road_ctrs[r], mid);
        float e2 = rv3_dot(e, e);
        if (e2 < best) { best = e2; at = rt_road_ctrs[r]; }
    }
    UINT seen = 0, own = 0;
    at = rv3_add(at, rv3(0, 400.0f, 0));
    RtVec3 here = rv3_add(mid, rv3_mul(f->n, 120.0f));
    for (UINT k = 0; k < 16; ++k) {
        float y = 0.30f + 0.65f * rt_halton(k % RT_HALTON, 2), s, c, r = light_sqrt(1.0f - y * y);
        rt_sincos(6.2831853f * rt_halton(k % RT_HALTON, 3), &s, &c);
        RtVec3 d = rv3(r * c, y, r * s);
        if (!rt_bvh_occluded(at, d, 60.0f, 40000.0f)) ++seen;
        if (!rt_bvh_occluded(here, d, 60.0f, 40000.0f)) ++own;
    }
    float road = light_smoothstep(0.06f, 0.45f, (float)seen / 16.0f), self = light_smoothstep(0.04f, 0.40f, (float)own / 16.0f);
    f->open = road > self ? road : self;
}
/* Corners that meet. The places they lie at are told apart by how far they are from each other:
 * rounded to a grid, two that are the same lay on either side of its lines, and the faces there
 * had an edge of light between them. */
static int *lm_head, *lm_next; /* of a place, its corners: face * 4 + corner */
static int *lm_spot;           /* a corner's place */
#define LM_PLACES (LM_FACES * 4u)
static BOOL lm_same_place(RtVec3 a, RtVec3 b) { RtVec3 d = rv3_sub(a, b); return rv3_dot(d, d) < 36.0f; }
static UINT lm_cell(RtVec3 p) { /* of 16 to a side */
    return rt_hash((DWORD)(int)(p.x * 0.0625f + 4096.0f) * 73856093u ^ (DWORD)(int)(p.y * 0.0625f + 4096.0f) * 19349663u ^ (DWORD)(int)(p.z * 0.0625f + 4096.0f) * 83492791u) & (LM_PLACES - 1u);
}
static BOOL lm_meet(void) {
    lm_head = (int *)rt_valloc((LM_PLACES + lm_face_count * 8u) * sizeof(int));
    int *cells = (int *)rt_valloc(LM_PLACES * 2u * sizeof(int)), *more = cells + LM_PLACES;
    if (!lm_head || !cells) {
        if (lm_head) VirtualFree(lm_head, 0, MEM_RELEASE);
        if (cells) VirtualFree(cells, 0, MEM_RELEASE);
        return FALSE;
    }
    lm_next = lm_head + LM_PLACES;
    lm_spot = lm_next + lm_face_count * 4u;
    for (UINT i = 0; i < LM_PLACES; ++i) lm_head[i] = cells[i] = -1;
    for (UINT i = 0; i < lm_face_count; ++i) for (UINT k = 0; k < lm_faces[i].corners; ++k) {
        RtVec3 p = lm_faces[i].p[k];
        int at = -1, me = (int)(i * 4u + k);
        for (UINT near_by = 0; near_by < 8 && at < 0; ++near_by)
            for (int j = cells[lm_cell(rv3_add(p, rv3(near_by & 1 ? 6.0f : -6.0f, near_by & 2 ? 6.0f : -6.0f, near_by & 4 ? 6.0f : -6.0f)))]; j >= 0 && at < 0; j = more[j])
                if (lm_same_place(lm_faces[j / 4].p[j % 4], p)) at = lm_spot[j];
        if (at < 0) { /* the first one there: the place goes by it */
            UINT cell = lm_cell(p);
            at = me;
            more[me] = cells[cell]; cells[cell] = me;
        }
        lm_spot[me] = at;
        lm_next[me] = lm_head[at]; lm_head[at] = me;
    }
    VirtualFree(cells, 0, MEM_RELEASE);
    return TRUE;
}
/* A face drawn twice in one place would be lit twice: the later one is the one seen. */
static void lm_drop_doubles(void) {
    UINT to = 0;
    for (UINT i = 0; i < lm_face_count; ++i) {
        LmFace *f = lm_faces + i;
        BOOL again = FALSE;
        for (int j = lm_head[lm_spot[i * 4u]]; j >= 0 && !again; j = lm_next[j]) {
            const LmFace *g = lm_faces + j / 4;
            if ((UINT)(j / 4) <= i || g->corners != f->corners || rt_fabs(rv3_dot(g->n, f->n)) < 0.99f) continue;
            UINT met = 0;
            for (UINT a = 0; a < f->corners; ++a) for (UINT b = 0; b < f->corners; ++b) if (lm_same_place(f->p[a], g->p[b])) { ++met; break; }
            again = met == f->corners && (g->slot >= f->slot);
        }
        f->open = again ? -1.0f : f->open;
    }
    for (UINT i = 0; i < lm_face_count; ++i) if (lm_faces[i].open >= 0) {
        if (to != i) copy((BYTE *)(lm_faces + to), (const BYTE *)(lm_faces + i), sizeof(LmFace));
        ++to;
    }
    lm_face_count = to;
}
/* What its fellows say is seen of a face, against what can be: a ledge behind a ridge went by the
 * ridge, and was lit, or black, for a side nobody sees. Looked at closely, for there are few. */
static void lm_face_sure(UINT i, void *arg) {
    float *now = (float *)arg, side[2] = {0, 0};
    const LmFace *f = lm_faces + i;
    if (now[i] * f->side > 0 && rt_fabs(f->side) > 0.002f) return;
    RtVec3 mid = f->corners == 4 ? rv3_mul(rv3_add(rv3_add(f->p[0], f->p[3]), rv3_add(f->p[1], f->p[2])), 0.25f)
                                 : rv3_mul(rv3_add(f->p[0], rv3_add(f->p[1], f->p[2])), 1.0f / 3.0f);
    UINT step = rt_road_count / 160u + 1u;
    for (UINT r = i % step; r < rt_road_count; r += step) {
        RtVec3 eye = rv3_add(rt_road_ctrs[r], rv3(0, 420.0f, 0)), e = rv3_sub(eye, mid);
        if (rv3_dot(e, e) > 26000.0f * 26000.0f) continue;
        for (UINT k = 0; k < f->corners; ++k) {
            RtVec3 at = rv3_add(rv3_mul(mid, 0.35f), rv3_mul(f->p[k], 0.65f));
            e = rv3_sub(eye, at);
            float e2 = rv3_dot(e, e), l = light_sqrt(e2), c;
            if (l < 400.0f) continue;
            c = rv3_dot(e, f->n) / l;
            if (rt_fabs(c) < 0.02f) continue;
            if (!rt_bvh_occluded(rv3_add(at, rv3_mul(f->n, c > 0 ? 20.0f : -20.0f)), rv3_mul(e, 1.0f / l), 30.0f, l - 200.0f)) side[c > 0 ? 0 : 1] += rt_fabs(c) / (1.0f + e2 * (1.0f / (6000.0f * 6000.0f)));
        }
    }
    if (side[0] > 4.0f * side[1] + 0.02f) now[i] = 1.0f;
    if (side[1] > 4.0f * side[0] + 0.02f) now[i] = -1.0f;
}
/* Which side of a wall is seen is one question for all of it. */
static void lm_agree(void) {
    float *now = (float *)rt_valloc(lm_face_count * 2u * sizeof(float)), *was = now + lm_face_count;
    if (now) {
        for (UINT i = 0; i < lm_face_count; ++i) now[i] = lm_faces[i].side * light_sqrt(lm_faces[i].rough);
        for (UINT pass = 0; pass < 12; ++pass) {
            for (UINT i = 0; i < lm_face_count; ++i) was[i] = now[i];
            for (UINT i = 0; i < lm_face_count; ++i) {
                const LmFace *f = lm_faces + i;
                float sum = 0;
                UINT n = 0;
                for (UINT k = 0; k < f->corners; ++k)
                    for (int j = lm_head[lm_spot[i * 4u + k]]; j >= 0; j = lm_next[j]) {
                        const LmFace *g = lm_faces + j / 4;
                        float turned = rv3_dot(g->n, f->n);
                        if ((UINT)(j / 4) == i || rt_fabs(turned) < 0.90f || !lm_same_place(g->p[j % 4], f->p[k])) continue;
                        sum += turned > 0 ? was[j / 4] : -was[j / 4];
                        ++n;
                    }
                if (n) now[i] = 0.4f * was[i] + 0.6f * sum / (float)n + 0.1f * lm_faces[i].side * light_sqrt(f->rough);
            }
        }
        work_run(lm_face_sure, now, lm_face_count, 8);
        for (UINT i = 0; i < lm_face_count; ++i) if (now[i] < 0) lm_faces[i].n = rv3_mul(lm_faces[i].n, -1.0f);
        VirtualFree(now, 0, MEM_RELEASE);
    }
}
/* Corners that meet share their normal, unless they meet at an edge, and their sky. */
static float lm_round; /* 0..1 how far what nature made is round, whatever its faces are: rock, stone, snow */
enum { LM_GROUND = 1, LM_BENT = 2 }; /* what nature made; boards bent round a curve */
static BOOL lb_green(const LmFace *f); /* light_bake.c */
static BYTE lm_natural(const LmFace *f) {
    if (lm_round <= 0 || f->object == 0xffff || f->slot >= SHIP_SLOTS || !ship_page_source[f->slot].known) return 0;
    float u = 0, v = 0;
    for (UINT k = 0; k < f->corners; ++k) { u += rt_scn_objs[f->object].verts[f->v[k]].u / (float)f->corners; v += rt_scn_objs[f->object].verts[f->v[k]].v / (float)f->corners; }
    const char *name = materials[mat_at(track_page_slot(ship_page_source[f->slot].name), ship_page_source[f->slot].page, u, v)].name;
    if ((name[0] == 'r' && name[1] == 'o') || (name[0] == 's' && (name[1] == 'n' || (name[1] == 't' && name[2] == 'o'))) || (name[0] == 'a' && name[2] == 'h')) return LM_GROUND; /* rock*, snow, stone, ash */
    if (name[0] == 'f' && name[1] == 'o') return LM_GROUND; /* foliage without holes: grass */
    if (name[0] == 'w' && name[1] == 'o') return LM_BENT;
    return lb_green(f) ? LM_GROUND : 0; /* grass, however its picture is listed: a mound of it is ground */
}
/* A flat face of a round thing that itself turns away from the sun is in its own way, however far
 * round it the thing still faces the sun: a big one, at the top of a ridge, was one black wedge.
 * The sun's rays begin over it, as far as such a face may bulge; what really stands before it
 * still does. The corners have it from all the faces that meet there, so it ends nowhere. */
static float lm_bulge(const LmFace *f) {
    float over = 1.0f - light_smoothstep(0.05f, 0.25f, rv3_dot(f->n, rt_ctx.sun_dir));
    if (over <= 0) return 0;
    RtVec3 c = rv3_cross(rv3_sub(f->p[1], f->p[0]), rv3_sub(f->p[2], f->p[0]));
    float size = 0.30f * light_sqrt(light_sqrt(rv3_dot(c, c)) * (f->corners == 4 ? 1.0f : 0.5f));
    return (size < 1500.0f ? size : 1500.0f) * over;
}
/* What of the faces that meet at a corner bends into one another there: whoever does with one
 * does with all that one does, or of three in a row the middle one's corner would be lit by three
 * and its fellows' by two each, and there was an edge of light between any two of them. Where
 * that comes to something one of them faces away from, it ends at the sharper of their edges. */
#define LM_MEET 48u
static UINT lm_bends(UINT i, const UINT *at, UINT n, const BYTE *natural, BYTE *with, RtVec3 *sum) {
    static const float least[7] = {0, 0.25f, 0.45f, 0.66f, 0.80f, 0.90f, 0.97f};
    UINT in = 0;
    for (UINT level = 0; level < 7; ++level) {
        BOOL turned = FALSE, more = TRUE;
        for (UINT a = 0; a < n; ++a) with[a] = at[a] == i;
        while (more) {
            more = FALSE;
            for (UINT a = 0; a < n; ++a) for (UINT b = 0; b < n && !with[a]; ++b) {
                float t = natural[at[a]] == LM_GROUND && natural[at[b]] == LM_GROUND ? 0.66f - 0.60f * lm_round : 0.66f;
                if (t < least[level]) t = least[level];
                if (with[b] && rv3_dot(lm_faces[at[a]].n, lm_faces[at[b]].n) >= t) { with[a] = 1; more = TRUE; }
            }
        }
        *sum = rv3(0, 0, 0);
        in = 0;
        for (UINT a = 0; a < n; ++a) if (with[a]) { *sum = rv3_add(*sum, rv3_mul(lm_faces[at[a]].n, light_sqrt(lm_faces[at[a]].rough))); ++in; }
        *sum = rv3_norm(*sum);
        for (UINT a = 0; a < n; ++a) if (with[a] && rv3_dot(lm_faces[at[a]].n, *sum) < (natural[at[a]] == LM_GROUND ? 0.15f : 0.50f)) turned = TRUE;
        if (!turned) break;
    }
    return in;
}
/* A corner that lies along another's edge, where that has none: it bends as the edge does there,
 * or the edge's two sides are lit as two. Such an edge has no face but one. */
static UINT lm_wide_cell(RtVec3 p) { /* of 64 to a side */
    return rt_hash((DWORD)(int)(p.x * 0.015625f + 4096.0f) * 73856093u ^ (DWORD)(int)(p.y * 0.015625f + 4096.0f) * 19349663u ^ (DWORD)(int)(p.z * 0.015625f + 4096.0f) * 83492791u) & (LM_PLACES - 1u);
}
static UINT lm_tees(const BYTE *natural) {
    int *cells = (int *)rt_valloc(LM_PLACES * 2u * sizeof(int)), *more = cells + LM_PLACES;
    UINT found = 0;
    if (!cells) return 0;
    for (UINT i = 0; i < LM_PLACES; ++i) cells[i] = -1;
    for (UINT i = 0; i < lm_face_count; ++i) for (UINT k = 0; k < lm_faces[i].corners; ++k) {
        int me = (int)(i * 4u + k);
        if (lm_spot[me] != me) continue;
        UINT cell = lm_wide_cell(lm_faces[i].p[k]);
        more[me] = cells[cell]; cells[cell] = me;
    }
    for (UINT i = 0; i < lm_face_count; ++i) for (UINT e = 0; natural[i] && e < lm_faces[i].corners; ++e) {
        static const BYTE three[3][2] = {{0, 1}, {1, 2}, {2, 0}}, four[4][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}};
        const LmFace *f = lm_faces + i;
        UINT a = f->corners == 4 ? four[e][0] : three[e][0], b = f->corners == 4 ? four[e][1] : three[e][1];
        BOOL shared = FALSE;
        for (int j = lm_head[lm_spot[i * 4u + a]]; j >= 0 && !shared; j = lm_next[j])
            for (UINT k = 0; (UINT)(j / 4) != i && k < lm_faces[j / 4].corners; ++k) shared |= lm_spot[(j / 4) * 4 + (int)k] == lm_spot[i * 4u + b];
        RtVec3 along = rv3_sub(f->p[b], f->p[a]);
        float length = light_sqrt(rv3_dot(along, along));
        if (shared || length < 60.0f) continue;
        for (float s = 25.0f; s < length; s += 50.0f) for (UINT near_by = 0; near_by < 8; ++near_by) {
            RtVec3 at = rv3_add(rv3_add(f->p[a], rv3_mul(along, s / length)), rv3(near_by & 1 ? 28.0f : -28.0f, near_by & 2 ? 28.0f : -28.0f, near_by & 4 ? 28.0f : -28.0f));
            for (int j = cells[lm_wide_cell(at)]; j >= 0; j = more[j]) {
                RtVec3 d = rv3_sub(lm_faces[j / 4].p[j % 4], f->p[a]);
                float t = rv3_dot(d, along) / (length * length);
                RtVec3 off = rv3_sub(d, rv3_mul(along, t));
                if (t * length < 24.0f || t * length > length - 24.0f || rv3_dot(off, off) > 144.0f) continue;
                for (int k = lm_head[j]; k >= 0; k = lm_next[k]) {
                    LmFace *g = lm_faces + k / 4;
                    if (natural[k / 4] != natural[i] || (UINT)(k / 4) == i || rv3_dot(g->n, f->n) < (natural[i] == LM_GROUND ? 0.45f : 0.80f)) continue;
                    g->cn[k % 4] = rv3_norm(rv3_add(rv3_mul(f->cn[a], 1.0f - t), rv3_mul(f->cn[b], t)));
                    g->lift[k % 4] = f->lift[a] + (f->lift[b] - f->lift[a]) * t;
                    g->opens[k % 4] = f->opens[a] + (f->opens[b] - f->opens[a]) * t;
                    ++found;
                }
            }
        }
    }
    VirtualFree(cells, 0, MEM_RELEASE);
    return found;
}
static void lm_smooth(void) {
    static BYTE natural[LM_FACES];
    if (lm_round > 0) mat_load();
    for (UINT i = 0; i < lm_face_count; ++i) natural[i] = lm_faces[i].round = lm_natural(lm_faces + i);
    for (UINT i = 0; i < lm_face_count; ++i) for (UINT k = 0; k < lm_faces[i].corners; ++k) {
        LmFace *f = lm_faces + i;
        RtVec3 p = f->p[k];
        float sky = 0, weight = 0, lift = 0;
        UINT at[LM_MEET], n = 0;
        BYTE with[LM_MEET], self = FALSE;
        for (int j = lm_head[lm_spot[i * 4u + k]]; j >= 0; j = lm_next[j]) {
            const LmFace *g = lm_faces + j / 4;
            float w = light_sqrt(g->rough);
            if (!lm_same_place(g->p[j % 4], p)) continue;
            sky += g->open * w; weight += w;
            if (n < LM_MEET) { self |= (UINT)(j / 4) == i; at[n++] = (UINT)(j / 4); }
        }
        if (!self) at[n < LM_MEET ? n++ : n - 1u] = i;
        lm_bends(i, at, n, natural, with, f->cn + k);
        for (UINT a = 0; a < n; ++a) if (with[a] && natural[i] && natural[at[a]] == natural[i]) { float b = lm_bulge(lm_faces + at[a]); if (b > lift) lift = b; }
        f->lift[k] = lift;
        f->opens[k] = weight > 0 ? sky / weight : f->open;
    }
    if (lm_round > 0) lm_tees(natural);
}
/* Patches: as fine as they are seen, and shelved by height. */
static UINT lm_span(float length, float texel) {
    float n = length / texel + 1.0f;
    UINT w = (UINT)(n + 0.999f);
    if (w < 2) w = 2;
    if (w >= 5) w |= 1u; /* from five on every other is traced */
    return w > LM_MOST ? LM_MOST - 1u : w;
}
static float lm_lamp_fine = 1.0f;  /* so much the finer are the patches with lamps in their pictures */
static BYTE *lm_lamp_faces;        /* and these are they */
static BOOL lm_place(float scale) {
    static WORD order_of[LM_FACES];
    UINT start[LM_MOST + 2];
    for (UINT i = 0; i < LM_MOST + 2; ++i) start[i] = 0;
    lm_texels = 0;
    for (UINT i = 0; i < lm_face_count; ++i) {
        LmFace *f = lm_faces + i;
        float d = 0; /* from the road */
        RtVec3 mid = rv3_mul(rv3_add(f->p[1], f->p[2]), 0.5f);
        float best = 1e30f;
        for (UINT r = 0; r < rt_road_count; r += 6) {
            RtVec3 e = rv3_sub(rt_road_ctrs[r], mid);
            float e2 = rv3_dot(e, e);
            if (e2 < best) best = e2;
        }
        d = light_sqrt(best);
        f->near_by = f->rough / (1.0f + d * d * (1.0f / (6000.0f * 6000.0f)));
        if (f->object == 0xffff) d = 0;
        float texel = (76.0f + 0.016f * d) * scale;
        if (lm_lamp_faces && lm_lamp_faces[i]) texel /= lm_lamp_fine;
        RtVec3 a = rv3_sub(f->p[1], f->p[0]), b = rv3_sub(f->p[2], f->p[0]);
        float la = light_sqrt(rv3_dot(a, a)), lb = light_sqrt(rv3_dot(b, b));
        if (f->corners == 4) {
            RtVec3 a2 = rv3_sub(f->p[3], f->p[2]), b2 = rv3_sub(f->p[3], f->p[1]);
            float l2 = light_sqrt(rv3_dot(a2, a2)); if (l2 > la) la = l2;
            l2 = light_sqrt(rv3_dot(b2, b2)); if (l2 > lb) lb = l2;
        }
        f->w = (WORD)lm_span(la, texel); f->h = (WORD)lm_span(lb, texel);
        f->at = lm_texels;
        lm_texels += (UINT)f->w * f->h;
        if (i + 1u == lm_scene_faces) lm_scene_texels = lm_texels;
        ++start[f->h + 1u];
    }
    for (UINT i = 1; i < LM_MOST + 2; ++i) start[i] += start[i - 1];
    for (UINT i = 0; i < lm_face_count; ++i) order_of[start[lm_faces[i].h]++] = (WORD)i;
    UINT x = 0, y = 0, tall = 0;
    for (UINT i = lm_face_count; i-- > 0;) { /* the tallest first */
        LmFace *f = lm_faces + order_of[i];
        UINT w = f->w + 2u, h = f->h + 2u; /* a rim, for what is drawn past an edge */
        if (x + w > LM_WIDE) { x = 0; y += tall; tall = 0; }
        if (h > tall) tall = h;
        if (y + tall > LM_TALL) return FALSE;
        f->x = (WORD)(x + 1u); f->y = (WORD)(y + 1u);
        x += w;
    }
    lm_high = y + tall;
    return TRUE;
}
/* What the triangles of the tree send back: their picture's colour under the light the
 * game's artists painted on them, and by day under the sun and sky the bake found there. */
static void lm_send(UINT t, void *arg) {
    (void)arg;
    const RtTriSource *s = rt_tri_source + t;
    float *out = lm_radiance[t];
    if (s->face != 0xffffffffu) {
        for (UINT q = 0; q < 3; ++q) {
            float c = scene_track_orig_rgb[s->face * 3 + q] / 255.0f;
            out[q] = 0.16f * c * c + lm_day * 0.16f * rt_tri_emit[t * 3] / rt_tris[t].albedo;
        }
        return;
    }
    const RtScnObjRef *ref = rt_scn_objs + s->object;
    const LitVertex *v = ref->verts, *c[3] = {v + s->a, v + s->b, v + s->c};
    float tint[3] = {0, 0, 0}, rgb[3];
    UINT n = 0;
    for (UINT k = 0; k < 4; ++k) {
        static const float w[4][3] = {{.7f,.15f,.15f},{.15f,.7f,.15f},{.15f,.15f,.7f},{.334f,.333f,.333f}};
        float u = c[0]->u * w[k][0] + c[1]->u * w[k][1] + c[2]->u * w[k][2], x = c[0]->v * w[k][0] + c[1]->v * w[k][1] + c[2]->v * w[k][2];
        if (ship_page_colour(s->slot, u, x, rgb)) { ++n; for (UINT q = 0; q < 3; ++q) tint[q] += rgb[q]; }
    }
    DWORD o[3] = {rt_scn_orig_rgb[ref->orig_offset + s->a], rt_scn_orig_rgb[ref->orig_offset + s->b], rt_scn_orig_rgb[ref->orig_offset + s->c]};
    UINT lamps = (UINT)rt_scn_emissive[ref->orig_offset + s->a] + rt_scn_emissive[ref->orig_offset + s->b] + rt_scn_emissive[ref->orig_offset + s->c];
    for (UINT q = 0; q < 3; ++q) {
        float sum = 0;
        for (UINT k = 0; k < 3; ++k) sum += (float)((o[k] >> (16 - q * 8)) & 255) / 255.0f;
        sum *= 1.0f / 3.0f;
        out[q] = (n ? tint[q] / (float)n : 0.25f) * (sum * sum * (lamps == 3 || ref->is_sign ? 2.2f : 1.0f) + lm_day * sum * rt_tri_emit[t * 3] / rt_tris[t].albedo);
    }
}
static void lm_hang_lamps(BOOL night) {
    lm_lamp_count = 0;
    if (!night) return;
    for (UINT r = 0; r < rt_road_count && lm_lamp_count < LM_LAMPS; ++r) {
        UINT i = 0;
        for (; i < lm_lamp_count; ++i) {
            RtVec3 d = rv3_sub(rt_road_ctrs[r], lm_lamp[i].at);
            if (rv3_dot(d, d) < LM_LAMP_APART * LM_LAMP_APART) break;
        }
        if (i == lm_lamp_count) { lm_lamp[lm_lamp_count].at = rt_road_ctrs[r]; lm_lamp[lm_lamp_count++].count = 0; }
    }
    static RtVec3 mid[LM_LAMPS];
    for (UINT i = 0; i < lm_lamp_count; ++i) { mid[i] = rv3(0, 0, 0); lm_lamp[i].rgb[0] = lm_lamp[i].rgb[1] = lm_lamp[i].rgb[2] = 0; }
    UINT r = 0;
    for (UINT f = 0; f < rt_ctx.face_count && r < rt_road_count; ++f) {
        if (!(rt_ctx.faces[f * 20 + 15] & 1)) continue;
        RtVec3 c = rt_road_ctrs[r++];
        UINT best = 0;
        float near2 = 1e30f;
        for (UINT i = 0; i < lm_lamp_count; ++i) {
            RtVec3 d = rv3_sub(c, lm_lamp[i].at);
            float d2 = rv3_dot(d, d);
            if (d2 < near2) { near2 = d2; best = i; }
        }
        mid[best] = rv3_add(mid[best], c);
        for (UINT q = 0; q < 3; ++q) { float x = scene_track_orig_rgb[f * 3 + q] / 255.0f; lm_lamp[best].rgb[q] += x * x; }
        lm_lamp[best].count += 1.0f;
    }
    for (UINT i = 0; i < lm_lamp_count; ++i) {
        LmLamp *l = lm_lamp + i;
        if (l->count < 1.0f) continue;
        RtVec3 c = rv3_mul(mid[i], 1.0f / l->count);
        float t; int hit;
        float up = 1700.0f;
        if (rt_bvh_closest(rv3_add(c, rv3(0, 120.0f, 0)), rv3(0, 1, 0), 10.0f, 4000.0f, &t, &hit) && (t + 120.0f) * 0.72f < up) up = (t + 120.0f) * 0.72f;
        l->at = rv3_add(c, rv3(0, up, 0));
        float lum = (l->rgb[0] + l->rgb[1] + l->rgb[2]) / (3.0f * l->count);
        for (UINT q = 0; q < 3; ++q) l->rgb[q] = lum > 1e-4f ? l->rgb[q] / l->count / lum * (0.20f + 1.25f * light_sqrt(lum)) : 0;
    }
}
static void lm_weights(const LmFace *f, UINT tx, UINT ty, float *w) { /* of its corners, for a texel */
    float s = (float)tx / (float)(f->w - 1u), t = (float)ty / (float)(f->h - 1u);
    w[0] = w[1] = w[2] = w[3] = 0;
    if (f->corners == 4 && s + t > 1.0f) { w[1] = 1.0f - t; w[2] = 1.0f - s; w[3] = s + t - 1.0f; }
    else {
        if (s + t > 1.0f) { float over = 0.5f * (s + t - 1.0f); s -= over; t -= over; } /* past a triangle's long side */
        w[0] = 1.0f - s - t; w[1] = s; w[2] = t;
    }
}
static float lm_texel_at(const LmFace *f, UINT tx, UINT ty, RtVec3 *p, RtVec3 *n, float *c) { /* and how open it is */
    float w[4];
    lm_weights(f, tx, ty, w);
    RtVec3 at = rv3(0, 0, 0), nn = rv3(0, 0, 0), out = rv3(0, 0, 0);
    float open = 0;
    c[0] = c[1] = c[2] = 0;
    for (UINT k = 0; k < f->corners; ++k) {
        open += f->opens[k] * w[k];
        at = rv3_add(at, rv3_mul(f->p[k], w[k]));
        nn = rv3_add(nn, rv3_mul(f->cn[k], w[k]));
        for (UINT q = 0; q < 3; ++q) c[q] += f->c[k][q] * w[k];
    }
    /* On the curve the normals speak of, or its flats would shadow themselves. */
    for (UINT k = 0; k < f->corners; ++k) {
        float d = rv3_dot(rv3_sub(at, f->p[k]), f->cn[k]);
        if (d < 0) out = rv3_add(out, rv3_mul(f->cn[k], -d * w[k]));
    }
    *n = rv3_norm(nn);
    *p = rv3_add(at, rv3_add(out, rv3_mul(f->n, 14.0f)));
    return open;
}
static __inline__ BOOL lm_gathers(UINT x, UINT w) { return w < 5u || !(x & 1u); }
static __inline__ UINT lm_stride(UINT w) { return w < 5u ? 1u : 2u; }
static void lm_trace_face(UINT i, void *arg) {
    (void)arg;
    const LmFace *f = lm_faces + i;
    RtVec3 sun = rt_ctx.sun_dir;
    float cone = lm_profile->rt_sun_cone;
    /* The lamps nearest to it, by what they could give. */
    UINT here[LM_LAMPS_HERE], lamps = 0;
    float gives[LM_LAMPS_HERE];
    RtVec3 mid = f->corners == 4 ? rv3_mul(rv3_add(rv3_add(f->p[0], f->p[3]), rv3_add(f->p[1], f->p[2])), 0.25f)
                                 : rv3_mul(rv3_add(f->p[0], rv3_add(f->p[1], f->p[2])), 1.0f / 3.0f);
    for (UINT k = 0; k < lm_lamp_count; ++k) {
        RtVec3 d = rv3_sub(lm_lamp[k].at, mid);
        float d2 = rv3_dot(d, d), most = (lm_lamp[k].rgb[0] + lm_lamp[k].rgb[1] + lm_lamp[k].rgb[2]) / (1.0f + d2 * (1.0f / (2200.0f * 2200.0f)));
        if (d2 > (LM_LAMP_REACH + 4000.0f) * (LM_LAMP_REACH + 4000.0f)) continue;
        UINT j = lamps < LM_LAMPS_HERE ? lamps++ : LM_LAMPS_HERE;
        while (j && gives[j - 1] < most) {
            if (j < LM_LAMPS_HERE) { gives[j] = gives[j - 1]; here[j] = here[j - 1]; }
            --j;
        }
        if (j < LM_LAMPS_HERE) { gives[j] = most; here[j] = k; }
    }
    for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x) {
        float *out = lm_work + ((UINT)f->at + y * f->w + x) * 8u, c[3];
        RtVec3 p, n, nt, nb;
        float open = lm_texel_at(f, x, y, &p, &n, c);
        /* Four turns of the rays, one texel with the next; easing takes the four together,
         * so there is four times the rays and no grain. */
        UINT which = ((x / lm_stride(f->w)) & 1u) + 2u * ((y / lm_stride(f->h)) & 1u), each = (x & 1u) + 2u * (y & 1u);
        float spin = 0.25f * (float)which * (1.0f / 6.0f) + 0.03f, turn = 0.25f * (float)each, lift = 0.25f * (float)((each * 3u) & 3u);
        rt_onb(n, &nt, &nb);
        float sky = 0, near_by = 0, back[3] = {0, 0, 0}, sn, cs;
        rt_sincos(6.2831853f * spin, &sn, &cs);
        BOOL whole = lm_gathers(x, f->w) && lm_gathers(y, f->h); /* the rest lie between such */
        for (UINT r = 0; whole && r < LM_RAYS; ++r) {
            RtVec3 h = lm_halton[r];
            float hx = h.x * cs - h.z * sn, hz = h.x * sn + h.z * cs;
            RtVec3 d = rv3_add(rv3_add(rv3_mul(nt, hx), rv3_mul(nb, hz)), rv3_mul(n, h.y));
            if (rv3_dot(d, f->n) < 0.02f) { near_by += 0.5f; continue; } /* under its own flat */
            float t; int hit;
            if (rt_bvh_closest(p, d, 12.0f, LM_REACH, &t, &hit)) {
                if (t < LM_NEAR) near_by += 1.0f - t / LM_NEAR;
                for (UINT q = 0; q < 3; ++q) back[q] += lm_radiance[hit][q];
            } else sky += d.y > -0.05f ? 0.55f + 0.45f * light_clamp(d.y, 0, 1) : 0.12f;
        }
        out[0] = back[0] / (float)LM_RAYS; out[1] = back[1] / (float)LM_RAYS; out[2] = back[2] / (float)LM_RAYS;
        /* Both in one: the corner's dark, and the sky. */
        float crease = light_clamp(1.0f - 0.95f * near_by / (float)LM_RAYS, 0.12f, 1.0f);
        out[3] = open * (0.30f + 0.70f * sky / ((float)LM_RAYS * 0.80f)) * (0.40f + 0.60f * crease) + (1.0f - open) * crease * 0.95f;
        float turned = rv3_dot(n, sun), lit = 0;
        if (turned > 0 && rv3_dot(f->n, sun) > -0.10f) {
            UINT seen = 0, sent = 0;
            for (UINT r = 0; r < LM_SUN_RAYS; ++r) {
                float u = rt_fmod1(rt_halton(r + 1, 2) + turn), w = rt_fmod1(rt_halton(r + 1, 3) + lift), rad = light_sqrt(u) * cone, s2, c2;
                rt_sincos(6.2831853f * w, &s2, &c2);
                RtVec3 d = rv3_norm(rv3_add(sun, rv3_add(rv3_mul(rt_ctx.sun_t, rad * c2), rv3_mul(rt_ctx.sun_b, rad * s2))));
                ++sent;
                if (!rt_bvh_occluded(p, d, 30.0f, 120000.0f)) ++seen;
                if (r == 1 && seen != 1) break; /* plainly in it, or out of it */
            }
            lit = turned * (float)seen / (float)sent;
        }
        out[4] = lit;
        out[5] = out[6] = out[7] = 0;
        for (UINT k = 0; k < lamps; ++k) {
            const LmLamp *l = lm_lamp + here[k];
            RtVec3 to = rv3_sub(l->at, p);
            float d2 = rv3_dot(to, to), dist = light_sqrt(d2);
            if (dist > LM_LAMP_REACH || dist < 1.0f) continue;
            float facing = rv3_dot(n, to) / dist, edge = 1.0f - dist / LM_LAMP_REACH;
            facing = (facing + 0.12f) / 1.12f;
            if (facing <= 0) continue;
            float give = facing * edge * edge / (1.0f + d2 * (1.0f / (2600.0f * 2600.0f)));
            if (give < 0.004f) continue;
            UINT seen = 0;
            for (UINT r = 0; r < 2; ++r) {
                float a = 6.2831853f * (0.5f * turn + 0.5f * (float)r + 0.125f), s2, c2;
                rt_sincos(a, &s2, &c2);
                RtVec3 e = rv3_sub(rv3_add(l->at, rv3(320.0f * c2, 200.0f * (lift - 0.375f), 320.0f * s2)), p);
                float el = light_sqrt(rv3_dot(e, e));
                if (!rt_bvh_occluded(p, rv3_mul(e, 1.0f / el), 25.0f, el - 60.0f)) ++seen;
            }
            give *= 0.5f * (float)seen;
            for (UINT q = 0; q < 3; ++q) out[5 + q] += l->rgb[q] * give;
        }
    }
}
/* The four turns together: 1 2 1 either way weighs each of them alike. */
static void lm_ease(const LmFace *f, float *t, UINT each, UINT from, UINT to, UINT step_x, UINT step_y) {
    float row[2][LM_MOST][4];
    UINT n = to - from;
    /* Along, then down, keeping one row as it was. */
    for (UINT y = 0; y < f->h; y += step_y) {
        float was[4], *p = t + (y * f->w) * each + from;
        for (UINT q = 0; q < n; ++q) was[q] = p[q];
        for (UINT x = 0; x < f->w; x += step_x) {
            float *c = t + (y * f->w + x) * each + from;
            for (UINT q = 0; q < n; ++q) {
                float own = c[q], next = x + step_x < f->w ? c[step_x * each + q] : own, before = x ? was[q] : own;
                was[q] = own;
                c[q] = 0.25f * (before + next) + 0.5f * own;
            }
        }
    }
    UINT flip = 0;
    for (UINT y = 0; y < f->h; y += step_y) {
        for (UINT x = 0; x < f->w; x += step_x) {
            float *c = t + (y * f->w + x) * each + from;
            for (UINT q = 0; q < n; ++q) row[flip][x][q] = c[q];
        }
        for (UINT x = 0; x < f->w; x += step_x) {
            float *c = t + (y * f->w + x) * each + from;
            for (UINT q = 0; q < n; ++q) {
                float own = row[flip][x][q], next = y + step_y < f->h ? c[step_y * f->w * each + q] : own, before = y ? row[flip ^ 1u][x][q] : own;
                c[q] = 0.25f * (before + next) + 0.5f * own;
            }
        }
        flip ^= 1u;
    }
}
/* What comes from all sides is traced at every other texel, and lies between them. */
static void lm_fill_face(UINT i, void *arg) {
    (void)arg;
    const LmFace *f = lm_faces + i;
    float *t = lm_work + (UINT)f->at * 8u;
    lm_ease(f, t, 8, 0, 4, lm_stride(f->w), lm_stride(f->h));
    lm_ease(f, t, 8, 4, 8, 1, 1);
    for (UINT y = 0; y < f->h; ++y) if (lm_gathers(y, f->h)) for (UINT x = 0; x < f->w; ++x) if (!lm_gathers(x, f->w))
        for (UINT q = 0; q < 4; ++q) t[(y * f->w + x) * 8u + q] = 0.5f * (t[(y * f->w + x - 1u) * 8u + q] + t[(y * f->w + x + 1u) * 8u + q]);
    for (UINT y = 0; y < f->h; ++y) if (!lm_gathers(y, f->h)) for (UINT x = 0; x < f->w; ++x)
        for (UINT q = 0; q < 4; ++q) t[(y * f->w + x) * 8u + q] = 0.5f * (t[((y - 1u) * f->w + x) * 8u + q] + t[((y + 1u) * f->w + x) * 8u + q]);
}
static void lm_light_face(UINT i, void *arg) {
    (void)arg;
    LmFace *f = lm_faces + i;
    float total[3] = {0, 0, 0};
    for (UINT q = 0; q < 3; ++q) f->most[q] = 0;
    for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x) {
        RtVec3 p, n;
        float c[3], shown[3], top = 0, *lit = lm_lit + ((UINT)f->at + y * f->w + x) * 3u;
        const float *got = lm_work + ((UINT)f->at + y * f->w + x) * 8u;
        float open = lm_texel_at(f, x, y, &p, &n, c);
        float key = open * lm_sun * got[4], fill = (open * lm_sky + (1.0f - open) * LM_INDOORS) * lm_ambient * got[3];
        float own[3];
        rt_tone_curve(c[0], c[1], c[2], lm_profile, own); /* as bright as the bake would have it */
        float stop = lm_stop[0] * open + lm_stop[1] * (1.0f - open);
        for (UINT q = 0; q < 3; ++q) {
            float light = key * lm_sun_rgb[q] + got[5 + q] * lm_lamps + fill * (lm_sky_rgb[q] * open + 1.0f - open);
            shown[q] = (own[q] * own[q] * light + got[q] * lm_bounce) * stop;
            if (shown[q] > top) top = shown[q];
        }
        /* Towards white it bends, as film does, its hue kept: what is brightly painted has
         * a lit side and a shaded one too. */
        float bent = 1.0f - 1.0f / (1.0f + top * (1.30f + top * (0.80f + top * 0.45f))), keep = top > 1e-5f ? bent / top : 0;
        for (UINT q = 0; q < 3; ++q) lit[q] = light_sqrt(shown[q] * keep);
        for (UINT q = 0; q < 3; ++q) {
            total[q] += lit[q];
            if (lit[q] > f->most[q]) f->most[q] = lit[q];
        }
    }
    f->shown = (0.299f * total[0] + 0.587f * total[1] + 0.114f * total[2]) / ((float)f->w * f->h);
    for (UINT q = 0; q < 3; ++q) {
        f->mean[q] = total[q] / ((float)f->w * f->h);
        if (f->mean[q] < 0.5f * f->most[q]) f->mean[q] = 0.5f * f->most[q];
        if (f->mean[q] < 1.0f / 255.0f) f->mean[q] = 1.0f / 255.0f;
    }
}
/* As bright as the corners' bake had it, on the whole, less what its new shade takes:
 * held to the full mean, all that lies in the light would be white. */
static void lm_expose(BOOL night) {
    float want[2] = {0, 0}, weight[2] = {0, 0};
    for (UINT i = 0; i < lm_scene_faces; ++i) {
        const LmFace *f = lm_faces + i;
        const LitVertex *v = rt_scn_objs[f->object].verts;
        float lum = 0;
        for (UINT k = 0; k < f->corners; ++k) {
            DWORD c = v[f->v[k]].color;
            lum += 0.299f * (float)((c >> 16) & 255) + 0.587f * (float)((c >> 8) & 255) + 0.114f * (float)(c & 255);
        }
        lum /= 255.0f * (float)f->corners;
        for (UINT k = 0; k < 2; ++k) {
            float w = f->near_by * (k ? 1.0f - f->open : f->open);
            want[k] += lum * w; weight[k] += w;
        }
    }
    want[0] *= night ? 0.74f : 0.98f;
    want[1] *= night ? 0.86f : 1.0f;
    lm_stop[0] = lm_stop[1] = 1.0f;
    for (UINT pass = 0; pass < 4; ++pass) {
        float got[2] = {0, 0};
        work_run(lm_light_face, 0, lm_scene_faces, 8);
        for (UINT i = 0; i < lm_scene_faces; ++i) for (UINT k = 0; k < 2; ++k)
            got[k] += lm_faces[i].shown * lm_faces[i].near_by * (k ? 1.0f - lm_faces[i].open : lm_faces[i].open);
        for (UINT k = 0; pass < 3 && k < 2; ++k) if (got[k] > 1e-3f && weight[k] > 0)
            lm_stop[k] = light_clamp(lm_stop[k] * light_clamp((want[k] / got[k]) * (want[k] / got[k]), 0.4f, 2.5f), 0.35f, 4.0f);
    }
    wo_render_event("scene_light_stop_out", (DWORD)(lm_stop[0] * 100.0f));
    wo_render_event("scene_light_stop_in", (DWORD)(lm_stop[1] * 100.0f));
}
/* The patch itself: the colour shown, over twice the corners' colours. */
static void lm_write_face(UINT i, void *arg) {
    (void)arg;
    const LmFace *f = lm_faces + i;
    const RtScnObjRef *ref = rt_scn_objs + f->object;
    float base[4][3];
    for (UINT k = 0; k < f->corners; ++k) for (UINT q = 0; q < 3; ++q)
        base[k][q] = (float)((ref->verts[f->v[k]].color >> (16 - q * 8)) & 255) / 255.0f;
    for (int y = -1; y <= (int)f->h; ++y) for (int x = -1; x <= (int)f->w; ++x) {
        UINT sx = x < 0 ? 0 : (x >= f->w ? f->w - 1u : (UINT)x), sy = y < 0 ? 0 : (y >= f->h ? f->h - 1u : (UINT)y);
        const float *lit = lm_lit + ((UINT)f->at + sy * f->w + sx) * 3u;
        float s = (float)sx / (float)(f->w - 1u), t = (float)sy / (float)(f->h - 1u), w[4] = {0, 0, 0, 0};
        if (f->corners == 4 && s + t > 1.0f) { w[1] = 1.0f - t; w[2] = 1.0f - s; w[3] = s + t - 1.0f; }
        else {
            if (s + t > 1.0f) { float over = 0.5f * (s + t - 1.0f); s -= over; t -= over; }
            w[0] = 1.0f - s - t; w[1] = s; w[2] = t;
        }
        BYTE *out = lm_pixels + ((UINT)(f->y + y) * LM_WIDE + (UINT)(f->x + x)) * 4u;
        static const BYTE bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
        float grain = ((float)bayer[(sy & 3u) * 4u + (sx & 3u)] + 0.5f) / 16.0f;
        for (UINT q = 0; q < 3; ++q) {
            float b = 0;
            for (UINT k = 0; k < f->corners; ++k) b += base[k][q] * w[k];
            float v = lit[q] / (b < 1.0f / 255.0f ? 2.0f / 255.0f : 2.0f * b) * 255.0f + grain;
            out[2u - q] = (BYTE)(v < 0 ? 0 : (v > 255.0f ? 255.0f : v));
        }
        out[3] = 255;
    }
}
/* The road's own: what its bake (rt_final_gather_sample) comes to at every texel, over what
 * the points it is drawn with make of that. Only faces with a shadow's edge or the like
 * on them; the others are as even as they are drawn. */
static void lm_collect_road(void) {
    for (UINT f = 0; f < SCENE_TRACK_MAX_FACES; ++f) lm_road[f] = -1;
    for (UINT i = 0; i < rt_ctx.face_count && lm_face_count < LM_FACES; ++i) {
        if (!rt_track_level[i]) continue;
        const WORD *v = (const WORD *)(rt_ctx.faces + i * 20);
        LmFace *f = lm_faces + lm_face_count;
        rt_zero(f, sizeof(*f));
        f->object = 0xffff; f->corners = 4; f->v[0] = (WORD)i;
        f->p[0] = rt_tr_verts[v[0]]; f->p[1] = rt_tr_verts[v[1]]; f->p[2] = rt_tr_verts[v[3]]; f->p[3] = rt_tr_verts[v[2]];
        f->rough = 1.0f;
        lm_road[i] = (int)lm_face_count++;
    }
}
static void lm_trace_road(UINT i, void *arg) {
    (void)arg;
    LmFace *f = lm_faces + lm_scene_faces + i;
    UINT face = f->v[0];
    const BYTE *fp = rt_ctx.faces + face * 20;
    RtVec3 n = rv3_norm(rv3((float)*(const SHORT *)(fp + 8), -(float)*(const SHORT *)(fp + 10), (float)*(const SHORT *)(fp + 12)));
    RtVec3 mid = rv3_mul(rv3_add(rv3_add(f->p[0], f->p[3]), rv3_add(f->p[1], f->p[2])), 0.25f);
    float *t = lm_lit + (UINT)f->at * 3u;
    for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x) {
        float s = (float)x / (float)(f->w - 1u), u = (float)y / (float)(f->h - 1u);
        RtVec3 at = rv3_add(rv3_mul(rv3_add(rv3_mul(f->p[0], 1 - s), rv3_mul(f->p[1], s)), 1 - u), rv3_mul(rv3_add(rv3_mul(f->p[2], 1 - s), rv3_mul(f->p[3], s)), u));
        at = rv3_add(rv3_mul(at, 0.985f), rv3_mul(mid, 0.015f));
        DWORD c; BYTE tier, rgb[3];
        rt_paint_at(face, s, u, rgb);
        rt_final_gather_sample(at, n, rgb[0], rgb[1], rgb[2], TRUE, FALSE,
                               ((x & 1u) + 2u * (y & 1u) + 1u) * 2246822519u, &c, &tier);
        for (UINT q = 0; q < 3; ++q) t[(y * f->w + x) * 3u + q] = (float)((c >> (16 - q * 8)) & 255);
    }
    lm_ease(f, t, 3, 0, 3, 1, 1);
}
static void lm_write_road(UINT i, void *arg) {
    (void)arg;
    const LmFace *f = lm_faces + lm_scene_faces + i;
    UINT face = f->v[0], cells = 1u << rt_track_level[face], step = RT_SUB / cells;
    const DWORD *grid = rt_track_colors + face * RT_GRID_VERTS;
    for (int y = -1; y <= (int)f->h; ++y) for (int x = -1; x <= (int)f->w; ++x) {
        UINT sx = x < 0 ? 0 : (x >= f->w ? f->w - 1u : (UINT)x), sy = y < 0 ? 0 : (y >= f->h ? f->h - 1u : (UINT)y);
        const float *c = lm_lit + ((UINT)f->at + sy * f->w + sx) * 3u;
        float gx = (float)sx / (float)(f->w - 1u) * (float)cells, gy = (float)sy / (float)(f->h - 1u) * (float)cells;
        UINT cx = (UINT)gx, cy = (UINT)gy;
        if (cx >= cells) cx = cells - 1u;
        if (cy >= cells) cy = cells - 1u;
        float fx = gx - (float)cx, fy = gy - (float)cy, w[4];
        /* as its cells are drawn: in two halves, a-b-c and a-c-d */
        if (fx >= fy) { w[0] = 1 - fx; w[1] = fx - fy; w[2] = fy; w[3] = 0; } else { w[0] = 1 - fy; w[1] = 0; w[2] = fx; w[3] = fy - fx; }
        DWORD g[4] = {grid[(cy * RT_GRID + cx) * step], grid[(cy * RT_GRID + cx + 1) * step], grid[((cy + 1) * RT_GRID + cx + 1) * step], grid[((cy + 1) * RT_GRID + cx) * step]};
        float base = 0, shown = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
        for (UINT k = 0; k < 4; ++k) base += w[k] * (0.299f * (float)((g[k] >> 16) & 255) + 0.587f * (float)((g[k] >> 8) & 255) + 0.114f * (float)(g[k] & 255));
        float r = (shown + 1.5f) / (base + 1.5f) * 127.5f + 0.5f;
        BYTE v = (BYTE)(r > 255.0f ? 255.0f : r), *out = lm_pixels + ((UINT)(f->y + y) * LM_WIDE + (UINT)(f->x + x)) * 4u;
        out[0] = out[1] = out[2] = v; out[3] = 255;
    }
}
static BOOL lm_road_lit(UINT face) { return lm_valid && lm_road && lm_road[face] >= 0; }
static BOOL lm_road_uv(UINT face, float fu, float fv, float *u, float *v) {
    const LmFace *f = lm_faces + lm_road[face];
    *u = ((float)f->x + 0.5f + fu * (float)(f->w - 1u)) * (1.0f / (float)LM_WIDE);
    *v = ((float)f->y + 0.5f + fv * (float)(f->h - 1u)) / (float)lm_high;
    return TRUE;
}
static float lm_sat_full = 0.30f, lm_sat_half = 0.14f; /* as bright as that, colours are full; half shade (ui_hd.c) */
/* The corners' new colours, and what is drawn over them. */
static void lm_build_verts(void) {
    for (UINT i = 0; i < lm_scene_faces; ++i) {
        const LmFace *f = lm_faces + i;
        LitVertex *v = rt_scn_objs[f->object].verts;
        for (UINT k = 0; k < f->corners; ++k) v[f->v[k]].color &= 0xff000000u;
    }
    for (UINT i = 0; i < lm_scene_faces; ++i) { /* a corner of two faces takes the brighter */
        const LmFace *f = lm_faces + i;
        LitVertex *v = rt_scn_objs[f->object].verts;
        float lum = 0.299f * f->mean[0] + 0.587f * f->mean[1] + 0.114f * f->mean[2];
        for (UINT k = 0; k < f->corners; ++k) {
            DWORD c = v[f->v[k]].color;
            for (UINT q = 0; q < 3; ++q) {
                DWORD mine = (DWORD)(light_clamp(f->mean[q], 0, 1) * 255.0f + 0.5f), old = (c >> (16 - q * 8)) & 255u;
                if (mine > old) c = (c & ~(255u << (16 - q * 8))) | mine << (16 - q * 8);
            }
            v[f->v[k]].color = c;
            v[f->v[k]].reserved = !lm_profile->rt_dynamic_sat || lum > lm_sat_full ? RT_BAKED_MID_TAG : (lum > lm_sat_half ? RT_BAKED_SUN_TAG : RT_BAKED_SHADE_TAG);
        }
    }
    for (UINT i = 0; i < lm_scene_faces; ++i) {
        LmFace *f = lm_faces + i;
        UINT o = f->object;
        if (!lm_object[o].count) lm_object[o].first = lm_vert_count;
        f->first = lm_vert_count - lm_object[o].first;
        const LitVertex *src = rt_scn_objs[o].verts;
        for (UINT k = 0; k < f->corners; ++k) {
            LitVertex *v = lm_verts + lm_vert_count + k;
            rt_zero(v, sizeof(*v));
            v->x = src[f->v[k]].x; v->y = src[f->v[k]].y; v->z = src[f->v[k]].z;
            v->reserved = SCENE_LIGHT_TAG;
            v->color = 0xffffffffu;
            v->u = ((float)f->x + 0.5f + (k & 1 ? (float)(f->w - 1u) : 0.0f)) / (float)LM_WIDE;
            v->v = ((float)f->y + 0.5f + (k & 2 ? (float)(f->h - 1u) : 0.0f)) / (float)lm_high;
        }
        lm_vert_count += f->corners;
        lm_object[o].count += f->corners;
    }
    /* The faces of an object lie together, and those of a page within it. */
    for (UINT i = 0; i < rt_scn_obj_count * 32u; ++i) { lm_lists[i].count = 0; lm_lists[i].triangles = 0; }
    for (UINT i = 0; i < lm_scene_faces; ++i) {
        const LmFace *f = lm_faces + i;
        ShadowList *l = lm_lists + f->object * 32u + f->slot;
        if (!l->count) l->triangles = lm_tris + lm_tri_count;
        const ShadowTriangle *src = 0;
        const ShadowList *own = *(const ShadowList *const *)(rt_scn_objs[f->object].obj + 0x1c);
        src = own[f->slot].triangles;
        WORD a = (WORD)f->first, flags = src ? src[0].flags : 0;
        lm_tris[lm_tri_count++] = (ShadowTriangle){(WORD)(a + 0), (WORD)(a + 1), (WORD)(a + 2), flags};
        ++l->count;
        if (f->corners == 4) { lm_tris[lm_tri_count++] = (ShadowTriangle){(WORD)(a + 1), (WORD)(a + 3), (WORD)(a + 2), flags}; ++l->count; }
    }
}
/* After the bake of the track and its scenery: this takes over the scenery's faces.
 * FALSE leaves the scenery with its corners' colours. */
static BOOL lm_layout(UINT sets) {
    lm_collect(sets);
    if (!lm_face_count) return FALSE;
    if (!lm_meet()) return FALSE;
    lm_drop_doubles();
    VirtualFree(lm_head, 0, MEM_RELEASE);
    if (!lm_meet()) return FALSE;
    work_run(lm_face_side, 0, lm_face_count, 16);
    lm_agree();
    lm_smooth();
    VirtualFree(lm_head, 0, MEM_RELEASE);
    lm_scene_faces = lm_face_count;
    for (UINT o = 0; o < rt_scn_obj_count; ++o) lm_object[o].face = lm_object[o].faces = 0;
    for (UINT i = 0; i < lm_scene_faces; ++i) {
        if (!lm_object[lm_faces[i].object].faces++) lm_object[lm_faces[i].object].face = i;
    }
    return TRUE;
}
static BOOL lm_bake(const SceneTrackProfile *p, UINT sets) {
    lm_forget();
    if (p->rt_scene_light <= 0 || !*(void **)(game + 0xc8d10) || !lm_pools() || !rt_road_count || !distance_active) return FALSE;
    lm_profile = p;
    BOOL night = p->rt_mode == SCENE_RT_NIGHT_LOCAL;
    if (!lm_layout(sets)) return FALSE;
    lm_collect_road();
    float scale = 1.0f;
    UINT tries = 0;
    while (!lm_place(scale) || lm_texels > 2000000u) { scale *= 1.18f; if (++tries > 12) return FALSE; }
    lm_work = (float *)rt_valloc(lm_scene_texels * 8u * sizeof(float));
    lm_lit = (float *)rt_valloc(lm_texels * 3u * sizeof(float));
    UINT high = 128;
    while (high < lm_high) high *= 2;
    lm_high = high;
    lm_pixels = (BYTE *)rt_valloc(LM_WIDE * high * 4u);
    BOOL ok = lm_work && lm_lit && lm_pixels;
    if (ok) {
        /* Light, linear, as a share of what the artists painted. */
        lm_ambient = night ? 0.22f : 0.34f;
        lm_day = night ? 0.0f : 0.55f;
        lm_lamps = 3.20f * p->rt_scene_light;
        lm_sky = 1.0f;
        lm_sun = (night ? 2.50f : 1.95f) * p->rt_sun_boost * p->rt_scene_light;
        lm_bounce = (night ? 3.40f : 1.4f) * p->rt_gi_bounce;
        static const float moon[3] = {0.94f, 1.00f, 1.10f}, dusk[3] = {0.92f, 0.98f, 1.12f}, day[3] = {1.05f, 1.00f, 0.92f};
        for (UINT q = 0; q < 3; ++q) { lm_sun_rgb[q] = night ? moon[q] : day[q]; lm_sky_rgb[q] = dusk[q]; }
        for (UINT r = 0; r < LM_RAYS; ++r) {
            float u = ((float)r + 0.5f) / (float)LM_RAYS, s, c, rad = light_sqrt(u);
            rt_sincos(2.3999632f * (float)r, &s, &c);
            lm_halton[r] = rv3(rad * c, light_sqrt(1.0f - u), rad * s);
        }
        for (UINT t = 0; t < rt_tri_count; ++t) { /* pages are read once, by one */
            float rgb[3];
            if (rt_tri_source[t].face == 0xffffffffu) ship_page_colour(rt_tri_source[t].slot, 0, 0, rgb);
        }
        work_run(lm_send, 0, rt_tri_count, 64);
        lm_hang_lamps(night);
        work_run(lm_trace_face, 0, lm_scene_faces, 2);
        work_run(lm_fill_face, 0, lm_scene_faces, 8);
        lm_expose(night);
        /* Only once the texture is there do the corners change. */
        lm_build_verts();
        work_run(lm_write_face, 0, lm_scene_faces, 8);
        work_run(lm_trace_road, 0, lm_face_count - lm_scene_faces, 2);
        work_run(lm_write_road, 0, lm_face_count - lm_scene_faces, 8);
        ui_hd_release(&lm_spare);
        lm_spare = lm_page;
        lm_spare_serial = ui_present_serial;
        rt_zero(&lm_page, sizeof(lm_page));
        ok = ui_hd_upload(lm_pixels, LM_WIDE, high, &lm_page);
        if (ok) { lm_handle = lm_page.handle; lm_device = *(void **)(game + 0xc8d10); }
    }
    if (lm_work) { VirtualFree(lm_work, 0, MEM_RELEASE); lm_work = 0; }
    if (ok) ref_bake(p); /* while what the scenery came to is at hand */
    if (lm_lit) VirtualFree(lm_lit, 0, MEM_RELEASE);
    if (lm_pixels) VirtualFree(lm_pixels, 0, MEM_RELEASE);
    lm_work = lm_lit = 0; lm_pixels = 0;
    lm_valid = ok;
    wo_render_event("scene_light_texels", lm_texels);
    wo_render_event("scene_light_faces", lm_face_count);
    wo_render_event("scene_light", ok);
    return ok;
}
/* Over an object just queued, in the same half of the native buckets, so it comes right
 * after it and before anything that is blended. */
static void lm_draw(UINT o, int before) {
    if (!lm_valid || o >= rt_scn_obj_count || !lm_object[o].count) return;
    if (*(void **)(game + 0xc8d10) != lm_device) { wo_render_event("rt_invalid_lm_device", 1); lm_forget(); rt_baked_valid = FALSE; return; } /* another device: baked again */
    if (lm_spare.surface && ui_present_serial - lm_spare_serial > 4u) ui_hd_release(&lm_spare);
    int at = *(int *)(game + 0x53f19c);
    if (at < 1 || at + 1 > 4096) return;
    BYTE *extra = render_entries + at * 96;
    copy(extra, render_entries + before * 96, 96);
    *(UINT *)(extra + 0x40) = 0;
    *(const LitVertex **)(extra + 0x48) = lm_verts + lm_object[o].first;
    *(UINT *)(extra + 0x4c) = lm_object[o].count;
    *(const ShadowList **)(extra + 0x50) = lm_lists + o * 32u;
    *(int *)(game + 0x53f19c) = at + 1;
}
