/* Standing water: where it rains, pools on the level road. They are not the road's shine
 * (track_reflect.c), which is in all that is wet: they have a shape, a shore, a dark bed, and
 * a surface that mirrors little looked down into and nearly everything looked along.
 *
 * So they are faces of their own, cut once out of the road's along the line where a noise
 * over the world passes a mark, and drawn after it. What they mirror is the scene: before a
 * frame is drawn, what stands over the water in it (ships, scenery, sky, rails; not the road)
 * is drawn again upside down, and copied. The game hands Direct3D points that are where the
 * camera sees them, with one matrix for all; so its own buffers draw the mirror image too,
 * with another. Where that cannot be, the pictures that hang along the track serve. */
#define PUDDLE_CELLS 16u            /* to a face, each way: a multiple of any the bake cuts it into */
#define PUDDLE_GRID (PUDDLE_CELLS + 1u)
#define PUDDLE_SPAN 34000.0f        /* of the world, until the noise comes round */
#define PUDDLE_RIM 0.022f           /* of it, from dry to deep: a few centimetres of shore */
#define PUDDLE_FAR 26000.0f
#define WATER_FAR 30000.0f          /* what it shows of what is small */
#define PUDDLE_FINE 5500.0f        /* farther off its cells are twice as wide */
#define PUDDLE_POINTS 393216u      /* (frozen sheets cover whole stretches: three times rain's) */
#define PUDDLE_TRIANGLES 589824u
#define PUDDLE_FACE_POINTS 1900u
typedef struct PuddlePoint { RtVec3 at, n; float edge, w; } PuddlePoint; /* 0 at the shore, 1 in it; how far it is the second picture's */
typedef struct PuddleFace { UINT point, triangle; WORD points, triangles; } PuddleFace;
typedef struct PuddleView { /* what a frame is drawn with */
    float m[16], x, y, n[3], d; /* the camera; the water's plane as it sees it (in its units of 4096) */
    float rect[4];              /* where on the screen there is water */
    RtVec3 moved, up, at;       /* and the plane in the world */
    DWORD serial;
    BOOL mirrors;
} PuddleView;
static PuddlePoint *puddle_point;
static WORD (*puddle_triangle)[3];
static PuddleFace (*puddle_face)[SCENE_TRACK_MAX_FACES]; /* fine, then coarse */
static float puddle_shows[258], puddle_keeps[258]; /* by how much along it is looked at: what it throws back, and leaves of what is under it */
static float (*puddle_depth)[PUDDLE_GRID * PUDDLE_GRID]; /* while they are cut */
static UINT puddle_points, puddle_triangles;
static BOOL puddle_cut;        /* this level's have been */
static UiHdPage puddle_page;   /* the mirror image */
static struct { RtVec3 at, n; float area, size; } *puddle_middle; /* of each face's water */
static void *puddle_device;
static UINT puddle_wide, puddle_high; /* of its page */
/* The mirror image is drawn at half the size, each way, and kept at a third: water's is soft,
 * and a page is sampled as smoothly as it is stretched. DDrawCompat keeps what is copied to a
 * page as many times larger as it draws the game's 640x480, so that a third is a third of the
 * screen's own. */
#define PUDDLE_PER 3u   /* of the game's points to one of the page's */
#define PUDDLE_STEP 6u  /* its part begins and ends at such: whole ones, drawn and kept */
#define PUDDLE_OPTIONS 2u
static const struct { DWORD caps; } puddle_options[PUDDLE_OPTIONS] = {{0}, {DDSCAPS_3DDEVICE}};
static D3DVIEWPORT puddle_full;        /* the whole view */
static float puddle_share[2];          /* of the page that it has */
static UINT puddle_option;             /* the one it is, or will be */
static HRESULT puddle_error;           /* the last there was */
static UINT puddle_frames[2];          /* with water in sight: with the mirror image, and with the pictures for it */
static UINT puddle_failed;
static PuddleView puddle_now;
static BOOL puddle_wanted, frame_begun, frame_submitted;
static UINT frame_at;
static UINT puddle_mirror_us;  /* the dearest there was */

static void rain_forget(void);
static void puddle_release(void);
static UiHdPage ice_page;
static void *ice_device;
static BYTE *ice_pixels; /* detail-ice.png, as read (each upload halves a copy for its smaller sizes) */
static BOOL ice_tried;
static void puddle_ice_ready(void) {
    void *device = *(void **)(game + 0xc8d10);
    if (ice_page.handle && ice_device == device) { ice_handle = ice_page.handle; return; }
    ice_handle = 0;
    if (!ice_tried) {
        WCHAR path[MAX_PATH];
        UINT w = 0, h = 0;
        ice_tried = TRUE;
        BYTE *px = track_detail_find(path, L"detail-ice.png") ? read_art_png(path, &w, &h) : 0;
        if (px && w == 512 && h == 512) ice_pixels = px;
        else if (px) VirtualFree(px, 0, MEM_RELEASE);
        wo_render_event("track_ice_picture", ice_pixels ? 1u : 0u);
    }
    BYTE *copy_of = ice_pixels && device ? (BYTE *)rt_valloc(512u * 512u * 4u) : 0;
    if (!copy_of) return;
    copy(copy_of, ice_pixels, 512u * 512u * 4u);
    if (ship_upload_as(copy_of, 512, 7, &ice_page, TRUE)) { ice_device = device; ice_handle = ice_page.handle; }
    VirtualFree(copy_of, 0, MEM_RELEASE);
}
static void puddle_forget(void) { rain_forget(); puddle_release(); tl_forget(); puddle_option = 0; puddle_cut = FALSE; puddle_points = puddle_triangles = puddle_failed = 0; puddle_now.serial = 0; puddle_now.mirrors = puddle_wanted = FALSE; }
static BOOL puddle_rains(void) { return ref_profile->rt_track_rain > 0 && ref_profile->rt_track_wet > 0 && ref_profile->rt_track_ice <= 0 && ref_profile->rt_track_pools > 0; }
/* Frozen sheets (rt_track_sheets, Neon's Sagarmatha B, 2026-12-04): the same pools where it does not rain, as ice: on
 * slopes and banked turns too, some of them whole stretches; no drops, no rings, no ripples. Not a mirror (ice is no
 * flat liquid; and the pass it would take is saved): Neon's picture of it (detail-ice.png, its alpha how frosted),
 * over the road in the road's own light, and the road's soft sheen, a third of water's. Never with rain. */
static float puddle_sheet(void) { return puddle_rains() ? 0 : ref_profile->rt_track_sheets * (ref_profile->rt_track_pools > 0 ? 1.0f : 0); }
static BOOL puddle_water(void) { return puddle_rains() || puddle_sheet() > 0; }
static float puddle_noise(float u, float v, UINT cells, UINT seed) { /* 0..1, tiling at 1 */
    float fx = u * (float)cells, fy = v * (float)cells;
    int x = (int)fx, y = (int)fy, n = (int)cells;
    if ((float)x > fx) --x;
    if ((float)y > fy) --y;
    fx -= (float)x; fy -= (float)y;
    fx = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f); fy = fy * fy * fy * (fy * (fy * 6.0f - 15.0f) + 10.0f);
    x %= n; y %= n;
    if (x < 0) x += n;
    if (y < 0) y += n;
    float c[4];
    for (UINT k = 0; k < 4; ++k) c[k] = (float)(rt_hash(rt_hash(((UINT)x + (k & 1)) % cells + seed * 7919u) + ((UINT)y + (k >> 1)) % cells * 104729u) & 4095u) * (1.0f / 4095.0f);
    return (c[0] * (1 - fx) + c[1] * fx) * (1 - fy) + (c[2] * (1 - fx) + c[3] * fx) * fy;
}
/* How deep it stands: above 0 there is water. `stays`: how far out in the rain it is, and how level. */
static float puddle_deep(float x, float z, float stays, float much, float sheet) {
    float u = x * (1.0f / PUDDLE_SPAN), v = z * (1.0f / PUDDLE_SPAN);
    /* Drawn awry, or the shores would run along the noise's own squares. */
    float a = u + 0.060f * (puddle_noise(u, v, 11, 71) - 0.5f) + 0.006f * (puddle_noise(u, v, 47, 5) - 0.5f);
    float b = v + 0.060f * (puddle_noise(u, v, 11, 83) - 0.5f) + 0.006f * (puddle_noise(u, v, 47, 9) - 0.5f);
    float hollow = 0.60f * puddle_noise(a, b, 17, 47) + 0.33f * puddle_noise(a, b, 35, 61) + 0.07f * puddle_noise(a, b, 79, 13);
    if (sheet > 0) { /* and a broad one: stretches of the road under a sheet, as well as patches */
        float broad = 0.70f * puddle_noise(a, b, 4, 29) + 0.30f * puddle_noise(a, b, 7, 37);
        hollow = hollow * (1.0f - 0.45f * sheet) + broad * 0.45f * sheet + 0.05f * sheet;
    }
    return hollow - (0.665f - 0.20f * much) - (1.0f - stays) * 0.60f;
}
static void puddle_probe(UINT f, void *arg) {
    (void)arg;
    const BYTE *face = rt_baked_track_ptr + f * 20;
    const RefFace *r = ref_face + f;
    float *out = puddle_depth[f], much = ref_profile->rt_track_pools, sheet = puddle_sheet();
    out[0] = -2.0f; /* none */
    if (!r->shiny || r->axis != 1 || (face[15] & 0x3a) || !(face[15] & 1) || much <= 0) return;
    RtVec3 c[4];
    float stay[4], most = 0, st[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}}, uv[2];
    for (UINT k = 0; k < 4; ++k) {
        c[k] = rt_tr_verts[((const WORD *)face)[k]];
        float open = light_smoothstep(0.25f, 0.95f, r->rain[k]), level = light_smoothstep(0.55f, 0.97f, ref_stays(track_normal[f][k].y)); /* not on a slope */
        stay[k] = (open + (1.0f - open) * 0.5f * sheet) * (level + (1.0f - level) * sheet); /* (ice stays where water runs off) */
        if (stay[k] > most) most = stay[k];
    }
    if (most <= 0.02f) return;
    for (UINT i = 0; i < PUDDLE_GRID * PUDDLE_GRID; ++i) {
        float fu = (float)(i % PUDDLE_GRID) / (float)PUDDLE_CELLS, fv = (float)(i / PUDDLE_GRID) / (float)PUDDLE_CELLS;
        RtVec3 at = track_surface(c, (const float (*)[2])st, 1u << rt_track_level[f], fu, fv, uv);
        out[i] = puddle_deep(at.x, at.z, (stay[0] * (1 - fu) + stay[1] * fu) * (1 - fv) + (stay[3] * (1 - fu) + stay[2] * fu) * fv, much, sheet);
    }
}
/* One face's, put together: its own points where they are deep, and points where a cell's
 * side passes the shore (0) and the depth (PUDDLE_RIM). */
