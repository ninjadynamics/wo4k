#include "core/wo_lightcheck.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/wo_fs.h"
#include "core/wo_png.h"

/* As the runtime has them (light_bake.c asserts the record sizes against these). */
#define LC_MAGIC 0x334c4f57u
#define LC_HEADER 60u    /* LbKept: magic, patches, lamps, hung, wide, high; sky, horizon, sun */
#define LC_PATCH 40u     /* LbPatch: int p[3]; SHORT d[3][3]; WORD x, y; BYTE w, h, corners, road */
#define LC_LAMP 52u      /* LbLight: at, n, rgb (three floats each), size, omni, weight; BYTE hung, keeps */
#define LC_FACES 16384u  /* LM_FACES */
#define LC_LAMPS 8000u   /* LB_LIGHTS */
#define LC_TRACKS 8u     /* [nrace01] .. [nrace08] */
#define LC_YAML_MAX 65536u           /* scene_lighting.c: larger, and the whole file is ignored */
#define LC_LIGHTS_MAX (1024u * 1024u) /* light_bake.c: this large or more, and it is not read */
#define LC_LIGHT_MAX (8u * 1024u * 1024u)
#define LC_WORD_MAX 23u  /* lights.txt: a longer word is cut */
#define LC_SHOWN 5u      /* bad records shown before the rest are only counted */

typedef struct LightCheck {
    WoLightCheckLine line;
    void *context;
    size_t problems;
} LightCheck;

static void say(LightCheck *check, bool problem, const char *format, ...) WO_PRINTF(3, 4);
static void say(LightCheck *check, bool problem, const char *format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (problem) {
        check->problems++;
    }
    if (check->line != NULL) {
        check->line(check->context, problem, text);
    }
}

