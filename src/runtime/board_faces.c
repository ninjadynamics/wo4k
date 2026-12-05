/* The boards, each drawn from a texture of its own made as a level loads (Bruno, 2026-12-05: "bake new
 * billboard RAM textures at load time with the correct fill/stretch/tiling and just use those for the
 * billboards"). The installer (core/wo_billboards.c) lays a board out as its picture and its bars, and
 * lists it in BOARDS.TXT beside the track's archive: its layout, and each corner of its faces with its
 * place on the board. Here each listed board's texture is made from the page its picture is on: the
 * picture where the layout puts it, as large as the page has it, tiled or stretched as chosen; and where
 * the bars are, the picture's own edge carried on (bar_fill_make: the background along the edge, found
 * coarse to fine so that letters touching it are left out, blurred the more the farther out, with the
 * edge's own grain). The textures go on pages of their own, and every face of the board, picture and
 * bars alike, is drawn from them when the queue is filled (queue_jobs.c), each corner at its place on
 * the board: one picture, with nothing between its parts.
 *
 * The scenery is left as it is: the bake and all else read it as installed. They are found before the
 * level is lit (the bake moves a bar's texture coordinate). A board that is not as listed, or whose
 * picture changes (turning.c), is drawn as installed; so are all of them with WO4K_BOARD_TEXTURES=0. */
#define BOARD_MAX 192u           /* listed boards, a level */
#define BOARD_CORNERS 12288u     /* listed corners, a level */
#define BOARD_LISTS 384u         /* an object's triangles of one page, boards among them */
#define BOARD_TRIANGLES 49152u
#define BOARD_POINTS 65536u
#define BOARD_HASH 1024u
#define BOARD_PAGES 4u           /* pages of theirs */
#define BOARD_PAGE 2048u         /* pixels across one */
#define BOARD_TALLEST 1024u      /* pixels down a board's texture, at most */
#define BOARD_LEVELS 6u           /* (to a 32nd: past that a margin is less than a pixel, and the next board would show at its edges) */
#define BOARD_MARGIN 16u         /* pixels round each, of its own edge: the filtering and the smaller copies read past it */
#define BOARD_SET 26u            /* in place of a page's number in the queue: BOARD_SET + its page (below QUEUE_TURNING) */
#define BOARD_NEAR (1.5f / 4096.0f) /* a corner as listed: within one and a half of the model's units (4096 to the scenery's one) */
#define BAR_BAND 6.0f            /* texels of the picture, in from its edge, a fill is made from */
#define BAR_LEVELS 8u
enum { BAR_RIGHT, BAR_LEFT, BAR_BELOW, BAR_ABOVE };
enum { BOARD_FIT, BOARD_STRETCH, BOARD_TILE };
typedef struct BoardCorner { float x, y, z, bx, by; int u, v; } BoardCorner; /* as listed: its place in the model, on the board, the texel it shows */
/* A listed board: its layout and its corners (board_corner[first..]); found, its object, page and list, and
 * where the file's texels are on the page (the game lays a picture a hair larger than its texels); made, where its texture is (on board_page[page], at x, y
 * inside its margin, w by h pixels). `same`: a board before it with the same texture, and one. */
typedef struct Board {
    UINT object, mode, first, corners, set, list, page, x, y, w, h, same, seen, votes; /* seen, votes: of board_find (WO4K_BOARD_DUMP) */
    float aspect, stretch, scale, au, su, av, sv; /* a texel of the file's at (au + su u, av + sv v) on the page */
    int tiles, sx, sy, sw, sh;
    BOOL found, made;
} Board;
/* An object's triangles of one page with boards among them: the others first (`outside`), then those of
 * each page of theirs (`inside`); and where on those pages each point of the object is (board_uv[uv..]). */
typedef struct BoardList { const ShadowList *lists; const LitVertex *verts; UINT set, of, all, outside, inside[BOARD_PAGES], uv, count; } BoardList;
static Board board[BOARD_MAX];
static BoardCorner board_corner[BOARD_CORNERS];
static BoardList board_list[BOARD_LISTS];
static WORD board_triangle[BOARD_TRIANGLES][4];
static BYTE board_tri_page[BOARD_TRIANGLES]; /* a triangle's page of theirs, and one; 0: none */
static float board_uv[BOARD_POINTS][2];
static UINT board_count, board_corners, board_lists, board_triangles, board_points;
static WORD board_hash[BOARD_HASH];          /* list + 1, by its lists' address */
static UiHdPage board_page[BOARD_PAGES];
static UINT board_pages;
static const void *board_of, *board_device;  /* the scenery they are of (its first object), the device their pages are of */
static BOOL board_known, board_live, board_off, board_asked;
static const float bar_radii[BAR_LEVELS] = {0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f};

/* --- The fill --- */
static float bar_random(UINT x, UINT y, UINT seed) {
    UINT h = x * 0x9E3779B1u + y * 0x85EBCA77u + seed * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return (float)(h & 0xffffffu) * (1.0f / 16777216.0f);
}
static int bar_mirror(int i, int n) {
    if (n <= 1) return 0;
    int p = 2 * n - 2;
    if (i < 0) i = -i;
    i %= p;
    return i >= n ? p - i : i;
}
/* Rows of three, smoothed by a Gaussian (to four sigmas, mirrored at the ends); `step` floats apart. */
static void bar_smooth(float *v, UINT n, UINT step, float sigma, float *tmp) {
    static float w[4097];
    int r = (int)(4.0f * sigma + 0.5f);
    r = r < 1 ? 1 : r > 2048 ? 2048 : r;
    float sum = 0;
    for (int k = -r; k <= r; ++k) { w[k + r] = lb_exp(-0.5f * (float)(k * k) / (sigma * sigma)); sum += w[k + r]; }
    for (int k = 0; k <= 2 * r; ++k) w[k] /= sum;
    for (UINT y = 0; y < n; ++y) {
        float a[3] = {0, 0, 0};
        for (int k = -r; k <= r; ++k) { const float *s = v + (size_t)bar_mirror((int)y + k, (int)n) * step; a[0] += s[0] * w[k + r]; a[1] += s[1] * w[k + r]; a[2] += s[2] * w[k + r]; }
        tmp[y * 3] = a[0]; tmp[y * 3 + 1] = a[1]; tmp[y * 3 + 2] = a[2];
    }
    for (UINT y = 0; y < n; ++y) { float *d = v + (size_t)y * step; d[0] = tmp[y * 3]; d[1] = tmp[y * 3 + 1]; d[2] = tmp[y * 3 + 2]; }
}
/* The background at a row, seen with a window of `r` texels (between the levels made). */
static void bar_level_at(const float *lv, UINT h, UINT y, float r, float *out) {
    r = light_clamp(r, bar_radii[0], bar_radii[BAR_LEVELS - 1]);
    UINT i = 0;
    while (i + 2 < BAR_LEVELS && bar_radii[i + 1] < r) ++i;
    float f = (r - bar_radii[i]) / (bar_radii[i + 1] - bar_radii[i]);
    const float *a = lv + ((size_t)i * h + y) * 3, *b = lv + ((size_t)(i + 1) * h + y) * 3;
    for (UINT c = 0; c < 3; ++c) out[c] = a[c] * (1.0f - f) + b[c] * f;
}
static float bar_most(const float *a, const float *b) {
    float m = rt_fabs(a[0] - b[0]), g = rt_fabs(a[1] - b[1]), r = rt_fabs(a[2] - b[2]);
    m = g > m ? g : m;
    return r > m ? r : m;
}
/* The pixels along a picture's edge, of a page `width` square (k = width / 256 to a texel). */
static UINT bar_fill_rows(UINT width, float x0, float y0, float x1, float y1, UINT side) {
    const float k = (float)width / 256.0f;
    int a = side < BAR_BELOW ? (int)(y0 * k + 0.5f) : (int)(x0 * k + 0.5f), b = side < BAR_BELOW ? (int)(y1 * k + 0.5f) : (int)(x1 * k + 0.5f);
    return b > a ? (UINT)(b - a) : 0;
}
/* The fill beside one edge of a picture on a page (BGRA): rows along the edge (bar_fill_rows), `out`
 * columns out from it, column 0 next to the picture, into `fill` (BGRA). The place is in texels. */
