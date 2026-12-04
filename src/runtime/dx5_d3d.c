/* Direct3D as the game knows it (DX5 immediate mode: IDirect3D, the version 1 device, execute buffers,
 * viewports, materials, textures), drawn with Direct3D 11 (dx11_gpu.c). An execute buffer is read here:
 * its vertices placed in clip space (copied ones from the game's 640x480 screen, transformed ones through
 * the device's matrices and the viewport, as DX5 does), its triangles gathered while the state stays the
 * same and drawn when it changes. */
static const GUID dx_iid_device = {0x64108800, 0x957d, 0x11d0, {0x89, 0xab, 0x00, 0xa0, 0xc9, 0x05, 0x41, 0x29}};
#define DX_DESC_SIZE 204u /* DX5's D3DDEVICEDESC: up to dwMaxStippleHeight */

typedef struct DxViewport DxViewport;
typedef struct DxDevice {
    IDirect3DDeviceVtbl *lpVtbl;
    LONG refs;
    DxSurface *target;
    DxViewport *viewports[16];
    UINT viewport_count;
    DWORD state[128];
    D3DMATRIXHANDLE world, view, projection;
} DxDevice;
struct DxViewport { IDirect3DViewportVtbl *lpVtbl; LONG refs; D3DVIEWPORT port; BOOL set; DxDevice *device; D3DMATERIALHANDLE background; };
typedef struct DxExecute { IDirect3DExecuteBufferVtbl *lpVtbl; LONG refs; BYTE *data; DWORD size; D3DEXECUTEDATA exec; } DxExecute;
typedef struct DxMaterial { IDirect3DMaterialVtbl *lpVtbl; LONG refs; D3DMATERIAL material; DWORD handle; } DxMaterial;
typedef struct DxD3D { IDirect3DVtbl *lpVtbl; LONG refs; } DxD3D;
static DxD3D dx_d3d_object;

#define DX_MATRICES 4096u
static D3DMATRIX dx_matrix[DX_MATRICES];
static BYTE dx_matrix_used[DX_MATRICES];
#define DX_MATERIALS 256u
static DxMaterial *dx_material[DX_MATERIALS];

/* --- What the device is told it is ------------------------------------------------------------- */
static void dx_prim_caps(D3DPRIMCAPS *p) {
    rt_zero(p, sizeof(*p));
    p->dwSize = sizeof(*p);
    p->dwMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW;
    p->dwRasterCaps = D3DPRASTERCAPS_DITHER | D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_SUBPIXEL | D3DPRASTERCAPS_FOGVERTEX;
    p->dwZCmpCaps = p->dwAlphaCmpCaps = 0xffu;
    p->dwSrcBlendCaps = p->dwDestBlendCaps = 0x1fffu;
    p->dwShadeCaps = D3DPSHADECAPS_COLORFLATRGB | D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARFLATRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB |
                     D3DPSHADECAPS_ALPHAFLATBLEND | D3DPSHADECAPS_ALPHAGOURAUDBLEND | D3DPSHADECAPS_FOGFLAT | D3DPSHADECAPS_FOGGOURAUD;
    p->dwTextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_POW2 | D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_TRANSPARENCY;
    p->dwTextureFilterCaps = D3DPTFILTERCAPS_NEAREST | D3DPTFILTERCAPS_LINEAR | D3DPTFILTERCAPS_MIPNEAREST | D3DPTFILTERCAPS_MIPLINEAR |
                             D3DPTFILTERCAPS_LINEARMIPNEAREST | D3DPTFILTERCAPS_LINEARMIPLINEAR;
    p->dwTextureBlendCaps = D3DPTBLENDCAPS_DECAL | D3DPTBLENDCAPS_MODULATE | D3DPTBLENDCAPS_DECALALPHA | D3DPTBLENDCAPS_MODULATEALPHA |
                            D3DPTBLENDCAPS_DECALMASK | D3DPTBLENDCAPS_MODULATEMASK | D3DPTBLENDCAPS_COPY | D3DPTBLENDCAPS_ADD;
    p->dwTextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_CLAMP;
}
static void dx_device_desc(D3DDEVICEDESC *d, BOOL hardware) {
    rt_zero(d, sizeof(*d));
    d->dwSize = DX_DESC_SIZE;
    if (!hardware) return;
    d->dwFlags = D3DDD_COLORMODEL | D3DDD_DEVCAPS | D3DDD_TRANSFORMCAPS | D3DDD_LIGHTINGCAPS | D3DDD_BCLIPPING | D3DDD_LINECAPS | D3DDD_TRICAPS |
                 D3DDD_DEVICERENDERBITDEPTH | D3DDD_DEVICEZBUFFERBITDEPTH | D3DDD_MAXBUFFERSIZE | D3DDD_MAXVERTEXCOUNT;
    d->dcmColorModel = D3DCOLOR_RGB;
    d->dwDevCaps = D3DDEVCAPS_FLOATTLVERTEX | D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_EXECUTEVIDEOMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
                   D3DDEVCAPS_TEXTURESYSTEMMEMORY | D3DDEVCAPS_TEXTUREVIDEOMEMORY | D3DDEVCAPS_DRAWPRIMTLVERTEX | D3DDEVCAPS_CANRENDERAFTERFLIP |
                   D3DDEVCAPS_HWRASTERIZATION;
    d->dtcTransformCaps.dwSize = sizeof(D3DTRANSFORMCAPS);
    d->dtcTransformCaps.dwCaps = D3DTRANSFORMCAPS_CLIP;
    d->bClipping = TRUE;
    d->dlcLightingCaps.dwSize = sizeof(D3DLIGHTINGCAPS);
    d->dlcLightingCaps.dwCaps = D3DLIGHTCAPS_POINT | D3DLIGHTCAPS_SPOT | D3DLIGHTCAPS_DIRECTIONAL;
    d->dlcLightingCaps.dwLightingModel = D3DLIGHTINGMODEL_RGB;
    d->dlcLightingCaps.dwNumLights = 8;
    dx_prim_caps(&d->dpcLineCaps);
    dx_prim_caps(&d->dpcTriCaps);
    d->dwDeviceRenderBitDepth = DDBD_16 | DDBD_32;
    d->dwDeviceZBufferBitDepth = DDBD_16 | DDBD_24 | DDBD_32;
    d->dwMaxBufferSize = 0;
    d->dwMaxVertexCount = 65535;
    d->dwMinTextureWidth = d->dwMinTextureHeight = 1;
    d->dwMaxTextureWidth = d->dwMaxTextureHeight = 8192;
}

