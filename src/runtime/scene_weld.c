/* Sealed scenery. The 1996 levels are objects placed by hand, and where two meet their corners are often a unit
 * or two apart (their origins were rounded): a dark seam that widens as the camera comes close (Talon's light
 * strips: wall_a5 and grid2, one unit off on each axis). Hundreds on every track, the road's edge among them.
 * As a level loads, before its light is worked out, corners closer than WELD_REACH are made one: the road's never
 * move (the scenery goes to them), else they go where most of them already are. Then a corner lying along another's
 * edge, not at its ends, is put onto that edge. Never two corners of one triangle, never a triangle turned over,
 * never a layer onto what it lies on (a picture laid over a wall stays over it), never what moves (fans, trains,
 * cameras, anything hung from another). The game's units: a corner is whole there, so made one they meet exactly.
 * WO4K_WELD=0: as the game has it. */
#define WELD_REACH 3.0f
#define WELD_CELLS 65536u
#define WELD_EDGE_CELL 64.0f
#define WELD_GROUP 64u
#define WELD_OBJECTS 4096u
enum { WELD_FREE, WELD_FIXED, WELD_OUT };
typedef struct WeldSet {
    UINT points, triangles;
    float (*at)[3];       /* where, in the game's units */
    BYTE *kind;           /* WELD_FREE may move, WELD_FIXED never does (the road), WELD_OUT is left out */
    WORD *owner;          /* whose (the road's: 0xffff) */
    UINT (*tri)[3];
    /* worked out */
    UINT *first, *around; /* the triangles about each point */
    BYTE *moved;
    UINT pairs, moved_count, tees, layers, shared, wide, turned;
} WeldSet;
static void weld_sub(const float *a, const float *b, float *o) { o[0] = a[0] - b[0]; o[1] = a[1] - b[1]; o[2] = a[2] - b[2]; }
static void weld_cross(const float *a, const float *b, float *o) {
    o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
}
static float weld_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float weld_far2(const float *a, const float *b) { float d[3]; weld_sub(a, b, d); return weld_dot(d, d); }
static BOOL weld_same(const float *a, const float *b) { return a[0] == b[0] && a[1] == b[1] && a[2] == b[2]; }
static int weld_floor(float v) { int i = (int)v; return v < (float)i ? i - 1 : i; }
static UINT weld_cell(int x, int y, int z) { return rt_hash((DWORD)x * 73856093u ^ (DWORD)y * 19349663u ^ (DWORD)z * 83492791u) & (WELD_CELLS - 1u); }
/* A triangle's facing, not made unit (FALSE: it has none). */
static BOOL weld_facing(const WeldSet *s, UINT t, float *n) {
    float e1[3], e2[3];
    const UINT *c = s->tri[t];
    weld_sub(s->at[c[1]], s->at[c[0]], e1); weld_sub(s->at[c[2]], s->at[c[0]], e2); weld_cross(e1, e2, n);
    return weld_dot(n, n) > 1e-6f;
}
static void weld_middle(const WeldSet *s, UINT t, float *m) {
    const UINT *c = s->tri[t];
    for (UINT q = 0; q < 3; ++q) m[q] = (s->at[c[0]][q] + s->at[c[1]][q] + s->at[c[2]][q]) * (1.0f / 3.0f);
}
/* Whether p lies over triangle t, seen along its facing n. */
static BOOL weld_over(const WeldSet *s, UINT t, const float *n, const float *p) {
    const UINT *c = s->tri[t];
    for (UINT e = 0; e < 3; ++e) {
        float along[3], to[3], k[3];
        weld_sub(s->at[c[(e + 1) % 3]], s->at[c[e]], along); weld_sub(p, s->at[c[e]], to); weld_cross(along, to, k);
        if (weld_dot(k, n) < -1e-3f * weld_dot(n, n)) return FALSE;
    }
    return TRUE;
}
/* Two triangles one over the other, facing the same way or back to back: a layer. */
static BOOL weld_layer_of(const WeldSet *s, UINT ta, UINT tb) {
    float na[3], nb[3], ca[3], cb[3], d[3];
    if (!weld_facing(s, ta, na) || !weld_facing(s, tb, nb)) return FALSE;
    float k = weld_dot(na, nb), la = weld_dot(na, na), lb = weld_dot(nb, nb);
    if (k * k < 0.9025f * la * lb) return FALSE; /* (|cos| under 0.95: they meet at an angle) */
    weld_middle(s, ta, ca); weld_middle(s, tb, cb);
    weld_sub(ca, s->at[s->tri[tb][0]], d);
    float off = weld_dot(d, nb);
    if (off * off > 64.0f * lb) return FALSE; /* (more than 8 units apart) */
    return weld_over(s, tb, nb, ca) || weld_over(s, ta, na, cb);
}
static BOOL weld_layered(const WeldSet *s, UINT a, UINT b) {
    for (UINT i = s->first[a]; i < s->first[a + 1]; ++i)
        for (UINT j = s->first[b]; j < s->first[b + 1]; ++j)
            if (weld_layer_of(s, s->around[i], s->around[j])) return TRUE;
    return FALSE;
}
static BOOL weld_shares(const WeldSet *s, UINT a, UINT b) { /* a triangle */
    for (UINT i = s->first[a]; i < s->first[a + 1]; ++i) {
        const UINT *c = s->tri[s->around[i]];
        if (c[0] == b || c[1] == b || c[2] == b) return TRUE;
    }
    return FALSE;
}
/* Whether point a may go to `to`: none of its triangles may lose its size, turn over, or have two corners in one. */
static BOOL weld_may(WeldSet *s, UINT a, const float *to) {
    for (UINT i = s->first[a]; i < s->first[a + 1]; ++i) {
        UINT t = s->around[i];
        const UINT *c = s->tri[t];
        float was[3], now[3], e1[3], e2[3], p[3][3];
        if (!weld_facing(s, t, was)) continue; /* (already none) */
        for (UINT k = 0; k < 3; ++k) {
            if (c[k] != a && weld_same(s->at[c[k]], to)) return FALSE;
            for (UINT q = 0; q < 3; ++q) p[k][q] = c[k] == a ? to[q] : s->at[c[k]][q];
        }
        weld_sub(p[1], p[0], e1); weld_sub(p[2], p[0], e2); weld_cross(e1, e2, now);
        if (weld_dot(now, now) < 1.0f || weld_dot(now, was) <= 0) { ++s->turned; return FALSE; }
    }
    return TRUE;
}
/* Whether a may join those of its group already at `to`: through a third, two that may not meet would. */
static BOOL weld_joins(WeldSet *s, UINT a, const UINT *member, UINT k, const float *to) {
    for (UINT i = 0; i < k; ++i) {
        UINT b = member[i];
        if (b == a || !weld_same(s->at[b], to)) continue;
        if (weld_shares(s, a, b)) { ++s->shared; return FALSE; }
        if (weld_layered(s, a, b)) { ++s->layers; return FALSE; }
    }
    return weld_may(s, a, to);
}
static void weld_move(WeldSet *s, UINT a, const float *to) {
    for (UINT q = 0; q < 3; ++q) s->at[a][q] = to[q];
    s->moved[a] = 1; ++s->moved_count;
}
static UINT weld_root(UINT *root, UINT a) {
    while (root[a] != a) { root[a] = root[root[a]]; a = root[a]; }
    return a;
}
/* Corners closer than WELD_REACH, made one: the closest pairs first, and two groups join only if no corner of one
 * may not meet a corner of the other (one triangle's, or a layer's: a picture laid over a wall stays over it, though
 * the wall beside both meets the wall). */
