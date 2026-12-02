/* What the coloured-metal ships (ship_metal.c) are drawn with: a metal page for
 * each page holding ship paint, the sky their canopies
 * mirror, and the average colours of the track's own pages that their hulls
 * pick up. All made while the game loads, from the player's own pages. */
#define SHIP_SLOTS 32u
typedef struct ShipPageSource { char name[64]; UINT page, pages; BOOL known; } ShipPageSource;
static ShipPageSource ship_page_source[SHIP_SLOTS];
static UiHdPage ship_metal_pages[SHIP_SLOTS], ship_sky_page, ship_icon_page, ship_studio_page;
static void *ship_sky_device;

/* Where each picture of COMMON/TERRY.CMP (the five ships' paint) lies on
 * menuhf.tga. The canopies are five of them. */
typedef struct ShipPaint { BYTE id, page, x, y, w, h; } ShipPaint;
static const ShipPaint ship_paint[] = {
    {0,3,0,0,64,96},{1,2,96,120,32,64},{2,2,128,224,48,24},{3,2,80,80,56,40},{4,2,136,80,56,40},
    {5,3,48,192,56,40},{6,2,40,80,40,40},{7,3,24,192,24,48},{8,2,0,0,80,40},{9,2,240,40,16,40},
    {10,2,0,80,40,40},{11,3,104,192,24,48},{12,3,0,192,24,48},{13,2,80,0,80,40},{14,3,64,16,40,32},
    {15,2,240,0,16,40},{16,2,240,80,16,16},{17,2,0,40,80,40},{18,2,240,96,16,80},{19,2,184,120,32,16},
    {20,2,80,40,80,40},{21,3,64,0,40,16},{22,2,40,184,40,24},{23,3,32,96,32,32},{24,2,0,120,32,64},
    {25,2,152,120,32,16},{26,3,0,96,32,32},{27,2,184,176,72,48},{28,2,64,120,32,64},{29,2,40,208,40,16},
    {30,2,160,40,80,40},{31,2,80,208,40,16},{32,2,192,80,48,40},{33,2,80,184,40,24},{34,3,104,0,24,40},
    {35,3,0,160,64,32},{36,2,216,120,24,40},{37,2,120,192,64,32},{38,2,32,120,32,64},{39,2,160,0,80,40},
    {40,2,152,168,32,16},{41,3,0,128,56,32},{42,2,152,136,32,32},{43,2,176,224,24,24},{44,2,216,160,24,16},
    {45,3,64,144,56,48},{47,3,64,104,56,40},{48,2,0,184,40,16},{49,3,64,64,16,40},{50,3,96,64,16,40},
    {51,2,0,200,40,24},{52,2,128,120,24,72},{53,3,64,48,40,16},{54,2,184,136,32,32},{55,3,80,64,16,40}};
#define SHIP_PAINTS (sizeof(ship_paint) / sizeof(ship_paint[0]))
static BOOL ship_paint_canopy(UINT id) { return id == 1 || id == 24 || id == 28 || id == 38 || id == 52; }
static BOOL ship_paint_panel(UINT id) { return id == 8 || id == 13 || id == 17 || id == 18 || id == 20 || id == 30 || id == 39; }
static BOOL ship_paint_sheet(const char *filename, UINT page) {
    return startup_name(filename, "menuhf.tga") && (page == 2 || page == 3);
}
/* The menus' mouse, keyboard and joystick. */
static BOOL ship_icon_sheet(const char *filename) { return startup_name(filename, "menukey.tga"); }
static const ShipPaint *ship_paint_at(UINT page, float u, float v) {
    for (UINT i = 0; i < SHIP_PAINTS; ++i) {
        const ShipPaint *p = ship_paint + i;
        float x = u * 256.0f, y = v * 256.0f;
        if (p->page == page && x >= (float)p->x && x <= (float)(p->x + p->w) && y >= (float)p->y && y <= (float)(p->y + p->h)) return p;
    }
    return 0;
}

/* --- Linear light --- */
static float ship_linear[256];
static BYTE ship_encoded[4097];
static float ship_lifted[256], track_lifted[256]; /* how far paint is lifted to metal, by its brightest channel */
static void ship_tables(void) {
    if (ship_linear[255] > 0) return;
    for (UINT i = 0; i < 256; ++i) ship_linear[i] = light_pow((float)i / 255.0f, 2.2f);
    for (UINT i = 0; i < 256; ++i) { ship_lifted[i] = light_pow(ship_linear[i], 0.92f) * 1.18f; track_lifted[i] = light_pow(ship_linear[i], 0.98f) * 1.08f; }
    for (UINT i = 0; i <= 4096; ++i) ship_encoded[i] = (BYTE)(light_pow((float)i / 4096.0f, 1.0f / 2.2f) * 255.0f + 0.5f);
}
static BYTE ship_encode(float x) { return ship_encoded[(UINT)(light_clamp(x, 0, 1) * 4096.0f + 0.5f)]; }

