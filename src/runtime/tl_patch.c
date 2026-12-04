/* (tl_view.c says what this is.) */
#define QUEUE_OWN_POINTS TL_POINTS
#define QUEUE_OWN_BYTES 98304u        /* of instructions */
static UINT queue_owns, queue_owns_made, queue_runs, queue_sprites_used; /* queue_jobs.c */
static DWORD queue_batches_own, queue_batches_native;                    /* counted */
static void queue_fill(TlJob *j, Scratch *s);
static void queue_own_forget(void);
static void queue_forget_drawn(void) { for (UINT i = 0; i < 256; ++i) queue_drawn[i] = 0; }
static BOOL tl_screen(TlView *v, const D3DVIEWPORT *p) {
    if (p->dwWidth < 16 || p->dwHeight < 16 || p->dvScaleX <= 0 || p->dvScaleY <= 0 || p->dvMinZ != 0 || p->dvMaxZ != 1.0f) return FALSE;
    v->cx = (float)p->dwX + 0.5f * (float)p->dwWidth; v->cy = (float)p->dwY + 0.5f * (float)p->dwHeight;
    v->sx = p->dvScaleX; v->sy = p->dvScaleY;
    v->wide = 0.5f * (float)p->dwWidth / p->dvScaleX; v->high = 0.5f * (float)p->dwHeight / p->dvScaleY;
    return TRUE;
}
/* Codes: 1 2 4 8 off the screen, 16 before the near plane, 32 past the far one, 64 outside the guard. */
typedef struct TlClip { float x, y, z, w; } TlClip;
#define TL_CUT (16u | 32u | 64u)
static __inline__ UINT tl_code(const TlView *v, const TlClip *c) {
    float w = v->wide * c->w, h = v->high * c->w, gw = w * v->guard, gh = h * v->guard;
    UINT code = 0;
    if (c->x < -w) code |= 1;
    if (c->x > w) code |= 2;
    if (c->y < -h) code |= 4;
    if (c->y > h) code |= 8;
    if (c->z < 0) code |= 16;
    if (c->z > c->w) code |= 32;
    if (c->x < -gw || c->x > gw || c->y < -gh || c->y > gh) code |= 64;
    return code;
}
/* One at a time they are worked on (the game's thread). */
typedef struct TlWork {
    TlClip clip[TL_POINTS];
    BYTE code[TL_POINTS];
    WORD use[TL_POINTS];
    TlPoint out[TL_POINTS];
    BYTE in[TL_BYTES];
    UINT kept, gone, cut, made; /* counted */
} TlWork;
#define TL_AT_ONCE 8u
static TlWork tl_work[TL_AT_ONCE];
static volatile LONG tl_taken[TL_AT_ONCE];
static Scratch *tl_scratch[TL_AT_ONCE];
static BOOL tl_scratch_made;
static TlWork *tl_take(UINT *which) { /* one nobody else is at */
    for (UINT i = 0;; i = (i + 1u) % TL_AT_ONCE) if (!InterlockedExchange(tl_taken + i, 1)) { *which = i; return tl_work + i; }
}
static __inline__ void tl_place(const TlView *v, const TlClip *c, const LitVertex *of, TlPoint *o) {
    float r = 1.0f / c->w;
    o->x = v->cx + c->x * r * v->sx; o->y = v->cy - c->y * r * v->sy; o->z = c->z * r; o->rhw = r;
    o->color = of->color; o->specular = of->specular; o->u = of->u; o->v = of->v;
}
typedef struct TlCorner { TlClip c; float u, v, rgba[4], spec[4]; } TlCorner;
static void tl_corner(const TlClip *c, const LitVertex *of, TlCorner *o) {
    o->c = *c; o->u = of->u; o->v = of->v;
    for (UINT q = 0; q < 4; ++q) { o->rgba[q] = (float)(of->color >> (q * 8) & 255); o->spec[q] = (float)(of->specular >> (q * 8) & 255); }
}
static float tl_off(const TlView *v, const TlClip *c, UINT plane) { /* how far inside */
    switch (plane) {
    case 0: return c->z;
    case 1: return c->w - c->z;
    case 2: return c->x + v->wide * v->guard * c->w;
    case 3: return v->wide * v->guard * c->w - c->x;
    case 4: return c->y + v->high * v->guard * c->w;
    default: return v->high * v->guard * c->w - c->y;
    }
}
/* Whether a comes after b, by where they are: an edge is always cut from the same end, so the two triangles that
 * have it get one point where it is cut (from either end, the last digits differ: a hair between them). */
