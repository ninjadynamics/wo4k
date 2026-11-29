/* End-to-end checks of runtime/wo4k-video.exe, run from the repository root.
 *
 * Always: command-line errors and a missing movie (neither opens a window).
 * With movie files: a --probe run of every movie file found, MP4 priority
 * over the MPG, the broken-MP4 fallback to the original, and the three early
 * exits a test can drive: the inherited skip event, a controller button in
 * the shared block and the game process ending. Each probe opens a muted,
 * non-activating 640x480 window for about half a second.
 *
 * Movie files are not part of the repository. They are taken from the
 * folder named by WO4K_TEST_MOVIES, else wobble\movies; without any, the
 * playback cases are skipped. Logs and fixtures go to
 * build\test-work\video-probe. */
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "common/wo_video_frames.h"
#include "video/video_core.h"

#define WORK_DIR L"build\\test-work\\video-probe"
#define PLAYER_PATH L"runtime\\wo4k-video.exe"
#define RUN_TIMEOUT_MS 60000
#define LOG_TEXT_SIZE 16384

static int failures;
static wchar_t player[VIDEO_PATH_CAPACITY];

#define CHECK(expression, message) \
    do { \
        if (!(expression)) { \
            fprintf(stderr, "FAIL: %s (%s:%d: %s)\n", message, __FILE__, \
                __LINE__, #expression); \
            ++failures; \
        } \
    } while (0)

typedef struct Fixture {
    wchar_t root[VIDEO_PATH_CAPACITY];
    wchar_t game[VIDEO_PATH_CAPACITY];
    wchar_t movies[VIDEO_PATH_CAPACITY];
    wchar_t assets[VIDEO_PATH_CAPACITY];
    wchar_t videos[VIDEO_PATH_CAPACITY];
    wchar_t logs[VIDEO_PATH_CAPACITY];
} Fixture;

static bool make_directory(const wchar_t *path)
{
    return CreateDirectoryW(path, NULL) ||
        GetLastError() == ERROR_ALREADY_EXISTS;
}

/* Deletes the files (not subdirectories) directly inside directory. */
static void clear_files(const wchar_t *directory)
{
    wchar_t pattern[VIDEO_PATH_CAPACITY];
    wchar_t path[VIDEO_PATH_CAPACITY];
    WIN32_FIND_DATAW found;
    if (!video_join(pattern, VIDEO_PATH_CAPACITY, directory, L"*")) {
        return;
    }
    HANDLE search = FindFirstFileW(pattern, &found);
    if (search == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 &&
            video_join(path, VIDEO_PATH_CAPACITY, directory, found.cFileName)) {
            DeleteFileW(path);
        }
    } while (FindNextFileW(search, &found));
    FindClose(search);
}

static bool full_path(const wchar_t *path, wchar_t *out)
{
    DWORD length = GetFullPathNameW(path, VIDEO_PATH_CAPACITY, out, NULL);
    return length > 0 && length < VIDEO_PATH_CAPACITY;
}

/* <work>\<name>\{game\movies, assets\video, logs}, emptied. */
static bool fixture_create(Fixture *fixture, const wchar_t *name)
{
    wchar_t relative[VIDEO_PATH_CAPACITY];
    if (!video_join(relative, VIDEO_PATH_CAPACITY, WORK_DIR, name) ||
        !full_path(relative, fixture->root) ||
        !video_join(fixture->game, VIDEO_PATH_CAPACITY, fixture->root,
            L"game") ||
        !video_join(fixture->movies, VIDEO_PATH_CAPACITY, fixture->game,
            L"movies") ||
        !video_join(fixture->assets, VIDEO_PATH_CAPACITY, fixture->root,
            L"assets") ||
        !video_join(fixture->videos, VIDEO_PATH_CAPACITY, fixture->assets,
            L"video") ||
        !video_join(fixture->logs, VIDEO_PATH_CAPACITY, fixture->root,
            L"logs")) {
        return false;
    }
    if (!make_directory(fixture->root) || !make_directory(fixture->game) ||
        !make_directory(fixture->movies) || !make_directory(fixture->assets) ||
        !make_directory(fixture->videos) || !make_directory(fixture->logs)) {
        return false;
    }
    clear_files(fixture->movies);
    clear_files(fixture->videos);
    clear_files(fixture->logs);
    return true;
}

/* A copy into game\movies (originals) or assets\video (overrides). */
static bool fixture_add_to(const wchar_t *directory, const wchar_t *source,
    const wchar_t *name)
{
    wchar_t target[VIDEO_PATH_CAPACITY];
    if (!video_join(target, VIDEO_PATH_CAPACITY, directory, name)) {
        return false;
    }
    return CopyFileW(source, target, TRUE) != 0;
}

