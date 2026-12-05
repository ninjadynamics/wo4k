/* What things are made of. manifests/materials.txt lists every picture on the race sheets
 * by where it lies, with its material; from that each page of the road gets a page of
 * gloss: how much of what is round it a texel throws back when dry. A metal's dark parts
 * throw back next to nothing, as on the ships. */
#define MAT_RECTS 1024u
#define MAT_GLOSS_SIZE 256u
typedef struct Material { const char *name; float gloss, tint, floor; } Material; /* floor: what its dark parts keep */
static const Material materials[] = {
    {"none", 0, 0, 0},            {"metal", 1.00f, 0.55f, 0.06f},   {"metal_dull", 0.45f, 0.45f, 0.05f}, {"painted_metal", 0.62f, 0.25f, 0.06f},
    {"glass", 1.00f, 0.10f, 0.45f}, {"asphalt", 0.62f, 0.10f, 0.12f}, {"concrete", 0.50f, 0.10f, 0.12f},  {"concrete_smooth", 0.70f, 0.10f, 0.18f},
    {"paint", 0.80f, 0.20f, 0.10f}, {"pad", 0.90f, 0.40f, 0.08f},     {"wood", 0.24f, 0.30f, 0.10f},      {"rock", 0.16f, 0.10f, 0.10f},
    {"stone", 0.14f, 0.30f, 0.10f}, {"brick", 0.12f, 0.20f, 0.10f},   {"ash", 0.05f, 0.10f, 0.10f},       {"ice", 0.85f, 0.15f, 0.55f},
    {"snow", 0.10f, 0.00f, 0.50f},  {"rock_snow", 0.10f, 0.00f, 0.10f}, {"rock_lamps", 0.12f, 0.10f, 0.10f}, {"kerb", 0.78f, 0.20f, 0.10f},
    {"board", 0.45f, 0.10f, 0.30f}, {"lamp", 0, 0, 0},                {"foliage", 0, 0, 0},               {"crowd", 0, 0, 0}, {"water", 0.90f, 0, 0.6f},     {"wall_lamps", 0.50f, 0.10f, 0.12f}, {"rail", 0.95f, 0.50f, 0.14f},
    {"rust", 0.40f, 0.60f, 0.04f}};
#define MAT_BOARD 20u
#define MAT_RUST 27u /* signs of painted plate, rusted: rough, and no coat over it */
#define MAT_WALL_LAMPS 25u
#define MAT_RAIL 26u /* of metal: guard rails, pipes, the barriers beside a road; not its curbs */
#define MAT_COUNT (sizeof(materials) / sizeof(materials[0]))
typedef struct MatRect { BYTE sheet, page, what, kind, number; WORD x, y, w, h; } MatRect; /* R13: the kind R, its number 13 */
static MatRect mat_rect[MAT_RECTS];
static UINT mat_rects;
static BOOL mat_read;
static DWORD prop_sheet[SCENE_TRACK_SLOTS]; /* prop_metal.c */
static UiHdPage mat_gloss[SHIP_SLOTS];      /* what a material keeps back: 1 less its gloss */
static BYTE mat_keeps[SHIP_SLOTS][64 * 64]; /* the same, small */

static UINT mat_named(const char *name, UINT n) {
    for (UINT i = 0; i < MAT_COUNT; ++i) {
        UINT k = 0;
        while (k < n && materials[i].name[k] && materials[i].name[k] == name[k]) ++k;
        if (k == n && !materials[i].name[k]) return i;
    }
    return 0;
}
static void mat_parse(const char *t, UINT length) {
    UINT at = 0, sheet = 0;
    mat_rects = 0;
    for (UINT i = 0; i < SCENE_TRACK_SLOTS; ++i) prop_sheet[i] = 0;
    while (at < length) {
        UINT end = at, v[5] = {0, 0, 0, 0, 0}, n = 0;
        while (end < length && t[end] != '\n') ++end;
        if (t[at] == '[') { /* [nrace05] gare_deuropa */
            sheet = 0;
            for (UINT i = at + 1; i < end && t[i] != ']'; ++i) if (t[i] >= '0' && t[i] <= '9') sheet = sheet * 10 + (UINT)(t[i] - '0');
        } else if (t[at] == 'p' && sheet && sheet < SCENE_TRACK_SLOTS) { /* props 6 9: the pages with what moves */
            for (UINT i = at; i < end; ++i) if (t[i] >= '0' && t[i] <= '9') {
                UINT page = 0;
                while (i < end && t[i] >= '0' && t[i] <= '9') page = page * 10 + (UINT)(t[i++] - '0');
                if (page < 32) prop_sheet[sheet] |= 1u << page;
            }
        } else if ((t[at] == 'R' || t[at] == 'S') && sheet && mat_rects < MAT_RECTS) {
            UINT i = at, number = 0;
            while (i < end && t[i] != ' ') { if (t[i] >= '0' && t[i] <= '9') number = number * 10 + (UINT)(t[i] - '0'); ++i; }
            while (n < 5) {
                while (i < end && t[i] == ' ') ++i;
                if (i >= end || t[i] < '0' || t[i] > '9') break;
                while (i < end && t[i] >= '0' && t[i] <= '9') v[n] = v[n] * 10 + (UINT)(t[i++] - '0');
                ++n;
            }
            while (i < end && t[i] == ' ') ++i;
            UINT from = i;
            while (i < end && ((t[i] >= 'a' && t[i] <= 'z') || t[i] == '_')) ++i;
            if (n == 5 && i > from) {
                MatRect *r = mat_rect + mat_rects++;
                r->sheet = (BYTE)sheet; r->kind = (BYTE)t[at]; r->number = (BYTE)number; r->page = (BYTE)v[0]; r->what = (BYTE)mat_named(t + from, i - from);
                r->x = (WORD)v[1]; r->y = (WORD)v[2]; r->w = (WORD)v[3]; r->h = (WORD)v[4];
            }
        }
        at = end + 1;
    }
}
static void mat_load_file(const WCHAR *path) {
    mat_read = TRUE;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size;
    DWORD got = 0;
    if (GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart < 1024 * 1024) {
        char *t = (char *)rt_valloc((UINT)size.QuadPart + 1u);
        if (t && ReadFile(f, t, (DWORD)size.QuadPart, &got, 0)) mat_parse(t, got);
        if (t) VirtualFree(t, 0, MEM_RELEASE);
    }
    CloseHandle(f);
    wo_render_event("materials", mat_rects);
}
static void mat_load(void) { /* beside lighting.yaml */
    if (mat_read) return;
    WCHAR path[MAX_PATH];
    UINT n = 0, cut = 0;
    for (; scene_yaml_path[n] && n + 16 < MAX_PATH; ++n) { path[n] = scene_yaml_path[n]; if (path[n] == L'\\' || path[n] == L'/') cut = n + 1; }
    if (!n) return;
    const WCHAR *name = L"materials.txt";
    for (n = cut; (path[n] = *name++); ++n) {}
    mat_load_file(path);
}
#define mat_sheet_of(name) track_page_slot(name) /* nrace05.tga: 5 */
/* The material of a page at (u, v), or 0. */
static UINT mat_at(UINT sheet, UINT page, float u, float v) {
    UINT x = (UINT)(light_clamp(u, 0, 0.9999f) * 256.0f), y = (UINT)(light_clamp(v, 0, 0.9999f) * 256.0f);
    for (UINT i = 0; i < mat_rects; ++i) {
        const MatRect *r = mat_rect + i;
        if (r->sheet == sheet && r->page == page && x >= r->x && x < (UINT)r->x + r->w && y >= r->y && y < (UINT)r->y + r->h) return r->what;
    }
    return 0;
}
/* A board's own colour has a grain, as vinyl and painted tin do, all over it, its bars as well (which
 * are a texel of its picture): a page that tiles, over the board, twice which is the board. */
