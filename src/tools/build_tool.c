/* wo4k-build: build-time helper used by the Makefile (never shipped).
 *
 *   wo4k-build icon <input.png> <output.ico>
 *       Multi-size icon (16-256 px PNG frames) from a square PNG.
 *   wo4k-build hd-catalog <manifests/hd-textures.json> <output.h>
 *       C table of the HD atlas aliases used by the game runtime.
 *   wo4k-build fetch <manifests/dependencies.json> <deps folder>
 *   wo4k-build manifests
 *   wo4k-build sign-input <folder>
 *   wo4k-build package <version> <dist folder> [<signed folder>]
 *       See build_fetch.c and build_package.c.
 *   wo4k-build release-notes <CHANGELOG.md> <version> <output>
 *       The changelog's "## <version>" section, for the GitHub release.
 *
 * Maintainer commands (they read game files you own and never modify them):
 *
 *   wo4k-build export-textures <PC game folder or wobble> <output folder>
 *       Copy the SD texture containers, then decode every TGA, TIM and CMP
 *       frame to PNG under <output folder>/exports.
 *   wo4k-build extract-music <folder or .mds/.cue/.bin> <output folder> pc|psx
 *       Write the bank's trackNN.wav files and tracks.ini.
 *   wo4k-build billboards <wobble> <output folder> [<assets>]
 *       A contact sheet of the trackside billboards for choosing how each
 *       picture fills its board. See build_billboards.c.
 *   wo4k-build billboard-layout <export.json> <manifests/billboard-layout.json>
 *       The page's export as the manifest Setup and Play lay boards out by.
 *   wo4k-build auth [<port>]
 *       The authoring studio: a page served on this machine for choosing
 *       textures to draw anew, each once for all its copies. See build_auth.c.
 *   wo4k-build sky [<port>]
 *       The studio opened at its sky page: how each track's sky picture goes
 *       round its sky, in the proportions chosen. See build_sky.c.
 *   wo4k-build upscale <assets/sd> <assets/hd> 2|4 [<assets/auth>]
 *       A set of neurally upscaled textures from the debanded ones, less
 *       those the authored folder has. See build_upscale.c.
 *   wo4k-build light-check <folder>
 *       A light folder (manifests, or a preset: lighting.yaml, lights.txt,
 *       materials.txt and light/) checked the way the game reads it, before
 *       it is installed or played. See core/wo_lightcheck.c.
 *
 * Outputs are written only when their content changes, so dependent targets
 * are not rebuilt needlessly. */
#include <stdio.h>
#include <string.h>

#include "core/wo_fs.h"
#include "core/wo_json.h"
#include "core/wo_lightcheck.h"
#include "core/wo_music.h"
#include "core/wo_sdtex.h"
#include "core/wo_win.h"
#include "tools/build_tool.h"

static bool write_if_changed(const char *path, const void *data, size_t len, WoError *error) {
    WoBuf existing = {0};
    bool same = wo_is_file(path) && wo_read_file(path, len + 1, &existing, NULL) &&
                existing.len == len && memcmp(existing.data, data, len) == 0;
    wo_buf_free(&existing);
    return same || wo_write_file_atomic(path, data, len, error);
}