static bool fixture_add(const Fixture *fixture, const wchar_t *source,
    const wchar_t *name)
{
    return fixture_add_to(video_has_extension(name, L".mp4") ?
        fixture->videos : fixture->movies, source, name);
}

static bool fixture_write_to(const wchar_t *directory, const wchar_t *name,
    const char *text)
{
    wchar_t target[VIDEO_PATH_CAPACITY];
    if (!video_join(target, VIDEO_PATH_CAPACITY, directory, name)) {
        return false;
    }
    HANDLE file = CreateFileW(target, GENERIC_WRITE, 0, NULL, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    DWORD length = (DWORD)strlen(text);
    bool ok = WriteFile(file, text, length, &written, NULL) && written == length;
    CloseHandle(file);
    return ok;
}

static bool fixture_write(const Fixture *fixture, const wchar_t *name,
    const char *text)
{
    return fixture_write_to(video_has_extension(name, L".mp4") ?
        fixture->videos : fixture->movies, name, text);
}

/* Reads a log into text (always terminated); false when it cannot. */
static bool read_log(const Fixture *fixture, const wchar_t *name, char *text,
    size_t size)
{
    wchar_t path[VIDEO_PATH_CAPACITY];
    text[0] = '\0';
    if (!video_join(path, VIDEO_PATH_CAPACITY, fixture->logs, name)) {
        return false;
    }
    HANDLE file = CreateFileW(path, GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD read = 0;
    bool ok = ReadFile(file, text, (DWORD)(size - 1), &read, NULL) != 0;
    CloseHandle(file);
    text[ok ? read : 0] = '\0';
    return ok;
}

static bool movie_log(const Fixture *fixture, const wchar_t *movie, char *text)
{
    wchar_t name[32];
    if (swprintf(name, 32, L"video-%ls.log", movie) < 0) {
        return false;
    }
    return read_log(fixture, name, text, LOG_TEXT_SIZE);
}

typedef struct Launch {
    PROCESS_INFORMATION process;
    bool started;
} Launch;

/* Starts the player; the count handles in inherit are the only ones it
 * gets. */
static bool launch_with(Launch *run, const wchar_t *arguments,
    HANDLE *inherit, DWORD count)
{
    wchar_t command[4 * VIDEO_PATH_CAPACITY];
    STARTUPINFOEXW startup;
    SIZE_T size = 0;
    BOOL inherits = FALSE;
    DWORD flags = 0;
    memset(run, 0, sizeof(*run));
    memset(&startup, 0, sizeof(startup));
    startup.StartupInfo.cb = sizeof(startup.StartupInfo);
    int written = swprintf(command, 4 * VIDEO_PATH_CAPACITY, L"\"%ls\" %ls",
        player, arguments);
    if (written < 0) {
        return false;
    }
    if (count > 0) {
        InitializeProcThreadAttributeList(NULL, 1, 0, &size);
        startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, size);
        if (startup.lpAttributeList == NULL ||
            !InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0,
                &size)) {
            HeapFree(GetProcessHeap(), 0, startup.lpAttributeList);
            return false;
        }
        if (!UpdateProcThreadAttribute(startup.lpAttributeList, 0,
                PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit,
                count * sizeof(*inherit), NULL, NULL)) {
            DeleteProcThreadAttributeList(startup.lpAttributeList);
            HeapFree(GetProcessHeap(), 0, startup.lpAttributeList);
            return false;
        }
        startup.StartupInfo.cb = sizeof(startup);
        inherits = TRUE;
        flags = EXTENDED_STARTUPINFO_PRESENT;
    }
    run->started = CreateProcessW(player, command, NULL, NULL, inherits, flags,
        NULL, NULL, &startup.StartupInfo, &run->process) != 0;
    if (startup.lpAttributeList != NULL) {
        DeleteProcThreadAttributeList(startup.lpAttributeList);
        HeapFree(GetProcessHeap(), 0, startup.lpAttributeList);
    }
    return run->started;
}

/* Starts the player; inherit, when not NULL, is the only handle it gets. */
static bool launch(Launch *run, const wchar_t *arguments, HANDLE inherit)
{
    return launch_with(run, arguments, &inherit, inherit != NULL ? 1 : 0);
}

