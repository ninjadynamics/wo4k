/* On demand only ("mingw32-make test-perf"; it takes the screen for minutes, never part of
 * "make test"): each track raced on autopilot (Play.exe --race), every frame measured, and the
 * track failed when its frame rate dips below --fps (165) at any time after the first --skip
 * seconds of the race:
 *   a dropped frame: shown more than 1.5 refreshes after the one before it, or
 *   a slow second: a whole second with fewer than 98% of --fps frames.
 * The frames are the runtime's own record (wobble\profile.txt "f" makes logs\frames.bin, 32 bytes
 * a frame, profile_sampler.c); each track's is kept as logs\perf-<track>.bin, and the report as
 * logs\perf-<date>-<time>.txt.
 *
 *   track_fps [--seconds 180] [--skip 2] [--fps 165] [track ...]     (default: all eight)
 *   track_fps --frames logs\perf-talons.bin [--skip 2] [--fps 165]   (measure only, start nothing)
 *
 * It starts nothing while the game runs (the user may be playing); needs the display at --fps or
 * more (with the monitor off, Windows drops to 640x480 at 59 Hz); stops a running screensaver (one
 * crashes the game at startup; its settings are left alone) and keeps the display awake while it
 * races; puts wobble\profile.txt back as it was; and reports, never restores, any change to the
 * saves and settings. Run from the repository root. */
#include <windows.h>
#include <tlhelp32.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *const all_tracks[] = {"talons", "sagarmatha", "valparaiso", "phenitia",
                                         "gare",   "odessa",     "vostok",     "spilskinanke"}; /* quick_race.c */
#define TRACKS (sizeof(all_tracks) / sizeof(all_tracks[0]))

typedef struct Frame {
    uint32_t at; /* GetTickCount */
    uint16_t work, execute, mirror, present, interval, buffers, in[8]; /* microseconds */
} Frame;
_Static_assert(sizeof(Frame) == 32, "keep in step with ProfileFrame in src/runtime/profile_sampler.c");

typedef struct Result {
    size_t frames;          /* measured, after --skip */
    double seconds;         /* how long they span */
    size_t dropped;         /* shown more than 1.5 refreshes after the last */
    size_t slow_seconds;    /* whole seconds under 98% of --fps */
    size_t whole_seconds;
    unsigned fewest;        /* frames in the slowest whole second */
    unsigned worst_us;      /* the longest wait for a frame */
    double worst_at;        /* when, in seconds from the race's first frame */
    size_t over_budget;     /* the game and the mod took longer than 1/--fps for it */
    bool ok;
} Result;

static FILE *report_file;

static void say(const char *format, ...) __attribute__((format(gnu_printf, 1, 2)));
static void say(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    fflush(stdout);
    if (report_file != NULL) {
        va_start(args, format);
        vfprintf(report_file, format, args);
        va_end(args);
        fflush(report_file);
    }
}

static bool read_all(const char *path, uint8_t **data, size_t *size, size_t most) {
    *data = NULL;
    *size = 0;
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return false;
    }
    bool ok = fseek(f, 0, SEEK_END) == 0;
    long length = ok ? ftell(f) : -1;
    ok = ok && length >= 0 && (size_t)length <= most && fseek(f, 0, SEEK_SET) == 0;
    if (ok && length > 0) {
        *data = malloc((size_t)length);
        ok = *data != NULL && fread(*data, 1, (size_t)length, f) == (size_t)length;
    }
    fclose(f);
    if (!ok) {
        free(*data);
        *data = NULL;
        return false;
    }
    *size = (size_t)length;
    return true;
}