static BOOL bar_fill_make(const BYTE *page, UINT width, float x0, float y0, float x1, float y1, UINT side, UINT out, BYTE *fill, UINT seed) {
    const float k = (float)width / 256.0f;
    const int X0 = (int)(x0 * k + 0.5f), Y0 = (int)(y0 * k + 0.5f), X1 = (int)(x1 * k + 0.5f), Y1 = (int)(y1 * k + 0.5f);
    const UINT h = bar_fill_rows(width, x0, y0, x1, y1, side), deep = (UINT)(side < BAR_BELOW ? X1 - X0 : Y1 - Y0);
    UINT B = (UINT)(BAR_BAND * k + 0.5f);
    B = B > deep ? deep : B;
    if (X1 <= X0 || Y1 <= Y0 || h < 4 || B < 2 || !out || out > 4096 || h > 4096) return FALSE;
    const UINT longest = h > out ? h : out;
    size_t floats = (size_t)h * B * 3 + (size_t)BAR_LEVELS * h * 3 + (size_t)h * 3 * 5 + (size_t)h * 2 + (size_t)h * out * 6 + (size_t)longest * 6;
    float *band = (float *)rt_valloc((UINT)(floats * sizeof(float)));
    if (!band) return FALSE;
    float *lv = band + (size_t)h * B * 3, *coarse = lv + (size_t)BAR_LEVELS * h * 3, *sums = coarse + (size_t)h * 3, *bg0 = sums + (size_t)h * 3;
    float *agree = bg0 + (size_t)h * 3, *counts = agree + h, *trend = counts + h, *base = trend + (size_t)h * 3, *grain = base + (size_t)h * out * 3, *tmp = grain + (size_t)h * out * 3;
    /* The band: row y along the edge, column j in from it (0: the edge itself). See-through is black. */
    for (UINT y = 0; y < h; ++y) for (UINT j = 0; j < B; ++j) {
        int px = side == BAR_RIGHT ? X1 - 1 - (int)j : side == BAR_LEFT ? X0 + (int)j : X0 + (int)y;
        int py = side == BAR_BELOW ? Y1 - 1 - (int)j : side == BAR_ABOVE ? Y0 + (int)j : Y0 + (int)y;
        px = px < 0 ? 0 : px >= (int)width ? (int)width - 1 : px;
        py = py < 0 ? 0 : py >= (int)width ? (int)width - 1 : py;
        const BYTE *s = page + ((size_t)py * width + (size_t)px) * 4;
        float a = (float)s[3] / 255.0f, *d = band + ((size_t)y * B + j) * 3;
        d[0] = s[0] * a; d[1] = s[1] * a; d[2] = s[2] * a;
    }
    /* The background down the edge. First its trend: a straight line through it, from the whole edge's
     * median on, each time through the texels near the line before (so that a gradient is no outlier,
     * and a letter is). Then window by window, the finest last, what is off that line: the mean of only
     * the band's texels near the answer of the window above. (Off the line, the ends mirror fairly.) */
    const float tau = 0.2f * 255.0f;
    {
        static UINT hist[3][256];
        for (UINT c = 0; c < 3; ++c) for (UINT i = 0; i < 256; ++i) hist[c][i] = 0;
        for (UINT i = 0; i < h * B; ++i) for (UINT c = 0; c < 3; ++c) ++hist[c][(int)light_clamp(band[i * 3 + c] + 0.5f, 0, 255)];
        float median[3];
        for (UINT c = 0; c < 3; ++c) { UINT half = (h * B + 1) / 2, run = 0, v = 0; while (v < 255 && run + hist[c][v] < half) run += hist[c][v++]; median[c] = (float)v; }
        for (UINT y = 0; y < h; ++y) for (UINT c = 0; c < 3; ++c) trend[y * 3 + c] = median[c];
        for (UINT pass = 0; pass < 4; ++pass) {
            double n = 0, sy = 0, syy = 0, sv[3] = {0, 0, 0}, syv[3] = {0, 0, 0};
            for (UINT y = 0; y < h; ++y) for (UINT j = 0; j < B; ++j) {
                const float *p = band + ((size_t)y * B + j) * 3;
                if (bar_most(p, trend + y * 3) >= tau) continue;
                n += 1; sy += y; syy += (double)y * y;
                for (UINT c = 0; c < 3; ++c) { sv[c] += p[c]; syv[c] += (double)y * p[c]; }
            }
            if (n < 0.25 * (double)(h * B)) break;
            double my = sy / n, spread = syy / n - my * my;
            for (UINT c = 0; c < 3; ++c) {
                double mean = sv[c] / n, slope = spread > 1e-6 ? (syv[c] / n - my * mean) / spread : 0;
                for (UINT y = 0; y < h; ++y) trend[y * 3 + c] = (float)(mean + slope * ((double)y - my));
            }
        }
        for (UINT i = 0; i < h * 3; ++i) coarse[i] = 0;
    }
    for (int i = (int)BAR_LEVELS - 1; i >= 0; --i) {
        const int R = (int)(bar_radii[i] * k + 0.5f);
        float *lvl = lv + (size_t)i * h * 3;
        for (UINT y = 0; y < h; ++y) {
            float s[3] = {0, 0, 0}, n = 0, at[3];
            for (UINT c = 0; c < 3; ++c) at[c] = trend[y * 3 + c] + coarse[y * 3 + c];
            for (UINT j = 0; j < B; ++j) {
                const float *p = band + ((size_t)y * B + j) * 3;
                if (bar_most(p, at) < tau) { for (UINT c = 0; c < 3; ++c) s[c] += p[c] - trend[y * 3 + c]; n += 1; }
            }
            sums[y * 3] = s[0]; sums[y * 3 + 1] = s[1]; sums[y * 3 + 2] = s[2]; counts[y] = n;
        }
        for (UINT y = 0; y < h; ++y) {
            float s[3] = {0, 0, 0}, n = 0;
            for (int o = -R; o <= R; ++o) { int r = bar_mirror((int)y + o, (int)h); s[0] += sums[r * 3]; s[1] += sums[r * 3 + 1]; s[2] += sums[r * 3 + 2]; n += counts[r]; }
            BOOL enough = n / (float)(2 * R + 1) > 0.25f * (float)B; /* (a quarter of the band's texels: the background) */
            for (UINT c = 0; c < 3; ++c) lvl[y * 3 + c] = enough ? s[c] / n : coarse[y * 3 + c];
        }
        bar_smooth(lvl, h, 3, (float)R / 2.0f > 0.5f ? (float)R / 2.0f : 0.5f, tmp);
        copy((BYTE *)coarse, (const BYTE *)lvl, h * 12u);
        for (UINT y = 0; y < h * 3; ++y) lvl[y] += trend[y];
    }
    /* Next to the picture its edge runs on, where it is the background itself: a letter cut by the
     * edge stays cut, as with plain bars. */
    const float rmin = 3.0f, grow = 1.0f;
    for (UINT y = 0; y < h; ++y) {
        bar_level_at(lv, h, y, rmin, bg0 + y * 3);
        agree[y] = light_clamp(1.0f - bar_most(band + (size_t)y * B * 3, bg0 + y * 3) / (0.12f * 255.0f), 0, 1);
    }
    const float *small = lv + 2u * h * 3;
    const UINT p = k >= 1.5f ? (UINT)(k + 0.5f) : 1u; /* a texel */
    const float span = (float)B - (float)p > 1.0f ? (float)B - (float)p : 1.0f;
    for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < out; ++x) {
        float d = ((float)x + 0.5f) / k, bg[3];
        bar_level_at(lv, h, y, rmin + grow * d, bg);
        float nearby = lb_exp(-d / 0.8f) * agree[y];
        const float *e = band + (size_t)y * B * 3;
        float *o = base + ((size_t)y * out + x) * 3, *g = grain + ((size_t)y * out + x) * 3;
        for (UINT c = 0; c < 3; ++c) { o[c] = e[c] * nearby + bg[c] * (1.0f - nearby); g[c] = 0; }
        /* The grain: a texel of the band near its row (the farther out, the farther off), picked at
         * random, less its own background; one that is part of something else is passed over. */
        UINT cx = x / p, cy = y / p, ox = x - cx * p, oy = y - cy * p;
        for (UINT t = 0; t < 6; ++t) {
            float rx = bar_random(cx, cy, seed + 13u * t), ry = bar_random(cx, cy, seed + 13u * t + 5u) - 0.5f;
            BOOL flip = bar_random(cx, cy, seed + 13u * t + 9u) < 0.5f;
            int sx = (int)(rx * span) + (int)(flip ? p - 1u - ox : ox);
            sx = sx < 0 ? 0 : sx >= (int)B ? (int)B - 1 : sx;
            int sy = (int)light_clamp((float)(cy * p + oy) + ry * 2.0f * (1.0f + 0.8f * d) * k, 0, (float)(h - 1));
            const float *s = band + ((size_t)sy * B + (size_t)sx) * 3, *m = small + (size_t)sy * 3;
            if (bar_most(s, m) < 0.08f * 255.0f) { for (UINT c = 0; c < 3; ++c) g[c] = s[c] - m[c]; break; }
        }
    }
    /* The grain as the game filters a texel: softened, both ways. */
    for (UINT y = 0; y < h; ++y) bar_smooth(grain + (size_t)y * out * 3, out, 3, 0.3f * k, tmp);
    for (UINT x = 0; x < out; ++x) bar_smooth(grain + (size_t)x * 3, h, out * 3u, 0.3f * k, tmp);
    for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < out; ++x) {
        float d = ((float)x + 0.5f) / k, nearby = lb_exp(-d / 0.8f) * agree[y];
        const float *o = base + ((size_t)y * out + x) * 3, *g = grain + ((size_t)y * out + x) * 3;
        BYTE *f = fill + ((size_t)y * out + x) * 4;
        for (UINT c = 0; c < 3; ++c) f[c] = (BYTE)light_clamp(o[c] + g[c] * (1.0f - nearby) + 0.5f, 0, 255);
        f[3] = 255;
    }
    VirtualFree(band, 0, MEM_RELEASE);
    return TRUE;
}