/* Waits for the player; a hung player is terminated and reported. */
static DWORD finish(Launch *run)
{
    DWORD code = 0xffffffffu;
    if (!run->started) {
        return code;
    }
    if (WaitForSingleObject(run->process.hProcess, RUN_TIMEOUT_MS) !=
        WAIT_OBJECT_0) {
        TerminateProcess(run->process.hProcess, 0xdead);
        WaitForSingleObject(run->process.hProcess, 5000);
        fprintf(stderr, "FAIL: the player did not exit within %d s\n",
            RUN_TIMEOUT_MS / 1000);
        ++failures;
    }
    GetExitCodeProcess(run->process.hProcess, &code);
    CloseHandle(run->process.hThread);
    CloseHandle(run->process.hProcess);
    run->started = false;
    return code;
}

static DWORD run_player(const wchar_t *arguments, HANDLE inherit)
{
    Launch run;
    if (!launch(&run, arguments, inherit)) {
        fprintf(stderr, "FAIL: cannot start %ls\n", player);
        ++failures;
        return 0xffffffffu;
    }
    return finish(&run);
}

static bool probe_arguments(wchar_t *out, size_t size, const Fixture *fixture,
    const wchar_t *movie, const wchar_t *extra)
{
    int written = swprintf(out, size, L"--game-root \"%ls\" --movie %ls --probe%ls",
        fixture->game, movie, extra);
    return written > 0 && (size_t)written < size;
}

static void test_usage(void)
{
    Fixture fixture;
    wchar_t arguments[2 * VIDEO_PATH_CAPACITY];
    char text[LOG_TEXT_SIZE];
    CHECK(run_player(L"", NULL) == VIDEO_EXIT_USAGE, "no arguments");
    CHECK(run_player(L"--movie intro", NULL) == VIDEO_EXIT_USAGE,
        "missing --game-root");
    if (!fixture_create(&fixture, L"usage")) {
        CHECK(false, "cannot create the usage fixture");
        return;
    }
    CHECK(swprintf(arguments, 2 * VIDEO_PATH_CAPACITY,
        L"--game-root \"%ls\" --movie outro", fixture.game) > 0, "arguments");
    CHECK(run_player(arguments, NULL) == VIDEO_EXIT_USAGE, "unknown movie");
    CHECK(read_log(&fixture, L"video-error.log", text, sizeof(text)) &&
        strstr(text, "invalid command line: unknown --movie") != NULL &&
        strstr(text, "mod_version=") != NULL,
        "a command-line error is recorded in video-error.log");
    printf("PASS: invalid command lines exit 2 and are recorded.\n");
}

static void test_missing(void)
{
    Fixture fixture;
    wchar_t arguments[2 * VIDEO_PATH_CAPACITY];
    char text[LOG_TEXT_SIZE];
    if (!fixture_create(&fixture, L"missing") ||
        !probe_arguments(arguments, 2 * VIDEO_PATH_CAPACITY, &fixture,
            L"xtro3", L"")) {
        CHECK(false, "cannot create the missing-movie fixture");
        return;
    }
    CHECK(run_player(arguments, NULL) == VIDEO_EXIT_UNAVAILABLE,
        "a missing movie exits 3");
    CHECK(movie_log(&fixture, L"xtro3", text) &&
        strstr(text, "\"event\":\"video_requested\"") != NULL &&
        strstr(text, "\"file\":null") != NULL &&
        strstr(text, "\"event\":\"video_unavailable\"") != NULL &&
        strstr(text, "video_opened") == NULL,
        "a missing movie logs video_unavailable without opening anything");
    printf("PASS: a missing movie exits 3 without playback.\n");
}

typedef struct Source {
    wchar_t movies_dir[VIDEO_PATH_CAPACITY];
    wchar_t videos_dir[VIDEO_PATH_CAPACITY];
    unsigned found;
} Source;