typedef struct PuddleCut { UINT face, step, points; RtVec3 c[4]; float st[4][2]; const float *deep; WORD own[PUDDLE_GRID * PUDDLE_GRID], side[2][PUDDLE_GRID * PUDDLE_GRID * 3u]; } PuddleCut;
static WORD puddle_add(PuddleCut *p, float fu, float fv, float deep) {
    if (p->points >= PUDDLE_FACE_POINTS || puddle_points >= PUDDLE_POINTS) return 0xffff;
    const RefFace *r = ref_face + p->face;
    const RtVec3 *n = track_normal[p->face];
    float w[4] = {(1 - fu) * (1 - fv), fu * (1 - fv), fu * fv, (1 - fu) * fv}, uv[2];
    PuddlePoint *o = puddle_point + puddle_points++;
    o->at = track_surface(p->c, (const float (*)[2])p->st, 1u << rt_track_level[p->face], fu, fv, uv);
    o->n = rv3_norm(rv3_add(rv3_add(rv3_mul(n[0], w[0]), rv3_mul(n[1], w[1])), rv3_add(rv3_mul(n[2], w[2]), rv3_mul(n[3], w[3]))));
    o->edge = light_clamp(deep * (1.0f / PUDDLE_RIM), 0, 1);
    o->w = r->w[0] * w[0] + r->w[1] * w[1] + r->w[2] * w[2] + r->w[3] * w[3];
    return (WORD)p->points++;
}
static WORD puddle_own(PuddleCut *p, UINT i) {
    if (p->own[i] == 0xffff) p->own[i] = puddle_add(p, (float)(i % PUDDLE_GRID) / (float)PUDDLE_CELLS, (float)(i / PUDDLE_GRID) / (float)PUDDLE_CELLS, p->deep[i]);
    return p->own[i];
}
static WORD puddle_between(PuddleCut *p, UINT a, UINT b, UINT mark) { /* two neighbours on the grid */
    if (a > b) { UINT k = a; a = b; b = k; }
    UINT which = b - a == p->step ? 0u : (b - a == PUDDLE_GRID * p->step ? 1u : 2u);
    WORD *side = p->side[mark] + a * 3u + which;
    if (*side == 0xffff) {
        float at = mark ? PUDDLE_RIM : 0.0f, t = light_clamp((at - p->deep[a]) / (p->deep[b] - p->deep[a]), 0, 1);
        float ax = (float)(a % PUDDLE_GRID), ay = (float)(a / PUDDLE_GRID), bx = (float)(b % PUDDLE_GRID), by = (float)(b / PUDDLE_GRID);
        *side = puddle_add(p, (ax + (bx - ax) * t) * (1.0f / PUDDLE_CELLS), (ay + (by - ay) * t) * (1.0f / PUDDLE_CELLS), at);
    }
    return *side;
}
static void puddle_fan(PuddleCut *p, PuddleFace *f, const WORD *corner, UINT n) {
    (void)p;
    for (UINT i = 1; i + 1 < n; ++i) {
        if (corner[0] == 0xffff || corner[i] == 0xffff || corner[i + 1] == 0xffff || puddle_triangles >= PUDDLE_TRIANGLES || f->triangles >= 1700u) return;
        if (corner[0] == corner[i] || corner[i] == corner[i + 1] || corner[0] == corner[i + 1]) continue;
        WORD *t = puddle_triangle[puddle_triangles++];
        t[0] = corner[0]; t[1] = corner[i + 1]; t[2] = corner[i]; /* as the road's own turn */
        ++f->triangles;
    }
}
static void puddle_corner(PuddleCut *p, PuddleFace *f, const UINT *at) {
    /* Between the marks, then what is deep: each what the triangle comes to there. */
    for (UINT part = 0; part < 2; ++part) {
        WORD poly[8];
        UINT n = 0;
        for (UINT k = 0; k < 3; ++k) {
            UINT a = at[k], b = at[(k + 1) % 3];
            float da = p->deep[a], db = p->deep[b];
            float lo = part ? PUDDLE_RIM : 0.0f;
            BOOL in = da > lo && (part || da <= PUDDLE_RIM);
            if (in) poly[n++] = puddle_own(p, a);
            /* The marks on the way from a to b, in their order. */
            UINT first = db > da ? 0u : 1u;
            for (UINT m = 0; m < 2; ++m) {
                UINT mark = first ^ m;
                float level = mark ? PUDDLE_RIM : 0.0f;
                if (part && !mark) continue;
                if ((da > level) != (db > level)) poly[n++] = puddle_between(p, a, b, mark);
            }
        }
        if (n >= 3) puddle_fan(p, f, poly, n);
    }
}
static BOOL puddle_make(void) {
    puddle_points = puddle_triangles = 0;
    if (!puddle_point) puddle_point = (PuddlePoint *)rt_valloc(PUDDLE_POINTS * sizeof(PuddlePoint));
    if (!puddle_triangle) puddle_triangle = (WORD (*)[3])rt_valloc(PUDDLE_TRIANGLES * 6u);
    if (!puddle_face) puddle_face = (PuddleFace (*)[SCENE_TRACK_MAX_FACES])rt_valloc(2u * sizeof(*puddle_face));
    puddle_depth = (float (*)[PUDDLE_GRID * PUDDLE_GRID])rt_valloc(rt_baked_face_count * sizeof(*puddle_depth));
    for (UINT i = 0; i < 258; ++i) {
        float g = i < 256 ? (float)i / 256.0f : 1.0f, water = light_clamp(0.16f + 1.10f * g * g * light_sqrt(g), 0, 0.92f);
        /* As light is mixed, near enough, on what is already shown. */
        puddle_shows[i] = light_pow(water, 0.42f);
        puddle_keeps[i] = 0.50f * light_sqrt(1.0f - water);
    }
    static PuddleCut cut;
    if (puddle_point && puddle_triangle && puddle_face && puddle_depth) {
        work_run(puddle_probe, 0, rt_baked_face_count, 8);
        for (UINT coarse = 0; coarse < 2; ++coarse) for (UINT f = 0; f < rt_baked_face_count && f < SCENE_TRACK_MAX_FACES; ++f) {
            PuddleFace *o = puddle_face[coarse] + f;
            const float *deep = puddle_depth[f];
            o->point = puddle_points; o->triangle = puddle_triangles; o->points = o->triangles = 0;
            if (deep[0] < -1.5f) continue;
            BOOL any = FALSE;
            for (UINT i = 0; i < PUDDLE_GRID * PUDDLE_GRID && !any; ++i) any = deep[i] > 0;
            if (!any) continue;
            cut.face = f; cut.points = 0; cut.deep = deep; cut.step = 1u + coarse;
            for (UINT k = 0; k < 4; ++k) { cut.c[k] = rt_tr_verts[((const WORD *)(rt_baked_track_ptr + f * 20))[k]]; cut.st[k][0] = cut.st[k][1] = 0; }
            for (UINT i = 0; i < sizeof(cut.own) / sizeof(WORD); ++i) cut.own[i] = 0xffff;
            for (UINT i = 0; i < sizeof(cut.side) / sizeof(WORD); ++i) cut.side[0][i] = 0xffff;
            for (UINT y = 0; y < PUDDLE_CELLS; y += cut.step) for (UINT x = 0; x < PUDDLE_CELLS; x += cut.step) {
                UINT a = y * PUDDLE_GRID + x, b = a + cut.step, c = b + PUDDLE_GRID * cut.step, d = c - cut.step;
                UINT one[3] = {a, b, c}, two[3] = {a, c, d}; /* as its picture is cut */
                puddle_corner(&cut, o, one); puddle_corner(&cut, o, two);
            }
            o->points = (WORD)cut.points;
        }
    }
    if (!puddle_middle) puddle_middle = rt_valloc(SCENE_TRACK_MAX_FACES * sizeof(*puddle_middle));
    for (UINT f = 0; puddle_triangles && puddle_middle && f < rt_baked_face_count && f < SCENE_TRACK_MAX_FACES; ++f) {
        const PuddleFace *o = puddle_face[1] + f;
        RtVec3 at = rv3(0, 0, 0), n = rv3(0, 0, 0);
        float area = 0, size = 0;
        for (UINT k = 0; k < o->triangles; ++k) {
            const WORD *q = puddle_triangle[o->triangle + k];
            const PuddlePoint *a = puddle_point + o->point + q[0], *b = puddle_point + o->point + q[1], *c = puddle_point + o->point + q[2];
            RtVec3 x = rv3_cross(rv3_sub(b->at, a->at), rv3_sub(c->at, a->at));
            float w = light_sqrt(rv3_dot(x, x));
            at = rv3_add(at, rv3_mul(rv3_add(rv3_add(a->at, b->at), c->at), w * (1.0f / 3.0f)));
            n = rv3_add(n, rv3_mul(rv3_add(rv3_add(a->n, b->n), c->n), w)); area += w;
        }
        puddle_middle[f].area = 0.5f * area;
        if (area <= 0) continue;
        puddle_middle[f].at = rv3_mul(at, 1.0f / area); puddle_middle[f].n = rv3_norm(n);
        for (UINT k = 0; k < o->points; ++k) { RtVec3 d = rv3_sub(puddle_point[o->point + k].at, puddle_middle[f].at); float d2 = rv3_dot(d, d); if (d2 > size) size = d2; }
        puddle_middle[f].size = light_sqrt(size);
    }
    if (puddle_depth) VirtualFree(puddle_depth, 0, MEM_RELEASE);
    puddle_depth = 0;
    wo_render_event("track_puddle_triangles", puddle_triangles);
    return puddle_triangles != 0;
}
/* --- The mirror image --- */
static void puddle_release(void) { ui_hd_release(&puddle_page); puddle_handle = 0; puddle_device = 0; ui_hd_release(&ice_page); ice_handle = 0; ice_device = 0; }
static void puddle_smaller(HRESULT why) { /* this one will not do */
    puddle_error = why; wo_render_event("puddle_copy_error", (DWORD)why);
    puddle_release();
    if (++puddle_option >= PUDDLE_OPTIONS) puddle_failed = 4;
}
static BOOL puddle_ready(IDirectDrawSurface *target) {
    void *device = *(void **)(game + 0xc8d10);
    if (puddle_page.handle && puddle_device == device) return TRUE;
    puddle_handle = 0;
    ui_hd_release(&puddle_page);
    IDirectDraw *dd = *(IDirectDraw **)(game + 0xc8b50);
    if (!dd || !device || puddle_failed > 3) return FALSE;
    DDSURFACEDESC of = {0}, desc = {0};
    of.dwSize = desc.dwSize = sizeof(desc);
    if (target->lpVtbl->GetSurfaceDesc(target, &of) < 0) { ++puddle_failed; return FALSE; }
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    /* Whatever cannot be made, or be copied to, the next is tried. */
    UINT wide = 64, high = 64;
    while (wide * PUDDLE_PER < puddle_full.dwWidth) wide *= 2;
    while (high * PUDDLE_PER < puddle_full.dwHeight) high *= 2;
    if (wide > 2048u || high > 2048u) { puddle_failed = 4; return FALSE; }
    HRESULT hr = E_FAIL;
    for (; puddle_option < PUDDLE_OPTIONS; ++puddle_option) {
        desc.dwWidth = wide; desc.dwHeight = high;
        desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | puddle_options[puddle_option].caps;
        desc.ddpfPixelFormat = of.ddpfPixelFormat; /* a copy changes no format */
        hr = dd->lpVtbl->CreateSurface(dd, &desc, &puddle_page.surface, 0);
        if (hr >= 0 && puddle_page.surface) hr = puddle_page.surface->lpVtbl->QueryInterface(puddle_page.surface, &ui_hd_texture_iid, (void **)&puddle_page.texture);
        if (hr >= 0 && puddle_page.texture) hr = puddle_page.texture->lpVtbl->GetHandle(puddle_page.texture, (IDirect3DDevice *)device, &puddle_page.handle);
        if (hr >= 0 && puddle_page.handle) break;
        puddle_error = hr; wo_render_event("puddle_mirror_error", (DWORD)hr);
        ui_hd_release(&puddle_page);
    }
    if (puddle_option >= PUDDLE_OPTIONS) { puddle_failed = 4; return FALSE; }
    puddle_wide = wide; puddle_high = high;
    puddle_device = device; puddle_handle = puddle_page.handle; puddle_page.width = puddle_wide;
    wo_render_event("puddle_mirror_page", puddle_wide);
    return TRUE;
}
/* The game's matrices (27.2, -32, 48 on the diagonal, then its projection) for what is seen
 * in the plane n, d of camera space: upside down, and left for right as well, so that no
 * triangle turns its back. `cut`: what is under the plane is left out, the near plane being
 * laid into it (Lengyel); the sky, which is nowhere, is not cut, and d is 0. */