static bool name_ok(const char *text, const char *suffix) {
    size_t len = strlen(text);
    size_t suffix_len = strlen(suffix);
    if (len <= suffix_len || strcmp(text + len - suffix_len, suffix) != 0) {
        return false;
    }
    for (size_t i = 0; i < len - suffix_len; i++) {
        char c = text[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

static bool hd_catalog(const char *manifest_path, const char *output, WoError *error) {
    WoJson *catalog = NULL;
    if (!wo_read_json(manifest_path, 16u << 20, &catalog, error)) {
        return false;
    }
    WoBuf text = {0};
    bool ok = wo_buf_append_str(&text, "/* Generated from manifests/hd-textures.json. */\n"
                                       "typedef struct HdAlias {const WCHAR *png;const char "
                                       "*native;UINT page;} HdAlias;\n"
                                       "static const HdAlias hd_aliases[]={\n",
                                error);
    for (size_t i = 0; ok && i < wo_json_length(catalog); i++) {
        const WoJson *entry = wo_json_at(catalog, i);
        if (!wo_str_eq(wo_json_str(entry, "kind", ""), "atlas")) {
            continue;
        }
        const char *file = wo_json_str(entry, "file", "");
        const char *native = wo_json_str(entry, "native", "");
        int64_t page = wo_json_int(entry, "page", -1);
        if (!name_ok(file, ".png") || !name_ok(native, ".tga") || page < 0 || page > 255) {
            ok = wo_fail(error, WO_ERR_FORMAT, "Invalid HD texture catalog entry %zu.", i);
            break;
        }
        ok = wo_buf_printf(&text, error, "    {L\"%s\",\"%s\",%d},\n", file, native, (int)page);
    }
    ok = ok && wo_buf_append_str(&text, "};", error);
    ok = ok && write_if_changed(output, text.data, text.len, error);
    wo_buf_free(&text);
    wo_json_free(catalog);
    return ok;
}

static bool line_is_heading(const char *line, const char *version) {
    size_t len = strlen(version);
    if (strncmp(line, "## ", 3) != 0 || strncmp(line + 3, version, len) != 0) {
        return false;
    }
    const char *rest = line + 3 + len; /* "beta.2" must not match "beta.25" */
    return *rest == 0 || *rest == '\r' || *rest == '\n';
}

static bool release_notes(const char *changelog, const char *version, const char *output,
                          WoError *error) {
    char *text = NULL;
    if (!wo_read_text(changelog, 1u << 20, &text, error)) {
        return false;
    }
    const char *start = NULL;
    const char *end = NULL;
    for (const char *line = text; *line && !end;) {
        const char *next = strchr(line, '\n');
        next = next ? next + 1 : line + strlen(line);
        if (start && strncmp(line, "## ", 3) == 0) {
            end = line;
        } else if (!start && line_is_heading(line, version)) {
            start = next;
        }
        line = next;
    }
    if (start && !end) {
        end = start + strlen(start);
    }
    while (start && start < end && (*start == '\r' || *start == '\n')) {
        start++;
    }
    while (start && end > start && (end[-1] == '\r' || end[-1] == '\n' || end[-1] == ' ')) {
        end--;
    }
    bool ok = start && end > start;
    if (!ok) {
        wo_fail(error, WO_ERR_NOT_FOUND, "%s has no \"## %s\" section.", changelog, version);
    }
    WoBuf notes = {0};
    ok = ok && wo_buf_append(&notes, start, (size_t)(end - start), error) &&
         wo_buf_append_str(&notes, "\r\n", error) && write_if_changed(output, notes.data, notes.len, error);
    wo_buf_free(&notes);
    wo_free(text);
    return ok;
}

static void light_check_line(void *context, bool problem, const char *text) {
    (void)context;
    printf("%s %s\n", problem ? "PROBLEM" : "  ok   ", text);
}

static bool light_check(const char *folder, WoError *error) {
    size_t problems = wo_light_check(folder, light_check_line, NULL);
    if (problems != 0) {
        return wo_fail(error, WO_ERR_FORMAT, "%zu problem%s in %s.", problems, problems == 1 ? "" : "s", folder);
    }
    printf("%s is ready.\n", folder);
    return true;
}

int wmain(int argc, wchar_t **argv);

int wmain(int argc, wchar_t **argv) {
    char *args[8] = {0};
    for (int i = 1; i < argc && i < 8; i++) {
        args[i] = wo_utf8(argv[i], NULL);
    }
    WoError error = {0};
    bool ok;
    if (argc == 4 && wo_str_eq(args[1], "icon")) {
        WoBuf ico = {0};
        ok = build_icon(args[2], &ico, &error) && write_if_changed(args[3], ico.data, ico.len, &error);
        wo_buf_free(&ico);
    } else if (argc == 4 && wo_str_eq(args[1], "hd-catalog")) {
        ok = hd_catalog(args[2], args[3], &error);
    } else if (argc == 4 && wo_str_eq(args[1], "fetch")) {
        ok = build_fetch(args[2], args[3], &error);
    } else if (argc == 2 && wo_str_eq(args[1], "manifests")) {
        ok = build_manifests(&error);
    } else if (argc == 3 && wo_str_eq(args[1], "sign-input")) {
        ok = build_sign_input(args[2], &error);
    } else if ((argc == 4 || argc == 5) && wo_str_eq(args[1], "package")) {
        ok = build_package(args[2], args[3], argc == 5 ? args[4] : NULL, &error);
    } else if (argc == 5 && wo_str_eq(args[1], "release-notes")) {
        ok = release_notes(args[2], args[3], args[4], &error);
    } else if (argc == 4 && wo_str_eq(args[1], "export-textures")) {
        ok = wo_sd_extract(args[2], args[3], &error) && wo_sd_export_png(args[3], &error);
    } else if (argc == 4 && wo_str_eq(args[1], "billboard-layout")) {
        ok = build_billboard_layout(args[2], args[3], &error);
    } else if ((argc == 4 || argc == 5) && wo_str_eq(args[1], "billboards")) {
        ok = build_billboards(args[2], args[3], argc == 5 ? args[4] : NULL, &error);
    } else if ((argc == 2 || argc == 3) && wo_str_eq(args[1], "auth")) {
        ok = build_auth(argc == 3 ? args[2] : NULL, false, &error);
    } else if ((argc == 2 || argc == 3) && wo_str_eq(args[1], "sky")) {
        ok = build_auth(argc == 3 ? args[2] : NULL, true, &error);
    } else if ((argc == 5 || argc == 6) && wo_str_eq(args[1], "upscale")) {
        ok = build_upscale(args[2], args[3], args[4], argc == 6 ? args[5] : NULL, &error);
    } else if (argc == 5 && wo_str_eq(args[1], "extract-music") &&
               (wo_str_eq(args[4], "pc") || wo_str_eq(args[4], "psx"))) {
        bool extracted = false;
        WoMusicBank bank = wo_str_eq(args[4], "pc") ? WO_MUSIC_PC : WO_MUSIC_PSX;
        ok = wo_music_extract(args[2], args[3], bank, false, &extracted, &error);
    } else if (argc == 3 && wo_str_eq(args[1], "light-check")) {
        ok = light_check(args[2], &error);
    } else {
        fprintf(stderr, "usage: wo4k-build icon <in.png> <out.ico>\n"
                        "       wo4k-build hd-catalog <hd-textures.json> <out.h>\n"
                        "       wo4k-build fetch <dependencies.json> <deps folder>\n"
                        "       wo4k-build manifests\n"
                        "       wo4k-build sign-input <folder>\n"
                        "       wo4k-build package <version> <dist> [<signed folder>]\n"
                        "       wo4k-build release-notes <CHANGELOG.md> <version> <output>\n"
                        "       wo4k-build export-textures <game folder> <output folder>\n"
                        "       wo4k-build extract-music <source> <output folder> pc|psx\n"
                        "       wo4k-build billboards <wobble> <output folder> [<assets>]\n"
                        "       wo4k-build billboard-layout <export.json> <manifests/billboard-layout.json>\n"
                        "       wo4k-build auth [<port>]\n"
                        "       wo4k-build sky [<port>]\n"
                        "       wo4k-build upscale <originals> <assets/hd> 2|4 [<assets/auth>]\n"
                        "       wo4k-build light-check <folder>\n");
        ok = false;
        wo_fail(&error, WO_ERR_FORMAT, "Invalid arguments.");
    }
    if (!ok) {
        fprintf(stderr, "wo4k-build: %s\n", error.message);
    }
    for (int i = 0; i < 8; i++) {
        wo_free(args[i]);
    }
    return ok ? 0 : 1;
}
