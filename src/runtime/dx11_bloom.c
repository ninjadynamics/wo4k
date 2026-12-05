/* The glow of what gives light, as a modern renderer makes it (the Direct3D 11 renderer's; bloom.c keeps
 * the DX5 one for DDrawCompat). What gives light is still bloom.c's to say: its emits (the bake's lamps,
 * screens and lit signs, flames, sparks, trails and the ships' engines) are drawn through the DX5 front end
 * into two masks: the lamps, shaped by their own pictures, at half the display's size; the rest, flat
 * shapes of one brightness (an engine's is a square), at an eighth, as the DX5 glow had them, and joined in
 * three levels down, where they are soft. Then, all on the GPU:
 *   - the mask times the frame there (each glow in the colour it is seen in);
 *   - five levels down, each a quarter of the last, by a 13-tap filter (the first weighted by brightness,
 *     so a speck that comes and goes does not flicker);
 *   - back up, each level a tent filter of the one below added to it: a tight core and a wide soft
 *     halo in one;
 *   - laid over the frame as light over light (screen), before its instruments, at the track's rt_bloom.
 * Everything below half size: a fraction of a millisecond at 4K (dx_glow_us says how much). */
#define DX_GLOW_LEVELS 6u
static const char dx_glow_hlsl[] =
    "Texture2D a : register(t0); Texture2D b : register(t1); SamplerState s : register(s0);\n"
    "cbuffer G : register(b0) { float2 px; float scatter; float intensity; };\n"
    "struct V { float4 p : SV_Position; float2 t : TEXCOORD0; };\n"
    "V vs_full(uint id : SV_VertexID) { V o; float2 t = float2((id << 1) & 2, id & 2); o.t = t; o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
    "float4 ps_pre(V i) : SV_Target { return float4(a.Sample(s, i.t).rgb * b.Sample(s, i.t).rgb, 1); }\n"
    "float3 tap(float2 t) { return a.Sample(s, t).rgb; }\n"
    "float luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }\n"
    "float4 down13(float2 t, bool karis) {\n"
    "  float3 A = tap(t + px * float2(-2, -2)), B = tap(t + px * float2(0, -2)), C = tap(t + px * float2(2, -2));\n"
    "  float3 D = tap(t + px * float2(-1, -1)), E = tap(t + px * float2(1, -1));\n"
    "  float3 F = tap(t + px * float2(-2, 0)), G = tap(t), H = tap(t + px * float2(2, 0));\n"
    "  float3 I = tap(t + px * float2(-1, 1)), J = tap(t + px * float2(1, 1));\n"
    "  float3 K = tap(t + px * float2(-2, 2)), L = tap(t + px * float2(0, 2)), M = tap(t + px * float2(2, 2));\n"
    "  float3 g0 = (D + E + I + J) * 0.25, g1 = (A + B + F + G) * 0.25, g2 = (B + C + G + H) * 0.25, g3 = (F + G + K + L) * 0.25, g4 = (G + H + L + M) * 0.25;\n"
    "  if (!karis) return float4(g0 * 0.5 + (g1 + g2 + g3 + g4) * 0.125, 1);\n"
    "  float w0 = 0.5 / (1 + luma(g0)), w1 = 0.125 / (1 + luma(g1)), w2 = 0.125 / (1 + luma(g2)), w3 = 0.125 / (1 + luma(g3)), w4 = 0.125 / (1 + luma(g4));\n"
    "  return float4((g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + g4 * w4) / (w0 + w1 + w2 + w3 + w4), 1);\n"
    "}\n"
    "float4 ps_down(V i) : SV_Target { return down13(i.t, false); }\n"
    "float4 ps_down_first(V i) : SV_Target { return down13(i.t, true); }\n"
    "float4 ps_up(V i) : SV_Target {\n"
    "  float3 o = tap(i.t) * 4 + (tap(i.t + px * float2(-1, 0)) + tap(i.t + px * float2(1, 0)) + tap(i.t + px * float2(0, -1)) + tap(i.t + px * float2(0, 1))) * 2\n"
    "           + tap(i.t + px * float2(-1, -1)) + tap(i.t + px * float2(1, -1)) + tap(i.t + px * float2(-1, 1)) + tap(i.t + px * float2(1, 1));\n"
    "  return float4(o * (scatter / 16), 1);\n"
    "}\n"
    "float4 ps_show(V i) : SV_Target { return float4(saturate(a.Sample(s, i.t).rgb * intensity), 1); }\n";