/* --- The list --- */
static const char *const board_tracks[9] = {0, "TRACK01", "TRACK08", "TRACK13", "TRACK20", "TRACK02", "TRACK17", "TRACK06", "TRACK07"}; /* (scene_lighting.c's numbers) */
static float board_number(const char **at, const char *end, BOOL *ok) {
    const char *s = *at;
    while (s < end && (*s == ' ' || *s == '\t')) ++s;
    BOOL minus = s < end && *s == '-';
    if (minus) ++s;
    if (s >= end || *s < '0' || *s > '9') { *ok = FALSE; *at = s; return 0; }
    double v = 0, f = 0.1;
    while (s < end && *s >= '0' && *s <= '9') v = v * 10.0 + (double)(*s++ - '0');
    if (s < end && *s == '.') for (++s; s < end && *s >= '0' && *s <= '9'; f *= 0.1) v += (double)(*s++ - '0') * f;
    *at = s;
    return (float)(minus ? -v : v);
}
static const char *board_line_end(const char *s, const char *end) { while (s < end && *s != '\n') ++s; return s < end ? s + 1 : s; }
/* BOARDS.TXT (core/wo_billboards.h): "board" lines, each followed by its corners. */
static void board_parse(const char *text, UINT length) {
    const char *p = text, *end = text + length;
    board_count = board_corners = 0;
    while (p < end) {
        if (end - p < 6 || p[0] != 'b' || p[1] != 'o' || p[2] != 'a' || p[3] != 'r' || p[4] != 'd' || p[5] != ' ') { p = board_line_end(p, end); continue; }
        p += 6;
        BOOL ok = TRUE;
        Board b;
        rt_zero(&b, sizeof(b));
        b.object = (UINT)board_number(&p, end, &ok);
        b.aspect = board_number(&p, end, &ok);
        while (p < end && *p == ' ') ++p;
        const char *word = p;
        while (p < end && *p > ' ') ++p;
        b.mode = p - word == 4 && word[0] == 't' ? BOARD_TILE : p - word == 7 && word[0] == 's' ? BOARD_STRETCH : BOARD_FIT;
        b.stretch = board_number(&p, end, &ok) / 100.0f;
        b.scale = board_number(&p, end, &ok) / 100.0f;
        b.tiles = (int)board_number(&p, end, &ok);
        b.sx = (int)board_number(&p, end, &ok); b.sy = (int)board_number(&p, end, &ok);
        b.sw = (int)board_number(&p, end, &ok); b.sh = (int)board_number(&p, end, &ok);
        UINT n = (UINT)board_number(&p, end, &ok);
        p = board_line_end(p, end);
        if (!ok || !n || n > 4096u || board_corners + n > BOARD_CORNERS || board_count >= BOARD_MAX) return; /* (the rest is not read: as installed) */
        for (UINT k = 0; k < n && ok; ++k) {
            BoardCorner *c = board_corner + board_corners + k;
            c->x = board_number(&p, end, &ok) * (1.0f / 4096.0f); c->y = board_number(&p, end, &ok) * (1.0f / 4096.0f); c->z = board_number(&p, end, &ok) * (1.0f / 4096.0f);
            c->bx = board_number(&p, end, &ok); c->by = board_number(&p, end, &ok);
            c->u = (int)board_number(&p, end, &ok); c->v = (int)board_number(&p, end, &ok);
            p = board_line_end(p, end);
        }
        if (!ok) return;
        if (b.aspect < 0.05f || b.sw <= 0 || b.sh <= 0 || b.scale < 0.05f || b.stretch < 0.05f) continue;
        b.first = board_corners; b.corners = n;
        board_corners += n;
        board[board_count++] = b;
    }
}
static BOOL board_read(UINT track) {
    WCHAR path[MAX_PATH + 32];
    UINT n = track >= 1 && track <= 8 ? GetModuleFileNameW(0, path, MAX_PATH) : 0, cut = 0;
    board_count = board_corners = 0;
    if (!n || n >= MAX_PATH) return FALSE;
    for (UINT i = 0; i < n; ++i) if (path[i] == L'\\' || path[i] == L'/') cut = i + 1;
    n = cut;
    for (const char *d = board_tracks[track]; *d; ++d) path[n++] = (WCHAR)*d;
    for (const WCHAR *name = L"\\BOARDS.TXT"; *name; ++name) path[n++] = *name;
    path[n] = 0;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    LARGE_INTEGER size;
    char *text = 0;
    DWORD read = 0;
    BOOL ok = GetFileSizeEx(f, &size) && !size.HighPart && size.LowPart && size.LowPart < (8u << 20) &&
              (text = (char *)rt_valloc(size.LowPart + 1u)) != 0 && ReadFile(f, text, size.LowPart, &read, 0) && read == size.LowPart;
    CloseHandle(f);
    if (ok) board_parse(text, read);
    if (text) VirtualFree(text, 0, MEM_RELEASE);
    return board_count != 0;
}

