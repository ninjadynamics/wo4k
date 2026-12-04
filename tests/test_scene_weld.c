/* Included by test_render_init.c: the level's scenery sealed (scene_weld.c). Codes 976-986. */
static float weld_test_at[40][3];
static BYTE weld_test_kind[40];
static WORD weld_test_owner[40];
static UINT weld_test_tri[40][3];
static UINT weld_test_points, weld_test_triangles;
static UINT weld_test_point(float x, float y, float z, BYTE kind, WORD owner) {
    UINT i = weld_test_points++;
    weld_test_at[i][0] = x; weld_test_at[i][1] = y; weld_test_at[i][2] = z;
    weld_test_kind[i] = kind; weld_test_owner[i] = owner;
    return i;
}
static void weld_test_triangle(UINT a, UINT b, UINT c) {
    UINT *t = weld_test_tri[weld_test_triangles++];
    t[0] = a; t[1] = b; t[2] = c;
}
static BOOL weld_test_is(UINT i, float x, float y, float z) {
    return weld_test_at[i][0] == x && weld_test_at[i][1] == y && weld_test_at[i][2] == z;
}
static void weld_test_run(WeldSet *s) {
    rt_zero(s, sizeof(*s));
    s->points = weld_test_points; s->triangles = weld_test_triangles;
    s->at = weld_test_at; s->kind = weld_test_kind; s->owner = weld_test_owner; s->tri = weld_test_tri;
    if (!weld_set(s)) ExitProcess(976);
}
static void test_scene_weld(BYTE *image) {
    WeldSet s;
    /* A and B side by side, B's near corners a unit off along the wall (as Talon's light strips). */
    UINT a0 = weld_test_point(0, 0, 0, WELD_FREE, 0), a1 = weld_test_point(100, 0, 0, WELD_FREE, 0), a2 = weld_test_point(0, 100, 0, WELD_FREE, 0), a3 = weld_test_point(100, 100, 0, WELD_FREE, 0);
    weld_test_triangle(a0, a1, a2); weld_test_triangle(a2, a1, a3);
    UINT b0 = weld_test_point(101, -1, 0, WELD_FREE, 1), b1 = weld_test_point(200, 0, 0, WELD_FREE, 1), b2 = weld_test_point(101, 99, 0, WELD_FREE, 1), b3 = weld_test_point(200, 100, 0, WELD_FREE, 1);
    weld_test_triangle(b0, b1, b2); weld_test_triangle(b2, b1, b3);
    /* C: a picture laid two units over A, corner over corner. */
    UINT c0 = weld_test_point(0, 0, 2, WELD_FREE, 2), c1 = weld_test_point(100, 0, 2, WELD_FREE, 2), c2 = weld_test_point(0, 100, 2, WELD_FREE, 2), c3 = weld_test_point(100, 100, 2, WELD_FREE, 2);
    weld_test_triangle(c0, c1, c2); weld_test_triangle(c2, c1, c3);
    /* D: a sliver, two of its corners two units apart. */
    UINT d0 = weld_test_point(500, 0, 0, WELD_FREE, 3), d1 = weld_test_point(502, 0, 0, WELD_FREE, 3), d2 = weld_test_point(501, 50, 0, WELD_FREE, 3);
    weld_test_triangle(d0, d1, d2);
    /* R: the road; W: a wall standing at its edge, a unit off. */
    UINT r0 = weld_test_point(1000, 0, 0, WELD_FIXED, 0xffff), r1 = weld_test_point(1100, 0, 0, WELD_FIXED, 0xffff), r2 = weld_test_point(1100, 100, 0, WELD_FIXED, 0xffff), r3 = weld_test_point(1000, 100, 0, WELD_FIXED, 0xffff);
    weld_test_triangle(r0, r1, r2); weld_test_triangle(r0, r2, r3);
    UINT w0 = weld_test_point(1101, 1, 0, WELD_FREE, 4), w1 = weld_test_point(1100, 0, -100, WELD_FREE, 4), w2 = weld_test_point(1101, 99, 0, WELD_FREE, 4);
    weld_test_triangle(w0, w1, w2);
    /* E: a long edge; F: a corner a little off its middle. */
    UINT e0 = weld_test_point(0, 0, 500, WELD_FREE, 5), e1 = weld_test_point(300, 0, 500, WELD_FREE, 5), e2 = weld_test_point(0, 100, 500, WELD_FREE, 5), e3 = weld_test_point(300, 100, 500, WELD_FREE, 5);
    weld_test_triangle(e0, e1, e2); weld_test_triangle(e2, e1, e3);
    UINT f0 = weld_test_point(150, 1, 501, WELD_FREE, 6), f1 = weld_test_point(150, -100, 500, WELD_FREE, 6), f2 = weld_test_point(50, -100, 500, WELD_FREE, 6);
    weld_test_triangle(f0, f1, f2);
    /* G: left out (it moves): never touched, never a target. */
    UINT g0 = weld_test_point(0, 1, 1, WELD_OUT, 7), g1 = weld_test_point(0, 50, 50, WELD_OUT, 7), g2 = weld_test_point(0, 1, 50, WELD_OUT, 7);
    weld_test_run(&s);
    /* They meet (the first's corner, the same distance either way); the picture over A, next to B's corner too, stays. */
    if (!weld_test_is(b0, 100, 0, 0) || !weld_test_is(b2, 100, 100, 0) || !weld_test_is(a1, 100, 0, 0) || !weld_test_is(a3, 100, 100, 0)) ExitProcess(977);
    if (!weld_test_is(c0, 0, 0, 2) || !weld_test_is(c1, 100, 0, 2) || !weld_test_is(c2, 0, 100, 2) || !weld_test_is(c3, 100, 100, 2) || !s.layers) ExitProcess(978);
    if (!weld_test_is(d0, 500, 0, 0) || !weld_test_is(d1, 502, 0, 0) || !s.shared) ExitProcess(979);
    if (!weld_test_is(w0, 1100, 0, 0) || !weld_test_is(w2, 1100, 100, 0) || !weld_test_is(r1, 1100, 0, 0) || !weld_test_is(r2, 1100, 100, 0) || !weld_test_is(w1, 1100, 0, -100)) ExitProcess(980);
    if (rt_fabs(weld_test_at[f0][0] - 150) > 0.01f || rt_fabs(weld_test_at[f0][1]) > 0.01f || rt_fabs(weld_test_at[f0][2] - 500) > 0.01f || s.tees != 1) ExitProcess(981);
    if (!weld_test_is(g0, 0, 1, 1) || !weld_test_is(g1, 0, 50, 50) || !weld_test_is(g2, 0, 1, 50) || !weld_test_is(a0, 0, 0, 0)) ExitProcess(982);
    if (s.moved_count != 4) ExitProcess(983);
    weld_test_run(&s); /* (once more: nothing left to do) */
    if (s.moved_count || s.tees) ExitProcess(984);
    if (s.moved) VirtualFree(s.moved, 0, MEM_RELEASE);
    /* The level's own: two objects as the game has them, the second a unit off on each axis. */
    static BYTE one[0x40], two[0x40], skel_one[0x48], skel_two[0x48];
    static LitVertex points_one[4], points_two[4];
    static ShadowTriangle tris_one[2] = {{0, 1, 2, 0}, {2, 1, 3, 0}}, tris_two[2] = {{0, 1, 2, 0}, {2, 1, 3, 0}};
    static ShadowList list_one, list_two;
    static BYTE *objects[1];
    BYTE **was_objects = *(BYTE ***)(image + 0x6650fc), *was_track = *(BYTE **)(image + 0x65f794);
    WORD was_sets = *(WORD *)(image + 0xc8620);
    BOOL was_welded = scene_welded;
    const float corner[4][2] = {{0, 0}, {100, 0}, {0, 100}, {100, 100}};
    for (UINT i = 0; i < 4; ++i) {
        points_one[i].x = corner[i][0] / 4096.0f; points_one[i].y = corner[i][1] / 4096.0f; points_one[i].z = 0;
        points_two[i].x = corner[i][0] / 4096.0f; points_two[i].y = corner[i][1] / 4096.0f; points_two[i].z = 0;
    }
    ((SHORT *)skel_one)[0] = ((SHORT *)skel_one)[4] = ((SHORT *)skel_one)[8] = 4096;
    ((SHORT *)skel_two)[0] = ((SHORT *)skel_two)[4] = ((SHORT *)skel_two)[8] = 4096;
    ((LONG *)(skel_one + 0x14))[0] = 1000;
    ((LONG *)(skel_two + 0x14))[0] = 1101; ((LONG *)(skel_two + 0x14))[1] = 1; ((LONG *)(skel_two + 0x14))[2] = 1;
    list_one.count = 2; list_one.triangles = tris_one; list_two.count = 2; list_two.triangles = tris_two;
    BYTE *pair[2] = {one, two};
    LitVertex *pts[2] = {points_one, points_two};
    ShadowList *lists[2] = {&list_one, &list_two};
    BYTE *skels[2] = {skel_one, skel_two};
    for (UINT i = 0; i < 2; ++i) {
        BYTE *o = pair[i];
        o[0] = 'w'; o[1] = 'a'; o[2] = 'l'; o[3] = 'l';
        *(SHORT *)(o + 0x10) = 4; *(WORD *)(o + 0x18) = 0x3039;
        *(ShadowList **)(o + 0x1c) = lists[i]; *(LitVertex **)(o + 0x2c) = pts[i]; *(BYTE **)(o + 0x30) = skels[i];
        *(BYTE **)(o + 0x3c) = i ? 0 : two;
    }
    objects[0] = one;
    *(BYTE ***)(image + 0x6650fc) = objects; *(BYTE **)(image + 0x65f794) = 0; *(WORD *)(image + 0xc8620) = 0;
    scene_welded = FALSE;
    scene_weld_level();
    /* Two's left corners onto one's right ones (whole units, so exactly): 1100,0,0 is -1,-1,-1 from two's origin. */
    BOOL met = points_two[0].x == -1.0f / 4096.0f && points_two[0].y == -1.0f / 4096.0f && points_two[0].z == -1.0f / 4096.0f &&
               points_two[2].x == -1.0f / 4096.0f && points_two[2].y == 99.0f / 4096.0f && points_two[2].z == -1.0f / 4096.0f;
    BOOL kept = points_one[1].x == 100.0f / 4096.0f && points_one[1].y == 0 && points_one[1].z == 0 && points_two[1].x == 100.0f / 4096.0f && points_two[1].z == 0;
    *(BYTE ***)(image + 0x6650fc) = was_objects; *(BYTE **)(image + 0x65f794) = was_track; *(WORD *)(image + 0xc8620) = was_sets;
    if (!met) ExitProcess(985);
    if (!kept || !scene_welded) ExitProcess(986);
    scene_welded = was_welded;
}

