/* A batch of the queue, without the game's own routine (1b5b0). That copies every list of
 * triangles, then every point of them, one buffer after another; its buffers are finished
 * (shadow_patch.c), and placed (tl_patch.c). What is in a buffer depends on nothing but the
 * queue: so here it is only dealt out, and each is filled, finished and placed by whoever has
 * the time. The order is the game's: what is opaque, then what is blended; of each, page by
 * page; of a page's triangles, as their entries come, and after an entry's own its sprites'.
 * So are the states. The buffers are larger, and fewer. */
#define QUEUE_RUNS 24576u
#define QUEUE_ENTRIES 4608u           /* of a batch, with their sprites */
#define QUEUE_POINTS 5000u            /* at most, as they are dealt; clipping may add some */
#define QUEUE_TRIANGLES 7000u
#define QUEUE_OWN 96u                 /* buffers */
#define QUEUE_SPRITES (512u * 1024u)
#define QUEUE_TURNING 30u             /* and one more: in place of a page's number (turning.c) */
typedef struct QueueRun { const BYTE *entry; const LitVertex *from; const WORD *triangles; UINT count, base, points; WORD place; BYTE half, set; const float (*uv)[2]; BYTE among; } QueueRun; /* uv: each point's place on the page, else its own (a board's, board_faces.c). among: the page it is drawn among, and one (0: its own) */
/* A run's place in the order: its half, and the page it is drawn among. A board drawn from a page of its own
 * (board_faces.c) or a picture that turns (turning.c) goes with the page it was on: drawn before what lies
 * over it (its light, its glass, a screen's lines: entries after its own, on that page), not after. */