#define GRAIN_SIZE 256u
#define GRAIN_UNITS 640.0f /* of the track, for one of it */
static UiHdPage grain_page;
static void *grain_device;
static float grain_made;
static float mat_noise(UINT x, UINT y) { UINT h = x * 374761393u + y * 668265263u; h = (h ^ h >> 13) * 1274126177u; return (float)((h ^ h >> 16) & 0xffffu) * (2.0f / 65535.0f) - 1.0f; }
static float mat_soft_noise(UINT x, UINT y, UINT step, UINT of) { /* that tiles: GRAIN_SIZE a multiple of `step` */
    UINT n = GRAIN_SIZE / step, i = x / step, j = y / step, k = (i + 1u) % n, l = (j + 1u) % n;
    float a = (float)(x % step) / (float)step, b = (float)(y % step) / (float)step;
    a = a * a * (3.0f - 2.0f * a); b = b * b * (3.0f - 2.0f * b);
    float top = mat_noise(i + of, j) + (mat_noise(k + of, j) - mat_noise(i + of, j)) * a, low = mat_noise(i + of, l) + (mat_noise(k + of, l) - mat_noise(i + of, l)) * a;
    return top + (low - top) * b;
}
/* The light in a clear coat: long streaks with crisp sides, and nothing between them. It tiles. */
static UiHdPage coat_page;
static float coat_streak(float p, float at, float half, float edge) { float d = rt_fabs(p - at); if (d > 0.5f) d = 1.0f - d; return 1.0f - light_smoothstep(half - edge, half + edge, d); }
static float coat_at(UINT x, UINT y) {
    float p = (float)((x * 3u + y) % GRAIN_SIZE) / (float)GRAIN_SIZE, cloud = 0.72f + 0.28f * mat_soft_noise(x, y, 64, 811), wave = p + 0.012f * mat_soft_noise(x, y, 128, 2203);
    wave -= wave >= 1.0f ? 1.0f : wave < 0 ? -1.0f : 0;
    return light_clamp((coat_streak(wave, 0.22f, 0.085f, 0.020f) + 0.65f * coat_streak(wave, 0.365f, 0.020f, 0.010f) + 0.30f * coat_streak(wave, 0.70f, 0.050f, 0.030f)) * cloud, 0, 1);
}
static void coat_make(void) {
    BYTE *out = (BYTE *)rt_valloc(GRAIN_SIZE * GRAIN_SIZE * 4u);
    coat_handle = 0;
    if (!out) return;
    for (UINT y = 0; y < GRAIN_SIZE; ++y) for (UINT x = 0; x < GRAIN_SIZE; ++x) { BYTE *o = out + (y * GRAIN_SIZE + x) * 4u; o[0] = o[1] = o[2] = (BYTE)(coat_at(x, y) * 255.0f + 0.5f); o[3] = 255; }
    if (ship_upload_as(out, GRAIN_SIZE, 6, &coat_page, TRUE)) coat_handle = coat_page.handle;
    VirtualFree(out, 0, MEM_RELEASE);
}
static void grain_ready(float much) {
    void *device = *(void **)(game + 0xc8d10);
    if (grain_page.handle && grain_device == device && grain_made == much) { grain_handle = grain_page.handle; coat_handle = coat_page.handle; return; }
    grain_handle = coat_handle = 0;
    BYTE *out = much > 0 && device ? (BYTE *)rt_valloc(GRAIN_SIZE * GRAIN_SIZE * 4u) : 0;
    if (!out) return;
    for (UINT y = 0; y < GRAIN_SIZE; ++y) for (UINT x = 0; x < GRAIN_SIZE; ++x) {
        float g = 0.008f * mat_noise(x, y) + 0.012f * mat_soft_noise(x, y, 4, 977) + 0.009f * mat_soft_noise(x, y, 32, 5003);
        BYTE *o = out + (y * GRAIN_SIZE + x) * 4u;
        o[0] = o[1] = o[2] = (BYTE)(light_clamp(127.5f * (1.0f + g * much), 0, 255.0f) + 0.5f);
        o[3] = 255;
    }
    if (ship_upload_as(out, GRAIN_SIZE, 6, &grain_page, TRUE)) { grain_handle = grain_page.handle; grain_device = device; grain_made = much; coat_make(); }
    VirtualFree(out, 0, MEM_RELEASE);
}
/* --- Screens --- A screen's lines (rt_board_scan): a picture that tiles, one dark line and one clear, laid
 * over the screen (track_reflect.c), twice it times its corners' colour times what is there (as the grain):
 * the clear lines lighter than grey, so that the flicker can go over all of it as well as under. The smaller copies are the lines' mean, so far off they are an
 * even shade, never a pattern of their own. */