static BOOL weld_corners(WeldSet *s) {
    const float reach2 = WELD_REACH * WELD_REACH;
    int *head = (int *)rt_valloc(WELD_CELLS * sizeof(int)), *next = (int *)rt_valloc(s->points * sizeof(int)), *group = (int *)rt_valloc(s->points * sizeof(int));
    UINT *root = (UINT *)rt_valloc(s->points * sizeof(UINT)), *stamp = (UINT *)rt_valloc(s->points * sizeof(UINT));
    int *chain = (int *)rt_valloc(s->points * sizeof(int));
    UINT *size = (UINT *)rt_valloc(s->points * sizeof(UINT)), *pair = 0, pairs = 0;
    float *pair_d2 = 0;
    BOOL ok = head && next && group && root && stamp && chain && size;
    if (ok) {
        for (UINT i = 0; i < WELD_CELLS; ++i) head[i] = -1;
        for (UINT i = 0; i < s->points; ++i) {
            root[i] = i; group[i] = (int)i; chain[i] = -1; size[i] = 1;
            if (s->kind[i] == WELD_OUT) continue;
            UINT c = weld_cell(weld_floor(s->at[i][0] * 0.25f), weld_floor(s->at[i][1] * 0.25f), weld_floor(s->at[i][2] * 0.25f));
            next[i] = head[c]; head[c] = (int)i;
        }
        for (UINT pass = 0; pass < 2 && ok; ++pass) { /* counted, then kept */
            UINT found = 0;
            for (UINT i = 0; i < s->points; ++i) stamp[i] = 0;
            for (UINT n = 0; n < s->points; ++n) {
                if (s->kind[n] != WELD_FREE) continue;
                int cx = weld_floor(s->at[n][0] * 0.25f), cy = weld_floor(s->at[n][1] * 0.25f), cz = weld_floor(s->at[n][2] * 0.25f);
                for (UINT k = 0; k < 27; ++k)
                    for (int m = head[weld_cell(cx + (int)(k % 3) - 1, cy + (int)(k / 3 % 3) - 1, cz + (int)(k / 9) - 1)]; m >= 0; m = next[m]) {
                        if (stamp[m] == n + 1u) continue;
                        stamp[m] = n + 1u;
                        if ((UINT)m == n || (s->kind[m] == WELD_FREE && (UINT)m < n)) continue;
                        float d2 = weld_far2(s->at[n], s->at[m]);
                        if (d2 > reach2) continue; /* (those already one belong together too: what may not meet them stays apart) */
                        if (pass) { pair[found * 2] = n; pair[found * 2 + 1] = (UINT)m; pair_d2[found] = d2; }
                        ++found;
                    }
            }
            if (!pass) {
                pairs = found;
                pair = (UINT *)rt_valloc(pairs * 2u * sizeof(UINT) + 16u); pair_d2 = (float *)rt_valloc(pairs * sizeof(float) + 16u);
                ok = pair && pair_d2;
            }
        }
        if (ok) {
            UINT *order = (UINT *)rt_valloc(pairs * sizeof(UINT) + 16u);
            ok = order != 0;
            if (ok) {
                for (UINT i = 0; i < pairs; ++i) order[i] = i;
                for (UINT gap = pairs / 2u; gap; gap /= 2u) /* (closest first; the same distance in the order found) */
                    for (UINT i = gap; i < pairs; ++i)
                        for (UINT j = i; j >= gap && (pair_d2[order[j - gap]] > pair_d2[order[j]] || (pair_d2[order[j - gap]] == pair_d2[order[j]] && order[j - gap] > order[j])); j -= gap) {
                            UINT t = order[j]; order[j] = order[j - gap]; order[j - gap] = t;
                        }
                for (UINT i = 0; i < pairs; ++i) {
                    UINT x = weld_root(root, pair[order[i] * 2]), y = weld_root(root, pair[order[i] * 2 + 1]);
                    if (x == y) continue;
                    BOOL may = size[x] + size[y] <= WELD_GROUP;
                    for (int a = group[x]; a >= 0 && may; a = chain[a])
                        for (int b = group[y]; b >= 0 && may; b = chain[b]) {
                            if (weld_shares(s, (UINT)a, (UINT)b)) { ++s->shared; may = FALSE; }
                            else if (weld_layered(s, (UINT)a, (UINT)b)) { ++s->layers; may = FALSE; }
                        }
                    if (!may) continue;
                    if (size[x] < size[y]) { UINT t = x; x = y; y = t; }
                    int last = group[x];
                    while (chain[last] >= 0) last = chain[last];
                    chain[last] = group[y]; group[y] = -1;
                    root[y] = x; size[x] += size[y]; s->pairs += pair_d2[order[i]] > 0;
                }
                VirtualFree(order, 0, MEM_RELEASE);
            }
        }
        for (UINT r = 0; r < s->points && ok; ++r) if (root[r] != r || size[r] < 2) group[r] = -1;
        for (UINT r = 0; r < s->points && ok; ++r) {
            if (group[r] < 0) continue;
            UINT member[WELD_GROUP], k = 0, fixed = 0;
            for (int i = group[r]; i >= 0 && k < WELD_GROUP; i = chain[i]) { member[k++] = (UINT)i; fixed += s->kind[i] == WELD_FIXED; }
            if (fixed) { /* each to the road's corner nearest it */
                for (UINT i = 0; i < k; ++i) {
                    UINT a = member[i], best = a;
                    float closest = reach2 + 1;
                    if (s->kind[a] != WELD_FREE) continue;
                    for (UINT j = 0; j < k; ++j) {
                        float d2 = weld_far2(s->at[a], s->at[member[j]]);
                        if (s->kind[member[j]] == WELD_FIXED && d2 < closest) { closest = d2; best = member[j]; }
                    }
                    if (best == a) { ++s->wide; continue; }
                    if (closest > 0 && weld_joins(s, a, member, k, s->at[best])) weld_move(s, a, s->at[best]);
                }
                continue;
            }
            /* Where most of them are; of those, the one nearest the farthest of the rest; else the first. */
            UINT target = member[0], most = 0;
            float worst_best = 0;
            for (UINT i = 0; i < k; ++i) {
                UINT same = 0;
                float worst = 0;
                for (UINT j = 0; j < k; ++j) {
                    float d2 = weld_far2(s->at[member[i]], s->at[member[j]]);
                    same += d2 == 0;
                    if (d2 > worst) worst = d2;
                }
                if (same > most || (same == most && (worst < worst_best || (worst == worst_best && member[i] < target)))) { most = same; worst_best = worst; target = member[i]; }
            }
            float to[3] = {s->at[target][0], s->at[target][1], s->at[target][2]};
            BYTE done[WELD_GROUP];
            for (UINT i = 0; i < k; ++i) done[i] = 0;
            for (UINT step = 0; step < k; ++step) { /* nearest first */
                UINT pick = k;
                float closest = 0;
                for (UINT i = 0; i < k; ++i) {
                    float d2 = weld_far2(s->at[member[i]], to);
                    if (!done[i] && (pick == k || d2 < closest)) { pick = i; closest = d2; }
                }
                done[pick] = 1;
                UINT a = member[pick];
                if (closest == 0 || s->kind[a] != WELD_FREE) continue;
                if (closest > reach2) { ++s->wide; continue; }
                if (weld_joins(s, a, member, k, to)) weld_move(s, a, to);
            }
        }
    }
    void *all[] = {head, next, group, root, stamp, chain, size, pair, pair_d2};
    for (UINT i = 0; i < sizeof(all) / sizeof(all[0]); ++i) if (all[i]) VirtualFree(all[i], 0, MEM_RELEASE);
    return ok;
}
/* A corner along another's edge, onto it. Edges are those only one triangle of their own has (a quad's
 * diagonal is not one). */