static bool source_file(const Source *source, const wchar_t *name,
    wchar_t *out)
{
    const wchar_t *dirs[2] = {
        video_has_extension(name, L".mp4") ? source->videos_dir : source->movies_dir,
        video_has_extension(name, L".mp4") ? source->movies_dir : source->videos_dir
    };
    for (int i = 0; i < 2; ++i) {
        if (dirs[i][0] == L'\0' ||
            !video_join(out, VIDEO_PATH_CAPACITY, dirs[i], name)) {
            continue;
        }
        DWORD attributes = GetFileAttributesW(out);
        if (attributes != INVALID_FILE_ATTRIBUTES &&
            (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            return true;
        }
    }
    return false;
}

/* A probe of fixture/movie: exit 0, and the log shows a passed probe of
 * the expected file. */
static bool probe_passes_extra(const Fixture *fixture, const wchar_t *movie,
    const wchar_t *extra, const wchar_t *expected_file, char *text)
{
    wchar_t arguments[2 * VIDEO_PATH_CAPACITY];
    char file_field[96];
    if (!probe_arguments(arguments, 2 * VIDEO_PATH_CAPACITY, fixture, movie,
            extra)) {
        return false;
    }
    DWORD code = run_player(arguments, NULL);
    if (!movie_log(fixture, movie, text)) {
        fprintf(stderr, "  no log for %ls (exit %lu)\n", movie,
            (unsigned long)code);
        return false;
    }
    int written = snprintf(file_field, sizeof(file_field), "\"file\":\"%ls\"",
        expected_file);
    bool ok = code == VIDEO_EXIT_OK && written > 0 &&
        (size_t)written < sizeof(file_field) &&
        strstr(text, file_field) != NULL &&
        strstr(text, "\"event\":\"video_opened\"") != NULL &&
        strstr(text, "\"result\":\"probe passed\"") != NULL &&
        strstr(text, "\"player_activated\":true") == NULL;
    if (!ok) {
        fprintf(stderr, "  exit %lu, log:\n%s\n", (unsigned long)code, text);
    }
    return ok;
}

static bool probe_passes(const Fixture *fixture, const wchar_t *movie,
    const wchar_t *expected_file, char *text)
{
    return probe_passes_extra(fixture, movie, L"", expected_file, text);
}

typedef struct ProbeEntry {
    const wchar_t *movie;
    const wchar_t *file;
    const wchar_t *extra;
} ProbeEntry;

static const ProbeEntry probe_entries[] = {
    { L"intro", L"fluke.mp4",   L"" },
    { L"intro", L"intro.mp4",   L" --intro Upscaled" },
    { L"intro", L"WXLINTR.MPG", L"" },
    { L"xtro1", L"XTRO1.mp4",   L"" },
    { L"xtro1", L"XTRO1.MPG",   L"" },
    { L"xtro2", L"XTRO2.mp4",   L"" },
    { L"xtro2", L"XTRO2.MPG",   L"" },
    { L"xtro3", L"XTRO3.mp4",   L"" },
    { L"xtro3", L"XTRO3.MPG",   L"" },
    { L"xtro4", L"XTRO4.mp4",   L"" },
    { L"xtro4", L"XTRO4.MPG",   L"" }
};

/* Every movie file the source has, each alone in its fixture. */
static unsigned test_each_file(Source *source)
{
    char text[LOG_TEXT_SIZE];
    unsigned played = 0;
    for (size_t i = 0; i < sizeof(probe_entries) / sizeof(probe_entries[0]); ++i) {
        wchar_t path[VIDEO_PATH_CAPACITY];
        Fixture fixture;
        if (!source_file(source, probe_entries[i].file, path)) {
            continue;
        }
        ++source->found;
        if (!fixture_create(&fixture, L"each") ||
            !fixture_add(&fixture, path, probe_entries[i].file)) {
            CHECK(false, "cannot prepare a playback fixture");
            continue;
        }
        bool passed = probe_passes_extra(&fixture, probe_entries[i].movie,
            probe_entries[i].extra, probe_entries[i].file, text);
        CHECK(passed, "probe playback of a movie file");
        if (passed) {
            const char *backend = strstr(text, "\"backend\":\"directshow\"") ?
                "DirectShow" : "Media Foundation";
            printf("PASS: %ls (%ls) decoded and advanced via %s.\n",
                probe_entries[i].movie, probe_entries[i].file, backend);
            ++played;
        }
    }
    return played;
}

/* With both the MP4 override in assets/video and the MPG in movies, the MP4 plays;
 * --intro Original plays the original MPG. */
static void test_priority(const Source *source)
{
    char text[LOG_TEXT_SIZE];
    wchar_t fluke[VIDEO_PATH_CAPACITY];
    wchar_t mpg[VIDEO_PATH_CAPACITY];
    Fixture fixture;
    if (source_file(source, L"fluke.mp4", fluke) &&
        source_file(source, L"WXLINTR.MPG", mpg)) {
        bool ready = fixture_create(&fixture, L"priority") &&
            fixture_add(&fixture, fluke, L"fluke.mp4") &&
            fixture_add(&fixture, mpg, L"WXLINTR.MPG");
        CHECK(ready, "cannot prepare the priority fixture");
        if (ready) {
            CHECK(probe_passes(&fixture, L"intro", L"fluke.mp4", text),
                "default Fluke intro prefers assets/video/fluke.mp4 over WXLINTR.MPG");
            CHECK(probe_passes_extra(&fixture, L"intro", L" --intro Original",
                    L"WXLINTR.MPG", text),
                "--intro Original plays wobble/movies/WXLINTR.MPG");
            printf("PASS: intro prefers assets/video/fluke.mp4 by default and "
                "WXLINTR.MPG for Original.\n");
        }
        return;
    }
    printf("SKIP: MP4 priority needs fluke.mp4 and WXLINTR.MPG.\n");
}

/* An unreadable override in assets/video falls back to the original MPG. */
static void test_broken_replacement(const Source *source)
{
    char text[LOG_TEXT_SIZE];
    wchar_t mpg[VIDEO_PATH_CAPACITY];
    Fixture fixture;
    if (!source_file(source, L"WXLINTR.MPG", mpg)) {
        printf("SKIP: the broken-MP4 fallback needs WXLINTR.MPG.\n");
        return;
    }
    bool ready = fixture_create(&fixture, L"broken") &&
        fixture_add(&fixture, mpg, L"WXLINTR.MPG") &&
        fixture_write(&fixture, L"fluke.mp4", "invalid media");
    CHECK(ready, "cannot prepare the broken-MP4 fixture");
    if (!ready) {
        return;
    }
    bool passed = probe_passes(&fixture, L"intro", L"WXLINTR.MPG", text);
    CHECK(passed && strstr(text, "\"file\":\"fluke.mp4\"") != NULL &&
        strstr(text, "\"event\":\"video_failed\"") != NULL &&
        strstr(text, "\"event\":\"video_original_fallback\"") != NULL,
        "a broken assets/video/fluke.mp4 falls back to WXLINTR.MPG");
    printf("PASS: a broken assets/video/fluke.mp4 falls back to the original MPG.\n");
}

/* The first movie file the source has, alone in a fixture. */
static bool any_movie(const Source *source, Fixture *fixture,
    const wchar_t *fixture_name, const wchar_t **movie)
{
    for (size_t i = 0; i < sizeof(probe_entries) / sizeof(probe_entries[0]); ++i) {
        wchar_t path[VIDEO_PATH_CAPACITY];
        if (probe_entries[i].extra[0] == L'\0' &&
            source_file(source, probe_entries[i].file, path)) {
            *movie = probe_entries[i].movie;
            return fixture_create(fixture, fixture_name) &&
                fixture_add(fixture, path, probe_entries[i].file);
        }
    }
    return false;
}

static bool skipped_with(const Fixture *fixture, const wchar_t *movie,
    DWORD code, const char *result)
{
    char text[LOG_TEXT_SIZE];
    char field[64];
    text[0] = '\0';
    int written = snprintf(field, sizeof(field), "\"result\":\"%s\"", result);
    bool ok = movie_log(fixture, movie, text) && written > 0 &&
        (size_t)written < sizeof(field) && strstr(text, field) != NULL &&
        code == VIDEO_EXIT_FAILED;
    if (!ok) {
        fprintf(stderr, "  exit %lu, log:\n%s\n", (unsigned long)code, text);
    }
    return ok;
}

/* The runtime's skip event, inherited through a handle list. */
static void test_skip_event(const Source *source)
{
    Fixture fixture;
    const wchar_t *movie = NULL;
    wchar_t arguments[2 * VIDEO_PATH_CAPACITY];
    wchar_t extra[48];
    SECURITY_ATTRIBUTES inherit = { sizeof(inherit), NULL, TRUE };
    if (!any_movie(source, &fixture, L"skip-event", &movie)) {
        CHECK(false, "cannot prepare the skip-event fixture");
        return;
    }
    HANDLE skip = CreateEventW(&inherit, TRUE, TRUE, NULL);
    CHECK(skip != NULL, "CreateEvent");
    if (skip == NULL) {
        return;
    }
    bool ready = swprintf(extra, 48, L" --skip-event %lu",
        (unsigned long)(ULONG_PTR)skip) > 0 &&
        probe_arguments(arguments, 2 * VIDEO_PATH_CAPACITY, &fixture, movie,
            extra);
    DWORD code = ready ? run_player(arguments, skip) : 0xffffffffu;
    CloseHandle(skip);
    /* Skipping ends the probe before it can pass. */
    CHECK(skipped_with(&fixture, movie, code, "skipped"),
        "the inherited skip event ends playback");
    printf("PASS: the inherited skip event ends playback.\n");
}

/* --frames: no window; each frame reaches Local\WO4KVideoFrames-<pid> at
 * its presentation time. Held open here, the section outlives the player. */
/* One file with --frames: the mapping appears with the first frame and
 * holds advancing frames when the probe ends. */
static void frames_pass(const Fixture *fixture, const wchar_t *movie,
    const wchar_t *file)
{
    wchar_t arguments[2 * VIDEO_PATH_CAPACITY];
    Launch run;
    if (!probe_arguments(arguments, 2 * VIDEO_PATH_CAPACITY, fixture, movie,
            L" --frames") || !launch(&run, arguments, NULL)) {
        CHECK(false, "cannot start the player with --frames");
        return;
    }
    wchar_t name[64];
    swprintf(name, 64, L"%ls%lu", WO_VIDEO_FRAMES_NAME,
        (unsigned long)run.process.dwProcessId);
    HANDLE mapping = NULL;
    ULONGLONG deadline = GetTickCount64() + 20000;
    while (mapping == NULL && GetTickCount64() < deadline &&
        WaitForSingleObject(run.process.hProcess, 1) == WAIT_TIMEOUT) {
        mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
    }
    const WoVideoFrames *frames = mapping != NULL ?
        MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0) : NULL;
    DWORD code = finish(&run);
    char text[LOG_TEXT_SIZE];
    bool logged = movie_log(fixture, movie, text) &&
        strstr(text, "\"frames\":true") != NULL &&
        strstr(text, "video_window_shown") == NULL;
    CHECK(frames != NULL, "the player publishes its frame mapping");
    if (frames != NULL) {
        LONG latest = frames->latest;
        CHECK(code == 0 && frames->magic == WO_VIDEO_FRAMES_MAGIC &&
            frames->header_size == WO_VIDEO_FRAMES_HEADER,
            "the frame header is complete");
        CHECK(frames->width > 0 && frames->height > 0 &&
            frames->stride >= frames->width * 4 &&
            frames->slot_size == frames->stride * frames->height,
            "the frame size is sane");
        CHECK(frames->frames >= 2 && latest >= 0 &&
            latest < WO_VIDEO_FRAMES_SLOTS &&
            !(frames->sequence[latest] & 1) &&
            frames->time_hns[latest] > 0,
            "frames are published at advancing presentation times");
        printf("INFO: --frames published %ld %lux%lu frames of %ls via %s.\n",
            (long)frames->frames, (unsigned long)frames->width,
            (unsigned long)frames->height, file,
            strstr(text, "\"backend\":\"directshow_frames\"") ? "DirectShow" :
            "Media Foundation");
        UnmapViewOfFile(frames);
    }
    if (mapping != NULL) {
        CloseHandle(mapping);
    }
    CHECK(logged, "--frames plays without a window and is logged");
}

