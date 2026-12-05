/* The Direct3D 11 renderer under the DX5 front end (dx5_ddraw.c, dx5_d3d.c, dx5_exec.c): one device
 * and a flip-model swap chain on the game's window; render targets at the display's size for what the
 * game draws at 640x480; DX5's fixed function as one small shader family compiled at load by Windows'
 * own d3dcompiler_47.dll; state objects kept by what they are; vertices streamed through one ring.
 * The game's only renderer (docs/RENDERER-D3D11.md). */
#include <d3d11.h>
#include <dxgi1_2.h>

static BOOL dx_on; /* the switch, read once in DllMain */
static BOOL dx_glow_prepare(void); /* (dx11_bloom.c) */
static CRITICAL_SECTION dx_lock; /* every DX5 method runs under it: the immediate context is not shared */
static void dx_enter(void) { EnterCriticalSection(&dx_lock); }
static void dx_leave(void) { LeaveCriticalSection(&dx_lock); }

static void *dx_alloc(UINT bytes) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytes ? bytes : 1); }
static void dx_free(void *p) { if (p) HeapFree(GetProcessHeap(), 0, p); }
static BOOL dx_guid_is(const GUID *a, const GUID *b) {
    const BYTE *x = (const BYTE *)a, *y = (const BYTE *)b;
    for (UINT i = 0; i < 16; ++i) if (x[i] != y[i]) return FALSE;
    return TRUE;
}
/* Each method the game or the mod calls that is not done: said once, by name. */
static void dx_missing(const char *what) { wo_render_event(what, 1); }

static const GUID dx_iid_dxgi_device = {0x54ec77fa, 0x1377, 0x44e6, {0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c}};
static const GUID dx_iid_dxgi_factory2 = {0x50c83a1c, 0xe072, 0x4c48, {0x87, 0xb0, 0x36, 0x30, 0xfa, 0x36, 0xa6, 0xd0}};
static const GUID dx_iid_texture2d = {0x6f15aaf2, 0xd208, 0x4e89, {0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c}};

/* --- What is drawn to, and what is drawn from ---------------------------------------------- */
typedef struct DxImage {
    ID3D11Texture2D *texture;        /* what is drawn from (one sample) */
    ID3D11ShaderResourceView *view;
    ID3D11RenderTargetView *target;  /* render targets only (into msaa when there is one) */
    ID3D11DepthStencilView *depth;   /* depth buffers only */
    ID3D11Texture2D *msaa;           /* the screen's: several samples, resolved into texture before it is read */
    UINT wide, high, levels;
    DXGI_FORMAT format;
    BOOL unresolved;
} DxImage;

/* One vertex as the GPU has it: in clip space already (dx5_exec.c places them), DX5's two colours. */
typedef struct DxVertex { float x, y, z, w; DWORD color, specular; float u, v; } DxVertex;

/* All of a draw's state that DX5 sets, as a key. */
typedef struct DxState {
    BYTE blend_on, src, dst;        /* D3DBLEND values */
    BYTE z_on, z_write, z_func;     /* D3DCMPFUNC */
    BYTE cull;                      /* D3DCULL */
    BYTE flat;                      /* D3DSHADE_FLAT */
    BYTE tex_blend;                 /* D3DTEXTUREBLEND */
    BYTE specular;
    BYTE alpha_test, alpha_func, alpha_ref;
    BYTE key;                       /* colour key on and the texture has one: alpha test at half */
    BYTE mag, min, address;         /* D3DFILTER / D3DTADDRESS */
} DxState;

