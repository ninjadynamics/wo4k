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