/* --- Where they are --- */
/* The listed corner of `b` at this point: its place, and (uv: the texel it shows, as the file has it moved
 * as the page has it) its texel. -1: none. */
static int board_corner_at(const Board *b, const LitVertex *v, BOOL uv) {
    for (UINT k = 0; k < b->corners; ++k) {
        const BoardCorner *c = board_corner + b->first + k;
        if (rt_fabs(v->x - c->x) >= BOARD_NEAR || rt_fabs(v->y - c->y) >= BOARD_NEAR || rt_fabs(v->z - c->z) >= BOARD_NEAR) continue;
        if (uv && (rt_fabs(v->u * 256.0f - (b->au + b->su * (float)c->u)) > 0.3f || rt_fabs(v->v * 256.0f - (b->av + b->sv * (float)c->v)) > 0.3f)) continue;
        return (int)k;
    }
    return -1;
}
static BOOL board_triangle_is(const Board *b, const LitVertex *verts, UINT count, const ShadowTriangle *q, BOOL uv) {
    return q->a < count && q->b < count && q->c < count && board_corner_at(b, verts + q->a, uv) >= 0 && board_corner_at(b, verts + q->b, uv) >= 0 && board_corner_at(b, verts + q->c, uv) >= 0;
}
/* Its page, and where the file's texels are on it: of the corners at its own corners' places (of triangles all
 * of whose corners are), those most of which agree within a texel how far the page has them from the file's
 * (other faces' corners and its own other pieces' share places: those are farther off), and what straight line
 * through them they lie on. */
#define BOARD_PAIRS 768u
static void board_line(const float *from, const float *to, UINT n, float *at, float *by) { /* to = at + by * from */
    double sf = 0, st = 0, sff = 0, sft = 0;
    for (UINT i = 0; i < n; ++i) { sf += from[i]; st += to[i]; sff += (double)from[i] * from[i]; sft += (double)from[i] * to[i]; }
    const double mf = sf / n, mt = st / n, spread = sff / n - mf * mf;
    *by = spread > 16.0 ? (float)((sft / n - mf * mt) / spread) : 1.0f; /* (over less than a few texels, as they are) */
    if (*by < 0.95f || *by > 1.05f) *by = 1.0f;
    *at = (float)(mt - *by * mf);
}
static BOOL board_find(Board *b, const BYTE *obj, UINT sets) {
    const ShadowList *lists = *(const ShadowList *const *)(obj + 0x1c);
    const LitVertex *verts = *(const LitVertex *const *)(obj + 0x2c);
    int count = *(const SHORT *)(obj + 0x10);
    WORD magic = *(const WORD *)(obj + 0x18);
    if ((magic != 0x3039 && magic != 0xcfc7) || !lists || !verts || count <= 0) return FALSE;
    static struct { BYTE set; float u, v, pu, pv; } pair[BOARD_PAIRS];
    static float from[BOARD_PAIRS], to[BOARD_PAIRS];
    UINT pairs = 0;
    for (UINT s = 0; s + 1u < sets && s < SHIP_SLOTS; ++s) {
        if (!ship_page_source[s].known || !track_page_slot(ship_page_source[s].name) || !lists[s].triangles || lists[s].count > 4096u) continue;
        for (UINT t = 0; t < lists[s].count; ++t) {
            const ShadowTriangle *q = lists[s].triangles + t;
            if (!board_triangle_is(b, verts, (UINT)count, q, FALSE)) continue;
            ++b->seen;
            const WORD id[3] = {q->a, q->b, q->c};
            for (UINT j = 0; j < 3; ++j) for (UINT k = 0; k < b->corners && pairs < BOARD_PAIRS; ++k) {
                const BoardCorner *c = board_corner + b->first + k;
                const LitVertex *v = verts + id[j];
                if (rt_fabs(v->x - c->x) >= BOARD_NEAR || rt_fabs(v->y - c->y) >= BOARD_NEAR || rt_fabs(v->z - c->z) >= BOARD_NEAR) continue;
                pair[pairs].set = (BYTE)s; pair[pairs].u = (float)c->u; pair[pairs].v = (float)c->v; pair[pairs].pu = v->u * 256.0f; pair[pairs].pv = v->v * 256.0f;
                ++pairs;
            }
        }
    }
    UINT best = 0, most = 0;
    for (UINT i = 0; i < pairs; ++i) {
        UINT n = 0;
        for (UINT j = 0; j < pairs; ++j)
            n += pair[j].set == pair[i].set && rt_fabs((pair[j].pu - pair[j].u) - (pair[i].pu - pair[i].u)) < 0.75f && rt_fabs((pair[j].pv - pair[j].v) - (pair[i].pv - pair[i].v)) < 0.75f;
        if (n > most) { most = n; best = i; }
    }
    b->votes = most;
    if (most < 6u) return FALSE;
    UINT n = 0;
    for (UINT j = 0; j < pairs; ++j) if (pair[j].set == pair[best].set && rt_fabs((pair[j].pu - pair[j].u) - (pair[best].pu - pair[best].u)) < 0.75f && rt_fabs((pair[j].pv - pair[j].v) - (pair[best].pv - pair[best].v)) < 0.75f) { from[n] = pair[j].u; to[n++] = pair[j].pu; }
    board_line(from, to, n, &b->au, &b->su);
    n = 0;
    for (UINT j = 0; j < pairs; ++j) if (pair[j].set == pair[best].set && rt_fabs((pair[j].pu - pair[j].u) - (pair[best].pu - pair[best].u)) < 0.75f && rt_fabs((pair[j].pv - pair[j].v) - (pair[best].pv - pair[best].v)) < 0.75f) { from[n] = pair[j].v; to[n++] = pair[j].pv; }
    board_line(from, to, n, &b->av, &b->sv);
    b->set = pair[best].set;
    return TRUE;
}

