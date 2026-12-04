/* The boards' bars, filled from their picture (Bruno, 2026-12-04: "B at level load, so B replaces ONLY
 * the color fill"). An installed board (wo_billboards.c) shows its picture at the picture's own
 * proportions; where the board is wider (or taller) than that, bars fill it, each a quad drawn from
 * one texel of the picture in the chosen colour. Those are what is changed here, and nothing else:
 * see-through bars have no faces, tiles and stretched pictures are textured as they were.
 *
 * At a level's start the bars are found in the scenery: triangles whose three corners have the one
 * texture coordinate, flat with a picture of the same object and page, that texel inside it. For
 * each edge of a picture with bars beside it a fill is made of the picture as the game shows it
 * (bar_fill_make): the background along that edge, found in its outer six texels coarse to fine
 * (the whole edge's median first, then finer windows of only the texels near the coarser answer),
 * so that letters and logos touching the edge are left out at every scale and a gradient still
 * passes; blurred down the edge more the farther out, so nothing runs across as a streak; with the
 * edge's own grain, texel by texel, from its background texels only. The fills are painted into
 * room no picture uses on the track's own pages, and those pages are made as any other (ui_hd_load).
 *
 * The scenery itself is left as it is: the bake and everything else read it. When the queue is
 * filled (queue_jobs.c) a bar's triangles are drawn from the fill's page, their corners given their
 * place on it. Where anything is not as expected, a bar stays as installed. WO4K_BAR_FILL=0: all do. */
#define BAR_PLACES 96u      /* edges with bars, a level */
#define BAR_LISTS 384u      /* an object's triangles of one page, with bars among them */
#define BAR_TRIANGLES 49152u
#define BAR_POINTS 65536u
#define BAR_SLOTS 3u        /* pages the fills may go on */
#define BAR_HASH 1024u
#define BAR_BAND 6.0f       /* texels of the picture, in from its edge, the fill is made from */
#define BAR_DEEPEST 160.0f  /* texels a bar may reach out */
#define BAR_MARGIN 1u       /* texels round a fill, of its own edge: the filtering reads past it */
#define BAR_LEVELS 8u
#define BAR_FLAT (3.0f / 4096.0f) /* how far off a picture's plane a corner may be: three of the world's units (a model's are 4096 of them) */
enum { BAR_RIGHT, BAR_LEFT, BAR_BELOW, BAR_ABOVE };
/* An edge of a picture with bars: the picture's place on its page (texels, as the board draws it),
 * which side, how far out the bars go; and where its fill is put (texels, on bar_slot[slot]). */
typedef struct BarPlace { UINT set, side; float x0, y0, x1, y1, depth; UINT slot, fx, fy, fw, fh; BOOL placed; } BarPlace;
/* An object's triangles of one page with bars among them: the others first (`outside`), then the bars
 * of each page they go on (`inside`); and where on the fills each corner of the object is (`uv`). */
typedef struct BarList { const ShadowList *lists; const LitVertex *verts; const BYTE *obj; UINT set, of, all, outside, inside[BAR_SLOTS], uv, count; } BarList;
static BarPlace bar_place[BAR_PLACES];
static BarList bar_list[BAR_LISTS];
static WORD bar_triangle[BAR_TRIANGLES][4];
static float bar_uv[BAR_POINTS][2];      /* while found: how far out and along (texels); then on the page */
static BYTE bar_point_place[BAR_POINTS]; /* the edge a corner is beside, and one; 0: none */
static BYTE bar_tri_place[BAR_TRIANGLES];/* the same, of each triangle of a list */
static UINT bar_places, bar_lists, bar_triangles, bar_points;
static WORD bar_hash[BAR_HASH];          /* list + 1, by its lists' address */
static UINT bar_slot[BAR_SLOTS], bar_slots;
static DWORD bar_handle[BAR_SLOTS];
static const void *bar_of;               /* the scenery they are of: its first object */
static BOOL bar_known, bar_live, bar_off, bar_asked;
static const float bar_radii[BAR_LEVELS] = {0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f};

