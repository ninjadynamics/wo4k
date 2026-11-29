/* What the coloured-metal ships (ship_metal.c) are drawn with: a metal page for
 * each page holding ship paint, the sky their canopies
 * mirror, and the average colours of the track's own pages that their hulls
 * pick up. All made while the game loads, from the player's own pages. */
#define SHIP_SLOTS 32u
typedef struct ShipPageSource { char name[64]; UINT page, pages; BOOL known; } ShipPageSource;
static ShipPageSource ship_page_source[SHIP_SLOTS];
static UiHdPage ship_metal_pages[SHIP_SLOTS], ship_sky_page;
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
static void ship_tables(void) {
    if (ship_linear[255] > 0) return;
    for (UINT i = 0; i < 256; ++i) ship_linear[i] = light_pow((float)i / 255.0f, 2.2f);
    for (UINT i = 0; i <= 4096; ++i) ship_encoded[i] = (BYTE)(light_pow((float)i / 4096.0f, 1.0f / 2.2f) * 255.0f + 0.5f);
}
static BYTE ship_encode(float x) { return ship_encoded[(UINT)(light_clamp(x, 0, 1) * 4096.0f + 0.5f)]; }

/* --- Uploading with mipmaps: brushed grain is finer than a distant hull's pixels --- */
static const GUID ship_texture_iid = {0x2cdcd9e0,0x25a0,0x11cf,{0xa3,0x1a,0x00,0xaa,0x00,0xb9,0x33,0x56}};
static BOOL ship_upload(BYTE *pixels, UINT width, UINT levels, UiHdPage *page) {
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
            UINT sum[3] = {0, 0, 0}, a = 0;
            for (UINT k = 0; k < 4; ++k) {
                const BYTE *c = pixels + ((y * 2 + (k >> 1)) * w + x * 2 + (k & 1)) * 4;
                a += c[3];
                for (UINT i = 0; i < 3; ++i) sum[i] += (UINT)c[i] * c[3];
            }
            BYTE *d = pixels + (y * (w / 2) + x) * 4;
            for (UINT i = 0; i < 3; ++i) d[i] = a ? (BYTE)((sum[i] + a / 2) / a) : 0;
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
    return TRUE;
}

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
static void ship_metal_build(UINT slot, UINT page, const BYTE *pixels, UINT width) {
    if (slot >= SHIP_SLOTS || !pixels || width < 256 || width > 2048) return;
    ship_tables();
    UINT bytes = width * width * 4;
    BYTE *metal = VirtualAlloc(0, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    BYTE *glass = VirtualAlloc(0, width * width, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    int k = (int)(width / 256);
    if (metal && glass) {
        /* Panes, softened over the steps of the small painting. */
        for (UINT i = 0; i < SHIP_PAINTS; ++i) {
            const ShipPaint *p = ship_paint + i;
            if (p->page != page || !ship_paint_canopy(p->id)) continue;
            int x0 = p->x * k, y0 = p->y * k, x1 = x0 + p->w * k, y1 = y0 + p->h * k;
            for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
                float sum = 0, n = 0;
                for (int dy = -k; dy <= k; ++dy) for (int dx = -k; dx <= k; ++dx) {
                    int sx = x + dx, sy = y + dy;
                    if (sx < x0 || sy < y0 || sx >= x1 || sy >= y1) continue;
                    sum += ship_canopy_glass(p->id, pixels + (sy * (int)width + sx) * 4);
                    n += 1;
                }
                glass[y * (int)width + x] = (BYTE)(light_smoothstep(0.35f, 0.62f, sum / n) * 255.0f + 0.5f);
            }
        }
        /* Every texel, whether or not the table knows its picture: the table only
         * says where the canopies are. */
        static BYTE cell[32][32]; /* of 8 x 8 native texels: paint + 1 */
        for (UINT y = 0; y < 32; ++y) for (UINT x = 0; x < 32; ++x) cell[y][x] = 0;
        for (UINT i = 0; i < SHIP_PAINTS; ++i) {
            const ShipPaint *p = ship_paint + i;
            if (p->page != page) continue;
            for (UINT y = p->y / 8u; y < (p->y + p->h) / 8u && y < 32; ++y)
                for (UINT x = p->x / 8u; x < (p->x + p->w) / 8u && x < 32; ++x) cell[y][x] = (BYTE)(i + 1);
        }
        static float panels[SHIP_PAINTS]; /* a plain panel's average lift; 0: not one */
        for (UINT i = 0; i < SHIP_PAINTS; ++i) {
            const ShipPaint *p = ship_paint + i;
            panels[i] = 0;
            if (p->page != page || !ship_paint_panel(p->id)) continue;
            float sum = 0;
            for (int y = p->y * k; y < (p->y + p->h) * k; ++y) for (int x = p->x * k; x < (p->x + p->w) * k; ++x) {
                const BYTE *c = pixels + (y * (int)width + x) * 4;
                BYTE top = c[0] > c[1] ? c[0] : c[1];
                if (c[2] > top) top = c[2];
                sum += light_pow(ship_linear[top], 0.66f) * 1.42f;
            }
            panels[i] = sum / (float)(p->w * k * p->h * k);
        }
        for (UINT row = 0; row < 32; ++row) for (UINT column = 0; column < 32; ++column) {
            static const ShipPaint unknown = {0, 0, 0, 0, 0, 0};
            const ShipPaint *p = cell[row][column] ? ship_paint + cell[row][column] - 1 : &unknown;
            BOOL canopy = p != &unknown && ship_paint_canopy(p->id);
            float panel = p != &unknown ? panels[p - ship_paint] : 0;
            int x0 = p->x * k, y0 = p->y * k, x1 = x0 + p->w * k, y1 = y0 + p->h * k;
            for (int y = (int)row * 8 * k; y < (int)(row + 1) * 8 * k; ++y) for (int x = (int)column * 8 * k; x < (int)(column + 1) * 8 * k; ++x) {
                const BYTE *src = pixels + (y * (int)width + x) * 4;
                float c[3], hi = 0;
                for (UINT q = 0; q < 3; ++q) {
                    c[q] = ship_linear[src[2 - q]];
                    if (c[q] > hi) hi = c[q];
                }
                /* Lifted to reflect as a metal does, dark paints most, so they keep
                 * their colour instead of going grey; bare machinery is gunmetal. */
                float lift = light_pow(hi, 0.66f) * 1.42f;
                /* Plain panels: their scribbled shading reads as bark, so most of it goes. */
                if (panel > 0) lift = panel + (lift - panel) * 0.30f;
                float steel = 0.05f + lift * 0.9f;
                if (lift > 0.96f) lift = 0.96f;
                if (steel > 0.36f) steel = 0.36f;
                float g = ship_grit(x, y);
                float pane = canopy ? (float)glass[y * (int)width + x] / 255.0f : 0, ring = 0;
                if (canopy && pane < 1) for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) {
                    int sx = x + dx * k / 2, sy = y + dy * k / 2;
                    if (sx < x0 || sy < y0 || sx >= x1 || sy >= y1) continue;
                    float near_pane = (float)glass[sy * (int)width + sx] / 255.0f;
                    if (near_pane > ring) ring = near_pane;
                }
                BYTE *m = metal + (y * (int)width + x) * 4;
                for (UINT q = 0; q < 3; ++q) {
                    /* The metal itself carries the paint's colour. */
                    float a = hi > 0 ? lift * (1.0f - 0.90f * (1.0f - c[q] / hi)) : 0;
                    a += (steel * (q == 2 ? 1.06f : 1.0f) - a) * 0.17f;
                    if (ring > 0) a += (0.20f * (q == 2 ? 1.06f : 1.0f) - a) * ring * 0.85f; /* the canopy's steel frame */
                    float soft = a * g;
                    /* The panes stay the painted glass, a little deeper so the sky on them shows. */
                    float tint = q == 0 ? 0.52f : (q == 1 ? 0.60f : 0.70f);
                    if (canopy && p->id == 52) tint *= 2.6f; /* Piranha's pane is painted dark */
                    soft += (c[q] * tint + (p->id == 52 ? 0.05f : 0.0f) - soft) * pane;
                    m[2 - q] = ship_encode(soft);
                }
                m[3] = 255; /* a hull has no holes: the sheet's black is paint here */
            }
        }
        BOOL ok = ship_upload(metal, width, width >= 1024 ? 5 : 3, ship_metal_pages + slot);
        wo_render_event("ship_metal_page", ok ? slot : 1000 + slot);
    }
    if (metal) VirtualFree(metal, 0, MEM_RELEASE);
    if (glass) VirtualFree(glass, 0, MEM_RELEASE);
}
static int ship_texture_slot(DWORD texture) {
    if (texture) for (UINT i = 0; i < SHIP_SLOTS; ++i)
        if (((const DWORD *)(game + 0xc7910))[i] == texture) return (int)i;
    return -1;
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
static BOOL ship_page_colour(UINT slot, float u, float v, float *rgb) {
    if (slot >= SHIP_SLOTS || !ship_page_source[slot].known) return FALSE;
    float (*small)[3] = ship_page_small + slot * 1024;
    if (!ship_page_small_state[slot]) {
        ship_page_small_state[slot] = 2;
        ship_tables();
        const ShipPageSource *s = ship_page_source + slot;
        BYTE *page = hd_native_page(s->name, s->page, s->pages, 256);
        if (page) {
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
/* A slot got a new page: nothing made from the old one holds. */
static void ship_page_loaded(UINT slot, const char *filename, UINT page, UINT pages) {
    if (slot >= SHIP_SLOTS) return;
    ship_page_small_state[slot] = 0;
    ui_hd_release(ship_metal_pages + slot);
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
    if (!s->known || !ship_paint_sheet(s->name, s->page)) return;
    BYTE *page = hd_native_page(s->name, s->page, s->pages, 512);
    if (!page) return;
    ship_metal_build(slot, s->page, page, 512);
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
static void ship_sky_load(void) {
    void *device = *(void **)(game + 0xc8d10);
    if (!device || device == ship_sky_device) return;
    ship_sky_device = device;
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