#define SCAN_SIZE 32u
#define SCAN_CLEAR 160.0f /* a clear line: twice it times the most a corner's colour is, 1.25 and a hair (the flicker's top) */
static UiHdPage scan_page;
static void *scan_device;
static float scan_made = -1.0f;
static BYTE scan_texel(UINT y, float much) { return (BYTE)(SCAN_CLEAR * (y < SCAN_SIZE / 2u ? 1.0f : 1.0f - 0.5f * much) + 0.5f); }
/* The corners' colour that shows a screen at `k` of its brightness on its clear lines. */
static DWORD scan_colour(float k) { return (DWORD)light_clamp(k * 255.0f * 127.5f / SCAN_CLEAR + 0.5f, 0, 255.0f); }
static void scan_ready(float much) {
    void *device = *(void **)(game + 0xc8d10);
    if (scan_page.handle && scan_device == device && scan_made == much) { scan_handle = scan_page.handle; return; }
    scan_handle = 0;
    BYTE *out = device ? (BYTE *)rt_valloc(SCAN_SIZE * SCAN_SIZE * 4u) : 0;
    if (!out) return;
    for (UINT y = 0; y < SCAN_SIZE; ++y) for (UINT x = 0; x < SCAN_SIZE; ++x) { BYTE *o = out + (y * SCAN_SIZE + x) * 4u; o[0] = o[1] = o[2] = scan_texel(y, much); o[3] = 255; }
    if (ship_upload_as(out, SCAN_SIZE, 6, &scan_page, TRUE)) { scan_handle = scan_page.handle; scan_device = device; scan_made = much; }
    VirtualFree(out, 0, MEM_RELEASE);
}
/* sin(2 pi x), for x in [0, 1) (a polynomial: within a thousandth). */
static float screen_wave(float x) {
    float t = (x - (float)(LONG)x) * 2.0f - 1.0f; /* -1..1: a half turn back to a half turn on */
    float a = t * 3.14159265f, a2 = a * a;
    return -(a * (1.0f - a2 / 6.0f * (1.0f - a2 / 20.0f * (1.0f - a2 / 42.0f * (1.0f - a2 / 72.0f * (1.0f - a2 / 110.0f)))))); /* sin(a + pi) = -sin(a) */
}
/* A screen's brightness as it is shown now (rt_board_flicker): between 1 - flicker / 4 and 1 + flicker / 4
 * (Bruno: "between 75% and 125%"), at rt_board_flicker_hz in real time, whatever the frames come at; one value
 * for all of a frame. */
static float screen_brightness(const SceneTrackProfile *p) {
    static LONGLONG at = -1;
    static float now = 1.0f;
    if (!p || p->rt_board_flicker <= 0 || p->rt_board_flicker_hz <= 0 || !refresh_frequency.QuadPart) return 1.0f;
    if (present_at.QuadPart != at) {
        at = present_at.QuadPart;
        const double turns = (double)at / (double)refresh_frequency.QuadPart * (double)p->rt_board_flicker_hz;
        now = 1.0f + 0.25f * p->rt_board_flicker * screen_wave((float)(turns - (double)(LONGLONG)turns));
    }
    return now;
}
/* Does scenery of it mirror, by itself? Metal and glass do; boards and lamps are their own light. */
static BOOL mat_mirrors(UINT what) { return (what >= 1 && what <= 4) || what == 9 || what == 15 || what == 24 || what == MAT_RAIL; }
/* Damp is all of wet, in fewer places: the clouds say where. */
static float ref_wetness(float wet) { return light_smoothstep(0, 0.55f, wet); }
static float mat_gloss_of(UINT what, float r, float g, float b, float *rgb) { /* as shown */
    const Material *m = materials + what;
    float lum = 0.299f * r + 0.587f * g + 0.114f * b, top = r > g ? r : g, bright, k;
    if (b > top) top = b;
    if (what == 15) bright = 1.0f - 0.75f * light_smoothstep(0.50f, 0.78f, lum); /* the snow on ice is dull */
    else bright = m->floor + (1.0f - m->floor) * light_smoothstep(0.05f, 0.52f, lum);
    k = m->gloss * bright;
    for (UINT q = 0; q < 3; ++q) {
        float own = (q == 0 ? r : (q == 1 ? g : b)) / (top > 0.02f ? top : 0.02f);
        rgb[q] = k * (1.0f + (own - 1.0f) * m->tint);
    }
    return k;
}
/* A page of the road as it was loaded: its gloss. */
/* The stones in what a road is of shine one more than the next: the same that stand up in its
 * relief (track_relief_write). About 1. */
#ifndef MAT_GRAIN
#define MAT_GRAIN 1.0f
#endif
#define TRACK_RELIEF 1024u
/* Frost on clear asphalt (rt_track_glint, Neon's Sagarmatha B): here and there a texel of the gloss a crystal, cold,
 * which catches the sky or a lamp as the eye goes by; few, and small. */