/* The race's frames on a time line of their own intervals (microseconds, not the 16 ms ticks). */
static bool measure(const char *path, double skip, double fps, double refresh, Result *r) {
    memset(r, 0, sizeof(*r));
    uint8_t *data = NULL;
    size_t size = 0;
    if (!read_all(path, &data, &size, (size_t)512 << 20) || size < sizeof(Frame)) {
        free(data);
        return false;
    }
    size_t n = size / sizeof(Frame);
    const Frame *frame = (const Frame *)data;
    double from = skip * 1e6, drop = 1.5 * 1e6 / refresh, budget = 1e6 / fps, t = 0, first = -1, last = 0;
    size_t buckets = 0;
    unsigned *count = NULL;
    for (size_t i = 0; i < n; i++) {
        t += frame[i].interval;
        if (t < from) {
            continue;
        }
        if (first < 0) {
            first = t;
        }
        last = t;
        r->frames++;
        if (frame[i].interval > drop) {
            r->dropped++;
        }
        if (frame[i].interval > r->worst_us) {
            r->worst_us = frame[i].interval;
            r->worst_at = t / 1e6;
        }
        if ((double)frame[i].work + frame[i].execute + frame[i].mirror > budget) {
            r->over_budget++;
        }
        size_t second = (size_t)((t - from) / 1e6);
        if (second >= buckets) {
            size_t more = second + 64;
            unsigned *grown = realloc(count, more * sizeof(*count));
            if (grown == NULL) {
                free(count);
                free(data);
                return false;
            }
            memset(grown + buckets, 0, (more - buckets) * sizeof(*count));
            count = grown;
            buckets = more;
        }
        count[second]++;
    }
    r->seconds = first >= 0 ? (last - first) / 1e6 : 0;
    r->whole_seconds = first >= 0 ? (size_t)((last - from) / 1e6) : 0; /* the last, partial second is left out */
    r->fewest = r->whole_seconds ? UINT32_MAX : 0;
    for (size_t s = 0; s < r->whole_seconds && s < buckets; s++) {
        if (count[s] < r->fewest) {
            r->fewest = count[s];
        }
        if (count[s] < 0.98 * fps) {
            r->slow_seconds++;
        }
    }
    r->ok = r->frames != 0 && r->whole_seconds != 0 && r->dropped == 0 && r->slow_seconds == 0;
    free(count);
    free(data);
    return true;
}

static void show(const char *name, const Result *r, double fps) {
    say("%-13s %s  %zu frames over %.1f s (%.1f fps); %zu dropped", name, r->ok ? "PASS" : "FAIL", r->frames,
        r->seconds, r->seconds > 0 ? (double)r->frames / r->seconds : 0, r->dropped);
    if (r->worst_us != 0) {
        say(" (longest %.1f ms at %.1f s)", r->worst_us / 1000.0, r->worst_at);
    }
    say(", %zu of %zu seconds under %.0f (slowest %u); %zu frames over the %.2f ms budget\n", r->slow_seconds,
        r->whole_seconds, 0.98 * fps, r->fewest, r->over_budget, 1000.0 / fps);
}

/* --- Around the game ----------------------------------------------------------------------- */

static bool name_is(const wchar_t *name, const wchar_t *wanted) {
    return _wcsicmp(name, wanted) == 0;
}

/* Whether the game or its launcher runs; stopping screensavers (*.scr) on the way when asked. */
static bool game_running(bool stop_screensavers) {
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W p;
    bool found = false;
    p.dwSize = sizeof(p);
    for (BOOL more = Process32FirstW(all, &p); more; more = Process32NextW(all, &p)) {
        size_t len = wcslen(p.szExeFile);
        if (name_is(p.szExeFile, L"Wipeout2097.exe") || name_is(p.szExeFile, L"Play.exe")) {
            found = true;
        } else if (stop_screensavers && len > 4 && _wcsicmp(p.szExeFile + len - 4, L".scr") == 0) {
            HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, p.th32ProcessID);
            if (h != NULL) {
                say("stopped the screensaver %ls (its settings are untouched)\n", p.szExeFile);
                TerminateProcess(h, 0);
                CloseHandle(h);
            }
        }
    }
    CloseHandle(all);
    return found;
}

static void stop_game(void) {
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W p;
    p.dwSize = sizeof(p);
    for (BOOL more = Process32FirstW(all, &p); more; more = Process32NextW(all, &p)) {
        if (name_is(p.szExeFile, L"Wipeout2097.exe") || name_is(p.szExeFile, L"Play.exe")) {
            HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, p.th32ProcessID);
            if (h != NULL) {
                TerminateProcess(h, 99);
                CloseHandle(h);
            }
        }
    }
    CloseHandle(all);
}

static const char *const kept_files[] = {"wobble\\CONFIG.DAT", "wobble\\SAVEGAME.BIN", "wobble\\Wipeout2097.ini"};
#define KEPT (sizeof(kept_files) / sizeof(kept_files[0]))
typedef struct Kept {
    uint8_t *data;
    size_t size;
    bool there;
} Kept;