/* --- Matrices ---------------------------------------------------------------------------------- */
static void dx_mat_mul(D3DMATRIX *out, const D3DMATRIX *a, const D3DMATRIX *b) {
    const float *x = (const float *)a, *y = (const float *)b;
    float r[16];
    for (UINT i = 0; i < 4; ++i) for (UINT j = 0; j < 4; ++j) r[i * 4 + j] = x[i * 4] * y[j] + x[i * 4 + 1] * y[4 + j] + x[i * 4 + 2] * y[8 + j] + x[i * 4 + 3] * y[12 + j];
    copy((BYTE *)out, (const BYTE *)r, sizeof(r));
}
static const D3DMATRIX *dx_matrix_of(D3DMATRIXHANDLE h) {
    static const D3DMATRIX identity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    return h && h < DX_MATRICES && dx_matrix_used[h] ? dx_matrix + h : &identity;
}

/* --- The interpreter ------------------------------------------------------------------------------ */
#define DX_MOST_VERTICES 65536u
static DxVertex *dx_done; /* the buffer's vertices, placed */
static BYTE *dx_behind;    /* a copied (screen) vertex with a negative rhw: behind the eye */
static WORD *dx_list;      /* the triangles gathered, and the same rebased */
static WORD *dx_rebased;
static UINT dx_listed;
static DxState dx_list_state;
static DxSurface *dx_list_texture;

static DxState dx_state_of(const DxDevice *d, const DxSurface *texture, BOOL depth) {
    DxState s;
    const DWORD *v = d->state;
    rt_zero(&s, sizeof(s));
    s.blend_on = v[D3DRENDERSTATE_BLENDENABLE] != 0;
    s.src = (BYTE)v[D3DRENDERSTATE_SRCBLEND]; s.dst = (BYTE)v[D3DRENDERSTATE_DESTBLEND];
    s.z_on = depth && v[D3DRENDERSTATE_ZENABLE] != 0; s.z_write = v[D3DRENDERSTATE_ZWRITEENABLE] != 0; s.z_func = (BYTE)v[D3DRENDERSTATE_ZFUNC];
    s.cull = (BYTE)v[D3DRENDERSTATE_CULLMODE];
    s.flat = v[D3DRENDERSTATE_SHADEMODE] == D3DSHADE_FLAT;
    static const BYTE blend[9] = {2, 1, 2, 4, 3, 1, 2, 1, 5}; /* D3DTBLEND_* to the shader's modes */
    s.tex_blend = blend[v[D3DRENDERSTATE_TEXTUREMAPBLEND] < 9 ? v[D3DRENDERSTATE_TEXTUREMAPBLEND] : 2];
    s.specular = v[D3DRENDERSTATE_SPECULARENABLE] != 0;
    s.alpha_test = v[D3DRENDERSTATE_ALPHATESTENABLE] != 0;
    s.alpha_func = (BYTE)v[D3DRENDERSTATE_ALPHAFUNC];
    DWORD ref = v[D3DRENDERSTATE_ALPHAREF];
    s.alpha_ref = (BYTE)(ref > 255u ? (ref >= 0x10000u ? 255u : ref * 255u / 65536u) : ref); /* (DX5 may give it as 16.16) */
    s.key = v[D3DRENDERSTATE_COLORKEYENABLE] && texture && texture->keyed;
    s.mag = (BYTE)v[D3DRENDERSTATE_TEXTUREMAG]; s.min = (BYTE)v[D3DRENDERSTATE_TEXTUREMIN];
    s.address = (BYTE)(v[D3DRENDERSTATE_TEXTUREADDRESSU] ? v[D3DRENDERSTATE_TEXTUREADDRESSU] : v[D3DRENDERSTATE_TEXTUREADDRESS]);
    return s;
}
static BOOL dx_state_draws(DWORD which) { /* the states that change what is drawn */
    switch (which) {
    case D3DRENDERSTATE_TEXTUREHANDLE: case D3DRENDERSTATE_TEXTUREADDRESS: case D3DRENDERSTATE_ZENABLE: case D3DRENDERSTATE_SHADEMODE:
    case D3DRENDERSTATE_ZWRITEENABLE: case D3DRENDERSTATE_ALPHATESTENABLE: case D3DRENDERSTATE_TEXTUREMAG: case D3DRENDERSTATE_TEXTUREMIN:
    case D3DRENDERSTATE_SRCBLEND: case D3DRENDERSTATE_DESTBLEND: case D3DRENDERSTATE_TEXTUREMAPBLEND: case D3DRENDERSTATE_CULLMODE:
    case D3DRENDERSTATE_ZFUNC: case D3DRENDERSTATE_ALPHAREF: case D3DRENDERSTATE_ALPHAFUNC: case D3DRENDERSTATE_BLENDENABLE:
    case D3DRENDERSTATE_SPECULARENABLE: case D3DRENDERSTATE_COLORKEYENABLE: case D3DRENDERSTATE_TEXTUREADDRESSU: return TRUE;
    default: return FALSE;
    }
}