typedef struct WeldEdge { UINT a, b, triangle; } WeldEdge;
static BOOL weld_tees(WeldSet *s) {
    const float reach2 = WELD_REACH * WELD_REACH;
    UINT size = 1;
    while (size < s->triangles * 6u + 16u) size <<= 1;
    UINT *key_a = (UINT *)rt_valloc(size * sizeof(UINT)), *key_b = (UINT *)rt_valloc(size * sizeof(UINT)), *uses = (UINT *)rt_valloc(size * sizeof(UINT)), *by = (UINT *)rt_valloc(size * sizeof(UINT));
    WeldEdge *edge = (WeldEdge *)rt_valloc(s->triangles * 3u * sizeof(WeldEdge) + 16u);
    BYTE *on_edge = (BYTE *)rt_valloc(s->points);
    int *head = (int *)rt_valloc(WELD_CELLS * sizeof(int));
    UINT *estamp = (UINT *)rt_valloc(s->triangles * 3u * sizeof(UINT) + 16u);
    int *link = 0;
    UINT *link_edge = 0;
    BOOL ok = key_a && key_b && uses && by && edge && on_edge && head && estamp;
    UINT edges = 0;
    if (ok) {
        for (UINT i = 0; i < size; ++i) key_a[i] = 0xffffffffu;
        for (UINT t = 0; t < s->triangles; ++t)
            for (UINT e = 0; e < 3; ++e) {
                UINT a = s->tri[t][e], b = s->tri[t][(e + 1) % 3], lo = a < b ? a : b, hi = a < b ? b : a;
                UINT h = rt_hash(lo * 2654435761u ^ hi) & (size - 1u);
                while (key_a[h] != 0xffffffffu && (key_a[h] != lo || key_b[h] != hi)) h = (h + 1u) & (size - 1u);
                if (key_a[h] == 0xffffffffu) { key_a[h] = lo; key_b[h] = hi; by[h] = t; }
                ++uses[h];
            }
        UINT links = 0;
        for (UINT h = 0; h < size; ++h) {
            if (key_a[h] == 0xffffffffu || uses[h] != 1) continue;
            UINT a = key_a[h], b = key_b[h];
            if (s->kind[a] == WELD_OUT || s->kind[b] == WELD_OUT) continue;
            float length2 = weld_far2(s->at[a], s->at[b]);
            on_edge[a] = on_edge[b] = 1;
            if (length2 < 4.0f * reach2) continue;
            edge[edges].a = a; edge[edges].b = b; edge[edges].triangle = by[h];
            links += (UINT)(light_sqrt(length2) / (WELD_EDGE_CELL * 0.5f)) + 2u;
            ++edges;
        }
        link = (int *)rt_valloc(links * sizeof(int) + 16u); link_edge = (UINT *)rt_valloc(links * sizeof(UINT) + 16u);
        ok = link && link_edge;
        if (ok) {
            UINT used = 0;
            for (UINT i = 0; i < WELD_CELLS; ++i) head[i] = -1;
            for (UINT e = 0; e < edges; ++e) { /* in each cell it goes through */
                const float *p = s->at[edge[e].a], *q = s->at[edge[e].b];
                UINT steps = (UINT)(light_sqrt(weld_far2(p, q)) / (WELD_EDGE_CELL * 0.5f)) + 1u, last = 0xffffffffu;
                for (UINT k = 0; k <= steps && used < links; ++k) {
                    float f = (float)k / (float)steps;
                    UINT c = weld_cell(weld_floor((p[0] + (q[0] - p[0]) * f) / WELD_EDGE_CELL), weld_floor((p[1] + (q[1] - p[1]) * f) / WELD_EDGE_CELL), weld_floor((p[2] + (q[2] - p[2]) * f) / WELD_EDGE_CELL));
                    if (c == last) continue;
                    last = c; link[used] = head[c]; link_edge[used] = e; head[c] = (int)used++;
                }
            }
            for (UINT v = 0; v < s->points; ++v) {
                if (s->kind[v] != WELD_FREE || s->moved[v] || !on_edge[v]) continue;
                const float *p = s->at[v];
                int cx = weld_floor(p[0] / WELD_EDGE_CELL), cy = weld_floor(p[1] / WELD_EDGE_CELL), cz = weld_floor(p[2] / WELD_EDGE_CELL);
                float best_d2 = reach2 + 1, best_at[3] = {0, 0, 0};
                for (UINT k = 0; k < 27; ++k)
                    for (int l = head[weld_cell(cx + (int)(k % 3) - 1, cy + (int)(k / 3 % 3) - 1, cz + (int)(k / 9) - 1)]; l >= 0; l = link[l]) {
                        UINT e = link_edge[l];
                        if (estamp[e] == v + 1u) continue;
                        estamp[e] = v + 1u;
                        UINT a = edge[e].a, b = edge[e].b;
                        if (a == v || b == v || weld_shares(s, v, a) || weld_shares(s, v, b)) continue;
                        float ab[3], ap[3], on[3];
                        weld_sub(s->at[b], s->at[a], ab); weld_sub(p, s->at[a], ap);
                        float length2 = weld_dot(ab, ab), t = weld_dot(ap, ab) / length2;
                        if (t <= 0 || t >= 1 || weld_far2(p, s->at[a]) <= reach2 || weld_far2(p, s->at[b]) <= reach2) continue;
                        for (UINT q = 0; q < 3; ++q) on[q] = s->at[a][q] + ab[q] * t;
                        float d2 = weld_far2(p, on);
                        if (d2 <= 1e-4f || d2 >= best_d2) continue;
                        BOOL layer = FALSE;
                        for (UINT i = s->first[v]; i < s->first[v + 1] && !layer; ++i) layer = weld_layer_of(s, s->around[i], edge[e].triangle);
                        if (layer) { ++s->layers; continue; }
                        best_d2 = d2;
                        for (UINT q = 0; q < 3; ++q) best_at[q] = on[q];
                    }
                if (best_d2 <= reach2 && weld_may(s, v, best_at)) { weld_move(s, v, best_at); ++s->tees; --s->moved_count; }
            }
        }
    }
    void *all[] = {key_a, key_b, uses, by, edge, on_edge, head, estamp, link, link_edge};
    for (UINT i = 0; i < sizeof(all) / sizeof(all[0]); ++i) if (all[i]) VirtualFree(all[i], 0, MEM_RELEASE);
    return ok;
}
/* The whole of it, on a set whose at, kind, owner and tri are filled. */
static BOOL weld_set(WeldSet *s) {
    s->pairs = s->moved_count = s->tees = s->layers = s->shared = s->wide = s->turned = 0;
    s->first = (UINT *)rt_valloc((s->points + 1u) * sizeof(UINT));
    s->around = (UINT *)rt_valloc(s->triangles * 3u * sizeof(UINT) + 16u);
    s->moved = (BYTE *)rt_valloc(s->points + 16u);
    BOOL ok = s->first && s->around && s->moved;
    if (ok) {
        for (UINT t = 0; t < s->triangles; ++t) for (UINT e = 0; e < 3; ++e) ++s->first[s->tri[t][e] + 1u];
        for (UINT i = 0; i < s->points; ++i) s->first[i + 1u] += s->first[i];
        UINT *fill = (UINT *)rt_valloc((s->points + 1u) * sizeof(UINT));
        ok = fill != 0;
        if (ok) {
            for (UINT t = 0; t < s->triangles; ++t) for (UINT e = 0; e < 3; ++e) { UINT p = s->tri[t][e]; s->around[s->first[p] + fill[p]++] = t; }
            VirtualFree(fill, 0, MEM_RELEASE);
            ok = weld_corners(s) && weld_tees(s);
        }
    }
    if (s->first) VirtualFree(s->first, 0, MEM_RELEASE);
    if (s->around) VirtualFree(s->around, 0, MEM_RELEASE);
    s->first = s->around = 0;
    return ok;
}
/* --- The level's own --- */
typedef struct WeldObject { BYTE *obj; LitVertex *v; UINT count, at, index; LONG origin[3]; BOOL may; } WeldObject;
static float weld_whole(float w) { return (float)(LONG)(w < 0 ? w - 0.5f : w + 0.5f); }
static void weld_get(const LitVertex *v, float *o) { o[0] = v->x; o[1] = v->y; o[2] = v->z; }
static WeldObject weld_object[WELD_OBJECTS];
static BOOL weld_moves(const char *name) {
    return (name[0] == 'f' || name[0] == 'F') && (name[1] == 'a' || name[1] == 'A') && (name[2] == 'n' || name[2] == 'N') ? TRUE :
           rt_ci_has(name, "train") || rt_ci_has(name, "camera") || rt_ci_has(name, "zeppelin") || rt_ci_has(name, "agunit") || rt_ci_has(name, "quetza");
}
static BOOL scene_weld_off(void) {
    static int off = -1;
    if (off < 0) { WCHAR v[4]; off = GetEnvironmentVariableW(L"WO4K_WELD", v, 4) == 1 && v[0] == L'0'; }
    return off;
}
/* WO4K_WELD_DUMP=<folder>: what was moved, for an offline bake (tools/light-bake) to seal its scenery the same way:
 * weld-nraceNN.txt, a line a corner of SCENE.PRM: its object (its place in the file, and its name), where it was and
 * where it is, in the game's units (Y down). A corner the game keeps twice (two pictures) is written once. */