static void mat_glint(float *rgb, float glint, UINT x, UINT y) {
    DWORD h = rt_hash(x * 73856093u ^ y * 19349663u ^ 0x5eedu);
    if ((h & 1023u) >= 26u) return; /* (one in forty) */
    float lift = 1.0f + glint * (1.4f + 1.2f * (float)(h >> 22 & 255u) / 255.0f);
    rgb[0] *= lift * 0.92f; rgb[1] *= lift; rgb[2] *= lift * 1.12f;
}
static float mat_grain(UINT what, UINT x, UINT y) {
    if (!(what >= 5 && what <= 8) && !(what >= 11 && what <= 13) && what != 19) return 1.0f;
    float g = (ship_smooth_noise((int)x + 13, (int)y + 57, 3) - 0.5f) * 1.10f + (ship_smooth_noise((int)x + 13, (int)y + 57, 2) - 0.5f) * 0.70f + (ship_noise((int)x, (int)y) - 0.5f) * 0.45f;
    return light_clamp(1.0f + MAT_GRAIN * g, 0.25f, 2.0f);
}
static void mat_gloss_build(UINT slot, const char *name, UINT page, const BYTE *pixels, UINT width) {
    UINT sheet = mat_sheet_of(name);
    if (slot >= SHIP_SLOTS) return;
    ui_hd_release(mat_gloss + slot);
    mat_load();
    if (!sheet || page > 3 || !mat_rects || !pixels || width < 256) return;
    UINT size = width < MAT_GLOSS_SIZE ? width : MAT_GLOSS_SIZE, step = width / size;
    BYTE *out = (BYTE *)rt_valloc(size * size * 4u);
    if (!out) return;
    const SceneTrackProfile *profile = scene_profiles + sheet;
    BOOL grainy = scene_yaml_loaded && profile->rt_track_dry >= 0.6f && (profile->rt_track_ice <= 0 || profile->rt_track_glint > 0) && profile->rt_track_relief > 0;
    const float glint = scene_yaml_loaded ? profile->rt_track_glint : 0;
    const UINT asphalt = mat_named("asphalt", 7);
    ship_tables();
    static BYTE what[256 * 256];
    for (UINT i = 0; i < sizeof(what); ++i) what[i] = 0;
    for (UINT i = 0; i < mat_rects; ++i) {
        const MatRect *r = mat_rect + i;
        if (r->sheet != sheet || r->page != page) continue;
        for (UINT y = r->y; y < (UINT)r->y + r->h && y < 256; ++y) for (UINT x = r->x; x < (UINT)r->x + r->w && x < 256; ++x) what[y * 256 + x] = r->what;
    }
    /* The smaller copies of the tiles beside them are no rectangles of the list: they are of
     * whatever the sheet's road is most. */
    for (UINT y = 0; y < size; ++y) for (UINT x = 0; x < size; ++x) {
        UINT sum[3] = {0, 0, 0}, n = 0;
        for (UINT j = 0; j < step; j += step > 2 ? step / 2 : 1) for (UINT i = 0; i < step; i += step > 2 ? step / 2 : 1) {
            const BYTE *c = pixels + ((y * step + j) * width + x * step + i) * 4u;
            for (UINT q = 0; q < 3; ++q) sum[q] += c[2 - q];
            ++n;
        }
        float rgb[3], k = 1.0f / (255.0f * (float)n);
        UINT w = what[(y * 256 / size) * 256 + x * 256 / size];
        mat_gloss_of(w ? w : 5, (float)sum[0] * k, (float)sum[1] * k, (float)sum[2] * k, rgb);
        if (grainy) { float g = mat_grain(w ? w : 5, x * TRACK_RELIEF / size, y * TRACK_RELIEF / size); for (UINT q = 0; q < 3; ++q) rgb[q] *= g; }
        if (glint > 0 && w == asphalt) mat_glint(rgb, glint, x, y);
        BYTE *d = out + (y * size + x) * 4u;
        for (UINT q = 0; q < 3; ++q) d[2 - q] = (BYTE)(255.5f - light_clamp(rgb[q], 0, 1) * 255.0f);
        d[3] = 255;
    }
    for (UINT y = 0; y < 64; ++y) for (UINT x = 0; x < 64; ++x) {
        UINT part = size / 64, sum = 0;
        for (UINT j = 0; j < part; ++j) for (UINT i = 0; i < part; ++i) { const BYTE *c = out + ((y * part + j) * size + x * part + i) * 4u; sum += c[0] + 2u * c[1] + c[2]; }
        mat_keeps[slot][y * 64 + x] = (BYTE)(sum / (part * part * 4u));
    }
    UINT levels = 1;
    while (size >> levels >= 8) ++levels;
    ship_upload(out, size, levels, mat_gloss + slot);
    VirtualFree(out, 0, MEM_RELEASE);
}
static UiHdPage mat_lamp[SHIP_SLOTS];
static void mat_page_loaded(UINT slot) { ui_hd_release(mat_gloss + slot); ui_hd_release(mat_lamp + slot); }
static float mat_mean_gloss(UINT slot, const float *lo, const float *hi) { /* of a part of a page */
    if (slot >= SHIP_SLOTS || !mat_gloss[slot].handle) return 0.35f;
    UINT x0 = (UINT)(light_clamp(lo[0], 0, 0.999f) * 64.0f), x1 = (UINT)(light_clamp(hi[0], 0, 0.999f) * 64.0f), y0 = (UINT)(light_clamp(lo[1], 0, 0.999f) * 64.0f), y1 = (UINT)(light_clamp(hi[1], 0, 0.999f) * 64.0f), sum = 0, n = 0;
    for (UINT y = y0; y <= y1; ++y) for (UINT x = x0; x <= x1; ++x) { sum += mat_keeps[slot][y * 64 + x]; ++n; }
    return 1.0f - (float)sum / (255.0f * (float)(n ? n : 1u));
}
/* The lamps alone of a page with a wall on it that has some in its picture. */
static void mat_lamp_build(UINT slot, const char *name, UINT page, const BYTE *pixels, UINT width) {
    UINT sheet = mat_sheet_of(name), size = width < 512u ? width : 512u, step = size ? width / size : 0, found = 0;
    if (slot >= SHIP_SLOTS) return;
    ui_hd_release(mat_lamp + slot);
    mat_load();
    for (UINT i = 0; i < mat_rects; ++i) found += mat_rect[i].sheet == sheet && mat_rect[i].page == page && mat_rect[i].what == MAT_WALL_LAMPS;
    if (!sheet || !found || !pixels || width < 256) return;
    BYTE *out = (BYTE *)rt_valloc(size * size * 4u);
    if (!out) return;
    for (UINT i = 0; i < mat_rects; ++i) {
        const MatRect *r = mat_rect + i;
        if (r->sheet != sheet || r->page != page || r->what != MAT_WALL_LAMPS) continue;
        for (UINT y = r->y * size / 256u; y < (UINT)(r->y + r->h) * size / 256u && y < size; ++y) for (UINT x = r->x * size / 256u; x < (UINT)(r->x + r->w) * size / 256u && x < size; ++x) {
            const BYTE *c = pixels + (y * step * width + x * step) * 4u;
            BYTE *d = out + (y * size + x) * 4u, top = c[0] > c[1] ? c[0] : c[1];
            if (c[2] > top) top = c[2];
            float k = light_smoothstep(0.50f, 0.78f, (float)top / 255.0f);
            for (UINT q = 0; q < 3; ++q) d[q] = (BYTE)((float)c[q] * k + 0.5f);
        }
    }
    for (UINT i = 0; i < size * size; ++i) out[i * 4u + 3u] = 255;
    ship_upload(out, size, 5, mat_lamp + slot);
    VirtualFree(out, 0, MEM_RELEASE);
}
static DWORD mat_lamp_handle(DWORD texture) { int s = ship_texture_slot(texture); return s < 0 ? 0 : mat_lamp[s].handle; }
static DWORD mat_gloss_handle(DWORD texture) { int s = ship_texture_slot(texture); return s < 0 ? 0 : mat_gloss[s].handle; }
/* --- Clouds --- as a painter would lay them over a mask: two sizes of them over the world,
 * the pattern the shine keeps to. One texture, tiling, for a track's own weather: dry, it
 * thins the shine out and never away; raining, it is damp ground and standing water with
 * an edge to it; frozen, patches of ice. Its alpha is what they keep back of the shine, its
 * colour what water takes off the ground. */