static void keep(Kept kept[KEPT]) {
    for (size_t i = 0; i < KEPT; i++) {
        kept[i].there = read_all(kept_files[i], &kept[i].data, &kept[i].size, (size_t)16 << 20);
    }
}

static bool unchanged(const Kept kept[KEPT]) {
    bool same = true;
    for (size_t i = 0; i < KEPT; i++) {
        uint8_t *now = NULL;
        size_t size = 0;
        bool there = read_all(kept_files[i], &now, &size, (size_t)16 << 20);
        if (there != kept[i].there || size != kept[i].size || (size && memcmp(now, kept[i].data, size) != 0)) {
            say("CHANGED: %s is not as it was before the runs (left as it is now)\n", kept_files[i]);
            same = false;
        }
        free(now);
    }
    return same;
}

#define PROFILE "wobble\\profile.txt"
static uint8_t *profile_was;
static size_t profile_was_size;
static bool profile_was_there, profile_set;

static bool profile_on(void) {
    profile_was_there = read_all(PROFILE, &profile_was, &profile_was_size, 4096);
    FILE *f = fopen(PROFILE, "wb");
    if (f == NULL) {
        return false;
    }
    fputs("f", f);
    fclose(f);
    profile_set = true;
    return true;
}

static void profile_back(void) {
    if (!profile_set) {
        return;
    }
    profile_set = false;
    if (!profile_was_there) {
        DeleteFileA(PROFILE);
        return;
    }
    FILE *f = fopen(PROFILE, "wb");
    if (f != NULL) {
        if (profile_was_size) {
            fwrite(profile_was, 1, profile_was_size, f);
        }
        fclose(f);
    }
}

static BOOL WINAPI on_break(DWORD kind) {
    (void)kind;
    profile_back();
    SetThreadExecutionState(ES_CONTINUOUS);
    return FALSE;
}

/* The newest logs\play-*.log, for the report. */
static void newest_log(char *name, size_t size) {
    WIN32_FIND_DATAA f;
    FILETIME best = {0, 0};
    name[0] = 0;
    HANDLE h = FindFirstFileA("logs\\play-*.log", &f);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if (CompareFileTime(&f.ftLastWriteTime, &best) > 0) {
            best = f.ftLastWriteTime;
            snprintf(name, size, "logs\\%s", f.cFileName);
        }
    } while (FindNextFileA(h, &f));
    FindClose(h);
}

/* One race; false when it could not be run to its end. */
static bool race(const char *track, unsigned seconds) {
    char command[256];
    STARTUPINFOA startup;
    PROCESS_INFORMATION child;
    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    snprintf(command, sizeof(command), "\"Play.exe\" --no-error-dialog --race %s --race-seconds %u", track, seconds);
    DeleteFileA("logs\\frames.bin");
    if (!CreateProcessA("Play.exe", command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &child)) {
        say("%-13s could not start Play.exe (%lu)\n", track, (unsigned long)GetLastError());
        return false;
    }
    DWORD waited = WaitForSingleObject(child.hProcess, (seconds + 240u) * 1000u);
    DWORD code = 0;
    GetExitCodeProcess(child.hProcess, &code);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    if (waited != WAIT_OBJECT_0) {
        say("%-13s did not end in %u s: the game was stopped\n", track, seconds + 240u);
        stop_game();
        Sleep(3000);
        return false;
    }
    for (int i = 0; i < 100 && game_running(false); i++) { /* (the game may outlive its launcher a moment) */
        Sleep(100);
    }
    char log[MAX_PATH];
    newest_log(log, sizeof(log));
    if (code != 0) {
        say("%-13s Play.exe ended with %lu (%s)\n", track, (unsigned long)code, log[0] ? log : "no log");
    }
    char kept[64];
    snprintf(kept, sizeof(kept), "logs\\perf-%s.bin", track);
    if (!MoveFileExA("logs\\frames.bin", kept, MOVEFILE_REPLACE_EXISTING)) {
        say("%-13s left no frames (logs\\frames.bin; %s)\n", track, log[0] ? log : "no log");
        return false;
    }
    return true;
}

