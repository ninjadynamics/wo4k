/* wo4k-video.exe --record: records the game, as it is played, into an MP4
 * file.
 *
 *   wo4k-video.exe --record --game-root <dir> --game-pid N --stop-event HANDLE
 *       [--window HWND] [--quiet]
 *   wo4k-video.exe --record --probe <file> [--probe-refresh HZ]
 *
 *   --game-root    the game folder. The video goes to
 *                  <parent>\recordings\wo4k-YYYYMMDD-HHMMSS.mp4 (UTC), and
 *                  breadcrumbs to <parent>\logs\record.log.
 *   --game-pid     the game process. Its sound is recorded, and its pictures
 *                  only while it is in front: at no time the desktop. The
 *                  recording ends with it.
 *   --stop-event   an inherited event handle (decimal): the game signals it
 *                  to end the recording.
 *   --window       the game window (decimal): its display is recorded.
 *   --quiet        no tones.
 *   --probe        automated tests: two seconds of made-up pictures and sound,
 *                  at the rate a display of --probe-refresh hertz would have.
 *
 * The runtime (src/runtime/recorder.c) starts it on F12; the game runs as fast
 * as ever meanwhile, and the video is of every so-manyth of the frames the
 * display shows (record_core.h). It is a 64-bit program of its own: the
 * encoder takes none of the game's address space nor of its one processor,
 * and a game that is closed, or crashes, still leaves a whole file.
 *
 * Exit codes: 0 recorded; 1 could not record (see the log); 2 invalid command
 * line. */
#include <windows.h>
#include <mmsystem.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "record/record_capture.h"
#include "record/record_core.h"
#include "record/record_file.h"
#include "record/record_log.h"
#include "record/record_program.h"
#include "record/record_sound.h"
#include "video/video_core.h"

/* A picture is written once this many are after it and the game has been in
 * front all that time: what shows just before another program is in front
 * (Alt+Tab) is never in the video. */
enum { HELD = 8, HELD_CAPACITY = 16 };
/* After the game is in front again, or the display changed its mode (as it
 * does too when the game closes), the display has this long to show it. */
#define RECORD_SETTLE (RECORD_SECOND * 3 / 10)

typedef struct Held {
    IMFSample *picture;
    int64_t slot;
} Held;

typedef struct Recorder {
    RecordOptions options;
    HANDLE game;
    RecordCapture *capture;
    RecordFile *file;
    RecordSound *sound;
    CRITICAL_SECTION lock; /* of the clock */
    RecordClock clock;
    int64_t sound_written;
    bool sound_failed;
    Held held[HELD_CAPACITY];
    unsigned held_count;
    bool away;
    bool failed;
    int64_t settle;
    int64_t frequency;
    uint64_t repeated, dropped, lost;
    int64_t taken_at;  /* when the last picture's frame was shown */
    double refresh;    /* the display's, in 100 ns */
    uint64_t apart[8]; /* pictures so many refreshes after the one before */
} Recorder;

static int64_t record_now(const Recorder *recorder)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart / recorder->frequency * RECORD_SECOND +
        now.QuadPart % recorder->frequency * RECORD_SECOND / recorder->frequency;
}

static void record_play(const Recorder *recorder, unsigned first, unsigned second)
{
    static uint8_t tone[16384];
    if (!recorder->options.quiet && record_tone(tone, sizeof(tone), first, second) != 0) {
        PlaySoundW((const wchar_t *)(const void *)tone, NULL, SND_MEMORY | SND_SYNC | SND_NODEFAULT);
    }
}