static void puddle_matrices(const float *n, float d, BOOL cut, float *view, float *projection) {
    const float *s = (const float *)(game + 0x8b210), *p = (const float *)(game + 0x8b190);
    const float scale[3] = {s[0], s[5], s[10]};
    for (UINT i = 0; i < 16; ++i) { view[i] = 0; projection[i] = p[i]; }
    for (UINT i = 0; i < 3; ++i) for (UINT j = 0; j < 3; ++j) view[i * 4 + j] = ((i == j ? 1.0f : 0.0f) - 2.0f * n[i] * n[j]) * scale[j] * (j ? 1.0f : -1.0f);
    for (UINT j = 0; j < 3; ++j) view[12 + j] = -2.0f * d * n[j] * scale[j] * (j ? 1.0f : -1.0f);
    view[15] = 1;
    if (!cut || scale[0] == 0 || scale[1] == 0 || scale[2] == 0 || p[0] == 0 || p[5] == 0 || p[14] == 0) return;
    float c[4] = {n[0] / scale[0], -n[1] / scale[1], -n[2] / scale[2], -d - 10.0f / 4096.0f};
    float q[4] = {(c[0] < 0 ? -0.55f : 0.55f) / p[0], (c[1] < 0 ? -0.55f : 0.55f) / p[5], 1.0f, (1.0f - p[10]) / p[14]};
    float of = c[0] * q[0] + c[1] * q[1] + c[2] * q[2] + c[3] * q[3];
    if (of < 1e-6f) return;
    for (UINT i = 0; i < 4; ++i) projection[i * 4 + 2] = c[i] / of;
}
static BOOL water_mirrored(UINT stage) { return stage == QUEUE_STAGE_SKY || stage == QUEUE_STAGE_SOLID || stage == QUEUE_STAGE_ON_HULLS || stage == QUEUE_STAGE_EFFECTS; }
/* The part of the screen with what the water shows; nothing else is drawn for it. `drawn`: where,
 * at half the size; `to`: on the page. */