static BOOL tl_after(const TlClip *a, const TlClip *b) {
    if (a->x != b->x) return a->x > b->x;
    if (a->y != b->y) return a->y > b->y;
    if (a->z != b->z) return a->z > b->z;
    return a->w > b->w;
}
static UINT tl_cut(const TlView *v, TlCorner *p, UINT n) { /* up to nine of them */
    TlCorner q[10];
    for (UINT plane = 0; plane < 6 && n >= 3; ++plane) {
        UINT to = 0;
        for (UINT i = 0; i < n; ++i) {
            const TlCorner *a = p + i, *b = p + (i + 1 < n ? i + 1 : 0);
            float da = tl_off(v, &a->c, plane), db = tl_off(v, &b->c, plane);
            if (da >= 0 && to < 10) copy((BYTE *)(q + to++), (const BYTE *)a, sizeof(*a));
            if ((da >= 0) != (db >= 0) && to < 10) {
                if (tl_after(&a->c, &b->c)) { const TlCorner *s = a; a = b; b = s; float d = da; da = db; db = d; }
                float t = da / (da - db);
                TlCorner *o = q + to++;
                const float *fa = (const float *)a, *fb = (const float *)b;
                for (UINT k = 0; k < sizeof(*o) / sizeof(float); ++k) ((float *)o)[k] = fa[k] + (fb[k] - fa[k]) * t;
                if (plane == 0) o->c.z = 0;
            }
        }
        n = to > 9 ? 9 : to;
        copy((BYTE *)p, (const BYTE *)q, n * sizeof(TlCorner));
    }
    return n >= 3 ? n : 0;
}
static DWORD tl_byte(const float *c) {
    DWORD d = 0;
    for (UINT q = 0; q < 4; ++q) d |= (DWORD)(light_clamp(c[q], 0, 255.0f) + 0.5f) << (q * 8);
    return d;
}
/* The points of `from` (in the camera's space) and their instructions, as they will be drawn:
 * into k->out and ->in. `at`: where in those the points' own instruction is. FALSE: cannot. */