typedef struct DxRun { DxDevice *device; DxSurface *target; DxImage *depth; D3D11_RECT clip; BOOL clipped; UINT vertices; } DxRun;
static void dx_flush(DxRun *r) {
    if (!dx_listed) return;
    UINT lo = 0xffffu, hi = 0;
    for (UINT i = 0; i < dx_listed; ++i) { if (dx_list[i] < lo) lo = dx_list[i]; if (dx_list[i] > hi) hi = dx_list[i]; }
    for (UINT i = 0; i < dx_listed; ++i) dx_rebased[i] = (WORD)(dx_list[i] - lo);
    const DxImage *image = dx_list_texture ? dx_image_of(dx_list_texture) : 0;
    DxSurface *top = dx_list_texture ? dx_picture_of(dx_list_texture) : 0;
    dx_draw(&r->target->image, r->depth, r->clipped ? &r->clip : 0, &dx_list_state, image, top && top->alpha, dx_done + lo, hi - lo + 1u, dx_rebased, dx_listed);
    dx_listed = 0;
}
static void dx_vertices(DxRun *r, const D3DPROCESSVERTICES *p, const BYTE *from, const DxViewport *vp) {
    DxSurface *t = r->target;
    float iw = 2.0f / (float)(t->desc.dwWidth ? t->desc.dwWidth : 640), ih = 2.0f / (float)(t->desc.dwHeight ? t->desc.dwHeight : 480);
    UINT how = p->dwFlags & D3DPROCESSVERTICES_OPMASK;
    if (p->wDest + p->dwCount > r->vertices || p->wDest + p->dwCount > DX_MOST_VERTICES) { dx_missing("dx_missing_vertices_room"); return; }
    DxVertex *out = dx_done + p->wDest;
    if (how == D3DPROCESSVERTICES_COPY) {
        const D3DTLVERTEX *v = (const D3DTLVERTEX *)from;
        for (DWORD i = 0; i < p->dwCount; ++i, ++v, ++out) {
            /* (a corner behind the eye keeps its negative w: the GPU then clips the triangle as DX5 hardware did) */
            float w = v->rhw > 1e-30f || v->rhw < -1e-30f ? 1.0f / v->rhw : 1e30f;
            dx_behind[p->wDest + i] = v->rhw < 0;
            out->x = (v->sx * iw - 1.0f) * w; out->y = (1.0f - v->sy * ih) * w; out->z = v->sz * w; out->w = w;
            out->color = v->color; out->specular = v->specular; out->u = v->tu; out->v = v->tv;
        }
        return;
    }
    if (how != D3DPROCESSVERTICES_TRANSFORM) dx_missing("dx_missing_lighting");
    D3DMATRIX wv, m;
    dx_mat_mul(&wv, dx_matrix_of(r->device->world), dx_matrix_of(r->device->view));
    dx_mat_mul(&m, &wv, dx_matrix_of(r->device->projection));
    const float *k = (const float *)&m;
    D3DVIEWPORT port;
    rt_zero(&port, sizeof(port));
    if (vp && vp->set) port = vp->port;
    else { port.dwWidth = t->desc.dwWidth; port.dwHeight = t->desc.dwHeight; port.dvScaleX = (float)port.dwWidth / 2.0f; port.dvScaleY = (float)port.dwHeight / 2.0f; }
    float cx = ((float)port.dwX + (float)port.dwWidth * 0.5f) * iw - 1.0f, cy = 1.0f - ((float)port.dwY + (float)port.dwHeight * 0.5f) * ih;
    float sx = port.dvScaleX * iw, sy = port.dvScaleY * ih;
    const D3DLVERTEX *v = (const D3DLVERTEX *)from;
    for (DWORD i = 0; i < p->dwCount; ++i, ++v, ++out) {
        float x = v->x * k[0] + v->y * k[4] + v->z * k[8] + k[12];
        float y = v->x * k[1] + v->y * k[5] + v->z * k[9] + k[13];
        float z = v->x * k[2] + v->y * k[6] + v->z * k[10] + k[14];
        float w = v->x * k[3] + v->y * k[7] + v->z * k[11] + k[15];
        out->x = cx * w + x * sx; out->y = cy * w + y * sy; out->z = z; out->w = w;
        out->color = how == D3DPROCESSVERTICES_TRANSFORM ? v->color : 0xffffffffu;
        out->specular = how == D3DPROCESSVERTICES_TRANSFORM ? v->specular : 0;
        out->u = v->tu; out->v = v->tv;
        dx_behind[out - dx_done] = 0;
    }
}
static void dx_texture_load(DxSurface *to, DxSurface *from);
static void dx_execute(DxDevice *d, DxExecute *b, DxViewport *vp) {
    DxSurface *t = d->target;
    if (!t || dx_gpu.failed || !dx_make_target(t)) return;
    if (!dx_done) {
        dx_done = (DxVertex *)dx_alloc(DX_MOST_VERTICES * sizeof(DxVertex));
        dx_list = (WORD *)dx_alloc(3u * DX_MOST_VERTICES * 2u);
        dx_rebased = (WORD *)dx_alloc(3u * DX_MOST_VERTICES * 2u);
        dx_behind = (BYTE *)dx_alloc(DX_MOST_VERTICES);
        if (!dx_done || !dx_list || !dx_rebased || !dx_behind) return;
    }
    DxRun r;
    rt_zero(&r, sizeof(r));
    r.device = d; r.target = t;
    r.depth = t->zbuffer && dx_make_depth(t->zbuffer, t) ? &t->zbuffer->image : 0;
    r.vertices = b->exec.dwVertexCount;
    if (vp && vp->set) {
        RECT port = {(LONG)vp->port.dwX, (LONG)vp->port.dwY, (LONG)(vp->port.dwX + vp->port.dwWidth), (LONG)(vp->port.dwY + vp->port.dwHeight)};
        if (port.left > 0 || port.top > 0 || port.right < (LONG)t->desc.dwWidth || port.bottom < (LONG)t->desc.dwHeight) { r.clip = dx_scaled(t, dx_rect(t, &port)); r.clipped = TRUE; }
    }
    const BYTE *vertices = b->data + b->exec.dwVertexOffset;
    const BYTE *at = b->data + b->exec.dwInstructionOffset, *end = at + b->exec.dwInstructionLength;
    if (b->exec.dwInstructionOffset > b->size || end > b->data + b->size) end = b->data + b->size;
    dx_listed = 0;
    while (at + sizeof(D3DINSTRUCTION) <= end) {
        const D3DINSTRUCTION *in = (const D3DINSTRUCTION *)at;
        const BYTE *item = at + sizeof(D3DINSTRUCTION), *next = item + (UINT)in->bSize * in->wCount;
        if (next > end) break;
        switch (in->bOpcode) {
        case D3DOP_TRIANGLE: {
            DxSurface *texture = dx_surface_of_handle(d->state[D3DRENDERSTATE_TEXTUREHANDLE]);
            if (!dx_listed) { dx_list_state = dx_state_of(d, texture, r.depth != 0); dx_list_texture = texture; }
            for (UINT i = 0; i < in->wCount; ++i) {
                const D3DTRIANGLE *tri = (const D3DTRIANGLE *)(item + i * in->bSize);
                if (tri->v1 >= r.vertices || tri->v2 >= r.vertices || tri->v3 >= r.vertices) continue;
                if (dx_behind[tri->v1] | dx_behind[tri->v2] | dx_behind[tri->v3]) continue; /* (as DDrawCompat's vertex fixup: a screen triangle with a corner behind the eye is not drawn) */
                if (dx_listed + 3u > 3u * DX_MOST_VERTICES) dx_flush(&r);
                dx_list[dx_listed++] = tri->v1; dx_list[dx_listed++] = tri->v2; dx_list[dx_listed++] = tri->v3;
            }
            break;
        }
        case D3DOP_STATERENDER:
            for (UINT i = 0; i < in->wCount; ++i) {
                const D3DSTATE *s = (const D3DSTATE *)(item + i * in->bSize);
                DWORD which = (DWORD)s->drstRenderStateType;
                if (which >= 128) continue;
                if (d->state[which] != s->dwArg[0] && dx_state_draws(which)) dx_flush(&r);
                d->state[which] = s->dwArg[0];
            }
            break;
        case D3DOP_STATETRANSFORM:
            for (UINT i = 0; i < in->wCount; ++i) {
                const D3DSTATE *s = (const D3DSTATE *)(item + i * in->bSize);
                if (s->dtstTransformStateType == D3DTRANSFORMSTATE_WORLD) d->world = s->dwArg[0];
                else if (s->dtstTransformStateType == D3DTRANSFORMSTATE_VIEW) d->view = s->dwArg[0];
                else if (s->dtstTransformStateType == D3DTRANSFORMSTATE_PROJECTION) d->projection = s->dwArg[0];
            }
            break;
        case D3DOP_PROCESSVERTICES:
            dx_flush(&r);
            for (UINT i = 0; i < in->wCount; ++i) {
                const D3DPROCESSVERTICES *p = (const D3DPROCESSVERTICES *)(item + i * in->bSize);
                if (vertices + ((UINT)p->wStart + p->dwCount) * 32u > b->data + b->size) break;
                dx_vertices(&r, p, vertices + (UINT)p->wStart * 32u, vp);
            }
            break;
        case D3DOP_MATRIXLOAD:
            for (UINT i = 0; i < in->wCount; ++i) {
                const D3DMATRIXLOAD *m = (const D3DMATRIXLOAD *)(item + i * in->bSize);
                if (m->hDestMatrix < DX_MATRICES && dx_matrix_used[m->hDestMatrix]) dx_matrix[m->hDestMatrix] = *dx_matrix_of(m->hSrcMatrix);
            }
            break;
        case D3DOP_MATRIXMULTIPLY:
            for (UINT i = 0; i < in->wCount; ++i) {
                const D3DMATRIXMULTIPLY *m = (const D3DMATRIXMULTIPLY *)(item + i * in->bSize);
                D3DMATRIX product;
                dx_mat_mul(&product, dx_matrix_of(m->hSrcMatrix1), dx_matrix_of(m->hSrcMatrix2));
                if (m->hDestMatrix < DX_MATRICES && dx_matrix_used[m->hDestMatrix]) dx_matrix[m->hDestMatrix] = product;
            }
            break;
        case D3DOP_TEXTURELOAD:
            for (UINT i = 0; i < in->wCount; ++i) {
                const D3DTEXTURELOAD *l = (const D3DTEXTURELOAD *)(item + i * in->bSize);
                DxSurface *to = dx_surface_of_handle(l->hDestTexture), *from = dx_surface_of_handle(l->hSrcTexture);
                if (to && from) dx_texture_load(to, from);
            }
            break;
        case D3DOP_EXIT: at = end; continue;
        case D3DOP_SETSTATUS: break;
        case D3DOP_BRANCHFORWARD: dx_missing("dx_missing_branch"); break;
        case D3DOP_POINT: dx_missing("dx_missing_points"); break;
        case D3DOP_LINE: dx_missing("dx_missing_lines"); break;
        case D3DOP_SPAN: dx_missing("dx_missing_spans"); break;
        case D3DOP_STATELIGHT: break;
        default: dx_missing("dx_missing_opcode"); break;
        }
        at = next;
    }
    dx_flush(&r);
}