static int usage(void) {
    fprintf(stderr, "usage: track_fps [--seconds 180] [--skip 2] [--fps 165] [track ...]\n"
                    "       track_fps --frames <frames.bin> [--skip 2] [--fps 165]\n"
                    "tracks: talons sagarmatha valparaiso phenitia gare odessa vostok spilskinanke\n");
    return 2;
}

int main(int argc, char **argv) {
    unsigned seconds = 180;
    double skip = 2, fps = 165;
    const char *frames = NULL;
    const char *tracks[TRACKS];
    size_t chosen = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--seconds") == 0 && i + 1 < argc) {
            seconds = (unsigned)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--skip") == 0 && i + 1 < argc) {
            skip = strtod(argv[++i], NULL);
        } else if (strcmp(argv[i], "--fps") == 0 && i + 1 < argc) {
            fps = strtod(argv[++i], NULL);
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = argv[++i];
        } else {
            size_t t = 0;
            while (t < TRACKS && strcmp(argv[i], all_tracks[t]) != 0) {
                t++;
            }
            if (t == TRACKS || chosen == TRACKS) {
                return usage();
            }
            tracks[chosen++] = all_tracks[t];
        }
    }
    if (seconds < 10 || seconds > 3600 || skip < 0 || fps < 1) {
        return usage();
    }
    DEVMODEW mode;
    memset(&mode, 0, sizeof(mode));
    mode.dmSize = sizeof(mode);
    double refresh = EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &mode) ? mode.dmDisplayFrequency : 0;
    if (frames != NULL) {
        Result r;
        if (!measure(frames, skip, fps, refresh >= fps ? refresh : fps, &r)) {
            fprintf(stderr, "track_fps: %s holds no frames\n", frames);
            return 2;
        }
        show(frames, &r, fps);
        return r.ok ? 0 : 1;
    }
    if (chosen == 0) {
        for (size_t t = 0; t < TRACKS; t++) {
            tracks[chosen++] = all_tracks[t];
        }
    }
    if (GetFileAttributesA("Play.exe") == INVALID_FILE_ATTRIBUTES ||
        GetFileAttributesA("wobble\\Wipeout2097.exe") == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "track_fps: run from the repository root of an installed mod (Play.exe, wobble\\)\n");
        return 2;
    }
    if (game_running(false)) {
        fprintf(stderr, "track_fps: the game is running (someone may be playing); nothing was started\n");
        return 2;
    }
    if (refresh < fps) {
        fprintf(stderr, "track_fps: the display runs at %.0f Hz, under %.0f fps (is the monitor on?); nothing was started\n",
                refresh, fps);
        return 2;
    }
    char report[64];
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    CreateDirectoryA("logs", NULL);
    strftime(report, sizeof(report), "logs\\perf-%Y%m%d-%H%M%S.txt", local);
    report_file = fopen(report, "w");
    say("track_fps: %zu track%s, %u s each, judged from %.1f s at %.0f fps on a %.0f Hz display\n", chosen,
        chosen == 1 ? "" : "s", seconds, skip, fps, refresh);
    Kept kept[KEPT];
    keep(kept);
    SetConsoleCtrlHandler(on_break, TRUE);
    if (!profile_on()) {
        say("track_fps: %s cannot be written\n", PROFILE);
        return 2;
    }
    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    size_t passed = 0, failed = 0;
    for (size_t i = 0; i < chosen; i++) {
        game_running(true);
        Result r;
        char kept_frames[64];
        snprintf(kept_frames, sizeof(kept_frames), "logs\\perf-%s.bin", tracks[i]);
        if (race(tracks[i], seconds) && measure(kept_frames, skip, fps, refresh, &r)) {
            show(tracks[i], &r, fps);
            if (r.ok) {
                passed++;
            } else {
                failed++;
            }
        } else {
            say("%-13s FAIL  not measured\n", tracks[i]);
            failed++;
        }
    }
    SetThreadExecutionState(ES_CONTINUOUS);
    profile_back();
    bool same = unchanged(kept);
    say("track_fps: %zu passed, %zu failed%s; frames kept as logs\\perf-<track>.bin, this report as %s\n", passed,
        failed, same ? ", saves and settings unchanged" : "", report);
    if (report_file != NULL) {
        fclose(report_file);
    }
    return failed == 0 ? 0 : 1;
}