/* In the sound's thread. */
static void record_take_sound(void *context, const int16_t *sound,
    uint32_t frames, int64_t time)
{
    Recorder *recorder = context;
    EnterCriticalSection(&recorder->lock);
    const bool on = record_clock_started(&recorder->clock) && recorder->clock.paused_at == 0;
    int64_t at = record_clock_time(&recorder->clock, time);
    LeaveCriticalSection(&recorder->lock);
    if (!on || recorder->sound_failed) {
        return;
    }
    int64_t expected = at * RECORD_AUDIO_RATE / RECORD_SECOND;
    if (frames == 0) {
        /* Nothing came for a quarter of a second: the track goes on. */
        int64_t missing = expected - RECORD_AUDIO_RATE / 4 - recorder->sound_written;
        if (missing <= 0 || missing > RECORD_AUDIO_RATE * 60) {
            return;
        }
        recorder->sound_failed = !record_file_audio(recorder->file, NULL, (uint32_t)missing, recorder->sound_written);
        recorder->sound_written += missing;
        return;
    }
    if (expected < 0) {
        if (-expected >= (int64_t)frames) {
            return;
        }
        frames -= (uint32_t)-expected;
        sound = sound != NULL ? sound - expected * 2 : NULL;
        expected = 0;
    }
    RecordAudioStep step = record_audio_place(recorder->sound_written, expected, frames);
    bool ok = true;
    if (step.silence != 0) {
        ok = record_file_audio(recorder->file, NULL, step.silence, recorder->sound_written);
        recorder->sound_written += step.silence;
    }
    if (ok && step.skip < frames) {
        ok = record_file_audio(recorder->file, sound != NULL ? sound + (size_t)step.skip * 2 : NULL,
            frames - step.skip, recorder->sound_written);
        recorder->sound_written += frames - step.skip;
    }
    recorder->sound_failed = !ok;
}

static void record_flush(Recorder *recorder, unsigned keep)
{
    unsigned count = recorder->held_count > keep ? recorder->held_count - keep : 0;
    for (unsigned i = 0; i < count; i++) {
        if (!recorder->failed && !record_file_video(recorder->file, recorder->held[i].picture, recorder->held[i].slot)) {
            recorder->failed = true;
        }
        IMFSample_Release(recorder->held[i].picture);
    }
    recorder->held_count -= count;
    memmove(recorder->held, recorder->held + count, recorder->held_count * sizeof(Held));
}

/* The picture as it is now, as number `slot`. A picture that cannot be had is
 * left out: the one before it is shown that much longer. */
static void record_hold(Recorder *recorder, int64_t slot)
{
    IMFSample *picture = NULL;
    ID3D11Texture2D *texture = NULL;
    UINT slice = 0;
    if (recorder->held_count >= HELD_CAPACITY) {
        record_flush(recorder, HELD_CAPACITY - 1);
    }
    if (record_file_picture(recorder->file, &picture, &texture, &slice)) {
        bool drawn = record_capture_draw(recorder->capture, texture, slice,
            record_file_width(recorder->file), record_file_height(recorder->file));
        ID3D11Texture2D_Release(texture);
        if (drawn) {
            recorder->held[recorder->held_count].picture = picture;
            recorder->held[recorder->held_count++].slot = slot;
            return;
        }
        IMFSample_Release(picture);
    }
    recorder->lost++;
}

static bool record_in_front(const Recorder *recorder)
{
    DWORD process = 0;
    HWND window = GetForegroundWindow();
    /* A window can be in front and minimized: the desktop is what shows. */
    return window != NULL && GetWindowThreadProcessId(window, &process) != 0 &&
        process == recorder->options.game_pid && !IsIconic(window);
}

static void record_left(Recorder *recorder)
{
    recorder->away = true;
    EnterCriticalSection(&recorder->lock);
    if (record_clock_started(&recorder->clock)) {
        record_clock_unwind(&recorder->clock, recorder->held_count != 0 ? recorder->held[0].slot : 0,
            record_now(recorder));
    }
    LeaveCriticalSection(&recorder->lock);
    for (unsigned i = 0; i < recorder->held_count; i++) {
        IMFSample_Release(recorder->held[i].picture);
    }
    recorder->held_count = 0;
    record_log_text("record_paused", L"");
}