#define CLOUD_SIZE 512u
#define CLOUD_SPAN 34000.0f /* of the world, the whole of it */
static UiHdPage cloud_page, cloud_spare; /* the one before, until what was queued with it is drawn */
static DWORD cloud_spare_serial;
static void *cloud_device;
static float cloud_keeps, cloud_darkens; /* on the whole */
static float cloud_noise(UINT x, UINT y, UINT cells, UINT seed) { /* 0..1, tiling */
    float fx = (float)x * (float)cells / (float)CLOUD_SIZE, fy = (float)y * (float)cells / (float)CLOUD_SIZE;
    UINT ix = (UINT)fx, iy = (UINT)fy;
    fx -= (float)ix; fy -= (float)iy;
    fx = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f); fy = fy * fy * fy * (fy * (fy * 6.0f - 15.0f) + 10.0f);
    float c[4];
    for (UINT k = 0; k < 4; ++k) c[k] = (float)(rt_hash(rt_hash((ix + (k & 1)) % cells + seed * 7919u) + (iy + (k >> 1)) % cells * 104729u) & 4095u) * (1.0f / 4095.0f);
    return (c[0] * (1 - fx) + c[1] * fx) * (1 - fy) + (c[2] * (1 - fx) + c[3] * fx) * fy;
}
static float cloud_at(UINT x, UINT y, UINT cells, UINT seed, UINT sizes) { /* clouds: each size half as strong as the one before */
    float sum = 0, all = 0, k = 1;
    for (UINT i = 0; i < sizes && cells < CLOUD_SIZE / 2; ++i, cells *= 2, k *= 0.55f) { sum += k * cloud_noise(x, y, cells, seed + i); all += k; }
    return sum / all;
}
static struct { BYTE *out; float wet, ice, least; } cloud_job;
static void cloud_row(UINT y, void *arg) {
    (void)arg;
    float wet = ref_wetness(cloud_job.wet), rains = light_smoothstep(0.50f, 1.0f, cloud_job.wet), least = cloud_job.least;
    for (UINT x = 0; x < CLOUD_SIZE; ++x) {
        float big = cloud_at(x, y, 5, 11, 4), small = cloud_at(x, y, 12, 29, 4), shine, dark;
        /* From one to the other slowly: it is to be felt, and not seen. */
        float c = light_smoothstep(0.26f, 0.74f, 0.66f * big + 0.34f * small);
        shine = least + (1.0f - least) * c;
        dark = 0.13f * c * wet; /* damp: where the clouds are, and a little darker there */
        /* Rain: wet all over, more so in the hollows. */
        float rain = 0.58f + 0.20f * c;
        shine += (rain - shine) * rains;
        dark += (0.02f + 0.11f * c - dark) * rains;
        /* Ice: in sheets, and what is between them dull. */
        float sheet = light_smoothstep(0.42f, 0.58f, 0.60f * big + 0.40f * small), ice = least + (1.0f - least) * sheet * (0.80f + 0.20f * small);
        shine += (ice - shine) * cloud_job.ice;
        dark *= 1.0f - cloud_job.ice;
        BYTE *d = cloud_job.out + (y * CLOUD_SIZE + x) * 4u;
        d[0] = d[1] = d[2] = (BYTE)(light_clamp(dark, 0, 1) * 255.0f + 0.5f);
        d[3] = (BYTE)(255.5f - light_clamp(shine, 0, 1) * 255.0f);
    }
}
static BOOL cloud_make(BYTE *out) {
    work_run(cloud_row, 0, CLOUD_SIZE, 8);
    double sum[2] = {0, 0};
    for (UINT i = 0; i < CLOUD_SIZE * CLOUD_SIZE; ++i) { sum[0] += out[i * 4u + 3u]; sum[1] += out[i * 4u]; }
    cloud_keeps = (float)(sum[0] / (255.0 * CLOUD_SIZE * CLOUD_SIZE)); cloud_darkens = (float)(sum[1] / (255.0 * CLOUD_SIZE * CLOUD_SIZE));
    ui_hd_release(&cloud_spare);
    cloud_spare = cloud_page;
    rt_zero(&cloud_page, sizeof(cloud_page));
    return ship_upload_as(out, CLOUD_SIZE, 7, &cloud_page, TRUE);
}
static void cloud_bake(const SceneTrackProfile *p) {
    static float made[3];
    void *device = *(void **)(game + 0xc8d10);
    if (cloud_page.handle && cloud_device == device && made[0] == p->rt_track_wet && made[1] == p->rt_track_ice && made[2] == p->rt_track_least) {
        cloud_handle = cloud_page.handle;
        return;
    }
    cloud_handle = 0;
    BYTE *out = (BYTE *)rt_valloc(CLOUD_SIZE * CLOUD_SIZE * 4u);
    if (!out) return;
    cloud_job.out = out; cloud_job.wet = p->rt_track_wet; cloud_job.ice = p->rt_track_ice; cloud_job.least = p->rt_track_least;
    cloud_spare_serial = ui_present_serial;
    if (cloud_make(out)) {
        cloud_handle = cloud_page.handle; cloud_device = device;
        made[0] = p->rt_track_wet; made[1] = p->rt_track_ice; made[2] = p->rt_track_least;
    }
    VirtualFree(out, 0, MEM_RELEASE);
}
/* --- Relief --- how high the road is at each texel of its tiles: what is drawn fine on them
 * (a joint, a crack, a plate's edge) is cut into them, and what they are made of has a grain. */