/* --- Their textures --- */
/* Where its picture is on its page (texels): as the installer shows it, its last column and row the
 * next picture's (the PlayStation's texture coordinates end where the last texel begins). */
static void board_picture(const Board *b, float *x0, float *y0, float *x1, float *y1) {
    *x0 = b->au + b->su * (float)b->sx; *y0 = b->av + b->sv * (float)b->sy;
    *x1 = b->au + b->su * (float)(b->sx + (b->sw > 1 ? b->sw - 1 : 1)); *y1 = b->av + b->sv * (float)(b->sy + (b->sh > 1 ? b->sh - 1 : 1));
}
/* The layout (as the installer's lay_out): in the board's units, the board `aspect` across and one down,
 * the picture `wide` by `high` from (x0, y0), `tiles` copies side by side (0: as many as there is room for). */
typedef struct BoardLayout { float x0, y0, wide, high; int tiles; } BoardLayout;
static BoardLayout board_layout(const Board *b) {
    BoardLayout l;
    l.high = b->scale; l.y0 = (1.0f - l.high) * 0.5f;
    l.wide = l.high * (float)b->sw / (float)b->sh * b->stretch;
    l.tiles = b->mode == BOARD_TILE ? b->tiles : 1;
    l.x0 = (b->aspect - (l.tiles > 0 ? (float)l.tiles : 1.0f) * l.wide) * 0.5f;
    return l;
}
/* Its texture's size: as many pixels down as the page has for its picture, at most BOARD_TALLEST, and as
 * many across as the board is wide. */