static void record_frame(Recorder *recorder, int64_t shown)
{
    EnterCriticalSection(&recorder->lock);
    record_clock_resume(&recorder->clock, shown);
    RecordStep step = record_clock_frame(&recorder->clock, shown);
    LeaveCriticalSection(&recorder->lock);
    if (step.drop) {
        recorder->dropped++;
        return;
    }
    for (int64_t i = 0; i < step.repeats; i++) {
        record_hold(recorder, step.slot - step.repeats + i);
    }
    recorder->repeated += (uint64_t)step.repeats;
    if (recorder->taken_at != 0 && recorder->refresh > 0) {
        const double apart = (double)(shown - recorder->taken_at) / recorder->refresh + 0.5;
        recorder->apart[apart < 0 ? 0 : (apart > 7 ? 7 : (unsigned)apart)]++;
    }
    recorder->taken_at = shown;
    record_capture_take(recorder->capture);
    record_hold(recorder, step.slot);
}

static void record_idle(Recorder *recorder)
{
    EnterCriticalSection(&recorder->lock);
    int64_t first = recorder->clock.last + 1;
    int64_t repeats = record_clock_idle(&recorder->clock, record_now(recorder));
    LeaveCriticalSection(&recorder->lock);
    for (int64_t i = 0; i < repeats; i++) {
        record_hold(recorder, first + i);
    }
    recorder->repeated += (uint64_t)repeats;
}

static uint64_t record_room(const wchar_t *directory)
{
    ULARGE_INTEGER room;
    return GetDiskFreeSpaceExW(directory, &room, NULL, NULL) ? room.QuadPart : UINT64_MAX;
}

static void record_run(Recorder *recorder, const wchar_t *directory)
{
    HANDLE ends[2] = {recorder->options.stop_event, recorder->game};
    ULONGLONG room_at = 0;
    unsigned changes = record_capture_changes(recorder->capture);
    for (;;) {
        DWORD ended = WaitForMultipleObjects(2, ends, FALSE, 0);
        if (ended != WAIT_TIMEOUT) {
            record_log_text("record_ended", ended == WAIT_OBJECT_0 ? L"asked" : L"game");
            return;
        }
        if (recorder->failed || recorder->sound_failed) {
            record_log_text("record_ended", L"failed");
            return;
        }
        if (GetTickCount64() >= room_at) {
            room_at = GetTickCount64() + 1000;
            if (record_room(directory) < RECORD_DISK_STOP) {
                record_log_text("record_ended", L"disk");
                return;
            }
        }
        if (!record_in_front(recorder)) {
            if (!recorder->away) {
                record_left(recorder);
            }
            Sleep(20);
            continue;
        }
        if (recorder->away) {
            recorder->away = false;
            recorder->settle = record_now(recorder) + RECORD_SETTLE;
        }
        /* Most of what is shown is not in the video: it is left alone. */
        const int64_t due = record_clock_due(&recorder->clock);
        if (due != 0 && due - record_now(recorder) >= RECORD_SECOND / 1000) {
            const int64_t wait = (due - record_now(recorder)) / (RECORD_SECOND / 1000);
            if (wait > 0 && WaitForMultipleObjects(2, ends, FALSE, wait < 50 ? (DWORD)wait : 50) != WAIT_TIMEOUT) {
                continue;
            }
        }
        int64_t shown = 0;
        bool fresh = record_capture_next(recorder->capture, 4, &shown);
        if (changes != record_capture_changes(recorder->capture)) {
            changes = record_capture_changes(recorder->capture);
            recorder->settle = record_now(recorder) + RECORD_SETTLE;
        }
        if (!record_in_front(recorder)) {
            continue;
        }
        if (fresh && shown >= recorder->settle) {
            record_frame(recorder, shown);
        } else if (!fresh) {
            record_idle(recorder);
        }
        record_flush(recorder, HELD);
    }
}

static bool record_make_path(wchar_t *directory, wchar_t *path, const wchar_t *mod_root)
{
    wchar_t name[64];
    SYSTEMTIME now;
    GetSystemTime(&now);
    return video_join(directory, RECORD_PATH_CAPACITY, mod_root, L"recordings") &&
        (CreateDirectoryW(directory, NULL) || GetLastError() == ERROR_ALREADY_EXISTS) &&
        record_file_name(&now, name, 64) && video_join(path, RECORD_PATH_CAPACITY, directory, name);
}

