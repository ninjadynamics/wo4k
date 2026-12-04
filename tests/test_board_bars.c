/* Included by test_render_init.c: the boards' bars filled from their pictures (board_bars.c). Codes 1000-1012. */
/* A page 512 square (two pixels a texel) with one picture at texels (16, 16)-(80, 80), painted by `paint`. */
static BYTE *bars_test_page(UINT (*paint)(UINT tx, UINT ty)) {
    BYTE *page = (BYTE *)rt_valloc(512u * 512u * 4u);
    if (!page) ExitProcess(1000);
    for (UINT y = 0; y < 512; ++y) for (UINT x = 0; x < 512; ++x) {
        BYTE *p = page + (y * 512u + x) * 4u;
        UINT v = paint(x / 2u, y / 2u);
        p[0] = p[1] = p[2] = (BYTE)v; p[3] = 255;
    }
    return page;
}
static UINT bars_test_letter(UINT tx, UINT ty) { return tx >= 74 && tx < 80 && ty >= 40 && ty < 50 ? 20u : 230u; } /* white, a letter cut by the right edge */
static UINT bars_test_ramp(UINT tx, UINT ty) { return 40u + 160u * (ty < 16 ? 0 : ty > 80 ? 64 : ty - 16) / 64u; }
static UINT bars_test_dither(UINT tx, UINT ty) { return (tx + ty) & 1 ? 110u : 150u; }
static BYTE *bars_test_fill(BYTE *page, UINT out, UINT *rows) {
    *rows = bar_fill_rows(512, 16, 16, 80, 80, BAR_RIGHT);
    BYTE *fill = (BYTE *)rt_valloc(*rows * out * 4u);
    if (*rows != 128 || !fill || !bar_fill_make(page, 512, 16, 16, 80, 80, BAR_RIGHT, out, fill, 7)) ExitProcess(1000);
    VirtualFree(page, 0, MEM_RELEASE);
    return fill;
}
static void bars_test_vertex(LitVertex *v, float x, float y, float z, float tu, float tv) {
    rt_zero(v, sizeof(*v));
    v->x = x; v->y = y; v->z = z; v->u = tu / 256.0f; v->v = tv / 256.0f; v->color = 0xffffffffu;
}
static void test_board_bars(void) {
    UINT rows, out = 60; /* thirty texels out */
    /* A letter touching the edge is left out: past two texels the bar is the background, all the way down. */
    BYTE *fill = bars_test_fill(bars_test_page(bars_test_letter), out, &rows);
    for (UINT y = 0; y < rows; ++y) for (UINT x = 4; x < out; ++x) {
        const BYTE *p = fill + (y * out + x) * 4u;
        if (p[0] < 205 || p[0] > 255 || p[3] != 255) ExitProcess(1001);
    }
    VirtualFree(fill, 0, MEM_RELEASE);
    /* A gradient down the edge goes on into the bar. */
    fill = bars_test_fill(bars_test_page(bars_test_ramp), out, &rows);
    for (UINT y = 32; y < 96; ++y) {
        float want = 40.0f + 160.0f * (float)(y / 2u) / 64.0f;
        if (rt_fabs((float)fill[(y * out + 50u) * 4u] - want) > 12.0f) ExitProcess(1002);
    }
    VirtualFree(fill, 0, MEM_RELEASE);
    /* A dithered background: the bar has its mean, and grain of its own (not one flat colour). */
    fill = bars_test_fill(bars_test_page(bars_test_dither), out, &rows);
    float sum = 0, squares = 0;
    UINT n = 0;
    for (UINT y = 16; y < rows - 16; ++y) for (UINT x = 20; x < out; ++x) { float v = fill[(y * out + x) * 4u]; sum += v; squares += v * v; ++n; }
    float mean = sum / (float)n, spread = squares / (float)n - mean * mean;
    if (rt_fabs(mean - 130.0f) > 8.0f) ExitProcess(1003);
    if (spread < 9.0f) ExitProcess(1004);
    VirtualFree(fill, 0, MEM_RELEASE);

    /* Found: a picture of 64 texels, ten units to a texel, with a bar 32 texels wide each side (one
     * texel of the picture over each), and a post standing out of it drawn from one texel too. */
    static LitVertex verts[16];
    static ShadowTriangle tris[7];
    ShadowList lists[2] = {{0, 0}, {7, tris}};
    bars_test_vertex(verts + 0, 0, 0, 0, 16, 16); bars_test_vertex(verts + 1, 640, 0, 0, 80, 16);
    bars_test_vertex(verts + 2, 0, 640, 0, 16, 80); bars_test_vertex(verts + 3, 640, 640, 0, 80, 80);
    bars_test_vertex(verts + 4, 640, 0, 0, 48, 48); bars_test_vertex(verts + 5, 960, 0, 0, 48, 48);
    bars_test_vertex(verts + 6, 640, 640, 0, 48, 48); bars_test_vertex(verts + 7, 960, 640, 0, 48, 48);
    bars_test_vertex(verts + 8, -320, 0, 0, 40, 40); bars_test_vertex(verts + 9, 0, 0, 0, 40, 40);
    bars_test_vertex(verts + 10, -320, 640, 0, 40, 40); bars_test_vertex(verts + 11, 0, 640, 0, 40, 40);
    bars_test_vertex(verts + 12, 300, 300, 0, 44, 44); bars_test_vertex(verts + 13, 300, 300, -400, 44, 44);
    bars_test_vertex(verts + 14, 340, 300, -400, 44, 44);
    const WORD q[7][3] = {{0, 1, 2}, {2, 1, 3}, {4, 5, 6}, {6, 5, 7}, {8, 9, 10}, {10, 9, 11}, {12, 13, 14}};
    for (UINT i = 0; i < 7; ++i) { tris[i].a = q[i][0]; tris[i].b = q[i][1]; tris[i].c = q[i][2]; tris[i].flags = 0; }
    bar_forget();
    bar_find(0, lists, 2, 1, verts, 15, 0);
    if (bar_places != 2 || bar_lists != 1) ExitProcess(1005);
    for (UINT i = 0; i < 2; ++i) {
        const BarPlace *e = bar_place + i;
        if (rt_fabs(e->depth - 32.0f) > 0.01f || e->x0 != 16.0f || e->x1 != 80.0f || e->y0 != 16.0f || e->y1 != 80.0f) ExitProcess(1006);
    }
    UINT right = bar_place[0].side == BAR_RIGHT ? 0u : 1u;
    if (bar_place[right].side != BAR_RIGHT || bar_place[1u - right].side != BAR_LEFT) ExitProcess(1006);
    if (rt_fabs(bar_uv[5][0] - 32.0f) > 0.01f || rt_fabs(bar_uv[5][1]) > 0.01f || rt_fabs(bar_uv[7][1] - 64.0f) > 0.01f || bar_point_place[12]) ExitProcess(1007);
    /* Settled with places for both: the picture and the post as they were, the bars on the fills' page. */
    bar_place[0].placed = bar_place[1].placed = TRUE;
    bar_place[0].slot = bar_place[1].slot = 0;
    bar_place[right].fx = 100; bar_place[right].fy = 10;
    bar_place[1u - right].fx = 140; bar_place[1u - right].fy = 10;
    bar_settle();
    const BarList *t = bar_lookup(lists, verts, 1);
    if (!t || t->outside != 3 || t->inside[0] != 4 || t->inside[1] || t->all != 7) ExitProcess(1008);
    for (UINT i = 0; i < 3; ++i) if (bar_triangle[t->of + i][0] != 0 && bar_triangle[t->of + i][0] != 2 && bar_triangle[t->of + i][0] != 12) ExitProcess(1008);
    if (rt_fabs(bar_uv[5][0] * 256.0f - 133.0f) > 0.01f || rt_fabs(bar_uv[5][1] * 256.0f - 11.0f) > 0.01f || rt_fabs(bar_uv[7][1] * 256.0f - 75.0f) > 0.01f) ExitProcess(1009);
    if (bar_lookup(lists, verts, 0) || bar_lookup(lists + 1, verts, 1)) ExitProcess(1010);
    /* Room: a block taken, the first place right of it; one too wide for what is left, none. */
    static BYTE room[256 * 256];
    for (UINT i = 0; i < 256u * 256u; ++i) room[i] = (i % 256u) >= 100u;
    UINT x, y;
    if (!bar_pack(room, 50, 60, &x, &y) || x != 100 || y != 0 || room[0 * 256 + 120] || !room[60 * 256 + 120]) ExitProcess(1011);
    if (bar_pack(room, 200, 60, &x, &y)) ExitProcess(1012);
    bar_forget();
}