/* --- Uploading with mipmaps: brushed grain is finer than a distant hull's pixels --- */
static const GUID ship_texture_iid = {0x2cdcd9e0,0x25a0,0x11cf,{0xa3,0x1a,0x00,0xaa,0x00,0xb9,0x33,0x56}};
/* apart: its alpha is a picture of its own, not its colour's coverage */
static BOOL ship_upload_as(BYTE *pixels, UINT width, UINT levels, UiHdPage *page, BOOL apart) {
    IDirectDraw *dd = *(IDirectDraw **)(game + 0xc8b50);
    IDirect3DDevice *device = *(IDirect3DDevice **)(game + 0xc8d10);
    ui_hd_release(page);
    if (!dd || !device || !pixels) return FALSE;
    DDSURFACEDESC desc = {0};
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT | DDSD_MIPMAPCOUNT;
    desc.dwWidth = desc.dwHeight = width;
    desc.dwMipMapCount = levels;
    desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_MIPMAP | DDSCAPS_COMPLEX;
    DDPIXELFORMAT *format = &desc.ddpfPixelFormat;
    format->dwSize = sizeof(*format);
    format->dwFlags = DDPF_RGB | DDPF_ALPHAPIXELS;
    format->dwRGBBitCount = 32;
    format->dwRBitMask = 0xff0000; format->dwGBitMask = 0xff00; format->dwBBitMask = 0xff; format->dwRGBAlphaBitMask = 0xff000000;
    HRESULT hr = dd->lpVtbl->CreateSurface(dd, &desc, &page->surface, 0);
    IDirectDrawSurface *level = page->surface;
    for (UINT l = 0, w = width; hr >= 0 && level && l < levels; ++l, w /= 2) {
        DDSURFACEDESC lock = {0};
        lock.dwSize = sizeof(lock);
        hr = level->lpVtbl->Lock(level, 0, &lock, DDLOCK_WAIT | DDLOCK_WRITEONLY, 0);
        if (hr >= 0) {
            BOOL ok = lock.lpSurface && lock.lPitch >= (LONG)w * 4;
            for (UINT y = 0; ok && y < w; ++y) copy((BYTE *)lock.lpSurface + y * lock.lPitch, pixels + y * w * 4, w * 4);
            hr = level->lpVtbl->Unlock(level, 0);
            if (!ok) hr = E_FAIL;
        }
        /* Halve in place for the next level; colour counts by its coverage. */
        for (UINT y = 0; y < w / 2; ++y) for (UINT x = 0; x < w / 2; ++x) {
            UINT sum[3] = {0, 0, 0}, a = 0, all = 0;
            for (UINT k = 0; k < 4; ++k) {
                const BYTE *c = pixels + ((y * 2 + (k >> 1)) * w + x * 2 + (k & 1)) * 4;
                UINT share = apart ? 1u : c[3];
                a += c[3]; all += share;
                for (UINT i = 0; i < 3; ++i) sum[i] += (UINT)c[i] * share;
            }
            BYTE *d = pixels + (y * (w / 2) + x) * 4;
            for (UINT i = 0; i < 3; ++i) d[i] = all ? (BYTE)((sum[i] + all / 2) / all) : 0;
            d[3] = (BYTE)((a + 2) / 4);
        }
        IDirectDrawSurface *next = 0;
        if (l + 1 < levels && hr >= 0) {
            DDSCAPS caps = {DDSCAPS_TEXTURE | DDSCAPS_MIPMAP};
            hr = level->lpVtbl->GetAttachedSurface(level, &caps, &next);
        }
        if (level != page->surface) level->lpVtbl->Release(level);
        level = next;
    }
    if (level && level != page->surface) level->lpVtbl->Release(level);
    if (hr >= 0) hr = page->surface->lpVtbl->QueryInterface(page->surface, &ship_texture_iid, (void **)&page->texture);
    if (hr >= 0 && page->texture) hr = page->texture->lpVtbl->GetHandle(page->texture, device, &page->handle);
    if (hr < 0 || !page->handle) { wo_render_event("ship_metal_upload_error", (DWORD)hr); ui_hd_release(page); return FALSE; }
    page->width = width;
    warm_made(page->handle);
    return TRUE;
}
static BOOL ship_upload(BYTE *pixels, UINT width, UINT levels, UiHdPage *page) { return ship_upload_as(pixels, width, levels, page, FALSE); }

/* --- Metal pages --- */
static float ship_noise(int x, int y) { return (float)(rt_hash((DWORD)x * 374761393u + (DWORD)y * 668265263u) & 1023u) * (1.0f / 1023.0f); }
/* Blasted metal: fine grit and a faint, wide mottle, about 1. Nothing with a
 * direction: streaks in the colour read as straw or wood, not as metal. */
static float ship_smooth_noise(int x, int y, int size) {
    int cx = x / size, cy = y / size;
    float fx = (float)(x - cx * size) / (float)size, fy = (float)(y - cy * size) / (float)size;
    fx = fx * fx * (3.0f - 2.0f * fx); fy = fy * fy * (3.0f - 2.0f * fy);
    float a = ship_noise(cx, cy), b = ship_noise(cx + 1, cy), c = ship_noise(cx, cy + 1), d = ship_noise(cx + 1, cy + 1);
    return (a + (b - a) * fx) * (1.0f - fy) + (c + (d - c) * fx) * fy;
}
static float ship_grit(int x, int y) {
    return 1.0f + (ship_noise(x, y) - 0.5f) * 0.07f + (ship_smooth_noise(x, y, 3) - 0.5f) * 0.06f +
           (ship_smooth_noise(x + 513, y + 77, 41) - 0.5f) * 0.13f;
}
/* How much of a canopy texel is glass. The paint shows it as light panes on a
 * dark or coloured frame (Piranha's as a blue pane in an orange one). */
