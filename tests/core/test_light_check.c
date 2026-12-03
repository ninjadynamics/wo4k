/* wo4k-build light-check (core/wo_lightcheck.c): the shipped light and every preset kept in
 * tools/light-bake pass; a small made-up folder fails in each way the game would quietly not
 * show what it means. */
#include <stdio.h>
#include <string.h>

#include "core/wo_fs.h"
#include "core/wo_lightcheck.h"
#include "core/wo_png.h"
#include "wo_test.h"

static void show(void *context, bool problem, const char *text) {
    (void)context;
    if (problem) {
        printf("    %s\n", text);
    }
}

static size_t problems(const char *folder) {
    return wo_light_check(folder, show, NULL);
}

static void test_shipped_light(void) {
    CHECK(problems("manifests") == 0);
}

static void test_kept_presets(void) {
    static const char *const presets[] = {
        "tools/light-bake/talons/presets/A", "tools/light-bake/talons/presets/B",
        "tools/light-bake/talons/presets/C", "tools/light-bake/talons/presets/Z",
        "tools/light-bake/talons/trial-furnace"};
    for (size_t i = 0; i < sizeof(presets) / sizeof(presets[0]); i++) {
        CHECK(problems(presets[i]) == 0);
    }
}

/* --- A made-up folder: one track baked offline on an 8x8 page ------------------------------ */

static void put(const char *dir, const char *name, const void *data, size_t len) {
    WoError error;
    char *path = wo_path_join(dir, name, &error);
    CHECK_OK(path != NULL && wo_write_file(path, data, len, &error), &error);
    wo_free(path);
}

static void put_text(const char *dir, const char *name, const char *text) {
    put(dir, name, text, strlen(text));
}

static void put_png(const char *dir, const char *name, uint32_t wide, uint32_t high) {
    WoError error;
    WoImage image = {wide, high, wo_alloc((size_t)wide * high * 4u, NULL)};
    char *path = wo_path_join(dir, name, &error);
    CHECK_OK(image.pixels != NULL && path != NULL && wo_png_write(path, &image, WO_PIXELS_BGRA, &error), &error);
    wo_free(path);
    wo_image_free(&image);
}

/* A .light of one patch (at x, y, w x h on an 8x8 page) and no lamps; cut bytes off its end. */
static void put_light(const char *dir, uint32_t x, uint32_t w, size_t cut) {
    uint8_t data[60 + 40] = {0};
    wo_put_le32(data, 0x334c4f57u);
    wo_put_le32(data + 4, 1);  /* patches */
    wo_put_le32(data + 16, 8); /* wide */
    wo_put_le32(data + 20, 8); /* high */
    uint8_t *patch = data + 60;
    wo_put_le16(patch + 30, (uint16_t)x);
    wo_put_le16(patch + 32, 0);
    patch[34] = (uint8_t)w;
    patch[35] = 4;
    patch[36] = 4; /* corners */
    patch[37] = 1; /* road */
    put(dir, "light/nrace01.light", data, sizeof(data) - cut);
}

static const char *made_up(const char *name) {
    const char *dir = wo_test_dir(name);
    if (dir == NULL) {
        return NULL;
    }
    put_text(dir, "lighting.yaml", "defaults:\n  exposure: 1.0\n\ntracks:\n  talons_reach:\n    shadows: 65\n");
    put_text(dir, "lights.txt", "# test\n\n[nrace01] talons_reach\nbaked 1\nfixed 1\n");
    put_text(dir, "materials.txt", "# none\n");
    put_light(dir, 0, 4, 0);
    put_png(dir, "light/nrace01.png", 8, 8);
    return dir;
}

static void test_made_up_folder_passes(void) {
    const char *dir = made_up("light-check-good");
    CHECK(dir != NULL && problems(dir) == 0);
}

static void test_each_fault_is_found(void) {
    const char *dir;
    if ((dir = made_up("light-check-crlf")) != NULL) {
        put_text(dir, "lights.txt", "[nrace01] talons_reach\r\nbaked 1\r\n");
        CHECK(problems(dir) == 1);
    }
    if ((dir = made_up("light-check-materials")) != NULL) {
        char *path = wo_path_join(dir, "materials.txt", NULL);
        CHECK(path != NULL && wo_delete_file(path, NULL));
        wo_free(path);
        CHECK(problems(dir) == 1);
    }
    if ((dir = made_up("light-check-png-size")) != NULL) {
        put_png(dir, "light/nrace01.png", 8, 4);
        CHECK(problems(dir) == 1);
    }
    if ((dir = made_up("light-check-truncated")) != NULL) {
        put_light(dir, 0, 4, 1);
        CHECK(problems(dir) == 1);
    }
    if ((dir = made_up("light-check-patch")) != NULL) {
        put_light(dir, 6, 4, 0); /* x + w = 10 > 8 */
        CHECK(problems(dir) == 1);
    }
    if ((dir = made_up("light-check-baked-missing")) != NULL) {
        char *path = wo_path_join(dir, "light/nrace01.light", NULL);
        CHECK(path != NULL && wo_delete_file(path, NULL));
        wo_free(path);
        CHECK(problems(dir) == 1);
    }
    if ((dir = made_up("light-check-yaml-size")) != NULL) {
        static char big[65537];
        memset(big, '#', sizeof(big));
        put(dir, "lighting.yaml", big, sizeof(big));
        CHECK(problems(dir) == 1);
    }
    if ((dir = made_up("light-check-yaml-tracks")) != NULL) {
        put_text(dir, "lighting.yaml", "defaults:\n  exposure: 1.0\n");
        CHECK(problems(dir) == 1);
    }
    if ((dir = made_up("light-check-section")) != NULL) {
        put_text(dir, "lights.txt", "[nrace01] talons_reach\nbaked 1\n[nrace09] none\nfixed 1\n");
        CHECK(problems(dir) == 1);
    }
    if ((dir = made_up("light-check-stale-over")) != NULL) {
        put_text(dir, "lights.txt", "[nrace01] talons_reach\nfixed 1\n"); /* not baked: -over.png unused */
        put_png(dir, "light/nrace01-over.png", 4, 4);
        CHECK(problems(dir) == 0);
        put_text(dir, "lights.txt", "[nrace01] talons_reach\nbaked 1\n"); /* baked: now it would be left out */
        CHECK(problems(dir) == 1);
    }
}

int main(void) {
    RUN(test_shipped_light);
    RUN(test_kept_presets);
    RUN(test_made_up_folder_passes);
    RUN(test_each_fault_is_found);
    return wo_test_finish();
}
