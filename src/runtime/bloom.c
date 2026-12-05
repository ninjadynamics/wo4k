/* The glow of what gives light, close about it. When a frame's world is drawn, and its instruments
 * are not, it is copied small. Of that are kept the lamps, the screens, the lit signs and the
 * engines (light_bake.c and prop_metal.c know them: drawn into a mask, times what is seen there,
 * so each keeps its colour, and nothing is kept of those that something stands before), and where the road mirrors them. That is spread a little way and
 * laid over the picture as light over light. What is lit, however brightly, does not glow.
 * The game has 640 by 480 points; what is drawn to is made as much larger as the screen is
 * (DDrawCompat): an eighth of them is an eighth of the screen. */
#define BLOOM_PER 8u
#define BLOOM_PAGE 128u
#define BLOOM_COPY 4u
#define BLOOM_QUADS 24u
#define BLOOM_POINTS 3840u /* D3DIM caps its internal TL vertex buffer at 4096 */
typedef struct BloomMake { float *v; BYTE *data, *p, *start; UINT n, room; } BloomMake;
static UiHdPage bloom_page[4]; /* the copies: twice; as many points; the two it is spread between */
enum { BLOOM_EMITS, BLOOM_KEPT, BLOOM_ACROSS, BLOOM_DOWN, BLOOM_SOFT, BLOOM_SHOWN, BLOOM_BUFFERS };
static const BYTE bloom_to[BLOOM_SHOWN] = {0, 0, 1, 0, 1}; /* which of the two each is drawn to */
static IDirect3DExecuteBuffer *bloom_buffer[BLOOM_BUFFERS];
static void *bloom_device;
static UINT bloom_wide, bloom_high, bloom_failed, bloom_shown_much;
static float bloom_scale[2]; /* how much larger */
static UINT bloom_screen_at = 0xffffffffu; /* (frame_presented) the first buffer of what is drawn on the screen: the instruments */
static DWORD bloom_done;
static BOOL dx_on;                   /* dx11_gpu.c: the Direct3D 11 renderer draws the glow its own way */
static void dx_bloom_frame(UINT much); /* dx11_bloom.c */
static int bloom_emit_part = -1; /* (dx11_bloom.c) 0: the bake's lamps alone; 1: the rest alone (flat shapes, kept soft) */
/* A device draws to the surface it was made on: the two it is spread between have each their own. */
static IDirect3DDevice *bloom_on[2];
static IDirect3DViewport *bloom_view[2];
static DWORD bloom_mask[SHIP_SLOTS], bloom_masks_of; /* the pages of lamps, and of which level */
static DWORD bloom_copy[2], bloom_other[2]; /* the copy, and the other one, for each */
static const GUID bloom_hal_iid = {0x84e63de0, 0x46aa, 0x11cf, {0x81, 0x6f, 0x00, 0x00, 0xc0, 0x20, 0x15, 0x6e}};
static const GUID bloom_d3d_iid = {0x3bba0080, 0x2421, 0x11cf, {0xa3, 0x1a, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56}};
static UINT bloom_wanted(void) { /* a hundredth of it, 0: none */
    UINT slot = scene_current_track_slot();
    if (!refresh_race || !*(DWORD *)(game + 0x8c98c) || slot >= SCENE_TRACK_SLOTS) return 0;
    return (UINT)(light_clamp(scene_profiles[slot].rt_bloom, 0, 2.0f) * 100.0f + 0.5f);
}
static void bloom_state(BloomMake *m, DWORD state, DWORD value) { m->p[0] = 8; m->p[1] = 8; *(WORD *)(m->p + 2) = 1; *(DWORD *)(m->p + 4) = state; *(DWORD *)(m->p + 8) = value; m->p += 12; }
static void bloom_blend(BloomMake *m, DWORD source, DWORD there) { bloom_state(m, 27, source != 0); if (source) { bloom_state(m, 19, source); bloom_state(m, 20, there); } }
/* Corners in texels, of a page `size` square; colour in each channel 0..1. */
static void bloom_quad(BloomMake *m, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, float grey) {
    UINT a = m->n, c = (UINT)(light_clamp(grey, 0, 1) * 255.0f + 0.5f);
    for (UINT i = 0; i < 4; ++i, ++m->n) {
        float *o = m->v + m->n * 8u;
        o[0] = (i & 1 ? x1 : x0) - 0.5f; o[1] = (i & 2 ? y1 : y0) - 0.5f; o[2] = 0; o[3] = 1.0f;
        ((DWORD *)o)[4] = 0xff000000u | c << 16 | c << 8 | c; ((DWORD *)o)[5] = 0xff000000u; o[6] = i & 1 ? u1 : u0; o[7] = i & 2 ? v1 : v0;
    }
    m->p[0] = 3; m->p[1] = 8; *(WORD *)(m->p + 2) = 2; m->p += 4;
    static const BYTE corners[6] = {0, 1, 2, 1, 3, 2};
    for (UINT t = 0; t < 2; ++t, m->p += 8) { for (UINT k = 0; k < 3; ++k) ((WORD *)m->p)[k] = (WORD)(a + corners[t * 3 + k]); ((WORD *)m->p)[3] = 0x700; }
}
static void bloom_begin(BloomMake *m, BYTE *data, UINT room) {
    m->room = room;
    m->data = data; m->v = (float *)data; m->n = 0; m->p = m->start = data + room * 32u;
    m->p[0] = 9; m->p[1] = 16; *(WORD *)(m->p + 2) = 1; *(DWORD *)(m->p + 4) = D3DPROCESSVERTICES_COPY; *(DWORD *)(m->p + 8) = 0; *(DWORD *)(m->p + 12) = room; *(DWORD *)(m->p + 16) = 0;
    m->p += 20;
    static const DWORD states[][2] = {{7, 0}, {14, 0}, {22, 1}, {29, 0}, {4, 0}, {21, 2}, {17, 2}, {18, 2}, {3, 3}};
    for (UINT i = 0; i < sizeof(states) / sizeof(states[0]); ++i) bloom_state(m, states[i][0], states[i][1]);
}
static UINT bloom_end(BloomMake *m) {
    static const DWORD states[][2] = {{27, 0}, {19, 2}, {20, 2}, {7, 1}, {14, 1}, {3, 1}, {4, 1}}; /* as the game's begin */
    for (UINT i = 0; i < sizeof(states) / sizeof(states[0]); ++i) bloom_state(m, states[i][0], states[i][1]);
    *(DWORD *)m->p = 11; m->p += 4;
    *(DWORD *)(m->start + 12) = m->n;
    return (UINT)(m->p - m->data);
}
#define BLOOM_ENGINE 75.0f
/* One of the mask's triangles, or two: the part of it that is before the eye. view: it is not yet as the eye has it. */
static UINT bloom_triangle(BloomMake *m, const RtVec3 *p, const float *view, const float (*uv)[2], float px, float py, float wide, float high, float near_by, float level) {
    float at[3][5], out[4][5];
    UINT k, corners = 0, c = (UINT)(light_clamp(level, 0, 1) * 255.0f + 0.5f), first = m->n;
    for (k = 0; k < 3; ++k) { at[k][3] = uv ? uv[k][0] : 0; at[k][4] = uv ? uv[k][1] : 0; }
    for (k = 0; k < 3; ++k) for (UINT q = 0; q < 3; ++q) at[k][q] = view ? p[k].x * view[q] + p[k].y * view[4 + q] + p[k].z * view[8 + q] + view[12 + q] : rv3_at(p[k], q);
    for (k = 0; k < 3; ++k) {
        const float *a = at[k], *b = at[(k + 1u) % 3u];
        if (a[2] >= near_by) { for (UINT q = 0; q < 5; ++q) out[corners][q] = a[q]; ++corners; }
        if ((a[2] >= near_by) != (b[2] >= near_by)) { float t = (near_by - a[2]) / (b[2] - a[2]); for (UINT q = 0; q < 5; ++q) out[corners][q] = a[q] + (b[q] - a[q]) * t; ++corners; }
    }
    if (corners < 3) return 0;
    for (k = 0; k < corners; ++k, ++m->n) {
        float *o = m->v + m->n * 8u;
        o[0] = light_clamp(out[k][0] * px / out[k][2] + 0.5f * wide, -4000.0f, 4000.0f) - 0.5f; o[1] = light_clamp(0.5f * high - out[k][1] * py / out[k][2], -4000.0f, 4000.0f) - 0.5f; o[2] = 0; o[3] = near_by / out[k][2];
        ((DWORD *)o)[4] = 0xff000000u | c << 16 | c << 8 | c; ((DWORD *)o)[5] = 0xff000000u; o[6] = out[k][3]; o[7] = out[k][4];
    }
    for (k = 2; k < corners; ++k, m->p += 8) { ((WORD *)m->p)[0] = (WORD)first; ((WORD *)m->p)[1] = (WORD)(first + k - 1u); ((WORD *)m->p)[2] = (WORD)(first + k); ((WORD *)m->p)[3] = 0x700; }
    return corners - 2u;
}
/* What gives light, in the mask: each that is in view, where it is seen. */
static UINT bloom_shown_emits;
static void bloom_emits(BloomMake *m, float wide, float high) {
    const float *view = (const float *)(game + 0x8b210), *projection = (const float *)(game + 0x8b190);
    const BYTE *camera = refresh_camera();
    float cam[16], to[16];
    BYTE *list;
    UINT n;
    bloom_shown_emits = 0;
    if (!camera || !precise_transform(cam, camera, 0)) return;
    /* The bake's world, to the eye, to the page: its own heights are the game's, upside down. */
    for (UINT r = 0; r < 4; ++r) for (UINT c = 0; c < 3; ++c) {
        float x = cam[r * 4] * view[c] + cam[r * 4 + 1] * view[4 + c] + cam[r * 4 + 2] * view[8 + c] + (r == 3 ? view[12 + c] : 0);
        to[r * 4 + c] = r == 3 ? x : x * (r == 1 ? -1.0f : 1.0f) * (1.0f / 4096.0f);
    }
    /* (the eye's own measure is not the same across, down and ahead) */
    const float px = projection[0] * wide, py = projection[5] * high, wide_by = rt_fabs(view[0]) * (1.0f / 4096.0f), deep_by = rt_fabs(view[10]) * (1.0f / 4096.0f), near_by = 90.0f * deep_by;
    /* Page by page (the emits of one need not be together), then what has none. */
    for (UINT slot = 0; slot < SHIP_SLOTS + 1u; ++slot) {
        BOOL plain = slot == SHIP_SLOTS;
        if ((bloom_emit_part == 0 && plain) || (bloom_emit_part == 1 && !plain)) continue;
        if (!plain && (!lb_valid || !lb_lamp_wanted[slot] || !bloom_mask[slot])) continue;
        bloom_state(m, 1, plain ? 0 : bloom_mask[slot]);
        list = m->p; n = 0;
        m->p[0] = 3; m->p[1] = 8; m->p += 4;
    for (UINT i = 0; lb_valid && lb_emit && i < lb_emits && m->n + 4u <= m->room; ++i) {
        const LbEmit *e = lb_emit + i;
        if (e->slot != (plain ? 255u : slot)) continue;
        float size = e->size * wide_by, deep = e->size * deep_by, z = e->mid.x * to[2] + e->mid.y * to[6] + e->mid.z * to[10] + to[14];
        if (z < -deep || z > 16000.0f * deep_by) continue;
        float x = e->mid.x * to[0] + e->mid.y * to[4] + e->mid.z * to[8] + to[12], reach = z > near_by ? z : near_by;
        if ((rt_fabs(x) - size) * projection[0] > (reach + deep) * 0.5f) continue;
        float far_off = (1.0f - light_smoothstep(9000.0f * deep_by, 16000.0f * deep_by, z)) * light_smoothstep(0.3f, 1.2f, size * px / reach), level = e->level * far_off;
        if (e->screen) level *= screen_brightness(rt_ctx.prof); /* (a screen's glow is as bright as it is now: track_materials.c) */
        if (level < 0.02f) continue;
        RtVec3 at[3];
        for (UINT k = 0; k < 3; ++k) at[k] = rv3(e->p[k].x * to[0] + e->p[k].y * to[4] + e->p[k].z * to[8] + to[12], e->p[k].x * to[1] + e->p[k].y * to[5] + e->p[k].z * to[9] + to[13], e->p[k].x * to[2] + e->p[k].y * to[6] + e->p[k].z * to[10] + to[14]);
        n += bloom_triangle(m, at, 0, (const float (*)[2])e->uv, px, py, wide, high, near_by, level);
        ++bloom_shown_emits;
    }
    if (plain) { /* and what moves: the droid's, flames, sparks and trails, and the ships' engines */
    UINT nows = glow_nows > (LONG)GLOW_NOWS ? GLOW_NOWS : (UINT)glow_nows;
    for (UINT i = 0; i < nows && m->n + 4u <= m->room; ++i) n += bloom_triangle(m, glow_now[i].p, view, 0, px, py, wide, high, near_by, glow_now[i].level);
    bloom_shown_emits += nows;
    for (int ship = 0; ship < 15 && m->n + 8u <= m->room; ++ship) {
        float level = glow_ship_valid[ship] && glow_ship_frame[ship] == refresh_frame ? ship_exhaust_level(ship) : 0;
        if (level < 0.05f) continue;
        const float *g = glow_ship_matrix[ship];
        RtVec3 at[4], tri[3];
        for (UINT k = 0; k < 4; ++k) {
            float x = (k == 0 ? -BLOOM_ENGINE : k == 1 ? BLOOM_ENGINE : 0) / 4096.0f, y = (-(15.0f + glow_up_offset) + (k == 2 ? -BLOOM_ENGINE : k == 3 ? BLOOM_ENGINE : 0)) / 4096.0f, z = -(420.0f + glow_aft_offset) / 4096.0f;
            at[k] = rv3(x * g[0] + y * g[4] + z * g[8] + g[12], x * g[1] + y * g[5] + z * g[9] + g[13], x * g[2] + y * g[6] + z * g[10] + g[14]);
        }
        tri[0] = at[0]; tri[1] = at[2]; tri[2] = at[1]; n += bloom_triangle(m, tri, view, 0, px, py, wide, high, near_by, light_clamp(level, 0, 1));
        tri[0] = at[0]; tri[1] = at[1]; tri[2] = at[3]; n += bloom_triangle(m, tri, view, 0, px, py, wide, high, near_by, light_clamp(level, 0, 1));
    }
    }
        if (n) *(WORD *)(list + 2) = (WORD)n; else m->p = list;
    }
}
/* One of the buffers, for the sizes there are. */
static void bloom_fill(BloomMake *m, UINT which, float wide, float high, float much) {
    float u = wide / (float)BLOOM_PAGE, v = high / (float)BLOOM_PAGE, cu = (float)(bloom_wide / BLOOM_COPY) / 256.0f, cv = (float)(bloom_high / BLOOM_COPY) / 256.0f;
    switch (which) {
    case BLOOM_EMITS:
        bloom_state(m, 1, 0); bloom_blend(m, 0, 0); bloom_quad(m, 0, 0, wide, high, 0, 0, 0, 0, 0);
        bloom_blend(m, 2, 4);
        bloom_emits(m, wide, high);
        return;
    case BLOOM_KEPT: /* the mask, times the picture: so each in its own colour */
        bloom_state(m, 1, bloom_copy[0]);
        bloom_blend(m, 9, 1); bloom_quad(m, 0, 0, wide, high, 0, 0, cu, cv, 1);
        return;
    case BLOOM_SOFT: /* twice as much, and never over */
        bloom_state(m, 1, bloom_other[bloom_to[which]]);
        bloom_blend(m, 0, 0); bloom_quad(m, 0, 0, wide, high, 0, 0, u, v, 1);
        bloom_blend(m, 2, 4); bloom_quad(m, 0, 0, wide, high, 0, 0, u, v, 1);
        return;
    case BLOOM_SHOWN: /* over the picture */
        bloom_state(m, 1, bloom_page[3].handle); bloom_blend(m, 2, 4); /* ONE, INVSRCCOLOR */
        bloom_quad(m, 0, 0, (float)bloom_wide, (float)bloom_high, 0, 0, u, v, much);
        return;
    default: break;
    }
    static const float at[3] = {0, 1.65f, 3.85f}, weight[3] = {0.227027f, 0.316216f, 0.070270f};
    UINT across = which == BLOOM_ACROSS;
    float step = 1.0f / (float)BLOOM_PAGE, ax = across ? step / bloom_scale[0] : 0, ay = across ? 0 : step / bloom_scale[1];
    bloom_state(m, 1, bloom_other[bloom_to[which]]);
    for (UINT i = 0; i < 5; ++i) {
        float o = i ? at[(i + 1u) / 2u] * (i & 1 ? 1.0f : -1.0f) : 0;
        if (!i) bloom_blend(m, 0, 0); else if (i == 1) bloom_blend(m, 2, 2);
        bloom_quad(m, 0, 0, wide, high, ax * o, ay * o, u + ax * o, v + ay * o, weight[(i + 1u) / 2u]);
    }
}
static BOOL bloom_make(IDirect3DDevice *device, UINT which, float wide, float high, float much) {
    UINT room = which == BLOOM_EMITS ? BLOOM_POINTS : BLOOM_QUADS * 4u;
    if (!bloom_buffer[which]) {
        D3DEXECUTEBUFFERDESC make = {0};
        make.dwSize = sizeof(make); make.dwFlags = D3DDEB_BUFSIZE | D3DDEB_CAPS; make.dwCaps = D3DDEBCAPS_SYSTEMMEMORY; make.dwBufferSize = room * (32u + 12u) + 4096u;
        if (device->lpVtbl->CreateExecuteBuffer(device, &make, &bloom_buffer[which], 0) < 0) { bloom_buffer[which] = 0; return FALSE; }
    }
    D3DEXECUTEBUFFERDESC l = {0};
    l.dwSize = sizeof(l);
    if (bloom_buffer[which]->lpVtbl->Lock(bloom_buffer[which], &l) < 0) return FALSE;
    UINT length = 0, at = 0, used = 0;
    if (l.lpData) {
        BloomMake m;
        bloom_begin(&m, (BYTE *)l.lpData, room);
        bloom_fill(&m, which, wide, high, much);
        length = bloom_end(&m); at = (UINT)(m.start - m.data); used = m.n;
    }
    bloom_buffer[which]->lpVtbl->Unlock(bloom_buffer[which]);
    D3DEXECUTEDATA data = {0};
    data.dwSize = sizeof(data); data.dwVertexCount = used; data.dwInstructionOffset = at; data.dwInstructionLength = length - at;
    return length && bloom_buffer[which]->lpVtbl->SetExecuteData(bloom_buffer[which], &data) >= 0;
}
static BOOL bloom_surface(UINT which, UINT size, DWORD caps) {
    IDirectDraw *dd = *(IDirectDraw **)(game + 0xc8b50);
    IDirect3DDevice *device = *(IDirect3DDevice **)(game + 0xc8d10);
    DDSURFACEDESC desc = {0};
    desc.dwSize = sizeof(desc);
    if (!dd || !device) return FALSE;
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = desc.dwHeight = size;
    desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | caps;
    DDPIXELFORMAT *format = &desc.ddpfPixelFormat;
    format->dwSize = sizeof(*format); format->dwFlags = DDPF_RGB; format->dwRGBBitCount = 32;
    format->dwRBitMask = 0xff0000; format->dwGBitMask = 0xff00; format->dwBBitMask = 0xff;
    UiHdPage *p = bloom_page + which;
    HRESULT hr = dd->lpVtbl->CreateSurface(dd, &desc, &p->surface, 0);
    if (hr >= 0 && p->surface) hr = p->surface->lpVtbl->QueryInterface(p->surface, &ui_hd_texture_iid, (void **)&p->texture);
    if (hr >= 0 && p->texture) hr = p->texture->lpVtbl->GetHandle(p->texture, device, &p->handle);
    if (hr < 0 || !p->handle) { wo_render_event("bloom_surface_error", (DWORD)hr); ui_hd_release(p); return FALSE; }
    p->width = size;
    return TRUE;
}
static void bloom_forget(void) {
    BOOL there = bloom_device == *(void **)(game + 0xc8d10); /* (or they went with theirs) */
    for (UINT i = 0; i < BLOOM_BUFFERS; ++i) { if (bloom_buffer[i] && there) bloom_buffer[i]->lpVtbl->Release(bloom_buffer[i]); bloom_buffer[i] = 0; }
    for (UINT i = 0; i < 2; ++i) {
        if (there) {
            if (bloom_on[i] && bloom_view[i]) bloom_on[i]->lpVtbl->DeleteViewport(bloom_on[i], bloom_view[i]);
            if (bloom_view[i]) bloom_view[i]->lpVtbl->Release(bloom_view[i]);
            if (bloom_on[i]) bloom_on[i]->lpVtbl->Release(bloom_on[i]);
        }
        bloom_on[i] = 0; bloom_view[i] = 0;
    }
    for (UINT i = 0; i < 4; ++i) ui_hd_release(bloom_page + i);
    bloom_device = 0; bloom_shown_much = 0; bloom_masks_of = 0;
}
static BOOL bloom_devices(UINT wide, UINT high) {
    IDirectDraw *dd = *(IDirectDraw **)(game + 0xc8b50);
    IDirect3D *d3d = 0;
    HRESULT hr = dd->lpVtbl->QueryInterface(dd, &bloom_d3d_iid, (void **)&d3d);
    for (UINT i = 0; hr >= 0 && i < 2; ++i) {
        D3DVIEWPORT v = {0};
        v.dwSize = sizeof(v); v.dwWidth = wide; v.dwHeight = high; v.dvScaleX = (float)wide * 0.5f; v.dvScaleY = (float)high * 0.5f; v.dvMaxX = v.dvMaxY = 1.0f; v.dvMaxZ = 1.0f;
        hr = bloom_page[2 + i].surface->lpVtbl->QueryInterface(bloom_page[2 + i].surface, &bloom_hal_iid, (void **)&bloom_on[i]);
        if (hr >= 0 && bloom_on[i]) hr = d3d->lpVtbl->CreateViewport(d3d, &bloom_view[i], 0);
        if (hr >= 0 && bloom_view[i]) hr = bloom_on[i]->lpVtbl->AddViewport(bloom_on[i], bloom_view[i]);
        if (hr >= 0) hr = bloom_view[i]->lpVtbl->SetViewport(bloom_view[i], &v);
    }
    for (UINT i = 0; hr >= 0 && i < 2; ++i) {
        hr = bloom_page[0].texture->lpVtbl->GetHandle(bloom_page[0].texture, bloom_on[i], bloom_copy + i);
        if (hr >= 0) hr = bloom_page[3 - i].texture->lpVtbl->GetHandle(bloom_page[3 - i].texture, bloom_on[i], bloom_other + i);
    }
    if (d3d) d3d->lpVtbl->Release(d3d);
    if (hr < 0) wo_render_event("bloom_device_error", (DWORD)hr);
    return hr >= 0;
}
static BOOL bloom_prepare(IDirect3DDevice *device, UINT wide, UINT high) {
    if (bloom_device == device && bloom_wide == wide && bloom_high == high && bloom_page[3].handle) return TRUE;
    if (bloom_failed > 2 || wide < 256 || high < 256 || wide * 2u > 2048u || high * 2u > 2048u) return FALSE;
    bloom_forget();
    bloom_device = device; bloom_wide = wide; bloom_high = high;
    bloom_scale[0] = light_clamp((float)GetSystemMetrics(0) / (float)wide, 1.0f, 16.0f); bloom_scale[1] = light_clamp((float)GetSystemMetrics(1) / (float)high, 1.0f, 16.0f);
    BOOL ok = bloom_surface(0, 256, DDSCAPS_3DDEVICE) && bloom_surface(2, BLOOM_PAGE, DDSCAPS_3DDEVICE) && bloom_surface(3, BLOOM_PAGE, DDSCAPS_3DDEVICE);
    ok = ok && bloom_devices(wide / BLOOM_PER, high / BLOOM_PER);
    for (UINT i = 0; ok && i < BLOOM_SHOWN; ++i) if (i != BLOOM_EMITS) ok = bloom_make(bloom_on[bloom_to[i]], i, (float)(wide / BLOOM_PER), (float)(high / BLOOM_PER), 1);
    if (!ok) { ++bloom_failed; bloom_forget(); wo_render_event("bloom_failed", bloom_failed); }
    else wo_render_event("bloom_made", wide / BLOOM_PER);
    return ok;
}
/* In a frame's scene, when its world is drawn: before its instruments. */
static void bloom_frame(IDirect3DDevice *device, IDirect3DViewport *viewport) {
    IDirectDrawSurface *target = *(IDirectDrawSurface **)(game + 0xabd24);
    UINT wide = puddle_full.dwWidth, high = puddle_full.dwHeight, much = bloom_wanted();
    if (!much || bloom_done == present_serial + 1u) return;
    bloom_done = present_serial + 1u;
    if (dx_on) { dx_bloom_frame(much); return; }
    if (!target || !device || !viewport || !bloom_prepare(device, wide, high)) return;
    float pw = (float)(wide / BLOOM_PER), ph = (float)(high / BLOOM_PER);
    if (bloom_shown_much != much) { if (!bloom_make(device, BLOOM_SHOWN, pw, ph, (float)much * 0.01f)) return; bloom_shown_much = much; }
    if (bloom_masks_of != lb_lamp_serial + 1u) {
        bloom_masks_of = lb_lamp_serial + 1u;
        for (UINT i = 0; i < SHIP_SLOTS; ++i) if (!lb_lamp_page[i].texture || lb_lamp_page[i].texture->lpVtbl->GetHandle(lb_lamp_page[i].texture, bloom_on[0], bloom_mask + i) < 0) bloom_mask[i] = 0;
    }
    if (!bloom_make(bloom_on[0], BLOOM_EMITS, pw, ph, 1)) return;
    RECT whole = {0, 0, (LONG)wide, (LONG)high}, small = {0, 0, (LONG)(wide / BLOOM_COPY), (LONG)(high / BLOOM_COPY)};
    HRESULT hr = device->lpVtbl->EndScene(device);
    if (hr < 0) return;
    hr = bloom_page[0].surface->lpVtbl->Blt(bloom_page[0].surface, &small, target, &whole, DDBLT_WAIT, 0);
    for (UINT i = 0; hr >= 0 && i < BLOOM_SHOWN; ++i) {
        UINT to = bloom_to[i];
        IDirect3DDevice *on = bloom_on[to];
        hr = on->lpVtbl->BeginScene(on);
        if (hr < 0) break;
        hr = on->lpVtbl->Execute(on, bloom_buffer[i], bloom_view[to], D3DEXECUTE_UNCLIPPED);
        if (hr >= 0 && i + 1u < BLOOM_SHOWN && bloom_to[i + 1u] == to) { ++i; hr = on->lpVtbl->Execute(on, bloom_buffer[i], bloom_view[to], D3DEXECUTE_UNCLIPPED); }
        on->lpVtbl->EndScene(on);
    }
    device->lpVtbl->BeginScene(device);
    if (hr >= 0) device->lpVtbl->Execute(device, bloom_buffer[BLOOM_SHOWN], viewport, D3DEXECUTE_UNCLIPPED);
    else { ++bloom_failed; wo_render_event("bloom_error", (DWORD)hr); if (hr == DDERR_SURFACELOST) bloom_forget(); }
    { static DWORD told; if (told != present_serial / 400u) { told = present_serial / 400u; wo_render_event("bloom_probe_emits", bloom_shown_emits); } } /*PROBE*/
}