#define QUEUE_BUCKET(r) ((UINT)(r).half * 32u + ((r).among ? (UINT)(r).among - 1u : (UINT)(r).set))
static QueueRun *queue_run, *queue_sorted; /* a frame's, as they are dealt; a batch's */
static BYTE *queue_sprites;
static IDirect3DExecuteBuffer *queue_own[QUEUE_OWN];
static void *queue_own_device;
static BOOL queue_rooms(void) { /* once */
    static BOOL asked;
    if (!asked) {
        asked = TRUE;
        BYTE *all = (BYTE *)rt_valloc(QUEUE_RUNS * 2u * sizeof(QueueRun) + QUEUE_SPRITES);
        if (all) { queue_run = (QueueRun *)all; queue_sorted = queue_run + QUEUE_RUNS; queue_sprites = (BYTE *)(queue_sorted + QUEUE_RUNS); }
    }
    return queue_run != 0;
}
static void queue_own_forget(void) { /* a level's end */
    if (queue_own_device && queue_own_device == *(void **)(game + 0xc8d10))
        for (UINT i = 0; i < queue_owns_made; ++i) queue_own[i]->lpVtbl->Release(queue_own[i]);
    queue_owns = queue_owns_made = 0;
    queue_own_device = 0;
}
static IDirect3DExecuteBuffer *queue_own_lock(BYTE **data) {
    IDirect3DDevice *device = *(IDirect3DDevice **)(game + 0xc8d10);
    if (!device || queue_owns >= QUEUE_OWN) return 0;
    if (queue_own_device != device) { queue_owns_made = 0; queue_own_device = device; } /* (those went with theirs) */
    if (queue_owns >= queue_owns_made) {
        D3DEXECUTEBUFFERDESC make = {0};
        make.dwSize = sizeof(make);
        make.dwFlags = D3DDEB_BUFSIZE | D3DDEB_CAPS;
        make.dwCaps = D3DDEBCAPS_SYSTEMMEMORY;
        make.dwBufferSize = QUEUE_OWN_POINTS * 32u + QUEUE_OWN_BYTES;
        IDirect3DExecuteBuffer *b = 0;
        if (device->lpVtbl->CreateExecuteBuffer(device, &make, &b, 0) < 0 || !b) return 0;
        queue_own[queue_owns_made++] = b;
    }
    IDirect3DExecuteBuffer *b = queue_own[queue_owns];
    D3DEXECUTEBUFFERDESC l = {0};
    l.dwSize = sizeof(l);
    if (b->lpVtbl->Lock(b, &l) < 0 || !l.lpData) return 0;
    *data = (BYTE *)l.lpData;
    ++queue_owns;
    return b;
}
/* The matrices every batch is drawn by: the same, all through a frame. */
static BOOL queue_matrices(void) {
    if (have_matrices) return TRUE;
    IDirect3DDevice *device = *(IDirect3DDevice **)(game + 0xc8d10);
    static const struct { UINT handle, from; } m[3] = {{0x53f1d4, 0x8b210}, {0x53f1b0, 0x8b190}, {0x53f198, 0x8b250}};
    if (!device) return FALSE;
    for (UINT i = 0; i < 3; ++i) {
        const BYTE *from = game + m[i].from;
        if (!i && !*(DWORD *)(game + 0x8c98c)) from = game + 0x8b1d0;
        if (device->lpVtbl->CreateMatrix(device, (D3DMATRIXHANDLE *)(game + m[i].handle)) < 0 ||
            device->lpVtbl->SetMatrix(device, *(D3DMATRIXHANDLE *)(game + m[i].handle), (D3DMATRIX *)from) < 0) return FALSE;
    }
    have_matrices = TRUE;
    return TRUE;
}
static BYTE *queue_state(BYTE *p, DWORD state, DWORD value) {
    p[0] = 8; p[1] = 8; *(WORD *)(p + 2) = 1;
    *(DWORD *)(p + 4) = state; *(DWORD *)(p + 8) = value;
    return p + 12;
}
/* What every buffer begins with (1c1b0). */
static BYTE *queue_head(BYTE *p, BYTE **op) {
    const DWORD fine = (*(BYTE **)(game + 0x517958))[0x1e] ? 2 : 1;
    const DWORD matrix[6] = {2, *(DWORD *)(game + 0x53f1d4), 3, *(DWORD *)(game + 0x53f1b0), 1, *(DWORD *)(game + 0x53f198)};
    const DWORD first[14] = {4, 1, 29, 0, 20, 2, 19, 2, 17, fine, 18, fine, 21, *(DWORD *)(game + 0x8ace0) ? 2u : 7u}, second[6] = {22, 1, 7, 1, 14, 1};
    p[0] = 6; p[1] = 8; *(WORD *)(p + 2) = 3; copy(p + 4, (const BYTE *)matrix, sizeof(matrix)); p += 4 + sizeof(matrix);
    p[0] = 8; p[1] = 8; *(WORD *)(p + 2) = 7; copy(p + 4, (const BYTE *)first, sizeof(first)); p += 4 + sizeof(first);
    p[0] = 8; p[1] = 8; *(WORD *)(p + 2) = 3; copy(p + 4, (const BYTE *)second, sizeof(second)); p += 4 + sizeof(second);
    *op = p;
    p[0] = 9; p[1] = 16; *(WORD *)(p + 2) = 1;
    *(DWORD *)(p + 4) = 1; for (UINT i = 8; i < 20; ++i) p[i] = 0;
    return p + 20;
}
/* Whether an entry's matrix is a static object's place and the view (tl_view.c, ExactView): its place, in o.
 * Scenery only: the road's matrix is the game's own (1d2a0), turned within a few of the last digits of the view,
 * and is left as the game has it (counted, 3). */