static BOOL water_part(const float *rect, const D3DVIEWPORT *full, RECT *from, RECT *drawn, RECT *to) {
    UINT wide = full->dwWidth, high = full->dwHeight, s = PUDDLE_STEP;
    float lo[2] = {light_clamp(rect[0] - 0.02f, 0, 1), light_clamp(rect[2] - 0.03f, 0, 1)}, hi[2] = {light_clamp(rect[1] + 0.02f, 0, 1), light_clamp(rect[3] + 0.03f, 0, 1)};
    if (hi[0] <= lo[0] || hi[1] <= lo[1]) return FALSE;
    UINT x0 = (UINT)(lo[0] * (float)wide) / s * s, y0 = (UINT)(lo[1] * (float)high) / s * s;
    UINT x1 = ((UINT)(hi[0] * (float)wide) / s + 1u) * s, y1 = ((UINT)(hi[1] * (float)high) / s + 1u) * s;
    if (x1 > (wide + s - 1u) / s * s) x1 = (wide + s - 1u) / s * s; /* (past the edge by less than a step: it is drawn at half the size) */
    if (y1 > (high + s - 1u) / s * s) y1 = (high + s - 1u) / s * s;
    if (x1 <= x0 || y1 <= y0) return FALSE;
    from->left = (LONG)x0; from->top = (LONG)y0; from->right = (LONG)x1; from->bottom = (LONG)y1;
    /* In the corner it is nearest to: it must fit, whole. */
    drawn->left = (LONG)(full->dwX + (x0 + (x1 - x0) / 2u <= wide ? x0 : 0)); drawn->top = (LONG)(full->dwY + (y0 + (y1 - y0) / 2u <= high ? y0 : 0));
    drawn->right = drawn->left + (LONG)((x1 - x0) / 2u); drawn->bottom = drawn->top + (LONG)((y1 - y0) / 2u);
    to->left = (LONG)(x0 / PUDDLE_PER); to->top = (LONG)(y0 / PUDDLE_PER); to->right = (LONG)(x1 / PUDDLE_PER); to->bottom = (LONG)(y1 / PUDDLE_PER);
    return TRUE;
}
static struct { BOOL on; D3DVIEWPORT full, part; RECT drawn, to; } water_now; /* this frame's */
/* Where a point of the whole view is in that part, at half the size: the clip space moved over. */
static void water_lens(TlView *v, const D3DVIEWPORT *full, const D3DVIEWPORT *part, const RECT *from) {
    float s[2] = {full->dvScaleX * 0.5f, full->dvScaleY * 0.5f};
    float mid[2] = {(float)part->dwX + 0.5f * ((float)full->dwWidth) * 0.5f - 0.5f * (float)from->left, (float)part->dwY + 0.5f * ((float)full->dwHeight) * 0.5f - 0.5f * (float)from->top};
    float own[2] = {(float)part->dwX + 0.5f * (float)part->dwWidth, (float)part->dwY + 0.5f * (float)part->dwHeight};
    for (UINT i = 0; i < 4; ++i) {
        v->m[i * 4] += v->m[i * 4 + 3] * (mid[0] - own[0]) / s[0];
        v->m[i * 4 + 1] -= v->m[i * 4 + 3] * (mid[1] - own[1]) / s[1];
    }
    v->cx = own[0]; v->cy = own[1]; v->sx = s[0]; v->sy = s[1];
    v->wide = 0.5f * (float)part->dwWidth / s[0]; v->high = 0.5f * (float)part->dwHeight / s[1];
    v->guard = 1.0f; /* nothing beside it */
}
/* Before a frame's batches are made: is there water in it, and what of the screen? */
static void water_begin(const D3DVIEWPORT *full) {
    IDirectDrawSurface *target = *(IDirectDrawSurface **)(game + 0xabd24);
    RECT from;
    water_now.on = FALSE;
    copy((BYTE *)&puddle_full, (const BYTE *)full, sizeof(puddle_full));
    if (!puddle_wanted || !puddle_now.mirrors || !target || puddle_failed > 3 || *(int *)(game + 0x8bba8) > 180 || full->dwWidth < 64 || full->dwHeight < 64 || !puddle_ready(target)) return; /* (a flash is drawn over all: native) */
    if (!water_part(puddle_now.rect, full, &from, &water_now.drawn, &water_now.to)) return;
    copy((BYTE *)&water_now.full, (const BYTE *)full, sizeof(*full));
    copy((BYTE *)&water_now.part, (const BYTE *)full, sizeof(*full));
    D3DVIEWPORT *p = &water_now.part;
    p->dwX = (DWORD)water_now.drawn.left; p->dwY = (DWORD)water_now.drawn.top;
    p->dwWidth = (DWORD)(water_now.drawn.right - water_now.drawn.left); p->dwHeight = (DWORD)(water_now.drawn.bottom - water_now.drawn.top);
    p->dvScaleX = full->dvScaleX * (float)p->dwWidth / (float)full->dwWidth; p->dvScaleY = full->dvScaleY * (float)p->dwHeight / (float)full->dwHeight;
    for (UINT k = 0; k < 2; ++k) {
        float view[16], projection[16];
        puddle_matrices(puddle_now.n, k ? 0 : puddle_now.d, !k, view, projection);
        tl_matrix(tl_mirror + k, view, projection);
        water_lens(tl_mirror + k, full, p, &from);
        tl_mirror[k].ready = TRUE;
    }
    water_now.on = TRUE;
}
/* By the mirror's matrices, for what is left to Direct3D: the same, as it takes them. */
static void water_matrices(UINT stage, float *view, float *projection) {
    const D3DVIEWPORT *full = &water_now.full, *part = &water_now.part;
    puddle_matrices(puddle_now.n, stage == QUEUE_STAGE_SKY ? 0 : puddle_now.d, stage != QUEUE_STAGE_SKY, view, projection);
    TlView v;
    RECT from = {water_now.to.left * (LONG)PUDDLE_PER, water_now.to.top * (LONG)PUDDLE_PER, 0, 0};
    for (UINT i = 0; i < 16; ++i) v.m[i] = projection[i];
    water_lens(&v, full, part, &from);
    float kx = v.sx / part->dvScaleX, ky = v.sy / part->dvScaleY;
    for (UINT i = 0; i < 4; ++i) { projection[i * 4] = v.m[i * 4] * kx; projection[i * 4 + 1] = v.m[i * 4 + 1] * ky; }
}
static BOOL water_mirror(IDirect3DDevice *device, IDirect3DViewport *viewport) {
    IDirectDrawSurface *target = *(IDirectDrawSurface **)(game + 0xabd24);
    BOOL wanted = water_now.on && puddle_wanted && puddle_page.handle && puddle_handle == puddle_page.handle;
    puddle_wanted = water_now.on = FALSE;
    if (!wanted || !target || !device || !viewport) return FALSE;
    LARGE_INTEGER begin, end, each;
    QueryPerformanceCounter(&begin);
    if (device->lpVtbl->EndScene(device) < 0) return FALSE;
    D3DRECT drawn;
    drawn.x1 = water_now.drawn.left; drawn.y1 = water_now.drawn.top; drawn.x2 = water_now.drawn.right; drawn.y2 = water_now.drawn.bottom;
    HRESULT hr = viewport->lpVtbl->SetViewport(viewport, &water_now.part);
    viewport->lpVtbl->Clear(viewport, 1, &drawn, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER);
    if (hr >= 0 && device->lpVtbl->BeginScene(device) >= 0) {
        for (UINT i = 0; i < tl_drawns; ++i) {
            const TlDrawn *d = tl_drawn + i;
            if (!d->buffer) continue;
            if (!d->own) {
                float view[16], projection[16];
                water_matrices(d->stage, view, projection);
                device->lpVtbl->SetMatrix(device, d->view, (D3DMATRIX *)view);
                device->lpVtbl->SetMatrix(device, d->projection, (D3DMATRIX *)projection);
            }
            device->lpVtbl->Execute(device, d->buffer, viewport, d->flags);
        }
        for (UINT i = 0; i < tl_drawns; ++i) if (!tl_drawn[i].own) { /* and then their own again */
            device->lpVtbl->SetMatrix(device, tl_drawn[i].view, (D3DMATRIX *)(game + 0x8b210));
            device->lpVtbl->SetMatrix(device, tl_drawn[i].projection, (D3DMATRIX *)(game + 0x8b190));
        }
        device->lpVtbl->EndScene(device);
        hr = puddle_page.surface->lpVtbl->Blt(puddle_page.surface, &water_now.to, target, &water_now.drawn, DDBLT_WAIT, 0);
        if (hr == DDERR_SURFACELOST) puddle_page.surface->lpVtbl->Restore(puddle_page.surface); /* after Alt+Tab: the next one */
        else if (hr < 0) puddle_smaller(hr);
    }
    viewport->lpVtbl->SetViewport(viewport, &water_now.full);
    viewport->lpVtbl->Clear(viewport, 1, &drawn, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER);
    device->lpVtbl->BeginScene(device);
    QueryPerformanceCounter(&end); QueryPerformanceFrequency(&each);
    UINT us = each.LowPart ? (UINT)((double)(end.LowPart - begin.LowPart) * 1000000.0 / (double)each.LowPart) : 0;
    if (us > puddle_mirror_us) puddle_mirror_us = us;
    static UINT shown;
    if (!(shown++ % 300u)) { wo_render_event("puddle_mirror_max_us", puddle_mirror_us); puddle_mirror_us = 0; }
    return TRUE;
}
/* The game executes a frame's buffers one after another; before the first of them, the mirror's. */
static double frame_us(LARGE_INTEGER a, LARGE_INTEGER b) {
    static LARGE_INTEGER each;
    if (!each.QuadPart) QueryPerformanceFrequency(&each);
    return each.QuadPart ? (double)(b.QuadPart - a.QuadPart) * 1000000.0 / (double)each.QuadPart : 0;
}
static void bloom_frame(IDirect3DDevice *device, IDirect3DViewport *viewport);
static UINT bloom_wanted(void);
static UINT bloom_screen_at;
static HRESULT __stdcall frame_execute(IDirect3DDevice *device, IDirect3DExecuteBuffer *buffer, IDirect3DViewport *viewport, DWORD flags) {
    LARGE_INTEGER begin, mirrored, end;
    UINT was=profile_into(2);
    QueryPerformanceCounter(&begin);
    mirrored = begin;
    if (!frame_begun) {
        frame_begun = TRUE;
        if (level_setup_running) warm_draw(device, viewport, 8u);
        else if (refresh_race) warm_draw(device, viewport, WARM_PAGES);
        frame_submitted = water_mirror(device, viewport);
        if (frame_submitted) submit_now(); /* the mirror image, and what is next in the meantime */
        QueryPerformanceCounter(&mirrored); frame_mirror_us += frame_us(begin, mirrored);
    }
    profile_into(1);
    UINT at = frame_at; /* the game's loop goes from the first of them to the last */
    if (at >= 256 || distance_execute[at] != (DWORD)(UINT_PTR)buffer) for (at = 0; at < 256 && distance_execute[at] != (DWORD)(UINT_PTR)buffer; ++at) {}
    frame_at = at + 1u;
    if (!frame_submitted && refresh_race && *(DWORD *)(game + 0x8c98c) && at < 256 && at * 2u >= *(UINT *)(game + 0x8f8dc) && at) { frame_submitted = TRUE; submit_now(); } /* half of it */
    if (at < 256 && queue_drawn[at]) buffer = queue_drawn[at];
    if (at < 256 && at == bloom_screen_at) bloom_frame(device, viewport);
    HRESULT hr = flags ? device->lpVtbl->Execute(device, buffer, viewport, flags) : DD_OK; /* none: nothing of it is seen (tl_patch.c) */
    QueryPerformanceCounter(&end);
    frame_execute_us += frame_us(mirrored, end);
    profile_into(was);
    return hr;
}
static void frame_submit(void) { submit_now(); } /* all of it is drawn */
static void frame_presented(void) { bloom_screen_at = 0xffffffffu; glow_nows = 0; glow_wanted = bloom_wanted() != 0; frame_at = 0; frame_submitted = FALSE; for (UINT i = 0; i < 256; ++i) queue_drawn[i] = 0; frame_begun = puddle_wanted = tl_begun = water_now.on = FALSE; }
#define RVA_frame_execute 0x5c445
static const BYTE entry_frame_execute[6] = {0x8b, 0x18, 0x47, 0xff, 0x53, 0x20}; /* mov ebx,[eax]; inc edi; call [ebx+20h] */
static BOOL frame_patched;
static void initialize_puddles(void) {
    BYTE *at = game + RVA_frame_execute;
    DWORD protection, ignored;
    if (!equal(at, entry_frame_execute, 6) || !VirtualProtect(at, 6, PAGE_EXECUTE_READWRITE, &protection)) { wo_render_event("puddle_frame_unpatched", 1); return; }
    at[0] = 0xe8; *(LONG *)(at + 1) = (LONG)((const BYTE *)frame_execute - at - 5); at[5] = 0x47;
    VirtualProtect(at, 6, protection, &ignored);
    FlushInstructionCache(GetCurrentProcess(), at, 6);
    frame_patched = TRUE;
}
/* --- In a frame --- */
static float puddle_near(UINT p, RtVec3 r) { /* 1 / how far, from a picture's place */
    float a, b;
    ref_place(r, &a, &b);
    float x = light_clamp((a + 1.0f) * 0.5f * (float)REF_NEAR_CELLS - 0.5f, 0, (float)(REF_NEAR_CELLS - 1u) - 0.01f);
    float y = light_clamp((b + 1.0f) * 0.5f * (float)REF_NEAR_CELLS - 0.5f, 0, (float)(REF_NEAR_CELLS - 1u) - 0.01f);
    UINT ix = (UINT)x, iy = (UINT)y;
    float fx = x - (float)ix, fy = y - (float)iy;
    const float *c = ref_near[p] + iy * REF_NEAR_CELLS + ix;
    return (c[0] * (1 - fx) + c[1] * fx) * (1 - fy) + (c[REF_NEAR_CELLS] * (1 - fx) + c[REF_NEAR_CELLS + 1u] * fx) * fy;
}
/* Where on the mirror image lies what a mirrored ray from a place comes to: seen through the
 * water's plane. On that plane it is where the place itself is on the screen, however far the
 * ray goes; `near_by` (1 / how far) is for what lies a little off it, or ripples. */