static float le_float(const uint8_t *p) {
    uint32_t bits = wo_le32(p);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

/* The file's bytes, or false (said) when it is missing, unreadable or larger than most. */
static bool read_whole(LightCheck *check, const char *path, const char *name, size_t most, WoBuf *out) {
    WoFileInfo info;
    WoError error;
    wo_error_clear(&error);
    if (!wo_stat(path, &info, &error) || !info.exists || info.is_dir) {
        say(check, true, "%s is missing", name);
        return false;
    }
    if (info.size == 0 || info.size > most) {
        say(check, true, "%s is %llu bytes; the game reads it only from 1 to %llu bytes", name,
            (unsigned long long)info.size, (unsigned long long)most);
        return false;
    }
    if (!wo_read_file(path, most, out, &error)) {
        say(check, true, "%s cannot be read: %s", name, error.message);
        return false;
    }
    return true;
}

static void check_yaml(LightCheck *check, const char *folder) {
    WoError error;
    WoBuf text = {0};
    char *path = wo_path_join(folder, "lighting.yaml", &error);
    if (path != NULL && read_whole(check, path, "lighting.yaml", LC_YAML_MAX, &text)) {
        bool defaults = false;
        bool tracks = false;
        bool nul = memchr(text.data, 0, text.len) != NULL;
        for (size_t at = 0; at < text.len;) {
            size_t end = at;
            while (end < text.len && text.data[end] != '\n') {
                end++;
            }
            size_t n = end - at;
            if (n >= 9 && memcmp(text.data + at, "defaults:", 9) == 0) {
                defaults = true;
            }
            if (n >= 7 && memcmp(text.data + at, "tracks:", 7) == 0) {
                tracks = true;
            }
            at = end + 1;
        }
        if (nul) {
            say(check, true, "lighting.yaml holds a NUL byte");
        }
        if (!defaults || !tracks) {
            say(check, true, "lighting.yaml lacks its top-level %s", !defaults ? "defaults:" : "tracks:");
        } else {
            say(check, false, "lighting.yaml: %zu bytes, defaults: and tracks: present", text.len);
        }
    }
    wo_buf_free(&text);
    wo_free(path);
}

/* lights.txt: which tracks it lists and which of them are baked offline. */
static void check_lights(LightCheck *check, const char *folder, bool listed[LC_TRACKS + 1],
                         bool baked[LC_TRACKS + 1]) {
    WoError error;
    WoBuf text = {0};
    char *path = wo_path_join(folder, "lights.txt", &error);
    if (path == NULL || !read_whole(check, path, "lights.txt", LC_LIGHTS_MAX - 1u, &text)) {
        wo_buf_free(&text);
        wo_free(path);
        return;
    }
    size_t cr = 0;
    size_t first_cr = 0;
    size_t line_no = 0;
    unsigned section = 0;
    size_t stray = 0;
    for (size_t at = 0; at < text.len;) {
        size_t end = at;
        while (end < text.len && text.data[end] != '\n') {
            end++;
        }
        line_no++;
        for (size_t i = at; i < end; i++) {
            if (text.data[i] == '\r' && cr++ == 0) {
                first_cr = line_no;
            }
            if (text.data[i] == 0) {
                say(check, true, "lights.txt line %zu holds a NUL byte", line_no);
            }
        }
        size_t i = at;
        while (i < end && (text.data[i] == ' ' || text.data[i] == '\t')) {
            i++;
        }
        if (i < end && text.data[i] == '[') {
            unsigned number = 0;
            for (size_t k = i + 1; k < end && text.data[k] != ']'; k++) {
                if (text.data[k] >= '0' && text.data[k] <= '9') {
                    number = number * 10u + (unsigned)(text.data[k] - '0');
                }
            }
            if (number >= 1 && number <= LC_TRACKS) {
                section = number;
                listed[section] = true;
            } else {
                section = 0;
                say(check, true, "lights.txt line %zu: section is no track (nrace01 to nrace08); the game skips its lines",
                    line_no);
            }
        } else if (i < end && text.data[i] != '#' && text.data[i] != '\r') {
            size_t word = i;
            while (i < end && text.data[i] != ' ' && text.data[i] != '\t' && text.data[i] != '\r' &&
                   text.data[i] != '#') {
                i++;
            }
            size_t length = i - word;
            if (section == 0) {
                stray++;
            } else if (length > LC_WORD_MAX) {
                say(check, true, "lights.txt line %zu: \"%.*s\" is longer than %u letters; the game cuts it", line_no,
                    (int)(length > 40 ? 40 : length), (const char *)text.data + word, LC_WORD_MAX);
            } else if (length == 5 && memcmp(text.data + word, "baked", 5) == 0) {
                char number[32];
                size_t k = 0;
                while (i < end && (text.data[i] == ' ' || text.data[i] == '\t')) {
                    i++;
                }
                while (i < end && k + 1 < sizeof(number) && text.data[i] != ' ' && text.data[i] != '\r' &&
                       text.data[i] != '#') {
                    number[k++] = (char)text.data[i++];
                }
                number[k] = 0;
                baked[section] = strtod(number, NULL) > 0;
            }
        }
        at = end + 1;
    }
    if (cr != 0) {
        say(check, true, "lights.txt has %zu carriage returns (first on line %zu); keep it LF only", cr, first_cr);
    }
    if (stray != 0) {
        say(check, false, "lights.txt: %zu lines before the first track section are not read", stray);
    }
    size_t tracks = 0;
    size_t offline = 0;
    for (unsigned t = 1; t <= LC_TRACKS; t++) {
        tracks += listed[t];
        offline += baked[t];
    }
    say(check, false, "lights.txt: %zu lines, %zu tracks listed, %zu baked offline", line_no, tracks, offline);
    wo_buf_free(&text);
    wo_free(path);
}

static void check_materials(LightCheck *check, const char *folder) {
    WoError error;
    char *path = wo_path_join(folder, "materials.txt", &error);
    if (path != NULL && !wo_is_file(path)) {
        say(check, true, "materials.txt is missing: the game reads it beside lighting.yaml, and without it "
                         "nothing shines or mirrors as its material");
    }
    wo_free(path);
}

/* A picture beside a .light: false (said) when it cannot be decoded or is not wide x high; a
 * problem only where the game would use it, else a note (it is stale). */
static bool check_picture(LightCheck *check, const char *path, const char *name, uint32_t wide, uint32_t high,
                          const char *dropped, bool used) {
    WoImage image = {0};
    WoError error;
    wo_error_clear(&error);
    if (!wo_png_read(path, WO_PIXELS_BGRA, &image, &error)) {
        say(check, used, "%s cannot be decoded: %s", name, error.message);
        return false;
    }
    bool fits = image.width == wide && image.height == high;
    if (!fits && used) {
        say(check, true, "%s is %ux%u, its .light says %ux%u: %s", name, image.width, image.height, wide, high,
            dropped);
    } else if (!fits) {
        say(check, false, "%s is %ux%u, its .light says %ux%u: stale, and not used as lights.txt stands", name,
            image.width, image.height, wide, high);
    }
    wo_image_free(&image);
    return fits;
}

static void check_track_light(LightCheck *check, const char *dir, unsigned track, bool baked) {
    char name[64];
    char file[64];
    WoError error;
    WoBuf data = {0};
    snprintf(name, sizeof(name), "light/nrace%02u.light", track);
    snprintf(file, sizeof(file), "nrace%02u.light", track);
    char *path = wo_path_join(dir, file, &error);
    if (path == NULL || !wo_is_file(path)) {
        if (baked) {
            say(check, true, "%s is missing but lights.txt bakes track %u offline: the game would trace its light "
                             "anew as the level loads", name, track);
        }
        wo_free(path);
        return;
    }
    if (!read_whole(check, path, name, LC_LIGHT_MAX - 1u, &data)) {
        wo_buf_free(&data);
        wo_free(path);
        return;
    }
    const uint8_t *d = data.data;
    if (data.len < LC_HEADER || wo_le32(d) != LC_MAGIC) {
        say(check, true, "%s is no light file (its header is wrong)", name);
        wo_buf_free(&data);
        wo_free(path);
        return;
    }
    uint32_t patches = wo_le32(d + 4);
    uint32_t lamps = wo_le32(d + 8);
    uint32_t hung = wo_le32(d + 12);
    uint32_t wide = wo_le32(d + 16);
    uint32_t high = wo_le32(d + 20);
    uint64_t size = (uint64_t)LC_HEADER + (uint64_t)patches * LC_PATCH + (uint64_t)lamps * LC_LAMP;
    bool whole = true;
    if (patches == 0 || patches > LC_FACES || lamps > LC_LAMPS || hung > lamps || wide < 2 || high < 2 ||
        wide > WO_PNG_MAX_SIDE || high > WO_PNG_MAX_SIDE || size != data.len) {
        say(check, true, "%s: %u patches, %u lamps (%u hung) on a %ux%u page in %zu bytes does not hold together "
                         "(the game drops it)", name, patches, lamps, hung, wide, high, data.len);
        whole = false;
    }
    for (unsigned k = 0; whole && k < 9; k++) {
        if (!isfinite(le_float(d + 24 + k * 4))) {
            say(check, true, "%s: its sky, horizon or sun is not a number", name);
            whole = false;
        }
    }
    size_t bad = 0;
    for (uint32_t i = 0; whole && i < patches; i++) {
        const uint8_t *p = d + LC_HEADER + (size_t)i * LC_PATCH;
        uint32_t x = wo_le16(p + 30);
        uint32_t y = wo_le16(p + 32);
        uint32_t w = p[34];
        uint32_t h = p[35];
        uint32_t corners = p[36];
        uint32_t road = p[37];
        if (w < 2 || h < 2 || x + w > wide || y + h > high || corners < 3 || corners > 4 || road > 1) {
            if (bad++ < LC_SHOWN) {
                say(check, true, "%s: patch %u (%u,%u %ux%u, %u corners) does not fit its page", name, i, x, y, w, h,
                    corners);
            }
        }
    }
    if (bad > LC_SHOWN) {
        say(check, true, "%s: %zu more patches do not fit", name, bad - LC_SHOWN);
    }
    size_t odd = 0;
    for (uint32_t i = 0; whole && i < lamps; i++) {
        const uint8_t *l = d + LC_HEADER + (size_t)patches * LC_PATCH + (size_t)i * LC_LAMP;
        for (unsigned k = 0; k < 12; k++) {
            if (!isfinite(le_float(l + k * 4))) {
                odd++;
                break;
            }
        }
    }
    if (odd != 0) {
        say(check, true, "%s: %zu lamps hold a value that is not a number", name, odd);
    }
    if (whole && bad == 0) {
        say(check, false, "%s: %u patches, %u lamps (%u hung), page %ux%u", name, patches, lamps, hung, wide, high);
    }
    static const char *const ends[3] = {".png", "-over.png", "-form.png"};
    for (unsigned e = 0; whole && e < 3; e++) {
        char picture[64];
        snprintf(file, sizeof(file), "nrace%02u%s", track, ends[e]);
        snprintf(picture, sizeof(picture), "light/%s", file);
        char *at = wo_path_join(dir, file, &error);
        if (at == NULL) {
            continue;
        }
        if (!wo_is_file(at)) {
            if (e == 0) {
                say(check, true, "%s is missing: the game drops the whole kept light of track %u", picture, track);
            }
        } else {
            /* -over.png is read only where the track is baked offline, -form.png only where it is not. */
            bool used = e == 0 || (e == 1 && baked) || (e == 2 && !baked);
            if (check_picture(check, at, picture, wide, high,
                              e == 0 ? "the game drops the whole kept light" : "the game leaves it out", used) &&
                !used) {
                say(check, false, "%s is not used: lights.txt %s baked 1 for track %u", picture,
                    baked ? "has" : "lacks", track);
            }
        }
        wo_free(at);
    }
    wo_buf_free(&data);
    wo_free(path);
}

static void check_light_dir(LightCheck *check, const char *folder, const bool baked[LC_TRACKS + 1]) {
    WoError error;
    char *dir = wo_path_join(folder, "light", &error);
    if (dir == NULL) {
        return;
    }
    if (!wo_is_dir(dir)) {
        for (unsigned t = 1; t <= LC_TRACKS; t++) {
            if (baked[t]) {
                say(check, true, "light/ is missing but lights.txt bakes track %u offline", t);
            }
        }
        wo_free(dir);
        return;
    }
    for (unsigned t = 1; t <= LC_TRACKS; t++) {
        check_track_light(check, dir, t, baked[t]);
    }
    WoDirList list = {0};
    if (wo_list_dir(dir, &list, &error)) {
        for (size_t i = 0; i < list.count; i++) {
            const char *n = list.items[i].name;
            unsigned track = 0;
            char rest[16] = {0};
            bool known = !list.items[i].is_dir && sscanf(n, "nrace%2u%15s", &track, rest) == 2 && track >= 1 &&
                         track <= LC_TRACKS &&
                         (strcmp(rest, ".light") == 0 || strcmp(rest, ".png") == 0 || strcmp(rest, "-over.png") == 0 ||
                          strcmp(rest, "-form.png") == 0);
            if (!known) {
                say(check, false, "light/%s is not read by the game", n);
            }
        }
        wo_dirlist_free(&list);
    }
    wo_free(dir);
}

size_t wo_light_check(const char *folder, WoLightCheckLine line, void *context) {
    LightCheck check = {line, context, 0};
    bool listed[LC_TRACKS + 1] = {false};
    bool baked[LC_TRACKS + 1] = {false};
    if (!wo_is_dir(folder)) {
        say(&check, true, "%s is not a folder", folder);
        return check.problems;
    }
    check_yaml(&check, folder);
    check_lights(&check, folder, listed, baked);
    check_materials(&check, folder);
    check_light_dir(&check, folder, baked);
    return check.problems;
}