static float ship_canopy_glass(UINT id, const BYTE *bgr) {
    float b = (float)bgr[0] / 255.0f, g = (float)bgr[1] / 255.0f, r = (float)bgr[2] / 255.0f;
    float hi = r > g ? r : g, lo = r < g ? r : g;
    if (b > hi) hi = b;
    if (b < lo) lo = b;
    float s = hi > 0.004f ? 1.0f - lo / hi : 0;
    if (id == 52) return light_smoothstep(0.16f, 0.26f, b) * light_smoothstep(1.15f, 1.5f, r > 0.004f ? b / r : 9.0f);
    if (id == 28) return light_smoothstep(0.36f, 0.50f, hi) * (1.0f - light_smoothstep(0.36f, 0.50f, s));
    return light_smoothstep(0.36f, 0.50f, hi) * (1.0f - light_smoothstep(0.66f, 0.80f, s));
}
static UiHdPage ship_glass_pages[SHIP_SLOTS];
static int ship_texture_slot(DWORD texture) {
    if (texture) for (UINT i = 0; i < SHIP_SLOTS; ++i)
        if (((const DWORD *)(game + 0xc7910))[i] == texture) return (int)i;
    return -1;
}
static DWORD ship_glass_handle(DWORD texture) { int s = ship_texture_slot(texture); return s < 0 ? 0 : ship_glass_pages[s].handle; }
static UiHdPage ship_relief_pages[SHIP_SLOTS];
static DWORD ship_relief_handle(DWORD texture) { int s = ship_texture_slot(texture); return s < 0 ? 0 : ship_relief_pages[s].handle; }
static BOOL ship_relief_ready(UINT slot) { return slot < SHIP_SLOTS && ship_relief_pages[slot].handle != 0; }
static BOOL ship_glass_ready(UINT slot) { return slot < SHIP_SLOTS && ship_glass_pages[slot].handle != 0; }
/* White where a pane is, black elsewhere, at the sheet's native size. */
static void ship_glass_build(UINT slot, const BYTE *glass, UINT width) {
    UINT k = width / 256u;
    BYTE *mask = VirtualAlloc(0, 256 * 256 * 4, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!mask) return;
    for (UINT y = 0; y < 256; ++y) for (UINT x = 0; x < 256; ++x) {
        UINT sum = 0;
        for (UINT j = 0; j < k; ++j) for (UINT i = 0; i < k; ++i) sum += glass[(y * k + j) * width + x * k + i];
        BYTE *m = mask + (y * 256 + x) * 4;
        m[0] = m[1] = m[2] = (BYTE)(sum / (k * k));
        m[3] = 255;
    }
    if (!ship_upload(mask, 256, 1, ship_glass_pages + slot)) wo_render_event("ship_glass_error", slot);
    VirtualFree(mask, 0, MEM_RELEASE);
}
/* A page being made: what its rows need. */
typedef struct ShipBuild { const BYTE *pixels; BYTE *metal, *glass; UINT page, width; } ShipBuild;
static BYTE ship_paint_cell[32][32]; /* of 8 x 8 native texels: paint + 1 */
static float ship_panels[SHIP_PAINTS]; /* a plain panel's average lift; 0: not one */
static void ship_pane_row(UINT y_at, void *arg) {
    const ShipBuild *b = (const ShipBuild *)arg;
    int k = (int)(b->width / 256), y = (int)y_at;
    for (UINT i = 0; i < SHIP_PAINTS; ++i) {
        const ShipPaint *p = ship_paint + i;
        if (p->page != b->page || !ship_paint_canopy(p->id)) continue;
        int x0 = p->x * k, y0 = p->y * k, x1 = x0 + p->w * k, y1 = y0 + p->h * k;
        if (y < y0 || y >= y1) continue;
        for (int x = x0; x < x1; ++x) {
            float sum = 0, n = 0;
            for (int dy = -k; dy <= k; ++dy) for (int dx = -k; dx <= k; ++dx) {
                int sx = x + dx, sy = y + dy;
                if (sx < x0 || sy < y0 || sx >= x1 || sy >= y1) continue;
                sum += ship_canopy_glass(p->id, b->pixels + (sy * (int)b->width + sx) * 4);
                n += 1;
            }
            b->glass[y * (int)b->width + x] = (BYTE)(light_smoothstep(0.35f, 0.62f, sum / n) * 255.0f + 0.5f);
        }
    }
}
static void ship_metal_row(UINT row, void *arg) {
    const ShipBuild *b = (const ShipBuild *)arg;
    int k = (int)(b->width / 256);
    for (UINT column = 0; column < 32; ++column) {
        static const ShipPaint unknown = {0, 0, 0, 0, 0, 0};
        const ShipPaint *p = ship_paint_cell[row][column] ? ship_paint + ship_paint_cell[row][column] - 1 : &unknown;
        BOOL canopy = p != &unknown && ship_paint_canopy(p->id);
        float panel = p != &unknown ? ship_panels[p - ship_paint] : 0;
        int x0 = p->x * k, y0 = p->y * k, x1 = x0 + p->w * k, y1 = y0 + p->h * k;
        for (int y = (int)row * 8 * k; y < (int)(row + 1) * 8 * k; ++y) for (int x = (int)column * 8 * k; x < (int)(column + 1) * 8 * k; ++x) {
            const BYTE *src = b->pixels + (y * (int)b->width + x) * 4;
            float c[3], hi = 0;
            BYTE top = 0;
            for (UINT q = 0; q < 3; ++q) {
                c[q] = ship_linear[src[2 - q]];
                if (c[q] > hi) { hi = c[q]; top = src[2 - q]; }
            }
            /* There is no map of what is bare and what is not: the paint says it. What
             * is painted bright reflects, what is painted dark hardly does. */
            float lift = ship_lifted[top];
            /* Plain panels: their scribbled shading reads as bark, so most of it goes. */
            if (panel > 0) lift = panel + (lift - panel) * 0.30f;
            float steel = lift * 0.9f;
            if (lift > 0.96f) lift = 0.96f;
            if (steel > 0.36f) steel = 0.36f;
            float g = ship_grit(x, y);
            float pane = canopy ? (float)b->glass[y * (int)b->width + x] / 255.0f : 0, ring = 0;
            if (canopy && pane < 1) for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) {
                int sx = x + dx * k / 2, sy = y + dy * k / 2;
                if (sx < x0 || sy < y0 || sx >= x1 || sy >= y1) continue;
                float near_pane = (float)b->glass[sy * (int)b->width + sx] / 255.0f;
                if (near_pane > ring) ring = near_pane;
            }
            BYTE *m = b->metal + (y * (int)b->width + x) * 4;
            for (UINT q = 0; q < 3; ++q) {
                /* The metal itself carries the paint's colour. */
                /* All of it: grey let in here, in linear light, is most of a colour gone. */
                float a = hi > 0 ? lift * (c[q] / hi) : 0;
                a += (steel * (q == 2 ? 1.06f : 1.0f) - a) * 0.012f;
                if (ring > 0) a += (0.11f * (q == 2 ? 1.06f : 1.0f) - a) * ring * 0.85f; /* the canopy's steel frame */
                float soft = a * g;
                /* The panes stay the painted glass, a little deeper so the sky on them shows. */
                float tint = q == 0 ? 0.34f : (q == 1 ? 0.42f : 0.54f);
                if (canopy && p->id == 52) tint *= 2.6f; /* Piranha's pane is painted dark */
                soft += (c[q] * tint + (p->id == 52 ? 0.05f : 0.0f) - soft) * pane;
                m[2 - q] = ship_encode(soft);
            }
            m[3] = 255; /* a hull has no holes: the sheet's black is paint here */
        }
    }
}
/* --- Relief --- how high a hull is at each texel of its paint. Nobody made a map of that;
 * the paint says it: thin dark lines are the joints between panels, thin light ones stand
 * up. Between them it is flat but for a fine grit, as blasted metal has, which is seen where
 * light glances off it, and nowhere else. */