/* Every movie file, each alone in its fixture: MP4 through Media
 * Foundation, the original MPEG-1 through DirectShow. */
static void test_frames(const Source *source)
{
    for (size_t i = 0; i < sizeof(probe_entries) / sizeof(probe_entries[0]); ++i) {
        wchar_t path[VIDEO_PATH_CAPACITY];
        Fixture fixture;
        if (probe_entries[i].extra[0] != L'\0' ||
            !source_file(source, probe_entries[i].file, path)) {
            continue;
        }
        if (!fixture_create(&fixture, L"frames") ||
            !fixture_add(&fixture, path, probe_entries[i].file)) {
            CHECK(false, "cannot prepare the frames fixture");
            continue;
        }
        frames_pass(&fixture, probe_entries[i].movie, probe_entries[i].file);
    }
    printf("PASS: --frames hands each frame to the game without a window.\n");
}

static bool wait_for_log(const Fixture *fixture, const wchar_t *movie,
    const char *needle, HANDLE process)
{
    char text[LOG_TEXT_SIZE];
    ULONGLONG deadline = GetTickCount64() + 20000;
    while (GetTickCount64() < deadline) {
        if (movie_log(fixture, movie, text) && strstr(text, needle) != NULL) {
            return true;
        }
        if (WaitForSingleObject(process, 2) == WAIT_OBJECT_0) {
            return false;
        }
    }
    return false;
}