#define DX_RING_VERTICES 262144u
#define DX_RING_INDICES 524288u
typedef struct DxGpu {
    HMODULE d3d11, compiler;
    ID3D11Device *device;
    ID3D11DeviceContext *context;
    IDXGISwapChain1 *swap;
    HWND window;
    UINT wide, high;     /* the display */
    UINT logical_w, logical_h;
    ID3D11VertexShader *vs, *vs_flat;
    ID3D11PixelShader *ps, *ps_flat;
    ID3D11VertexShader *vs_present;
    ID3D11PixelShader *ps_present;
    UINT samples;        /* the screen's MSAA (as DDrawCompat's msaa4x) */
    ID3D11InputLayout *layout;
    ID3D11Buffer *ring, *indices, *constants;
    UINT ring_at, indices_at;
    ID3D11BlendState *blend[2][14][14];
    ID3D11DepthStencilState *depth[2][2][9];
    ID3D11RasterizerState *raster[4][2];   /* cull, scissor */
    ID3D11SamplerState *sampler[8][3];     /* filter, address */
    DxImage white;                          /* drawn from when no texture is set */
    BOOL failed;
    DWORD presents;
} DxGpu;
static DxGpu dx_gpu;
static UINT dx_vsync = 1; /* WO4K_RENDERER_VSYNC=0: present at once (to measure what a frame costs) */
/* The GPU's time for a whole frame, from its first command after a present to the end of the next: four in flight. */
static struct { ID3D11Query *disjoint[16], *start[16], *end[16]; UINT frame; BOOL open; DWORD sum_us, most_us, frames; } dx_clock;
static void dx_clock_begin(void) {
    ID3D11DeviceContext *c = dx_gpu.context;
    UINT q = dx_clock.frame & 15u; /* (sixteen in flight: uncapped, the GPU may be far behind) */
    if (!dx_clock.disjoint[q]) {
        D3D11_QUERY_DESC d = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
        if (dx_gpu.device->lpVtbl->CreateQuery(dx_gpu.device, &d, &dx_clock.disjoint[q]) < 0) return;
        d.Query = D3D11_QUERY_TIMESTAMP;
        dx_gpu.device->lpVtbl->CreateQuery(dx_gpu.device, &d, &dx_clock.start[q]);
        dx_gpu.device->lpVtbl->CreateQuery(dx_gpu.device, &d, &dx_clock.end[q]);
    } else if (dx_clock.frame >= 16) {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
        UINT64 t0 = 0, t1 = 0;
        static DWORD tries, waiting, disjoint;
        HRESULT got = c->lpVtbl->GetData(c, (ID3D11Asynchronous *)dx_clock.disjoint[q], &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH);
        ++tries; if (got != S_OK) ++waiting; else if (dj.Disjoint) ++disjoint;
        if (tries == 3000) { wo_render_event("dx_clock_waiting", waiting); wo_render_event("dx_clock_disjoint", disjoint); wo_render_event("dx_clock_measured", dx_clock.frames); tries = waiting = disjoint = 0; }
        if (got == S_OK && !dj.Disjoint && dj.Frequency &&
            c->lpVtbl->GetData(c, (ID3D11Asynchronous *)dx_clock.start[q], &t0, sizeof(t0), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
            c->lpVtbl->GetData(c, (ID3D11Asynchronous *)dx_clock.end[q], &t1, sizeof(t1), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && t1 > t0) {
            DWORD us = (DWORD)(LONG)((double)(t1 - t0) * 1000000.0 / (double)dj.Frequency);
            dx_clock.sum_us += us; if (us > dx_clock.most_us) dx_clock.most_us = us;
            if (++dx_clock.frames == 600) {
                wo_render_event("dx_frame_gpu_us", dx_clock.sum_us / 600u);
                wo_render_event("dx_frame_gpu_most_us", dx_clock.most_us);
                dx_clock.sum_us = dx_clock.most_us = dx_clock.frames = 0;
            }
        }
    }
    if (!dx_clock.start[q] || !dx_clock.end[q]) return;
    c->lpVtbl->Begin(c, (ID3D11Asynchronous *)dx_clock.disjoint[q]);
    c->lpVtbl->End(c, (ID3D11Asynchronous *)dx_clock.start[q]);
    dx_clock.open = TRUE;
}
/* WO4K_RENDERER_GPUBUSY=1: the GPU's busy time alone, without the gaps where it waits for the CPU: a timestamp
 * either side of each piece of GPU work (a buffer, a Blt, a clear, an upload, the glow, the present), summed. */
#define DX_BUSY_MARKS 2048u
static struct { BOOL on; ID3D11Query *disjoint[8], *mark[8][DX_BUSY_MARKS]; UINT used[8], slot, depth; BOOL open; DWORD sum_us, most_us, frames; } dx_busy;
static void dx_busy_mark(void) {
    UINT f = dx_busy.slot & 7u;
    if (!dx_busy.open || dx_busy.used[f] >= DX_BUSY_MARKS) return;
    ID3D11Query **q = &dx_busy.mark[f][dx_busy.used[f]];
    if (!*q) { D3D11_QUERY_DESC d = {D3D11_QUERY_TIMESTAMP, 0}; if (dx_gpu.device->lpVtbl->CreateQuery(dx_gpu.device, &d, q) < 0) { *q = 0; return; } }
    dx_gpu.context->lpVtbl->End(dx_gpu.context, (ID3D11Asynchronous *)*q);
    ++dx_busy.used[f];
}
static void dx_busy_in(void) { if (dx_busy.on && dx_busy.depth++ == 0) dx_busy_mark(); }
static void dx_busy_out(void) { if (dx_busy.on && dx_busy.depth && --dx_busy.depth == 0) dx_busy_mark(); }
/* After a present: what the frame eight presents ago took, then the next frame's clock. */
static void dx_busy_turn(void) {
    if (!dx_busy.on) return;
    ID3D11DeviceContext *c = dx_gpu.context;
    UINT f = dx_busy.slot & 7u;
    if (dx_busy.open) { c->lpVtbl->End(c, (ID3D11Asynchronous *)dx_busy.disjoint[f]); dx_busy.open = FALSE; ++dx_busy.slot; }
    f = dx_busy.slot & 7u;
    if (!dx_busy.disjoint[f]) { D3D11_QUERY_DESC d = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0}; if (dx_gpu.device->lpVtbl->CreateQuery(dx_gpu.device, &d, &dx_busy.disjoint[f]) < 0) return; }
    else if (dx_busy.slot >= 8) {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
        if (c->lpVtbl->GetData(c, (ID3D11Asynchronous *)dx_busy.disjoint[f], &dj, sizeof(dj), 0) == S_OK && !dj.Disjoint && dj.Frequency) {
            UINT64 busy = 0;
            BOOL whole = TRUE;
            for (UINT i = 0; whole && i + 1u < dx_busy.used[f]; i += 2) {
                UINT64 a = 0, b = 0;
                whole = c->lpVtbl->GetData(c, (ID3D11Asynchronous *)dx_busy.mark[f][i], &a, sizeof(a), 0) == S_OK &&
                        c->lpVtbl->GetData(c, (ID3D11Asynchronous *)dx_busy.mark[f][i + 1u], &b, sizeof(b), 0) == S_OK;
                if (whole && b > a) busy += b - a;
            }
            if (whole) {
                DWORD us = (DWORD)(LONG)((double)busy * 1000000.0 / (double)dj.Frequency);
                dx_busy.sum_us += us; if (us > dx_busy.most_us) dx_busy.most_us = us;
                if (++dx_busy.frames == 600) {
                    wo_render_event("dx_gpu_busy_us", dx_busy.sum_us / 600u);
                    wo_render_event("dx_gpu_busy_most_us", dx_busy.most_us);
                    dx_busy.sum_us = dx_busy.most_us = dx_busy.frames = 0;
                }
            }
        }
    }
    dx_busy.used[f] = 0; dx_busy.depth = 0;
    c->lpVtbl->Begin(c, (ID3D11Asynchronous *)dx_busy.disjoint[f]);
    dx_busy.open = TRUE;
}
static void dx_clock_end(void) {
    if (!dx_clock.open) return;
    UINT q = dx_clock.frame & 15u;
    dx_gpu.context->lpVtbl->End(dx_gpu.context, (ID3D11Asynchronous *)dx_clock.end[q]);
    dx_gpu.context->lpVtbl->End(dx_gpu.context, (ID3D11Asynchronous *)dx_clock.disjoint[q]);
    dx_clock.open = FALSE;
    ++dx_clock.frame;
}

/* --- Shaders: DX5's fixed function ---------------------------------------------------------- */
static const char dx_hlsl[] =
    "cbuffer Draw : register(b0) { uint4 mode; float4 extra; };\n"
    "struct VI { float4 p : POSITION; float4 c : COLOR0; float4 s : COLOR1; float2 t : TEXCOORD0; };\n"
    /* centroid: with several samples to a pixel, it is shaded once, at its middle; on an edge that middle can lie
     * outside the triangle, and the picture was read past its edge, from the tile beside it on the page: a dark
     * column where two pieces met (Bruno's hairline, 2026-12-04; gone with one sample). Read within what is covered. */
    "struct PI { float4 p : SV_Position; centroid float4 c : COLOR0; centroid float4 s : COLOR1; centroid float2 t : TEXCOORD0; };\n"
    "struct PF { float4 p : SV_Position; nointerpolation float4 c : COLOR0; nointerpolation float4 s : COLOR1; centroid float2 t : TEXCOORD0; };\n"
    "PI vs_main(VI i) { PI o; o.p = i.p; o.c = i.c; o.s = i.s; o.t = i.t; return o; }\n"
    "PF vs_flat(VI i) { PF o; o.p = i.p; o.c = i.c; o.s = i.s; o.t = i.t; return o; }\n"
    "Texture2D image : register(t0); SamplerState how : register(s0);\n"
    /* mode.x: 0 no texture, 1 decal/copy, 2 modulate, 3 modulatealpha, 4 decalalpha, 5 add;
     * mode.y: specular; mode.z: alpha test function (D3DCMP, 0 none); mode.w: its reference;
     * extra.x: the texture has an alpha channel (MODULATE takes its alpha then); extra.y: colour key. */
    "float4 shade(float4 c, float4 s, float2 t) {\n"
    "  float4 x = mode.x ? image.Sample(how, t) : float4(1, 1, 1, 1);\n"
    "  float4 o = c;\n"
    "  if (mode.x == 1) o = x;\n"
    "  else if (mode.x == 2) o = float4(x.rgb * c.rgb, extra.x > 0 ? x.a : c.a);\n"
    "  else if (mode.x == 3) o = x * c;\n"
    "  else if (mode.x == 4) o = float4(lerp(c.rgb, x.rgb, x.a), c.a);\n"
    "  else if (mode.x == 5) o = float4(saturate(x.rgb + c.rgb), c.a);\n"
    "  if (extra.y > 0 && x.a < 0.5) discard;\n"
    "  if (mode.y) o.rgb = saturate(o.rgb + s.rgb);\n"
    "  if (mode.z) {\n"
    "    float a = round(o.a * 255), r = mode.w; bool keep = true;\n"
    "    if (mode.z == 1) keep = false; else if (mode.z == 2) keep = a < r; else if (mode.z == 3) keep = a == r;\n"
    "    else if (mode.z == 4) keep = a <= r; else if (mode.z == 5) keep = a > r; else if (mode.z == 6) keep = a != r;\n"
    "    else if (mode.z == 7) keep = a >= r;\n"
    "    if (!keep) discard;\n"
    "  }\n"
    "  return o;\n"
    "}\n"
    "float4 ps_main(PI i) : SV_Target { return shade(i.c, i.s, i.t); }\n"
    "float4 ps_flat(PF i) : SV_Target { return shade(i.c, i.s, i.t); }\n"
    /* Presenting: DDrawCompat's display filter (runtime/w2097-hd.cg, a bounded sharpening), then the 10-bit
     * frame dithered to the 8-bit window in a 4x4 ordered pattern (its 32d10). */
    "struct PO { float4 p : SV_Position; };\n"
    "PO vs_present(uint id : SV_VertexID) { PO o; float2 t = float2((id << 1) & 2, id & 2); o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
    "static const float bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};\n"
    "float4 ps_present(PO i) : SV_Target {\n"
    "  int2 q = int2(i.p.xy); uint w, h; image.GetDimensions(w, h); int2 top = int2(w, h) - 1;\n"
    "  float3 c = image.Load(int3(q, 0)).rgb;\n"
    "  float3 l = image.Load(int3(clamp(q + int2(-1, 0), 0, top), 0)).rgb, r = image.Load(int3(clamp(q + int2(1, 0), 0, top), 0)).rgb;\n"
    "  float3 u = image.Load(int3(clamp(q + int2(0, -1), 0, top), 0)).rgb, d = image.Load(int3(clamp(q + int2(0, 1), 0, top), 0)).rgb;\n"
    "  float3 lo = min(c, min(min(l, r), min(u, d))), hi = max(c, max(max(l, r), max(u, d)));\n"
    "  float3 o = clamp(c + (c - (l + r + u + d) * 0.25) * 0.15, lo, hi);\n"
    "  o += ((bayer[(q.y & 3) * 4 + (q.x & 3)] + 0.5) / 16.0 - 0.5) / 255.0;\n"
    "  return float4(o, 1);\n"
    "}\n";

typedef HRESULT (WINAPI *DxCompileFn)(const void *, SIZE_T, const char *, const void *, void *, const char *, const char *, UINT, UINT, ID3DBlob **, ID3DBlob **);
static ID3DBlob *dx_compile_from(const char *source, const char *entry, const char *target) {
    static DxCompileFn compile;
    if (!compile) {
        if (!dx_gpu.compiler) dx_gpu.compiler = LoadLibraryExW(L"d3dcompiler_47.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32);
        compile = dx_gpu.compiler ? (DxCompileFn)(void *)GetProcAddress(dx_gpu.compiler, "D3DCompile") : 0;
        if (!compile) { wo_render_event("dx_compiler_missing", 1); return 0; }
    }
    ID3DBlob *code = 0, *errors = 0;
    UINT n = 0;
    while (source[n]) ++n;
    HRESULT hr = compile(source, n, "dx5", 0, 0, entry, target, 1u << 15 /* OPTIMIZATION_LEVEL3 */, 0, &code, &errors);
    if (errors) errors->lpVtbl->Release(errors);
    if (hr < 0) { wo_render_event("dx_shader_failed", (DWORD)hr); return 0; }
    return code;
}
static ID3DBlob *dx_compile(const char *entry, const char *target) { return dx_compile_from(dx_hlsl, entry, target); }

static BOOL dx_shaders(void) {
    ID3D11Device *d = dx_gpu.device;
    ID3DBlob *vs = dx_compile("vs_main", "vs_4_0"), *vf = dx_compile("vs_flat", "vs_4_0");
    ID3DBlob *ps = dx_compile("ps_main", "ps_4_0"), *pf = dx_compile("ps_flat", "ps_4_0");
    ID3DBlob *vp = dx_compile("vs_present", "vs_4_0"), *pp = dx_compile("ps_present", "ps_4_0");
    BOOL ok = vs && vf && ps && pf && vp && pp;
    if (ok) ok = d->lpVtbl->CreateVertexShader(d, vp->lpVtbl->GetBufferPointer(vp), vp->lpVtbl->GetBufferSize(vp), 0, &dx_gpu.vs_present) >= 0;
    if (ok) ok = d->lpVtbl->CreatePixelShader(d, pp->lpVtbl->GetBufferPointer(pp), pp->lpVtbl->GetBufferSize(pp), 0, &dx_gpu.ps_present) >= 0;
    if (vp) vp->lpVtbl->Release(vp);
    if (pp) pp->lpVtbl->Release(pp);
    if (ok) ok = d->lpVtbl->CreateVertexShader(d, vs->lpVtbl->GetBufferPointer(vs), vs->lpVtbl->GetBufferSize(vs), 0, &dx_gpu.vs) >= 0;
    if (ok) ok = d->lpVtbl->CreateVertexShader(d, vf->lpVtbl->GetBufferPointer(vf), vf->lpVtbl->GetBufferSize(vf), 0, &dx_gpu.vs_flat) >= 0;
    if (ok) ok = d->lpVtbl->CreatePixelShader(d, ps->lpVtbl->GetBufferPointer(ps), ps->lpVtbl->GetBufferSize(ps), 0, &dx_gpu.ps) >= 0;
    if (ok) ok = d->lpVtbl->CreatePixelShader(d, pf->lpVtbl->GetBufferPointer(pf), pf->lpVtbl->GetBufferSize(pf), 0, &dx_gpu.ps_flat) >= 0;
    if (ok) {
        D3D11_INPUT_ELEMENT_DESC in[4] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"COLOR", 1, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0}};
        ok = d->lpVtbl->CreateInputLayout(d, in, 4, vs->lpVtbl->GetBufferPointer(vs), vs->lpVtbl->GetBufferSize(vs), &dx_gpu.layout) >= 0;
    }
    if (vs) vs->lpVtbl->Release(vs);
    if (vf) vf->lpVtbl->Release(vf);
    if (ps) ps->lpVtbl->Release(ps);
    if (pf) pf->lpVtbl->Release(pf);
    return ok;
}