/* Two objects' shared corner, put by the camera's view as one point (tl_view.c ExactView, queue_jobs.c). Codes 987-990. */
static void test_exact_view(void) {
    ExactView was;
    int was_wanted = exact_wanted;
    copy((BYTE *)&was, (const BYTE *)&exact_view, sizeof(was));
    exact_wanted = 1; /* (off unless asked for) */
    float sy, cy, sp, cpi;
    refresh_sincos(296.0f * (3.14159265f / 180.0f), &sy, &cy); refresh_sincos(6.0f * (3.14159265f / 180.0f), &sp, &cpi);
    const float ahead[3] = {sy * cpi, sp, cy * cpi}, right[3] = {cy, 0, -sy}, down[3] = {-sp * sy, cpi, -sp * cy};
    float camera[16], turn[16], view[16];
    rt_zero(camera, sizeof(camera)); rt_zero(turn, sizeof(turn));
    camera[0] = camera[5] = camera[10] = camera[15] = 1;
    camera[12] = -45355.0f / 4096.0f; camera[13] = 4323.0f / 4096.0f; camera[14] = 37470.0f / 4096.0f; /* (the skeleton holds the place negated) */
    for (UINT i = 0; i < 3; ++i) { turn[i * 4 + 0] = right[i]; turn[i * 4 + 1] = down[i]; turn[i * 4 + 2] = ahead[i]; }
    turn[15] = 1;
    precise_mul(view, camera, turn);
    exact_view_take(view);
    if (!exact_view.ok) ExitProcess(987);
    /* Talon's light strip: grid2's and wall_a5's corner, sealed at 45097,-4811,-37311. */
    const float origin[2][3] = {{43758, -3423, -42164}, {44100, -3000, -39000}}, corner[3] = {45097, -4811, -37311};
    float put[2][3], plain[2][3];
    for (UINT k = 0; k < 2; ++k) {
        float world[16], m[16], o[3], local[3];
        rt_zero(world, sizeof(world));
        world[0] = world[5] = world[10] = world[15] = 1;
        for (UINT q = 0; q < 3; ++q) { world[12 + q] = origin[k][q] / 4096.0f; local[q] = (corner[q] - origin[k][q]) / 4096.0f; }
        precise_mul(m, world, view);
        if (queue_exact(&exact_view, m, o) != 1 || o[0] != world[12] || o[1] != world[13] || o[2] != world[14]) ExitProcess(988);
        queue_exact_point(&exact_view, o, local, put[k]);
        for (UINT q = 0; q < 3; ++q) plain[k][q] = local[0] * m[q] + local[1] * m[4 + q] + local[2] * m[8 + q] + m[12 + q];
        float moved[16]; /* not at whole units (a moving thing): as before */
        copy((BYTE *)moved, (const BYTE *)m, sizeof(moved));
        moved[12] += 0.3f / 4096.0f * view[0]; moved[13] += 0.3f / 4096.0f * view[1]; moved[14] += 0.3f / 4096.0f * view[2];
        moved[0] = m[0] * 0.999f;
        if (queue_exact(&exact_view, moved, o) != 0) ExitProcess(990);
        moved[0] = m[0];
        if (queue_exact(&exact_view, moved, o) != 2) ExitProcess(990);
    }
    if (put[0][0] != put[1][0] || put[0][1] != put[1][1] || put[0][2] != put[1][2]) ExitProcess(989); /* one point */
    for (UINT k = 0; k < 2; ++k) for (UINT q = 0; q < 3; ++q) if (rt_fabs(put[k][q] - plain[k][q]) > 1e-5f) ExitProcess(989); /* where it was */
    copy((BYTE *)&exact_view, (const BYTE *)&was, sizeof(was));
    exact_wanted = was_wanted;
}
/* An edge two triangles share, cut at the near plane from either end (tl_patch.c tl_cut): one point. Code 991. */
static void test_cut_edge(void) {
    TlView v;
    rt_zero(&v, sizeof(v));
    v.wide = v.high = 1.0f; v.guard = TL_GUARD;
    const TlClip p = {0.1f, 0.7f, -0.3f, 1.3f}, q = {2.9f, -1.3f, 4.7f, 5.1f}, r = {-1.7f, 2.3f, 3.1f, 3.9f}, s = {3.3f, 2.9f, 2.2f, 3.3f};
    const TlClip *one[3] = {&p, &q, &r}, *two[3] = {&q, &p, &s}; /* (the other way round, as a neighbour has it) */
    TlCorner a[10], b[10];
    rt_zero(a, sizeof(a)); rt_zero(b, sizeof(b));
    for (UINT i = 0; i < 3; ++i) { a[i].c = *one[i]; b[i].c = *two[i]; a[i].u = b[i].u = (float)i; }
    UINT na = tl_cut(&v, a, 3), nb = tl_cut(&v, b, 3);
    float t = p.z / (p.z - q.z), want[2] = {p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t};
    int ia = -1, ib = -1;
    for (UINT i = 0; i < na; ++i) if (a[i].c.z == 0 && rt_fabs(a[i].c.x - want[0]) < 1e-3f && rt_fabs(a[i].c.y - want[1]) < 1e-3f) ia = (int)i;
    for (UINT i = 0; i < nb; ++i) if (b[i].c.z == 0 && rt_fabs(b[i].c.x - want[0]) < 1e-3f && rt_fabs(b[i].c.y - want[1]) < 1e-3f) ib = (int)i;
    if (na < 4 || nb < 4 || ia < 0 || ib < 0) ExitProcess(991);
    if (a[ia].c.x != b[ib].c.x || a[ia].c.y != b[ib].c.y || a[ia].c.w != b[ib].c.w) ExitProcess(991);
}