/* A button press in Local\WO2097Input-<pid>, after the baseline sample. */
static void test_controller(const Source *source)
{
    Fixture fixture;
    const wchar_t *movie = NULL;
    wchar_t arguments[2 * VIDEO_PATH_CAPACITY];
    wchar_t extra[48];
    wchar_t name[64];
    DWORD pid = GetCurrentProcessId();
    if (!any_movie(source, &fixture, L"controller", &movie) ||
        swprintf(name, 64, L"Local\\WO2097Input-%lu", (unsigned long)pid) < 0 ||
        swprintf(extra, 48, L" --game-pid %lu", (unsigned long)pid) < 0 ||
        !probe_arguments(arguments, 2 * VIDEO_PATH_CAPACITY, &fixture, movie,
            extra)) {
        CHECK(false, "cannot prepare the controller fixture");
        return;
    }
    HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL,
        PAGE_READWRITE, 0, sizeof(ControllerWire), name);
    ControllerWire *wire = mapping == NULL ? NULL :
        MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(*wire));
    CHECK(wire != NULL, "cannot create the controller block");
    if (wire == NULL) {
        if (mapping != NULL) {
            CloseHandle(mapping);
        }
        return;
    }
    wire->magic = CONTROLLER_MAGIC;
    wire->connected = 1;
    wire->buttons = 1u << 6;
    InterlockedExchange(&wire->sequence, 2);
    Launch run;
    DWORD code = 0xffffffffu;
    if (launch(&run, arguments, NULL)) {
        /* The baseline (Start held) is sampled before video_opened. */
        bool opened = wait_for_log(&fixture, movie, "\"video_opened\"",
            run.process.hProcess);
        InterlockedIncrement(&wire->sequence);
        wire->buttons = (1u << 6) | 1u;
        InterlockedIncrement(&wire->sequence);
        CHECK(opened, "the player opened the movie");
        code = finish(&run);
    }
    UnmapViewOfFile(wire);
    CloseHandle(mapping);
    CHECK(skipped_with(&fixture, movie, code, "skipped"),
        "a newly pressed controller button ends playback");
    printf("PASS: a new controller button press ends playback; a held one "
        "does not.\n");
}