static void board_size(Board *b, UINT width) {
    const float k = (float)width / 256.0f, down = (float)b->sh * k / b->scale, across = down * b->aspect;
    float f = 1.0f;
    if (across > (float)(BOARD_PAGE - 2u * BOARD_MARGIN)) f = (float)(BOARD_PAGE - 2u * BOARD_MARGIN) / across;
    if (down * f > (float)BOARD_TALLEST) f = (float)BOARD_TALLEST / down;
    b->w = (UINT)(across * f + 0.5f); b->h = (UINT)(down * f + 0.5f);
    b->w = b->w < 8u ? 8u : b->w; b->h = b->h < 8u ? 8u : b->h;
}
static void board_sample(const BYTE *page, UINT width, float x, float y, float lo_x, float lo_y, float hi_x, float hi_y, float *out) {
    x = light_clamp(x, lo_x, hi_x); y = light_clamp(y, lo_y, hi_y);
    int ix = (int)x, iy = (int)y;
    float fx = x - (float)ix, fy = y - (float)iy;
    int jx = ix + 1 < (int)width && (float)(ix + 1) <= hi_x ? ix + 1 : ix, jy = iy + 1 < (int)width && (float)(iy + 1) <= hi_y ? iy + 1 : iy;
    const BYTE *a = page + ((size_t)iy * width + ix) * 4, *b = page + ((size_t)iy * width + jx) * 4, *c = page + ((size_t)jy * width + ix) * 4, *d = page + ((size_t)jy * width + jx) * 4;
    for (UINT q = 0; q < 4; ++q) out[q] = (a[q] * (1 - fx) + b[q] * fx) * (1 - fy) + (c[q] * (1 - fx) + d[q] * fx) * fy;
}
/* A board's texture, into `to` (rows `stride` pixels apart) at its place, with its margin. */
static BOOL board_paint(const Board *b, const BYTE *page, UINT width, BYTE *to, UINT stride, UINT seed) {
    const float k = (float)width / 256.0f;
    float px0, py0, px1, py1;
    board_picture(b, &px0, &py0, &px1, &py1);
    const BoardLayout l = board_layout(b);
    const float rows_px = (py1 - py0) * k, cols_px = (px1 - px0) * k, per = rows_px / l.high; /* the page's pixels to a board unit */
    const BOOL endless = b->mode == BOARD_TILE && b->tiles <= 0;
    const float right = l.x0 + (endless ? 0 : (float)(l.tiles > 0 ? l.tiles : 1) * l.wide);
    /* The fills: how deep each side's bars go. */
    float deep[4] = {0, 0, 0, 0};
    if (!endless) { deep[BAR_LEFT] = l.x0 * per; deep[BAR_RIGHT] = (b->aspect - right) * per; }
    deep[BAR_ABOVE] = deep[BAR_BELOW] = l.y0 * per;
    BYTE *fill[4] = {0, 0, 0, 0};
    UINT rows[4] = {0, 0, 0, 0}, out[4] = {0, 0, 0, 0};
    BOOL ok = TRUE;
    for (UINT side = 0; side < 4 && ok; ++side) {
        if (deep[side] < 0.5f) continue;
        out[side] = (UINT)(deep[side] + 2.5f);
        rows[side] = bar_fill_rows(width, px0, py0, px1, py1, side);
        fill[side] = rows[side] && out[side] <= 4096u ? (BYTE *)rt_valloc(rows[side] * out[side] * 4u) : 0;
        ok = fill[side] && bar_fill_make(page, width, px0, py0, px1, py1, side, out[side], fill[side], seed + side * 31u);
    }
    const float lo_x = px0 * k, lo_y = py0 * k, hi_x = px1 * k - 1.0f, hi_y = py1 * k - 1.0f;
    for (UINT y = 0; ok && y < b->h; ++y) for (UINT x = 0; x < b->w; ++x) {
        const float bx = ((float)x + 0.5f) / (float)b->w * b->aspect, by = ((float)y + 0.5f) / (float)b->h;
        float c[4], t = (bx - l.x0) / l.wide; /* (copies of the picture from the first's left) */
        const float fu = t - (float)(LONG)(t < 0 ? t - 1.0f : t);
        const BOOL across = endless || (bx >= l.x0 && bx < right), down = by >= l.y0 && by < l.y0 + l.high;
        const float fv = (by - l.y0) / l.high;
        if (across && down) board_sample(page, width, (px0 + fu * (px1 - px0)) * k - 0.5f, (py0 + fv * (py1 - py0)) * k - 0.5f, lo_x, lo_y, hi_x, hi_y, c);
        else {
            /* Beside it the side's fill (and in a corner, the side's at its end); above or below it, those. */
            const UINT side = !across ? (bx < l.x0 ? BAR_LEFT : BAR_RIGHT) : (by < l.y0 ? BAR_ABOVE : BAR_BELOW);
            const float d = (side == BAR_LEFT ? l.x0 - bx : side == BAR_RIGHT ? bx - right : side == BAR_ABOVE ? l.y0 - by : by - l.y0 - l.high) * per;
            const float a = side < BAR_BELOW ? light_clamp(fv, 0, 1) * rows_px : light_clamp(fu, 0, 1) * cols_px;
            if (!fill[side]) { c[0] = c[1] = c[2] = 0; c[3] = 255; }
            else {
                const float fx = light_clamp(d - 0.5f, 0, (float)(out[side] - 1u)), fy = light_clamp(a - 0.5f, 0, (float)(rows[side] - 1u));
                const UINT ix = (UINT)fx, iy = (UINT)fy, jx = ix + 1u < out[side] ? ix + 1u : ix, jy = iy + 1u < rows[side] ? iy + 1u : iy;
                const float gx = fx - (float)ix, gy = fy - (float)iy;
                const BYTE *f = fill[side];
                for (UINT q = 0; q < 4; ++q)
                    c[q] = ((float)f[(iy * out[side] + ix) * 4u + q] * (1 - gx) + (float)f[(iy * out[side] + jx) * 4u + q] * gx) * (1 - gy) +
                           ((float)f[(jy * out[side] + ix) * 4u + q] * (1 - gx) + (float)f[(jy * out[side] + jx) * 4u + q] * gx) * gy;
            }
        }
        BYTE *o = to + ((size_t)(b->y + y) * stride + b->x + x) * 4u;
        for (UINT q = 0; q < 3; ++q) o[q] = (BYTE)light_clamp(c[q] + 0.5f, 0, 255);
        o[3] = 255;
    }
    for (UINT side = 0; side < 4; ++side) if (fill[side]) VirtualFree(fill[side], 0, MEM_RELEASE);
    if (!ok) return FALSE;
    /* Its margin: its own edge, on. */
    const int m = (int)BOARD_MARGIN;
    for (int y = -m; y < (int)b->h + m; ++y) for (int x = -m; x < (int)b->w + m; ++x) {
        if (x >= 0 && y >= 0 && x < (int)b->w && y < (int)b->h) continue;
        const int sx = x < 0 ? 0 : x >= (int)b->w ? (int)b->w - 1 : x, sy = y < 0 ? 0 : y >= (int)b->h ? (int)b->h - 1 : y;
        copy(to + ((size_t)((int)b->y + y) * stride + (size_t)((int)b->x + x)) * 4u, to + ((size_t)((int)b->y + sy) * stride + (size_t)((int)b->x + sx)) * 4u, 4);
    }
    return TRUE;
}
/* A page of the sheet, as the game has it. */
static BYTE *board_page_pixels(UINT slot, UINT *width) {
    const ShipPageSource *s = ship_page_source + slot;
    *width = 0;
    BYTE *pixels = hd_asset_pixels(s->name, s->page, s->pages, width);
    if (!pixels) { *width = 1024; pixels = hd_native_page(s->name, s->page, s->pages, 1024); }
    if (!pixels || *width < 256) { if (pixels) VirtualFree(pixels, 0, MEM_RELEASE); return 0; }
    return pixels;
}
static BOOL board_same(const Board *a, const Board *b) {
    return a->set == b->set && rt_fabs(a->au - b->au) < 0.01f && rt_fabs(a->av - b->av) < 0.01f && rt_fabs(a->su - b->su) < 1e-4f && rt_fabs(a->sv - b->sv) < 1e-4f && a->sx == b->sx && a->sy == b->sy && a->sw == b->sw && a->sh == b->sh && a->mode == b->mode &&
           a->tiles == b->tiles && rt_fabs(a->stretch - b->stretch) < 1e-3f && rt_fabs(a->scale - b->scale) < 1e-3f && rt_fabs(a->aspect - b->aspect) < 0.01f * a->aspect;
}
static BOOL board_turning(const Board *b) {
    float x0, y0, x1, y1;
    board_picture(b, &x0, &y0, &x1, &y1);
    for (UINT k = 0; k < TURN_KINDS; ++k) {
        const TurnPlace *t = turn_place + k;
        if (t->live && t->slot == b->set && x0 < (float)(t->x + t->width) && x1 > (float)t->x && y0 < (float)(t->y + t->height) && y1 > (float)t->y) return TRUE;
    }
    return FALSE;
}
/* Pages of theirs, the tallest first, each in the first row (of any page) with room for it; a new row
 * where there is none. */
static void board_pack(void) {
    static WORD order[BOARD_MAX];
    static struct { UINT page, y, h, x; } row[BOARD_MAX];
    UINT n = 0, rows = 0, below[BOARD_PAGES] = {0};
    board_pages = 0;
    for (UINT i = 0; i < board_count; ++i) if (board[i].found && !board[i].same) {
        UINT at = n++;
        while (at && board[order[at - 1]].h < board[i].h) { order[at] = order[at - 1]; --at; }
        order[at] = (WORD)i;
    }
    for (UINT i = 0; i < n; ++i) {
        Board *b = board + order[i];
        const UINT w = b->w + 2u * BOARD_MARGIN, h = b->h + 2u * BOARD_MARGIN;
        UINT r = 0;
        while (r < rows && (row[r].h < h || row[r].x + w > BOARD_PAGE)) ++r;
        if (r == rows) {
            UINT p = 0;
            while (p < BOARD_PAGES && below[p] + h > BOARD_PAGE) ++p;
            if (p == BOARD_PAGES || rows == BOARD_MAX) continue;
            row[rows].page = p; row[rows].y = below[p]; row[rows].h = h; row[rows].x = 0; ++rows;
            below[p] += h;
            board_pages = p + 1u > board_pages ? p + 1u : board_pages;
        }
        b->page = row[r].page; b->x = row[r].x + BOARD_MARGIN; b->y = row[r].y + BOARD_MARGIN; b->made = TRUE;
        row[r].x += w;
    }
    for (UINT i = 0; i < board_count; ++i) if (board[i].found && board[i].same) {
        const Board *a = board + board[i].same - 1u;
        board[i].made = a->made; board[i].page = a->page; board[i].x = a->x; board[i].y = a->y; board[i].w = a->w; board[i].h = a->h;
    }
}