typedef struct TrackRelief { const BYTE *pixels; UINT width; float *tone, *soft, *by; BYTE *done; const BYTE *what; BOOL across; } TrackRelief;
static void track_relief_tone(UINT y, void *arg) {
    const TrackRelief *r = (const TrackRelief *)arg;
    for (UINT x = 0; x < TRACK_RELIEF; ++x) {
        /* Of its own picture, whatever size that is. */
        float fx = ((float)x + 0.5f) * (float)r->width / (float)TRACK_RELIEF - 0.5f, fy = ((float)y + 0.5f) * (float)r->width / (float)TRACK_RELIEF - 0.5f;
        int ix = fx > 0 ? (int)fx : 0, iy = fy > 0 ? (int)fy : 0, jx = ix + 1 < (int)r->width ? ix + 1 : ix, jy = iy + 1 < (int)r->width ? iy + 1 : iy;
        float ax = light_clamp(fx - (float)ix, 0, 1), ay = light_clamp(fy - (float)iy, 0, 1), sum = 0;
        const int at[4][2] = {{ix, iy}, {jx, iy}, {ix, jy}, {jx, jy}};
        const float w[4] = {(1 - ax) * (1 - ay), ax * (1 - ay), (1 - ax) * ay, ax * ay};
        for (UINT k = 0; k < 4; ++k) {
            const BYTE *c = r->pixels + ((UINT)at[k][1] * r->width + (UINT)at[k][0]) * 4u;
            sum += w[k] * (0.299f * (float)c[2] + 0.587f * (float)c[1] + 0.114f * (float)c[0]);
        }
        r->tone[y * TRACK_RELIEF + x] = sum * (1.0f / 255.0f);
    }
}
#define TRACK_RELIEF_SOFT 9 /* texels each way: what is broader is paint, and lies flat */
static void track_relief_soften(UINT y, void *arg) { /* within a tile: there are four to a page */
    const TrackRelief *r = (const TrackRelief *)arg;
    const float *in = r->across ? r->tone : r->by;
    float *out = r->across ? r->by : r->soft;
    const int half = (int)(TRACK_RELIEF / 2u);
    for (int x = 0; x < (int)TRACK_RELIEF; ++x) {
        float sum = 0, all = 0;
        for (int k = -TRACK_RELIEF_SOFT; k <= TRACK_RELIEF_SOFT; k += 1) {
            int sx = x + (r->across ? k : 0), sy = (int)y + (r->across ? 0 : k);
            if (sx < 0 || sy < 0 || sx >= (int)TRACK_RELIEF || sy >= (int)TRACK_RELIEF || sx / half != x / half || sy / half != (int)y / half) continue;
            float w = 1.0f - (float)(k * k) / (float)((TRACK_RELIEF_SOFT + 1) * (TRACK_RELIEF_SOFT + 1));
            sum += in[sy * (int)TRACK_RELIEF + sx] * w; all += w;
        }
        out[y * TRACK_RELIEF + (UINT)x] = sum / all;
    }
}
static void track_relief_write(UINT y, void *arg) {
    const TrackRelief *r = (const TrackRelief *)arg;
    for (UINT x = 0; x < TRACK_RELIEF; ++x) {
        UINT at = y * TRACK_RELIEF + x, w = r->what[(y * 256u / TRACK_RELIEF) * 256u + x * 256u / TRACK_RELIEF];
        float d = (r->tone[at] - r->soft[at]) / (r->soft[at] + 0.12f), drawn, grain;
        BOOL metal = w == 1 || w == 2 || w == 3 || w == MAT_RAIL, smooth = w == 9 || w == 4 || w == 20 || w == 21;
        /* Its picture's own detail, held between bounds; the grain of stones in tar, of plates, of wood. */
        drawn = d / (1.0f + 1.3f * rt_fabs(d));
        if (w == 10) grain = (ship_smooth_noise((int)x / 3 + 7, (int)y + 31, 2) - 0.5f) * 0.10f;
        else if (metal) grain = (ship_smooth_noise((int)x + 91, (int)y + 17, 9) - 0.5f) * 0.10f + (ship_smooth_noise((int)x + 19, (int)y + 601, 2) - 0.5f) * 0.08f + (ship_noise((int)x + 907, (int)y + 211) - 0.5f) * 0.07f; /* blasted, as the hulls */
        else grain = (ship_smooth_noise((int)x + 13, (int)y + 57, 3) - 0.5f) * 0.20f + (ship_smooth_noise((int)x + 13, (int)y + 57, 2) - 0.5f) * 0.10f + (ship_smooth_noise((int)x + 5, (int)y + 3, 11) - 0.5f) * 0.20f + (ship_noise((int)x, (int)y) - 0.5f) * 0.035f;
        if (w == MAT_RUST) { /* flakes of paint over pitted steel */
            float pits = ship_smooth_noise((int)x + 211, (int)y + 97, 4), fine = ship_smooth_noise((int)x + 3, (int)y + 409, 2) - 0.5f;
            grain = fine * 0.22f + (pits < 0.30f ? (pits - 0.30f) * 1.1f : 0);
            drawn *= 0.42f; /* (what is written on it is paint) */
            metal = TRUE;
        }
        float h = smooth ? 0.5f + 0.20f * drawn : 0.5f + (metal ? 0.70f : 0.50f) * drawn + grain;
        BYTE *o = r->done + at * 4u;
        o[0] = o[1] = o[2] = (BYTE)(light_clamp(h, 0.06f, 0.94f) * 255.0f + 0.5f);
        o[3] = 255;
    }
}
/* --- Road detail ---
 * Neon's grit (2026-12-04): a small picture of it, detail-asphalt.png (512 square, grey: 128 leaves a texel as it
 * is), laid over the road's own tiles as their page is put together, in place of altered copies of the tiles.
 * It is looked for in a preset's textures\ folder, then beside lighting.yaml. Asphalt takes as much as its track's
 * rt_track_detail says (0: none), kerb and paint Neon's 0.22 of 0.38, and strongly coloured paint less, so that
 * markings stay clean. One repeat to a road tile. Before the gloss and the relief are worked out from the page. */