static bool record_session(Recorder *recorder, const wchar_t *mod_root)
{
    wchar_t directory[RECORD_PATH_CAPACITY];
    wchar_t path[RECORD_PATH_CAPACITY];
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t refreshes = 0;
    uint32_t seconds = 0;
    if (!record_make_path(directory, path, mod_root)) {
        record_log_failed("record_failed", "recordings", (long)HRESULT_FROM_WIN32(GetLastError()));
        return false;
    }
    if (record_room(directory) < RECORD_DISK_START) {
        record_log_text("record_failed", L"disk");
        return false;
    }
    recorder->game = OpenProcess(SYNCHRONIZE, FALSE, recorder->options.game_pid);
    if (recorder->game == NULL) {
        record_log_failed("record_failed", "OpenProcess", (long)HRESULT_FROM_WIN32(GetLastError()));
        return false;
    }
    recorder->capture = record_capture_open(recorder->options.window);
    if (recorder->capture == NULL) {
        return false;
    }
    record_capture_size(recorder->capture, &width, &height);
    record_capture_refresh(recorder->capture, &refreshes, &seconds);
    /* What the display says it does, and what it does: frames are counted a third of a second. */
    int64_t seen[64];
    unsigned count = 0;
    for (const int64_t until = record_now(recorder) + RECORD_SECOND / 3; count < 64 && record_now(recorder) < until;) {
        int64_t shown = 0;
        if (record_capture_next(recorder->capture, 20, &shown)) {
            seen[count++] = shown;
        }
    }
    const uint32_t measured = record_measured_mhz(seen, count);
    const double said = seconds != 0 ? (double)refreshes * 1000.0 / seconds : 0;
    record_log_number("record_refresh_mhz", (int64_t)said);
    record_log_number("record_measured_mhz", measured);
    if (measured != 0 && (said <= 0 || fabs(measured - said) > said * 0.04)) {
        refreshes = measured;
        seconds = 1000;
    }
    const RecordRate rate = record_rate(refreshes, seconds);
    recorder->refresh = refreshes != 0 ? (double)RECORD_SECOND * seconds / refreshes : 0;
    record_clock_init(&recorder->clock, rate);
    record_capture_rate(recorder->capture, rate.pictures, rate.seconds);
    recorder->file = record_file_open(path, record_capture_device(recorder->capture), width, height, rate);
    if (recorder->file == NULL) {
        DeleteFileW(path);
        return false;
    }
    record_log_text("record_file", video_file_name(path));
    record_log_number("record_width", record_file_width(recorder->file));
    record_log_number("record_height", record_file_height(recorder->file));
    record_log_number("record_rate_mhz", (int64_t)rate.pictures * 1000 / rate.seconds);
    /* Before the sound is taken: it is not in the video. */
    record_play(recorder, 660, 990);
    recorder->sound = record_sound_start(recorder->options.game_pid, record_take_sound, recorder);
    recorder->settle = record_now(recorder);
    record_run(recorder, directory);
    record_sound_stop(recorder->sound);
    record_flush(recorder, 0);
    const int64_t pictures = recorder->clock.last + 1;
    const int64_t missing = record_slot_time(rate, pictures) * RECORD_AUDIO_RATE / RECORD_SECOND - recorder->sound_written;
    if (missing > 0 && missing < RECORD_AUDIO_RATE * 60 && !recorder->sound_failed) {
        record_file_audio(recorder->file, NULL, (uint32_t)missing, recorder->sound_written);
    }
    bool whole = record_file_close(recorder->file);
    if (pictures == 0) {
        DeleteFileW(path); /* the game was never in front */
    }
    record_log_number("record_pictures", pictures);
    record_log_number("record_repeated", (int64_t)recorder->repeated);
    record_log_number("record_dropped", (int64_t)recorder->dropped);
    record_log_number("record_lost", (int64_t)recorder->lost);
    for (unsigned i = 0; i < 8; i++) {
        char name[32];
        snprintf(name, sizeof(name), "record_apart_%u", i);
        if (recorder->apart[i] != 0) {
            record_log_number(name, (int64_t)recorder->apart[i]);
        }
    }
    record_log_text(whole ? "record_saved" : "record_not_saved", video_file_name(path));
    return whole;
}