static int queue_exact(const ExactView *e, const float *m, float *o) { /* 1 exactly; 2 turned as the view, not at whole units; 3 turned nearly so (the road); 0 neither */
    static const BYTE at[9] = {0, 1, 2, 4, 5, 6, 8, 9, 10};
    if (!e->ok) return 0;
    for (UINT i = 0; i < 9; ++i) if (((const DWORD *)m)[at[i]] != ((const DWORD *)e->r)[i]) {
        for (UINT k = 0; k < 9; ++k) if (m[at[k]] - e->r[k] > 1e-5f || e->r[k] - m[at[k]] > 1e-5f) return 0;
        return 3;
    }
    float d[3];
    for (UINT k = 0; k < 3; ++k) d[k] = m[12 + k] - e->vt[k];
    for (UINT i = 0; i < 3; ++i) {
        float u = (d[0] * e->r[i * 3 + 0] + d[1] * e->r[i * 3 + 1] + d[2] * e->r[i * 3 + 2]) * 4096.0f;
        float k = (float)(LONG)(u < 0 ? u - 0.5f : u + 0.5f);
        if (u - k > 0.1f || k - u > 0.1f) return 2; /* (rounded, a static one is a hundredth off at most) */
        o[i] = k * (1.0f / 4096.0f);
    }
    return 1;
}
static void queue_exact_point(const ExactView *e, const float *o, const float *from, float *to) { /* the world's, the camera's, turned */
    float px = (from[0] + o[0]) + e->t[0], py = (from[1] + o[1]) + e->t[1], pz = (from[2] + o[2]) + e->t[2];
    to[0] = px * e->r[0] + py * e->r[3] + pz * e->r[6];
    to[1] = px * e->r[1] + py * e->r[4] + pz * e->r[7];
    to[2] = px * e->r[2] + py * e->r[5] + pz * e->r[8];
}
/* A job's buffer, filled: on whatever thread. */
static void queue_fill(TlJob *j, Scratch *s) {
    BYTE *p = queue_head(j->start, &j->op), *list = 0;
    UINT n = 0, listed = 0, half = 2, set = 99;
    const BOOL logo = logo_shown();
    const float gone_by = logo ? logo_gone_by() : 0;
    if (++s->stamp > 0xffffu) { for (UINT i = 0; i < SCRATCH_PLACES; ++i) s->place[i] = 0; s->stamp = 1; }
    const DWORD stamp = s->stamp << 16;
    const ExactView *e = &j->exact;
    LONG counted[4] = {0, 0, 0, 0};
    for (UINT i = 0; i < j->runs; ++i) {
        const QueueRun *r = queue_run + j->run + i;
        if (r->half != half || r->set != set) {
            if (list) { *(WORD *)(list + 2) = (WORD)listed; list = 0; }
            if (r->half != half) p = queue_state(p, 27, r->half);
            half = r->half; set = r->set;
            p = queue_state(p, 1, set >= QUEUE_TURNING ? turn_own(set == QUEUE_TURNING + TURN_ADVERT && logo ? (UINT)TURN_LOGO : set - QUEUE_TURNING, 0)->handle
                                : set >= BOARD_SET && set < BOARD_SET + BOARD_PAGES ? board_page[set - BOARD_SET].handle
                                : set < *(WORD *)(game + 0xc8620) ? ((const DWORD *)(game + 0xc7910))[set] : 0);
        }
        if (!list) { list = p; p[0] = 3; p[1] = 8; p += 4; listed = 0; }
        const float *m = (const float *)r->entry;
        float o[3];
        const int exact = queue_exact(e, m, o);
        ++counted[exact];
        const float (*strip)[2] = logo && set == QUEUE_TURNING + TURN_ADVERT ? logo_lookup(r->from) : 0;
        float shift = gone_by;
        if (!strip && r->uv) { strip = r->uv; shift = 0; } /* a board, from its own texture */
        const BYTE *tint = *(const DWORD *)(r->entry + 0x58) ? r->entry + 0x5c : 0;
        const WORD *t = r->triangles;
        DWORD *place = s->place + r->base;
        WORD *out = (WORD *)p;
        for (UINT k = 0; k < r->count; ++k, t += 4, out += 4) {
            for (UINT q = 0; q < 3; ++q) {
                DWORD as = place[t[q]];
                if ((as & 0xffff0000u) != stamp) {
                    const float *from = (const float *)(r->from + t[q]);
                    float *to = (float *)(j->data + n * 32u), x = from[0], y = from[1], z = from[2];
                    if (exact == 1) queue_exact_point(e, o, from, to);
                    else {
                        to[0] = x * m[0] + y * m[4] + z * m[8] + m[12];
                        to[1] = x * m[1] + y * m[5] + z * m[9] + m[13];
                        to[2] = x * m[2] + y * m[6] + z * m[10] + m[14];
                    }
                    for (UINT e = 3; e < 8; ++e) ((DWORD *)to)[e] = ((const DWORD *)from)[e];
                    if (strip) { to[6] = strip[t[q]][0] + shift; to[7] = strip[t[q]][1]; }
                    else if (set >= QUEUE_TURNING) turn_move(set - QUEUE_TURNING, to + 6, to + 7);
                    if (tint) { BYTE *c = (BYTE *)(to + 4); c[2] = tint[0]; c[1] = tint[1]; c[0] = tint[2]; }
                    place[t[q]] = as = stamp | n++;
                }
                out[q] = (WORD)as;
            }
            out[3] = 0x700;
        }
        p = (BYTE *)out;
        listed += r->count;
    }
    if (list) *(WORD *)(list + 2) = (WORD)listed;
    if (j->closes && half != 1) p = queue_state(p, 27, 1);
    InterlockedExchangeAdd(&exact_runs, counted[1]); InterlockedExchangeAdd(&exact_near_runs, counted[2]); InterlockedExchangeAdd(&exact_other_runs, counted[0]); InterlockedExchangeAdd(&exact_close_runs, counted[3]);
    j->count = n;
    j->length = (UINT)(p - j->start);
}
/* An entry's sprites, as the game makes its points and triangles of them (1c900). The table it
 * puts the triangles in is others' as well (exhausts, particles), who leave theirs in it: the
 * game's routine empties it before its first entry. */
