/* A page is copied to the card when it is first drawn from: sixteen megabytes and more of them,
 * several milliseconds in the middle of a race where a picture comes into sight. So before a
 * level's first frame all there are are drawn from once, by a triangle that covers nothing. */
#define WARM_PAGES 1024u
static struct { DWORD handle; const void *device; BYTE warm; } warm_page[WARM_PAGES];
static UINT warm_pages, warm_cold;
static void warm_made(DWORD handle) {
    UINT i = 0;
    if (!handle) return;
    while (i < warm_pages && warm_page[i].handle != handle) ++i;
    if (i >= WARM_PAGES) return;
    if (i == warm_pages) { ++warm_pages; warm_page[i].handle = handle; warm_page[i].warm = TRUE; }
    warm_cold += warm_page[i].warm; /* (one that is made anew is cold anew) */
    warm_page[i].warm = FALSE;
    warm_page[i].device = *(const void *const *)(game + 0xc8d10);
}
static void warm_gone(DWORD handle) {
    for (UINT i = 0; handle && i < warm_pages; ++i) if (warm_page[i].handle == handle) {
        warm_cold -= !warm_page[i].warm;
        warm_page[i] = warm_page[--warm_pages];
        return;
    }
}
/* What draws from `n` of them: three points at one place, and for each a state and a triangle. */
static UINT warm_make(BYTE *data, const DWORD *handles, UINT n, UINT *at) {
    BYTE *p = data + 3u * 32u;
    for (UINT i = 0; i < 24; ++i) ((float *)data)[i] = i % 8 == 3 ? 1.0f : 0.0f; /* rhw */
    *at = 3u * 32u;
    p[0] = 9; p[1] = 16; *(WORD *)(p + 2) = 1;
    *(DWORD *)(p + 4) = D3DPROCESSVERTICES_COPY; *(DWORD *)(p + 8) = 0; *(DWORD *)(p + 12) = 3; *(DWORD *)(p + 16) = 0;
    p += 20;
    for (UINT i = 0; i < n; ++i) {
        p[0] = 8; p[1] = 8; *(WORD *)(p + 2) = 1; *(DWORD *)(p + 4) = D3DRENDERSTATE_TEXTUREHANDLE; *(DWORD *)(p + 8) = handles[i];
        p[12] = 3; p[13] = 8; *(WORD *)(p + 14) = 1; *(WORD *)(p + 16) = 0; *(WORD *)(p + 18) = 1; *(WORD *)(p + 20) = 2; *(WORD *)(p + 22) = 0x700;
        p += 24;
    }
    *(DWORD *)p = 11; /* the end */
    return (UINT)(p + 4 - data);
}
/* In a scene: at most `most` of them (a few in each load screen frame while the level is set up). */
static void warm_draw(IDirect3DDevice *device, IDirect3DViewport *viewport, UINT most) {
    static DWORD handles[WARM_PAGES];
    UINT n = 0, at;
    if (!warm_cold) return;
    for (UINT i = 0; i < warm_pages; ++i) if (!warm_page[i].warm) {
        if (warm_page[i].device == device) { if (n >= most) continue; handles[n++] = warm_page[i].handle; } /* (another's went with it) */
        warm_page[i].warm = TRUE; --warm_cold;
    }
    if (!n) return;
    D3DEXECUTEBUFFERDESC make = {0};
    make.dwSize = sizeof(make);
    make.dwFlags = D3DDEB_BUFSIZE;
    make.dwBufferSize = 3u * 32u + 24u + n * 24u;
    IDirect3DExecuteBuffer *b = 0;
    if (device->lpVtbl->CreateExecuteBuffer(device, &make, &b, 0) < 0 || !b) return;
    D3DEXECUTEBUFFERDESC l = {0};
    l.dwSize = sizeof(l);
    if (b->lpVtbl->Lock(b, &l) >= 0) {
        UINT length = l.lpData ? warm_make((BYTE *)l.lpData, handles, n, &at) : 0;
        b->lpVtbl->Unlock(b);
        if (length) {
            D3DEXECUTEDATA data = {0};
            data.dwSize = sizeof(data);
            data.dwVertexCount = 3;
            data.dwInstructionOffset = at;
            data.dwInstructionLength = length - at;
            if (b->lpVtbl->SetExecuteData(b, &data) >= 0) device->lpVtbl->Execute(device, b, viewport, D3DEXECUTE_UNCLIPPED);
        }
    }
    b->lpVtbl->Release(b);
    wo_render_event("pages_warmed", n);
}
