/* Included by test_render_init.c: a screen's lines and flicker (track_materials.c, track_reflect.c). Codes 1014-1017. */
static void test_screens(void) {
    /* The wave: sin(2 pi x), within a thousandth. */
    static const float at[8][2] = {{0, 0}, {0.25f, 1}, {0.5f, 0}, {0.75f, -1}, {1.0f / 12.0f, 0.5f}, {0.125f, 0.70710678f}, {5.0f / 12.0f, 0.5f}, {0.9f, -0.58778525f}};
    for (UINT i = 0; i < 8; ++i) if (rt_fabs(screen_wave(at[i][0]) - at[i][1]) > 0.001f) ExitProcess(1014);
    /* The lines: half of them clear, half of them half as bright; twice a clear one times the most a corner's
     * colour is, a quarter over (the flicker's top); a corner's colour for all of it, a clear line as it is. */
    if (scan_texel(0, 1.0f) != 160 || scan_texel(SCAN_SIZE / 2u - 1u, 1.0f) != 160 || scan_texel(SCAN_SIZE / 2u, 1.0f) != 80 || scan_texel(SCAN_SIZE - 1u, 1.0f) != 80) ExitProcess(1015);
    if (scan_texel(SCAN_SIZE - 1u, 0) != 160 || scan_texel(SCAN_SIZE - 1u, 0.5f) != 120) ExitProcess(1015);
    if (rt_fabs(2.0f * 160.0f / 255.0f * (float)scan_colour(1.0f) / 255.0f - 1.0f) > 0.005f || rt_fabs(2.0f * 160.0f / 255.0f * (float)scan_colour(1.25f) / 255.0f - 1.25f) > 0.005f ||
        rt_fabs(2.0f * 160.0f / 255.0f * (float)scan_colour(0.75f) / 255.0f - 0.75f) > 0.005f) ExitProcess(1015);
    /* The flicker, in real time: five quarters at the wave's top, three quarters at its foot; none when off. */
    const LARGE_INTEGER kept_frequency = refresh_frequency, kept_at = present_at;
    SceneTrackProfile p;
    rt_zero(&p, sizeof(p));
    p.rt_board_flicker = 1.0f; p.rt_board_flicker_hz = 60.0f;
    refresh_frequency.QuadPart = 6000000; /* (a hundred thousand ticks to a wave) */
    present_at.QuadPart = 6000000LL * 1000 + 25000; /* a quarter of the way through one */
    if (rt_fabs(screen_brightness(&p) - 1.25f) > 0.002f) ExitProcess(1016);
    present_at.QuadPart = 6000000LL * 1000 + 75000;
    if (rt_fabs(screen_brightness(&p) - 0.75f) > 0.002f) ExitProcess(1016);
    present_at.QuadPart = 6000000LL * 1000 + 50000;
    if (rt_fabs(screen_brightness(&p) - 1.0f) > 0.002f) ExitProcess(1016);
    p.rt_board_flicker = 0.5f; present_at.QuadPart += 75000 - 50000;
    if (rt_fabs(screen_brightness(&p) - 0.875f) > 0.002f) ExitProcess(1016);
    p.rt_board_flicker = 0; present_at.QuadPart += 1;
    if (screen_brightness(&p) != 1.0f || screen_brightness(0) != 1.0f) ExitProcess(1016);
    refresh_frequency = kept_frequency; present_at = kept_at;
    /* Its keys: none unless a track asks (frozen, 2026-12-05). */
    static SceneTrackProfile kept[SCENE_TRACK_SLOTS];
    BOOL was_loaded = scene_yaml_loaded;
    copy((BYTE *)kept, (const BYTE *)scene_profiles, sizeof(kept));
    static const char yaml[] = "defaults:\n  rt_mode: day_full\ntracks:\n  gare_deuropa:\n    rt_board_scan: 0.4\n    rt_board_scan_lines: 900\n    rt_board_flicker: 0\n    rt_board_flicker_hz: 12\n";
    if (!scene_light_parse_yaml(yaml, sizeof(yaml) - 1u)) ExitProcess(1017);
    const SceneTrackProfile *gare = scene_profiles + 5, *talons = scene_profiles + 1;
    if (gare->rt_board_scan != 0.4f || gare->rt_board_scan_lines != 480.0f || gare->rt_board_flicker != 0 || gare->rt_board_flicker_hz != 12.0f) ExitProcess(1017);
    if (talons->rt_board_scan != 0 || talons->rt_board_scan_lines != 48.0f || talons->rt_board_flicker != 0 || talons->rt_board_flicker_hz != 60.0f) ExitProcess(1017); /* (off unless a track asks: frozen) */
    copy((BYTE *)scene_profiles, (const BYTE *)kept, sizeof(kept));
    scene_yaml_loaded = was_loaded;
}