/* --- Where the bars are --- */
static void bar_forget(void) {
    bar_places = bar_lists = bar_triangles = bar_points = bar_slots = 0;
    for (UINT i = 0; i < BAR_HASH; ++i) bar_hash[i] = 0;
    bar_live = FALSE;
}
static BOOL bar_same_uv(const LitVertex *a, const LitVertex *b) { return rt_fabs(a->u - b->u) < 1e-6f && rt_fabs(a->v - b->v) < 1e-6f; }
static BOOL bar_flat(const LitVertex *verts, const ShadowTriangle *q) { return bar_same_uv(verts + q->a, verts + q->b) && bar_same_uv(verts + q->a, verts + q->c); }
/* How a textured triangle lays its picture: a point's place on the page (texels) from where it is. */
typedef struct BarMap { RtVec3 o, du, dv, n; float u0, v0, uu, uv, vv, det; } BarMap;
static BOOL bar_map_of(const LitVertex *a, const LitVertex *b, const LitVertex *c, BarMap *m) {
    float u[3] = {a->u * 256.0f, b->u * 256.0f, c->u * 256.0f}, v[3] = {a->v * 256.0f, b->v * 256.0f, c->v * 256.0f};
    float det = (u[1] - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (v[1] - v[0]);
    if (det < 0.25f && det > -0.25f) return FALSE; /* (under a quarter of a texel: no picture) */
    RtVec3 o = rv3(a->x, a->y, a->z), e = rv3_sub(rv3(b->x, b->y, b->z), o), f = rv3_sub(rv3(c->x, c->y, c->z), o);
    m->o = o; m->u0 = u[0]; m->v0 = v[0];
    /* Along the picture's two directions: how far a point goes for a texel of each. */
    m->du = rv3_mul(rv3_sub(rv3_mul(e, v[2] - v[0]), rv3_mul(f, v[1] - v[0])), 1.0f / det);
    m->dv = rv3_mul(rv3_sub(rv3_mul(f, u[1] - u[0]), rv3_mul(e, u[2] - u[0])), 1.0f / det);
    m->uu = rv3_dot(m->du, m->du); m->uv = rv3_dot(m->du, m->dv); m->vv = rv3_dot(m->dv, m->dv);
    m->det = m->uu * m->vv - m->uv * m->uv;
    RtVec3 n = rv3_cross(m->du, m->dv);
    float l = rv3_dot(n, n);
    if (m->uu < 1e-9f || m->vv < 1e-9f || m->det <= 1e-6f * m->uu * m->vv || l <= 0) return FALSE;
    m->n = rv3_mul(n, 1.0f / light_sqrt(l));
    return TRUE;
}
static void bar_map_at(const BarMap *m, const LitVertex *p, float *u, float *v) {
    RtVec3 d = rv3_sub(rv3(p->x, p->y, p->z), m->o);
    float a = rv3_dot(d, m->du), b = rv3_dot(d, m->dv);
    *u = m->u0 + (a * m->vv - b * m->uv) / m->det;
    *v = m->v0 + (b * m->uu - a * m->uv) / m->det;
}
static float bar_map_off(const BarMap *m, const LitVertex *p) { return rt_fabs(rv3_dot(rv3_sub(rv3(p->x, p->y, p->z), m->o), m->n)); }
static UINT bar_place_for(UINT set, UINT side, float x0, float y0, float x1, float y1) {
    for (UINT i = 0; i < bar_places; ++i) {
        const BarPlace *p = bar_place + i;
        if (p->set == set && p->side == side && rt_fabs(p->x0 - x0) < 0.6f && rt_fabs(p->y0 - y0) < 0.6f && rt_fabs(p->x1 - x1) < 0.6f && rt_fabs(p->y1 - y1) < 0.6f) return i;
    }
    if (bar_places >= BAR_PLACES) return BAR_PLACES;
    BarPlace *p = bar_place + bar_places;
    rt_zero(p, sizeof(*p));
    p->set = set; p->side = side; p->x0 = x0; p->y0 = y0; p->x1 = x1; p->y1 = y1;
    return bar_places++;
}
/* Does any triangle of the object that is not a bar use this corner? A corner is put once in a
 * buffer, with one place on one page: so its bars are left as they are. */
static BOOL bar_shared(const ShadowList *lists, UINT sets, const LitVertex *verts, UINT corner) {
    for (UINT s = 0; s < sets; ++s) for (UINT i = 0; lists[s].triangles && i < lists[s].count; ++i) {
        const ShadowTriangle *q = lists[s].triangles + i;
        if ((q->a == corner || q->b == corner || q->c == corner) && !bar_flat(verts, q)) return TRUE;
    }
    return FALSE;
}
/* The picture a map lays: every textured triangle of the list it lays (the board's pieces of it), as a
 * place on the page (texels: x0 y0 x1 y1); and that grown by the textured triangles touching it, again
 * and again (a board of panels at angles to each other lays each a part of the picture its own way). */
static void bar_picture(const ShadowList *l, const LitVertex *verts, const BarMap *m, float *rect, float *grown) {
    rect[0] = rect[1] = 1e9f; rect[2] = rect[3] = -1e9f;
    for (UINT j = 0; j < l->count; ++j) {
        const ShadowTriangle *r = l->triangles + j;
        const LitVertex *s[3] = {verts + r->a, verts + r->b, verts + r->c};
        if (bar_flat(verts, r)) continue;
        BOOL laid = TRUE;
        for (UINT k = 0; k < 3 && laid; ++k) {
            float u, v;
            bar_map_at(m, s[k], &u, &v);
            laid = rt_fabs(u - s[k]->u * 256.0f) < 0.75f && rt_fabs(v - s[k]->v * 256.0f) < 0.75f && bar_map_off(m, s[k]) < BAR_FLAT;
        }
        for (UINT k = 0; k < 3 && laid; ++k) {
            float u = s[k]->u * 256.0f, v = s[k]->v * 256.0f;
            rect[0] = u < rect[0] ? u : rect[0]; rect[2] = u > rect[2] ? u : rect[2]; rect[1] = v < rect[1] ? v : rect[1]; rect[3] = v > rect[3] ? v : rect[3];
        }
    }
    for (UINT i = 0; i < 4; ++i) grown[i] = rect[i];
    for (BOOL grew = TRUE; grew;) {
        grew = FALSE;
        for (UINT j = 0; j < l->count; ++j) {
            const ShadowTriangle *r = l->triangles + j;
            if (bar_flat(verts, r)) continue;
            float a0 = 1e9f, b0 = 1e9f, a1 = -1e9f, b1 = -1e9f;
            const LitVertex *s[3] = {verts + r->a, verts + r->b, verts + r->c};
            for (UINT k = 0; k < 3; ++k) {
                float u = s[k]->u * 256.0f, v = s[k]->v * 256.0f;
                a0 = u < a0 ? u : a0; a1 = u > a1 ? u : a1; b0 = v < b0 ? v : b0; b1 = v > b1 ? v : b1;
            }
            if (a0 > grown[2] + 1 || a1 < grown[0] - 1 || b0 > grown[3] + 1 || b1 < grown[1] - 1 || (a0 >= grown[0] && a1 <= grown[2] && b0 >= grown[1] && b1 <= grown[3])) continue;
            grown[0] = a0 < grown[0] ? a0 : grown[0]; grown[2] = a1 > grown[2] ? a1 : grown[2];
            grown[1] = b0 < grown[1] ? b0 : grown[1]; grown[3] = b1 > grown[3] ? b1 : grown[3];
            grew = TRUE;
        }
    }
}
/* Does the triangle touch that picture, a corner on one of the picture's own? The installer cuts a board
 * at the picture's edges and starts each bar there; the model's own faces meet only the board's corners. */
static BOOL bar_beside(const ShadowList *l, const LitVertex *verts, const BarMap *m, const LitVertex *const *p) {
    const float near_by = 2.0f / 4096.0f;
    for (UINT j = 0; j < l->count; ++j) {
        const ShadowTriangle *r = l->triangles + j;
        const LitVertex *s[3] = {verts + r->a, verts + r->b, verts + r->c};
        if (bar_flat(verts, r)) continue;
        BOOL laid = TRUE;
        for (UINT k = 0; k < 3 && laid; ++k) {
            float u, v;
            bar_map_at(m, s[k], &u, &v);
            laid = rt_fabs(u - s[k]->u * 256.0f) < 0.75f && rt_fabs(v - s[k]->v * 256.0f) < 0.75f && bar_map_off(m, s[k]) < BAR_FLAT;
        }
        if (!laid) continue;
        for (UINT k = 0; k < 3; ++k) for (UINT c = 0; c < 3; ++c)
            if (rt_fabs(s[k]->x - p[c]->x) < near_by && rt_fabs(s[k]->y - p[c]->y) < near_by && rt_fabs(s[k]->z - p[c]->z) < near_by) return TRUE;
    }
    return FALSE;
}
/* An object's triangles of one page: its bars, and where each of their corners is beside its picture.
 * `avoid`: a place on this page whose picture changes (turning.c), or NULL. */
static void bar_find(const BYTE *obj, const ShadowList *lists, UINT sets, UINT set, const LitVertex *verts, UINT count, const TurnPlace *avoid) {
    const ShadowList *l = lists + set;
    if (!l->triangles || !l->count || l->count > 4096u || bar_lists >= BAR_LISTS || bar_triangles + l->count > BAR_TRIANGLES || bar_points + count > BAR_POINTS) return;
    UINT bars = 0;
    for (UINT i = 0; i < l->count; ++i) {
        const ShadowTriangle *q = l->triangles + i;
        bar_tri_place[bar_triangles + i] = 0;
        if (q->a >= count || q->b >= count || q->c >= count) return;
        if (bar_flat(verts, q)) ++bars;
    }
    if (!bars) return;
    for (UINT k = 0; k < count; ++k) { bar_point_place[bar_points + k] = 0; bar_uv[bar_points + k][0] = bar_uv[bar_points + k][1] = 0; }
    UINT found = 0;
    for (UINT i = 0; i < l->count; ++i) {
        const ShadowTriangle *q = l->triangles + i;
        if (!bar_flat(verts, q)) continue;
        const LitVertex *p[3] = {verts + q->a, verts + q->b, verts + q->c};
        const UINT corner[3] = {q->a, q->b, q->c};
        float tu = p[0]->u * 256.0f, tv = p[0]->v * 256.0f;
        if (avoid && avoid->live && tu >= (float)avoid->x - 1 && tv >= (float)avoid->y - 1 &&
            tu <= (float)(avoid->x + avoid->width) + 1 && tv <= (float)(avoid->y + avoid->height) + 1) continue;
        /* The picture beside it: of the textured triangles flat with it, the nearest whose picture its
         * texel is of (other faces of the board may be nearer: its frame, other pictures). */
        RtVec3 mid = rv3((p[0]->x + p[1]->x + p[2]->x) / 3.0f, (p[0]->y + p[1]->y + p[2]->y) / 3.0f, (p[0]->z + p[1]->z + p[2]->z) / 3.0f);
        BarMap best;
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0, last = -1.0f;
        BOOL laid = FALSE;
        for (UINT tries = 0; tries < 16 && !laid; ++tries) {
            float nearest = 1e30f;
            for (UINT j = 0; j < l->count; ++j) {
                const ShadowTriangle *r = l->triangles + j;
                BarMap m;
                if (bar_flat(verts, r) || !bar_map_of(verts + r->a, verts + r->b, verts + r->c, &m)) continue;
                if (bar_map_off(&m, p[0]) > BAR_FLAT || bar_map_off(&m, p[1]) > BAR_FLAT || bar_map_off(&m, p[2]) > BAR_FLAT) continue;
                RtVec3 at = rv3((verts[r->a].x + verts[r->b].x + verts[r->c].x) / 3.0f, (verts[r->a].y + verts[r->b].y + verts[r->c].y) / 3.0f, (verts[r->a].z + verts[r->b].z + verts[r->c].z) / 3.0f);
                RtVec3 d = rv3_sub(at, mid);
                float dd = rv3_dot(d, d);
                if (dd > last && dd < nearest) { nearest = dd; best = m; }
            }
            if (nearest >= 1e30f) break;
            last = nearest;
            float rect[4], grown[4];
            bar_picture(l, verts, &best, rect, grown);
            x0 = rect[0]; y0 = rect[1]; x1 = rect[2]; y1 = rect[3];
            laid = x1 - x0 >= 8.0f && y1 - y0 >= 8.0f && tu >= grown[0] - 1 && tu <= grown[2] + 1 && tv >= grown[1] - 1 && tv <= grown[3] + 1 && bar_beside(l, verts, &best, p);
        }
        if (!laid) continue;
        /* Which side of it, by the triangle's middle; each corner how far out and how far along. */
        float pu[3], pv[3], cu = 0, cv = 0;
        for (UINT k = 0; k < 3; ++k) { bar_map_at(&best, p[k], pu + k, pv + k); cu += pu[k] / 3.0f; cv += pv[k] / 3.0f; }
        float out[4] = {cu - x1, x0 - cu, cv - y1, y0 - cv};
        UINT side = 0;
        for (UINT k = 1; k < 4; ++k) if (out[k] > out[side]) side = k;
        if (out[side] < 0.25f) continue;
        UINT place = bar_place_for(set, side, x0, y0, x1, y1);
        if (place >= BAR_PLACES) continue;
        float d[3], along[3], reach = 0;
        BOOL fits = TRUE;
        for (UINT k = 0; k < 3 && fits; ++k) {
            float length = side < BAR_BELOW ? y1 - y0 : x1 - x0;
            d[k] = side == BAR_RIGHT ? pu[k] - x1 : side == BAR_LEFT ? x0 - pu[k] : side == BAR_BELOW ? pv[k] - y1 : y0 - pv[k];
            d[k] = d[k] < 0 ? 0 : d[k];
            along[k] = light_clamp(side < BAR_BELOW ? pv[k] - y0 : pu[k] - x0, 0, length);
            BYTE own = bar_point_place[bar_points + corner[k]];
            if ((own && own != place + 1u) || d[k] > BAR_DEEPEST || bar_shared(lists, sets, verts, corner[k])) fits = FALSE;
            reach = d[k] > reach ? d[k] : reach;
        }
        if (!fits) continue;
        for (UINT k = 0; k < 3; ++k) {
            bar_point_place[bar_points + corner[k]] = (BYTE)(place + 1u);
            bar_uv[bar_points + corner[k]][0] = d[k]; bar_uv[bar_points + corner[k]][1] = along[k];
        }
        if (reach > bar_place[place].depth) bar_place[place].depth = reach;
        bar_tri_place[bar_triangles + i] = (BYTE)(place + 1u);
        ++found;
    }
    if (!found) return;
    BarList *t = bar_list + bar_lists++;
    rt_zero(t, sizeof(*t));
    t->lists = lists; t->verts = verts; t->obj = obj; t->set = set; t->of = bar_triangles; t->all = t->outside = l->count; t->uv = bar_points; t->count = count;
    for (UINT i = 0; i < l->count; ++i) {
        const ShadowTriangle *q = l->triangles + i;
        WORD *o = bar_triangle[bar_triangles + i];
        o[0] = q->a; o[1] = q->b; o[2] = q->c; o[3] = q->flags;
    }
    bar_triangles += l->count;
    bar_points += count;
}
/* Once the fills have places: each list's triangles, the others first and then the bars by the page
 * their fill is on, and every corner's place on that page. Bars whose fill found no room stay with
 * the others, as installed. */
static void bar_settle(void) {
    static WORD sorted[4096][4];
    static BYTE tri_place[4096];
    static BYTE which[4096];
    for (UINT i = 0; i < BAR_HASH; ++i) bar_hash[i] = 0;
    for (UINT i = 0; i < bar_lists; ++i) {
        BarList *t = bar_list + i;
        UINT n = t->all, at = 0;
        t->outside = 0;
        for (UINT s = 0; s < BAR_SLOTS; ++s) t->inside[s] = 0;
        for (UINT k = 0; k < n; ++k) {
            UINT p = bar_tri_place[t->of + k];
            which[k] = (BYTE)(p && bar_place[p - 1u].placed ? bar_place[p - 1u].slot : BAR_SLOTS);
            if (which[k] < BAR_SLOTS) ++t->inside[which[k]]; else ++t->outside;
        }
        for (UINT s = 0; s <= BAR_SLOTS; ++s) for (UINT k = 0; k < n; ++k) {
            if (which[k] != (s == 0 ? BAR_SLOTS : s - 1u)) continue;
            for (UINT c = 0; c < 4; ++c) sorted[at][c] = bar_triangle[t->of + k][c];
            tri_place[at++] = bar_tri_place[t->of + k];
        }
        for (UINT k = 0; k < n; ++k) { for (UINT c = 0; c < 4; ++c) bar_triangle[t->of + k][c] = sorted[k][c]; bar_tri_place[t->of + k] = tri_place[k]; }
        for (UINT k = 0; k < t->count; ++k) {
            UINT p = bar_point_place[t->uv + k];
            if (!p || !bar_place[p - 1u].placed) continue;
            const BarPlace *e = bar_place + p - 1u;
            float d = bar_uv[t->uv + k][0], along = bar_uv[t->uv + k][1];
            bar_uv[t->uv + k][0] = ((float)(e->fx + BAR_MARGIN) + d) / 256.0f;
            bar_uv[t->uv + k][1] = ((float)(e->fy + BAR_MARGIN) + along) / 256.0f;
        }
        if (t->outside < n) {
            UINT h = (UINT)((ULONG_PTR)t->lists >> 4) % BAR_HASH;
            while (bar_hash[h]) h = (h + 1u) % BAR_HASH;
            bar_hash[h] = (WORD)(i + 1u);
        }
    }
}
static const BarList *bar_lookup(const void *lists, const void *verts, UINT set) {
    for (UINT h = (UINT)((ULONG_PTR)lists >> 4) % BAR_HASH, n = 0; bar_hash[h] && n < BAR_HASH; h = (h + 1u) % BAR_HASH, ++n) {
        const BarList *t = bar_list + bar_hash[h] - 1u;
        if (t->lists == lists && t->verts == verts && t->set == set) return t;
    }
    return 0;
}

/* --- The fill --- */
static float bar_random(UINT x, UINT y, UINT seed) {
    UINT h = x * 0x9E3779B1u + y * 0x85EBCA77u + seed * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return (float)(h & 0xffffffu) * (1.0f / 16777216.0f);
}
static int bar_mirror(int i, int n) {
    if (n <= 1) return 0;
    int p = 2 * n - 2;
    if (i < 0) i = -i;
    i %= p;
    return i >= n ? p - i : i;
}
/* Rows of three, smoothed by a Gaussian (to four sigmas, mirrored at the ends); `step` floats apart. */
static void bar_smooth(float *v, UINT n, UINT step, float sigma, float *tmp) {
    static float w[4097];
    int r = (int)(4.0f * sigma + 0.5f);
    r = r < 1 ? 1 : r > 2048 ? 2048 : r;
    float sum = 0;
    for (int k = -r; k <= r; ++k) { w[k + r] = lb_exp(-0.5f * (float)(k * k) / (sigma * sigma)); sum += w[k + r]; }
    for (int k = 0; k <= 2 * r; ++k) w[k] /= sum;
    for (UINT y = 0; y < n; ++y) {
        float a[3] = {0, 0, 0};
        for (int k = -r; k <= r; ++k) { const float *s = v + (size_t)bar_mirror((int)y + k, (int)n) * step; a[0] += s[0] * w[k + r]; a[1] += s[1] * w[k + r]; a[2] += s[2] * w[k + r]; }
        tmp[y * 3] = a[0]; tmp[y * 3 + 1] = a[1]; tmp[y * 3 + 2] = a[2];
    }
    for (UINT y = 0; y < n; ++y) { float *d = v + (size_t)y * step; d[0] = tmp[y * 3]; d[1] = tmp[y * 3 + 1]; d[2] = tmp[y * 3 + 2]; }
}
/* The background at a row, seen with a window of `r` texels (between the levels made). */
static void bar_level_at(const float *lv, UINT h, UINT y, float r, float *out) {
    r = light_clamp(r, bar_radii[0], bar_radii[BAR_LEVELS - 1]);
    UINT i = 0;
    while (i + 2 < BAR_LEVELS && bar_radii[i + 1] < r) ++i;
    float f = (r - bar_radii[i]) / (bar_radii[i + 1] - bar_radii[i]);
    const float *a = lv + ((size_t)i * h + y) * 3, *b = lv + ((size_t)(i + 1) * h + y) * 3;
    for (UINT c = 0; c < 3; ++c) out[c] = a[c] * (1.0f - f) + b[c] * f;
}
static float bar_most(const float *a, const float *b) {
    float m = rt_fabs(a[0] - b[0]), g = rt_fabs(a[1] - b[1]), r = rt_fabs(a[2] - b[2]);
    m = g > m ? g : m;
    return r > m ? r : m;
}
/* The pixels along a picture's edge, of a page `width` square (k = width / 256 to a texel). */
static UINT bar_fill_rows(UINT width, float x0, float y0, float x1, float y1, UINT side) {
    const float k = (float)width / 256.0f;
    int a = side < BAR_BELOW ? (int)(y0 * k + 0.5f) : (int)(x0 * k + 0.5f), b = side < BAR_BELOW ? (int)(y1 * k + 0.5f) : (int)(x1 * k + 0.5f);
    return b > a ? (UINT)(b - a) : 0;
}
/* The fill beside one edge of a picture on a page (BGRA): rows along the edge (bar_fill_rows), `out`
 * columns out from it, column 0 next to the picture, into `fill` (BGRA). The place is in texels. */
static BOOL bar_fill_make(const BYTE *page, UINT width, float x0, float y0, float x1, float y1, UINT side, UINT out, BYTE *fill, UINT seed) {
    const float k = (float)width / 256.0f;
    const int X0 = (int)(x0 * k + 0.5f), Y0 = (int)(y0 * k + 0.5f), X1 = (int)(x1 * k + 0.5f), Y1 = (int)(y1 * k + 0.5f);
    const UINT h = bar_fill_rows(width, x0, y0, x1, y1, side), deep = (UINT)(side < BAR_BELOW ? X1 - X0 : Y1 - Y0);
    UINT B = (UINT)(BAR_BAND * k + 0.5f);
    B = B > deep ? deep : B;
    if (X1 <= X0 || Y1 <= Y0 || h < 4 || B < 2 || !out || out > 4096 || h > 4096) return FALSE;
    const UINT longest = h > out ? h : out;
    size_t floats = (size_t)h * B * 3 + (size_t)BAR_LEVELS * h * 3 + (size_t)h * 3 * 5 + (size_t)h * 2 + (size_t)h * out * 6 + (size_t)longest * 6;
    float *band = (float *)rt_valloc((UINT)(floats * sizeof(float)));
    if (!band) return FALSE;
    float *lv = band + (size_t)h * B * 3, *coarse = lv + (size_t)BAR_LEVELS * h * 3, *sums = coarse + (size_t)h * 3, *bg0 = sums + (size_t)h * 3;
    float *agree = bg0 + (size_t)h * 3, *counts = agree + h, *trend = counts + h, *base = trend + (size_t)h * 3, *grain = base + (size_t)h * out * 3, *tmp = grain + (size_t)h * out * 3;
    /* The band: row y along the edge, column j in from it (0: the edge itself). See-through is black. */
    for (UINT y = 0; y < h; ++y) for (UINT j = 0; j < B; ++j) {
        int px = side == BAR_RIGHT ? X1 - 1 - (int)j : side == BAR_LEFT ? X0 + (int)j : X0 + (int)y;
        int py = side == BAR_BELOW ? Y1 - 1 - (int)j : side == BAR_ABOVE ? Y0 + (int)j : Y0 + (int)y;
        px = px < 0 ? 0 : px >= (int)width ? (int)width - 1 : px;
        py = py < 0 ? 0 : py >= (int)width ? (int)width - 1 : py;
        const BYTE *s = page + ((size_t)py * width + (size_t)px) * 4;
        float a = (float)s[3] / 255.0f, *d = band + ((size_t)y * B + j) * 3;
        d[0] = s[0] * a; d[1] = s[1] * a; d[2] = s[2] * a;
    }
    /* The background down the edge. First its trend: a straight line through it, from the whole edge's
     * median on, each time through the texels near the line before (so that a gradient is no outlier,
     * and a letter is). Then window by window, the finest last, what is off that line: the mean of only
     * the band's texels near the answer of the window above. (Off the line, the ends mirror fairly.) */
    const float tau = 0.2f * 255.0f;
    {
        static UINT hist[3][256];
        for (UINT c = 0; c < 3; ++c) for (UINT i = 0; i < 256; ++i) hist[c][i] = 0;
        for (UINT i = 0; i < h * B; ++i) for (UINT c = 0; c < 3; ++c) ++hist[c][(int)light_clamp(band[i * 3 + c] + 0.5f, 0, 255)];
        float median[3];
        for (UINT c = 0; c < 3; ++c) { UINT half = (h * B + 1) / 2, run = 0, v = 0; while (v < 255 && run + hist[c][v] < half) run += hist[c][v++]; median[c] = (float)v; }
        for (UINT y = 0; y < h; ++y) for (UINT c = 0; c < 3; ++c) trend[y * 3 + c] = median[c];
        for (UINT pass = 0; pass < 4; ++pass) {
            double n = 0, sy = 0, syy = 0, sv[3] = {0, 0, 0}, syv[3] = {0, 0, 0};
            for (UINT y = 0; y < h; ++y) for (UINT j = 0; j < B; ++j) {
                const float *p = band + ((size_t)y * B + j) * 3;
                if (bar_most(p, trend + y * 3) >= tau) continue;
                n += 1; sy += y; syy += (double)y * y;
                for (UINT c = 0; c < 3; ++c) { sv[c] += p[c]; syv[c] += (double)y * p[c]; }
            }
            if (n < 0.25 * (double)(h * B)) break;
            double my = sy / n, spread = syy / n - my * my;
            for (UINT c = 0; c < 3; ++c) {
                double mean = sv[c] / n, slope = spread > 1e-6 ? (syv[c] / n - my * mean) / spread : 0;
                for (UINT y = 0; y < h; ++y) trend[y * 3 + c] = (float)(mean + slope * ((double)y - my));
            }
        }
        for (UINT i = 0; i < h * 3; ++i) coarse[i] = 0;
    }
    for (int i = (int)BAR_LEVELS - 1; i >= 0; --i) {
        const int R = (int)(bar_radii[i] * k + 0.5f);
        float *lvl = lv + (size_t)i * h * 3;
        for (UINT y = 0; y < h; ++y) {
            float s[3] = {0, 0, 0}, n = 0, at[3];
            for (UINT c = 0; c < 3; ++c) at[c] = trend[y * 3 + c] + coarse[y * 3 + c];
            for (UINT j = 0; j < B; ++j) {
                const float *p = band + ((size_t)y * B + j) * 3;
                if (bar_most(p, at) < tau) { for (UINT c = 0; c < 3; ++c) s[c] += p[c] - trend[y * 3 + c]; n += 1; }
            }
            sums[y * 3] = s[0]; sums[y * 3 + 1] = s[1]; sums[y * 3 + 2] = s[2]; counts[y] = n;
        }
        for (UINT y = 0; y < h; ++y) {
            float s[3] = {0, 0, 0}, n = 0;
            for (int o = -R; o <= R; ++o) { int r = bar_mirror((int)y + o, (int)h); s[0] += sums[r * 3]; s[1] += sums[r * 3 + 1]; s[2] += sums[r * 3 + 2]; n += counts[r]; }
            BOOL enough = n / (float)(2 * R + 1) > 0.25f * (float)B; /* (a quarter of the band's texels: the background) */
            for (UINT c = 0; c < 3; ++c) lvl[y * 3 + c] = enough ? s[c] / n : coarse[y * 3 + c];
        }
        bar_smooth(lvl, h, 3, (float)R / 2.0f > 0.5f ? (float)R / 2.0f : 0.5f, tmp);
        copy((BYTE *)coarse, (const BYTE *)lvl, h * 12u);
        for (UINT y = 0; y < h * 3; ++y) lvl[y] += trend[y];
    }
    /* Next to the picture its edge runs on, where it is the background itself: a letter cut by the
     * edge stays cut, as with plain bars. */
    const float rmin = 3.0f, grow = 1.0f;
    for (UINT y = 0; y < h; ++y) {
        bar_level_at(lv, h, y, rmin, bg0 + y * 3);
        agree[y] = light_clamp(1.0f - bar_most(band + (size_t)y * B * 3, bg0 + y * 3) / (0.12f * 255.0f), 0, 1);
    }
    const float *small = lv + 2u * h * 3;
    const UINT p = k >= 1.5f ? (UINT)(k + 0.5f) : 1u; /* a texel */
    const float span = (float)B - (float)p > 1.0f ? (float)B - (float)p : 1.0f;
    for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < out; ++x) {
        float d = ((float)x + 0.5f) / k, bg[3];
        bar_level_at(lv, h, y, rmin + grow * d, bg);
        float nearby = lb_exp(-d / 0.8f) * agree[y];
        const float *e = band + (size_t)y * B * 3;
        float *o = base + ((size_t)y * out + x) * 3, *g = grain + ((size_t)y * out + x) * 3;
        for (UINT c = 0; c < 3; ++c) { o[c] = e[c] * nearby + bg[c] * (1.0f - nearby); g[c] = 0; }
        /* The grain: a texel of the band near its row (the farther out, the farther off), picked at
         * random, less its own background; one that is part of something else is passed over. */
        UINT cx = x / p, cy = y / p, ox = x - cx * p, oy = y - cy * p;
        for (UINT t = 0; t < 6; ++t) {
            float rx = bar_random(cx, cy, seed + 13u * t), ry = bar_random(cx, cy, seed + 13u * t + 5u) - 0.5f;
            BOOL flip = bar_random(cx, cy, seed + 13u * t + 9u) < 0.5f;
            int sx = (int)(rx * span) + (int)(flip ? p - 1u - ox : ox);
            sx = sx < 0 ? 0 : sx >= (int)B ? (int)B - 1 : sx;
            int sy = (int)light_clamp((float)(cy * p + oy) + ry * 2.0f * (1.0f + 0.8f * d) * k, 0, (float)(h - 1));
            const float *s = band + ((size_t)sy * B + (size_t)sx) * 3, *m = small + (size_t)sy * 3;
            if (bar_most(s, m) < 0.08f * 255.0f) { for (UINT c = 0; c < 3; ++c) g[c] = s[c] - m[c]; break; }
        }
    }
    /* The grain as the game filters a texel: softened, both ways. */
    for (UINT y = 0; y < h; ++y) bar_smooth(grain + (size_t)y * out * 3, out, 3, 0.3f * k, tmp);
    for (UINT x = 0; x < out; ++x) bar_smooth(grain + (size_t)x * 3, h, out * 3u, 0.3f * k, tmp);
    for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < out; ++x) {
        float d = ((float)x + 0.5f) / k, nearby = lb_exp(-d / 0.8f) * agree[y];
        const float *o = base + ((size_t)y * out + x) * 3, *g = grain + ((size_t)y * out + x) * 3;
        BYTE *f = fill + ((size_t)y * out + x) * 4;
        for (UINT c = 0; c < 3; ++c) f[c] = (BYTE)light_clamp(o[c] + g[c] * (1.0f - nearby) + 0.5f, 0, 255);
        f[3] = 255;
    }
    VirtualFree(band, 0, MEM_RELEASE);
    return TRUE;
}