/* --- What the queue draws from them --- */
static BoardList *board_list_for(const ShadowList *lists, const LitVertex *verts, UINT set, UINT count) {
    for (UINT i = 0; i < board_lists; ++i) if (board_list[i].lists == lists && board_list[i].verts == verts && board_list[i].set == set) return board_list + i;
    const UINT all = lists[set].count;
    if (board_lists >= BOARD_LISTS || board_triangles + all > BOARD_TRIANGLES || board_points + count > BOARD_POINTS) return 0;
    BoardList *t = board_list + board_lists++;
    rt_zero(t, sizeof(*t));
    t->lists = lists; t->verts = verts; t->set = set; t->of = board_triangles; t->all = all; t->uv = board_points; t->count = count;
    for (UINT k = 0; k < all; ++k) {
        const ShadowTriangle *q = lists[set].triangles + k;
        WORD *o = board_triangle[t->of + k];
        o[0] = q->a; o[1] = q->b; o[2] = q->c; o[3] = q->flags; board_tri_page[t->of + k] = 0;
    }
    board_triangles += all; board_points += count;
    return t;
}
/* A made board's triangles marked as of its page of theirs, each corner's place on it. FALSE: a corner of
 * it is another face's as well (a point is put once in a buffer, with one place: the board stays as installed). */
static BOOL board_take(const Board *b, const BYTE *obj) {
    const ShadowList *lists = *(const ShadowList *const *)(obj + 0x1c);
    const LitVertex *verts = *(const LitVertex *const *)(obj + 0x2c);
    const UINT count = (UINT)*(const SHORT *)(obj + 0x10), sets = *(const WORD *)(game + 0xc8620) + 1u;
    static BYTE mine[4096];
    if (count > sizeof(mine)) return FALSE;
    BoardList *t = board_list_for(lists, verts, b->set, count);
    if (!t) return FALSE;
    for (UINT v = 0; v < count; ++v) mine[v] = 0;
    UINT taken = 0;
    for (UINT k = 0; k < t->all; ++k) {
        const ShadowTriangle q = {board_triangle[t->of + k][0], board_triangle[t->of + k][1], board_triangle[t->of + k][2], 0};
        if (board_tri_page[t->of + k] || !board_triangle_is(b, verts, count, &q, TRUE)) continue;
        mine[q.a] = mine[q.b] = mine[q.c] = 1;
        ++taken;
    }
    if (!taken) return FALSE;
    for (UINT s = 0; s < sets && s < 32u; ++s) for (UINT k = 0; lists[s].triangles && lists[s].count <= 4096u && k < lists[s].count; ++k) {
        const ShadowTriangle *q = lists[s].triangles + k;
        if (q->a >= count || q->b >= count || q->c >= count || !(mine[q->a] | mine[q->b] | mine[q->c])) continue;
        if (s == b->set && board_triangle_is(b, verts, count, q, TRUE)) continue;
        return FALSE;
    }
    for (UINT k = 0; k < t->all; ++k) {
        const ShadowTriangle q = {board_triangle[t->of + k][0], board_triangle[t->of + k][1], board_triangle[t->of + k][2], 0};
        if (board_tri_page[t->of + k] || !board_triangle_is(b, verts, count, &q, TRUE)) continue;
        board_tri_page[t->of + k] = (BYTE)(b->page + 1u);
    }
    for (UINT v = 0; v < count; ++v) if (mine[v]) {
        const BoardCorner *c = board_corner + b->first + board_corner_at(b, verts + v, TRUE);
        board_uv[t->uv + v][0] = ((float)b->x + light_clamp(c->bx / b->aspect, 0, 1) * (float)b->w) * (1.0f / (float)BOARD_PAGE);
        board_uv[t->uv + v][1] = ((float)b->y + light_clamp(c->by, 0, 1) * (float)b->h) * (1.0f / (float)BOARD_PAGE);
    }
    return TRUE;
}
/* Each list's triangles, the others first and then those of each page of theirs. */
static void board_settle(void) {
    static WORD sorted[4096][4];
    static BYTE page_of[4096];
    for (UINT i = 0; i < BOARD_HASH; ++i) board_hash[i] = 0;
    for (UINT i = 0; i < board_lists; ++i) {
        BoardList *t = board_list + i;
        UINT at = 0;
        t->outside = 0;
        for (UINT s = 0; s < BOARD_PAGES; ++s) t->inside[s] = 0;
        for (UINT k = 0; k < t->all; ++k) if (board_tri_page[t->of + k]) ++t->inside[board_tri_page[t->of + k] - 1u]; else ++t->outside;
        for (UINT s = 0; s <= BOARD_PAGES; ++s) for (UINT k = 0; k < t->all; ++k) {
            if (board_tri_page[t->of + k] != s) continue;
            for (UINT c = 0; c < 4; ++c) sorted[at][c] = board_triangle[t->of + k][c];
            page_of[at++] = (BYTE)s;
        }
        for (UINT k = 0; k < t->all; ++k) { for (UINT c = 0; c < 4; ++c) board_triangle[t->of + k][c] = sorted[k][c]; board_tri_page[t->of + k] = page_of[k]; }
        if (t->outside < t->all) {
            UINT h = (UINT)((ULONG_PTR)t->lists >> 4) % BOARD_HASH;
            while (board_hash[h]) h = (h + 1u) % BOARD_HASH;
            board_hash[h] = (WORD)(i + 1u);
        }
    }
}
static const BoardList *board_lookup(const void *lists, const void *verts, UINT set) {
    for (UINT h = (UINT)((ULONG_PTR)lists >> 4) % BOARD_HASH, n = 0; board_hash[h] && n < BOARD_HASH; h = (h + 1u) % BOARD_HASH, ++n) {
        const BoardList *t = board_list + board_hash[h] - 1u;
        if (t->lists == lists && t->verts == verts && t->set == set) return t;
    }
    return 0;
}