/* Two seconds: grey pictures, lighter by and by, and a note. */
static bool record_probe(Recorder *recorder)
{
    const RecordRate rate = record_rate(recorder->options.probe_refresh, recorder->options.probe_refresh != 0);
    const int pictures = (int)(rate.pictures * 2 / rate.seconds);
    recorder->capture = record_capture_made_up(1280, 720);
    if (recorder->capture == NULL) {
        return false;
    }
    record_capture_rate(recorder->capture, rate.pictures, rate.seconds);
    recorder->file = record_file_open(recorder->options.probe, record_capture_device(recorder->capture), 1280, 720,
        rate);
    if (recorder->file == NULL) {
        return false;
    }
    for (int i = 0; i < pictures; i++) {
        int16_t sound[RECORD_AUDIO_RATE / 20 * 2];
        const int64_t from = record_slot_time(rate, i) * RECORD_AUDIO_RATE / RECORD_SECOND;
        const int64_t to = record_slot_time(rate, i + 1) * RECORD_AUDIO_RATE / RECORD_SECOND;
        for (int64_t k = from; k < to; k++) {
            double at = (double)k / RECORD_AUDIO_RATE;
            sound[(k - from) * 2] = sound[(k - from) * 2 + 1] = (int16_t)(sin(at * 440.0 * 6.283185307179586) * 8000.0);
        }
        record_capture_paint(recorder->capture, (unsigned)i);
        record_hold(recorder, i);
        record_flush(recorder, HELD);
        record_file_audio(recorder->file, sound, (uint32_t)(to - from), from);
    }
    record_flush(recorder, 0);
    bool whole = record_file_close(recorder->file);
    record_log_number("record_lost", (int64_t)recorder->lost);
    return whole && recorder->lost == 0 && !recorder->failed;
}

static int record_main(Recorder *recorder, int argc, wchar_t **argv)
{
    const char *error = NULL;
    wchar_t mod_root[RECORD_PATH_CAPACITY];
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    recorder->frequency = frequency.QuadPart;
    record_clock_init(&recorder->clock, record_rate(0, 0));
    InitializeCriticalSection(&recorder->lock);
    if (!record_parse_arguments(argc, argv, &recorder->options, &error)) {
        record_log_open(NULL);
        record_log_failed("record_usage", error, 0);
        return RECORD_EXIT_USAGE;
    }
    const bool probe = recorder->options.probe != NULL;
    if (!probe) {
        DWORD length = GetFullPathNameW(recorder->options.game_root, RECORD_PATH_CAPACITY, mod_root, NULL);
        if (length == 0 || length >= RECORD_PATH_CAPACITY) {
            return RECORD_EXIT_USAGE;
        }
        video_trim_separators(mod_root);
        if (!video_parent(mod_root)) {
            return RECORD_EXIT_USAGE;
        }
    }
    record_log_open(probe ? NULL : mod_root);
    const HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    /* A frame that is not taken in time is gone; the work itself is little. */
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    timeBeginPeriod(1);
    bool ok = probe ? record_probe(recorder) : record_session(recorder, mod_root);
    timeEndPeriod(1);
    record_capture_close(recorder->capture);
    if (!probe) {
        record_play(recorder, ok ? 990 : 330, ok ? 660 : 220);
    }
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
    return ok ? RECORD_EXIT_OK : RECORD_EXIT_FAILED;
}

int record_program(int argc, wchar_t **argv)
{
    static Recorder recorder;
    return record_main(&recorder, argc, argv);
}