/* --- Room for them --- */
static void bar_room_take(BYTE *room, int x, int y, int w, int h) {
    for (int j = y < 0 ? 0 : y; j < y + h && j < 256; ++j) for (int i = x < 0 ? 0 : x; i < x + w && i < 256; ++i) room[j * 256 + i] = 0;
}
/* Of a page, what no picture uses (texels): see-through on the sheet, in no picture's place, and drawn
 * from by no triangle of the scenery. */
static UINT bar_room(UINT slot, UINT sets, BYTE *room) {
    const ShipPageSource *s = ship_page_source + slot;
    if (slot >= SHIP_SLOTS || !s->known) return 0;
    BYTE *native = hd_native_page(s->name, s->page, s->pages, 256);
    if (!native) return 0;
    for (UINT i = 0; i < 256u * 256u; ++i) room[i] = native[i * 4 + 3] == 0;
    VirtualFree(native, 0, MEM_RELEASE);
    for (UINT k = 0; k < 2; ++k) {
        const HdRegion *r = k ? sd_regions : hd_regions;
        UINT n = k ? sd_region_count : hd_region_count;
        for (UINT i = 0; r && i < n; ++i) if (r[i].page == s->page && startup_name(s->name, r[i].native)) bar_room_take(room, (int)r[i].x, (int)r[i].y, (int)r[i].width, (int)r[i].height);
    }
    BYTE **objects = *(BYTE ***)(game + 0x6650fc);
    UINT walked = 0;
    for (BYTE *o = objects ? objects[0] : 0; o && walked < 4096u; o = *(BYTE **)(o + 0x3c), ++walked) {
        WORD magic = *(const WORD *)(o + 0x18);
        const ShadowList *lists = *(const ShadowList *const *)(o + 0x1c);
        const LitVertex *verts = *(const LitVertex *const *)(o + 0x2c);
        int count = *(const SHORT *)(o + 0x10);
        if ((magic != 0x3039 && magic != 0xcfc7) || !lists || !verts || count <= 0 || slot >= sets) continue;
        const ShadowList *l = lists + slot;
        for (UINT i = 0; l->triangles && i < l->count && l->count <= 4096u; ++i) {
            const ShadowTriangle *q = l->triangles + i;
            if (q->a >= (UINT)count || q->b >= (UINT)count || q->c >= (UINT)count) continue;
            float u0 = 1e9f, v0 = 1e9f, u1 = -1e9f, v1 = -1e9f;
            const LitVertex *p[3] = {verts + q->a, verts + q->b, verts + q->c};
            for (UINT c = 0; c < 3; ++c) {
                float u = p[c]->u * 256.0f, v = p[c]->v * 256.0f;
                u0 = u < u0 ? u : u0; u1 = u > u1 ? u : u1; v0 = v < v0 ? v : v0; v1 = v > v1 ? v : v1;
            }
            bar_room_take(room, (int)u0 - 1, (int)v0 - 1, (int)(u1 - (float)(int)u0) + 3, (int)(v1 - (float)(int)v0) + 3);
        }
    }
    UINT roomy = 0;
    for (UINT i = 0; i < 256u * 256u; ++i) roomy += room[i];
    return roomy;
}
/* The first place (top left first) a rectangle of room has, taken. */
static BOOL bar_pack(BYTE *room, UINT w, UINT h, UINT *x, UINT *y) {
    static UINT sum[257 * 257];
    if (!w || !h || w > 256 || h > 256) return FALSE;
    for (UINT i = 0; i <= 256; ++i) sum[i] = sum[i * 257] = 0;
    for (UINT j = 0; j < 256; ++j) for (UINT i = 0; i < 256; ++i)
        sum[(j + 1) * 257 + i + 1] = room[j * 256 + i] + sum[j * 257 + i + 1] + sum[(j + 1) * 257 + i] - sum[j * 257 + i];
    for (UINT j = 0; j + h <= 256; ++j) for (UINT i = 0; i + w <= 256; ++i) {
        if (sum[(j + h) * 257 + i + w] - sum[j * 257 + i + w] - sum[(j + h) * 257 + i] + sum[j * 257 + i] != w * h) continue;
        *x = i; *y = j;
        bar_room_take(room, (int)i, (int)j, (int)w, (int)h);
        return TRUE;
    }
    return FALSE;
}
static BOOL bar_same_sheet(UINT a, UINT b) {
    const char *p = ship_page_source[a].name, *q = ship_page_source[b].name;
    if (!ship_page_source[a].known || !ship_page_source[b].known) return FALSE;
    while (*p && *p == *q) { ++p; ++q; }
    return *p == *q;
}
/* A page of the sheet, made with its fills: its own pixels as any page has them, the fills painted in. */
static BYTE *bar_page_pixels(UINT slot, UINT *width) {
    const ShipPageSource *s = ship_page_source + slot;
    *width = 0;
    BYTE *pixels = hd_asset_pixels(s->name, s->page, s->pages, width);
    if (!pixels) { *width = 1024; pixels = hd_native_page(s->name, s->page, s->pages, 1024); }
    if (!pixels || *width < 256) { if (pixels) VirtualFree(pixels, 0, MEM_RELEASE); return 0; }
    return pixels;
}
static void bar_paint(BYTE *page, UINT width, const BarPlace *e, const BYTE *fill, UINT rows, UINT out, UINT fill_width) {
    const UINT K = width / 256u;
    const float scale = (float)fill_width / (float)width; /* the fill's pixels to the page's */
    for (UINT Y = e->fy * K; Y < (e->fy + e->fh) * K && Y < width; ++Y) for (UINT X = e->fx * K; X < (e->fx + e->fw) * K && X < width; ++X) {
        float x = ((float)X + 0.5f - (float)((e->fx + BAR_MARGIN) * K)) * scale - 0.5f, y = ((float)Y + 0.5f - (float)((e->fy + BAR_MARGIN) * K)) * scale - 0.5f;
        int fx = (int)light_clamp(x + 0.5f, 0, (float)(out - 1)), fy = (int)light_clamp(y + 0.5f, 0, (float)(rows - 1));
        copy(page + ((size_t)Y * width + X) * 4, fill + ((size_t)fy * out + (size_t)fx) * 4, 4);
    }
}
/* A page made again, as ui_native_load makes them; FALSE leaves the one it had. */
static BOOL bar_upload(UINT slot, BYTE *pixels, UINT width) {
    const ShipPageSource *s = ship_page_source + slot;
    UiHdPage fresh = {0}, opaque = {0}, shade = {0}, sun = {0};
    ship_page_loaded(slot, s->name, s->page, s->pages);
    BOOL ok = ui_hd_load(slot, s->name, s->page, s->pages, FALSE, FALSE, pixels, width, &fresh, &opaque, &shade, &sun) && fresh.handle;
    ship_page_fallback(slot);
    if (!ok) { ui_hd_release(&fresh); ui_hd_release(&opaque); ui_hd_release(&shade); ui_hd_release(&sun); return FALSE; }
    ui_hd_commit_page(slot, &fresh);
    ui_hd_release(ui_hd_opaque_pages + slot); ui_hd_opaque_pages[slot] = opaque;
    ui_hd_release(ui_hd_shade_pages + slot); ui_hd_shade_pages[slot] = shade;
    ui_hd_release(ui_hd_sun_pages + slot); ui_hd_sun_pages[slot] = sun;
    return TRUE;
}
static BOOL bar_turning(UINT slot) {
    for (UINT k = 0; k < TURN_KINDS; ++k) if (turn_place[k].live && turn_place[k].slot == slot) return TRUE;
    return FALSE;
}