/* --- A level's --- */
static void board_dump(BYTE *const *pages);
static void board_build(void) {
    for (UINT i = 0; i < BOARD_PAGES; ++i) ui_hd_release(board_page + i); /* (the last level's: its frames are long drawn) */
    board_live = FALSE;
    board_lists = board_triangles = board_points = board_pages = 0;
    for (UINT i = 0; i < BOARD_HASH; ++i) board_hash[i] = 0;
    const UINT sets = *(const WORD *)(game + 0xc8620) + 1u;
    if (sets > BOARD_SET || !board_read(scene_current_track_slot())) { wo_render_event("board_listed", 0); return; }
    static BYTE *object[4096];
    UINT objects = 0, found = 0, made = 0, turning = 0;
    BYTE **chain = *(BYTE ***)(game + 0x6650fc);
    for (BYTE *o = chain ? chain[0] : 0; o && objects < 4096u; o = *(BYTE **)(o + 0x3c)) object[objects++] = o;
    BYTE *page[SHIP_SLOTS] = {0};
    UINT width[SHIP_SLOTS] = {0};
    for (UINT i = 0; i < board_count; ++i) {
        Board *b = board + i;
        if (b->object >= objects || !board_find(b, object[b->object], sets)) continue;
        if (board_turning(b)) { ++turning; continue; }
        if (!page[b->set]) page[b->set] = board_page_pixels(b->set, width + b->set);
        if (!page[b->set]) continue;
        board_size(b, width[b->set]);
        b->found = TRUE; ++found;
        for (UINT j = 0; j < i && !b->same; ++j) if (board[j].found && !board[j].same && board_same(board + j, b)) b->same = j + 1u;
    }
    board_pack();
    BYTE *pixels[BOARD_PAGES] = {0};
    BOOL ok = TRUE;
    for (UINT k = 0; k < board_pages && ok; ++k) ok = (pixels[k] = (BYTE *)rt_valloc(BOARD_PAGE * BOARD_PAGE * 4u)) != 0;
    for (UINT i = 0; i < board_count && ok; ++i) {
        Board *b = board + i;
        if (b->made && !b->same && !board_paint(b, page[b->set], width[b->set], pixels[b->page], BOARD_PAGE, 7u + i * 101u)) b->made = FALSE;
    }
    for (UINT i = 0; i < board_count; ++i) if (board[i].same && !board[board[i].same - 1u].made) board[i].made = FALSE;
    for (UINT s = 0; s < SHIP_SLOTS; ++s) if (page[s]) VirtualFree(page[s], 0, MEM_RELEASE);
    board_dump(pixels);
    for (UINT k = 0; k < board_pages; ++k) {
        if (ok && !ship_upload(pixels[k], BOARD_PAGE, BOARD_LEVELS, board_page + k)) ok = FALSE;
        if (pixels[k]) VirtualFree(pixels[k], 0, MEM_RELEASE);
    }
    board_device = *(void **)(game + 0xc8d10);
    for (UINT i = 0; i < board_count && ok; ++i) if (board[i].made) {
        if (board_take(board + i, object[board[i].object])) ++made;
        else board[i].made = FALSE;
    }
    board_settle();
    board_live = ok && made;
    wo_render_event("board_listed", board_count);
    wo_render_event("board_found", found);
    wo_render_event("board_turning", turning);
    wo_render_event("board_made", made);
    wo_render_event("board_pages", ok ? board_pages : 0xffffu);
}
/* WO4K_BOARD_DUMP=<folder>: boards-nraceNN.txt, each listed board and what came of it; and each page of
 * theirs as made, boards-nraceNN-K.bmp. */
static void board_dump_name(WCHAR *path, UINT n, UINT slot, const WCHAR *end) {
    static const WCHAR name[] = L"\\boards-nrace";
    for (UINT i = 0; name[i]; ++i) path[n++] = name[i];
    path[n++] = (WCHAR)(L'0' + slot / 10u % 10u); path[n++] = (WCHAR)(L'0' + slot % 10u);
    for (UINT i = 0; end[i]; ++i) path[n++] = end[i];
    path[n] = 0;
}
static void board_dump(BYTE *const *pages) {
    WCHAR path[MAX_PATH];
    const UINT n = GetEnvironmentVariableW(L"WO4K_BOARD_DUMP", path, MAX_PATH - 40), slot = scene_current_track_slot();
    if (!n || n >= MAX_PATH - 40) return;
    board_dump_name(path, n, slot, L".txt");
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (f != INVALID_HANDLE_VALUE) {
        scene_weld_put(f, "# object found made set au av page x y w h same mode aspect seen votes"); scene_weld_put(f, line_end);
        for (UINT i = 0; i < board_count; ++i) {
            const Board *b = board + i;
            scene_weld_number(f, (float)b->object, FALSE); scene_weld_number(f, (float)b->found, FALSE); scene_weld_number(f, (float)b->made, FALSE);
            scene_weld_number(f, (float)b->set, FALSE); scene_weld_number(f, b->au, TRUE); scene_weld_number(f, b->av, TRUE);
            scene_weld_number(f, (float)b->page, FALSE); scene_weld_number(f, (float)b->x, FALSE); scene_weld_number(f, (float)b->y, FALSE);
            scene_weld_number(f, (float)b->w, FALSE); scene_weld_number(f, (float)b->h, FALSE); scene_weld_number(f, (float)b->same, FALSE);
            scene_weld_number(f, (float)b->mode, FALSE); scene_weld_number(f, b->aspect, TRUE);
            scene_weld_number(f, (float)b->seen, FALSE); scene_weld_number(f, (float)b->votes, FALSE); scene_weld_put(f, line_end);
        }
        CloseHandle(f);
    }
    for (UINT k = 0; k < board_pages; ++k) {
        if (!pages[k]) continue;
        WCHAR end[8] = {L'-', (WCHAR)(L'0' + k), L'.', L'b', L'm', L'p', 0};
        board_dump_name(path, n, slot, end);
        f = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
        if (f == INVALID_HANDLE_VALUE) continue;
        BYTE head[54] = {'B', 'M'};
        const DWORD bytes = BOARD_PAGE * BOARD_PAGE * 4u;
        *(DWORD *)(head + 2) = 54u + bytes; *(DWORD *)(head + 10) = 54u; *(DWORD *)(head + 14) = 40u;
        *(LONG *)(head + 18) = (LONG)BOARD_PAGE; *(LONG *)(head + 22) = -(LONG)BOARD_PAGE; *(WORD *)(head + 26) = 1; *(WORD *)(head + 28) = 32; *(DWORD *)(head + 34) = bytes;
        DWORD put = 0;
        WriteFile(f, head, sizeof(head), &put, 0);
        WriteFile(f, pages[k], bytes, &put, 0);
        CloseHandle(f);
    }
}
/* Are their pages still theirs? (A new device: the boards as installed until the next level.) */
static BOOL board_on(void) {
    return board_live && !scene_leaving && board_device == *(void **)(game + 0xc8d10);
}
static BOOL board_switched_off(void) {
    if (!board_asked) {
        WCHAR v[4];
        board_asked = TRUE;
        board_off = GetEnvironmentVariableW(L"WO4K_BOARD_TEXTURES", v, 4) && v[0] == L'0';
    }
    return board_off;
}
/* A load begins (scene_level_load_frame): the next level's are made anew. */
static void board_faces_forget(void) { board_known = FALSE; board_of = 0; board_live = FALSE; }
/* Once a level's scenery is in, before it is lit (scene_light_prepare_now), and again while racing. */
static void board_faces_prepare(void) {
    if (board_switched_off() || !game) return;
    BYTE **objects = *(BYTE ***)(game + 0x6650fc);
    const void *head = objects ? objects[0] : 0;
    if (!head) return;
    if (board_known && board_of == head) {
        if (board_live && !board_on()) { board_live = FALSE; wo_render_event("board_lost", 1); }
        return;
    }
    const UINT sets = *(const WORD *)(game + 0xc8620) + 1u;
    UINT known = 0;
    for (UINT s = 0; s < sets && s < SHIP_SLOTS; ++s) known += ship_page_source[s].known;
    if (!known) return; /* (its pages not in yet) */
    if (rt_baked_scn_head == head) wo_render_event("board_late", 1); /* (lit already: bars' texture coordinates moved) */
    board_known = TRUE; board_of = head;
    board_build();
}