#define TRACK_DETAIL 512u
static BYTE *track_detail;
static BOOL track_detail_tried;
static BOOL track_detail_find(WCHAR *path, const WCHAR *name) {
    path[0] = 0;
    if (ui_preset_directory[0] && hd_append(path, MAX_PATH, ui_preset_directory) && hd_append(path, MAX_PATH, name) && hd_exists(path)) return TRUE;
    UINT n = 0, cut = 0;
    for (; scene_yaml_path[n] && n + 1 < MAX_PATH; ++n) { path[n] = scene_yaml_path[n]; if (path[n] == (WCHAR)92 || path[n] == L'/') cut = n + 1; }
    if (!cut) { path[0] = 0; return FALSE; }
    path[cut] = 0;
    return hd_append(path, MAX_PATH, name) && hd_exists(path);
}
static const BYTE *track_detail_map(void) {
    if (track_detail_tried) return track_detail;
    track_detail_tried = TRUE;
    WCHAR path[MAX_PATH];
    UINT w = 0, h = 0;
    BYTE *px = track_detail_find(path, L"detail-asphalt.png") ? read_art_png(path, &w, &h) : 0;
    if (px && w == TRACK_DETAIL && h == TRACK_DETAIL && (track_detail = (BYTE *)rt_valloc(TRACK_DETAIL * TRACK_DETAIL)) != 0)
        for (UINT i = 0; i < TRACK_DETAIL * TRACK_DETAIL; ++i) track_detail[i] = px[i * 4u + 1u];
    if (px) VirtualFree(px, 0, MEM_RELEASE);
    wo_render_event("track_detail", track_detail ? 1u : 0u);
    return track_detail;
}
/* One texel (BGRA): its colour moved by the detail's, by s, less where it is a strong colour. */
static void track_detail_texel(BYTE *p, float s, BYTE detail) {
    UINT hi = p[0] > p[1] ? p[0] : p[1], lo = p[0] < p[1] ? p[0] : p[1];
    if (p[2] > hi) hi = p[2];
    if (p[2] < lo) lo = p[2];
    float sat = (float)(hi - lo) / (float)(hi ? hi : 1u);
    float atten = light_clamp(1.0f - (sat - 0.18f) / 0.25f, 0.35f, 1.0f);
    float mult = 1.0f + s * atten * ((float)detail - 128.0f) * (1.0f / 128.0f);
    for (UINT c = 0; c < 3; ++c) p[c] = (BYTE)light_clamp((float)p[c] * mult + 0.5f, 0, 255.0f);
}
/* Ice made asphalt (rt_track_asphalt, Neon's Sagarmatha B, 2026-12-04): a texel of turquoise ice becomes cold dark
 * slate, keeping a little of its own tone (the seam between the lanes stays, faintly); the cobalt chevrons, white and
 * grey (snow, the chevrons' border), and red (kerbs) stay as they are. Soft at the edges: no fringe of either. Matched
 * to Neon's own converted tiles within 4-6 of 255 on average. BGRA. */