static void puddle_place(const PuddleView *v, RtVec3 at, RtVec3 ray, float near_by, float *tu, float *tv) {
    RtVec3 to = rv3_add(rv3_mul(rv3_sub(at, v->at), near_by), ray); /* from the plane's own place */
    to = rv3_sub(to, rv3_mul(v->up, 2.0f * rv3_dot(to, v->up)));
    RtVec3 d = rv3_add(to, rv3_mul(rv3_sub(v->at, v->moved), near_by));
    float x = d.x, y = -d.y, z = d.z, k = near_by * 4096.0f;
    float cx = x * v->m[0] + y * v->m[4] + z * v->m[8] + k * v->m[12], cy = x * v->m[1] + y * v->m[5] + z * v->m[9] + k * v->m[13], cz = x * v->m[2] + y * v->m[6] + z * v->m[10] + k * v->m[14];
    if (cz < 0.004f) cz = 0.004f;
    float inv = 1.0f / cz;
    *tu = 0.5f - v->x * cx * inv; *tv = 0.5f - v->y * cy * inv; /* (left for right) */
}
/* The plane the mirror image is made for: the water that is seen most, all of it weighed, so
 * that it moves as smoothly as the eye does. */
static BOOL puddle_plane(PuddleView *v) {
    RtVec3 at = rv3(0, 0, 0), n = rv3(0, 0, 0);
    float all = 0;
    if (!puddle_middle) return FALSE;
    for (UINT f = 0; f < rt_baked_face_count && f < SCENE_TRACK_MAX_FACES; ++f) {
        if (!puddle_face[1][f].triangles) continue;
        RtVec3 d = rv3_sub(puddle_middle[f].at, track_eye);
        float d2 = rv3_dot(d, d), along = rv3_dot(d, track_ahead), size = puddle_middle[f].size;
        if (d2 > PUDDLE_FAR * PUDDLE_FAR || along < -size) continue;
        float facing = -rv3_dot(d, puddle_middle[f].n) * track_rsqrt(d2 > 1.0f ? d2 : 1.0f), side2 = d2 - along * along;
        if (facing <= 0) continue;
        float far_off = 1.0f - light_smoothstep(0.35f * PUDDLE_FAR, PUDDLE_FAR, light_sqrt(d2));
        float w = puddle_middle[f].area * facing * far_off * light_smoothstep(-size, size + 400.0f, along) / (d2 + 1200.0f * 1200.0f);
        w *= 1.0f - light_smoothstep(1.0f, 4.0f, side2 / (along * along + size * size + 1.0f));
        at = rv3_add(at, rv3_mul(puddle_middle[f].at, w)); n = rv3_add(n, rv3_mul(puddle_middle[f].n, w)); all += w;
    }
    if (all < 1e-4f) return FALSE;
    v->at = rv3_mul(at, 1.0f / all); v->up = rv3_norm(n);
    return v->up.y > 0.8f && rv3_dot(rv3_sub(track_eye, v->at), v->up) > 20.0f;
}
static BOOL water_plane(const float *cam, float *plane) { /* the last frame's, as this camera sees it */
    if (!puddle_now.mirrors || !puddle_now.serial || ui_present_serial - puddle_now.serial > 4u) return FALSE;
    const RtVec3 up = puddle_now.up;
    float n[3] = {up.x, -up.y, up.z}, h = rv3_dot(up, puddle_now.at) * (1.0f / 4096.0f);
    for (UINT j = 0; j < 3; ++j) plane[j] = n[0] * cam[j] + n[1] * cam[4 + j] + n[2] * cam[8 + j];
    plane[3] = -(plane[0] * cam[12] + plane[1] * cam[13] + plane[2] * cam[14]) - h;
    return TRUE;
}
/* Can any of a queued thing show in the water? */
static BOOL water_shows(const BYTE *entry) {
    if (!puddle_wanted || !puddle_now.mirrors) return FALSE;
    const ModelBounds *b = view_bounds(entry);
    if (!b) return TRUE;
    const float *m = (const float *)entry, *n = puddle_now.n;
    float at[3], scale = 0;
    for (UINT row = 0; row < 3; ++row) { float s = m[row * 4] * m[row * 4] + m[row * 4 + 1] * m[row * 4 + 1] + m[row * 4 + 2] * m[row * 4 + 2]; if (s > scale) scale = s; }
    for (UINT j = 0; j < 3; ++j) at[j] = b->at[0] * m[j] + b->at[1] * m[4 + j] + b->at[2] * m[8 + j] + m[12 + j];
    float r = b->r * light_sqrt(scale) * 1.03f + 0.02f, over = at[0] * n[0] + at[1] * n[1] + at[2] * n[2] + puddle_now.d;
    if (over < -r) return FALSE; /* all under it */
    for (UINT j = 0; j < 3; ++j) at[j] -= 2.0f * over * n[j];
    if (at[2] < r + 0.05f) return at[2] > -r;
    float inv = 1.0f / at[2], u = 0.5f - puddle_now.x * at[0] * inv, v = 0.5f - puddle_now.y * at[1] * inv, spread = r / (at[2] - r), wide = 1.2f * spread * (puddle_now.x < 0 ? -puddle_now.x : puddle_now.x), tall = 1.2f * spread * (puddle_now.y < 0 ? -puddle_now.y : puddle_now.y);
    if (at[2] > WATER_FAR / 4096.0f && wide < 0.04f) return FALSE; /* small and far off */
    const float *w = puddle_now.rect;
    return u + wide > w[0] - 0.03f && u - wide < w[1] + 0.03f && v + tall > w[2] - 0.03f && v - tall < w[3] + 0.03f;
}
static BOOL puddle_frame(const BYTE *entry, RtVec3 moved) {
    if (!ref_handle || !water_handle || !ref_profile || !track_metal_built || !puddle_water()) return FALSE;
    if (!puddle_cut) { puddle_cut = TRUE; puddle_make(); }
    if (!puddle_triangles) return FALSE;
    puddle_frozen = puddle_sheet() > 0;
    if (puddle_frozen) { puddle_ice_ready(); if (!ice_handle) return FALSE; } /* (without its picture there is no ice to draw) */
    if (puddle_now.serial != ui_present_serial + 1u) {
        const float *view = (const float *)(game + 0x8b210), *projection = (const float *)(game + 0x8b190);
        copy((BYTE *)puddle_now.m, entry, 64);
        puddle_now.moved = moved;
        puddle_now.serial = ui_present_serial + 1u;
        puddle_now.x = view[10] != 0 ? view[0] * projection[0] / view[10] : 0;
        puddle_now.y = view[10] != 0 ? view[5] * projection[5] / view[10] : 0;
        puddle_now.rect[0] = puddle_now.rect[2] = 2.0f; puddle_now.rect[1] = puddle_now.rect[3] = -1.0f;
        puddle_now.mirrors = !puddle_frozen && frame_patched && puddle_failed <= 3 && puddle_plane(&puddle_now);
        if (puddle_now.mirrors) {
            const RtVec3 up = puddle_now.up;
            float n[3] = {up.x, -up.y, up.z};
            for (UINT j = 0; j < 3; ++j) puddle_now.n[j] = n[0] * puddle_now.m[j] + n[1] * puddle_now.m[4 + j] + n[2] * puddle_now.m[8 + j];
            puddle_now.d = rv3_dot(up, rv3_sub(moved, puddle_now.at)) * (1.0f / 4096.0f) - (puddle_now.n[0] * puddle_now.m[12] + puddle_now.n[1] * puddle_now.m[13] + puddle_now.n[2] * puddle_now.m[14]);
        }
        if (puddle_now.mirrors) {
            UINT wide = 64, high = 64;
            if (puddle_full.dwWidth < 64) { puddle_full.dwWidth = 640; puddle_full.dwHeight = 480; } /* (the first frame's: as it is) */
            while (wide * PUDDLE_PER < puddle_full.dwWidth) wide *= 2;
            while (high * PUDDLE_PER < puddle_full.dwHeight) high *= 2;
            puddle_share[0] = (float)puddle_full.dwWidth / (float)(wide * PUDDLE_PER); puddle_share[1] = (float)puddle_full.dwHeight / (float)(high * PUDDLE_PER);
        }
        puddle_wanted = FALSE;
        ++puddle_frames[puddle_now.mirrors ? 0 : 1];
        if (puddle_frames[0] + puddle_frames[1] >= 1000u) { wo_render_event("puddle_frames_mirrored", puddle_frames[0]); wo_render_event("puddle_page_wide", puddle_handle ? puddle_wide : 0); if (puddle_error < 0) wo_render_event("puddle_last_error", (DWORD)puddle_error); puddle_frames[0] = puddle_frames[1] = 0; } /* of a thousand */
    }
    return TRUE;
}
static BOOL puddle_mirrors(const BYTE *entry, RtVec3 moved) { return puddle_frame(entry, moved) && puddle_now.mirrors; }
static UINT puddle_drawn; /* triangles, for the tests */
typedef struct PuddleBatch { UINT faces, points, triangles; WORD face[16]; BYTE coarse[16]; } PuddleBatch;
/* The road's own light on a face (its bake, at its corners): what the ice over it is lit by, so it is bright in the
 * sun, cold in the snow cavern, soft in a tunnel, and never shines of itself. */