/* --- Images ------------------------------------------------------------------------------- */
static void dx_image_free(DxImage *m) {
    if (m->view) m->view->lpVtbl->Release(m->view);
    if (m->target) m->target->lpVtbl->Release(m->target);
    if (m->depth) m->depth->lpVtbl->Release(m->depth);
    if (m->texture) m->texture->lpVtbl->Release(m->texture);
    if (m->msaa) m->msaa->lpVtbl->Release(m->msaa);
    rt_zero(m, sizeof(*m));
}
/* kind: 0 a texture (levels), 1 a render target, 2 a depth buffer, 3 the screen (10-bit, MSAA), 4 the screen's depth. */
static BOOL dx_image_make(DxImage *m, UINT wide, UINT high, UINT levels, UINT kind) {
    ID3D11Device *d = dx_gpu.device;
    D3D11_TEXTURE2D_DESC t;
    BOOL depth = kind == 2 || kind == 4, screen = kind == 3;
    UINT samples = (kind == 3 || kind == 4) && dx_gpu.samples > 1 ? dx_gpu.samples : 1;
    rt_zero(&t, sizeof(t));
    t.Width = wide ? wide : 1; t.Height = high ? high : 1; t.MipLevels = kind ? 1 : (levels ? levels : 1); t.ArraySize = 1;
    t.Format = depth ? DXGI_FORMAT_D24_UNORM_S8_UINT : (screen ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM);
    t.SampleDesc.Count = depth ? samples : 1;
    t.Usage = D3D11_USAGE_DEFAULT;
    t.BindFlags = depth ? D3D11_BIND_DEPTH_STENCIL : (D3D11_BIND_SHADER_RESOURCE | (kind == 1 || (screen && samples == 1) ? D3D11_BIND_RENDER_TARGET : 0));
    dx_image_free(m);
    if (d->lpVtbl->CreateTexture2D(d, &t, 0, &m->texture) < 0) return FALSE;
    m->wide = t.Width; m->high = t.Height; m->levels = t.MipLevels; m->format = t.Format;
    if (depth) return d->lpVtbl->CreateDepthStencilView(d, (ID3D11Resource *)m->texture, 0, &m->depth) >= 0;
    if (d->lpVtbl->CreateShaderResourceView(d, (ID3D11Resource *)m->texture, 0, &m->view) < 0) return FALSE;
    if (screen && samples > 1) {
        t.SampleDesc.Count = samples; t.BindFlags = D3D11_BIND_RENDER_TARGET;
        if (d->lpVtbl->CreateTexture2D(d, &t, 0, &m->msaa) < 0) return FALSE;
        return d->lpVtbl->CreateRenderTargetView(d, (ID3D11Resource *)m->msaa, 0, &m->target) >= 0;
    }
    if ((kind == 1 || screen) && d->lpVtbl->CreateRenderTargetView(d, (ID3D11Resource *)m->texture, 0, &m->target) < 0) return FALSE;
    return TRUE;
}
/* What was drawn into the samples, into what is drawn from. */
static void dx_resolve(const DxImage *image) {
    DxImage *m = (DxImage *)image;
    if (!m || !m->msaa || !m->unresolved) return;
    dx_busy_in();
    dx_gpu.context->lpVtbl->ResolveSubresource(dx_gpu.context, (ID3D11Resource *)m->texture, 0, (ID3D11Resource *)m->msaa, 0, m->format);
    dx_busy_out();
    m->unresolved = FALSE;
}
/* A texture in a format of its own (one its pixels go to as they are). */
static BOOL dx_texture_make(DxImage *m, UINT wide, UINT high, UINT levels, DXGI_FORMAT format) {
    ID3D11Device *d = dx_gpu.device;
    D3D11_TEXTURE2D_DESC t;
    rt_zero(&t, sizeof(t));
    t.Width = wide ? wide : 1; t.Height = high ? high : 1; t.MipLevels = levels ? levels : 1; t.ArraySize = 1;
    t.Format = format; t.SampleDesc.Count = 1; t.Usage = D3D11_USAGE_DEFAULT; t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    dx_image_free(m);
    if (d->lpVtbl->CreateTexture2D(d, &t, 0, &m->texture) < 0) return FALSE;
    m->wide = t.Width; m->high = t.Height; m->levels = t.MipLevels; m->format = format;
    return d->lpVtbl->CreateShaderResourceView(d, (ID3D11Resource *)m->texture, 0, &m->view) >= 0;
}
static BOOL dx_format_usable(DXGI_FORMAT f) {
    static BYTE known[128];
    if ((UINT)f >= 128) return FALSE;
    if (!known[f]) { UINT support = 0; known[f] = dx_gpu.device->lpVtbl->CheckFormatSupport(dx_gpu.device, f, &support) >= 0 && (support & D3D11_FORMAT_SUPPORT_TEXTURE2D) && (support & D3D11_FORMAT_SUPPORT_SHADER_SAMPLE) ? 1 : 2; }
    return known[f] == 1;
}
/* BGRA rows into a level of a texture. */
static void dx_image_put(DxImage *m, UINT level, const RECT *r, const DWORD *bgra, UINT pitch) {
    if (!m->texture) return;
    D3D11_BOX box = {(UINT)r->left, (UINT)r->top, 0, (UINT)r->right, (UINT)r->bottom, 1};
    dx_gpu.context->lpVtbl->UpdateSubresource(dx_gpu.context, (ID3D11Resource *)m->texture, level, &box, bgra, pitch, 0);
}