/* --- A level's --- */
static void bar_dump(void);
static void bar_build(void) {
    bar_forget();
    UINT sets = *(const WORD *)(game + 0xc8620) + 1u;
    if (sets > 32u) return;
    BYTE **objects = *(BYTE ***)(game + 0x6650fc);
    UINT walked = 0;
    for (BYTE *o = objects ? objects[0] : 0; o && walked < 4096u; o = *(BYTE **)(o + 0x3c), ++walked) {
        WORD magic = *(const WORD *)(o + 0x18);
        const ShadowList *lists = *(const ShadowList *const *)(o + 0x1c);
        const LitVertex *verts = *(const LitVertex *const *)(o + 0x2c);
        int count = *(const SHORT *)(o + 0x10);
        if ((magic != 0x3039 && magic != 0xcfc7) || !lists || !verts || count <= 0) continue;
        for (UINT s = 0; s < sets && s < SHIP_SLOTS; ++s) {
            if (!ship_page_source[s].known || !track_page_slot(ship_page_source[s].name)) continue;
            const TurnPlace *avoid = 0;
            for (UINT k = 0; k < TURN_KINDS; ++k) if (turn_place[k].live && turn_place[k].slot == s) avoid = turn_place + k;
            bar_find(o, lists, sets, s, verts, (UINT)count, avoid);
        }
    }
    wo_render_event("bar_fill_edges", bar_places);
    if (!bar_places) return;
    /* Room: the sheet's pages, the emptiest first. */
    static BYTE room[BAR_SLOTS][256 * 256], spare[256 * 256];
    UINT candidate[SHIP_SLOTS], roomy[SHIP_SLOTS], candidates = 0;
    for (UINT s = 0; s < sets && s < SHIP_SLOTS; ++s) {
        if (!bar_same_sheet(s, bar_place[0].set) || bar_turning(s) || ship_paint_sheet(ship_page_source[s].name, ship_page_source[s].page) ||
            ship_icon_sheet(ship_page_source[s].name) || prop_page(ship_page_source[s].name, ship_page_source[s].page)) continue;
        UINT f = bar_room(s, sets, spare);
        if (f < 64u * 64u) continue;
        UINT at = candidates++;
        while (at && roomy[at - 1] < f) { candidate[at] = candidate[at - 1]; roomy[at] = roomy[at - 1]; --at; }
        candidate[at] = s; roomy[at] = f;
    }
    /* The largest fills first, each on the first page with room for it. */
    BYTE order[BAR_PLACES];
    for (UINT i = 0; i < bar_places; ++i) {
        BarPlace *e = bar_place + i;
        float along = e->side < BAR_BELOW ? e->y1 - e->y0 : e->x1 - e->x0;
        e->fw = (UINT)(e->depth + 0.999f) + 2u * BAR_MARGIN + 1u;
        e->fh = (UINT)(along + 0.999f) + 2u * BAR_MARGIN;
        UINT at = i;
        while (at && bar_place[order[at - 1]].fw * bar_place[order[at - 1]].fh < e->fw * e->fh) { order[at] = order[at - 1]; --at; }
        order[at] = (BYTE)i;
    }
    for (UINT n = 0; n < bar_places; ++n) {
        BarPlace *e = bar_place + order[n];
        if (e->depth < 0.5f) continue;
        for (UINT k = 0; k < BAR_SLOTS && !e->placed; ++k) {
            if (k == bar_slots) {
                if (k >= candidates) break;
                bar_slot[k] = candidate[k];
                bar_room(bar_slot[k], sets, room[k]);
                ++bar_slots;
            }
            if (bar_pack(room[k], e->fw, e->fh, &e->fx, &e->fy)) { e->slot = k; e->placed = TRUE; }
        }
    }
    /* Painted: each picture's page read once, each fill made from it and put on its page. */
    BYTE *page[BAR_SLOTS] = {0};
    UINT width[BAR_SLOTS] = {0}, painted = 0;
    for (UINT k = 0; k < bar_slots; ++k) page[k] = bar_page_pixels(bar_slot[k], width + k);
    for (UINT i = 0; i < bar_places; ++i) {
        BarPlace *first = bar_place + i;
        BOOL done = TRUE;
        for (UINT j = 0; j < i; ++j) if (bar_place[j].set == first->set) done = FALSE;
        if (!done) continue;
        UINT source_width = 0;
        BYTE *source = bar_page_pixels(first->set, &source_width);
        for (UINT j = i; j < bar_places; ++j) {
            BarPlace *e = bar_place + j;
            if (e->set != first->set || !e->placed) continue;
            if (!source || !page[e->slot]) { e->placed = FALSE; continue; }
            UINT rows = bar_fill_rows(source_width, e->x0, e->y0, e->x1, e->y1, e->side);
            UINT out = (UINT)((e->depth + 1.0f + (float)BAR_MARGIN) * (float)source_width / 256.0f + 0.5f);
            BYTE *fill = rows && out ? (BYTE *)rt_valloc(rows * out * 4u) : 0;
            if (fill && bar_fill_make(source, source_width, e->x0, e->y0, e->x1, e->y1, e->side, out, fill, 7u + j * 101u)) {
                bar_paint(page[e->slot], width[e->slot], e, fill, rows, out, source_width);
                ++painted;
            } else e->placed = FALSE;
            if (fill) VirtualFree(fill, 0, MEM_RELEASE);
        }
        if (source) VirtualFree(source, 0, MEM_RELEASE);
    }
    /* Made: each page as any other. (ui_hd_load lets the pixels go.) */
    for (UINT k = 0; k < bar_slots; ++k) {
        BOOL ok = page[k] && bar_upload(bar_slot[k], page[k], width[k]);
        bar_handle[k] = ok ? ((const DWORD *)(game + 0xc7910))[bar_slot[k]] : 0;
        if (!ok) for (UINT i = 0; i < bar_places; ++i) if (bar_place[i].placed && bar_place[i].slot == k) bar_place[i].placed = FALSE;
        wo_render_event("bar_fill_slot", ok ? bar_slot[k] : 0xffffu);
    }
    bar_settle();
    UINT shown = 0, left = 0;
    for (UINT i = 0; i < bar_lists; ++i) { for (UINT s = 0; s < BAR_SLOTS; ++s) shown += bar_list[i].inside[s]; }
    for (UINT i = 0; i < bar_places; ++i) left += !bar_place[i].placed;
    bar_live = shown != 0;
    wo_render_event("bar_fill_triangles", shown);
    wo_render_event("bar_fill_left", left);
    bar_dump();
    (void)painted;
}
/* WO4K_BAR_DUMP=<folder>: bars-nraceNN.txt, for each object with filled bars a free camera pose that looks
 * at them from the road's side (x,y,z,heading,up as WO2097_FREECAM takes them), then how many triangles,
 * the object's number (as billboard-layout.json has it), the page and the picture's place on it. */