static DWORD puddle_face_light(UINT f) {
    if (!rt_baked_valid || f >= rt_baked_face_count) return 0x808080u;
    UINT sum[3] = {0, 0, 0};
    for (UINT k = 0; k < 4; ++k) { DWORD c = rt_face_colour(f, rt_grid1_idx[k]); for (UINT q = 0; q < 3; ++q) sum[q] += (c >> (16 - q * 8)) & 255u; }
    return (sum[0] / 4u) << 16 | (sum[1] / 4u) << 8 | sum[2] / 4u;
}
static void puddle_queue(const BYTE *entry, const PuddleBatch *b, RtVec3 moved) {
    BOOL mirrors = puddle_now.mirrors;
    UINT layers = mirrors ? 1u : 2u;
    TrackLayer l;
    if (!b->faces || rt_frame_tri_used + b->triangles * layers > RT_FRAME_MAX_TRIS || !track_layer(&l, b->points * layers, 0)) return;
    const float sheet = puddle_sheet();
    float ripple = sheet > 0 ? 0 : ref_profile->rt_track_ripple * 0.26f * (dx_on ? 0.1f : 1.0f), *rect = puddle_now.rect; /* (the new renderer: a tenth, the user's choice 2026-12-04: the full one looked like a tsunami beside the rain drops; ice: none) */
    UINT first = 0;
    for (UINT i = 0; i < b->faces; ++i) {
        UINT f = b->face[i];
        const PuddleFace *o = puddle_face[b->coarse[i]] + f;
        const RefFace *r = ref_face + f;
        BOOL both = (r->w[0] > 0 || r->w[1] > 0 || r->w[2] > 0 || r->w[3] > 0) && (r->w[0] < 1 || r->w[1] < 1 || r->w[2] < 1 || r->w[3] < 1);
        DWORD light = sheet > 0 ? puddle_face_light(f) : 0;
        for (UINT k = 0; k < o->points; ++k) {
            const PuddlePoint *p = puddle_point + o->point + k;
            LitVertex *v = l.v + first + k, *w = v + b->points;
            RtVec3 away = rv3_sub(p->at, track_eye);
            float d2 = rv3_dot(away, away), near_by = track_rsqrt(d2 > 1.0f ? d2 : 1.0f), dist = d2 * near_by;
            RtVec3 look = rv3_mul(away, near_by), n = p->n;
            if (ripple > 0 && dist < 8000.0f) n = track_unit(ref_rippled(p->at, n, ripple * (1.0f - light_smoothstep(3500.0f, 8000.0f, dist))));
            float facing = -rv3_dot(look, n);
            if (facing < 0.012f) { n = track_unit(rv3_add(n, rv3_mul(look, -(0.012f - facing)))); facing = 0.012f; }
            RtVec3 ray = rv3_add(look, rv3_mul(n, 2.0f * facing));
            if (ray.y < 0.004f) { ray.y = 0.004f; ray = track_unit(ray); } /* up, whatever the road does */
            float edge = p->edge, g = (1.0f - facing) * 256.0f;
            if (dist > 0.70f * PUDDLE_FAR) edge *= 1.0f - light_smoothstep(0.70f * PUDDLE_FAR, PUDDLE_FAR, dist);
            UINT gi = g > 0 ? (UINT)g : 0;
            if (gi > 256u) gi = 256u;
            g -= (float)gi;
            float shows = (puddle_shows[gi] + (puddle_shows[gi + 1u] - puddle_shows[gi]) * g) * edge, keeps = 1.0f - edge * (1.0f - (puddle_keeps[gi] + (puddle_keeps[gi + 1u] - puddle_keeps[gi]) * g));
            float nearer = 1.0f - light_clamp(14.0f * near_by, 0.0010f, 0.02f);
            DWORD kills = (DWORD)light_clamp((1.0f - keeps) * 255.0f + 0.5f, 0, 255.0f) << 24;
            RtVec3 local = rv3_sub(p->at, moved);
            rt_zero(v, sizeof(*v));
            v->x = local.x * (1.0f / 4096.0f) * nearer; v->y = -local.y * (1.0f / 4096.0f) * nearer; v->z = local.z * (1.0f / 4096.0f) * nearer;
            if (sheet > 0) { /* ice: its picture, as thick as its shore and frost say, in the road's light; then the road's sheen */
                copy((BYTE *)w, (const BYTE *)v, sizeof(*v));
                v->reserved = PUDDLE_TAG; w->reserved = PUDDLE_FRAME_TAG;
                v->color = (DWORD)light_clamp(edge * 0.72f * sheet * 255.0f + 0.5f, 0, 255.0f) << 24 | (light & 0xffffffu);
                v->u = p->at.x * (1.0f / 2400.0f); v->v = p->at.z * (1.0f / 2400.0f);
                w->color = track_grey(shows * 0.35f * (255.0f / REF_HEADROOM)) & 0xffffffu; /* (added: no dark bed) */
                ref_uv((UINT)(r->second ? r->b : r->a), p->at, ray, &w->u, &w->v);
                continue;
            }
            if (mirrors) {
                float u, t;
                puddle_place(&puddle_now, p->at, ray, puddle_near((UINT)(r->second ? r->b : r->a), ray), &u, &t);
                if (u > -0.1f && u < 1.1f && t > -0.1f && t < 1.1f) { /* (behind the eye it is anywhere) */
                    if (u < rect[0]) rect[0] = u;
                    if (u > rect[1]) rect[1] = u;
                    if (t < rect[2]) rect[2] = t;
                    if (t > rect[3]) rect[3] = t;
                }
                v->reserved = PUDDLE_FRAME_TAG;
                v->u = light_clamp(u, 0.004f, 0.996f) * puddle_share[0]; v->v = light_clamp(t, 0.004f, 0.996f) * puddle_share[1];
                v->color = kills | (track_grey(shows * 255.0f) & 0xffffffu);
                continue;
            }
            copy((BYTE *)w, (const BYTE *)v, sizeof(*v));
            v->reserved = w->reserved = PUDDLE_TAG;
            float c = shows * (255.0f / REF_HEADROOM), ca = both ? c * (1.0f - p->w) : c, cb = light_clamp(both ? c * p->w : c - 255.0f, 0, 255.0f); /* what the one cannot hold is the other's */
            v->color = kills | (track_grey(ca) & 0xffffffu);
            w->color = 0x01000000u | (track_grey(cb) & 0xffffffu); /* added */
            ref_uv((UINT)(both || !r->second ? r->a : r->b), p->at, ray, &v->u, &v->v);
            if (both) ref_uv(r->b, p->at, ray, &w->u, &w->v); else { w->u = v->u; w->v = v->v; }
        }
        first += o->points;
    }
    if (mirrors) puddle_wanted = TRUE;
    for (UINT s = 0; s < layers; ++s) {
        ShadowTriangle *t = rt_frame_tris + rt_frame_tri_used;
        UINT made = 0, base = s * b->points;
        for (UINT i = 0; i < b->faces; ++i) {
            const PuddleFace *o = puddle_face[b->coarse[i]] + b->face[i];
            const LitVertex *v = l.v + base;
            for (UINT k = 0; k < o->triangles; ++k) {
                const WORD *c = puddle_triangle[o->triangle + k];
                if (s && !((v[c[0]].color | v[c[1]].color | v[c[2]].color) & 0xfcfcfcu)) continue;
                t[made].a = (WORD)(base + c[0]); t[made].b = (WORD)(base + c[1]); t[made].c = (WORD)(base + c[2]); t[made].flags = 0x700;
                ++made;
            }
            base += o->points;
        }
        l.lists[s].count = made; l.lists[s].triangles = t;
        rt_frame_tri_used += made;
        puddle_drawn += made;
    }
    ship_metal_entry(entry, l.v, l.verts, l.lists);
}
/* --- Rain --- the game's own drops. Where it rains the game makes up to eight a tick
 * (RVA 0xdaf0), one at each of eight sections about the camera that lie open, up to 4096
 * above it; each falls 480 a tick and drifts 160, and is drawn as a streak from where it was
 * to where it is. Where that goes through the water there is a ring, in the frame it is seen
 * to: as often as it rains, and where. A ring is a small face on the surface that
 * widens and goes, with a picture of its two sides: that which turns to what lies ahead is
 * lighter, the other darker. */