/* --- State objects, kept ------------------------------------------------------------------- */
static D3D11_BLEND dx_blend_of(BYTE b, BOOL alpha) {
    switch (b) {
    case 1: return D3D11_BLEND_ZERO;
    case 2: return D3D11_BLEND_ONE;
    case 3: return alpha ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_SRC_COLOR;
    case 4: return alpha ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC_COLOR;
    case 5: return D3D11_BLEND_SRC_ALPHA;
    case 6: return D3D11_BLEND_INV_SRC_ALPHA;
    case 7: return D3D11_BLEND_ONE;  /* the back buffer has no alpha: it is 1 there */
    case 8: return D3D11_BLEND_ZERO;
    case 9: return alpha ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_DEST_COLOR;
    case 10: return alpha ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_DEST_COLOR;
    case 11: return D3D11_BLEND_SRC_ALPHA_SAT;
    case 12: return D3D11_BLEND_SRC_ALPHA;     /* BOTHSRCALPHA: the source part; the destination is set to match */
    case 13: return D3D11_BLEND_INV_SRC_ALPHA;
    default: return D3D11_BLEND_ONE;
    }
}
static ID3D11BlendState *dx_blend_state(const DxState *s) {
    UINT on = s->blend_on != 0, src = s->src < 14 ? s->src : 2, dst = s->dst < 14 ? s->dst : 1;
    if (!on) src = 2, dst = 1;
    ID3D11BlendState **slot = &dx_gpu.blend[on][src][dst];
    if (!*slot) {
        D3D11_BLEND_DESC b;
        rt_zero(&b, sizeof(b));
        D3D11_RENDER_TARGET_BLEND_DESC *t = b.RenderTarget;
        t->BlendEnable = on;
        UINT d = dst;
        if (src == 12) d = 6; else if (src == 13) d = 5; /* BOTH*: the destination follows */
        t->SrcBlend = dx_blend_of((BYTE)src, FALSE); t->DestBlend = on ? dx_blend_of((BYTE)d, FALSE) : D3D11_BLEND_ZERO;
        t->SrcBlendAlpha = dx_blend_of((BYTE)src, TRUE); t->DestBlendAlpha = on ? dx_blend_of((BYTE)d, TRUE) : D3D11_BLEND_ZERO;
        t->BlendOp = t->BlendOpAlpha = D3D11_BLEND_OP_ADD;
        t->RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
        if (dx_gpu.device->lpVtbl->CreateBlendState(dx_gpu.device, &b, slot) < 0) *slot = 0;
    }
    return *slot;
}
static ID3D11DepthStencilState *dx_depth_state(const DxState *s) {
    UINT on = s->z_on != 0, write = s->z_write != 0, f = s->z_func >= 1 && s->z_func <= 8 ? s->z_func : 4;
    ID3D11DepthStencilState **slot = &dx_gpu.depth[on][write][f];
    if (!*slot) {
        D3D11_DEPTH_STENCIL_DESC z;
        rt_zero(&z, sizeof(z));
        z.DepthEnable = on;
        z.DepthWriteMask = write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        z.DepthFunc = (D3D11_COMPARISON_FUNC)f; /* D3DCMP_* and D3D11_COMPARISON_* count alike from NEVER = 1 */
        if (dx_gpu.device->lpVtbl->CreateDepthStencilState(dx_gpu.device, &z, slot) < 0) *slot = 0;
    }
    return *slot;
}
static ID3D11RasterizerState *dx_raster_state(UINT cull, BOOL scissor) {
    if (cull > 3) cull = 1;
    ID3D11RasterizerState **slot = &dx_gpu.raster[cull][scissor != 0];
    if (!*slot) {
        D3D11_RASTERIZER_DESC r;
        rt_zero(&r, sizeof(r));
        r.FillMode = D3D11_FILL_SOLID;
        /* DX5 counts winding on the screen (y down); clip space has y up, so it is the other way round. */
        r.CullMode = cull == 2 ? D3D11_CULL_BACK : (cull == 3 ? D3D11_CULL_FRONT : D3D11_CULL_NONE);
        r.DepthClipEnable = TRUE;
        r.ScissorEnable = scissor != 0;
        if (dx_gpu.device->lpVtbl->CreateRasterizerState(dx_gpu.device, &r, slot) < 0) *slot = 0;
    }
    return *slot;
}
static ID3D11SamplerState *dx_sampler_state(UINT mag, UINT min, UINT address) {
    /* D3DFILTER: 1 nearest, 2 linear, 3 mipnearest, 4 miplinear, 5 linearmipnearest, 6 linearmiplinear. */
    /* What filters linearly does so at 16x anisotropy, as DDrawCompat's af16x did; nearest stays nearest. */
    UINT f = mag == 1 && (min == 1 || min == 3 || min == 4) ? (min == 1 ? 0 : (min == 3 ? 1 : 2)) : 5;
    UINT a = address == 3 ? 2 : (address == 2 ? 1 : 0); /* D3DTADDRESS: 1 wrap, 2 mirror, 3 clamp */
    ID3D11SamplerState **slot = &dx_gpu.sampler[f][a];
    if (!*slot) {
        static const D3D11_FILTER filters[6] = {D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_FILTER_MIN_MAG_POINT_MIP_LINEAR,
                                                D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D11_FILTER_ANISOTROPIC};
        static const D3D11_TEXTURE_ADDRESS_MODE modes[3] = {D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_MIRROR, D3D11_TEXTURE_ADDRESS_CLAMP};
        D3D11_SAMPLER_DESC d;
        rt_zero(&d, sizeof(d));
        d.Filter = filters[f];
        d.AddressU = d.AddressV = d.AddressW = modes[a];
        d.MaxAnisotropy = 16;
        d.ComparisonFunc = D3D11_COMPARISON_NEVER;
        d.MaxLOD = f >= 2 ? 1000.0f : 0.0f;
        if (dx_gpu.device->lpVtbl->CreateSamplerState(dx_gpu.device, &d, slot) < 0) *slot = 0;
    }
    return *slot;
}