static BOOL tl_make(TlWork *k, const TlView *v, const LitVertex *from, UINT count, const BYTE *in, UINT length, UINT most_points, UINT most_bytes, UINT *points, UINT *bytes, UINT *at) {
    if (count > TL_POINTS || most_bytes > TL_BYTES) return FALSE;
    if (most_points > TL_POINTS) most_points = TL_POINTS;
    const __m128 m0 = _mm_loadu_ps(v->m), m1 = _mm_loadu_ps(v->m + 4), m2 = _mm_loadu_ps(v->m + 8), m3 = _mm_loadu_ps(v->m + 12);
    for (UINT i = 0; i < count; ++i) {
        __m128 c = _mm_add_ps(_mm_add_ps(_mm_mul_ps(_mm_load1_ps(&from[i].x), m0), _mm_mul_ps(_mm_load1_ps(&from[i].y), m1)), _mm_add_ps(_mm_mul_ps(_mm_load1_ps(&from[i].z), m2), m3));
        _mm_storeu_ps(&k->clip[i].x, c);
        k->code[i] = (BYTE)tl_code(v, k->clip + i);
        k->use[i] = 0xffff;
    }
    UINT n = 0, w = 0;
    BOOL found = FALSE;
    *at = 0;
    for (UINT i = 0; i < length;) {
        if (length - i < 4) return FALSE;
        UINT op = in[i], size = in[i + 1], c = *(const WORD *)(in + i + 2), whole = 4 + size * c;
        if (whole > length - i) return FALSE;
        if (op != 3) {
            if (w + whole > most_bytes) return FALSE;
            if (op == 9) { if (found || c != 1 || size != 16) return FALSE; found = TRUE; *at = w; }
            copy(k->in + w, in + i, whole);
            w += whole; i += whole;
            continue;
        }
        if (size != 8 || w + 4 > most_bytes) return FALSE;
        UINT head = w, made = 0;
        w += 4;
        for (UINT t = 0; t < c; ++t) {
            const WORD *q = (const WORD *)(in + i + 4 + t * 8);
            if (q[0] >= count || q[1] >= count || q[2] >= count) return FALSE;
            UINT a = k->code[q[0]], b = k->code[q[1]], d = k->code[q[2]];
            if (a & b & d & 63u) { ++k->gone; continue; }
            if (!((a | b | d) & TL_CUT)) {
                if (w + 8 > most_bytes || n + 3 > most_points) return FALSE;
                WORD *o = (WORD *)(k->in + w);
                for (UINT e = 0; e < 3; ++e) {
                    if (k->use[q[e]] == 0xffff) { k->use[q[e]] = (WORD)n; tl_place(v, k->clip + q[e], from + q[e], k->out + n++); }
                    o[e] = k->use[q[e]];
                }
                o[3] = q[3];
                w += 8; ++made;
                continue;
            }
            TlCorner p[10];
            for (UINT e = 0; e < 3; ++e) tl_corner(k->clip + q[e], from + q[e], p + e);
            UINT corners = tl_cut(v, p, 3);
            ++k->cut;
            if (!corners) continue;
            if (w + 8 * (corners - 2) > most_bytes || n + corners > most_points) return FALSE;
            for (UINT e = 0; e < corners; ++e) {
                LitVertex as;
                as.color = tl_byte(p[e].rgba); as.specular = tl_byte(p[e].spec); as.u = p[e].u; as.v = p[e].v;
                tl_place(v, &p[e].c, &as, k->out + n + e);
            }
            for (UINT e = 2; e < corners; ++e) {
                WORD *o = (WORD *)(k->in + w);
                o[0] = (WORD)n; o[1] = (WORD)(n + e - 1u); o[2] = (WORD)(n + e); o[3] = q[3];
                w += 8; ++made;
            }
            n += corners;
        }
        if (made) { k->in[head] = 3; k->in[head + 1] = 8; *(WORD *)(k->in + head + 2) = (WORD)made; k->kept += made; }
        else w = head;
        i += whole;
    }
    if (!found) return FALSE;
    k->made += n;
    *points = n; *bytes = w;
    return TRUE;
}
static void tl_processed(BYTE *op, UINT count) { /* copied, not transformed */
    op[0] = 9; op[1] = 16; *(WORD *)(op + 2) = 1;
    *(DWORD *)(op + 4) = D3DPROCESSVERTICES_COPY;
    *(WORD *)(op + 8) = 0; *(WORD *)(op + 10) = 0;
    *(DWORD *)(op + 12) = count;
    *(DWORD *)(op + 16) = 0;
}
static void tl_rooms(void) { /* once */
    if (tl_store) return;
    tl_store = (BYTE *)rt_valloc(TL_STORE);
    tl_scratch_made = tl_store && scratch_ready();
    for (UINT i = 0; i < TL_AT_ONCE && tl_scratch_made; ++i) if (!(tl_scratch[i] = scratch_make())) tl_scratch_made = FALSE;
    wo_render_event("tl_threads", tl_scratch_made ? 1u + scratch_slot : 0);
}
/* Once a frame, before its batches. */
static void tl_prepare(void) {
    static const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    IDirect3DViewport *viewport = *(IDirect3DViewport **)(game + 0xc8c88);
    D3DVIEWPORT p = {0};
    tl_view.ready = tl_mirror[0].ready = tl_mirror[1].ready = FALSE;
    tl_buffers = tl_drawns = tl_jobs = 0;
    tl_store_used = 0;
    queue_owns = queue_runs = queue_sprites_used = 0;
    queue_forget_drawn();
    p.dwSize = sizeof(p);
    if (!tl_on || !refresh_race || !*(DWORD *)(game + 0x8c98c) || !viewport || viewport->lpVtbl->GetViewport(viewport, &p) < 0) return;
    for (UINT i = 0; i < 16; ++i) if (((const float *)(game + 0x8b250))[i] != identity[i]) return; /* the world is where it is */
    if (!tl_screen(&tl_view, &p)) return;
    tl_view.guard = TL_GUARD;
    tl_matrix(&tl_view, (const float *)(game + 0x8b210), (const float *)(game + 0x8b190));
    tl_view.ready = TRUE;
    tl_rooms();
    water_begin(&p);
    if (!(tl_frames++ % 1000u)) {
        for (UINT i = 0; i < TL_AT_ONCE; ++i) { tl_triangles += tl_work[i].kept; tl_out_triangles += tl_work[i].gone; tl_cut_triangles += tl_work[i].cut; tl_points += tl_work[i].made; tl_work[i].kept = tl_work[i].gone = tl_work[i].cut = tl_work[i].made = 0; }
        wo_render_event("tl_triangles", tl_triangles); wo_render_event("tl_out_triangles", tl_out_triangles);
        wo_render_event("tl_cut_triangles", tl_cut_triangles); wo_render_event("tl_points", tl_points); wo_render_event("tl_failed", tl_failed);
        wo_render_event("queue_batches_own", queue_batches_own); wo_render_event("queue_batches_native", queue_batches_native);
        wo_render_event("exact_runs", (DWORD)exact_runs); wo_render_event("exact_near_runs", (DWORD)exact_near_runs); wo_render_event("exact_other_runs", (DWORD)exact_other_runs);
        wo_render_event("exact_close_runs", (DWORD)exact_close_runs);
        exact_runs = exact_near_runs = exact_other_runs = exact_close_runs = 0;
        queue_batches_own = queue_batches_native = 0;
        tl_triangles = tl_out_triangles = tl_cut_triangles = tl_points = tl_failed = 0;
    }
}
/* Points and instructions for the water, in a buffer of their own. */
static IDirect3DExecuteBuffer *tl_write(const BYTE *from, UINT points, UINT bytes, UINT at) {
    IDirect3DDevice *device = *(IDirect3DDevice **)(game + 0xc8d10);
    UINT size = QUEUE_OWN_POINTS * 32u + QUEUE_OWN_BYTES;
    if (!device || tl_buffers >= TL_MIRRORS || points * 32u + bytes + 4u > size) return 0;
    if (tl_buffer_device != device) { tl_buffers_made = 0; tl_buffer_device = device; } /* (those went with theirs) */
    if (tl_buffers >= tl_buffers_made) {
        D3DEXECUTEBUFFERDESC make = {0};
        make.dwSize = sizeof(make);
        make.dwFlags = D3DDEB_BUFSIZE | D3DDEB_CAPS;
        make.dwCaps = D3DDEBCAPS_SYSTEMMEMORY;
        make.dwBufferSize = size;
        IDirect3DExecuteBuffer *b = 0;
        if (device->lpVtbl->CreateExecuteBuffer(device, &make, &b, 0) < 0 || !b) return 0;
        tl_buffer[tl_buffers_made++] = b;
    }
    IDirect3DExecuteBuffer *b = tl_buffer[tl_buffers];
    D3DEXECUTEBUFFERDESC l = {0};
    l.dwSize = sizeof(l);
    if (b->lpVtbl->Lock(b, &l) < 0 || !l.lpData) return 0;
    BYTE *in = (BYTE *)l.lpData + points * 32u;
    copy((BYTE *)l.lpData, from, points * 32u);
    copy(in, from + points * 32u, bytes);
    tl_processed(in + at, points);
    in[bytes] = 11; in[bytes + 1] = 0; *(WORD *)(in + bytes + 2) = 0;
    b->lpVtbl->Unlock(b);
    D3DEXECUTEDATA data = {0};
    data.dwSize = sizeof(data);
    data.dwVertexCount = points;
    data.dwInstructionOffset = points * 32u;
    data.dwInstructionLength = bytes + 4u;
    if (b->lpVtbl->SetExecuteData(b, &data) < 0) return 0;
    ++tl_buffers;
    return b;
}
static void tl_forget(void) { /* a level's end */
    queue_own_forget();
    if (tl_buffer_device && tl_buffer_device == *(void **)(game + 0xc8d10))
        for (UINT i = 0; i < tl_buffers_made; ++i) tl_buffer[i]->lpVtbl->Release(tl_buffer[i]);
    tl_buffers = tl_buffers_made = tl_drawns = 0;
    tl_buffer_device = 0;
}
static void tl_for_water(IDirect3DExecuteBuffer *b, DWORD flags, BYTE own, const TlJob *j) {
    if (tl_drawns >= sizeof(tl_drawn) / sizeof(tl_drawn[0])) return;
    TlDrawn *d = tl_drawn + tl_drawns++;
    d->buffer = b; d->flags = flags; d->stage = j->stage; d->own = own; d->view = j->view; d->projection = j->projection;
}
static TlJob *tl_next(UINT index) {
    if (tl_jobs >= TL_JOBS) return 0;
    TlJob *j = tl_job + tl_jobs++;
    rt_zero(j, sizeof(*j));
    j->index = index; j->stage = tl_stage;
    j->view = *(DWORD *)(game + 0x53f1d4); j->projection = *(DWORD *)(game + 0x53f1b0);
    copy((BYTE *)&j->exact, (const BYTE *)&exact_view, sizeof(exact_view));
    j->mirrored = tl_mirror[0].ready && water_mirrored(tl_stage);
    return j;
}
/* In place of the game's closing of a buffer (1c7c9): it stays open, and its points as they
 * are. FALSE: the game closes it. */