#define RAIN_DROPS 256u
#define RAIN_DROP 44u   /* bytes: kind, how it moves at 4, where it is at 16, ticks it has left at 40 */
#define RAIN_KIND 3u
#define RAIN_TICKS 20u
#define RAIN_EACH 4u    /* one drop drawn stands for as many: as much on the water as in the air */
#define RINGS 160u
#define RING_NEAR 3800.0f
#define RING_FACES 48u
#define RING_SIZE 128u
typedef struct PuddleRing { RtVec3 at, n; float born, life, size; WORD pic; BYTE live; } PuddleRing;
static PuddleRing ring[RINGS];
static WORD ring_face[RING_FACES]; /* with water on it, near by, in this frame */
static BYTE rain_left[RAIN_DROPS]; /* each drop's ticks, as last seen */
static UINT rain_rings;
static UINT ring_faces;
static BYTE ring_entry[96];
static RtVec3 ring_moved;
static UiHdPage ring_page;
static void *ring_device;
static void rain_forget(void) {
    for (UINT i = 0; i < RINGS; ++i) ring[i].live = FALSE;
    for (UINT i = 0; i < RAIN_DROPS; ++i) rain_left[i] = 0;
    rain_rings = 0;
}
static float rain_chance(UINT seed) { return (float)(rt_hash(seed) >> 8 & 0xffffu) * (1.0f / 65535.0f); }
/* Two rings and a half, the outer one highest; (x, y) -1..1, y away from the eye. */
static float ring_slope(float x, float y) {
    float r = light_sqrt(x * x + y * y), w = (r - 0.80f) * (1.0f / 0.30f);
    if (r < 0.06f || r > 0.995f || w < -2.1f) return 0;
    float s, c;
    rt_sincos((r - 0.80f) * 26.0f, &s, &c);
    float held = w > 0 ? 1.0f - light_smoothstep(0.10f, 0.66f, w) : 1.0f / (1.0f + w * w * 1.7f);
    return light_clamp(-1.5f * s * held * (y / r * 0.80f + 0.20f) * light_smoothstep(0.06f, 0.30f, r), -1, 1);
}
static BOOL ring_ready(void) {
    void *device = *(void **)(game + 0xc8d10);
    if (ring_page.handle && ring_device == device) return TRUE;
    ring_handle = 0;
    if (!device) return FALSE;
    /* The darker sides on the left half of the page, the lighter on the right. */
    BYTE *out = (BYTE *)rt_valloc(4u * RING_SIZE * RING_SIZE * 4u);
    if (!out) return FALSE;
    for (UINT y = 0; y < 2u * RING_SIZE; ++y) for (UINT x = 0; x < 2u * RING_SIZE; ++x) {
        float at_x = ((float)(x % RING_SIZE) + 0.5f) * (2.0f / (float)RING_SIZE) - 1.0f, at_y = 1.0f - ((float)(y % RING_SIZE) + 0.5f) * (2.0f / (float)RING_SIZE);
        float s = y < RING_SIZE ? ring_slope(at_x, at_y) : 0, c = x < RING_SIZE ? -s : s;
        BYTE *o = out + (y * 2u * RING_SIZE + x) * 4u;
        o[0] = o[1] = o[2] = (BYTE)(light_clamp(c, 0, 1) * 255.0f + 0.5f);
        o[3] = 255;
    }
    if (ship_upload(out, 2u * RING_SIZE, 5, &ring_page)) { ring_handle = ring_page.handle; ring_device = device; }
    VirtualFree(out, 0, MEM_RELEASE);
    return ring_handle != 0;
}
/* Where a drop on its way from `a` to `b` comes through a face's water; how far along, or -1. */
static float rain_meets(UINT f, RtVec3 a, RtVec3 b, RtVec3 *at, RtVec3 *n, float *deep) {
    const WORD *v = (const WORD *)(rt_baked_track_ptr + f * 20);
    static const BYTE half[2][3] = {{0, 1, 2}, {0, 2, 3}};
    RtVec3 c[4];
    for (UINT k = 0; k < 4; ++k) c[k] = rt_tr_verts[v[k]];
    for (UINT h = 0; h < 2; ++h) {
        RtVec3 p = c[half[h][0]], q = c[half[h][1]], r = c[half[h][2]], up = rv3_cross(rv3_sub(q, p), rv3_sub(r, p));
        float da = rv3_dot(rv3_sub(a, p), up), db = rv3_dot(rv3_sub(b, p), up);
        if ((da > 0) == (db > 0) || up.y == 0) continue;
        float t = da / (da - db);
        RtVec3 x = rv3_add(a, rv3_mul(rv3_sub(b, a), t));
        float all = 1.0f / up.y; /* as seen from above */
        float wq = ((x.z - p.z) * (r.x - p.x) - (x.x - p.x) * (r.z - p.z)) * all, wr = ((q.z - p.z) * (x.x - p.x) - (q.x - p.x) * (x.z - p.z)) * all;
        if (wq < 0 || wr < 0 || wq + wr > 1.0f) continue;
        float fu = h ? wq : wq + wr, fv = h ? wq + wr : wr, w[4] = {(1 - fu) * (1 - fv), fu * (1 - fv), fu * fv, (1 - fu) * fv};
        float st[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}}, uv[2], stays = 0;
        *n = rv3(0, 0, 0);
        for (UINT k = 0; k < 4; ++k) {
            *n = rv3_add(*n, rv3_mul(track_normal[f][k], w[k]));
            stays += w[k] * light_smoothstep(0.25f, 0.95f, ref_face[f].rain[k]) * light_smoothstep(0.55f, 0.97f, ref_stays(track_normal[f][k].y));
        }
        *n = rv3_norm(*n);
        *at = track_surface(c, (const float (*)[2])st, 1u << rt_track_level[f], fu, fv, uv);
        *deep = puddle_deep(at->x, at->z, stays, ref_profile->rt_track_pools, puddle_sheet());
        return t;
    }
    return -1.0f;
}
static void rain_rings_at(UINT f, RtVec3 at, RtVec3 n, float deep, float born, UINT seed) {
    /* No wider than the water is, as near as its depth tells. */
    float wide = (deep - PUDDLE_RIM * 0.5f) * 2600.0f, much = rain_chance(seed);
    if (deep < PUDDLE_RIM || wide < 16.0f) return;
    PuddleRing *o = ring;
    for (UINT i = 0; i < RINGS; ++i) { /* one that is over, or else the oldest */
        if (!ring[i].live) { o = ring + i; break; }
        if (ring[i].born < o->born) o = ring + i;
    }
    o->at = at; o->n = n; o->pic = (WORD)(ref_face[f].second ? ref_face[f].b : ref_face[f].a);
    o->size = 52.0f + 110.0f * much * much;
    if (o->size > wide) o->size = wide;
    o->life = 0.50f + 0.50f * rain_chance(seed + 1u);
    o->born = born; o->live = TRUE;
    ++rain_rings;
}
static void rain_falls(float now) { /* what came down since the last frame */
    const BYTE *drops = *(const BYTE *const *)(game + 0x518440);
    float shown = motion_frame() ? motion_back() : 0; /* a drop is drawn so far before where it is (frame_motion.c), and its ring comes when it is seen to */
    if (!drops) return;
    for (UINT i = 0; i < RAIN_DROPS; ++i) {
        const BYTE *d = drops + i * RAIN_DROP;
        const LONG *moves = (const LONG *)(d + 4), *is = (const LONG *)(d + 16);
        LONG left = *(const LONG *)(d + 40);
        UINT was = rain_left[i], ticks;
        if (d[0] != RAIN_KIND || left < 0 || left > (LONG)RAIN_TICKS) { rain_left[i] = 0; continue; }
        rain_left[i] = (BYTE)left;
        ticks = was > (UINT)left ? was - (UINT)left : (was < (UINT)left ? RAIN_TICKS - (UINT)left : 0); /* (or it is a new one) */
        if (!ticks || ticks > 4u) continue;
        RtVec3 to = rv3((float)is[0], -(float)is[1], (float)is[2]), by = rv3((float)moves[0] * (float)ticks, -(float)moves[1] * (float)ticks, (float)moves[2] * (float)ticks);
        UINT own = rt_hash((UINT)(is[0] - moves[0] * (LONG)(RAIN_TICKS - (UINT)left)) * 31u + (UINT)is[2] + i * 977u); /* the same for as long as it falls */
        for (UINT e = 0; e < RAIN_EACH; ++e) {
            RtVec3 b = to, a, at, n;
            if (e) { b.x += 3000.0f * (rain_chance(own + e * 5u) - 0.5f); b.z += 3000.0f * (rain_chance(own + e * 5u + 1u) - 0.5f); b.y += by.y * (rain_chance(own + e * 5u + 2u) - 0.5f); }
            a = rv3_sub(b, by);
            for (UINT k = 0; k < ring_faces; ++k) {
                float deep, t = rain_meets(ring_face[k], a, b, &at, &n, &deep);
                if (t < 0) continue;
                rain_rings_at(ring_face[k], at, n, deep, now + (shown - (1.0f - t) * (float)ticks) * (1.0f / 30.0f), own + e * 5u + 3u);
                break;
            }
        }
    }
}
static void puddle_rain(void) { /* once a frame, when its water is queued */
    if (puddle_now.serial != ui_present_serial + 1u || !ring_faces || !puddle_rains() || ref_profile->rt_track_ripple <= 0 || !ring_ready() || *(const WORD *)(game + 0xc8620) < 2) { ring_faces = 0; return; }
    float now = (float)ship_trail_clock;
    rain_falls(now);
    TrackLayer l;
    if (rt_frame_tri_used + RINGS * 4u > RT_FRAME_MAX_TRIS || !track_layer(&l, RINGS * 8u, 0)) { ring_faces = 0; return; }
    UINT made = 0;
    float much = light_clamp(ref_profile->rt_track_ripple, 0, 2);
    for (UINT i = 0; i < RINGS; ++i) {
        PuddleRing *o = ring + i;
        if (!o->live) continue;
        float age = (now - o->born) / o->life;
        RtVec3 away = rv3_sub(o->at, track_eye);
        float d2 = rv3_dot(away, away);
        if (age < 0 && now - o->born > -0.2f) continue; /* yet to fall */
        if (age >= 1.0f || age < 0 || d2 > RING_NEAR * RING_NEAR || rv3_dot(away, track_ahead) < -200.0f) { o->live = FALSE; continue; }
        float near_by = track_rsqrt(d2 > 1.0f ? d2 : 1.0f), dist = d2 * near_by, r = o->size * (0.10f + 0.90f * light_sqrt(age));
        float shows = (1.0f - age) * (1.0f - age * 0.35f) * light_smoothstep(0, 0.06f, age) * (1.0f - light_smoothstep(0.45f * RING_NEAR, RING_NEAR, dist)) * much;
        if (shows < 0.02f) continue;
        RtVec3 look = rv3_mul(away, near_by), ahead = rv3_sub(look, rv3_mul(o->n, rv3_dot(look, o->n)));
        float along = rv3_dot(ahead, ahead);
        if (along < 1e-4f) continue;
        ahead = rv3_mul(ahead, track_rsqrt(along));
        RtVec3 side = rv3_cross(o->n, ahead);
        float lit[3], nearer = 1.0f - light_clamp(24.0f * near_by, 0.0014f, 0.03f), top = 0.02f;
        for (UINT q = 0; q < 3; ++q) if (ref_mean[o->pic][q] > top) top = ref_mean[o->pic][q];
        for (UINT q = 0; q < 3; ++q) lit[q] = light_clamp(shows * (0.42f + 0.95f * light_sqrt(light_clamp(top, 0, 1))) * (0.45f + 0.55f * ref_mean[o->pic][q] / top), 0, 1);
        for (UINT k = 0; k < 4; ++k) {
            float a = k & 1u ? r : -r, b = k & 2u ? r : -r;
            RtVec3 at = rv3_sub(rv3_add(o->at, rv3_add(rv3_mul(side, a), rv3_mul(ahead, b))), ring_moved);
            LitVertex *v = l.v + made * 8u + k, *w = v + 4;
            rt_zero(v, sizeof(*v));
            v->x = at.x * (1.0f / 4096.0f) * nearer; v->y = -at.y * (1.0f / 4096.0f) * nearer; v->z = at.z * (1.0f / 4096.0f) * nearer;
            v->u = k & 1u ? 0.4980f : 0.0020f; v->v = k & 2u ? 0.0020f : 0.4980f;
            v->reserved = RING_TAG;
            v->color = track_grey(light_clamp(0.95f * shows, 0, 1) * 255.0f);
            copy((BYTE *)w, (const BYTE *)v, sizeof(*v));
            w->u += 0.5f;
            w->reserved = RING_LIT_TAG;
            w->color = track_colour(lit);
        }
        ++made;
    }
    ring_faces = 0;
    if (!made) return;
    for (UINT s = 0; s < 2; ++s) {
        ShadowTriangle *t = rt_frame_tris + rt_frame_tri_used;
        for (UINT i = 0; i < made; ++i) {
            WORD a = (WORD)(i * 8u + s * 4u);
            t[i * 2u] = (ShadowTriangle){a, (WORD)(a + 1), (WORD)(a + 2), 0x700};
            t[i * 2u + 1u] = (ShadowTriangle){(WORD)(a + 1), (WORD)(a + 3), (WORD)(a + 2), 0x700};
        }
        l.lists[s].count = made * 2u; l.lists[s].triangles = t;
        rt_frame_tri_used += made * 2u;
    }
    ship_metal_entry(ring_entry, l.v, made * 8u, l.lists);
}
static void puddle_section(const BYTE *entry, UINT face_start, UINT face_count, RtVec3 moved) {
    if (!puddle_frame(entry, moved) || face_start + face_count > rt_baked_face_count || *(const WORD *)(game + 0xc8620) < 2) return;
    static PuddleBatch b;
    b.faces = b.points = b.triangles = 0;
    for (UINT f = face_start; f < face_start + face_count; ++f) {
        if (!puddle_face[0][f].triangles || ref_holes[f] != 1) continue;
        const WORD *fv = (const WORD *)(rt_baked_track_ptr + f * 20);
        float nearest = 1e30f;
        BOOL seen = FALSE, ahead = FALSE;
        for (UINT k = 0; k < 4; ++k) {
            RtVec3 d = rv3_sub(rt_tr_verts[fv[k]], track_eye);
            float d2 = rv3_dot(d, d);
            if (d2 < nearest) nearest = d2;
            if (rv3_dot(d, track_normal[f][k]) < 0) seen = TRUE;
            if (rv3_dot(d, track_ahead) > 0) ahead = TRUE;
        }
        if (!seen || !ahead || nearest > PUDDLE_FAR * PUDDLE_FAR) continue;
        if (nearest < RING_NEAR * RING_NEAR && ring_faces < RING_FACES) { if (!ring_faces) { copy(ring_entry, entry, 96); ring_moved = moved; } ring_face[ring_faces++] = (WORD)f; }
        UINT coarse = nearest > PUDDLE_FINE * PUDDLE_FINE;
        const PuddleFace *o = puddle_face[coarse] + f;
        if (b.faces == 16u || (b.points + o->points) * 3u > 6000u || b.triangles + o->triangles > 1700u) {
            puddle_queue(entry, &b, moved);
            b.faces = b.points = b.triangles = 0;
        }
        b.coarse[b.faces] = (BYTE)coarse; b.face[b.faces++] = (WORD)f; b.points += o->points; b.triangles += o->triangles;
    }
    puddle_queue(entry, &b, moved);
}
