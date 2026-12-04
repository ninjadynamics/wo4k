/* Included by test_render_init.c: Neon's road grit, one texel at a time (track_materials.c). Codes 992-994. */
static void test_track_detail(void) {
    BYTE p[4] = {100, 100, 100, 255};
    track_detail_texel(p, 0.38f, 128);
    if (p[0] != 100 || p[1] != 100 || p[2] != 100 || p[3] != 255) ExitProcess(992); /* (128: as it is) */
    track_detail_texel(p, 0.38f, 255); /* grey asphalt, the lightest grit: 1 + 0.38 * 127/128 */
    if (p[0] != 138 || p[1] != 138 || p[2] != 138) ExitProcess(993);
    BYTE yellow[4] = {0, 200, 255, 255}; /* (BGRA) a chevron: a strong colour takes a third as much, and stays within 255 */
    track_detail_texel(yellow, 0.38f, 255);
    if (yellow[0] != 0 || yellow[1] < 225 || yellow[1] > 227 || yellow[2] != 255) ExitProcess(994);
    BYTE dark[4] = {100, 100, 100, 255};
    track_detail_texel(dark, 0.38f, 0);
    if (dark[0] != 62 || dark[1] != 62 || dark[2] != 62) ExitProcess(993);
}

/* Neon's Sagarmatha B: ice made asphalt, frost glints, and the keys (all off unless a track sets them). Codes 995-999. */
static void test_sagarmatha_b(void) {
    BYTE teal[4] = {150, 140, 30, 255}; /* (BGRA) the lane's ice: slate, a little of its own tone kept */
    track_asphalt_texel(teal, 1.0f);
    if (teal[0] < 66 || teal[0] > 70 || teal[1] < 57 || teal[1] > 61 || teal[2] < 52 || teal[2] > 56 || teal[3] != 255) ExitProcess(995);
    BYTE chevron[4] = {127, 61, 31, 255}, kerb[4] = {40, 40, 180, 255}, snow[4] = {230, 230, 230, 255}, half[4] = {150, 140, 30, 255};
    track_asphalt_texel(chevron, 1.0f); track_asphalt_texel(kerb, 1.0f); track_asphalt_texel(snow, 1.0f);
    if (chevron[0] != 127 || chevron[1] != 61 || chevron[2] != 31 || kerb[2] != 180 || kerb[0] != 40 || snow[0] != 230 || snow[2] != 230) ExitProcess(996);
    track_asphalt_texel(half, 0.5f); /* (half of it: halfway) */
    if (half[0] < 106 || half[0] > 111 || half[1] < 97 || half[1] > 102 || half[2] < 39 || half[2] > 44) ExitProcess(997);
    UINT lit = 0, cool = 0;
    for (UINT y = 0; y < 64; ++y) for (UINT x = 0; x < 64; ++x) {
        float rgb[3] = {0.2f, 0.2f, 0.2f};
        mat_glint(rgb, 1.0f, x, y);
        if (rgb[1] > 0.2f) { ++lit; cool += rgb[2] > rgb[1] && rgb[1] > rgb[0]; }
    }
    if (lit < 60 || lit > 150 || cool != lit) ExitProcess(998); /* (one in forty of 4096, cold) */
    static SceneTrackProfile kept[SCENE_TRACK_SLOTS];
    BOOL was_loaded = scene_yaml_loaded;
    copy((BYTE *)kept, (const BYTE *)scene_profiles, sizeof(kept));
    static const char yaml[] = "defaults:\n  rt_mode: day_full\ntracks:\n  sagarmatha:\n    rt_track_asphalt: 0.8\n    rt_track_sheets: 0.6\n    rt_track_glint: 0.4\n    rt_ship_horizon: 0.18\n    rt_ship_bounce: 1.7\n";
    if (!scene_light_parse_yaml(yaml, sizeof(yaml) - 1u)) ExitProcess(999);
    const SceneTrackProfile *saga = scene_profiles + 2, *talons = scene_profiles + 1;
    if (saga->rt_track_asphalt != 0.8f || saga->rt_track_sheets != 0.6f || saga->rt_track_glint != 0.4f || saga->rt_ship_horizon != 0.18f || saga->rt_ship_bounce != 1.7f) ExitProcess(999);
    if (talons->rt_track_asphalt != 0 || talons->rt_track_sheets != 0 || talons->rt_track_glint != 0 || talons->rt_ship_horizon != 0 || talons->rt_ship_bounce != 1.0f) ExitProcess(999); /* (unset: as before) */
    copy((BYTE *)scene_profiles, (const BYTE *)kept, sizeof(kept));
    scene_yaml_loaded = was_loaded;
}