/* --- The device and the window -------------------------------------------------------------- */
typedef HRESULT (WINAPI *DxCreateDeviceFn)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
/* There is no other renderer to fall back on: said plainly, and the game ends (rather than a black screen). */
static void dx_gpu_unsupported(HWND window, const char *what, DWORD code) {
    wo_render_event(what, code);
    ShowWindow(window, SW_HIDE);
    MessageBoxW(0, L"Wipeout 2097 needs a graphics card and driver with Direct3D 11 (feature level 10.0 or newer), on Windows 10 or later.",
                L"Wipeout 2097", MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
    ExitProcess(0xd3d11u);
}
static BOOL dx_gpu_start(HWND window, UINT logical_w, UINT logical_h) {
    if (dx_gpu.device) return !dx_gpu.failed;
    dx_gpu.logical_w = logical_w; dx_gpu.logical_h = logical_h;
    dx_gpu.d3d11 = LoadLibraryExW(L"d3d11.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32);
    DxCreateDeviceFn create = dx_gpu.d3d11 ? (DxCreateDeviceFn)(void *)GetProcAddress(dx_gpu.d3d11, "D3D11CreateDevice") : 0;
    static const D3D_FEATURE_LEVEL levels[2] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    if (!create || create(0, D3D_DRIVER_TYPE_HARDWARE, 0, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2, D3D11_SDK_VERSION, &dx_gpu.device, 0, &dx_gpu.context) < 0) {
        dx_gpu.failed = TRUE;
        dx_gpu_unsupported(window, "dx_device_failed", 1);
        return FALSE;
    }
    /* The window covers its monitor, without a frame: the game asked for 640x480 full screen. */
    HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info;
    info.cbSize = sizeof(info);
    RECT r = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (GetMonitorInfoW(monitor, &info)) r = info.rcMonitor;
    SetWindowLongW(window, GWL_STYLE, WS_POPUP | WS_VISIBLE);
    SetWindowPos(window, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    dx_gpu.window = window;
    dx_gpu.wide = (UINT)(r.right - r.left); dx_gpu.high = (UINT)(r.bottom - r.top);
    IDXGIDevice *dxgi = 0;
    IDXGIAdapter *adapter = 0;
    IDXGIFactory2 *factory = 0;
    HRESULT hr = dx_gpu.device->lpVtbl->QueryInterface(dx_gpu.device, &dx_iid_dxgi_device, (void **)&dxgi);
    if (hr >= 0) hr = dxgi->lpVtbl->GetAdapter(dxgi, &adapter);
    if (hr >= 0) hr = adapter->lpVtbl->GetParent(adapter, &dx_iid_dxgi_factory2, (void **)&factory);
    if (hr >= 0) {
        DXGI_SWAP_CHAIN_DESC1 s;
        rt_zero(&s, sizeof(s));
        s.Width = dx_gpu.wide; s.Height = dx_gpu.high;
        s.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        s.SampleDesc.Count = 1;
        s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        s.BufferCount = 2;
        s.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        hr = factory->lpVtbl->CreateSwapChainForHwnd(factory, (IUnknown *)dx_gpu.device, window, &s, 0, 0, &dx_gpu.swap);
        if (hr >= 0) factory->lpVtbl->MakeWindowAssociation(factory, window, DXGI_MWA_NO_ALT_ENTER);
    }
    if (factory) factory->lpVtbl->Release(factory);
    if (adapter) adapter->lpVtbl->Release(adapter);
    if (dxgi) dxgi->lpVtbl->Release(dxgi);
    UINT quality = 0;
    dx_gpu.samples = dx_gpu.device->lpVtbl->CheckMultisampleQualityLevels(dx_gpu.device, DXGI_FORMAT_R10G10B10A2_UNORM, 4, &quality) >= 0 && quality ? 4u : 1u;
    WCHAR msaa[4]; /* WO4K_RENDERER_MSAA=1|2|4: the screen's samples (to measure) */
    if (GetEnvironmentVariableW(L"WO4K_RENDERER_MSAA", msaa, 4) == 1 && (msaa[0] == L'1' || msaa[0] == L'2')) dx_gpu.samples = (UINT)(msaa[0] - L'0');
    if (hr < 0 || !dx_shaders()) {
        dx_gpu.failed = TRUE;
        dx_gpu_unsupported(window, "dx_swap_chain_failed", (DWORD)hr);
        return FALSE;
    }
    D3D11_BUFFER_DESC b;
    rt_zero(&b, sizeof(b));
    b.Usage = D3D11_USAGE_DYNAMIC; b.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    b.ByteWidth = DX_RING_VERTICES * sizeof(DxVertex); b.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    BOOL ok = dx_gpu.device->lpVtbl->CreateBuffer(dx_gpu.device, &b, 0, &dx_gpu.ring) >= 0;
    b.ByteWidth = DX_RING_INDICES * 2u; b.BindFlags = D3D11_BIND_INDEX_BUFFER;
    ok = ok && dx_gpu.device->lpVtbl->CreateBuffer(dx_gpu.device, &b, 0, &dx_gpu.indices) >= 0;
    b.ByteWidth = 32; b.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ok = ok && dx_gpu.device->lpVtbl->CreateBuffer(dx_gpu.device, &b, 0, &dx_gpu.constants) >= 0;
    static const DWORD white = 0xffffffffu;
    RECT one = {0, 0, 1, 1};
    ok = ok && dx_image_make(&dx_gpu.white, 1, 1, 1, 0);
    if (ok) dx_image_put(&dx_gpu.white, 0, &one, &white, 4);
    if (!ok) { dx_gpu.failed = TRUE; dx_gpu_unsupported(window, "dx_buffers_failed", 1); return FALSE; }
    wo_render_event("dx_display_width", dx_gpu.wide);
    wo_render_event("dx_display_height", dx_gpu.high);
    dx_glow_prepare(); /* (its shaders compiled here, as the game starts: in a race's first frame they took 60 ms) */
    return TRUE;
}

/* --- Drawing -------------------------------------------------------------------------------- */
/* Vertices and indices into the rings; FALSE when they cannot take them. */
static BOOL dx_stream(const DxVertex *v, UINT count, const WORD *index, UINT indices, UINT *first_vertex, UINT *first_index) {
    ID3D11DeviceContext *c = dx_gpu.context;
    D3D11_MAPPED_SUBRESOURCE m;
    if (count > DX_RING_VERTICES || indices > DX_RING_INDICES) return FALSE;
    D3D11_MAP how = D3D11_MAP_WRITE_NO_OVERWRITE;
    if (dx_gpu.ring_at + count > DX_RING_VERTICES) { dx_gpu.ring_at = 0; how = D3D11_MAP_WRITE_DISCARD; }
    if (c->lpVtbl->Map(c, (ID3D11Resource *)dx_gpu.ring, 0, how, 0, &m) < 0) return FALSE;
    copy((BYTE *)m.pData + dx_gpu.ring_at * sizeof(DxVertex), (const BYTE *)v, count * sizeof(DxVertex));
    c->lpVtbl->Unmap(c, (ID3D11Resource *)dx_gpu.ring, 0);
    *first_vertex = dx_gpu.ring_at; dx_gpu.ring_at += count;
    how = D3D11_MAP_WRITE_NO_OVERWRITE;
    UINT room = (indices + 1u) & ~1u; /* (kept 4-byte aligned) */
    if (dx_gpu.indices_at + room > DX_RING_INDICES) { dx_gpu.indices_at = 0; how = D3D11_MAP_WRITE_DISCARD; }
    if (c->lpVtbl->Map(c, (ID3D11Resource *)dx_gpu.indices, 0, how, 0, &m) < 0) return FALSE;
    copy((BYTE *)m.pData + dx_gpu.indices_at * 2u, (const BYTE *)index, indices * 2u);
    c->lpVtbl->Unmap(c, (ID3D11Resource *)dx_gpu.indices, 0);
    *first_index = dx_gpu.indices_at; dx_gpu.indices_at += room;
    return TRUE;
}

/* Triangles with a state, onto a target (its depth buffer may be 0) within a rectangle of it in pixels. */
static void dx_draw(const DxImage *target, const DxImage *depth, const D3D11_RECT *clip, const DxState *s, const DxImage *texture, BOOL texture_alpha,
                    const DxVertex *v, UINT count, const WORD *index, UINT indices) {
    if (!target || !target->target || !count || !indices || dx_gpu.failed) return;
    ID3D11DeviceContext *c = dx_gpu.context;
    if (!dx_clock.open) dx_clock_begin();
    UINT first_vertex, first_index;
    if (!dx_stream(v, count, index, indices, &first_vertex, &first_index)) return;
    if (texture) dx_resolve(texture);
    c->lpVtbl->OMSetRenderTargets(c, 1, (ID3D11RenderTargetView *const *)&target->target, depth ? depth->depth : 0);
    if (target->msaa) ((DxImage *)target)->unresolved = TRUE;
    D3D11_VIEWPORT port = {0, 0, (float)target->wide, (float)target->high, 0, 1};
    c->lpVtbl->RSSetViewports(c, 1, &port);
    c->lpVtbl->RSSetScissorRects(c, clip ? 1 : 0, clip);
    c->lpVtbl->RSSetState(c, dx_raster_state(s->cull, clip != 0));
    static const float factor[4] = {1, 1, 1, 1};
    c->lpVtbl->OMSetBlendState(c, dx_blend_state(s), factor, 0xffffffffu);
    c->lpVtbl->OMSetDepthStencilState(c, depth && s->z_on ? dx_depth_state(s) : dx_depth_state(&(DxState){0}), 0);
    struct { UINT mode[4]; float extra[4]; } k = {{texture ? s->tex_blend : 0u, s->specular, s->alpha_test ? s->alpha_func : 0u, s->alpha_ref},
                                                   {texture_alpha ? 1.0f : 0.0f, s->key ? 1.0f : 0.0f, 0, 0}};
    D3D11_MAPPED_SUBRESOURCE m;
    if (c->lpVtbl->Map(c, (ID3D11Resource *)dx_gpu.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &m) >= 0) {
        copy((BYTE *)m.pData, (const BYTE *)&k, sizeof(k));
        c->lpVtbl->Unmap(c, (ID3D11Resource *)dx_gpu.constants, 0);
    }
    UINT stride = sizeof(DxVertex), offset = 0;
    c->lpVtbl->IASetInputLayout(c, dx_gpu.layout);
    c->lpVtbl->IASetVertexBuffers(c, 0, 1, &dx_gpu.ring, &stride, &offset);
    c->lpVtbl->IASetIndexBuffer(c, dx_gpu.indices, DXGI_FORMAT_R16_UINT, 0);
    c->lpVtbl->IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->lpVtbl->VSSetShader(c, s->flat ? dx_gpu.vs_flat : dx_gpu.vs, 0, 0);
    c->lpVtbl->PSSetShader(c, s->flat ? dx_gpu.ps_flat : dx_gpu.ps, 0, 0);
    c->lpVtbl->PSSetConstantBuffers(c, 0, 1, &dx_gpu.constants);
    ID3D11ShaderResourceView *view = texture && texture->view ? texture->view : dx_gpu.white.view;
    c->lpVtbl->PSSetShaderResources(c, 0, 1, &view);
    ID3D11SamplerState *smp = dx_sampler_state(s->mag ? s->mag : 1, s->min ? s->min : 1, s->address ? s->address : 1);
    c->lpVtbl->PSSetSamplers(c, 0, 1, &smp);
    c->lpVtbl->DrawIndexed(c, indices, first_index, (INT)first_vertex);
    ID3D11ShaderResourceView *none = 0;
    c->lpVtbl->PSSetShaderResources(c, 0, 1, &none); /* (a target may be drawn from next) */
}

/* A rectangle of a target in one colour (or its depth buffer at a depth). */
static void dx_fill(const DxImage *target, const D3D11_RECT *r, DWORD bgra) {
    if (!target || !target->target) return;
    ID3D11DeviceContext *c = dx_gpu.context;
    if (r->left <= 0 && r->top <= 0 && (UINT)r->right >= target->wide && (UINT)r->bottom >= target->high) {
        float colour[4] = {(float)(bgra >> 16 & 255) / 255.0f, (float)(bgra >> 8 & 255) / 255.0f, (float)(bgra & 255) / 255.0f, 1};
        c->lpVtbl->ClearRenderTargetView(c, target->target, colour);
        if (target->msaa) ((DxImage *)target)->unresolved = TRUE;
        return;
    }
    DxVertex v[4];
    float x0 = (float)r->left / (float)target->wide * 2.0f - 1.0f, x1 = (float)r->right / (float)target->wide * 2.0f - 1.0f;
    float y0 = 1.0f - (float)r->top / (float)target->high * 2.0f, y1 = 1.0f - (float)r->bottom / (float)target->high * 2.0f;
    float px[4] = {x0, x1, x0, x1}, py[4] = {y0, y0, y1, y1};
    for (UINT i = 0; i < 4; ++i) { v[i].x = px[i]; v[i].y = py[i]; v[i].z = 0; v[i].w = 1; v[i].color = bgra | 0xff000000u; v[i].specular = 0; v[i].u = v[i].v = 0; }
    static const WORD q[6] = {0, 1, 2, 2, 1, 3};
    DxState s;
    rt_zero(&s, sizeof(s));
    s.cull = 1;
    dx_draw(target, 0, 0, &s, 0, FALSE, v, 4, q, 6);
}
static void dx_fill_depth(const DxImage *depth, float z) {
    if (depth && depth->depth) dx_gpu.context->lpVtbl->ClearDepthStencilView(dx_gpu.context, depth->depth, D3D11_CLEAR_DEPTH, z, 0);
}

/* Part of an image onto part of a target, stretched (key: drop what has no alpha). */
static void dx_copy(const DxImage *target, const D3D11_RECT *to, const DxImage *from, float u0, float v0, float u1, float v1, BOOL key, BOOL linear) {
    if (!target || !target->target || !from || !from->view) return;
    DxVertex v[4];
    float x0 = (float)to->left / (float)target->wide * 2.0f - 1.0f, x1 = (float)to->right / (float)target->wide * 2.0f - 1.0f;
    float y0 = 1.0f - (float)to->top / (float)target->high * 2.0f, y1 = 1.0f - (float)to->bottom / (float)target->high * 2.0f;
    float px[4] = {x0, x1, x0, x1}, py[4] = {y0, y0, y1, y1}, tu[4] = {u0, u1, u0, u1}, tv[4] = {v0, v0, v1, v1};
    for (UINT i = 0; i < 4; ++i) { v[i].x = px[i]; v[i].y = py[i]; v[i].z = 0; v[i].w = 1; v[i].color = 0xffffffffu; v[i].specular = 0; v[i].u = tu[i]; v[i].v = tv[i]; }
    static const WORD q[6] = {0, 1, 2, 2, 1, 3};
    DxState s;
    rt_zero(&s, sizeof(s));
    s.cull = 1; s.tex_blend = 1; s.key = key != 0;
    s.mag = s.min = linear ? 2 : 1; s.address = 3;
    dx_draw(target, 0, 0, &s, from, TRUE, v, 4, q, 6);
}

/* The back buffer onto the window. */
static void dx_present(const DxImage *back) {
    if (!dx_gpu.swap || !back || !back->texture) return;
    ID3D11DeviceContext *c = dx_gpu.context;
    ID3D11Texture2D *buffer = 0;
    ID3D11RenderTargetView *window = 0;
    dx_resolve(back);
    if (dx_gpu.swap->lpVtbl->GetBuffer(dx_gpu.swap, 0, &dx_iid_texture2d, (void **)&buffer) >= 0 &&
        dx_gpu.device->lpVtbl->CreateRenderTargetView(dx_gpu.device, (ID3D11Resource *)buffer, 0, &window) >= 0) {
        static const float factor[4] = {1, 1, 1, 1};
        DxState opaque;
        rt_zero(&opaque, sizeof(opaque));
        D3D11_VIEWPORT port = {0, 0, (float)dx_gpu.wide, (float)dx_gpu.high, 0, 1};
        c->lpVtbl->OMSetRenderTargets(c, 1, &window, 0);
        c->lpVtbl->RSSetViewports(c, 1, &port);
        c->lpVtbl->RSSetState(c, dx_raster_state(1, FALSE));
        c->lpVtbl->OMSetBlendState(c, dx_blend_state(&opaque), factor, 0xffffffffu);
        c->lpVtbl->OMSetDepthStencilState(c, dx_depth_state(&opaque), 0);
        c->lpVtbl->IASetInputLayout(c, 0);
        c->lpVtbl->IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        c->lpVtbl->VSSetShader(c, dx_gpu.vs_present, 0, 0);
        c->lpVtbl->PSSetShader(c, dx_gpu.ps_present, 0, 0);
        c->lpVtbl->PSSetShaderResources(c, 0, 1, (ID3D11ShaderResourceView *const *)&back->view);
        c->lpVtbl->Draw(c, 3, 0); /* (not in the busy time: it waits for the display's buffer whenever presents are held back) */
        ID3D11ShaderResourceView *none = 0;
        c->lpVtbl->PSSetShaderResources(c, 0, 1, &none);
    }
    if (window) window->lpVtbl->Release(window);
    if (buffer) buffer->lpVtbl->Release(buffer);
    dx_clock_end();
    HRESULT hr = dx_gpu.swap->lpVtbl->Present(dx_gpu.swap, dx_vsync, 0);
    if (hr < 0) wo_render_event("dx_present_failed", (DWORD)hr);
    if (dx_vsync) { /* with vsync on, a present that came back at once (the window hidden or covered: then nothing waits for
                   * the display, and it ran at 400 fps) is held to the display's rate here */
        static LARGE_INTEGER last, each;
        static double period;
        LARGE_INTEGER now;
        if (!each.QuadPart) {
            DEVMODEW m; rt_zero(&m, sizeof(m)); m.dmSize = sizeof(m);
            QueryPerformanceFrequency(&each);
            period = (double)each.QuadPart / (EnumDisplaySettingsW(0, ENUM_CURRENT_SETTINGS, &m) && m.dmDisplayFrequency >= 24 ? (double)m.dmDisplayFrequency : 60.0);
        }
        QueryPerformanceCounter(&now);
        double since = last.QuadPart ? (double)(now.QuadPart - last.QuadPart) : period;
        if (since < period * 0.75) { DWORD ms = (DWORD)((period - since) * 1000.0 / (double)each.QuadPart); if (ms) Sleep(ms); QueryPerformanceCounter(&now); }
        last = now;
    }
    dx_busy_turn();
    ++dx_gpu.presents;
    { /* what reaches the screen: the longest wait between two presents, and how many waited over 25 ms, each second */
        static LARGE_INTEGER last, window, each;
        static DWORD longest, over;
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        if (!each.QuadPart) QueryPerformanceFrequency(&each);
        if (last.QuadPart && each.QuadPart) {
            DWORD us = (DWORD)((double)(now.QuadPart - last.QuadPart) * 1000000.0 / (double)each.QuadPart);
            if (us > longest) longest = us;
            if (us > 25000u) ++over;
        }
        last = now;
        if (!window.QuadPart) window = now;
        if (each.QuadPart && now.QuadPart - window.QuadPart >= each.QuadPart) {
            wo_render_event("dx_screen_gap_max_us", longest); wo_render_event("dx_screen_gaps_over_25ms", over);
            longest = over = 0; window = now;
        }
    }
}

/* A target's pixels, for a frame capture or a lock that reads: BGRA, wide x high, top row first (dx_free it). */
static DWORD *dx_read(const DxImage *m) {
    if (!m || !m->texture) return 0;
    dx_resolve(m);
    ID3D11Device *d = dx_gpu.device;
    ID3D11DeviceContext *c = dx_gpu.context;
    D3D11_TEXTURE2D_DESC t;
    m->texture->lpVtbl->GetDesc(m->texture, &t);
    t.MipLevels = 1; t.Usage = D3D11_USAGE_STAGING; t.BindFlags = 0; t.CPUAccessFlags = D3D11_CPU_ACCESS_READ; t.MiscFlags = 0;
    ID3D11Texture2D *staging = 0;
    if (d->lpVtbl->CreateTexture2D(d, &t, 0, &staging) < 0) return 0;
    c->lpVtbl->CopySubresourceRegion(c, (ID3D11Resource *)staging, 0, 0, 0, 0, (ID3D11Resource *)m->texture, 0, 0);
    DWORD *out = (DWORD *)dx_alloc(m->wide * m->high * 4u);
    D3D11_MAPPED_SUBRESOURCE map;
    if (out && c->lpVtbl->Map(c, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &map) >= 0) {
        for (UINT y = 0; y < m->high; ++y) copy((BYTE *)(out + y * m->wide), (const BYTE *)map.pData + y * map.RowPitch, m->wide * 4u);
        if (m->format == DXGI_FORMAT_R10G10B10A2_UNORM)
            for (UINT i = 0; i < m->wide * m->high; ++i) { DWORD p = out[i]; out[i] = 0xff000000u | (p >> 2 & 255u) << 16 | (p >> 12 & 255u) << 8 | (p >> 22 & 255u); }
        c->lpVtbl->Unmap(c, (ID3D11Resource *)staging, 0);
    }
    staging->lpVtbl->Release(staging);
    return out;
}