/* Prepared mode: the player opens and cues the movie, then waits; nothing
 * plays until the start event. With skip signalled instead it ends without
 * playing ("not needed"). */
static void test_prepared(const Source *source, bool start)
{
    Fixture fixture;
    const wchar_t *movie = NULL;
    wchar_t arguments[2 * VIDEO_PATH_CAPACITY];
    wchar_t extra[160];
    SECURITY_ATTRIBUTES inherit = { sizeof(inherit), NULL, TRUE };
    if (!any_movie(source, &fixture, start ? L"prepared" : L"prepared-skip",
            &movie)) {
        CHECK(false, "cannot prepare the prepared-mode fixture");
        return;
    }
    HANDLE events[3];
    for (int i = 0; i < 3; ++i) {
        events[i] = CreateEventW(&inherit, TRUE, FALSE, NULL);
    }
    bool ready = events[0] != NULL && events[1] != NULL && events[2] != NULL &&
        swprintf(extra, 160, L" --start-event %lu --stage-event %lu --skip-event %lu",
            (unsigned long)(ULONG_PTR)events[0], (unsigned long)(ULONG_PTR)events[1],
            (unsigned long)(ULONG_PTR)events[2]) > 0 &&
        probe_arguments(arguments, 2 * VIDEO_PATH_CAPACITY, &fixture, movie,
            extra);
    CHECK(ready, "cannot prepare the prepared-mode arguments");
    Launch run;
    DWORD code = 0xffffffffu;
    char text[LOG_TEXT_SIZE];
    text[0] = '\0';
    if (ready && launch_with(&run, arguments, events, 3)) {
        bool cued = wait_for_log(&fixture, movie, "\"video_cued\"",
            run.process.hProcess);
        CHECK(cued, "the prepared player cues the movie");
        /* Still waiting a moment later, without playing. */
        CHECK(WaitForSingleObject(run.process.hProcess, 300) == WAIT_TIMEOUT,
            "the prepared player waits for its start event");
        CHECK(movie_log(&fixture, movie, text) &&
            strstr(text, "\"video_play_requested\"") == NULL,
            "nothing plays before the start event");
        if (start) {
            SetEvent(events[1]);
            CHECK(wait_for_log(&fixture, movie, "\"video_window_staged\"",
                run.process.hProcess), "the stage event stages the window");
            SetEvent(events[0]);
        } else {
            SetEvent(events[2]);
        }
        code = finish(&run);
    }
    for (int i = 0; i < 3; ++i) {
        if (events[i] != NULL) {
            CloseHandle(events[i]);
        }
    }
    if (start) {
        bool ok = code == VIDEO_EXIT_OK && movie_log(&fixture, movie, text);
        const char *ready_ev = ok ? strstr(text, "\"video_ready\"") : NULL;
        const char *cued_ev = ok ? strstr(text, "\"video_cued\"") : NULL;
        const char *clock_ev = ok ? strstr(text, "\"video_clock_moving\"") : NULL;
        const char *shown_ev = ok ? strstr(text, "\"video_window_shown\"") : NULL;
        CHECK(ok && strstr(text, "\"video_start_received\"") != NULL &&
            shown_ev != NULL,
            "the start event plays the prepared movie");
        CHECK(ready_ev != NULL && cued_ev != NULL && ready_ev < cued_ev,
            "prepared preroll completes after video_ready before video_cued");
        CHECK(clock_ev != NULL && shown_ev != NULL && clock_ev < shown_ev,
            "prepared window reveals only after video_clock_moving");
        printf("PASS: a prepared player waits, stages and plays on its start "
            "event.\n");
    } else {
        CHECK(skipped_with(&fixture, movie, code, "not needed"),
            "a waiting player ends on the skip event without playing");
        printf("PASS: a waiting prepared player ends on the skip event.\n");
    }
}