static void bar_dump(void) {
    WCHAR path[MAX_PATH];
    UINT n = GetEnvironmentVariableW(L"WO4K_BAR_DUMP", path, MAX_PATH - 32), slot = scene_current_track_slot();
    if (!n || n >= MAX_PATH - 32) return;
    static const WCHAR name[] = L"bars-nrace";
    path[n++] = (WCHAR)92;
    for (UINT i = 0; name[i]; ++i) path[n++] = name[i];
    path[n++] = (WCHAR)(L'0' + slot / 10u % 10u); path[n++] = (WCHAR)(L'0' + slot % 10u);
    path[n++] = L'.'; path[n++] = L't'; path[n++] = L'x'; path[n++] = L't'; path[n] = 0;
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return;
    scene_weld_put(f, "# x y z heading up (a free camera pose), triangles, object number, page, picture x0 y0 x1 y1, object"); scene_weld_put(f, line_end);
    const BYTE *track = *(const BYTE *const *)(game + 0x65f794);
    LONG roads = track ? *(const LONG *)track : 0;
    const LONG *road = track ? *(const LONG *const *)(track + 12) : 0;
    for (UINT i = 0; i < bar_lists; ++i) {
        const BarList *t = bar_list + i;
        UINT shown = t->inside[0] + t->inside[1] + t->inside[2];
        const BYTE *skel = *(const BYTE *const *)(t->obj + 0x30);
        float m[16];
        if (!shown || !skel || !rt_skeleton_matrix(m, skel, 0)) continue;
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        RtVec3 normal = rv3(0, 0, 0);
        for (UINT k = t->outside; k < t->all; ++k) {
            const WORD *q = bar_triangle[t->of + k];
            const LitVertex *p[3] = {t->verts + q[0], t->verts + q[1], t->verts + q[2]};
            float w[3][3];
            for (UINT c = 0; c < 3; ++c) for (UINT a = 0; a < 3; ++a) {
                w[c][a] = (p[c]->x * m[a] + p[c]->y * m[4 + a] + p[c]->z * m[8 + a] + m[12 + a]) * 4096.0f;
                lo[a] = w[c][a] < lo[a] ? w[c][a] : lo[a]; hi[a] = w[c][a] > hi[a] ? w[c][a] : hi[a];
            }
            normal = rv3_add(normal, rv3_cross(rv3(w[1][0] - w[0][0], w[1][1] - w[0][1], w[1][2] - w[0][2]), rv3(w[2][0] - w[0][0], w[2][1] - w[0][1], w[2][2] - w[0][2])));
        }
        float l = light_sqrt(rv3_dot(normal, normal));
        if (l <= 0) continue;
        normal = rv3_mul(normal, 1.0f / l);
        RtVec3 mid = rv3((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2);
        float wide = light_sqrt((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2]));
        RtVec3 at[2] = {rv3_add(mid, rv3_mul(normal, wide * 1.1f)), rv3_sub(mid, rv3_mul(normal, wide * 1.1f))};
        float closest[2] = {1e30f, 1e30f};
        for (LONG r = 0; road && r < roads && r < 16384; ++r) for (UINT s = 0; s < 2; ++s) {
            RtVec3 d = rv3_sub(rv3((float)road[r * 4], (float)road[r * 4 + 1], (float)road[r * 4 + 2]), at[s]);
            float dd = rv3_dot(d, d);
            closest[s] = dd < closest[s] ? dd : closest[s];
        }
        RtVec3 eye = at[closest[1] < closest[0] ? 1 : 0], look = rv3_sub(mid, eye);
        float heading = refresh_atan2(look.x, look.z) * (180.0f / 3.14159265f);
        float flat = light_sqrt(look.x * look.x + look.z * look.z), up = -refresh_atan2(look.y, flat) * (180.0f / 3.14159265f);
        if (heading < 0) heading += 360.0f;
        scene_weld_number(f, (float)(LONG)-eye.x, FALSE); scene_weld_number(f, (float)(LONG)-eye.y, FALSE); scene_weld_number(f, (float)(LONG)-eye.z, FALSE); /* (the game keeps its camera's place negated) */
        scene_weld_number(f, (float)(LONG)(heading + 0.5f), FALSE); scene_weld_number(f, (float)(LONG)(up < 0 ? up - 0.5f : up + 0.5f), FALSE);
        scene_weld_number(f, (float)shown, FALSE);
        UINT number = 0;
        for (const BYTE *o = (*(BYTE ***)(game + 0x6650fc))[0]; o && o != t->obj && number < 4096u; o = *(BYTE **)(o + 0x3c)) ++number;
        scene_weld_number(f, (float)number, FALSE); scene_weld_number(f, (float)t->set, FALSE);
        for (UINT k = t->outside; k < t->all; ++k) {
            UINT p = bar_tri_place[t->of + k];
            if (!p) continue;
            const BarPlace *e = bar_place + p - 1u;
            scene_weld_number(f, e->x0, FALSE); scene_weld_number(f, e->y0, FALSE); scene_weld_number(f, e->x1, FALSE); scene_weld_number(f, e->y1, FALSE);
            break;
        }
        char obj[17]; for (UINT c = 0; c < 16; ++c) obj[c] = (char)(t->obj[c] >= 32 && t->obj[c] < 127 ? t->obj[c] : 0); obj[16] = 0;
        scene_weld_put(f, obj); scene_weld_put(f, line_end);
    }
    CloseHandle(f);
}
/* Are the fills' pages still theirs? (A new device makes the pages again, without them.) */
static BOOL bar_on(void) {
    if (!bar_live || scene_leaving) return FALSE;
    for (UINT k = 0; k < bar_slots; ++k) if (bar_handle[k] && ((const DWORD *)(game + 0xc7910))[bar_slot[k]] != bar_handle[k]) return FALSE;
    return TRUE;
}
/* A load begins (scene_level_load_frame): the next level's are found anew, wherever its scenery is. */
static void board_bars_forget(void) { bar_known = FALSE; bar_of = 0; bar_live = FALSE; }
/* Once the level's scenery is in (scene_light_prepare_now, after the bake), and again while racing. */
static void board_bars_prepare(void) {
    if (!bar_asked) {
        WCHAR v[4];
        bar_asked = TRUE;
        bar_off = GetEnvironmentVariableW(L"WO4K_BAR_FILL", v, 4) && v[0] == L'0';
    }
    if (bar_off || !game) return;
    BYTE **objects = *(BYTE ***)(game + 0x6650fc);
    const void *head = objects ? objects[0] : 0;
    if (!head) return;
    if (bar_known && bar_of == head) {
        /* (Pages made again under it, by a new device: its bars as installed until the next level. Not
         * made again here: the frame's jobs may be reading the lists on other threads.) */
        if (bar_live && !bar_on()) { bar_live = FALSE; wo_render_event("bar_fill_lost", 1); }
        return;
    }
    bar_known = TRUE; bar_of = head;
    bar_build();
}