static BOOL queue_entry_sprites(const BYTE *entry, UINT sets, LitVertex **points, UINT *count, WORD **triangles, UINT *counts) {
    typedef void (__cdecl *SpritesFn)(UINT, const BYTE *, const BYTE *);
    UINT quads = *(const UINT *)(entry + 0x40), four = quads * 4u;
    UINT *made = (UINT *)(game + 0x631d4c);
    if (quads > 250u) return FALSE; /* (as many as it has room for) */
    *made = 0;
    for (UINT s = 0; s < sets; ++s) *(UINT *)(game + 0x5e0ed4 + s * 0x3848u) = 0;
    ((SpritesFn)(game + 0x1c900))(quads, *(const BYTE *const *)(entry + 0x44), entry);
    *count = four;
    UINT need = four * 32u;
    for (UINT s = 0; s < sets; ++s) { counts[s] = *(UINT *)(game + 0x5e0ed4 + s * 0x3848u); need += counts[s] * 8u; }
    BOOL fits = queue_sprites_used + need <= QUEUE_SPRITES;
    if (fits) {
        BYTE *to = queue_sprites + queue_sprites_used;
        queue_sprites_used += need;
        copy(to, game + 0x537490, four * 32u);
        *points = (LitVertex *)to; to += four * 32u;
        for (UINT s = 0; s < sets; ++s) { copy(to, game + 0x5e0ed8 + s * 0x3848u, counts[s] * 8u); triangles[s] = (WORD *)to; to += counts[s] * 8u; }
    }
    for (UINT s = 0; s < sets; ++s) *(UINT *)(game + 0x5e0ed4 + s * 0x3848u) = 0;
    *made = 0;
    return fits;
}
/* The entries [first, end) of the ordered queue. FALSE: the game's routine does them. */
static BOOL queue_batch(UINT first, UINT end, BOOL grouped) {
    static UINT used[QUEUE_ENTRIES], used_by[QUEUE_ENTRIES], serial;
    static struct { UINT run, runs; BYTE *data; IDirect3DExecuteBuffer *buffer; } deal[QUEUE_OWN];
    UINT sets = *(WORD *)(game + 0xc8620) + 1u, n = 0, base = 0, places = 0, deals = 0, index = *(UINT *)(game + 0x8f8dc);
    BYTE fading = game[0x519290];
    if (!tl_view.ready || !tl_scratch_made || !queue_rooms() || sets > 32u || (fading && !*(DWORD *)(game + 0x8ace0)) || *(int *)(game + 0x8bba8) > 0xb4) return FALSE;
    const UINT runs_kept = queue_runs, sprites_kept = queue_sprites_used, owns_kept = queue_owns;
    const UINT turns = sets > QUEUE_TURNING ? 0 : (turn_owns(TURN_CYCLE) ? 1u : 0u) | (turn_owns(TURN_ADVERT) && (board_advert.shown || logo_shown()) ? 2u : 0u);
    const BOOL boards = board_on();
    /* What there is of every page. */
    UINT at[64];
    for (UINT i = 0; i < 64; ++i) at[i] = 0;
    for (UINT i = first; i < end; ++i) {
        const BYTE *entry = distance_ordered + i * 96;
        UINT count = *(const UINT *)(entry + 0x4c), quads = *(const UINT *)(entry + 0x40), half = *(const DWORD *)(entry + 0x54) ? 1u : 0u;
        const ShadowList *lists = *(const ShadowList *const *)(entry + 0x50);
        if (!((lists && count) || quads)) continue;
        LitVertex *points = 0;
        WORD *sprite[32];
        UINT sprites = 0, of[32];
        if (quads && !queue_entry_sprites(entry, sets, &points, &sprites, sprite, of)) goto not;
        if (places + 2u > QUEUE_ENTRIES || base + count + sprites > SCRATCH_PLACES) goto not;
        const UINT own = places++, theirs = places++;
        UINT turning = 0;
        for (UINT s = 0; s < sets; ++s) {
            if (lists && lists[s].count) {
                if (n >= QUEUE_RUNS) goto not;
                const WORD *own_triangles = (const WORD *)lists[s].triangles;
                const LitVertex *from = *(const LitVertex *const *)(entry + 0x48);
                const TurnList *turn = turns && (s == turn_place[0].slot || s == turn_place[1].slot) ? turn_lookup(lists, from, s) : 0;
                const BoardList *board = !turn && boards ? board_lookup(lists, from, s) : 0;
                UINT all = lists[s].count;
                if (board && board->all == all) {
                    /* Its boards from their own textures; their points only they have (board_take), so put as theirs. */
                    UINT at_triangle = board->of + board->outside;
                    own_triangles = board_triangle[board->of]; all = board->outside;
                    for (UINT k = 0; k < BOARD_PAGES; at_triangle += board->inside[k++]) if (board->inside[k]) {
                        if (n >= QUEUE_RUNS) goto not;
                        queue_sorted[n++] = (QueueRun){entry, from, board_triangle[at_triangle], board->inside[k], base, count, (WORD)own, (BYTE)half, (BYTE)(BOARD_SET + k), board_uv + board->uv, (BYTE)(s + 1u)};
                        ++at[half * 32u + s];
                    }
                }
                if (turn) {
                    UINT at_triangle = turn->of + turn->outside;
                    own_triangles = turn_triangle[turn->of]; all = turn->outside;
                    for (UINT k = 0; k < TURN_KINDS; at_triangle += turn->inside[k++]) if (turn->inside[k]) {
                        const BOOL away = turns >> k & 1u; /* its points are not those the others of the entry have */
                        if (n >= QUEUE_RUNS || (away && base + (k + 2u) * count + sprites > SCRATCH_PLACES)) goto not;
                        const UINT as = away ? QUEUE_TURNING + k : s;
                        if (away) turning = (k + 1u) * count;
                        queue_sorted[n++] = (QueueRun){entry, from, turn_triangle[at_triangle], turn->inside[k], away ? base + count + sprites + k * count : base, count, (WORD)own, (BYTE)half, (BYTE)as, 0, (BYTE)(s + 1u)};
                        ++at[half * 32u + s];
                    }
                }
                if (all) {
                    if (n >= QUEUE_RUNS) goto not;
                    queue_sorted[n++] = (QueueRun){entry, from, own_triangles, all, base, count, (WORD)own, (BYTE)half, (BYTE)s, 0, 0};
                    ++at[half * 32u + s];
                }
            }
            if (quads && of[s]) {
                if (n >= QUEUE_RUNS) goto not;
                queue_sorted[n++] = (QueueRun){entry, points, sprite[s], of[s], base + count, sprites, (WORD)theirs, (BYTE)half, (BYTE)s, 0, 0};
                ++at[half * 32u + s];
            }
        }
        base += count + sprites + turning;
    }
    if (!n || queue_runs + n * 2u + QUEUE_OWN > QUEUE_RUNS) goto not; /* (what is cut in two is two) */
    for (UINT i = 0, from = 0; i < 64; ++i) { UINT of = at[i]; at[i] = from; from += of; }
    static WORD order[QUEUE_RUNS];
    for (UINT i = 0; i < n; ++i) order[at[QUEUE_BUCKET(queue_sorted[i])]++] = (WORD)i;
    /* Dealt out. How many points a run has is not known before they are made: at most three to
     * a triangle, and no more than its entry has. */
    for (UINT i = 0; i < n;) {
        if (deals >= QUEUE_OWN) goto not;
        UINT points = 0, triangles = 0;
        ++serial;
        deal[deals].run = queue_runs;
        UINT point_cap = (!scene_light_capture && refresh_race) ? 3900u : QUEUE_POINTS; /* keep post-clip batches under D3DIM's 4096-vertex TLVbuf limit */
        while (i < n) {
            QueueRun *r = queue_sorted + order[i];
            UINT already = used_by[r->place] == serial ? used[r->place] : 0, most = r->points - already, add = r->count * 3u < most ? r->count * 3u : most;
            if (points + add <= point_cap && triangles + r->count <= QUEUE_TRIANGLES) {
                if (queue_runs >= QUEUE_RUNS) goto not;
                queue_run[queue_runs++] = *r;
                used_by[r->place] = serial; used[r->place] = already + add;
                points += add; triangles += r->count;
                ++i;
                continue;
            }
            UINT part = (point_cap - points) / 3u;
            if (part > QUEUE_TRIANGLES - triangles) part = QUEUE_TRIANGLES - triangles;
            if (part > r->count) part = r->count;
            if (part >= 100u || (!points && part)) { /* a long one fills it up */
                if (queue_runs >= QUEUE_RUNS) goto not;
                queue_run[queue_runs] = *r;
                queue_run[queue_runs++].count = part;
                r->triangles += part * 4u; r->count -= part;
            }
            break;
        }
        deal[deals].runs = queue_runs - deal[deals].run;
        if (!deal[deals].runs) goto not;
        ++deals;
    }
    if (tl_jobs + deals > TL_JOBS || index + deals > DISTANCE_EXECUTE_CAPACITY) goto not;
    for (UINT i = 0; i < deals; ++i) if (!distance_execute[index + i]) goto not;
    if (!queue_matrices()) goto not;
    for (UINT i = 0; i < deals; ++i) {
        deal[i].buffer = queue_own_lock(&deal[i].data);
        if (!deal[i].buffer) {
            while (i--) deal[i].buffer->lpVtbl->Unlock(deal[i].buffer);
            goto not;
        }
    }
    *(DWORD *)(game + 0x8b2d0) = 0; *(DWORD *)(game + 0x631d48) = 1; /* (no flash to leave a frame out for) */
    FinishHow how = {shadows_active ? ((DWORD *)(game + 0xc7910))[15] : 0, shadows_active ? ((DWORD *)(game + 0xc7910))[16] : 0, scene_lighting_wanted(), fading != 0, grouped};
    for (UINT i = 0; i < deals; ++i) {
        TlJob *j = tl_next(index + i);
        j->own = TRUE;
        j->buffer = deal[i].buffer;
        j->data = deal[i].data; j->start = deal[i].data + QUEUE_OWN_POINTS * 32u;
        j->size = QUEUE_OWN_POINTS * 32u + QUEUE_OWN_BYTES;
        j->run = deal[i].run; j->runs = deal[i].runs; j->closes = i + 1u == deals;
        copy((BYTE *)&j->how, (const BYTE *)&how, sizeof(how));
        distance_states[index + i] = 0;
        queue_drawn[index + i] = deal[i].buffer;
    }
    *(DWORD *)(game + 0x8f8dc) = index + deals;
    ++queue_batches_own;
    return TRUE;
not:
    queue_runs = runs_kept; queue_sprites_used = sprites_kept; queue_owns = owns_kept;
    ++queue_batches_native;
    return FALSE;
}