#define RELIEF_SIZE 512u
#define RELIEF_THIN 3  /* texels each way: what is wider is no line */
typedef struct ShipRelief { const BYTE *pixels; UINT width, page; float *in, *out; int sign, along; BYTE *done; const float *tall, *deep; } ShipRelief;
static void relief_tone_row(UINT y, void *arg) {
    const ShipRelief *r = (const ShipRelief *)arg;
    UINT k = r->width / RELIEF_SIZE;
    for (UINT x = 0; x < RELIEF_SIZE; ++x) {
        UINT sum = 0;
        for (UINT j = 0; j < k; ++j) for (UINT i = 0; i < k; ++i) {
            const BYTE *c = r->pixels + ((y * k + j) * r->width + x * k + i) * 4u;
            BYTE top = c[0] > c[1] ? c[0] : c[1];
            sum += (UINT)(c[2] > top ? c[2] : top) + (2u * c[1] + c[2] + c[0]) / 4u;
        }
        r->out[y * RELIEF_SIZE + x] = (float)sum / (510.0f * (float)(k * k));
    }
}
/* The most (sign 1) or the least (-1) of those beside it, along or down the page. */
static void relief_spread_row(UINT y, void *arg) {
    const ShipRelief *r = (const ShipRelief *)arg;
    float s = (float)r->sign;
    for (int x = 0; x < (int)RELIEF_SIZE; ++x) {
        float most = -2.0f;
        for (int k = -RELIEF_THIN; k <= RELIEF_THIN; ++k) {
            int i = x + (r->along ? k : 0), j = (int)y + (r->along ? 0 : k);
            if (i < 0 || j < 0 || i >= (int)RELIEF_SIZE || j >= (int)RELIEF_SIZE) continue;
            float v = s * r->in[j * (int)RELIEF_SIZE + i];
            if (v > most) most = v;
        }
        r->out[y * RELIEF_SIZE + (UINT)x] = s * most;
    }
}
static void relief_spread(const float *in, float *out, float *by, int sign) {
    ShipRelief r = {0};
    r.sign = sign; r.in = (float *)in; r.out = by; r.along = 1;
    work_run(relief_spread_row, &r, RELIEF_SIZE, 16);
    r.in = by; r.out = out; r.along = 0;
    work_run(relief_spread_row, &r, RELIEF_SIZE, 16);
}
#ifndef RELIEF_GRIT
#define RELIEF_GRIT 0.16f
#endif
static float relief_grit(int x, int y) { /* a texel or two: anything broader reads as hide */
    return RELIEF_GRIT * (0.60f * (ship_noise(x + 907, y + 211) - 0.5f) + 0.40f * (ship_smooth_noise(x + 19, y + 601, 2) - 0.5f));
}
static float relief_height(const float *tone, const float *tall, const float *deep, int x, int y) {
    UINT at = (UINT)y * RELIEF_SIZE + (UINT)x;
    /* By how much of the paint round it: a joint is as deep in black as in white. */
    float cut = (deep[at] - tone[at]) / (deep[at] + 0.10f), up = (tone[at] - tall[at]) / (tone[at] + 0.10f);
    cut = cut / (1.0f + 1.2f * cut); up = up / (1.0f + 1.6f * up);
    /* Painted panels are smooth: what is no line, but a stain or the painter's hand, is not cut. */
    cut = cut > 0.10f ? cut - 0.10f : 0; up = up > 0.14f ? up - 0.14f : 0;
    return 0.5f - 1.75f * cut + 0.60f * up;
}
static void relief_write_row(UINT y_at, void *arg) {
    const ShipRelief *r = (const ShipRelief *)arg;
    int y = (int)y_at, most = (int)RELIEF_SIZE - 1;
    for (int x = 0; x < (int)RELIEF_SIZE; ++x) {
        float sum = 0, all = 0;
        for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
            int sx = x + i < 0 ? 0 : (x + i > most ? most : x + i), sy = y + j < 0 ? 0 : (y + j > most ? most : y + j);
            float w = (i ? 1.0f : 2.0f) * (j ? 1.0f : 2.0f);
            sum += w * relief_height(r->in, r->tall, r->deep, sx, sy); all += w;
        }
        const ShipPaint *p = ship_paint_at(r->page, ((float)x + 0.5f) / (float)RELIEF_SIZE, ((float)y + 0.5f) / (float)RELIEF_SIZE);
        float h = p && ship_paint_canopy(p->id) ? 0.5f : sum / all + relief_grit(x, (int)y_at); /* panes are flat */
        BYTE *d = r->done + (y_at * RELIEF_SIZE + (UINT)x) * 4u;
        d[0] = d[1] = d[2] = (BYTE)(light_clamp(h, 0.06f, 0.94f) * 255.0f + 0.5f);
        d[3] = 255;
    }
}
static void ship_relief_build(UINT slot, UINT page, const BYTE *pixels, UINT width) {
    if (slot >= SHIP_SLOTS || width < RELIEF_SIZE) return;
    UINT n = RELIEF_SIZE * RELIEF_SIZE;
    float *work = (float *)rt_valloc(n * 5u * sizeof(float));
    BYTE *done = (BYTE *)rt_valloc(n * 4u);
    if (work && done) {
        float *tone = work, *more = work + n, *by = work + n * 2u, *deep = work + n * 3u, *tall = work + n * 4u;
        ShipRelief r = {0};
        r.pixels = pixels; r.width = width; r.page = page; r.out = tone;
        work_run(relief_tone_row, &r, RELIEF_SIZE, 16);
        relief_spread(tone, more, by, 1); relief_spread(more, deep, by, -1); /* without its thin dark lines */
        relief_spread(tone, more, by, -1); relief_spread(more, tall, by, 1); /* without its thin light ones */
        r.in = tone; r.tall = tall; r.deep = deep; r.done = done;
        work_run(relief_write_row, &r, RELIEF_SIZE, 16);
        if (!ship_upload(done, RELIEF_SIZE, 4, ship_relief_pages + slot)) wo_render_event("ship_relief_error", slot);
    }
    if (work) VirtualFree(work, 0, MEM_RELEASE);
    if (done) VirtualFree(done, 0, MEM_RELEASE);
}
static void ship_metal_build(UINT slot, UINT page, const BYTE *pixels, UINT width) {
    if (slot >= SHIP_SLOTS || !pixels || width < 256 || width > 2048) return;
    ship_tables();
    UINT bytes = width * width * 4;
    BYTE *metal = VirtualAlloc(0, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    BYTE *glass = VirtualAlloc(0, width * width, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    int k = (int)(width / 256);
    ShipBuild build = {pixels, metal, glass, page, width};
    if (metal && glass) {
        /* Panes, softened over the steps of the small painting. */
        work_run(ship_pane_row, &build, 256u * (UINT)k, 8);
        /* Every texel, whether or not the table knows its picture: the table only
         * says where the canopies are. */
        for (UINT y = 0; y < 32; ++y) for (UINT x = 0; x < 32; ++x) ship_paint_cell[y][x] = 0;
        for (UINT i = 0; i < SHIP_PAINTS; ++i) {
            const ShipPaint *p = ship_paint + i;
            if (p->page != page) continue;
            for (UINT y = p->y / 8u; y < (p->y + p->h) / 8u && y < 32; ++y)
                for (UINT x = p->x / 8u; x < (p->x + p->w) / 8u && x < 32; ++x) ship_paint_cell[y][x] = (BYTE)(i + 1);
        }
        for (UINT i = 0; i < SHIP_PAINTS; ++i) {
            const ShipPaint *p = ship_paint + i;
            ship_panels[i] = 0;
            if (p->page != page || !ship_paint_panel(p->id)) continue;
            float sum = 0;
            for (int y = p->y * k; y < (p->y + p->h) * k; ++y) for (int x = p->x * k; x < (p->x + p->w) * k; ++x) {
                const BYTE *c = pixels + (y * (int)width + x) * 4;
                BYTE top = c[0] > c[1] ? c[0] : c[1];
                if (c[2] > top) top = c[2];
                sum += ship_lifted[top];
            }
            ship_panels[i] = sum / (float)(p->w * k * p->h * k);
        }
        work_run(ship_metal_row, &build, 32, 1);
        BOOL ok = ship_upload(metal, width, width >= 1024 ? 5 : 3, ship_metal_pages + slot);
        ship_glass_build(slot, glass, width);
        ship_relief_build(slot, page, pixels, width);
        wo_render_event("ship_metal_page", ok ? slot : 1000 + slot);
    }
    if (metal) VirtualFree(metal, 0, MEM_RELEASE);
    if (glass) VirtualFree(glass, 0, MEM_RELEASE);
}
/* --- The road's pages --- its tiles as the same metal, in place: dark paint lifted
 * until it can reflect, paint kept as the metal's colour, streaks (which read as
 * cloth or planks) mostly gone, grit. Done before the upload: no more memory. */
static UINT track_page_slot(const char *filename) { /* nraceNN.tga: the track's profile, 0 for others */
    const char *f = filename;
    for (const char *c = filename; *c; ++c) if (*c == '\\' || *c == '/') f = c + 1;
    const char *want = "nrace";
    for (UINT i = 0; want[i]; ++i) if ((f[i] | 32) != want[i]) return 0;
    if (f[5] < '0' || f[5] > '9' || f[6] < '0' || f[6] > '9') return 0;
    UINT slot = (UINT)(f[5] - '0') * 10u + (UINT)(f[6] - '0'); /* numbered in the championship's order, as the profiles are */
    return slot < SCENE_TRACK_SLOTS ? slot : 0;
}
static BOOL track_region_road(const WCHAR *png) {
    const WCHAR *want = L"-road-";
    for (; *png; ++png) {
        UINT i = 0;
        while (want[i] && png[i] == want[i]) ++i;
        if (!want[i]) return TRUE;
    }
    return FALSE;
}
enum { LOW = 64 };
static float track_tile_calm[LOW][LOW], track_tile_hue[LOW][LOW][3];
typedef struct TrackTile { BYTE *pixels; UINT width, x0, y0, w, h; } TrackTile;
/* How far two paints are of different colour, however bright: 0 for shades of one, 1 for
 * red and white. Next to black a hue means nothing. */
static float track_hue_apart(const float *a, float atop, const float *b, float btop) {
    float most = 0, dim = atop < btop ? atop : btop;
    if (dim <= 0.01f) return 0;
    for (UINT q = 0; q < 3; ++q) {
        float d = rt_fabs(a[q] / atop - b[q] / btop);
        if (d > most) most = d;
    }
    return light_smoothstep(0.25f, 0.55f, most) * light_smoothstep(0.01f, 0.05f, dim);
}
static void track_tile_row(UINT y, void *arg) {
    const TrackTile *t = (const TrackTile *)arg;
    BYTE *pixels = t->pixels;
    UINT width = t->width, x0 = t->x0, y0 = t->y0, w = t->w, h = t->h, k = width / 256u;
    float (*calm)[LOW] = track_tile_calm, (*hue)[LOW][3] = track_tile_hue;
    for (UINT x = 0; x < w; ++x) {
        BYTE *m = pixels + ((y0 + y) * width + x0 + x) * 4;
        float c[3], hi = 0;
        BYTE top = 0;
        for (UINT q = 0; q < 3; ++q) { c[q] = ship_linear[m[2 - q]]; if (c[q] > hi) { hi = c[q]; top = m[2 - q]; } }
        float fx = (float)x * LOW / (float)w - 0.5f, fy = (float)y * LOW / (float)h - 0.5f;
        if (fx < 0) fx = 0;
        if (fy < 0) fy = 0;
        UINT ix = (UINT)fx, iy = (UINT)fy, jx = ix + 1 < LOW ? ix + 1 : ix, jy = iy + 1 < LOW ? iy + 1 : iy;
        if (ix >= LOW) ix = jx = LOW - 1;
        if (iy >= LOW) iy = jy = LOW - 1;
        fx -= (float)ix; fy -= (float)iy;
        float base = (calm[iy][ix] * (1 - fx) + calm[iy][jx] * fx) * (1 - fy) + (calm[jy][ix] * (1 - fx) + calm[jy][jx] * fx) * fy;
        float lift = track_lifted[top], d = lift - base, lo = c[0] < c[1] ? c[0] : c[1];
        if (c[2] < lo) lo = c[2];
        lift = base + d * (0.55f + 0.45f * light_smoothstep(0.05f, 0.16f, rt_fabs(d)));
        if (lift < 0.02f) lift = 0.02f;
        if (lift > 0.92f) lift = 0.92f;
        float steel = 0.05f + lift * 0.9f;
        if (steel > 0.36f) steel = 0.36f;
        float grey = 0.04f - 0.04f * light_smoothstep(0.15f, 0.55f, hi > 0 ? 1.0f - lo / hi : 0); /* bare steel where there is no colour */
        /* Coarse grain, like asphalt or cast metal. Nothing finer: these pages have no
         * mipmaps, and fine grit would crawl in the distance. */
        int gx = (int)((x0 + x) * 4u / (k ? k : 1u)), gy = (int)((y0 + y) * 4u / (k ? k : 1u));
        float g = 1.0f + (ship_smooth_noise(gx, gy, 7) - 0.5f) * 0.34f + (ship_smooth_noise(gx + 291, gy + 53, 19) - 0.5f) * 0.26f + (ship_smooth_noise(gx + 77, gy + 811, 61) - 0.5f) * 0.18f;
        float calm_hue[3], calm_share = 0.75f;
        for (UINT q = 0; q < 3; ++q)
            calm_hue[q] = (hue[iy][ix][q] * (1 - fx) + hue[iy][jx][q] * fx) * (1 - fy) + (hue[jy][ix][q] * (1 - fx) + hue[jy][jx][q] * fx) * fy;
        calm_share *= 1.0f - track_hue_apart(c, hi, calm_hue, 1.0f); /* the edge of another paint stays sharp */
        for (UINT q = 0; q < 3; ++q) {
            float a = hi > 0 ? lift * (c[q] / hi + (calm_hue[q] - c[q] / hi) * calm_share) : 0;
            a += (steel * (q == 2 ? 1.06f : 1.0f) - a) * grey;
            m[2 - q] = ship_encode(a * g);
        }
    }
}
static void track_metal_tile(BYTE *pixels, UINT width, UINT x0, UINT y0, UINT w, UINT h) {
    static float low[LOW][LOW], tint[LOW][LOW][3], tops[LOW][LOW];
    float (*calm)[LOW] = track_tile_calm, (*hue)[LOW][3] = track_tile_hue;
    /* The tile's broad tones, without its streaks, kept apart where the paint changes. */
    for (UINT y = 0; y < LOW; ++y) for (UINT x = 0; x < LOW; ++x) {
        float sum = 0;
        for (UINT q = 0; q < 3; ++q) tint[y][x][q] = 0;
        for (UINT j = 0; j < 4; ++j) for (UINT i = 0; i < 4; ++i) {
            const BYTE *c = pixels + ((y0 + (y * 4 + j) * h / (LOW * 4)) * width + x0 + (x * 4 + i) * w / (LOW * 4)) * 4;
            for (UINT q = 0; q < 3; ++q) tint[y][x][q] += ship_linear[c[2 - q]] / 16.0f;
            BYTE top = c[0] > c[1] ? c[0] : c[1];
            if (c[2] > top) top = c[2];
            sum += ship_linear[top];
        }
        low[y][x] = light_pow(sum / 16.0f, 0.98f) * 1.08f;
        tops[y][x] = tint[y][x][0] > tint[y][x][1] ? tint[y][x][0] : tint[y][x][1];
        if (tint[y][x][2] > tops[y][x]) tops[y][x] = tint[y][x][2];
    }
    for (int y = 0; y < LOW; ++y) for (int x = 0; x < LOW; ++x) {
        float sum = 0, n = 0, mix[3] = {0, 0, 0};
        for (int dy = -8; dy <= 8; dy += 2) for (int dx = -8; dx <= 8; dx += 2) {
            int sx = x + dx, sy = y + dy;
            if (sx < 0 || sy < 0 || sx >= LOW || sy >= LOW) continue;
            float d = rt_fabs(low[sy][sx] - low[y][x]), q = 1.0f - light_smoothstep(0.06f, 0.16f, d);
            if (q > 0) q *= 1.0f - track_hue_apart(tint[sy][sx], tops[sy][sx], tint[y][x], tops[y][x]);
            sum += low[sy][sx] * q; n += q;
            for (UINT k = 0; k < 3; ++k) mix[k] += tint[sy][sx][k] * q;
        }
        calm[y][x] = n > 0 ? sum / n : low[y][x];
        float top = mix[0] > mix[1] ? mix[0] : mix[1];
        if (mix[2] > top) top = mix[2];
        for (UINT k = 0; k < 3; ++k) hue[y][x][k] = top > 0 ? mix[k] / top : 1.0f;
    }
    TrackTile tile = {pixels, width, x0, y0, w, h};
    work_run(track_tile_row, &tile, h, 16);
}
static BOOL lb_listed(UINT slot);
static void track_metal_page(const char *filename, UINT page, BYTE *pixels, UINT width) {
    UINT slot = track_page_slot(filename);
    if (!slot || !pixels || width < 256 || width > 4096 || width % 256u) return;
    if (!page) track_page_lifted = 0;
    if (!scene_yaml_loaded || scene_profiles[slot].rt_track_metal <= 0 || scene_profiles[slot].rt_mode == SCENE_RT_OFF) return;
    if (scene_profiles[slot].rt_scene_light > 0 && lb_listed(slot)) return; /* lit for its own paint (light_bake.c): what shines is laid on that */
    ship_tables();
    UINT k = width / 256u;
    for (UINT i = 0; i < hd_region_count; ++i) {
        const HdRegion *r = hd_regions + i;
        if (r->page != page || !startup_name(filename, r->native) || !track_region_road(r->png) || r->x + r->width > 256 || r->y + r->height > 256) continue;
        track_metal_tile(pixels, width, r->x * k, r->y * k, r->width * k, r->height * k);
        track_page_lifted = slot;
    }
}
static DWORD ship_metal_handle(DWORD texture) { int s = ship_texture_slot(texture); return s < 0 ? 0 : ship_metal_pages[s].handle; }
static BOOL ship_metal_ready(UINT slot) { return slot < SHIP_SLOTS && ship_metal_pages[slot].handle != 0; }
/* Does the paint at (u,v) of a slot show a canopy? */
static BOOL ship_slot_canopy(UINT slot, float u, float v) {
    if (slot >= SHIP_SLOTS || !ship_page_source[slot].known ||
        !ship_paint_sheet(ship_page_source[slot].name, ship_page_source[slot].page)) return FALSE;
    const ShipPaint *p = ship_paint_at(ship_page_source[slot].page, u, v);
    return p && ship_paint_canopy(p->id);
}

/* --- The colours of the world's pages --- 32 x 32 averages of the game's own
 * sheets, read the first time a surface near a ship asks. */
static float ship_page_small[SHIP_SLOTS * 1024][3]; /* linear RGB */
static BYTE ship_page_small_state[SHIP_SLOTS]; /* 0 unread, 1 there, 2 none */
static BYTE ship_page_clear[SHIP_SLOTS * 8192]; /* a bit to a texel: nothing is drawn there */
static BOOL ship_page_colour(UINT slot, float u, float v, float *rgb) {
    if (slot >= SHIP_SLOTS || !ship_page_source[slot].known) return FALSE;
    float (*small)[3] = ship_page_small + slot * 1024;
    if (!ship_page_small_state[slot]) {
        ship_page_small_state[slot] = 2;
        ship_tables();
        const ShipPageSource *s = ship_page_source + slot;
        BYTE *page = hd_native_page(s->name, s->page, s->pages, 256);
        if (page) {
            BYTE *clear = ship_page_clear + slot * 8192;
            for (UINT i = 0; i < 8192; ++i) {
                clear[i] = 0;
                for (UINT k = 0; k < 8; ++k) if (!page[(i * 8 + k) * 4 + 3]) clear[i] |= (BYTE)(1u << k);
            }
            for (UINT y = 0; y < 32; ++y) for (UINT x = 0; x < 32; ++x) {
                float sum[3] = {0, 0, 0};
                for (UINT k = 0; k < 64; ++k) {
                    const BYTE *c = page + ((y * 8 + (k >> 3)) * 256 + x * 8 + (k & 7)) * 4;
                    for (UINT q = 0; q < 3; ++q) sum[q] += ship_linear[c[2 - q]];
                }
                for (UINT q = 0; q < 3; ++q) small[y * 32 + x][q] = sum[q] * (1.0f / 64.0f);
            }
            VirtualFree(page, 0, MEM_RELEASE);
            ship_page_small_state[slot] = 1;
        }
    }
    if (ship_page_small_state[slot] != 1) return FALSE;
    UINT x = (UINT)(light_clamp(u, 0, 0.999f) * 32.0f), y = (UINT)(light_clamp(v, 0, 0.999f) * 32.0f);
    for (UINT q = 0; q < 3; ++q) rgb[q] = small[y * 32 + x][q];
    return TRUE;
}
/* Is a part of a page cut out? */
static BOOL ship_page_holes(UINT slot, float u0, float v0, float u1, float v1) {
    float rgb[3];
    if (!ship_page_colour(slot, u0, v0, rgb)) return FALSE;
    const BYTE *clear = ship_page_clear + slot * 8192;
    UINT x0 = (UINT)(light_clamp(u0, 0, 0.999f) * 256.0f), x1 = (UINT)(light_clamp(u1, 0, 0.999f) * 256.0f);
    UINT y0 = (UINT)(light_clamp(v0, 0, 0.999f) * 256.0f), y1 = (UINT)(light_clamp(v1, 0, 0.999f) * 256.0f), n = 0, all = 0;
    for (UINT y = y0; y <= y1; ++y) for (UINT x = x0; x <= x1; ++x) { ++all; n += clear[(y * 256 + x) >> 3] >> (x & 7) & 1u; }
    return n * 64u > all;
}
static void mat_page_loaded(UINT slot);
/* A slot got a new page: nothing made from the old one holds. */
static void ship_page_loaded(UINT slot, const char *filename, UINT page, UINT pages) {
    if (slot >= SHIP_SLOTS) return;
    ship_page_small_state[slot] = 0;
    ui_hd_release(ship_metal_pages + slot);
    ui_hd_release(ship_glass_pages + slot);
    ui_hd_release(ship_relief_pages + slot);
    mat_page_loaded(slot);
    ShipPageSource *s = ship_page_source + slot;
    UINT n = 0;
    while (filename[n] && n + 1 < sizeof(s->name)) { s->name[n] = filename[n]; ++n; }
    s->name[n] = 0;
    s->known = !filename[n];
    s->page = page; s->pages = pages;
}
static void ship_page_fallback(UINT slot) {
    if (slot >= SHIP_SLOTS || ship_metal_pages[slot].handle) return;
    const ShipPageSource *s = ship_page_source + slot;
    if (!s->known || (!ship_paint_sheet(s->name, s->page) && !ship_icon_sheet(s->name) && !prop_page(s->name, s->page))) return;
    BYTE *page = hd_native_page(s->name, s->page, s->pages, 512);
    if (!page) return;
    ship_metal_build(slot, ship_paint_sheet(s->name, s->page) ? s->page : SHIP_NO_PAINT, page, 512);
    VirtualFree(page, 0, MEM_RELEASE);
}

/* --- The sky --- Talon's Reach's picture (sky01.tga, with whatever artwork
 * replaces it) laid out as a room: once on each wall, once overhead. The
 * canopies mirror it sharply; the menus' ship is lit by it. Directions map by
 * their level part, so there is no seam and a small turn is a small move. */
#define SHIP_SKY_SIZE 256u
static float ship_sky_small[1024][3]; /* 32 x 32 of the same map, linear RGB */
static void ship_sky_sample(const BYTE *page, UINT size, float x, float y, float z, float *out) {
    float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y, az = z < 0 ? -z : z, u, v;
    if (ay >= ax && ay >= az) { u = 0.5f + 0.5f * x / ay; v = 0.5f + 0.5f * z / ay; }
    else if (ax >= az) { u = 0.5f + 0.5f * (x > 0 ? -z : z) / ax; v = 1.0f - 0.5f * ay / ax; }
    else { u = 0.5f + 0.5f * (z > 0 ? x : -x) / az; v = 1.0f - 0.5f * ay / az; }
    UINT scale = size / 256, span = 128 * scale;
    UINT px = (UINT)(light_clamp(u, 0, 1) * (float)span), py = (UINT)(light_clamp(v, 0, 1) * (float)span);
    if (px >= span) px = span - 1;
    if (py >= span) py = span - 1;
    const BYTE *c = page + ((128 * scale + py) * size + px) * 4;
    for (UINT i = 0; i < 3; ++i) out[i] += (float)c[i] * (1.0f / 255.0f);
}
static void ship_sky_bake(const BYTE *page, UINT size, BYTE *out) {
    const UINT n = SHIP_SKY_SIZE;
    for (UINT ty = 0; ty < n; ++ty) for (UINT tx = 0; tx < n; ++tx) {
        float sum[3] = {0, 0, 0};
        for (UINT k = 0; k < 16; ++k) {
            float a = ((float)tx + 0.5f + ((float)(k & 3) - 1.5f) * 0.5f) * 2.0f / (float)n - 1.0f;
            float b = ((float)ty + 0.5f + ((float)(k >> 2) - 1.5f) * 0.5f) * 2.0f / (float)n - 1.0f;
            float r2 = a * a + b * b;
            if (r2 > 0.98f) { float q = light_sqrt(0.98f / r2); a *= q; b *= q; r2 = 0.98f; }
            ship_sky_sample(page, size, a, light_sqrt(1.0f - r2), b, sum);
        }
        /* A dark picture in few colours: lift it so it reads as a reflection,
         * greyer where it is dim, and keep the lamps' colour. */
        float peak = sum[0] > sum[1] ? sum[0] : sum[1];
        if (sum[2] > peak) peak = sum[2];
        peak *= 1.0f / 16.0f;
        float lum = (0.114f * sum[0] + 0.587f * sum[1] + 0.299f * sum[2]) * (1.0f / 16.0f);
        float gain = peak > 0.002f ? light_sqrt(light_clamp(peak * 3.0f, 0, 1)) / peak : 0, sat = light_clamp(peak * 3.0f, 0.15f, 1);
        BYTE *dst = out + (ty * n + tx) * 4;
        for (UINT i = 0; i < 3; ++i)
            dst[i] = (BYTE)(light_clamp((lum + (sum[i] * (1.0f / 16.0f) - lum) * sat) * gain, 0, 1) * 255.0f + 0.5f);
        dst[3] = 255;
    }
}
static void ship_sky_at(float x, float z, float *rgb) { /* level part of a direction: linear light */
    UINT px = (UINT)(light_clamp(0.5f + 0.5f * x, 0, 0.999f) * 32.0f), pz = (UINT)(light_clamp(0.5f + 0.5f * z, 0, 0.999f) * 32.0f);
    for (UINT q = 0; q < 3; ++q) rgb[q] = ship_sky_small[pz * 32 + px][q];
}
/* The grit of plain coloured metal, for the menus' untextured icons: their colours
 * come with their points. It tiles. */
static float ship_tile_noise(int x, int y, int size) {
    int n = 256 / size, cx = x / size, cy = y / size, ex = (cx + 1) % n, ey = (cy + 1) % n;
    float fx = (float)(x - cx * size) / (float)size, fy = (float)(y - cy * size) / (float)size;
    fx = fx * fx * (3.0f - 2.0f * fx); fy = fy * fy * (3.0f - 2.0f * fy);
    float a = ship_noise(cx, cy), b = ship_noise(ex, cy), c = ship_noise(cx, ey), d = ship_noise(ex, ey);
    return (a + (b - a) * fx) * (1.0f - fy) + (c + (d - c) * fx) * fy;
}
/* What an icon mirrors: a photographer's studio, by the direction half way between the
 * mirrored one and the eye's. Soft light from above, a tall strip of lamps on either
 * side, a little from below; straight ahead it is dark, so a face that turns catches
 * one strip, then the other. */
static float ship_bell(float x, float width) { x /= width; return 1.0f / (1.0f + x * x * (1.0f + 0.6f * x * x)); }
static float ship_studio(float x, float y) {
    float far_off = light_sqrt(x * x + y * y), rim = light_smoothstep(0.80f, 0.98f, far_off);
    float above = ship_bell(y - 0.52f - 0.10f * x, 0.16f) * ship_bell(x, 0.75f);
    float right = ship_bell(x - 0.36f + 0.16f * y, 0.075f) * ship_bell(y, 0.60f), left = ship_bell(x + 0.50f - 0.12f * y, 0.060f) * ship_bell(y, 0.50f);
    float below = ship_bell(y + 0.72f, 0.14f) * ship_bell(x, 0.60f);
    return light_clamp(0.03f + 0.80f * above + 0.85f * right + 0.50f * left + 0.22f * below + 0.25f * rim, 0, 1);
}
static void ship_icon_load(void) {
    ship_icon_handle = ship_studio_handle = 0;
    ui_hd_release(&ship_icon_page);
    ui_hd_release(&ship_studio_page);
    BYTE *grit = VirtualAlloc(0, 256 * 256 * 4, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!grit) return;
    for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) {
        float g = 0.90f + (ship_noise(x, y) - 0.5f) * 0.07f + (ship_tile_noise(x, y, 4) - 0.5f) * 0.06f + (ship_tile_noise(x, y, 32) - 0.5f) * 0.08f;
        BYTE *c = grit + (y * 256 + x) * 4;
        c[0] = c[1] = c[2] = (BYTE)(light_clamp(g, 0, 1) * 255.0f + 0.5f);
        c[3] = 255;
    }
    if (ship_upload(grit, 256, 4, &ship_icon_page)) ship_icon_handle = ship_icon_page.handle;
    for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) {
        float v = ship_studio(((float)x + 0.5f) / 128.0f - 1.0f, 1.0f - ((float)y + 0.5f) / 128.0f);
        BYTE *c = grit + (y * 256 + x) * 4;
        c[2] = (BYTE)(v * 255.0f + 0.5f); c[1] = (BYTE)(v * 255.0f + 0.5f); c[0] = (BYTE)(light_clamp(v * 1.03f, 0, 1) * 255.0f + 0.5f);
        c[3] = 255;
    }
    if (ship_upload(grit, 256, 4, &ship_studio_page)) ship_studio_handle = ship_studio_page.handle;
    VirtualFree(grit, 0, MEM_RELEASE);
}
static void ship_sky_load(void) {
    void *device = *(void **)(game + 0xc8d10);
    if (!device || device == ship_sky_device) return;
    ship_sky_device = device;
    ship_icon_load();
    ship_sky_handle = 0;
    ui_hd_release(&ship_sky_page);
    ship_tables();
    UINT size = 256;
    BYTE *sky = hd_asset_pixels("sky01.tga", 0, 1, &size);
    if (!sky) { size = 256; sky = hd_native_page("sky01.tga", 0, 1, size); }
    BYTE *map = VirtualAlloc(0, SHIP_SKY_SIZE * SHIP_SKY_SIZE * 4, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (sky && map) {
        ship_sky_bake(sky, size, map);
        for (UINT y = 0; y < 32; ++y) for (UINT x = 0; x < 32; ++x) {
            float sum[3] = {0, 0, 0};
            for (UINT k = 0; k < 64; ++k) for (UINT q = 0; q < 3; ++q)
                sum[q] += ship_linear[map[((y * 8 + (k >> 3)) * SHIP_SKY_SIZE + x * 8 + (k & 7)) * 4 + 2 - q]];
            for (UINT q = 0; q < 3; ++q) ship_sky_small[y * 32 + x][q] = sum[q] * (1.0f / 64.0f);
        }
        if (ship_upload(map, SHIP_SKY_SIZE, 4, &ship_sky_page)) ship_sky_handle = ship_sky_page.handle;
    }
    if (sky) VirtualFree(sky, 0, MEM_RELEASE);
    if (map) VirtualFree(map, 0, MEM_RELEASE);
    wo_render_event("ship_metal_sky", ship_sky_handle != 0);
}
