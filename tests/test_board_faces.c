/* Included by test_render_init.c: each board drawn from a texture of its own (board_faces.c). Codes 1000-1013. */
/* A page 512 square (two pixels a texel) with one picture at texels (16, 16)-(80, 80), painted by `paint`. */
static BYTE *faces_test_page(UINT (*paint)(UINT tx, UINT ty)) {
    BYTE *page = (BYTE *)rt_valloc(512u * 512u * 4u);
    if (!page) ExitProcess(1000);
    for (UINT y = 0; y < 512; ++y) for (UINT x = 0; x < 512; ++x) {
        BYTE *p = page + (y * 512u + x) * 4u;
        UINT v = paint(x / 2u, y / 2u);
        p[0] = p[1] = p[2] = (BYTE)v; p[3] = 255;
    }
    return page;
}
static UINT faces_test_letter(UINT tx, UINT ty) { return tx >= 74 && tx < 80 && ty >= 40 && ty < 50 ? 20u : 230u; } /* white, a letter cut by the right edge */
static UINT faces_test_ramp(UINT tx, UINT ty) { (void)tx; return 40u + 160u * (ty < 16 ? 0 : ty > 80 ? 64 : ty - 16) / 64u; }
static UINT faces_test_dither(UINT tx, UINT ty) { return (tx + ty) & 1 ? 110u : 150u; }
static UINT faces_test_across(UINT tx, UINT ty) { (void)ty; return tx < 16 || tx >= 80 ? 0u : 60u + 2u * (tx - 16u); } /* brighter to the right; black round it */
static BYTE *faces_test_fill(BYTE *page, UINT out, UINT *rows) {
    *rows = bar_fill_rows(512, 16, 16, 80, 80, BAR_RIGHT);
    BYTE *fill = (BYTE *)rt_valloc(*rows * out * 4u);
    if (*rows != 128 || !fill || !bar_fill_make(page, 512, 16, 16, 80, 80, BAR_RIGHT, out, fill, 7)) ExitProcess(1000);
    VirtualFree(page, 0, MEM_RELEASE);
    return fill;
}
static int faces_test_apart(BYTE a, BYTE b) { return a > b ? a - b : b - a; }
static void faces_test_vertex(LitVertex *v, float x, float y, float z, float tu, float tv) {
    rt_zero(v, sizeof(*v));
    v->x = x / 4096.0f; v->y = y / 4096.0f; v->z = z / 4096.0f; v->u = tu / 256.0f; v->v = tv / 256.0f; v->color = 0xffffffffu;
}
static void test_board_faces(BYTE *image) {
    UINT rows, out = 60; /* thirty texels out */
    /* The fill. A letter touching the edge is left out: past two texels the bar is the background, all the way down. */
    BYTE *fill = faces_test_fill(faces_test_page(faces_test_letter), out, &rows);
    for (UINT y = 0; y < rows; ++y) for (UINT x = 4; x < out; ++x) {
        const BYTE *p = fill + (y * out + x) * 4u;
        if (p[0] < 205 || p[3] != 255) ExitProcess(1001);
    }
    VirtualFree(fill, 0, MEM_RELEASE);
    /* A gradient down the edge goes on into the bar. */
    fill = faces_test_fill(faces_test_page(faces_test_ramp), out, &rows);
    for (UINT y = 32; y < 96; ++y) {
        float want = 40.0f + 160.0f * (float)(y / 2u) / 64.0f;
        if (rt_fabs((float)fill[(y * out + 50u) * 4u] - want) > 12.0f) ExitProcess(1002);
    }
    VirtualFree(fill, 0, MEM_RELEASE);
    /* A dithered background: the bar has its mean, and grain of its own (not one flat colour). */
    fill = faces_test_fill(faces_test_page(faces_test_dither), out, &rows);
    float sum = 0, squares = 0;
    UINT n = 0;
    for (UINT y = 16; y < rows - 16; ++y) for (UINT x = 20; x < out; ++x) { float v = fill[(y * out + x) * 4u]; sum += v; squares += v * v; ++n; }
    float mean = sum / (float)n, spread = squares / (float)n - mean * mean;
    if (rt_fabs(mean - 130.0f) > 8.0f) ExitProcess(1003);
    if (spread < 9.0f) ExitProcess(1004);
    VirtualFree(fill, 0, MEM_RELEASE);

    /* The list: a board and its corners; a line of something else passed over. */
    static const char listed[] = "# a note\nboard 7 2.000000 fit 100 100 0 0 0 64 64 2\n-320 0 0 0.000000 0.000000 0 0\n320 640 5 2.000000 1.000000 63 63\nboard 9 3.5 tile 150 80 0 1 2 30 31 1\n0 0 0 0 0 1 2\n";
    board_parse(listed, sizeof(listed) - 1u);
    if (board_count != 2 || board[0].object != 7 || board[0].mode != BOARD_FIT || rt_fabs(board[0].aspect - 2.0f) > 1e-5f || board[0].corners != 2 ||
        board[1].mode != BOARD_TILE || rt_fabs(board[1].stretch - 1.5f) > 1e-5f || rt_fabs(board[1].scale - 0.8f) > 1e-5f || board[1].sw != 30 || board[1].first != 2) ExitProcess(1005);
    if (rt_fabs(board_corner[1].x - 320.0f / 4096.0f) > 1e-7f || rt_fabs(board_corner[1].z - 5.0f / 4096.0f) > 1e-7f || rt_fabs(board_corner[1].bx - 2.0f) > 1e-5f || board_corner[1].u != 63) ExitProcess(1005);

    /* A board twice as wide as its square picture: the picture in the middle as the page has it, its bars its
     * edges carried on (the left darker, the right brighter), nowhere the black round it on the page. */
    BYTE *page = faces_test_page(faces_test_across);
    Board b;
    rt_zero(&b, sizeof(b));
    b.mode = BOARD_FIT; b.aspect = 2.0f; b.stretch = 1.0f; b.scale = 1.0f; b.sx = 16; b.sy = 16; b.sw = 64; b.sh = 64; b.su = b.sv = 1.0f;
    board_size(&b, 512);
    if (b.w != 256 || b.h != 128) ExitProcess(1006);
    b.x = b.y = BOARD_MARGIN;
    BYTE *made = (BYTE *)rt_valloc(512u * 256u * 4u);
    if (!made || !board_paint(&b, page, 512, made, 512, 7)) ExitProcess(1006);
    for (UINT x = 64; x < 192; ++x) { /* (the picture's 63 texels, as the installer shows them, over 128 pixels) */
        const BYTE *p = made + ((size_t)(BOARD_MARGIN + 64u) * 512u + BOARD_MARGIN + x) * 4u, *q = page + ((size_t)(32u + 64u) * 512u + 32u + (x - 64u) * 126u / 128u) * 4u;
        if (faces_test_apart(p[0], q[0]) > 3) ExitProcess(1007);
    }
    for (UINT y = 0; y < 128; ++y) for (UINT x = 0; x < 256; ++x) {
        const BYTE *p = made + ((size_t)(BOARD_MARGIN + y) * 512u + BOARD_MARGIN + x) * 4u;
        if (p[0] < 40 || p[3] != 255 || (x < 60 && p[0] > 80) || (x >= 196 && p[0] < 160)) ExitProcess(1007);
    }
    /* Its margin is its own edge. */
    if (made[((size_t)(BOARD_MARGIN + 50u) * 512u + 0u) * 4u] != made[((size_t)(BOARD_MARGIN + 50u) * 512u + BOARD_MARGIN) * 4u]) ExitProcess(1007);
    /* Tiled as far as it goes: the picture again a picture's width on, no bars. */
    b.mode = BOARD_TILE; b.tiles = 0; b.aspect = 3.0f;
    board_size(&b, 512);
    if (!board_paint(&b, page, 512, made, 512, 7)) ExitProcess(1008);
    for (UINT x = 0; x + 128u < b.w; x += 7u) { /* (a copy a board unit wide: 128 pixels) */
        const BYTE *p = made + ((size_t)(BOARD_MARGIN + 30u) * 512u + BOARD_MARGIN + x) * 4u, *q = p + 128u * 4u;
        if (faces_test_apart(p[0], q[0]) > 2 || p[0] < 50) ExitProcess(1008);
    }
    VirtualFree(made, 0, MEM_RELEASE);
    VirtualFree(page, 0, MEM_RELEASE);

    /* Found on an object: a picture (texels 0-63 as listed, about 100-164 on its page) and a bar beside it (one
     * texel), a post of the object's own, and a frame's corner where the picture's is (another texel). */
    static LitVertex verts[16];
    static ShadowTriangle tris[8];
    static ShadowList lists[3];
    static BYTE obj[0x40];
    /* (The game lays them a hair larger than their texels: at 100.5 + 1.004 u, 0.5 + 1.004 v.) */
    faces_test_vertex(verts + 0, 0, 0, 0, 100.5f, 0.5f); faces_test_vertex(verts + 1, 640, 0, 0, 163.752f, 0.5f);
    faces_test_vertex(verts + 2, 0, 640, 0, 100.5f, 63.752f); faces_test_vertex(verts + 3, 640, 640, 0, 163.752f, 63.752f);
    faces_test_vertex(verts + 4, 640, 0, 0, 130.62f, 30.62f); faces_test_vertex(verts + 5, 960, 0, 0, 130.62f, 30.62f);
    faces_test_vertex(verts + 6, 640, 640, 0, 130.62f, 30.62f); faces_test_vertex(verts + 7, 960, 640, 0, 130.62f, 30.62f);
    faces_test_vertex(verts + 8, 300, 300, 0, 10, 10); faces_test_vertex(verts + 9, 300, 300, -400, 10, 10); faces_test_vertex(verts + 10, 340, 300, -400, 10, 10);
    faces_test_vertex(verts + 11, 0, 0, 0, 5, 5); faces_test_vertex(verts + 12, 0, 640, 0, 5, 5); faces_test_vertex(verts + 13, -40, 0, 0, 5, 5);
    const WORD q[6][3] = {{0, 1, 2}, {2, 1, 3}, {4, 5, 6}, {6, 5, 7}, {8, 9, 10}, {11, 12, 13}};
    for (UINT i = 0; i < 6; ++i) { tris[i].a = q[i][0]; tris[i].b = q[i][1]; tris[i].c = q[i][2]; tris[i].flags = 0; }
    lists[1].count = 6; lists[1].triangles = tris;
    *(SHORT *)(obj + 0x10) = 14; *(WORD *)(obj + 0x18) = 0x3039; *(const ShadowList **)(obj + 0x1c) = lists; *(LitVertex **)(obj + 0x2c) = verts;
    const ShipPageSource kept = ship_page_source[1];
    const WORD kept_sets = *(WORD *)(image + 0xc8620);
    rt_zero(ship_page_source + 1, sizeof(ship_page_source[1]));
    copy((BYTE *)ship_page_source[1].name, (const BYTE *)"nrace05.tga", 12); ship_page_source[1].known = TRUE;
    *(WORD *)(image + 0xc8620) = 2; /* (pages 0 and 1, and the faces on none) */
    static const char one[] = "board 0 2.000000 fit 100 100 0 0 0 64 64 8\n0 0 0 0.5 0 0 0\n640 0 0 1.5 0 63 0\n0 640 0 0.5 1 0 63\n640 640 0 1.5 1 63 63\n"
                              "640 0 0 1.5 0 30 30\n960 0 0 2 0 30 30\n640 640 0 1.5 1 30 30\n960 640 0 2 1 30 30\n";
    board_parse(one, sizeof(one) - 1u);
    board_lists = board_triangles = board_points = 0;
    Board *f = board;
    if (board_count != 1 || !board_find(f, obj, 3) || f->set != 1 || rt_fabs(f->au - 100.5f) > 0.01f || rt_fabs(f->su - 1.004f) > 1e-4f || rt_fabs(f->av - 0.5f) > 0.01f || rt_fabs(f->sv - 1.004f) > 1e-4f) ExitProcess(1009);
    f->found = f->made = TRUE; f->page = 1; f->x = 100; f->y = 40; f->w = 300; f->h = 200;
    if (!board_take(f, obj)) ExitProcess(1010);
    board_settle();
    const BoardList *t = board_lookup(lists, verts, 1);
    if (!t || t->all != 6 || t->outside != 2 || t->inside[1] != 4 || t->inside[0] || t->inside[2]) ExitProcess(1011);
    for (UINT i = 0; i < 2; ++i) if (board_triangle[t->of + i][0] != 8 && board_triangle[t->of + i][0] != 11) ExitProcess(1011);
    /* Corners at their places on the board: the picture's left (0.5 of 2) a quarter across, the bar's right edge all the way. */
    if (rt_fabs(board_uv[t->uv + 0][0] * BOARD_PAGE - (100.0f + 75.0f)) > 0.01f || rt_fabs(board_uv[t->uv + 7][0] * BOARD_PAGE - 400.0f) > 0.01f ||
        rt_fabs(board_uv[t->uv + 7][1] * BOARD_PAGE - 240.0f) > 0.01f || rt_fabs(board_uv[t->uv + 4][0] * BOARD_PAGE - 325.0f) > 0.01f) ExitProcess(1012);
    if (board_lookup(lists, verts, 0) || board_lookup(lists + 1, verts, 1)) ExitProcess(1012);
    /* A corner of the board that another face has as well: it stays as installed. */
    tris[5].a = 3;
    board_lists = board_triangles = board_points = 0;
    if (board_take(f, obj)) ExitProcess(1013);
    ship_page_source[1] = kept;
    *(WORD *)(image + 0xc8620) = kept_sets;
    board_count = board_corners = board_lists = board_triangles = board_points = 0;
    for (UINT i = 0; i < BOARD_HASH; ++i) board_hash[i] = 0;
}