static float track_soft(float a, float b, float x) { float t = light_clamp((x - a) / (b - a), 0, 1); return t * t * (3.0f - 2.0f * t); }
static void track_asphalt_texel(BYTE *p, float k) {
    static const float slate[3] = {63.0f, 55.0f, 50.0f};
    float b = p[0], g = p[1], r = p[2];
    if ((r - g < 28.0f && g - r < 28.0f && g - b < 28.0f && b - g < 28.0f) || r > b) return;
    float cyan = g - 0.60f * b < b - r - 18.0f ? g - 0.60f * b : b - r - 18.0f;
    float ice = k * track_soft(-8.0f, 8.0f, cyan) * (1.0f - track_soft(-8.0f, 8.0f, b - 1.45f * g - 10.0f));
    if (ice <= 0) return;
    float tone = 1.0f + 0.12f * light_clamp((0.3f * r + 0.59f * g + 0.11f * b - 65.0f) / 65.0f, -1.0f, 1.0f);
    for (UINT c = 0; c < 3; ++c) p[c] = (BYTE)light_clamp((float)p[c] + (slate[c] * tone - (float)p[c]) * ice + 0.5f, 0, 255.0f);
}
typedef struct TrackDetail { BYTE *pixels; UINT width, scale; const float *strength, *asphalt; const BYTE *map; } TrackDetail;
static void track_detail_row(UINT y, void *arg) {
    const TrackDetail *d = (const TrackDetail *)arg;
    const float *s = d->strength + (y / d->scale) * 256u, *a = d->asphalt + (y / d->scale) * 256u;
    const BYTE *m = d->map ? d->map + ((y * 4u / d->scale) & (TRACK_DETAIL - 1u)) * TRACK_DETAIL : 0; /* (a tile is 128 of the sheet's texels) */
    BYTE *p = d->pixels + y * d->width * 4u;
    for (UINT x = 0; x < d->width; ++x, p += 4) {
        float ice = a[x / d->scale], k = s[x / d->scale];
        if (ice > 0) track_asphalt_texel(p, ice); /* (first: the grit is the asphalt's) */
        if (k > 0 && m) track_detail_texel(p, k, m[(x * 4u / d->scale) & (TRACK_DETAIL - 1u)]);
    }
}
static void track_detail_page(const char *name, UINT page, BYTE *pixels, UINT width) {
    UINT sheet = mat_sheet_of(name);
    if (!sheet || sheet >= SCENE_TRACK_SLOTS || !pixels || width < 256u || width % 256u || page > 3 || !scene_yaml_loaded) return;
    float strength = scene_profiles[sheet].rt_track_detail, ice = scene_profiles[sheet].rt_track_asphalt;
    if (strength <= 0 && ice <= 0) return;
    mat_load();
    const UINT asphalt = mat_named("asphalt", 7), kerb = mat_named("kerb", 4), paint = mat_named("paint", 5);
    static float each[256 * 256], made[256 * 256];
    BOOL grit = FALSE, any = FALSE;
    for (UINT i = 0; i < 256u * 256u; ++i) each[i] = made[i] = 0;
    for (UINT i = 0; i < mat_rects; ++i) {
        const MatRect *r = mat_rect + i;
        if (r->sheet != sheet || r->page != page || r->kind != 'R' || (r->what != asphalt && r->what != kerb && r->what != paint)) continue;
        float k = r->what == asphalt ? strength : strength * (0.22f / 0.38f), m = r->what != paint ? ice : 0; /* (a kerb's ice beside it too) */
        for (UINT y = r->y; y < (UINT)r->y + r->h && y < 256; ++y) for (UINT x = r->x; x < (UINT)r->x + r->w && x < 256; ++x) { each[y * 256u + x] = k; made[y * 256u + x] = m; }
        grit |= k > 0; any |= k > 0 || m > 0;
    }
    if (!any) return;
    TrackDetail d = {pixels, width, width / 256u, each, made, grit ? track_detail_map() : 0};
    work_run(track_detail_row, &d, width, 16);
}
static void track_relief_build(UINT slot, const char *name, UINT page, const BYTE *pixels, UINT width) {
    UINT sheet = mat_sheet_of(name), n = TRACK_RELIEF * TRACK_RELIEF;
    if (slot >= SHIP_SLOTS || !sheet || !pixels || width < 256 || !scene_yaml_loaded) return;
    mat_load();
    BOOL rust = FALSE; /* (and a plate of the scenery's) */
    for (UINT i = 0; i < mat_rects && !rust; ++i) rust = mat_rect[i].sheet == sheet && mat_rect[i].page == page && mat_rect[i].what == MAT_RUST && scene_profiles[sheet].rt_board_gloss > 0;
    if (!mat_rects || (!rust && (page > 3 || scene_profiles[sheet].rt_track_relief <= 0))) return;
    ship_tables();
    float *work = (float *)rt_valloc(n * 3u * sizeof(float));
    BYTE *done = (BYTE *)rt_valloc(n * 4u);
    static BYTE what[256 * 256];
    for (UINT i = 0; i < sizeof(what); ++i) what[i] = 5;
    for (UINT i = 0; i < mat_rects; ++i) {
        const MatRect *r = mat_rect + i;
        if (r->sheet != sheet || r->page != page) continue;
        for (UINT y = r->y; y < (UINT)r->y + r->h && y < 256; ++y) for (UINT x = r->x; x < (UINT)r->x + r->w && x < 256; ++x) what[y * 256 + x] = r->what;
    }
    if (work && done) {
        TrackRelief r = {pixels, width, work, work + n, work + n * 2u, done, what, TRUE};
        work_run(track_relief_tone, &r, TRACK_RELIEF, 16);
        work_run(track_relief_soften, &r, TRACK_RELIEF, 16);
        r.across = FALSE;
        work_run(track_relief_soften, &r, TRACK_RELIEF, 16);
        work_run(track_relief_write, &r, TRACK_RELIEF, 16);
        ui_hd_release(ship_relief_pages + slot);
        if (!ship_upload(done, TRACK_RELIEF, 6, ship_relief_pages + slot)) wo_render_event("track_relief_error", slot);
    }
    if (work) VirtualFree(work, 0, MEM_RELEASE);
    if (done) VirtualFree(done, 0, MEM_RELEASE);
}