static struct {
    BOOL tried, ready;
    UINT wide, high;
    DxSurface *mask, *soft;      /* the lamps at half size; the rest at an eighth */
    DxDevice *device, *soft_device;
    DxExecute buffer, soft_buffer;
    ID3D11Texture2D *level[DX_GLOW_LEVELS];
    ID3D11ShaderResourceView *from[DX_GLOW_LEVELS];
    ID3D11RenderTargetView *to[DX_GLOW_LEVELS];
    UINT w[DX_GLOW_LEVELS], h[DX_GLOW_LEVELS];
    ID3D11VertexShader *vs;
    ID3D11PixelShader *pre, *down, *down_first, *up, *show;
    ID3D11Buffer *constants;
    ID3D11SamplerState *linear;
    ID3D11BlendState *opaque, *add, *screen;
    ID3D11Query *disjoint[16], *start[16], *end[16];
    UINT frame;
    DWORD spent_us, spent_frames;
} dx_glow;

static ID3D11PixelShader *dx_glow_ps(const char *entry) {
    ID3D11PixelShader *ps = 0;
    ID3DBlob *code = dx_compile_from(dx_glow_hlsl, entry, "ps_4_0");
    if (code) { dx_gpu.device->lpVtbl->CreatePixelShader(dx_gpu.device, code->lpVtbl->GetBufferPointer(code), code->lpVtbl->GetBufferSize(code), 0, &ps); code->lpVtbl->Release(code); }
    return ps;
}
static ID3D11BlendState *dx_glow_blend(BOOL on, D3D11_BLEND src, D3D11_BLEND dst) {
    D3D11_BLEND_DESC b;
    ID3D11BlendState *state = 0;
    rt_zero(&b, sizeof(b));
    b.RenderTarget[0].BlendEnable = on;
    b.RenderTarget[0].SrcBlend = src;
    b.RenderTarget[0].DestBlend = dst;
    b.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE; /* (colour factors are refused for alpha, which is not written) */
    b.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    b.RenderTarget[0].BlendOp = b.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    b.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
    dx_gpu.device->lpVtbl->CreateBlendState(dx_gpu.device, &b, &state);
    return state;
}
static BOOL dx_glow_prepare(void) {
    if (dx_glow.tried) return dx_glow.ready;
    dx_glow.tried = TRUE;
    ID3D11Device *d = dx_gpu.device;
    UINT w = dx_gpu.wide / 2u, h = dx_gpu.high / 2u;
    if (!d || w < 64 || h < 64) return FALSE;
    dx_glow.wide = w; dx_glow.high = h;
    /* The mask: a DX5 render target of its own, so bloom.c's emits are drawn as they always were. */
    dx_glow.mask = dx_surface_new(DX_TARGET, 0, w, h, DDSCAPS_TEXTURE | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY);
    if (!dx_glow.mask || !dx_image_make(&dx_glow.mask->image, w, h, 1, 1)) return FALSE;
    dx_glow.mask->target = TRUE;
    if (dx_device_make(dx_glow.mask, &dx_iid_hal, (void **)&dx_glow.device) < 0) return FALSE;
    dx_glow.buffer.lpVtbl = dx_glow.soft_buffer.lpVtbl = &dx_execute_vtbl; dx_glow.buffer.refs = dx_glow.soft_buffer.refs = 1;
    dx_glow.buffer.size = dx_glow.soft_buffer.size = BLOOM_POINTS * (32u + 12u) + 4096u;
    dx_glow.buffer.data = (BYTE *)dx_alloc(dx_glow.buffer.size);
    dx_glow.soft_buffer.data = (BYTE *)dx_alloc(dx_glow.soft_buffer.size);
    if (!dx_glow.buffer.data || !dx_glow.soft_buffer.data) return FALSE;
    for (UINT i = 0; i < DX_GLOW_LEVELS; ++i) {
        D3D11_TEXTURE2D_DESC t;
        rt_zero(&t, sizeof(t));
        t.Width = dx_glow.w[i] = w > 1u ? w : 1u; t.Height = dx_glow.h[i] = h > 1u ? h : 1u;
        t.MipLevels = t.ArraySize = 1; t.Format = DXGI_FORMAT_R11G11B10_FLOAT; t.SampleDesc.Count = 1;
        t.Usage = D3D11_USAGE_DEFAULT; t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        if (d->lpVtbl->CreateTexture2D(d, &t, 0, &dx_glow.level[i]) < 0 ||
            d->lpVtbl->CreateShaderResourceView(d, (ID3D11Resource *)dx_glow.level[i], 0, &dx_glow.from[i]) < 0 ||
            d->lpVtbl->CreateRenderTargetView(d, (ID3D11Resource *)dx_glow.level[i], 0, &dx_glow.to[i]) < 0) return FALSE;
        w = (w + 1u) / 2u; h = (h + 1u) / 2u;
    }
    dx_glow.soft = dx_surface_new(DX_TARGET, 0, dx_glow.w[2], dx_glow.h[2], DDSCAPS_TEXTURE | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY);
    if (!dx_glow.soft || !dx_image_make(&dx_glow.soft->image, dx_glow.w[2], dx_glow.h[2], 1, 1)) return FALSE;
    dx_glow.soft->target = TRUE;
    if (dx_device_make(dx_glow.soft, &dx_iid_hal, (void **)&dx_glow.soft_device) < 0) return FALSE;
    ID3DBlob *vs = dx_compile_from(dx_glow_hlsl, "vs_full", "vs_4_0");
    if (vs) { d->lpVtbl->CreateVertexShader(d, vs->lpVtbl->GetBufferPointer(vs), vs->lpVtbl->GetBufferSize(vs), 0, &dx_glow.vs); vs->lpVtbl->Release(vs); }
    dx_glow.pre = dx_glow_ps("ps_pre"); dx_glow.down = dx_glow_ps("ps_down"); dx_glow.down_first = dx_glow_ps("ps_down_first");
    dx_glow.up = dx_glow_ps("ps_up"); dx_glow.show = dx_glow_ps("ps_show");
    D3D11_BUFFER_DESC b;
    rt_zero(&b, sizeof(b));
    b.ByteWidth = 16; b.Usage = D3D11_USAGE_DYNAMIC; b.BindFlags = D3D11_BIND_CONSTANT_BUFFER; b.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    d->lpVtbl->CreateBuffer(d, &b, 0, &dx_glow.constants);
    D3D11_SAMPLER_DESC sd;
    rt_zero(&sd, sizeof(sd));
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER; sd.MaxLOD = 1000.0f;
    d->lpVtbl->CreateSamplerState(d, &sd, &dx_glow.linear);
    dx_glow.opaque = dx_glow_blend(FALSE, D3D11_BLEND_ONE, D3D11_BLEND_ZERO);
    dx_glow.add = dx_glow_blend(TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE);
    dx_glow.screen = dx_glow_blend(TRUE, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_COLOR);
    for (UINT i = 0; i < 16; ++i) {
        D3D11_QUERY_DESC q = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
        d->lpVtbl->CreateQuery(d, &q, &dx_glow.disjoint[i]);
        q.Query = D3D11_QUERY_TIMESTAMP;
        d->lpVtbl->CreateQuery(d, &q, &dx_glow.start[i]);
        d->lpVtbl->CreateQuery(d, &q, &dx_glow.end[i]);
    }
    dx_glow.ready = dx_glow.vs && dx_glow.pre && dx_glow.down && dx_glow.down_first && dx_glow.up && dx_glow.show && dx_glow.constants && dx_glow.linear &&
                    dx_glow.opaque && dx_glow.add && dx_glow.screen;
    wo_render_event("dx_glow_ready", dx_glow.ready ? dx_glow.wide : 0);
    if (!dx_glow.ready) wo_render_event("dx_glow_parts", (dx_glow.vs != 0) | (dx_glow.pre != 0) << 1 | (dx_glow.down != 0) << 2 | (dx_glow.down_first != 0) << 3 | (dx_glow.up != 0) << 4 |
                                                    (dx_glow.show != 0) << 5 | (dx_glow.constants != 0) << 6 | (dx_glow.linear != 0) << 7 | (dx_glow.opaque != 0) << 8 | (dx_glow.add != 0) << 9 | (dx_glow.screen != 0) << 10);
    return dx_glow.ready;
}
/* One fullscreen pass: from up to two images onto a target of w x h. */
static void dx_glow_pass(ID3D11RenderTargetView *to, UINT w, UINT h, ID3D11PixelShader *ps, ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b,
                         ID3D11BlendState *blend, float px, float py, float scatter, float intensity) {
    ID3D11DeviceContext *c = dx_gpu.context;
    ID3D11ShaderResourceView *none[2] = {0, 0}, *views[2] = {a, b};
    static const float factor[4] = {1, 1, 1, 1};
    c->lpVtbl->PSSetShaderResources(c, 0, 2, none);
    c->lpVtbl->OMSetRenderTargets(c, 1, &to, 0);
    D3D11_VIEWPORT port = {0, 0, (float)w, (float)h, 0, 1};
    c->lpVtbl->RSSetViewports(c, 1, &port);
    c->lpVtbl->OMSetBlendState(c, blend, factor, 0xffffffffu);
    D3D11_MAPPED_SUBRESOURCE m;
    if (c->lpVtbl->Map(c, (ID3D11Resource *)dx_glow.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &m) >= 0) {
        float k[4] = {px, py, scatter, intensity};
        copy((BYTE *)m.pData, (const BYTE *)k, sizeof(k));
        c->lpVtbl->Unmap(c, (ID3D11Resource *)dx_glow.constants, 0);
    }
    c->lpVtbl->PSSetShader(c, ps, 0, 0);
    c->lpVtbl->PSSetShaderResources(c, 0, 2, views);
    c->lpVtbl->Draw(c, 3, 0);
}
/* (bloom.c, in a frame's scene before its instruments; much: rt_bloom in hundredths) */
static void dx_bloom_frame(UINT much) {
    static int off = -1; /* WO4K_GLOW=0: none (to see what is the glow's) */
    if (off < 0) { WCHAR v[4]; off = GetEnvironmentVariableW(L"WO4K_GLOW", v, 4) == 1 ? (v[0] == L'0' ? 1 : (v[0] == L'2' ? 2 : 0)) : 0; }
    if (off == 1 || (off == 2 && (dx_gpu.presents & 1u))) return; /* (2: every other frame, to compare) */
    DxSurface *back = dx_any(*(void **)(game + 0xabd24));
    if (!dx_gpu.device || dx_gpu.failed || !back || !back->image.view || !back->image.target || !dx_glow_prepare()) return;
    ID3D11DeviceContext *c = dx_gpu.context;
    UINT q = dx_glow.frame & 15u;
    if (dx_glow.frame >= 16) { /* what the pass took four frames ago */
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
        UINT64 t0 = 0, t1 = 0;
        if (c->lpVtbl->GetData(c, (ID3D11Asynchronous *)dx_glow.disjoint[q], &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && !dj.Disjoint && dj.Frequency &&
            c->lpVtbl->GetData(c, (ID3D11Asynchronous *)dx_glow.start[q], &t0, sizeof(t0), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
            c->lpVtbl->GetData(c, (ID3D11Asynchronous *)dx_glow.end[q], &t1, sizeof(t1), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && t1 > t0) {
            dx_glow.spent_us += (DWORD)(LONG)((double)(t1 - t0) * 1000000.0 / (double)dj.Frequency); ++dx_glow.spent_frames; /* (no 64-bit division here) */
            if (dx_glow.spent_frames == 600) { wo_render_event("dx_glow_us", dx_glow.spent_us / 600u); dx_glow.spent_us = dx_glow.spent_frames = 0; }
        }
    }
    dx_busy_in();
    c->lpVtbl->Begin(c, (ID3D11Asynchronous *)dx_glow.disjoint[q]);
    c->lpVtbl->End(c, (ID3D11Asynchronous *)dx_glow.start[q]);
    /* What gives light, by bloom.c's own reckoning, at half the display. */
    if (bloom_masks_of != lb_lamp_serial + 1u) {
        bloom_masks_of = lb_lamp_serial + 1u;
        for (UINT i = 0; i < SHIP_SLOTS; ++i)
            if (!lb_lamp_page[i].texture || lb_lamp_page[i].texture->lpVtbl->GetHandle(lb_lamp_page[i].texture, (IDirect3DDevice *)dx_glow.device, bloom_mask + i) < 0) bloom_mask[i] = 0;
    }
    for (UINT part = 0; part < 2; ++part) {
        DxExecute *b = part ? &dx_glow.soft_buffer : &dx_glow.buffer;
        BloomMake m;
        bloom_emit_part = (int)part;
        bloom_begin(&m, b->data, BLOOM_POINTS);
        bloom_fill(&m, BLOOM_EMITS, (float)(part ? dx_glow.w[2] : dx_glow.wide), (float)(part ? dx_glow.h[2] : dx_glow.high), 1);
        bloom_emit_part = -1;
        UINT length = bloom_end(&m), at = (UINT)(m.start - m.data);
        rt_zero(&b->exec, sizeof(b->exec));
        b->exec.dwSize = sizeof(D3DEXECUTEDATA); b->exec.dwVertexCount = m.n;
        b->exec.dwInstructionOffset = at; b->exec.dwInstructionLength = length - at;
        dx_execute(part ? dx_glow.soft_device : dx_glow.device, b, 0);
    }
    /* The rest on the GPU alone. */
    dx_resolve(&back->image);
    static const float factor[4] = {1, 1, 1, 1};
    DxState none;
    rt_zero(&none, sizeof(none));
    c->lpVtbl->IASetInputLayout(c, 0);
    c->lpVtbl->IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->lpVtbl->VSSetShader(c, dx_glow.vs, 0, 0);
    c->lpVtbl->RSSetState(c, dx_raster_state(1, FALSE));
    c->lpVtbl->OMSetDepthStencilState(c, dx_depth_state(&none), 0);
    c->lpVtbl->OMSetBlendState(c, dx_glow.opaque, factor, 0xffffffffu);
    c->lpVtbl->PSSetSamplers(c, 0, 1, &dx_glow.linear);
    c->lpVtbl->PSSetConstantBuffers(c, 0, 1, &dx_glow.constants);
    dx_glow_pass(dx_glow.to[0], dx_glow.w[0], dx_glow.h[0], dx_glow.pre, dx_glow.mask->image.view, back->image.view, dx_glow.opaque, 0, 0, 0, 0);
    for (UINT i = 1; i < DX_GLOW_LEVELS; ++i) {
        dx_glow_pass(dx_glow.to[i], dx_glow.w[i], dx_glow.h[i], i == 1 ? dx_glow.down_first : dx_glow.down, dx_glow.from[i - 1], 0, dx_glow.opaque,
                     1.0f / (float)dx_glow.w[i - 1], 1.0f / (float)dx_glow.h[i - 1], 0, 0);
        if (i == 2) dx_glow_pass(dx_glow.to[2], dx_glow.w[2], dx_glow.h[2], dx_glow.pre, dx_glow.soft->image.view, back->image.view, dx_glow.add, 0, 0, 0, 0); /* the flat ones, joined where they are soft */
    }
    const float scatter = 0.75f;
    for (UINT i = DX_GLOW_LEVELS - 1u; i-- > 0;)
        dx_glow_pass(dx_glow.to[i], dx_glow.w[i], dx_glow.h[i], dx_glow.up, dx_glow.from[i + 1], 0, dx_glow.add, 1.0f / (float)dx_glow.w[i + 1], 1.0f / (float)dx_glow.h[i + 1], scatter, 0);
    float total = 0, k = 1;
    for (UINT i = 0; i < DX_GLOW_LEVELS; ++i, k *= scatter) total += k;
    float intensity = (float)much * 0.01f * 2.5f / total; /* (the DX5 glow doubled what it spread, then laid it at rt_bloom) */
    dx_glow_pass(back->image.target, back->image.wide, back->image.high, dx_glow.show, dx_glow.from[0], 0, dx_glow.screen, 0, 0, 0, intensity);
    if (back->image.msaa) back->image.unresolved = TRUE;
    ID3D11ShaderResourceView *clear[2] = {0, 0};
    c->lpVtbl->PSSetShaderResources(c, 0, 2, clear);
    c->lpVtbl->End(c, (ID3D11Asynchronous *)dx_glow.end[q]);
    c->lpVtbl->End(c, (ID3D11Asynchronous *)dx_glow.disjoint[q]);
    dx_busy_out();
    ++dx_glow.frame;
}