/* --- IDirect3DExecuteBuffer --------------------------------------------------------------------- */
#define DXE(This) ((DxExecute *)(This))
static HRESULT WINAPI dxe_qi(IDirect3DExecuteBuffer *This, REFIID riid, void **out) { (void)riid; *out = This; ++DXE(This)->refs; return S_OK; }
static ULONG WINAPI dxe_addref(IDirect3DExecuteBuffer *This) { return (ULONG)InterlockedIncrement(&DXE(This)->refs); }
static ULONG WINAPI dxe_release(IDirect3DExecuteBuffer *This) {
    LONG n = InterlockedDecrement(&DXE(This)->refs);
    if (n <= 0) { dx_free(DXE(This)->data); dx_free(This); }
    return n > 0 ? (ULONG)n : 0;
}
static HRESULT WINAPI dxe_initialize(IDirect3DExecuteBuffer *This, IDirect3DDevice *d, D3DEXECUTEBUFFERDESC *e) { (void)This; (void)d; (void)e; return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dxe_lock(IDirect3DExecuteBuffer *This, D3DEXECUTEBUFFERDESC *e) {
    if (!e) return DDERR_INVALIDPARAMS;
    e->dwFlags |= D3DDEB_LPDATA | D3DDEB_BUFSIZE;
    e->lpData = DXE(This)->data;
    e->dwBufferSize = DXE(This)->size;
    return D3D_OK;
}
static HRESULT WINAPI dxe_unlock(IDirect3DExecuteBuffer *This) { (void)This; return D3D_OK; }
static HRESULT WINAPI dxe_set_data(IDirect3DExecuteBuffer *This, D3DEXECUTEDATA *d) { if (!d) return DDERR_INVALIDPARAMS; DXE(This)->exec = *d; return D3D_OK; }
static HRESULT WINAPI dxe_get_data(IDirect3DExecuteBuffer *This, D3DEXECUTEDATA *d) { if (!d) return DDERR_INVALIDPARAMS; *d = DXE(This)->exec; return D3D_OK; }
static HRESULT WINAPI dxe_validate(IDirect3DExecuteBuffer *This, DWORD *o, LPD3DVALIDATECALLBACK cb, void *c, DWORD r) { (void)This; (void)o; (void)cb; (void)c; (void)r; return D3D_OK; }
static HRESULT WINAPI dxe_optimize(IDirect3DExecuteBuffer *This, DWORD x) { (void)This; (void)x; return D3D_OK; }
static IDirect3DExecuteBufferVtbl dx_execute_vtbl = {dxe_qi, dxe_addref, dxe_release, dxe_initialize, dxe_lock, dxe_unlock, dxe_set_data, dxe_get_data, dxe_validate, dxe_optimize};

/* --- IDirect3DMaterial ---------------------------------------------------------------------------- */
#define DXM(This) ((DxMaterial *)(This))
static HRESULT WINAPI dxm_qi(IDirect3DMaterial *This, REFIID riid, void **out) { (void)riid; *out = This; ++DXM(This)->refs; return S_OK; }
static ULONG WINAPI dxm_addref(IDirect3DMaterial *This) { return (ULONG)InterlockedIncrement(&DXM(This)->refs); }
static ULONG WINAPI dxm_release(IDirect3DMaterial *This) {
    LONG n = InterlockedDecrement(&DXM(This)->refs);
    if (n <= 0) { if (DXM(This)->handle) dx_material[DXM(This)->handle] = 0; dx_free(This); }
    return n > 0 ? (ULONG)n : 0;
}
static HRESULT WINAPI dxm_initialize(IDirect3DMaterial *This, IDirect3D *d) { (void)This; (void)d; return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dxm_set(IDirect3DMaterial *This, D3DMATERIAL *m) { if (m) DXM(This)->material = *m; return D3D_OK; }
static HRESULT WINAPI dxm_get(IDirect3DMaterial *This, D3DMATERIAL *m) { if (m) *m = DXM(This)->material; return D3D_OK; }
static HRESULT WINAPI dxm_handle(IDirect3DMaterial *This, IDirect3DDevice *d, D3DMATERIALHANDLE *h) {
    DxMaterial *m = DXM(This);
    (void)d;
    for (UINT i = 1; !m->handle && i < DX_MATERIALS; ++i) if (!dx_material[i]) { dx_material[i] = m; m->handle = i; }
    *h = m->handle;
    return m->handle ? D3D_OK : DDERR_OUTOFMEMORY;
}
static HRESULT WINAPI dxm_reserve(IDirect3DMaterial *This) { (void)This; return D3D_OK; }
static HRESULT WINAPI dxm_unreserve(IDirect3DMaterial *This) { (void)This; return D3D_OK; }
static IDirect3DMaterialVtbl dx_material_vtbl = {dxm_qi, dxm_addref, dxm_release, dxm_initialize, dxm_set, dxm_get, dxm_handle, dxm_reserve, dxm_unreserve};

/* --- IDirect3DViewport ---------------------------------------------------------------------------- */
#define DXV(This) ((DxViewport *)(This))
static HRESULT WINAPI dxv_qi(IDirect3DViewport *This, REFIID riid, void **out) { (void)riid; *out = This; ++DXV(This)->refs; return S_OK; }
static ULONG WINAPI dxv_addref(IDirect3DViewport *This) { return (ULONG)InterlockedIncrement(&DXV(This)->refs); }
static ULONG WINAPI dxv_release(IDirect3DViewport *This) { LONG n = InterlockedDecrement(&DXV(This)->refs); if (n <= 0) dx_free(This); return n > 0 ? (ULONG)n : 0; }
static HRESULT WINAPI dxv_initialize(IDirect3DViewport *This, IDirect3D *d) { (void)This; (void)d; return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dxv_get(IDirect3DViewport *This, D3DVIEWPORT *p) {
    if (!p) return DDERR_INVALIDPARAMS;
    DWORD size = p->dwSize;
    *p = DXV(This)->port;
    p->dwSize = size ? size : sizeof(*p);
    return D3D_OK;
}
static HRESULT WINAPI dxv_set(IDirect3DViewport *This, D3DVIEWPORT *p) {
    if (!p) return DDERR_INVALIDPARAMS;
    dx_enter();
    DXV(This)->port = *p; DXV(This)->set = TRUE;
    DXV(This)->port.dvMinZ = 0.0f; DXV(This)->port.dvMaxZ = 1.0f; /* (as DirectX 5 keeps them, whatever is given: the mod's transforms look for exactly these, tl_patch.c) */
    dx_leave();
    return D3D_OK;
}
static HRESULT WINAPI dxv_transform(IDirect3DViewport *This, DWORD n, D3DTRANSFORMDATA *d, DWORD f, DWORD *off) { (void)This; (void)n; (void)d; (void)f; (void)off; dx_missing("dx_missing_transform_vertices"); return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dxv_light(IDirect3DViewport *This, DWORD n, D3DLIGHTDATA *d) { (void)This; (void)n; (void)d; dx_missing("dx_missing_light_elements"); return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dxv_set_background(IDirect3DViewport *This, D3DMATERIALHANDLE h) { DXV(This)->background = h; return D3D_OK; }
static HRESULT WINAPI dxv_get_background(IDirect3DViewport *This, D3DMATERIALHANDLE *h, WINBOOL *valid) { *h = DXV(This)->background; if (valid) *valid = DXV(This)->background != 0; return D3D_OK; }
static HRESULT WINAPI dxv_set_bg_depth(IDirect3DViewport *This, IDirectDrawSurface *s) { (void)This; (void)s; dx_missing("dx_missing_background_depth"); return D3D_OK; }
static HRESULT WINAPI dxv_get_bg_depth(IDirect3DViewport *This, IDirectDrawSurface **s, WINBOOL *valid) { (void)This; *s = 0; if (valid) *valid = FALSE; return D3D_OK; }
static void dx_clear_depth_rect(DxSurface *t, DxImage *depth, const D3D11_RECT *r) {
    if (r->left <= 0 && r->top <= 0 && (UINT)r->right >= t->image.wide && (UINT)r->bottom >= t->image.high) { dx_fill_depth(depth, 1.0f); return; }
    DxVertex v[4];
    float x0 = (float)r->left / (float)t->image.wide * 2.0f - 1.0f, x1 = (float)r->right / (float)t->image.wide * 2.0f - 1.0f;
    float y0 = 1.0f - (float)r->top / (float)t->image.high * 2.0f, y1 = 1.0f - (float)r->bottom / (float)t->image.high * 2.0f;
    float px[4] = {x0, x1, x0, x1}, py[4] = {y0, y0, y1, y1};
    for (UINT i = 0; i < 4; ++i) { v[i].x = px[i]; v[i].y = py[i]; v[i].z = 1.0f; v[i].w = 1.0f; v[i].color = v[i].specular = 0; v[i].u = v[i].v = 0; }
    static const WORD q[6] = {0, 1, 2, 2, 1, 3};
    DxState s;
    rt_zero(&s, sizeof(s));
    s.cull = 1; s.blend_on = 1; s.src = 1 /* ZERO */; s.dst = 2 /* ONE */; s.z_on = 1; s.z_write = 1; s.z_func = 8 /* ALWAYS */;
    dx_draw(&t->image, depth, 0, &s, 0, FALSE, v, 4, q, 6);
}
static HRESULT WINAPI dxv_clear(IDirect3DViewport *This, DWORD n, D3DRECT *rects, DWORD flags) {
    DxViewport *vp = DXV(This);
    dx_enter();
    DxSurface *t = vp->device ? vp->device->target : 0;
    dx_busy_in();
    if (t && dx_make_target(t)) {
        DWORD colour = 0;
        DxMaterial *m = vp->background && vp->background < DX_MATERIALS ? dx_material[vp->background] : 0;
        if (m) {
            const D3DCOLORVALUE *c = &m->material.diffuse;
            colour = (DWORD)(light_clamp(c->r, 0, 1) * 255.0f + 0.5f) << 16 | (DWORD)(light_clamp(c->g, 0, 1) * 255.0f + 0.5f) << 8 | (DWORD)(light_clamp(c->b, 0, 1) * 255.0f + 0.5f);
        }
        DxImage *depth = t->zbuffer && dx_make_depth(t->zbuffer, t) ? &t->zbuffer->image : 0;
        for (DWORD i = 0; i < n && rects; ++i) {
            RECT logical = {rects[i].x1, rects[i].y1, rects[i].x2, rects[i].y2};
            D3D11_RECT r = dx_scaled(t, dx_rect(t, &logical));
            if (flags & D3DCLEAR_TARGET) dx_fill(&t->image, &r, colour);
            if ((flags & D3DCLEAR_ZBUFFER) && depth) dx_clear_depth_rect(t, depth, &r);
        }
    }
    dx_busy_out();
    dx_leave();
    return D3D_OK;
}
static HRESULT WINAPI dxv_add_light(IDirect3DViewport *This, IDirect3DLight *l) { (void)This; (void)l; dx_missing("dx_missing_lights"); return D3D_OK; }
static HRESULT WINAPI dxv_delete_light(IDirect3DViewport *This, IDirect3DLight *l) { (void)This; (void)l; return D3D_OK; }
static HRESULT WINAPI dxv_next_light(IDirect3DViewport *This, IDirect3DLight *a, IDirect3DLight **b, DWORD f) { (void)This; (void)a; (void)f; *b = 0; return DDERR_NOTFOUND; }
static IDirect3DViewportVtbl dx_viewport_vtbl = {dxv_qi, dxv_addref, dxv_release, dxv_initialize, dxv_get, dxv_set, dxv_transform, dxv_light, dxv_set_background,
                                                  dxv_get_background, dxv_set_bg_depth, dxv_get_bg_depth, dxv_clear, dxv_add_light, dxv_delete_light, dxv_next_light};

/* --- IDirect3DTexture (a face of the surface) -------------------------------------------------------- */
#define DXT(This) (((DxTextureFace *)(This))->owner)
static void dx_texture_load(DxSurface *to, DxSurface *from) {
    to = dx_picture_of(to);
    from = dx_picture_of(from);
    DxSurface *a = to, *b = from;
    for (; a && b; a = a->next, b = b->next) {
        if (!dx_ensure_pixels(a) || !b->pixels || a->desc.dwWidth != b->desc.dwWidth || a->desc.dwHeight != b->desc.dwHeight) break;
        for (UINT y = 0; y < a->desc.dwHeight; ++y) {
            const BYTE *in = b->pixels + y * b->pitch;
            BYTE *out = a->pixels + y * a->pitch;
            if (a->bytes == b->bytes && !b->keyed) copy(out, in, a->desc.dwWidth * a->bytes);
            else for (UINT x = 0; x < a->desc.dwWidth; ++x) dx_pixel_put(a, out, x, dx_pack(dx_bgra(b, dx_pixel_at(b, in, x)), &a->desc.ddpfPixelFormat));
        }
        if (b->keyed && !a->keyed) { a->keyed = TRUE; a->key = b->key; }
        if (b->palette && !a->palette) { a->palette = b->palette; ++b->palette->refs; }
        a->dirty = TRUE;
    }
}
static HRESULT WINAPI dxt_qi(IDirect3DTexture *This, REFIID riid, void **out) { return DXT(This)->lpVtbl->QueryInterface((IDirectDrawSurface *)DXT(This), riid, out); }
static ULONG WINAPI dxt_addref(IDirect3DTexture *This) { return DXT(This)->lpVtbl->AddRef((IDirectDrawSurface *)DXT(This)); }
static ULONG WINAPI dxt_release(IDirect3DTexture *This) { return DXT(This)->lpVtbl->Release((IDirectDrawSurface *)DXT(This)); }
static HRESULT WINAPI dxt_initialize(IDirect3DTexture *This, IDirect3DDevice *d, IDirectDrawSurface *s) { (void)This; (void)d; (void)s; return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dxt_get_handle(IDirect3DTexture *This, IDirect3DDevice *d, D3DTEXTUREHANDLE *h) {
    (void)d;
    dx_enter();
    *h = dx_handle_of(DXT(This));
    dx_leave();
    return *h ? D3D_OK : DDERR_OUTOFMEMORY;
}
static HRESULT WINAPI dxt_palette_changed(IDirect3DTexture *This, DWORD a, DWORD n) { (void)a; (void)n; DXT(This)->dirty = TRUE; return D3D_OK; }
static HRESULT WINAPI dxt_load(IDirect3DTexture *This, IDirect3DTexture *from) {
    if (!from) return DDERR_INVALIDPARAMS;
    dx_enter();
    dx_texture_load(DXT(This), DXT(from));
    dx_leave();
    return D3D_OK;
}
static HRESULT WINAPI dxt_unload(IDirect3DTexture *This) { (void)This; return D3D_OK; }
static IDirect3DTextureVtbl dx_texture_vtbl = {dxt_qi, dxt_addref, dxt_release, dxt_initialize, dxt_get_handle, dxt_palette_changed, dxt_load, dxt_unload};

/* --- IDirect3DDevice -------------------------------------------------------------------------------- */
#define DXV1(This) ((DxDevice *)(This))
static HRESULT WINAPI dxdev_qi(IDirect3DDevice *This, REFIID riid, void **out) {
    *out = 0;
    if (dx_guid_is(riid, &dx_iid_unknown) || dx_guid_is(riid, &dx_iid_device)) { *out = This; ++DXV1(This)->refs; return S_OK; }
    return E_NOINTERFACE; /* (Device2 is not there: ui_hd.c counts on that) */
}
static ULONG WINAPI dxdev_addref(IDirect3DDevice *This) { return (ULONG)InterlockedIncrement(&DXV1(This)->refs); }
static ULONG WINAPI dxdev_release(IDirect3DDevice *This) {
    DxDevice *d = DXV1(This);
    LONG n = InterlockedDecrement(&d->refs);
    if (n <= 0) {
        dx_enter();
        if (d->target && d->target->device == d) d->target->device = 0;
        for (UINT i = 0; i < d->viewport_count; ++i) if (d->viewports[i] && d->viewports[i]->device == d) d->viewports[i]->device = 0;
        dx_free(d);
        dx_leave();
    }
    return n > 0 ? (ULONG)n : 0;
}
static HRESULT WINAPI dxdev_initialize(IDirect3DDevice *This, IDirect3D *a, GUID *g, D3DDEVICEDESC *d) { (void)This; (void)a; (void)g; (void)d; return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dxdev_get_caps(IDirect3DDevice *This, D3DDEVICEDESC *hw, D3DDEVICEDESC *hel) {
    (void)This;
    if (hw) { D3DDEVICEDESC full; dx_device_desc(&full, TRUE); DWORD size = hw->dwSize ? hw->dwSize : DX_DESC_SIZE; copy((BYTE *)hw, (const BYTE *)&full, size < sizeof(full) ? size : sizeof(full)); hw->dwSize = size; }
    if (hel) { D3DDEVICEDESC none; dx_device_desc(&none, FALSE); DWORD size = hel->dwSize ? hel->dwSize : DX_DESC_SIZE; copy((BYTE *)hel, (const BYTE *)&none, size < sizeof(none) ? size : sizeof(none)); hel->dwSize = size; }
    return D3D_OK;
}
static HRESULT WINAPI dxdev_swap_handles(IDirect3DDevice *This, IDirect3DTexture *a, IDirect3DTexture *b) {
    (void)This;
    dx_enter();
    DxSurface *x = DXT(a), *y = DXT(b);
    DWORD hx = dx_handle_of(x), hy = dx_handle_of(y);
    if (hx && hy) { dx_handle[hx] = y; dx_handle[hy] = x; x->handle = hy; y->handle = hx; }
    dx_leave();
    return D3D_OK;
}
static HRESULT WINAPI dxdev_create_execute(IDirect3DDevice *This, D3DEXECUTEBUFFERDESC *e, IDirect3DExecuteBuffer **out, IUnknown *outer) {
    (void)This; (void)outer;
    if (!e || !out) return DDERR_INVALIDPARAMS;
    DxExecute *b = (DxExecute *)dx_alloc(sizeof(DxExecute));
    if (!b) return DDERR_OUTOFMEMORY;
    b->lpVtbl = &dx_execute_vtbl; b->refs = 1;
    b->size = e->dwBufferSize ? e->dwBufferSize : 65536u;
    b->data = (BYTE *)dx_alloc(b->size);
    if (!b->data) { dx_free(b); return DDERR_OUTOFMEMORY; }
    *out = (IDirect3DExecuteBuffer *)b;
    return D3D_OK;
}
static HRESULT WINAPI dxdev_get_stats(IDirect3DDevice *This, D3DSTATS *s) { (void)This; if (s) { DWORD size = s->dwSize; rt_zero(s, sizeof(*s)); s->dwSize = size; } return D3D_OK; }
static HRESULT WINAPI dxdev_execute(IDirect3DDevice *This, IDirect3DExecuteBuffer *b, IDirect3DViewport *vp, DWORD flags) {
    (void)flags;
    if (!b) return DDERR_INVALIDPARAMS;
    dx_enter();
    dx_busy_in();
    dx_execute(DXV1(This), DXE(b), vp ? DXV(vp) : (DXV1(This)->viewport_count ? DXV1(This)->viewports[0] : 0));
    dx_busy_out();
    dx_leave();
    return D3D_OK;
}
static HRESULT WINAPI dxdev_add_viewport(IDirect3DDevice *This, IDirect3DViewport *vp) {
    DxDevice *d = DXV1(This);
    if (!vp) return DDERR_INVALIDPARAMS;
    dx_enter();
    if (d->viewport_count < 16) { d->viewports[d->viewport_count++] = DXV(vp); ++DXV(vp)->refs; }
    DXV(vp)->device = d;
    dx_leave();
    return D3D_OK;
}
static HRESULT WINAPI dxdev_delete_viewport(IDirect3DDevice *This, IDirect3DViewport *vp) {
    DxDevice *d = DXV1(This);
    dx_enter();
    for (UINT i = 0; i < d->viewport_count; ++i) if (d->viewports[i] == DXV(vp)) {
        for (UINT j = i + 1; j < d->viewport_count; ++j) d->viewports[j - 1] = d->viewports[j];
        --d->viewport_count;
        if (DXV(vp)->device == d) DXV(vp)->device = 0;
        DXV(vp)->lpVtbl->Release(vp);
        break;
    }
    dx_leave();
    return D3D_OK;
}
static HRESULT WINAPI dxdev_next_viewport(IDirect3DDevice *This, IDirect3DViewport *a, IDirect3DViewport **b, DWORD f) { (void)This; (void)a; (void)f; *b = 0; dx_missing("dx_missing_next_viewport"); return DDERR_NOTFOUND; }
static HRESULT WINAPI dxdev_pick(IDirect3DDevice *This, IDirect3DExecuteBuffer *b, IDirect3DViewport *v, DWORD f, D3DRECT *r) { (void)This; (void)b; (void)v; (void)f; (void)r; dx_missing("dx_missing_pick"); return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dxdev_pick_records(IDirect3DDevice *This, DWORD *n, D3DPICKRECORD *r) { (void)This; (void)r; if (n) *n = 0; return D3D_OK; }
static HRESULT WINAPI dxdev_enum_formats(IDirect3DDevice *This, LPD3DENUMTEXTUREFORMATSCALLBACK cb, void *c) {
    (void)This;
    static const DWORD formats[][5] = {{16, 0x7c00u, 0x3e0u, 0x1fu, 0}, {16, 0xf800u, 0x7e0u, 0x1fu, 0}, {16, 0x7c00u, 0x3e0u, 0x1fu, 0x8000u},
                                        {16, 0xf00u, 0xf0u, 0xfu, 0xf000u}, {32, 0xff0000u, 0xff00u, 0xffu, 0xff000000u}, {32, 0xff0000u, 0xff00u, 0xffu, 0}};
    for (UINT i = 0; i < 6; ++i) {
        DDSURFACEDESC d;
        rt_zero(&d, sizeof(d));
        d.dwSize = sizeof(d); d.dwFlags = DDSD_CAPS | DDSD_PIXELFORMAT; d.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
        dx_format(&d.ddpfPixelFormat, formats[i][0], formats[i][1], formats[i][2], formats[i][3], formats[i][4]);
        if (cb(&d, c) == D3DENUMRET_CANCEL) break;
    }
    return D3D_OK;
}
static HRESULT WINAPI dxdev_create_matrix(IDirect3DDevice *This, D3DMATRIXHANDLE *h) {
    (void)This;
    dx_enter();
    *h = 0;
    for (UINT i = 1; i < DX_MATRICES; ++i) if (!dx_matrix_used[i]) { dx_matrix_used[i] = 1; *h = i; dx_matrix[i] = *dx_matrix_of(0); break; }
    dx_leave();
    return *h ? D3D_OK : DDERR_OUTOFMEMORY;
}
static HRESULT WINAPI dxdev_set_matrix(IDirect3DDevice *This, D3DMATRIXHANDLE h, D3DMATRIX *m) {
    (void)This;
    if (!m || !h || h >= DX_MATRICES || !dx_matrix_used[h]) return DDERR_INVALIDPARAMS;
    dx_enter();
    dx_matrix[h] = *m;
    dx_leave();
    return D3D_OK;
}
static HRESULT WINAPI dxdev_get_matrix(IDirect3DDevice *This, D3DMATRIXHANDLE h, D3DMATRIX *m) { (void)This; if (!m) return DDERR_INVALIDPARAMS; *m = *dx_matrix_of(h); return D3D_OK; }
static HRESULT WINAPI dxdev_delete_matrix(IDirect3DDevice *This, D3DMATRIXHANDLE h) { (void)This; if (h && h < DX_MATRICES) dx_matrix_used[h] = 0; return D3D_OK; }
static HRESULT WINAPI dxdev_begin(IDirect3DDevice *This) { (void)This; return D3D_OK; }
static HRESULT WINAPI dxdev_end(IDirect3DDevice *This) { (void)This; return D3D_OK; }
static HRESULT WINAPI dxdev_get_d3d(IDirect3DDevice *This, IDirect3D **d) { (void)This; *d = dx_d3d_get(); return D3D_OK; }
static IDirect3DDeviceVtbl dx_device_vtbl = {
    dxdev_qi, dxdev_addref, dxdev_release, dxdev_initialize, dxdev_get_caps, dxdev_swap_handles, dxdev_create_execute, dxdev_get_stats,
    dxdev_execute, dxdev_add_viewport, dxdev_delete_viewport, dxdev_next_viewport, dxdev_pick, dxdev_pick_records, dxdev_enum_formats,
    dxdev_create_matrix, dxdev_set_matrix, dxdev_get_matrix, dxdev_delete_matrix, dxdev_begin, dxdev_end, dxdev_get_d3d};

/* A device on a surface, as QueryInterface with a device's GUID makes it. */
static HRESULT dx_device_make(DxSurface *target, const GUID *guid, void **out) {
    (void)guid;
    if (!dx_gpu.device || dx_gpu.failed) return DDERR_GENERIC;
    if (!dx_make_target(target)) return DDERR_GENERIC;
    DxDevice *d = (DxDevice *)dx_alloc(sizeof(DxDevice));
    if (!d) return DDERR_OUTOFMEMORY;
    d->lpVtbl = &dx_device_vtbl; d->refs = 1; d->target = target;
    DWORD *v = d->state;
    v[D3DRENDERSTATE_TEXTUREADDRESS] = D3DTADDRESS_WRAP;
    v[D3DRENDERSTATE_ZENABLE] = target->zbuffer != 0;
    v[D3DRENDERSTATE_FILLMODE] = D3DFILL_SOLID;
    v[D3DRENDERSTATE_SHADEMODE] = D3DSHADE_GOURAUD;
    v[D3DRENDERSTATE_ZWRITEENABLE] = TRUE;
    v[D3DRENDERSTATE_TEXTUREMAG] = D3DFILTER_NEAREST;
    v[D3DRENDERSTATE_TEXTUREMIN] = D3DFILTER_NEAREST;
    v[D3DRENDERSTATE_SRCBLEND] = D3DBLEND_ONE;
    v[D3DRENDERSTATE_DESTBLEND] = D3DBLEND_ZERO;
    v[D3DRENDERSTATE_TEXTUREMAPBLEND] = D3DTBLEND_MODULATE;
    v[D3DRENDERSTATE_CULLMODE] = D3DCULL_CCW;
    v[D3DRENDERSTATE_ZFUNC] = D3DCMP_LESSEQUAL;
    v[D3DRENDERSTATE_ALPHAFUNC] = D3DCMP_ALWAYS;
    v[D3DRENDERSTATE_SPECULARENABLE] = TRUE;
    v[D3DRENDERSTATE_COLORKEYENABLE] = TRUE; /* (on in a version 1 device; the game never sets it) */
    target->device = d;
    *out = d;
    return D3D_OK;
}

/* --- IDirect3D --------------------------------------------------------------------------------------- */
#define DX3(This) ((DxD3D *)(This))
static HRESULT WINAPI dx3_qi(IDirect3D *This, REFIID riid, void **out) {
    if (dx_guid_is(riid, &dx_iid_ddraw)) { *out = &dx_draw_object; ++dx_draw_object.refs; return S_OK; }
    *out = This; ++DX3(This)->refs;
    return S_OK;
}
static ULONG WINAPI dx3_addref(IDirect3D *This) { return (ULONG)InterlockedIncrement(&DX3(This)->refs); }
static ULONG WINAPI dx3_release(IDirect3D *This) { LONG n = InterlockedDecrement(&DX3(This)->refs); return n > 0 ? (ULONG)n : 0; }
static HRESULT WINAPI dx3_initialize(IDirect3D *This, REFIID riid) { (void)This; (void)riid; return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dx3_enum_devices(IDirect3D *This, LPD3DENUMDEVICESCALLBACK cb, void *c) {
    (void)This;
    D3DDEVICEDESC hw, hel;
    dx_device_desc(&hw, TRUE);
    dx_device_desc(&hel, FALSE);
    GUID hal = dx_iid_hal;
    cb(&hal, (LPSTR) "WO4K Direct3D 11", (LPSTR) "Direct3D HAL", &hw, &hel, c);
    return D3D_OK;
}
static HRESULT WINAPI dx3_create_light(IDirect3D *This, struct IDirect3DLight **l, IUnknown *o) { (void)This; (void)o; *l = 0; dx_missing("dx_missing_create_light"); return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dx3_create_material(IDirect3D *This, struct IDirect3DMaterial **out, IUnknown *o) {
    (void)This; (void)o;
    DxMaterial *m = (DxMaterial *)dx_alloc(sizeof(DxMaterial));
    if (!m) return DDERR_OUTOFMEMORY;
    m->lpVtbl = &dx_material_vtbl; m->refs = 1; m->material.dwSize = sizeof(D3DMATERIAL);
    *out = (IDirect3DMaterial *)m;
    return D3D_OK;
}
static HRESULT WINAPI dx3_create_viewport(IDirect3D *This, struct IDirect3DViewport **out, IUnknown *o) {
    (void)This; (void)o;
    DxViewport *v = (DxViewport *)dx_alloc(sizeof(DxViewport));
    if (!v) return DDERR_OUTOFMEMORY;
    v->lpVtbl = &dx_viewport_vtbl; v->refs = 1; v->port.dwSize = sizeof(D3DVIEWPORT);
    *out = (IDirect3DViewport *)v;
    return D3D_OK;
}
static HRESULT WINAPI dx3_find_device(IDirect3D *This, D3DFINDDEVICESEARCH *s, D3DFINDDEVICERESULT *r) {
    (void)This; (void)s;
    if (!r) return DDERR_INVALIDPARAMS;
    r->guid = dx_iid_hal;
    dx_device_desc(&r->ddHwDesc, TRUE);
    dx_device_desc(&r->ddSwDesc, FALSE);
    return D3D_OK;
}
static IDirect3DVtbl dx_d3d_vtbl = {dx3_qi, dx3_addref, dx3_release, dx3_initialize, dx3_enum_devices, dx3_create_light, dx3_create_material, dx3_create_viewport, dx3_find_device};
static IDirect3D *dx_d3d_get(void) {
    dx_d3d_object.lpVtbl = &dx_d3d_vtbl;
    ++dx_d3d_object.refs;
    return (IDirect3D *)&dx_d3d_object;
}