static BOOL tl_defer(const Finishing *f, const FinishHow *how) {
    BYTE *op = *(BYTE **)(game + 0x63f820);
    UINT index = *(UINT *)(game + 0x8f8dc), room = (UINT)(f->start - f->buffer) / 32u;
    if (!tl_view.ready || !tl_scratch_made || !f->count || f->count > room || room > TL_POINTS || f->size > TL_BYTES || op < f->start || op + 20 > f->end || f->end + 4 > f->buffer + f->size ||
        !*(DWORD *)(game + 0x631d48) || index >= DISTANCE_EXECUTE_CAPACITY || !distance_execute[index]) return FALSE;
    TlJob *j = tl_next(index);
    if (!j) return FALSE;
    j->buffer = (IDirect3DExecuteBuffer *)(UINT_PTR)distance_execute[index];
    j->data = f->buffer; j->start = f->start; j->op = op; j->size = f->size; j->count = f->count; j->length = (UINT)(f->end - f->start);
    copy((BYTE *)&j->how, (const BYTE *)how, sizeof(*how));
    *(DWORD *)(game + 0x8f8dc) = index + 1u;
    distance_states[index] = 0; /* until it is closed */
    return TRUE;
}
/* One that the game closed, for the water by its matrices. */
static void tl_finished(UINT index) {
    if (index >= DISTANCE_EXECUTE_CAPACITY || *(UINT *)(game + 0x8f8dc) <= index || !tl_view.ready || !tl_mirror[0].ready || !water_mirrored(tl_stage)) return;
    TlJob *j = tl_next(index);
    if (j) j->native = TRUE;
}
static void tl_finish_by(TlJob *j, Scratch *s) {
    if (j->own) queue_fill(j, s);
    Finishing f = {j->data, j->start, j->start + j->length, j->size, j->count};
    scratch_use(s);
    finish_chain(&f, &j->how);
    scratch_use(0);
    j->count = f.count; j->length = (UINT)(f.end - f.start);
}
static void tl_item(UINT i, void *arg) {
    TlJob *j = tl_job + i;
    UINT which, n, bytes, at;
    (void)arg;
    if (j->native) return;
    TlWork *k = tl_take(&which);
    tl_finish_by(j, tl_scratch[which]);
    if (j->mirrored) {
        LONG from = 0;
        UINT cap = QUEUE_OWN_POINTS > 4096u ? 4096u : QUEUE_OWN_POINTS;
        BOOL ok = tl_store && tl_make(k, tl_mirror + (j->stage == QUEUE_STAGE_SKY), (const LitVertex *)j->data, j->count, j->start, j->length, cap, QUEUE_OWN_BYTES - 4u, &n, &bytes, &at);
        if (ok && n) { from = InterlockedExchangeAdd(&tl_store_used, (LONG)(n * 32u + bytes)); ok = (DWORD)from + n * 32u + bytes <= TL_STORE; }
        j->mirror = ok ? tl_store + from : 0;
        if (ok) {
            j->mirror_points = n; j->mirror_bytes = bytes; j->mirror_at = at;
            if (n) { copy(j->mirror, (const BYTE *)k->out, n * 32u); copy(j->mirror + n * 32u, k->in, bytes); }
        }
    }
    /* What the water could not have of its own it has of the game's: so that stays as it is. */
    UINT main_cap = (UINT)(j->start - j->data) / 32u;
    if (main_cap > 4096u) main_cap = 4096u;
    if ((!j->mirrored || j->mirror) && tl_make(k, &tl_view, (const LitVertex *)j->data, j->count, j->start, j->length, main_cap, (UINT)(j->data + j->size - j->start) - 4u, &n, &bytes, &at)) {
        copy(j->data, (const BYTE *)k->out, n * 32u);
        copy(j->start, k->in, bytes);
        tl_processed(j->start + at, n);
        j->points = n; j->bytes = bytes; j->placed = TRUE;
    } else { /* Direct3D's, to be transformed */
        tl_processed(j->op, j->count);
        *(DWORD *)(j->op + 4) = D3DPROCESSVERTICES_TRANSFORM;
        j->points = j->count; j->bytes = j->length;
        InterlockedIncrement((volatile LONG *)&tl_failed);
    }
    j->start[j->bytes] = 11; j->start[j->bytes + 1] = 0; *(WORD *)(j->start + j->bytes + 2) = 0;
    InterlockedExchange(tl_taken + which, 0);
}
/* All that are open, at once; and closed, in their order. */
static void tl_flush(void) {
    tl_view.ready = FALSE; /* (what comes after is not the world's) */
    if (!tl_jobs) return;
    work_run_as(TRUE, TL_AT_ONCE, tl_item, 0, tl_jobs, 1);
    profile_into(4); /* and closed */
    for (UINT i = 0; i < tl_jobs; ++i) {
        TlJob *j = tl_job + i;
        if (j->native) { tl_for_water((IDirect3DExecuteBuffer *)(UINT_PTR)distance_execute[j->index], distance_states[j->index], FALSE, j); continue; }
        j->buffer->lpVtbl->Unlock(j->buffer);
        if (j->points) {
            D3DEXECUTEDATA data = {0};
            data.dwSize = sizeof(data);
            data.dwVertexCount = j->points;
            data.dwInstructionOffset = (DWORD)(j->start - j->data);
            data.dwInstructionLength = j->bytes + 4u;
            j->buffer->lpVtbl->SetExecuteData(j->buffer, &data);
            distance_states[j->index] = j->placed ? D3DEXECUTE_UNCLIPPED : D3DEXECUTE_CLIPPED;
        } /* else: nothing of it is seen; it is left out (frame_execute) */
        if (!j->mirrored) continue;
        if (!j->placed) { tl_for_water(j->buffer, D3DEXECUTE_CLIPPED, FALSE, j); continue; }
        if (j->mirror_points) tl_for_water(tl_write(j->mirror, j->mirror_points, j->mirror_bytes, j->mirror_at), D3DEXECUTE_UNCLIPPED, TRUE, j);
    }
    tl_jobs = 0;
    tl_store_used = 0;
    queue_runs = queue_sprites_used = 0;
}
