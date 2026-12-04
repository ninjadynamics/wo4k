/* DirectDraw as the game knows it (DX5, interface version 1), drawn with Direct3D 11 (dx11_gpu.c).
 * Surfaces keep what the game writes in its own pixel format in memory and send it to the GPU when it is
 * drawn from; what is drawn to (the front and back buffer, render-target textures) lives on the GPU at
 * the display's size, so a Lock of those reads it back at the game's 640x480. Every method the game or
 * the mod may call is here; one not done says so once (dx_missing) and fails politely. */
#include <ddraw.h>
#include <d3d.h>

static const GUID dx_iid_unknown = {0x00000000, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
static const GUID dx_iid_ddraw = {0x6c14db80, 0xa733, 0x11ce, {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};
static const GUID dx_iid_ddraw2 = {0xb3a6f3e0, 0x2b43, 0x11cf, {0xa2, 0xde, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56}};
static const GUID dx_iid_surface2 = {0x57805885, 0x6eec, 0x11cf, {0x94, 0x41, 0xa8, 0x23, 0x03, 0xc1, 0x0e, 0x27}};
static const GUID dx_iid_surface = {0x6c14db81, 0xa733, 0x11ce, {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};
static const GUID dx_iid_d3d = {0x3bba0080, 0x2421, 0x11cf, {0xa3, 0x1a, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56}};
static const GUID dx_iid_hal = {0x84e63de0, 0x46aa, 0x11cf, {0x81, 0x6f, 0x00, 0x00, 0xc0, 0x20, 0x15, 0x6e}};
static const GUID dx_iid_rgb = {0xa4665c60, 0x2673, 0x11cf, {0xa3, 0x1a, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56}};
static const GUID dx_iid_ramp = {0xf2086b20, 0x259f, 0x11cf, {0xa3, 0x1a, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56}};
static const GUID dx_iid_mmx = {0x881949a1, 0xd6f3, 0x11d0, {0x89, 0xab, 0x00, 0xa0, 0xc9, 0x05, 0x41, 0x29}};
static const GUID dx_iid_texture = {0x2cdcd9e0, 0x25a0, 0x11cf, {0xa3, 0x1a, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56}};

enum { DX_FRONT = 1, DX_BACK, DX_PLAIN, DX_TEXTURE, DX_TARGET, DX_DEPTH };

typedef struct DxSurface DxSurface;
typedef struct DxPalette { IDirectDrawPaletteVtbl *lpVtbl; LONG refs; PALETTEENTRY entries[256]; DWORD version; } DxPalette;
typedef struct DxClipper { IDirectDrawClipperVtbl *lpVtbl; LONG refs; HWND window; } DxClipper;
typedef struct DxTextureFace { IDirect3DTextureVtbl *lpVtbl; DxSurface *owner; } DxTextureFace;
typedef struct DxFace2 { IDirectDrawSurface2Vtbl *lpVtbl; DxSurface *owner; } DxFace2;
struct DxSurface {
    IDirectDrawSurfaceVtbl *lpVtbl;
    DxTextureFace face;      /* IDirect3DTexture */
    DxFace2 face2;           /* IDirectDrawSurface2 */
    LONG refs;
    UINT kind;
    DDSURFACEDESC desc;      /* as the game is told: its size (640x480 for the screen), format, caps */
    BYTE *pixels;            /* what the game writes, in its format */
    UINT pitch, bytes;       /* bytes per row, per pixel */
    DxImage image;           /* on the GPU (a depth buffer's is its depth) */
    BOOL dirty;              /* what the game wrote is not on the GPU yet */
    BOOL drawn;              /* what is on the GPU was drawn there: read it back before the game reads */
    BOOL target;             /* the GPU image can be drawn to */
    BOOL keyed, alpha;       /* a source colour key; an alpha channel */
    DWORD key;
    DWORD palette_version;
    DxSurface *next;         /* the back buffer of the front; the next mip level */
    DxSurface *top;          /* the first of its chain */
    UINT level;
    DxSurface *zbuffer;
    DxPalette *palette;
    DxClipper *clipper;
    DWORD handle;            /* its texture handle, 0 until asked for */
    void *device;            /* the Direct3D device made on it (dx5_d3d.c) */
};
typedef struct DxDraw { IDirectDrawVtbl *lpVtbl; LONG refs; HWND window; UINT wide, high, bpp; } DxDraw;
static DxDraw dx_draw_object;
typedef struct DxDraw2 { IDirectDraw2Vtbl *lpVtbl; } DxDraw2; /* the same object, as IDirectDraw2 */
static DxDraw2 dx_draw2_object;

/* (dx5_d3d.c) */
static HRESULT dx_device_make(DxSurface *target, const GUID *guid, void **out);
static IDirect3D *dx_d3d_get(void);
static IDirect3DTextureVtbl dx_texture_vtbl;

/* The surface whose picture a level stands for: a mip level's is its chain's top. (A flip chain's back buffer
 * also has the front as its top, for letting the chain go; its picture is its own.) */
static DxSurface *dx_picture_of(DxSurface *s) { return s->top && s->kind == DX_TEXTURE ? s->top : s; }
/* Texture handles: what the execute buffers name a texture by. */
#define DX_HANDLES 16384u
static DxSurface *dx_handle[DX_HANDLES];
static DWORD dx_handle_free[DX_HANDLES], dx_handle_frees, dx_handle_used;
static DWORD dx_handle_of(DxSurface *s) {
    s = dx_picture_of(s);
    if (s->handle) return s->handle;
    DWORD h = dx_handle_frees ? dx_handle_free[--dx_handle_frees] : (dx_handle_used < DX_HANDLES - 1u ? ++dx_handle_used : 0);
    if (h) { dx_handle[h] = s; s->handle = h; }
    return h;
}
static DxSurface *dx_surface_of_handle(DWORD h) { return h && h < DX_HANDLES ? dx_handle[h] : 0; }

/* --- Pixels --------------------------------------------------------------------------------- */
static UINT dx_shift(DWORD m) { UINT n = 0; if (!m) return 0; while (!(m & 1u)) { m >>= 1; ++n; } return n; }
static UINT dx_width(DWORD m) { UINT n = 0; m >>= dx_shift(m); while (m & 1u) { m >>= 1; ++n; } return n; }
static BYTE dx_channel(DWORD p, DWORD mask, BYTE none) {
    if (!mask) return none;
    UINT w = dx_width(mask);
    DWORD v = (p & mask) >> dx_shift(mask), top = (1u << w) - 1u;
    return (BYTE)(w >= 8 ? v >> (w - 8) : (v * 255u + top / 2u) / top);
}
static DWORD dx_pack(DWORD bgra, const DDPIXELFORMAT *f) {
    if (f->dwRGBBitCount == 32 && f->dwRBitMask == 0xff0000u && f->dwGBitMask == 0xff00u) return bgra;
    DWORD out = 0;
    const DWORD masks[4] = {f->dwRBitMask, f->dwGBitMask, f->dwBBitMask, (f->dwFlags & DDPF_ALPHAPIXELS) ? f->dwRGBAlphaBitMask : 0};
    const UINT values[4] = {bgra >> 16 & 255u, bgra >> 8 & 255u, bgra & 255u, bgra >> 24 & 255u};
    for (UINT c = 0; c < 4; ++c) if (masks[c]) { UINT w = dx_width(masks[c]); out |= ((values[c] * ((1u << w) - 1u) + 127u) / 255u) << dx_shift(masks[c]) & masks[c]; }
    return out;
}
static DWORD dx_pixel_at(const DxSurface *s, const BYTE *row, UINT x) {
    switch (s->bytes) {
    case 1: return row[x];
    case 2: return ((const WORD *)row)[x];
    case 3: return (DWORD)row[x * 3] | (DWORD)row[x * 3 + 1] << 8 | (DWORD)row[x * 3 + 2] << 16;
    default: return ((const DWORD *)row)[x];
    }
}
static void dx_pixel_put(const DxSurface *s, BYTE *row, UINT x, DWORD p) {
    switch (s->bytes) {
    case 1: row[x] = (BYTE)p; break;
    case 2: ((WORD *)row)[x] = (WORD)p; break;
    case 3: row[x * 3] = (BYTE)p; row[x * 3 + 1] = (BYTE)(p >> 8); row[x * 3 + 2] = (BYTE)(p >> 16); break;
    default: ((DWORD *)row)[x] = p; break;
    }
}
/* One of the surface's pixels as BGRA (the colour key, when it has one, is alpha 0). */
static DWORD dx_bgra(const DxSurface *s, DWORD p) {
    const DDPIXELFORMAT *f = &s->desc.ddpfPixelFormat;
    DWORD a = 255;
    if (s->keyed && p == s->key) return 0;
    if (f->dwFlags & DDPF_PALETTEINDEXED8) {
        const PALETTEENTRY *e = s->palette ? s->palette->entries + (p & 255u) : 0;
        return e ? 0xff000000u | (DWORD)e->peRed << 16 | (DWORD)e->peGreen << 8 | e->peBlue : 0xff000000u;
    }
    if (f->dwFlags & DDPF_ALPHAPIXELS) a = dx_channel(p, f->dwRGBAlphaBitMask, 255);
    return a << 24 | (DWORD)dx_channel(p, f->dwRBitMask, 0) << 16 | (DWORD)dx_channel(p, f->dwGBitMask, 0) << 8 | dx_channel(p, f->dwBBitMask, 0);
}

static void dx_format(DDPIXELFORMAT *f, UINT bits, DWORD r, DWORD g, DWORD b, DWORD a) {
    rt_zero(f, sizeof(*f));
    f->dwSize = sizeof(*f);
    f->dwFlags = DDPF_RGB | (a ? DDPF_ALPHAPIXELS : 0);
    f->dwRGBBitCount = bits; f->dwRBitMask = r; f->dwGBitMask = g; f->dwBBitMask = b; f->dwRGBAlphaBitMask = a;
}
static void dx_mode_format(DDPIXELFORMAT *f) {
    if (dx_draw_object.bpp == 32) dx_format(f, 32, 0xff0000u, 0xff00u, 0xffu, 0);
    else dx_format(f, 16, 0xf800u, 0x7e0u, 0x1fu, 0);
}

/* --- The GPU side of a surface ----------------------------------------------------------------- */
static float dx_scale_x(void) { return dx_gpu.logical_w ? (float)dx_gpu.wide / (float)dx_gpu.logical_w : 1.0f; }
static float dx_scale_y(void) { return dx_gpu.logical_h ? (float)dx_gpu.high / (float)dx_gpu.logical_h : 1.0f; }
/* Drawn to: at the display's scale, as DDrawCompat's render targets were. */
static BOOL dx_make_target(DxSurface *s) {
    if (s->image.target) return TRUE;
    UINT w = s->desc.dwWidth, h = s->desc.dwHeight;
    if (s->kind == DX_FRONT || s->kind == DX_BACK) { w = dx_gpu.wide; h = dx_gpu.high; }
    else { w = (UINT)((float)w * dx_scale_x() + 0.5f); h = (UINT)((float)h * dx_scale_y() + 0.5f); }
    s->target = dx_image_make(&s->image, w, h, 1, s->kind == DX_FRONT || s->kind == DX_BACK ? 3 : 1);
    return s->target;
}
static BOOL dx_make_depth(DxSurface *z, const DxSurface *target) {
    UINT w = target && target->image.wide ? target->image.wide : (UINT)((float)z->desc.dwWidth * dx_scale_x() + 0.5f);
    UINT h = target && target->image.high ? target->image.high : (UINT)((float)z->desc.dwHeight * dx_scale_y() + 0.5f);
    UINT kind = target && target->image.msaa ? 4 : 2; /* (the samples of what it is the depth of) */
    if (z->image.depth && z->image.wide == w && z->image.high == h && (z->image.format == DXGI_FORMAT_D24_UNORM_S8_UINT) && z->desc.dwReserved == kind) return TRUE;
    z->desc.dwReserved = kind;
    return dx_image_make(&z->image, w, h, 1, kind);
}
/* The GPU format a surface's pixels go to as they are, or UNKNOWN when they are converted (a colour key, a
 * palette, 555 with no alpha, anything odd). */
static DXGI_FORMAT dx_native_format(const DxSurface *s) {
    const DDPIXELFORMAT *f = &s->desc.ddpfPixelFormat;
    BOOL alpha = (f->dwFlags & DDPF_ALPHAPIXELS) != 0;
    if (s->keyed || (f->dwFlags & DDPF_PALETTEINDEXED8)) return DXGI_FORMAT_UNKNOWN;
    if (f->dwRGBBitCount == 32 && f->dwRBitMask == 0xff0000u && f->dwGBitMask == 0xff00u && f->dwBBitMask == 0xffu)
        return alpha ? (f->dwRGBAlphaBitMask == 0xff000000u ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_UNKNOWN) : DXGI_FORMAT_B8G8R8X8_UNORM;
    if (f->dwRGBBitCount == 16 && !alpha && f->dwRBitMask == 0xf800u && f->dwGBitMask == 0x7e0u && f->dwBBitMask == 0x1fu && dx_format_usable(DXGI_FORMAT_B5G6R5_UNORM))
        return DXGI_FORMAT_B5G6R5_UNORM;
    if (f->dwRGBBitCount == 16 && alpha && f->dwRGBAlphaBitMask == 0x8000u && f->dwRBitMask == 0x7c00u && f->dwGBitMask == 0x3e0u && f->dwBBitMask == 0x1fu &&
        dx_format_usable(DXGI_FORMAT_B5G5R5A1_UNORM))
        return DXGI_FORMAT_B5G5R5A1_UNORM;
    if (f->dwRGBBitCount == 16 && alpha && f->dwRGBAlphaBitMask == 0xf000u && f->dwRBitMask == 0xf00u && f->dwGBitMask == 0xf0u && f->dwBBitMask == 0xfu &&
        dx_format_usable(DXGI_FORMAT_B4G4R4A4_UNORM))
        return DXGI_FORMAT_B4G4R4A4_UNORM;
    return DXGI_FORMAT_UNKNOWN;
}
/* 16-bit pixels to BGRA by a table of all 65536 (built again only when the format or the key differs). */
static const DWORD *dx_table16(const DxSurface *s) {
    static DWORD table[65536];
    static DDPIXELFORMAT made;
    static DWORD made_key, made_keyed, ready;
    const DDPIXELFORMAT *f = &s->desc.ddpfPixelFormat;
    if (ready && made.dwFlags == f->dwFlags && made.dwRBitMask == f->dwRBitMask && made.dwGBitMask == f->dwGBitMask && made.dwBBitMask == f->dwBBitMask &&
        made.dwRGBAlphaBitMask == f->dwRGBAlphaBitMask && made_keyed == (DWORD)s->keyed && (!s->keyed || made_key == s->key)) return table;
    for (DWORD p = 0; p < 65536u; ++p) table[p] = dx_bgra(s, p);
    made = *f; made_keyed = (DWORD)s->keyed; made_key = s->key; ready = 1;
    return table;
}
/* What the game wrote, onto the GPU (all levels of a chain): as it is where the GPU reads that format, else
 * converted (by a table for 16-bit pixels). */
static void dx_upload(DxSurface *s) {
    DxSurface *top = dx_picture_of(s);
    if (top->target || top->drawn) return; /* (what is drawn there is newer than anything written) */
    UINT levels = 0;
    for (DxSurface *l = top; l; l = l->next) ++levels;
    BOOL dirty = FALSE;
    for (DxSurface *l = top; l; l = l->next) {
        if (l->palette && l->palette->version != l->palette_version) l->dirty = TRUE;
        dirty |= l->dirty;
    }
    if (!dirty && top->image.texture) return;
    dx_busy_in();
    DXGI_FORMAT native = dx_native_format(top);
    BOOL fresh = !top->image.texture || top->image.format != (native != DXGI_FORMAT_UNKNOWN ? native : DXGI_FORMAT_B8G8R8A8_UNORM);
    if (fresh && !(native != DXGI_FORMAT_UNKNOWN ? dx_texture_make(&top->image, top->desc.dwWidth, top->desc.dwHeight, levels, native)
                                                 : dx_image_make(&top->image, top->desc.dwWidth, top->desc.dwHeight, levels, 0))) { dx_busy_out(); return; }
    for (DxSurface *l = top; l; l = l->next) {
        if (!l->pixels || (!l->dirty && !fresh)) continue;
        UINT w = l->desc.dwWidth, h = l->desc.dwHeight;
        D3D11_BOX box = {0, 0, 0, w, h, 1};
        if (native != DXGI_FORMAT_UNKNOWN) {
            dx_gpu.context->lpVtbl->UpdateSubresource(dx_gpu.context, (ID3D11Resource *)top->image.texture, l->level, &box, l->pixels, l->pitch, 0);
        } else {
            DWORD *row = (DWORD *)dx_alloc(w * h * 4u);
            if (!row) { dx_busy_out(); return; }
            if (l->bytes == 2) {
                const DWORD *table = dx_table16(l);
                for (UINT y = 0; y < h; ++y) { const WORD *in = (const WORD *)(l->pixels + y * l->pitch); DWORD *out = row + y * w; for (UINT x = 0; x < w; ++x) out[x] = table[in[x]]; }
            } else {
                for (UINT y = 0; y < h; ++y) { const BYTE *in = l->pixels + y * l->pitch; for (UINT x = 0; x < w; ++x) row[y * w + x] = dx_bgra(l, dx_pixel_at(l, in, x)); }
            }
            dx_gpu.context->lpVtbl->UpdateSubresource(dx_gpu.context, (ID3D11Resource *)top->image.texture, l->level, &box, row, w * 4u, 0);
            dx_free(row);
        }
        l->dirty = FALSE;
        if (l->palette) l->palette_version = l->palette->version;
    }
    dx_busy_out();
}
/* What is on the GPU, into the game's pixels at its size (a Lock that reads). */
static void dx_read_back(DxSurface *s) {
    if (!s->image.texture || !s->pixels) return;
    DWORD *all = dx_read(&s->image);
    if (!all) return;
    UINT w = s->desc.dwWidth, h = s->desc.dwHeight, W = s->image.wide, H = s->image.high;
    for (UINT y = 0; y < h; ++y) {
        BYTE *out = s->pixels + y * s->pitch;
        const DWORD *in = all + (UINT)(((UINT)y * 2u + 1u) * H / (2u * h)) * W;
        for (UINT x = 0; x < w; ++x) dx_pixel_put(s, out, x, dx_pack(in[(x * 2u + 1u) * W / (2u * w)], &s->desc.ddpfPixelFormat));
    }
    dx_free(all);
}
static BOOL dx_gpu_owned(const DxSurface *s) { return s->kind == DX_FRONT || s->kind == DX_BACK || s->kind == DX_TARGET || s->drawn; }
static BOOL dx_ensure_pixels(DxSurface *s) {
    if (s->pixels) return TRUE;
    s->pitch = (s->desc.dwWidth * s->bytes + 3u) & ~3u;
    s->pixels = (BYTE *)dx_alloc(s->pitch * s->desc.dwHeight);
    return s->pixels != 0;
}
/* Its image, current, for drawing from. */
static const DxImage *dx_image_of(DxSurface *s) {
    DxSurface *top = dx_picture_of(s);
    if (!dx_gpu_owned(top)) dx_upload(top);
    return top->image.view ? &top->image : 0;
}

/* --- Frame captures (WO4K_RENDERER_CAPTURE=<folder>, every WO4K_RENDERER_EVERY presents) ---- */
static WCHAR dx_capture_dir[MAX_PATH];
static DWORD dx_capture_every = 300, dx_captures;
static void dx_capture(const DxImage *back) {
    DWORD at = dx_gpu.presents % (dx_capture_every ? dx_capture_every : 1u);
    if (!dx_capture_dir[0] || !dx_capture_every || (at != dx_capture_every - 1u && at != dx_capture_every - 2u) || dx_captures >= 200u) return; /* (two in a row: frames to compare) */
    DWORD *all = dx_read(back);
    if (!all) return;
    static Screenshot shot;
    UINT w = back->wide / 2u, h = back->high / 2u, stride = (w * 3u + 3u) & ~3u;
    BYTE *bgr = (BYTE *)dx_alloc(stride * h);
    if (bgr) {
        for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) {
            UINT sum[3] = {0, 0, 0};
            for (UINT k = 0; k < 4; ++k) { DWORD p = all[(y * 2u + (k >> 1)) * back->wide + x * 2u + (k & 1u)]; sum[0] += p & 255u; sum[1] += p >> 8 & 255u; sum[2] += p >> 16 & 255u; }
            BYTE *o = bgr + y * stride + x * 3u;
            o[0] = (BYTE)(sum[0] / 4u); o[1] = (BYTE)(sum[1] / 4u); o[2] = (BYTE)(sum[2] / 4u);
        }
        rt_zero(&shot, sizeof(shot));
        shot.pixels = bgr; shot.width = w; shot.height = h; shot.stride = stride;
        UINT n = 0;
        while (dx_capture_dir[n] && n < MAX_PATH - 24) { shot.path[n] = dx_capture_dir[n]; ++n; }
        static const WCHAR name[] = L"\\frame-0000.png";
        for (UINT i = 0; name[i]; ++i) shot.path[n + i] = name[i];
        DWORD k = dx_gpu.presents + 1u;
        for (UINT d = 0; d < 4; ++d) { shot.path[n + 10 - d] = (WCHAR)(L'0' + k % 10u); k /= 10u; }
        shot.path[n + 15] = 0;
        shot_encode(&shot);
        ++dx_captures;
        dx_free(bgr);
    }
    dx_free(all);
}

/* For screenshot.c: the frame just shown, at the display's size, as 24-bit BGR rows (VirtualAlloc). */
static DxSurface *dx_any(void *p);
static BYTE *dx_shot_frame(UINT *wide, UINT *high) {
    if (!dx_gpu.device || dx_gpu.failed) return 0;
    dx_enter();
    DxSurface *front = dx_any(*(void **)(game + 0x8f8d8));
    DWORD *all = front && front->image.texture ? dx_read(&front->image) : 0;
    UINT w = all ? front->image.wide : 0, h = all ? front->image.high : 0;
    dx_leave();
    if (!all) return 0;
    BYTE *bgr = (BYTE *)VirtualAlloc(0, w * h * 3u, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (bgr) for (UINT i = 0; i < w * h; ++i) { DWORD p = all[i]; bgr[i * 3] = (BYTE)p; bgr[i * 3 + 1] = (BYTE)(p >> 8); bgr[i * 3 + 2] = (BYTE)(p >> 16); }
    dx_free(all);
    if (!bgr) return 0;
    *wide = w; *high = h;
    return bgr;
}
/* --- IDirectDrawSurface ------------------------------------------------------------------------ */
static IDirectDrawSurface2Vtbl dx_surface2_vtbl;
/* A surface as either face the game may hold (IDirectDrawSurface or IDirectDrawSurface2). */
static DxSurface *dx_any(void *p) { return !p ? 0 : (*(void **)p == (void *)&dx_surface2_vtbl ? ((DxFace2 *)p)->owner : (DxSurface *)p); }
#define DXS(This) dx_any(This)
static HRESULT WINAPI dxs_qi(IDirectDrawSurface *This, REFIID riid, void **out) {
    DxSurface *s = DXS(This);
    HRESULT hr = E_NOINTERFACE;
    dx_enter();
    *out = 0;
    if (dx_guid_is(riid, &dx_iid_unknown) || dx_guid_is(riid, &dx_iid_surface)) { *out = s; ++s->refs; hr = S_OK; }
    else if (dx_guid_is(riid, &dx_iid_texture)) { *out = &s->face; ++s->refs; hr = S_OK; }
    else if (dx_guid_is(riid, &dx_iid_surface2)) { *out = &s->face2; ++s->refs; hr = S_OK; }
    else if (dx_guid_is(riid, &dx_iid_hal) || dx_guid_is(riid, &dx_iid_rgb) || dx_guid_is(riid, &dx_iid_mmx) || dx_guid_is(riid, &dx_iid_ramp)) hr = dx_device_make(s, riid, out);
    else wo_render_event("dx_missing_surface_interface", riid->Data1);
    dx_leave();
    return hr;
}
static ULONG WINAPI dxs_addref(IDirectDrawSurface *This) { return (ULONG)InterlockedIncrement(&DXS(This)->refs); }
static void dx_surface_free(DxSurface *s) {
    if (s->next && s->next->top == (s->top ? s->top : s)) { DxSurface *n = s->next; s->next = 0; if (n->kind != DX_DEPTH) dx_surface_free(n); }
    if (s->zbuffer) { s->zbuffer->lpVtbl->Release((IDirectDrawSurface *)s->zbuffer); s->zbuffer = 0; }
    if (s->handle && s->handle < DX_HANDLES) { dx_handle[s->handle] = 0; dx_handle_free[dx_handle_frees++] = s->handle; }
    dx_image_free(&s->image);
    dx_free(s->pixels);
    dx_free(s);
}
static ULONG WINAPI dxs_release(IDirectDrawSurface *This) {
    DxSurface *s = DXS(This);
    dx_enter();
    LONG n = --s->refs;
    if (n <= 0 && (!s->top || s->top == s)) dx_surface_free(s);
    dx_leave();
    return n > 0 ? (ULONG)n : 0;
}
static HRESULT WINAPI dxs_add_attached(IDirectDrawSurface *This, LPDIRECTDRAWSURFACE z) {
    DxSurface *s = DXS(This), *d = DXS(z);
    if (!d || d->kind != DX_DEPTH) { dx_missing("dx_missing_attach_kind"); return DDERR_CANNOTATTACHSURFACE; }
    dx_enter();
    if (s->zbuffer) s->zbuffer->lpVtbl->Release((IDirectDrawSurface *)s->zbuffer);
    s->zbuffer = d; ++d->refs;
    if (dx_gpu.device && (s->target || s->kind == DX_BACK || s->kind == DX_TARGET)) { dx_make_target(s); dx_make_depth(d, s); }
    dx_leave();
    return DD_OK;
}
static HRESULT WINAPI dxs_add_dirty(IDirectDrawSurface *This, LPRECT r) { (void)This; (void)r; return DDERR_UNSUPPORTED; }

/* A rectangle of a surface (0: all of it), clamped. */
static RECT dx_rect(const DxSurface *s, const RECT *r) {
    RECT o = {0, 0, (LONG)s->desc.dwWidth, (LONG)s->desc.dwHeight};
    if (r) {
        o = *r;
        if (o.left < 0) o.left = 0;
        if (o.top < 0) o.top = 0;
        if (o.right > (LONG)s->desc.dwWidth) o.right = (LONG)s->desc.dwWidth;
        if (o.bottom > (LONG)s->desc.dwHeight) o.bottom = (LONG)s->desc.dwHeight;
    }
    return o;
}
static D3D11_RECT dx_scaled(const DxSurface *s, RECT r) {
    float sx = s->desc.dwWidth ? (float)s->image.wide / (float)s->desc.dwWidth : 1.0f, sy = s->desc.dwHeight ? (float)s->image.high / (float)s->desc.dwHeight : 1.0f;
    D3D11_RECT o = {(LONG)((float)r.left * sx + 0.5f), (LONG)((float)r.top * sy + 0.5f), (LONG)((float)r.right * sx + 0.5f), (LONG)((float)r.bottom * sy + 0.5f)};
    return o;
}
/* A texture or plain surface that is drawn to (the water's copy of the frame): its image becomes a target. */
static BOOL dx_become_target(DxSurface *s) {
    if (s->target) return TRUE;
    if (s->kind != DX_TEXTURE && s->kind != DX_PLAIN) return FALSE;
    dx_upload(s);
    DxImage old = s->image;
    rt_zero(&s->image, sizeof(s->image));
    if (!dx_make_target(s)) { s->image = old; return FALSE; }
    if (old.view) { dx_copy(&s->image, &(D3D11_RECT){0, 0, (LONG)s->image.wide, (LONG)s->image.high}, &old, 0, 0, 1, 1, FALSE, TRUE); dx_image_free(&old); }
    s->drawn = TRUE;
    return TRUE;
}
static HRESULT dx_blt(DxSurface *d, const RECT *dr, DxSurface *s, const RECT *sr, DWORD flags, const DDBLTFX *fx) {
    RECT to = dx_rect(d, dr);
    if (to.right <= to.left || to.bottom <= to.top) return DD_OK;
    if (flags & DDBLT_COLORFILL) {
        DWORD colour = fx ? fx->dwFillColor : 0;
        if (dx_gpu_owned(d) && dx_make_target(d)) {
            D3D11_RECT r = dx_scaled(d, to);
            dx_fill(&d->image, &r, dx_bgra(&(DxSurface){.desc = d->desc, .bytes = d->bytes}, colour) | 0xff000000u);
        } else if (dx_ensure_pixels(d)) {
            for (LONG y = to.top; y < to.bottom; ++y) for (LONG x = to.left; x < to.right; ++x) dx_pixel_put(d, d->pixels + y * d->pitch, (UINT)x, colour);
            d->dirty = TRUE;
        }
        return DD_OK;
    }
    if (flags & DDBLT_DEPTHFILL) {
        if (d->kind == DX_DEPTH) dx_fill_depth(&d->image, 1.0f);
        return DD_OK;
    }
    if (!s) { dx_missing("dx_missing_blt_kind"); return DD_OK; }
    RECT from = dx_rect(s, sr);
    if (from.right <= from.left || from.bottom <= from.top) return DD_OK;
    BOOL key = (flags & (DDBLT_KEYSRC | DDBLT_KEYSRCOVERRIDE)) != 0;
    if (flags & DDBLT_KEYSRCOVERRIDE && fx) { s->keyed = TRUE; s->key = fx->ddckSrcColorkey.dwColorSpaceLowValue; s->dirty = TRUE; }
    if (dx_gpu_owned(d) || dx_gpu_owned(s)) {
        if (!dx_gpu_owned(d) && !dx_become_target(d)) return DD_OK;
        if (!dx_make_target(d)) return DD_OK;
        if (s->kind == DX_FRONT || s->kind == DX_BACK || s->kind == DX_TARGET) dx_make_target(s);
        const DxImage *image = dx_image_of(s);
        if (!image) return DD_OK;
        D3D11_RECT r = dx_scaled(d, to);
        float sw = (float)s->desc.dwWidth, sh = (float)s->desc.dwHeight;
        if (image == &d->image) { dx_missing("dx_missing_blt_onto_itself"); return DD_OK; }
        dx_copy(&d->image, &r, image, (float)from.left / sw, (float)from.top / sh, (float)from.right / sw, (float)from.bottom / sh, key && s->keyed, TRUE);
        if (d->kind == DX_TEXTURE || d->kind == DX_PLAIN) d->drawn = TRUE;
        return DD_OK;
    }
    if (!dx_ensure_pixels(d) || !s->pixels) return DD_OK;
    LONG tw = to.right - to.left, th = to.bottom - to.top, fw = from.right - from.left, fh = from.bottom - from.top;
    for (LONG y = 0; y < th; ++y) {
        const BYTE *in = s->pixels + (from.top + y * fh / th) * (LONG)s->pitch;
        BYTE *out = d->pixels + (to.top + y) * (LONG)d->pitch;
        for (LONG x = 0; x < tw; ++x) {
            DWORD p = dx_pixel_at(s, in, (UINT)(from.left + x * fw / tw));
            if (key && s->keyed && p == s->key) continue;
            dx_pixel_put(d, out, (UINT)(to.left + x), s->bytes == d->bytes ? p : dx_pack(dx_bgra(s, p), &d->desc.ddpfPixelFormat));
        }
    }
    d->dirty = TRUE;
    return DD_OK;
}
static void dx_flip_present(DxSurface *front);
static HRESULT WINAPI dxs_blt(IDirectDrawSurface *This, LPRECT dr, LPDIRECTDRAWSURFACE src, LPRECT sr, DWORD flags, LPDDBLTFX fx) {
    dx_enter();
    dx_busy_in();
    HRESULT hr = dx_blt(DXS(This), dr, DXS(src), sr, flags, fx);
    dx_busy_out();
    if (DXS(This)->kind == DX_FRONT && !DXS(This)->next) dx_flip_present(DXS(This)); /* (one drawn to while seen) */
    dx_leave();
    return hr;
}
static HRESULT WINAPI dxs_blt_batch(IDirectDrawSurface *This, LPDDBLTBATCH b, DWORD n, DWORD f) { (void)This; (void)b; (void)n; (void)f; dx_missing("dx_missing_blt_batch"); return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dxs_blt_fast(IDirectDrawSurface *This, DWORD x, DWORD y, LPDIRECTDRAWSURFACE src, LPRECT sr, DWORD how) {
    DxSurface *s = DXS(src);
    if (!s) return DDERR_INVALIDPARAMS;
    dx_enter();
    RECT from = dx_rect(s, sr), to = {(LONG)x, (LONG)y, (LONG)x + from.right - from.left, (LONG)y + from.bottom - from.top};
    HRESULT hr = dx_blt(DXS(This), &to, s, &from, (how & DDBLTFAST_SRCCOLORKEY) ? DDBLT_KEYSRC : 0, 0);
    dx_leave();
    return hr;
}
static HRESULT WINAPI dxs_delete_attached(IDirectDrawSurface *This, DWORD f, LPDIRECTDRAWSURFACE z) {
    DxSurface *s = DXS(This);
    (void)f;
    dx_enter();
    if (s->zbuffer && (!z || DXS(z) == s->zbuffer)) { s->zbuffer->lpVtbl->Release((IDirectDrawSurface *)s->zbuffer); s->zbuffer = 0; }
    dx_leave();
    return DD_OK;
}
static HRESULT WINAPI dxs_enum_attached(IDirectDrawSurface *This, LPVOID c, LPDDENUMSURFACESCALLBACK cb) {
    DxSurface *s = DXS(This);
    if (s->next) { ++s->next->refs; cb((IDirectDrawSurface *)s->next, &s->next->desc, c); }
    if (s->zbuffer) { ++s->zbuffer->refs; cb((IDirectDrawSurface *)s->zbuffer, &s->zbuffer->desc, c); }
    return DD_OK;
}
static HRESULT WINAPI dxs_enum_z(IDirectDrawSurface *This, DWORD f, LPVOID c, LPDDENUMSURFACESCALLBACK cb) { (void)This; (void)f; (void)c; (void)cb; return DDERR_UNSUPPORTED; }

static void dx_flip_present(DxSurface *front) {
    if (!dx_gpu.device || dx_gpu.failed) return;
    DxSurface *back = front->next;
    if (back && back->image.target && front->image.target) {
        DxImage t = front->image; front->image = back->image; back->image = t; /* the back buffer's picture is now seen */
        dx_capture(&front->image);
        dx_present(&front->image);
    } else if (front->image.target) {
        dx_capture(&front->image);
        dx_present(&front->image);
    }
}
static HRESULT WINAPI dxs_flip(IDirectDrawSurface *This, LPDIRECTDRAWSURFACE over, DWORD flags) {
    DxSurface *s = DXS(This);
    (void)over; (void)flags;
    if (s->kind != DX_FRONT) { dx_missing("dx_missing_flip_kind"); return DDERR_NOTFLIPPABLE; }
    dx_enter();
    dx_flip_present(s);
    dx_leave();
    return DD_OK;
}
static HRESULT WINAPI dxs_get_attached(IDirectDrawSurface *This, LPDDSCAPS caps, LPDIRECTDRAWSURFACE *out) {
    DxSurface *s = DXS(This), *found = 0;
    DWORD c = caps ? caps->dwCaps : 0;
    dx_enter();
    if ((c & DDSCAPS_ZBUFFER) && s->zbuffer) found = s->zbuffer;
    else if ((c & (DDSCAPS_BACKBUFFER | DDSCAPS_FLIP | DDSCAPS_MIPMAP | DDSCAPS_TEXTURE)) && s->next) found = s->next;
    if (found) ++found->refs;
    *out = (IDirectDrawSurface *)found;
    dx_leave();
    if (!found) dx_missing("dx_missing_attached_surface");
    return found ? DD_OK : DDERR_NOTFOUND;
}
static HRESULT WINAPI dxs_get_blt_status(IDirectDrawSurface *This, DWORD f) { (void)This; (void)f; return DD_OK; }
static HRESULT WINAPI dxs_get_caps(IDirectDrawSurface *This, LPDDSCAPS caps) { *caps = DXS(This)->desc.ddsCaps; return DD_OK; }
static HRESULT WINAPI dxs_get_clipper(IDirectDrawSurface *This, LPDIRECTDRAWCLIPPER *out) {
    DxSurface *s = DXS(This);
    *out = (IDirectDrawClipper *)s->clipper;
    if (s->clipper) ++s->clipper->refs;
    return s->clipper ? DD_OK : DDERR_NOCLIPPERATTACHED;
}
static HRESULT WINAPI dxs_get_key(IDirectDrawSurface *This, DWORD f, LPDDCOLORKEY k) {
    DxSurface *s = DXS(This);
    if (!(f & DDCKEY_SRCBLT) || !s->keyed) return DDERR_NOCOLORKEY;
    k->dwColorSpaceLowValue = k->dwColorSpaceHighValue = s->key;
    return DD_OK;
}
static HRESULT WINAPI dxs_get_dc(IDirectDrawSurface *This, HDC *dc) { (void)This; *dc = 0; dx_missing("dx_missing_surface_dc"); return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dxs_get_flip_status(IDirectDrawSurface *This, DWORD f) { (void)This; (void)f; return DD_OK; }
static HRESULT WINAPI dxs_get_overlay(IDirectDrawSurface *This, LPLONG x, LPLONG y) { (void)This; (void)x; (void)y; return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI dxs_get_palette(IDirectDrawSurface *This, LPDIRECTDRAWPALETTE *out) {
    DxSurface *s = DXS(This);
    *out = (IDirectDrawPalette *)s->palette;
    if (s->palette) ++s->palette->refs;
    return s->palette ? DD_OK : DDERR_NOPALETTEATTACHED;
}
static HRESULT WINAPI dxs_get_format(IDirectDrawSurface *This, LPDDPIXELFORMAT f) { *f = DXS(This)->desc.ddpfPixelFormat; return DD_OK; }
static HRESULT WINAPI dxs_get_desc(IDirectDrawSurface *This, LPDDSURFACEDESC d) {
    if (!d) return DDERR_INVALIDPARAMS;
    DWORD size = d->dwSize;
    *d = DXS(This)->desc;
    d->dwSize = size ? size : sizeof(*d);
    return DD_OK;
}
static HRESULT WINAPI dxs_initialize(IDirectDrawSurface *This, LPDIRECTDRAW dd, LPDDSURFACEDESC d) { (void)This; (void)dd; (void)d; return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dxs_is_lost(IDirectDrawSurface *This) { (void)This; return DD_OK; }
static HRESULT WINAPI dxs_lock(IDirectDrawSurface *This, LPRECT r, LPDDSURFACEDESC d, DWORD flags, HANDLE e) {
    DxSurface *s = DXS(This);
    (void)e;
    if (!d) return DDERR_INVALIDPARAMS;
    dx_enter();
    if (s->kind == DX_DEPTH) { dx_leave(); dx_missing("dx_missing_lock_depth"); return DDERR_UNSUPPORTED; }
    if (!dx_ensure_pixels(s)) { dx_leave(); return DDERR_OUTOFMEMORY; }
    if (dx_gpu_owned(s) && s->image.texture) dx_read_back(s);
    DWORD size = d->dwSize;
    *d = s->desc;
    d->dwSize = size ? size : sizeof(*d);
    d->dwFlags |= DDSD_LPSURFACE | DDSD_PITCH;
    d->lPitch = (LONG)s->pitch;
    RECT at = dx_rect(s, r);
    d->lpSurface = s->pixels + at.top * s->pitch + (UINT)at.left * s->bytes;
    s->desc.dwReserved = flags; /* (how it was locked, until Unlock) */
    dx_leave();
    return DD_OK;
}
static HRESULT WINAPI dxs_release_dc(IDirectDrawSurface *This, HDC dc) { (void)This; (void)dc; return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dxs_restore(IDirectDrawSurface *This) { (void)This; return DD_OK; }
static HRESULT WINAPI dxs_set_clipper(IDirectDrawSurface *This, LPDIRECTDRAWCLIPPER c) {
    DxSurface *s = DXS(This);
    dx_enter();
    if (c) ++((DxClipper *)c)->refs;
    if (s->clipper) s->clipper->lpVtbl->Release((IDirectDrawClipper *)s->clipper);
    s->clipper = (DxClipper *)c;
    dx_leave();
    return DD_OK;
}
static HRESULT WINAPI dxs_set_key(IDirectDrawSurface *This, DWORD f, LPDDCOLORKEY k) {
    DxSurface *s = DXS(This);
    if (!(f & DDCKEY_SRCBLT)) return DD_OK; /* (destination keys and overlays: none in this game) */
    dx_enter();
    s->keyed = k != 0;
    s->key = k ? k->dwColorSpaceLowValue : 0;
    if (k) { s->desc.dwFlags |= DDSD_CKSRCBLT; s->desc.ddckCKSrcBlt = *k; }
    s->dirty = TRUE;
    dx_leave();
    return DD_OK;
}
static HRESULT WINAPI dxs_set_overlay(IDirectDrawSurface *This, LONG x, LONG y) { (void)This; (void)x; (void)y; return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI dxs_set_palette(IDirectDrawSurface *This, LPDIRECTDRAWPALETTE p) {
    DxSurface *s = DXS(This);
    dx_enter();
    if (p) ++((DxPalette *)p)->refs;
    if (s->palette) s->palette->lpVtbl->Release((IDirectDrawPalette *)s->palette);
    s->palette = (DxPalette *)p;
    s->dirty = TRUE;
    dx_leave();
    return DD_OK;
}
static HRESULT WINAPI dxs_unlock(IDirectDrawSurface *This, LPVOID data) {
    DxSurface *s = DXS(This);
    (void)data;
    dx_enter();
    DWORD how = s->desc.dwReserved;
    s->desc.dwReserved = 0;
    if (!(how & DDLOCK_READONLY)) {
        if (dx_gpu_owned(s) && s->image.target) { /* written to what is drawn to: lay it over */
            DxSurface tmp;
            rt_zero(&tmp, sizeof(tmp));
            tmp.desc = s->desc; tmp.pixels = s->pixels; tmp.pitch = s->pitch; tmp.bytes = s->bytes; tmp.dirty = TRUE; tmp.kind = DX_PLAIN;
            dx_upload(&tmp);
            if (tmp.image.view) dx_copy(&s->image, &(D3D11_RECT){0, 0, (LONG)s->image.wide, (LONG)s->image.high}, &tmp.image, 0, 0, 1, 1, FALSE, TRUE);
            dx_image_free(&tmp.image);
            if (s->kind == DX_FRONT && !s->next) dx_flip_present(s);
        } else {
            s->dirty = TRUE;
            if (s->kind == DX_TEXTURE && !s->top && !s->next && s->desc.dwWidth >= 512u && s->bytes == 4u) { /* the mod's pages: not at the first frame they are drawn */
                DXGI_FORMAT native = dx_native_format(s);
                if (!s->image.texture && native != DXGI_FORMAT_UNKNOWN && s->pixels && !s->target && !s->drawn) {
                    /* A new one is made with its pixels, outside the lock: the game's thread draws on meanwhile
                     * (the level's setup makes pages of 16 and 64 MB behind the load screen). */
                    UINT w = s->desc.dwWidth, h = s->desc.dwHeight, pitch = s->pitch;
                    const BYTE *pixels = s->pixels;
                    s->dirty = FALSE;
                    dx_leave();
                    D3D11_TEXTURE2D_DESC t;
                    D3D11_SUBRESOURCE_DATA data = {pixels, pitch, 0};
                    ID3D11Texture2D *texture = 0;
                    ID3D11ShaderResourceView *view = 0;
                    rt_zero(&t, sizeof(t));
                    t.Width = w; t.Height = h; t.MipLevels = 1; t.ArraySize = 1; t.Format = native; t.SampleDesc.Count = 1;
                    t.Usage = D3D11_USAGE_DEFAULT; t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                    ID3D11Device *d = dx_gpu.device;
                    BOOL made = d && d->lpVtbl->CreateTexture2D(d, &t, &data, &texture) >= 0 && d->lpVtbl->CreateShaderResourceView(d, (ID3D11Resource *)texture, 0, &view) >= 0;
                    dx_enter();
                    if (made && !s->image.texture && !s->dirty) {
                        s->image.texture = texture; s->image.view = view; s->image.wide = w; s->image.high = h; s->image.levels = 1; s->image.format = native;
                        texture = 0; view = 0;
                    } else s->dirty = TRUE; /* (written again meanwhile, or not made: as before, when it is drawn) */
                    if (view) view->lpVtbl->Release(view);
                    if (texture) texture->lpVtbl->Release(texture);
                } else dx_upload(s);
            }
        }
    }
    dx_leave();
    return DD_OK;
}
static HRESULT WINAPI dxs_update_overlay(IDirectDrawSurface *This, LPRECT a, LPDIRECTDRAWSURFACE b, LPRECT c, DWORD f, LPDDOVERLAYFX x) { (void)This; (void)a; (void)b; (void)c; (void)f; (void)x; return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI dxs_update_overlay_display(IDirectDrawSurface *This, DWORD f) { (void)This; (void)f; return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI dxs_update_overlay_z(IDirectDrawSurface *This, DWORD f, LPDIRECTDRAWSURFACE r) { (void)This; (void)f; (void)r; return DDERR_NOTAOVERLAYSURFACE; }

static IDirectDrawSurfaceVtbl dx_surface_vtbl = {
    dxs_qi, dxs_addref, dxs_release, dxs_add_attached, dxs_add_dirty, dxs_blt, dxs_blt_batch, dxs_blt_fast, dxs_delete_attached,
    dxs_enum_attached, dxs_enum_z, dxs_flip, dxs_get_attached, dxs_get_blt_status, dxs_get_caps, dxs_get_clipper, dxs_get_key,
    dxs_get_dc, dxs_get_flip_status, dxs_get_overlay, dxs_get_palette, dxs_get_format, dxs_get_desc, dxs_initialize, dxs_is_lost,
    dxs_lock, dxs_release_dc, dxs_restore, dxs_set_clipper, dxs_set_key, dxs_set_overlay, dxs_set_palette, dxs_unlock,
    dxs_update_overlay, dxs_update_overlay_display, dxs_update_overlay_z};

/* --- IDirectDrawSurface2: the same surface, three methods more ------------------------------------ */
#define DX2S(This) ((IDirectDrawSurface *)((DxFace2 *)(This))->owner)
static HRESULT WINAPI dxs2_qi(IDirectDrawSurface2 *This, REFIID riid, void **out) { return dxs_qi(DX2S(This), riid, out); }
static ULONG WINAPI dxs2_addref(IDirectDrawSurface2 *This) { return dxs_addref(DX2S(This)); }
static ULONG WINAPI dxs2_release(IDirectDrawSurface2 *This) { return dxs_release(DX2S(This)); }
static HRESULT WINAPI dxs2_add_attached(IDirectDrawSurface2 *This, LPDIRECTDRAWSURFACE2 z) { return dxs_add_attached(DX2S(This), (LPDIRECTDRAWSURFACE)z); }
static HRESULT WINAPI dxs2_add_dirty(IDirectDrawSurface2 *This, LPRECT r) { return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dxs2_blt(IDirectDrawSurface2 *This, LPRECT dr, LPDIRECTDRAWSURFACE2 src, LPRECT sr, DWORD f, LPDDBLTFX fx) { return dxs_blt(DX2S(This), dr, (LPDIRECTDRAWSURFACE)src, sr, f, fx); }
static HRESULT WINAPI dxs2_blt_batch(IDirectDrawSurface2 *This, LPDDBLTBATCH b, DWORD n, DWORD f) { return dxs_blt_batch(DX2S(This), b, n, f); }
static HRESULT WINAPI dxs2_blt_fast(IDirectDrawSurface2 *This, DWORD x, DWORD y, LPDIRECTDRAWSURFACE2 src, LPRECT sr, DWORD how) { return dxs_blt_fast(DX2S(This), x, y, (LPDIRECTDRAWSURFACE)src, sr, how); }
static HRESULT WINAPI dxs2_delete_attached(IDirectDrawSurface2 *This, DWORD f, LPDIRECTDRAWSURFACE2 z) { return dxs_delete_attached(DX2S(This), f, (LPDIRECTDRAWSURFACE)z); }
static HRESULT WINAPI dxs2_enum_attached(IDirectDrawSurface2 *This, LPVOID c, LPDDENUMSURFACESCALLBACK cb) { return dxs_enum_attached(DX2S(This), c, cb); }
static HRESULT WINAPI dxs2_enum_z(IDirectDrawSurface2 *This, DWORD f, LPVOID c, LPDDENUMSURFACESCALLBACK cb) { return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dxs2_flip(IDirectDrawSurface2 *This, LPDIRECTDRAWSURFACE2 over, DWORD f) { return dxs_flip(DX2S(This), (LPDIRECTDRAWSURFACE)over, f); }
static HRESULT WINAPI dxs2_get_attached(IDirectDrawSurface2 *This, LPDDSCAPS caps, LPDIRECTDRAWSURFACE2 *out) {
    LPDIRECTDRAWSURFACE found = 0;
    HRESULT hr = dxs_get_attached(DX2S(This), caps, &found);
    *out = found ? (LPDIRECTDRAWSURFACE2)&((DxSurface *)found)->face2 : 0;
    return hr;
}
static HRESULT WINAPI dxs2_get_blt_status(IDirectDrawSurface2 *This, DWORD f) { return DD_OK; }
static HRESULT WINAPI dxs2_get_caps(IDirectDrawSurface2 *This, LPDDSCAPS c) { return dxs_get_caps(DX2S(This), c); }
static HRESULT WINAPI dxs2_get_clipper(IDirectDrawSurface2 *This, LPDIRECTDRAWCLIPPER *c) { return dxs_get_clipper(DX2S(This), c); }
static HRESULT WINAPI dxs2_get_key(IDirectDrawSurface2 *This, DWORD f, LPDDCOLORKEY k) { return dxs_get_key(DX2S(This), f, k); }
static HRESULT WINAPI dxs2_get_dc(IDirectDrawSurface2 *This, HDC *dc) { return dxs_get_dc(DX2S(This), dc); }
static HRESULT WINAPI dxs2_get_flip_status(IDirectDrawSurface2 *This, DWORD f) { return DD_OK; }
static HRESULT WINAPI dxs2_get_overlay(IDirectDrawSurface2 *This, LPLONG x, LPLONG y) { return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI dxs2_get_palette(IDirectDrawSurface2 *This, LPDIRECTDRAWPALETTE *p) { return dxs_get_palette(DX2S(This), p); }
static HRESULT WINAPI dxs2_get_format(IDirectDrawSurface2 *This, LPDDPIXELFORMAT f) { return dxs_get_format(DX2S(This), f); }
static HRESULT WINAPI dxs2_get_desc(IDirectDrawSurface2 *This, LPDDSURFACEDESC d) { return dxs_get_desc(DX2S(This), d); }
static HRESULT WINAPI dxs2_initialize(IDirectDrawSurface2 *This, LPDIRECTDRAW dd, LPDDSURFACEDESC d) { return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dxs2_is_lost(IDirectDrawSurface2 *This) { return DD_OK; }
static HRESULT WINAPI dxs2_lock(IDirectDrawSurface2 *This, LPRECT r, LPDDSURFACEDESC d, DWORD f, HANDLE e) { return dxs_lock(DX2S(This), r, d, f, e); }
static HRESULT WINAPI dxs2_release_dc(IDirectDrawSurface2 *This, HDC dc) { return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dxs2_restore(IDirectDrawSurface2 *This) { return DD_OK; }
static HRESULT WINAPI dxs2_set_clipper(IDirectDrawSurface2 *This, LPDIRECTDRAWCLIPPER c) { return dxs_set_clipper(DX2S(This), c); }
static HRESULT WINAPI dxs2_set_key(IDirectDrawSurface2 *This, DWORD f, LPDDCOLORKEY k) { return dxs_set_key(DX2S(This), f, k); }
static HRESULT WINAPI dxs2_set_overlay(IDirectDrawSurface2 *This, LONG x, LONG y) { return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI dxs2_set_palette(IDirectDrawSurface2 *This, LPDIRECTDRAWPALETTE p) { return dxs_set_palette(DX2S(This), p); }
static HRESULT WINAPI dxs2_unlock(IDirectDrawSurface2 *This, LPVOID d) { return dxs_unlock(DX2S(This), d); }
static HRESULT WINAPI dxs2_update_overlay(IDirectDrawSurface2 *This, LPRECT a, LPDIRECTDRAWSURFACE2 b, LPRECT c, DWORD f, LPDDOVERLAYFX x) { return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI dxs2_update_overlay_display(IDirectDrawSurface2 *This, DWORD f) { return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI dxs2_update_overlay_z(IDirectDrawSurface2 *This, DWORD f, LPDIRECTDRAWSURFACE2 r) { return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI dxs2_get_dd(IDirectDrawSurface2 *This, LPVOID *dd) { *dd = &dx_draw_object; ++dx_draw_object.refs; return DD_OK; }
static HRESULT WINAPI dxs2_page_lock(IDirectDrawSurface2 *This, DWORD f) { return DD_OK; }
static HRESULT WINAPI dxs2_page_unlock(IDirectDrawSurface2 *This, DWORD f) { return DD_OK; }
static IDirectDrawSurface2Vtbl dx_surface2_vtbl = {
    dxs2_qi, dxs2_addref, dxs2_release, dxs2_add_attached, dxs2_add_dirty, dxs2_blt, dxs2_blt_batch, dxs2_blt_fast, dxs2_delete_attached,
    dxs2_enum_attached, dxs2_enum_z, dxs2_flip, dxs2_get_attached, dxs2_get_blt_status, dxs2_get_caps, dxs2_get_clipper, dxs2_get_key,
    dxs2_get_dc, dxs2_get_flip_status, dxs2_get_overlay, dxs2_get_palette, dxs2_get_format, dxs2_get_desc, dxs2_initialize, dxs2_is_lost,
    dxs2_lock, dxs2_release_dc, dxs2_restore, dxs2_set_clipper, dxs2_set_key, dxs2_set_overlay, dxs2_set_palette, dxs2_unlock,
    dxs2_update_overlay, dxs2_update_overlay_display, dxs2_update_overlay_z, dxs2_get_dd, dxs2_page_lock, dxs2_page_unlock};

static DxSurface *dx_surface_new(UINT kind, const DDSURFACEDESC *asked, UINT wide, UINT high, DWORD caps) {
    DxSurface *s = (DxSurface *)dx_alloc(sizeof(DxSurface));
    if (!s) return 0;
    s->lpVtbl = &dx_surface_vtbl;
    s->face.lpVtbl = &dx_texture_vtbl; s->face.owner = s;
    s->face2.lpVtbl = &dx_surface2_vtbl; s->face2.owner = s;
    s->refs = 1;
    s->kind = kind;
    s->desc.dwSize = sizeof(s->desc);
    s->desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    s->desc.dwWidth = wide; s->desc.dwHeight = high;
    s->desc.ddsCaps.dwCaps = caps;
    if (kind == DX_DEPTH) {
        DWORD bits = asked && (asked->dwFlags & DDSD_ZBUFFERBITDEPTH) ? asked->dwZBufferBitDepth : 16;
        s->desc.dwFlags = (s->desc.dwFlags & ~DDSD_PIXELFORMAT) | DDSD_ZBUFFERBITDEPTH;
        s->desc.dwZBufferBitDepth = bits;
        s->bytes = bits / 8u;
    } else {
        if (asked && (asked->dwFlags & DDSD_PIXELFORMAT) && asked->ddpfPixelFormat.dwSize) s->desc.ddpfPixelFormat = asked->ddpfPixelFormat;
        else dx_mode_format(&s->desc.ddpfPixelFormat);
        const DDPIXELFORMAT *f = &s->desc.ddpfPixelFormat;
        s->bytes = (f->dwFlags & DDPF_PALETTEINDEXED8) ? 1u : (f->dwRGBBitCount ? f->dwRGBBitCount / 8u : 2u);
        s->alpha = (f->dwFlags & DDPF_ALPHAPIXELS) != 0;
    }
    if (asked && (asked->dwFlags & DDSD_CKSRCBLT)) { s->keyed = TRUE; s->key = asked->ddckCKSrcBlt.dwColorSpaceLowValue; s->desc.dwFlags |= DDSD_CKSRCBLT; s->desc.ddckCKSrcBlt = asked->ddckCKSrcBlt; }
    s->pitch = (wide * s->bytes + 3u) & ~3u;
    s->desc.dwFlags |= DDSD_PITCH;
    s->desc.lPitch = (LONG)s->pitch;
    return s;
}

/* --- IDirectDrawPalette, IDirectDrawClipper -------------------------------------------------------- */
static HRESULT WINAPI dxp_qi(IDirectDrawPalette *This, REFIID riid, void **out) { (void)riid; *out = This; ++((DxPalette *)This)->refs; return S_OK; }
static ULONG WINAPI dxp_addref(IDirectDrawPalette *This) { return (ULONG)InterlockedIncrement(&((DxPalette *)This)->refs); }
static ULONG WINAPI dxp_release(IDirectDrawPalette *This) { LONG n = InterlockedDecrement(&((DxPalette *)This)->refs); if (n <= 0) dx_free(This); return n > 0 ? (ULONG)n : 0; }
static HRESULT WINAPI dxp_get_caps(IDirectDrawPalette *This, LPDWORD caps) { (void)This; *caps = DDPCAPS_8BIT | DDPCAPS_ALLOW256; return DD_OK; }
static HRESULT WINAPI dxp_get_entries(IDirectDrawPalette *This, DWORD f, DWORD base, DWORD n, LPPALETTEENTRY e) {
    (void)f;
    for (DWORD i = 0; i < n && base + i < 256; ++i) e[i] = ((DxPalette *)This)->entries[base + i];
    return DD_OK;
}
static HRESULT WINAPI dxp_initialize(IDirectDrawPalette *This, LPDIRECTDRAW dd, DWORD f, LPPALETTEENTRY e) { (void)This; (void)dd; (void)f; (void)e; return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dxp_set_entries(IDirectDrawPalette *This, DWORD f, DWORD base, DWORD n, LPPALETTEENTRY e) {
    DxPalette *p = (DxPalette *)This;
    (void)f;
    dx_enter();
    for (DWORD i = 0; i < n && base + i < 256; ++i) p->entries[base + i] = e[i];
    ++p->version;
    dx_leave();
    return DD_OK;
}
static IDirectDrawPaletteVtbl dx_palette_vtbl = {dxp_qi, dxp_addref, dxp_release, dxp_get_caps, dxp_get_entries, dxp_initialize, dxp_set_entries};

static HRESULT WINAPI dxc_qi(IDirectDrawClipper *This, REFIID riid, void **out) { (void)riid; *out = This; ++((DxClipper *)This)->refs; return S_OK; }
static ULONG WINAPI dxc_addref(IDirectDrawClipper *This) { return (ULONG)InterlockedIncrement(&((DxClipper *)This)->refs); }
static ULONG WINAPI dxc_release(IDirectDrawClipper *This) { LONG n = InterlockedDecrement(&((DxClipper *)This)->refs); if (n <= 0) dx_free(This); return n > 0 ? (ULONG)n : 0; }
static HRESULT WINAPI dxc_get_list(IDirectDrawClipper *This, LPRECT r, LPRGNDATA d, LPDWORD n) { (void)This; (void)r; (void)d; (void)n; dx_missing("dx_missing_clip_list"); return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dxc_get_hwnd(IDirectDrawClipper *This, HWND *w) { *w = ((DxClipper *)This)->window; return DD_OK; }
static HRESULT WINAPI dxc_initialize(IDirectDrawClipper *This, LPDIRECTDRAW dd, DWORD f) { (void)This; (void)dd; (void)f; return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dxc_changed(IDirectDrawClipper *This, WINBOOL *c) { (void)This; *c = FALSE; return DD_OK; }
static HRESULT WINAPI dxc_set_list(IDirectDrawClipper *This, LPRGNDATA d, DWORD f) { (void)This; (void)d; (void)f; return DD_OK; }
static HRESULT WINAPI dxc_set_hwnd(IDirectDrawClipper *This, DWORD f, HWND w) { (void)f; ((DxClipper *)This)->window = w; return DD_OK; }
static IDirectDrawClipperVtbl dx_clipper_vtbl = {dxc_qi, dxc_addref, dxc_release, dxc_get_list, dxc_get_hwnd, dxc_initialize, dxc_changed, dxc_set_list, dxc_set_hwnd};

/* --- IDirectDraw ------------------------------------------------------------------------------- */
#define DXD(This) (&dx_draw_object) /* (one object, seen as IDirectDraw or IDirectDraw2) */
static HRESULT WINAPI dxd_qi(IDirectDraw *This, REFIID riid, void **out) {
    *out = 0;
    if (dx_guid_is(riid, &dx_iid_unknown) || dx_guid_is(riid, &dx_iid_ddraw)) { *out = This; ++DXD(This)->refs; return S_OK; }
    if (dx_guid_is(riid, &dx_iid_d3d)) { *out = dx_d3d_get(); return S_OK; }
    if (dx_guid_is(riid, &dx_iid_ddraw2)) { *out = &dx_draw2_object; ++dx_draw_object.refs; return S_OK; }
    wo_render_event("dx_missing_ddraw_interface", riid->Data1);
    return E_NOINTERFACE;
}
static ULONG WINAPI dxd_addref(IDirectDraw *This) { return (ULONG)InterlockedIncrement(&DXD(This)->refs); }
static ULONG WINAPI dxd_release(IDirectDraw *This) { LONG n = InterlockedDecrement(&DXD(This)->refs); return n > 0 ? (ULONG)n : 0; }
static HRESULT WINAPI dxd_compact(IDirectDraw *This) { (void)This; return DD_OK; }
static HRESULT WINAPI dxd_create_clipper(IDirectDraw *This, DWORD f, LPDIRECTDRAWCLIPPER *out, IUnknown *outer) {
    (void)This; (void)f; (void)outer;
    DxClipper *c = (DxClipper *)dx_alloc(sizeof(DxClipper));
    if (!c) return DDERR_OUTOFMEMORY;
    c->lpVtbl = &dx_clipper_vtbl; c->refs = 1;
    *out = (IDirectDrawClipper *)c;
    return DD_OK;
}
static HRESULT WINAPI dxd_create_palette(IDirectDraw *This, DWORD f, LPPALETTEENTRY e, LPDIRECTDRAWPALETTE *out, IUnknown *outer) {
    (void)This; (void)outer;
    DxPalette *p = (DxPalette *)dx_alloc(sizeof(DxPalette));
    if (!p) return DDERR_OUTOFMEMORY;
    p->lpVtbl = &dx_palette_vtbl; p->refs = 1;
    UINT n = (f & DDPCAPS_8BIT) ? 256 : ((f & DDPCAPS_4BIT) ? 16 : 256);
    for (UINT i = 0; e && i < n; ++i) p->entries[i] = e[i];
    *out = (IDirectDrawPalette *)p;
    return DD_OK;
}
static HRESULT WINAPI dxd_create_surface(IDirectDraw *This, LPDDSURFACEDESC asked, LPDIRECTDRAWSURFACE *out, IUnknown *outer) {
    (void)This; (void)outer;
    if (!asked || !out) return DDERR_INVALIDPARAMS;
    dx_enter();
    DWORD caps = (asked->dwFlags & DDSD_CAPS) ? asked->ddsCaps.dwCaps : 0;
    UINT wide = (asked->dwFlags & DDSD_WIDTH) ? asked->dwWidth : dx_draw_object.wide;
    UINT high = (asked->dwFlags & DDSD_HEIGHT) ? asked->dwHeight : dx_draw_object.high;
    DxSurface *s = 0;
    if (!(caps & (DDSCAPS_SYSTEMMEMORY | DDSCAPS_VIDEOMEMORY))) caps |= DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM;
    if (caps & DDSCAPS_PRIMARYSURFACE) {
        s = dx_surface_new(DX_FRONT, 0, dx_draw_object.wide, dx_draw_object.high, caps | DDSCAPS_FRONTBUFFER | DDSCAPS_VISIBLE);
        if (s && dx_gpu.device) dx_make_target(s);
        if (s && (caps & DDSCAPS_FLIP) && (asked->dwFlags & DDSD_BACKBUFFERCOUNT) && asked->dwBackBufferCount) {
            DWORD bc = (caps & ~(DDSCAPS_PRIMARYSURFACE | DDSCAPS_FRONTBUFFER | DDSCAPS_VISIBLE)) | DDSCAPS_BACKBUFFER | DDSCAPS_3DDEVICE;
            DxSurface *b = dx_surface_new(DX_BACK, 0, dx_draw_object.wide, dx_draw_object.high, bc);
            if (b) { b->top = s; s->next = b; if (dx_gpu.device) dx_make_target(b); }
            s->desc.dwFlags |= DDSD_BACKBUFFERCOUNT; s->desc.dwBackBufferCount = 1;
            if (asked->dwBackBufferCount > 1) dx_missing("dx_missing_more_back_buffers");
        }
    } else if (caps & DDSCAPS_ZBUFFER) {
        s = dx_surface_new(DX_DEPTH, asked, wide, high, caps);
    } else if (caps & DDSCAPS_TEXTURE) {
        UINT levels = (caps & DDSCAPS_MIPMAP) && (asked->dwFlags & DDSD_MIPMAPCOUNT) ? asked->dwMipMapCount : 1;
        s = dx_surface_new((caps & DDSCAPS_3DDEVICE) ? DX_TARGET : DX_TEXTURE, asked, wide, high, caps);
        if (s && levels > 1) {
            s->desc.dwFlags |= DDSD_MIPMAPCOUNT; s->desc.dwMipMapCount = levels;
            DxSurface *last = s;
            for (UINT l = 1; l < levels && (wide >> l) && (high >> l); ++l) {
                DxSurface *m = dx_surface_new(DX_TEXTURE, asked, wide >> l, high >> l, caps);
                if (!m) break;
                m->top = s; m->level = l; m->desc.dwMipMapCount = levels - l;
                last->next = m; last = m;
            }
        }
        if (s && s->kind == DX_TARGET && dx_gpu.device) dx_make_target(s);
    } else {
        s = dx_surface_new((caps & DDSCAPS_3DDEVICE) ? DX_TARGET : DX_PLAIN, asked, wide, high, caps);
        if (s && s->kind == DX_TARGET && dx_gpu.device) dx_make_target(s);
    }
    *out = (IDirectDrawSurface *)s;
    dx_leave();
    return s ? DD_OK : DDERR_OUTOFMEMORY;
}
static HRESULT WINAPI dxd_duplicate(IDirectDraw *This, LPDIRECTDRAWSURFACE a, LPDIRECTDRAWSURFACE *b) { (void)This; (void)a; (void)b; dx_missing("dx_missing_duplicate_surface"); return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dxd_enum_modes(IDirectDraw *This, DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMMODESCALLBACK cb) {
    (void)This; (void)f; (void)d;
    static const UINT modes[][3] = {{640, 480, 16}, {640, 480, 32}, {800, 600, 16}, {1024, 768, 16}};
    for (UINT i = 0; i < 4; ++i) {
        DDSURFACEDESC m;
        rt_zero(&m, sizeof(m));
        m.dwSize = sizeof(m); m.dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT | DDSD_PITCH | DDSD_REFRESHRATE;
        m.dwWidth = modes[i][0]; m.dwHeight = modes[i][1]; m.lPitch = (LONG)(modes[i][0] * modes[i][2] / 8u); m.dwRefreshRate = 60;
        if (modes[i][2] == 32) dx_format(&m.ddpfPixelFormat, 32, 0xff0000u, 0xff00u, 0xffu, 0); else dx_format(&m.ddpfPixelFormat, 16, 0xf800u, 0x7e0u, 0x1fu, 0);
        if (cb(&m, c) == DDENUMRET_CANCEL) break;
    }
    return DD_OK;
}
static HRESULT WINAPI dxd_enum_surfaces(IDirectDraw *This, DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMSURFACESCALLBACK cb) { (void)This; (void)f; (void)d; (void)c; (void)cb; dx_missing("dx_missing_enum_surfaces"); return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dxd_flip_to_gdi(IDirectDraw *This) { (void)This; return DD_OK; }
static void dx_caps(DDCAPS *c) {
    DWORD size = c->dwSize;
    rt_zero(c, size && size <= sizeof(*c) ? size : sizeof(*c));
    c->dwSize = size ? size : sizeof(*c);
    c->dwCaps = DDCAPS_3D | DDCAPS_BLT | DDCAPS_BLTSTRETCH | DDCAPS_BLTCOLORFILL | DDCAPS_BLTDEPTHFILL | DDCAPS_COLORKEY | DDCAPS_ALPHA | DDCAPS_CANBLTSYSMEM;
    c->dwCaps2 = DDCAPS2_WIDESURFACES | DDCAPS2_CANRENDERWINDOWED;
    c->dwCKeyCaps = DDCKEYCAPS_SRCBLT;
    c->dwFXCaps = DDFXCAPS_BLTSTRETCHX | DDFXCAPS_BLTSTRETCHY | DDFXCAPS_BLTSHRINKX | DDFXCAPS_BLTSHRINKY;
    c->dwVidMemTotal = c->dwVidMemFree = 0x40000000u;
    c->ddsCaps.dwCaps = DDSCAPS_3DDEVICE | DDSCAPS_TEXTURE | DDSCAPS_ZBUFFER | DDSCAPS_FLIP | DDSCAPS_PRIMARYSURFACE | DDSCAPS_OFFSCREENPLAIN |
                        DDSCAPS_BACKBUFFER | DDSCAPS_FRONTBUFFER | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM | DDSCAPS_MIPMAP | DDSCAPS_COMPLEX;
    c->dwZBufferBitDepths = DDBD_16 | DDBD_24 | DDBD_32;
}
static HRESULT WINAPI dxd_get_caps(IDirectDraw *This, LPDDCAPS hw, LPDDCAPS hel) {
    (void)This;
    if (hw) dx_caps(hw);
    if (hel) dx_caps(hel);
    return DD_OK;
}
static HRESULT WINAPI dxd_get_mode(IDirectDraw *This, LPDDSURFACEDESC d) {
    DWORD size = d->dwSize;
    rt_zero(d, sizeof(*d));
    d->dwSize = size ? size : sizeof(*d);
    d->dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT | DDSD_PITCH | DDSD_REFRESHRATE;
    d->dwWidth = DXD(This)->wide; d->dwHeight = DXD(This)->high; d->dwRefreshRate = 60;
    dx_mode_format(&d->ddpfPixelFormat);
    d->lPitch = (LONG)(d->dwWidth * d->ddpfPixelFormat.dwRGBBitCount / 8u);
    return DD_OK;
}
static HRESULT WINAPI dxd_get_fourcc(IDirectDraw *This, LPDWORD n, LPDWORD codes) { (void)This; (void)codes; if (n) *n = 0; return DD_OK; }
static HRESULT WINAPI dxd_get_gdi(IDirectDraw *This, LPDIRECTDRAWSURFACE *s) { (void)This; *s = 0; dx_missing("dx_missing_gdi_surface"); return DDERR_NOTFOUND; }
static HRESULT WINAPI dxd_get_frequency(IDirectDraw *This, LPDWORD hz) {
    (void)This;
    DEVMODEW m;
    rt_zero(&m, sizeof(m)); m.dmSize = sizeof(m);
    *hz = EnumDisplaySettingsW(0, ENUM_CURRENT_SETTINGS, &m) ? m.dmDisplayFrequency : 60;
    return DD_OK;
}
static HRESULT WINAPI dxd_get_scanline(IDirectDraw *This, LPDWORD l) { (void)This; *l = 0; return DDERR_VERTICALBLANKINPROGRESS; }
static HRESULT WINAPI dxd_get_vb_status(IDirectDraw *This, WINBOOL *b) { (void)This; *b = TRUE; return DD_OK; }
static HRESULT WINAPI dxd_initialize(IDirectDraw *This, GUID *g) { (void)This; (void)g; return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dxd_restore_mode(IDirectDraw *This) { (void)This; return DD_OK; }
static HRESULT WINAPI dxd_set_level(IDirectDraw *This, HWND w, DWORD f) { (void)f; if (w) DXD(This)->window = w; return DD_OK; }
static HRESULT WINAPI dxd_set_mode(IDirectDraw *This, DWORD w, DWORD h, DWORD bpp) {
    DxDraw *d = DXD(This);
    dx_enter();
    d->wide = w; d->high = h; d->bpp = bpp;
    if (!dx_gpu.device && d->window) dx_gpu_start(d->window, w, h);
    else { dx_gpu.logical_w = w; dx_gpu.logical_h = h; }
    wo_render_event("dx_mode_width", w);
    wo_render_event("dx_mode_bits", bpp);
    dx_leave();
    return dx_gpu.failed ? DDERR_GENERIC : DD_OK;
}
static HRESULT WINAPI dxd_wait_vb(IDirectDraw *This, DWORD f, HANDLE e) { (void)This; (void)f; (void)e; return DD_OK; }
static IDirectDrawVtbl dx_ddraw_vtbl = {
    dxd_qi, dxd_addref, dxd_release, dxd_compact, dxd_create_clipper, dxd_create_palette, dxd_create_surface, dxd_duplicate,
    dxd_enum_modes, dxd_enum_surfaces, dxd_flip_to_gdi, dxd_get_caps, dxd_get_mode, dxd_get_fourcc, dxd_get_gdi, dxd_get_frequency,
    dxd_get_scanline, dxd_get_vb_status, dxd_initialize, dxd_restore_mode, dxd_set_level, dxd_set_mode, dxd_wait_vb};

/* --- IDirectDraw2: the same object ----------------------------------------------------------- */
#define DX1 ((IDirectDraw *)&dx_draw_object)
static HRESULT WINAPI dx2_qi(IDirectDraw2 *This, REFIID riid, void **out) { return dxd_qi(DX1, riid, out); }
static ULONG WINAPI dx2_addref(IDirectDraw2 *This) { return dxd_addref(DX1); }
static ULONG WINAPI dx2_release(IDirectDraw2 *This) { return dxd_release(DX1); }
static HRESULT WINAPI dx2_compact(IDirectDraw2 *This) { return DD_OK; }
static HRESULT WINAPI dx2_create_clipper(IDirectDraw2 *This, DWORD f, LPDIRECTDRAWCLIPPER *out, IUnknown *o) { return dxd_create_clipper(DX1, f, out, o); }
static HRESULT WINAPI dx2_create_palette(IDirectDraw2 *This, DWORD f, LPPALETTEENTRY e, LPDIRECTDRAWPALETTE *out, IUnknown *o) { return dxd_create_palette(DX1, f, e, out, o); }
static HRESULT WINAPI dx2_create_surface(IDirectDraw2 *This, LPDDSURFACEDESC d, LPDIRECTDRAWSURFACE *out, IUnknown *o) { return dxd_create_surface(DX1, d, out, o); }
static HRESULT WINAPI dx2_duplicate(IDirectDraw2 *This, LPDIRECTDRAWSURFACE a, LPDIRECTDRAWSURFACE *b) { return dxd_duplicate(DX1, a, b); }
static HRESULT WINAPI dx2_enum_modes(IDirectDraw2 *This, DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMMODESCALLBACK cb) { return dxd_enum_modes(DX1, f, d, c, cb); }
static HRESULT WINAPI dx2_enum_surfaces(IDirectDraw2 *This, DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMSURFACESCALLBACK cb) { return dxd_enum_surfaces(DX1, f, d, c, cb); }
static HRESULT WINAPI dx2_flip_to_gdi(IDirectDraw2 *This) { return DD_OK; }
static HRESULT WINAPI dx2_get_caps(IDirectDraw2 *This, LPDDCAPS a, LPDDCAPS b) { return dxd_get_caps(DX1, a, b); }
static HRESULT WINAPI dx2_get_mode(IDirectDraw2 *This, LPDDSURFACEDESC d) { return dxd_get_mode(DX1, d); }
static HRESULT WINAPI dx2_get_fourcc(IDirectDraw2 *This, LPDWORD n, LPDWORD c) { return dxd_get_fourcc(DX1, n, c); }
static HRESULT WINAPI dx2_get_gdi(IDirectDraw2 *This, LPDIRECTDRAWSURFACE *s) { return dxd_get_gdi(DX1, s); }
static HRESULT WINAPI dx2_get_frequency(IDirectDraw2 *This, LPDWORD hz) { return dxd_get_frequency(DX1, hz); }
static HRESULT WINAPI dx2_get_scanline(IDirectDraw2 *This, LPDWORD l) { return dxd_get_scanline(DX1, l); }
static HRESULT WINAPI dx2_get_vb_status(IDirectDraw2 *This, WINBOOL *b) { return dxd_get_vb_status(DX1, b); }
static HRESULT WINAPI dx2_initialize(IDirectDraw2 *This, GUID *g) { return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dx2_restore_mode(IDirectDraw2 *This) { return DD_OK; }
static HRESULT WINAPI dx2_set_level(IDirectDraw2 *This, HWND w, DWORD f) { return dxd_set_level(DX1, w, f); }
static HRESULT WINAPI dx2_set_mode(IDirectDraw2 *This, DWORD w, DWORD h, DWORD bpp, DWORD hz, DWORD f) { return dxd_set_mode(DX1, w, h, bpp); }
static HRESULT WINAPI dx2_wait_vb(IDirectDraw2 *This, DWORD f, HANDLE e) { return DD_OK; }
static HRESULT WINAPI dx2_get_video_memory(IDirectDraw2 *This, LPDDSCAPS caps, LPDWORD total, LPDWORD free_bytes) {
    if (total) *total = 0x40000000u;
    if (free_bytes) *free_bytes = 0x40000000u;
    return DD_OK;
}
static IDirectDraw2Vtbl dx_ddraw2_vtbl = {
    dx2_qi, dx2_addref, dx2_release, dx2_compact, dx2_create_clipper, dx2_create_palette, dx2_create_surface, dx2_duplicate,
    dx2_enum_modes, dx2_enum_surfaces, dx2_flip_to_gdi, dx2_get_caps, dx2_get_mode, dx2_get_fourcc, dx2_get_gdi, dx2_get_frequency,
    dx2_get_scanline, dx2_get_vb_status, dx2_initialize, dx2_restore_mode, dx2_set_level, dx2_set_mode, dx2_wait_vb, dx2_get_video_memory};

/* --- The game's two DirectDraw imports, replaced ----------------------------------------------- */
static HRESULT WINAPI dx_direct_draw_create(GUID *guid, LPDIRECTDRAW *out, IUnknown *outer) {
    (void)guid; (void)outer;
    if (!out) return DDERR_INVALIDPARAMS;
    dx_draw_object.lpVtbl = &dx_ddraw_vtbl;
    dx_draw2_object.lpVtbl = &dx_ddraw2_vtbl;
    ++dx_draw_object.refs;
    if (!dx_draw_object.wide) { dx_draw_object.wide = 640; dx_draw_object.high = 480; dx_draw_object.bpp = 16; }
    *out = (IDirectDraw *)&dx_draw_object;
    wo_render_event("dx_renderer", 11);
    return DD_OK;
}
static WINBOOL WINAPI dx_direct_draw_enumerate(LPDDENUMCALLBACKA cb, LPVOID context) {
    if (cb) cb(0, (LPSTR) "Primary Display Driver", (LPSTR) "display", context);
    return DD_OK;
}
/* From DllMain (wohd.c), before the game's code runs: with WO4K_RENDERER=d3d11, the game's DirectDraw is this one. */
BOOL wo_dx_install(BYTE *image);
BOOL wo_dx_install(BYTE *image) {
    WCHAR want[16];
    DWORD n = GetEnvironmentVariableW(L"WO4K_RENDERER", want, 16);
    if (n != 5 || (want[0] | 32) != L'd' || want[1] != L'3' || (want[2] | 32) != L'd' || want[3] != L'1' || want[4] != L'1') return FALSE;
    void **create = (void **)(image + 0x7ce300), **enumerate = (void **)(image + 0x7ce304);
    HMODULE ddraw = GetModuleHandleW(L"ddraw.dll");
    if (!ddraw || *create != (void *)GetProcAddress(ddraw, "DirectDrawCreate") || *enumerate != (void *)GetProcAddress(ddraw, "DirectDrawEnumerateA")) return FALSE;
    DWORD was;
    if (!VirtualProtect(create, 8, PAGE_READWRITE, &was)) return FALSE;
    *create = (void *)dx_direct_draw_create;
    *enumerate = (void *)dx_direct_draw_enumerate;
    VirtualProtect(create, 8, was, &was);
    InitializeCriticalSection(&dx_lock);
    dx_on = TRUE;
    n = GetEnvironmentVariableW(L"WO4K_RENDERER_CAPTURE", dx_capture_dir, MAX_PATH);
    if (n >= MAX_PATH - 24) dx_capture_dir[0] = 0;
    WCHAR busy[4];
    if (GetEnvironmentVariableW(L"WO4K_RENDERER_GPUBUSY", busy, 4) == 1 && busy[0] == L'1') dx_busy.on = TRUE;
    WCHAR sync[4];
    if (GetEnvironmentVariableW(L"WO4K_RENDERER_VSYNC", sync, 4) == 1 && sync[0] == L'0') dx_vsync = 0;
    WCHAR every[16];
    n = GetEnvironmentVariableW(L"WO4K_RENDERER_EVERY", every, 16);
    if (n && n < 16) { DWORD v = 0; for (DWORD i = 0; i < n && every[i] >= L'0' && every[i] <= L'9'; ++i) v = v * 10u + (DWORD)(every[i] - L'0'); dx_capture_every = v; }
    return TRUE;
}