static const char line_end[] = {13, 10, 0};
static void scene_weld_put(HANDLE f, const char *text) { DWORD wrote; UINT n = 0; while (text[n]) ++n; WriteFile(f, text, n, &wrote, 0); }
static void scene_weld_number(HANDLE f, float v, BOOL fraction) {
    char b[24]; UINT n = 0;
    LONG whole = (LONG)(v < 0 ? -v : v), part = (LONG)(((v < 0 ? -v : v) - (float)whole) * 10000.0f + 0.5f);
    if (part >= 10000) { ++whole; part -= 10000; }
    char t[12]; UINT k = 0;
    if (v < 0 && (whole || part)) b[n++] = '-';
    do { t[k++] = (char)('0' + whole % 10); whole /= 10; } while (whole);
    while (k) b[n++] = t[--k];
    if (fraction && part) { b[n++] = '.'; for (LONG d = 1000; d; d /= 10) b[n++] = (char)('0' + part / d % 10); }
    b[n++] = ' '; b[n] = 0;
    scene_weld_put(f, b);
}
static HANDLE scene_weld_dump(void) {
    WCHAR path[MAX_PATH];
    UINT n = GetEnvironmentVariableW(L"WO4K_WELD_DUMP", path, MAX_PATH - 32), slot = scene_current_track_slot();
    if (!n || n >= MAX_PATH - 32) return INVALID_HANDLE_VALUE;
    static const WCHAR name[] = L"weld-nrace";
    static const char head[] = "# object name x y z (as loaded) x y z (sealed), game units, Y down";
    path[n++] = (WCHAR)92;
    for (UINT i = 0; name[i]; ++i) path[n++] = name[i];
    path[n++] = (WCHAR)(L'0' + slot / 10u % 10u); path[n++] = (WCHAR)(L'0' + slot % 10u);
    path[n++] = L'.'; path[n++] = L't'; path[n++] = L'x'; path[n++] = L't'; path[n] = 0;
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (f != INVALID_HANDLE_VALUE) { scene_weld_put(f, head); scene_weld_put(f, line_end); }
    return f;
}
static void scene_weld_dump_point(HANDLE f, const WeldObject *w, UINT i, const float *to) {
    float was[3];
    weld_get(w->v + i, was);
    for (UINT q = 0; q < 3; ++q) was[q] = was[q] * 4096.0f + (float)w->origin[q];
    for (UINT j = 0; j < i; ++j) { /* (the same corner, kept again for another picture) */
        float other[3];
        weld_get(w->v + j, other);
        for (UINT q = 0; q < 3; ++q) other[q] = other[q] * 4096.0f + (float)w->origin[q];
        if (weld_same(other, was)) return;
    }
    char name[20];
    UINT k = 0;
    for (; k < 16 && w->obj[k] > ' '; ++k) name[k] = (char)w->obj[k];
    name[k++] = ' '; name[k] = 0;
    scene_weld_number(f, (float)w->index, FALSE); scene_weld_put(f, name);
    for (UINT q = 0; q < 3; ++q) scene_weld_number(f, was[q], FALSE);
    for (UINT q = 0; q < 3; ++q) scene_weld_number(f, to[q], TRUE);
    scene_weld_put(f, line_end);
}
static void scene_weld_level(void) {
    if (scene_welded || !game) return;
    BYTE **objects = *(BYTE ***)(game + 0x6650fc);
    if (!objects || !objects[0]) return;
    scene_welded = TRUE;
    if (scene_weld_off()) { wo_render_event("weld_off", 1); return; }
    DWORD began = GetTickCount();
    BYTE *track = *(BYTE **)(game + 0x65f794);
    LONG vcnt = track ? *(LONG *)(track + 0) : 0, fcnt = track ? *(LONG *)(track + 4) : 0;
    const LONG *tverts = track ? *(const LONG **)(track + 12) : 0;
    const BYTE *tfaces = track ? *(const BYTE **)(track + 16) : 0;
    if (!tverts || !tfaces || vcnt <= 0 || vcnt > 16384 || fcnt <= 0 || fcnt > 16384) vcnt = fcnt = 0; /* (scenery alone) */
    UINT sets = *(const WORD *)(game + 0xc8620) + 1u;
    if (sets > 32) sets = 32;
    UINT count = 0, points = (UINT)vcnt, triangles = (UINT)fcnt * 2u, node = 0;
    for (BYTE *cur = objects[0]; cur && count < WELD_OBJECTS; cur = *(BYTE **)(cur + 0x3c), ++node) {
        WORD magic = *(const WORD *)(cur + 0x18);
        int n = *(const SHORT *)(cur + 0x10);
        LitVertex *v = *(LitVertex *const *)(cur + 0x2c);
        const ShadowList *lists = *(const ShadowList *const *)(cur + 0x1c);
        const BYTE *skel = *(const BYTE *const *)(cur + 0x30);
        if ((magic != 0x3039 && magic != 0xcfc7) || !v || n <= 0 || !lists || !skel) continue;
        WeldObject *o = weld_object + count++;
        char name[20];
        float m[16];
        copy((BYTE *)name, cur, 16); name[16] = 0;
        const BYTE *super = *(const BYTE *const *)(skel + 0x44);
        o->obj = cur; o->v = v; o->count = (UINT)n; o->at = points; o->index = node;
        o->may = !weld_moves(name) && (!super || rt_is_camera_skeleton(super)) && rt_skeleton_matrix(m, skel, 0) &&
                 m[0] == 1.0f && m[5] == 1.0f && m[10] == 1.0f && m[1] == 0 && m[2] == 0 && m[4] == 0 && m[6] == 0 && m[8] == 0 && m[9] == 0;
        for (UINT q = 0; q < 3; ++q) o->origin[q] = ((const LONG *)(skel + 0x14))[q];
        for (UINT i = 0; i < o->count && o->may; ++i) { /* (whole units, as the game loaded them) */
            float l[3];
            weld_get(v + i, l);
            for (UINT q = 0; q < 3; ++q) if (rt_fabs(l[q] * 4096.0f - weld_whole(l[q] * 4096.0f)) > 1e-3f) o->may = FALSE;
        }
        for (UINT j = 0; j + 1u < count; ++j) if (weld_object[j].v == v) o->may = weld_object[j].may = FALSE; /* (one's points are another's) */
        points += o->count;
        for (UINT s = 0; s < sets; ++s) if (lists[s].triangles && lists[s].count <= 4096u) triangles += lists[s].count;
    }
    if (!points || !triangles) return;
    WeldSet s;
    rt_zero(&s, sizeof(s));
    s.points = points;
    s.at = (float (*)[3])rt_valloc(points * 3u * sizeof(float) + 16u);
    s.kind = (BYTE *)rt_valloc(points + 16u);
    s.owner = (WORD *)rt_valloc(points * sizeof(WORD) + 16u);
    s.tri = (UINT (*)[3])rt_valloc(triangles * 3u * sizeof(UINT) + 16u);
    BOOL ok = s.at && s.kind && s.owner && s.tri;
    if (ok) {
        for (UINT i = 0; i < (UINT)vcnt; ++i) {
            for (UINT q = 0; q < 3; ++q) s.at[i][q] = (float)tverts[i * 4u + q];
            s.kind[i] = WELD_FIXED; s.owner[i] = 0xffff;
        }
        for (UINT f = 0; f < (UINT)fcnt; ++f) {
            const WORD *c = (const WORD *)(tfaces + f * 20u);
            if (c[0] >= (UINT)vcnt || c[1] >= (UINT)vcnt || c[2] >= (UINT)vcnt || c[3] >= (UINT)vcnt) continue;
            UINT *t = s.tri[s.triangles++];
            t[0] = c[0]; t[1] = c[1]; t[2] = c[2];
            t = s.tri[s.triangles++];
            t[0] = c[0]; t[1] = c[2]; t[2] = c[3];
        }
        UINT o = 0;
        for (BYTE *cur = objects[0]; cur && o < count; cur = *(BYTE **)(cur + 0x3c)) {
            WeldObject *w = weld_object + o;
            if (cur != w->obj) continue;
            const ShadowList *lists = *(const ShadowList *const *)(cur + 0x1c);
            for (UINT i = 0; i < w->count; ++i) {
                float l[3];
                weld_get(w->v + i, l);
                for (UINT q = 0; q < 3; ++q) s.at[w->at + i][q] = l[q] * 4096.0f + (float)w->origin[q];
                s.kind[w->at + i] = WELD_OUT; s.owner[w->at + i] = (WORD)o;
            }
            for (UINT k = 0; k < sets && w->may; ++k) {
                if (!lists[k].triangles || lists[k].count > 4096u) continue;
                for (UINT j = 0; j < lists[k].count; ++j) {
                    const ShadowTriangle *g = lists[k].triangles + j;
                    if (g->a >= w->count || g->b >= w->count || g->c >= w->count) continue;
                    UINT *t = s.tri[s.triangles++];
                    t[0] = w->at + g->a; t[1] = w->at + g->b; t[2] = w->at + g->c;
                    s.kind[t[0]] = s.kind[t[1]] = s.kind[t[2]] = WELD_FREE;
                }
            }
            ++o;
        }
        ok = weld_set(&s);
    }
    if (ok) {
        HANDLE dump = scene_weld_dump();
        for (UINT o = 0; o < count && dump != INVALID_HANDLE_VALUE; ++o) /* (before any is moved) */
            for (UINT i = 0; i < weld_object[o].count; ++i)
                if (weld_object[o].may && s.moved[weld_object[o].at + i]) scene_weld_dump_point(dump, weld_object + o, i, s.at[weld_object[o].at + i]);
        for (UINT o = 0; o < count; ++o) {
            WeldObject *w = weld_object + o;
            if (!w->may) continue;
            for (UINT i = 0; i < w->count; ++i) {
                const float *p = s.at[w->at + i];
                if (!s.moved[w->at + i]) continue;
                w->v[i].x = (p[0] - (float)w->origin[0]) * (1.0f / 4096.0f);
                w->v[i].y = (p[1] - (float)w->origin[1]) * (1.0f / 4096.0f);
                w->v[i].z = (p[2] - (float)w->origin[2]) * (1.0f / 4096.0f);
            }
        }
        if (dump != INVALID_HANDLE_VALUE) CloseHandle(dump);
        wo_render_event("weld_pairs", s.pairs); wo_render_event("weld_moved", s.moved_count); wo_render_event("weld_tees", s.tees);
        wo_render_event("weld_layers_kept", s.layers); wo_render_event("weld_shared_kept", s.shared); wo_render_event("weld_wide_kept", s.wide);
        wo_render_event("weld_turned_kept", s.turned); wo_render_event("weld_ms", GetTickCount() - began);
    } else wo_render_event("weld_failed", 1);
    void *all[] = {s.at, s.kind, s.owner, s.tri, s.moved};
    for (UINT i = 0; i < sizeof(all) / sizeof(all[0]); ++i) if (all[i]) VirtualFree(all[i], 0, MEM_RELEASE);
}