/* The player stops when the game process is gone. */
static void test_game_exit(const Source *source)
{
    Fixture fixture;
    const wchar_t *movie = NULL;
    wchar_t arguments[2 * VIDEO_PATH_CAPACITY];
    wchar_t extra[48];
    wchar_t shell[MAX_PATH];
    wchar_t command[] = L"cmd.exe /d /c exit 0";
    STARTUPINFOW startup;
    PROCESS_INFORMATION game;
    UINT length = GetSystemDirectoryW(shell, MAX_PATH);
    if (!any_movie(source, &fixture, L"game-exit", &movie) || length == 0 ||
        length >= MAX_PATH || !video_append(shell, MAX_PATH, L"\\cmd.exe")) {
        CHECK(false, "cannot prepare the game-exit fixture");
        return;
    }
    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    if (!CreateProcessW(shell, command, NULL, NULL, FALSE, CREATE_NO_WINDOW,
            NULL, NULL, &startup, &game)) {
        CHECK(false, "cannot start a stand-in game process");
        return;
    }
    /* Holding the handle keeps the exited process's id from being reused. */
    WaitForSingleObject(game.hProcess, 10000);
    bool ready = swprintf(extra, 48, L" --game-pid %lu",
        (unsigned long)game.dwProcessId) > 0 &&
        probe_arguments(arguments, 2 * VIDEO_PATH_CAPACITY, &fixture, movie,
            extra);
    DWORD code = ready ? run_player(arguments, NULL) : 0xffffffffu;
    CloseHandle(game.hThread);
    CloseHandle(game.hProcess);
    CHECK(skipped_with(&fixture, movie, code, "game exited"),
        "the player stops when the game exits");
    printf("PASS: the player stops when the game process exits.\n");
}

static bool find_source(Source *source)
{
    wchar_t configured[VIDEO_PATH_CAPACITY];
    DWORD length = GetEnvironmentVariableW(L"WO4K_TEST_MOVIES", configured,
        VIDEO_PATH_CAPACITY);
    source->found = 0;
    if (length > 0 && length < VIDEO_PATH_CAPACITY) {
        return full_path(configured, source->movies_dir) &&
            video_copy(source->videos_dir, VIDEO_PATH_CAPACITY, source->movies_dir);
    }
    return full_path(L"wobble\\movies", source->movies_dir) &&
        full_path(L"assets\\video", source->videos_dir);
}

int main(void)
{
    Source source;
    if (!full_path(PLAYER_PATH, player) ||
        GetFileAttributesW(player) == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "FAIL: %ls is missing; build it first.\n", PLAYER_PATH);
        return 1;
    }
    if (!make_directory(L"build") || !make_directory(L"build\\test-work") ||
        !make_directory(WORK_DIR)) {
        fprintf(stderr, "FAIL: cannot create %ls\n", WORK_DIR);
        return 1;
    }
    test_usage();
    test_missing();
    if (!find_source(&source)) {
        fprintf(stderr, "FAIL: invalid movie folder\n");
        return 1;
    }
    unsigned played = test_each_file(&source);
    if (source.found == 0) {
        printf("SKIP: no movie files in %ls (set WO4K_TEST_MOVIES); playback "
            "probes skipped.\n", source.movies_dir);
    } else {
        CHECK(played == source.found, "every movie file plays");
        test_priority(&source);
        test_broken_replacement(&source);
        test_skip_event(&source);
        test_frames(&source);
        test_controller(&source);
        test_game_exit(&source);
        test_prepared(&source, true);
        test_prepared(&source, false);
    }
    if (failures != 0) {
        fprintf(stderr, "FAIL: %d video player check(s) failed.\n", failures);
        return 1;
    }
    printf("PASS: wo4k-video.exe command line, missing-movie, playback and "
        "early-exit checks.\n");
    return 0;
}
