#include "record/record_core.h"

#include <math.h>
#include <string.h>
#include <wchar.h>

static bool record_u64(const wchar_t *text, uint64_t most, uint64_t *value)
{
    uint64_t v = 0;
    if (text == NULL || *text == L'\0') {
        return false;
    }
    for (; *text != L'\0'; text++) {
        if (*text < L'0' || *text > L'9') {
            return false;
        }
        v = v * 10 + (uint64_t)(*text - L'0');
        if (v > most) {
            return false;
        }
    }
    *value = v;
    return true;
}

bool record_parse_arguments(int argc, wchar_t **argv, RecordOptions *options,
    const char **error)
{
    memset(options, 0, sizeof(*options));
    *error = NULL;
    for (int i = 1; i < argc; i++) {
        const wchar_t *name = argv[i];
        uint64_t number = 0;
        if (wcscmp(name, L"--quiet") == 0) {
            options->quiet = true;
            continue;
        }
        if (i + 1 >= argc) {
            *error = "an option has no value, or is not known";
            return false;
        }
        const wchar_t *value = argv[++i];
        if (wcscmp(name, L"--game-root") == 0) {
            options->game_root = value;
        } else if (wcscmp(name, L"--probe") == 0) {
            options->probe = value;
        } else if (wcscmp(name, L"--probe-refresh") == 0 &&
                   record_u64(value, 1000, &number)) {
            options->probe_refresh = (uint32_t)number;
        } else if (wcscmp(name, L"--game-pid") == 0 &&
                   record_u64(value, UINT32_MAX, &number) && number != 0) {
            options->game_pid = (uint32_t)number;
        } else if (wcscmp(name, L"--window") == 0 &&
                   record_u64(value, UINT32_MAX, &number)) {
            options->window = (HWND)(uintptr_t)number;
        } else if (wcscmp(name, L"--stop-event") == 0 &&
                   record_u64(value, UINT32_MAX, &number)) {
            options->stop_event = (HANDLE)(uintptr_t)number;
        } else {
            *error = "an option is not known, or its value is not valid";
            return false;
        }
    }
    if (options->probe != NULL) {
        return true;
    }
    if (options->game_root == NULL || *options->game_root == L'\0' ||
        options->game_pid == 0 || options->stop_event == NULL) {
        *error = "--game-root, --game-pid and --stop-event are required";
        return false;
    }
    return true;
}

RecordRate record_rate(uint32_t refreshes, uint32_t seconds)
{
    RecordRate rate = {RECORD_FPS, 1, 1.0};
    if (refreshes == 0 || seconds == 0) {
        return rate;
    }
    const double hertz = (double)refreshes / seconds;
    if (hertz < 20.0 || hertz > 2000.0) {
        return rate;
    }
    uint32_t each = 1; /* that many refreshes to a picture; 60.1 is sixty */
    while (hertz / each > RECORD_FPS + 0.5) {
        each++;
    }
    if (each > 1 && hertz / each < 45.0) {
        rate.refresh = RECORD_FPS / hertz;
        return rate;
    }
    uint64_t pictures = refreshes;
    uint64_t span = (uint64_t)seconds * each;
    uint64_t a = pictures;
    uint64_t b = span;
    while (b != 0) {
        const uint64_t rest = a % b;
        a = b;
        b = rest;
    }
    pictures /= a;
    span /= a;
    while (span > 1001000 || pictures > UINT32_MAX) { /* (no encoder wants it finer) */
        span /= 2;
        pictures /= 2;
    }
    rate.pictures = (uint32_t)pictures;
    rate.seconds = (uint32_t)span;
    rate.refresh = 1.0 / each;
    return rate;
}

uint32_t record_measured_mhz(const int64_t *shown, unsigned count)
{
    int64_t gaps[128];
    unsigned n = 0;
    for (unsigned i = 1; i < count && n < 128; i++) {
        if (shown[i] > shown[i - 1]) {
            gaps[n++] = shown[i] - shown[i - 1];
        }
    }
    if (n < 12) {
        return 0;
    }
    for (unsigned i = 1; i < n; i++) { /* (few) */
        for (unsigned k = i; k > 0 && gaps[k] < gaps[k - 1]; k--) {
            const int64_t keep = gaps[k];
            gaps[k] = gaps[k - 1];
            gaps[k - 1] = keep;
        }
    }
    /* The middle half, on the mean: a frame late now and then is none of it. */
    int64_t sum = 0;
    unsigned used = 0;
    for (unsigned i = n / 4; i < n - n / 4; i++, used++) {
        sum += gaps[i];
    }
    const double each = (double)sum / used;
    return each > 0 ? (uint32_t)(1e3 * RECORD_SECOND / each + 0.5) : 0;
}

void record_clock_init(RecordClock *clock, RecordRate rate)
{
    clock->rate = rate;
    clock->out = 0.0;
    clock->origin = 0;
    clock->last = -1;
    clock->paused_at = 0;
}

bool record_clock_started(const RecordClock *clock)
{
    return clock->last >= 0;
}

/* In pictures. */
static double record_clock_at(const RecordClock *clock, int64_t time)
{
    return (double)(time - clock->origin) * clock->rate.pictures /
        ((double)RECORD_SECOND * clock->rate.seconds);
}

/* How long after its time the next picture is to be shown: as the last one
 * was, but for half a picture and more, a frame the nearer. */
static double record_clock_out(const RecordClock *clock)
{
    if (clock->out > 0.5) {
        return clock->out - clock->rate.refresh;
    }
    return clock->out < -0.5 ? clock->out + clock->rate.refresh : clock->out;
}

int64_t record_clock_due(const RecordClock *clock)
{
    if (clock->last < 0 || clock->paused_at != 0 || clock->rate.refresh > 0.75) {
        return 0;
    }
    /* Before it is due by almost half a refresh: the frame before it is out by then. */
    const double at = (double)(clock->last + 1) + record_clock_out(clock) - 0.9 * clock->rate.refresh;
    return clock->origin + (int64_t)(at * (double)RECORD_SECOND * clock->rate.seconds / clock->rate.pictures);
}

RecordStep record_clock_frame(RecordClock *clock, int64_t time)
{
    RecordStep step = {false, 0, 0};
    if (clock->last < 0) {
        clock->origin = time;
        clock->out = 0.0;
        clock->last = 0;
        return step;
    }
    int64_t next = clock->last + 1;
    double at = record_clock_at(clock, time);
    if (at < (double)next + record_clock_out(clock) - 0.5 * clock->rate.refresh) {
        step.drop = true;
        step.slot = clock->last;
        return step;
    }
    if (at > (double)next + 0.5 + clock->rate.refresh) {
        step.slot = (int64_t)floor(at + 0.5);
        step.repeats = step.slot - next;
    } else {
        step.slot = next;
    }
    clock->last = step.slot;
    clock->out = at - (double)step.slot;
    return step;
}

int64_t record_clock_idle(RecordClock *clock, int64_t now)
{
    if (clock->last < 0 || clock->paused_at != 0) {
        return 0;
    }
    int64_t want = (int64_t)floor(record_clock_at(clock, now)) - 3;
    if (want <= clock->last) {
        return 0;
    }
    int64_t repeats = want - clock->last;
    clock->last = want;
    clock->out = 0.0;
    return repeats;
}

void record_clock_pause(RecordClock *clock, int64_t now)
{
    if (clock->paused_at == 0) {
        clock->paused_at = now;
    }
}

void record_clock_resume(RecordClock *clock, int64_t now)
{
    if (clock->paused_at != 0) {
        if (now > clock->paused_at) {
            clock->origin += now - clock->paused_at;
        }
        clock->paused_at = 0;
    }
}

void record_clock_unwind(RecordClock *clock, int64_t slot, int64_t now)
{
    if (slot >= 1 && slot <= clock->last && clock->paused_at == 0) {
        clock->last = slot - 1;
        record_clock_pause(clock, clock->origin + record_slot_time(clock->rate, slot));
        return;
    }
    record_clock_pause(clock, now);
}

int64_t record_clock_time(const RecordClock *clock, int64_t time)
{
    return time - clock->origin;
}

int64_t record_slot_time(RecordRate rate, int64_t slot)
{
    /* Whole rounds apart: an hour of it at 59.94 is past 63 bits. */
    const int64_t pictures = rate.pictures;
    const int64_t round = RECORD_SECOND * (int64_t)rate.seconds;
    return slot / pictures * round + (slot % pictures * round + pictures / 2) / pictures;
}

RecordAudioStep record_audio_place(int64_t written, int64_t expected,
    uint32_t frames)
{
    RecordAudioStep step = {0, 0};
    const int64_t slack = RECORD_AUDIO_RATE / 50;
    int64_t gap = expected - written;
    if (gap > slack) {
        /* An hour of silence is not a gap: something is wrong with the time. */
        step.silence = gap > (int64_t)RECORD_AUDIO_RATE * 3600
            ? 0 : (uint32_t)gap;
    } else if (gap < -slack) {
        step.skip = -gap >= (int64_t)frames ? frames : (uint32_t)-gap;
    }
    return step;
}

uint32_t record_sound_samples(const float *in, uint32_t count, int16_t *out)
{
    const float knee = 0.98f;
    uint32_t loud = 0;
    for (uint32_t i = 0; i < count; i++) {
        float size = fabsf(in[i]);
        if (!(size <= 64.0f)) {
            size = 0.0f; /* not a sample */
        }
        loud += size > 1.0f;
        if (size > knee) {
            const float over = (size - knee) / (1.0f - knee);
            size = knee + (1.0f - knee) * over / (1.0f + over);
        }
        const float value = (in[i] < 0.0f ? -size : size) * 32767.0f;
        out[i] = (int16_t)(value < 0.0f ? value - 0.5f : value + 0.5f);
    }
    return loud;
}

bool record_fit(uint32_t width, uint32_t height, uint32_t most_width,
    uint32_t most_height, uint32_t *out_width, uint32_t *out_height)
{
    if (width < 64 || height < 64 || width > 16384 || height > 16384 ||
        most_width < 64 || most_height < 64) {
        return false;
    }
    uint64_t w = width;
    uint64_t h = height;
    if (w > most_width) {
        h = h * most_width / w;
        w = most_width;
    }
    if (h > most_height) {
        w = w * most_height / h;
        h = most_height;
    }
    *out_width = (uint32_t)w & ~1u;
    *out_height = (uint32_t)h & ~1u;
    return *out_width >= 2 && *out_height >= 2;
}

uint32_t record_bitrate(uint32_t width, uint32_t height, RecordRate rate)
{
    /* 0.16 bits for each pixel of each picture: 20 Mbit/s at 1080p, 80 at
     * 2160p; what is small gets no less than 8, and what is large no more
     * than 120. */
    uint64_t bits = (uint64_t)((double)width * height * rate.pictures / rate.seconds * 0.16 + 0.5);
    if (bits < 8000000) {
        bits = 8000000;
    }
    if (bits > 120000000) {
        bits = 120000000;
    }
    return (uint32_t)bits;
}

bool record_file_name(const SYSTEMTIME *time, wchar_t *out, size_t capacity)
{
    const unsigned parts[6] = {time->wYear, time->wMonth, time->wDay,
        time->wHour, time->wMinute, time->wSecond};
    const unsigned digits[6] = {4, 2, 2, 2, 2, 2};
    const wchar_t *prefix = L"wo4k-";
    const wchar_t *suffix = L".mp4";
    size_t n = 0;
    if (capacity < 25) {
        return false;
    }
    while (*prefix != L'\0') {
        out[n++] = *prefix++;
    }
    for (unsigned i = 0; i < 6; i++) {
        unsigned value = parts[i];
        if (i == 3) {
            out[n++] = L'-';
        }
        for (unsigned k = digits[i]; k > 0; k--) {
            out[n + k - 1] = (wchar_t)(L'0' + value % 10);
            value /= 10;
        }
        n += digits[i];
    }
    while (*suffix != L'\0') {
        out[n++] = *suffix++;
    }
    out[n] = L'\0';
    return true;
}

static void record_put(uint8_t *out, size_t at, uint32_t value, unsigned bytes)
{
    for (unsigned i = 0; i < bytes; i++) {
        out[at + i] = (uint8_t)(value >> (8 * i));
    }
}

size_t record_tone(uint8_t *out, size_t capacity, unsigned first,
    unsigned second)
{
    enum { RATE = 22050, NOTE = RATE * 8 / 100, HEADER = 44 };
    const size_t samples = 2 * (size_t)NOTE;
    const size_t size = HEADER + samples * 2;
    if (capacity < size) {
        return 0;
    }
    memcpy(out, "RIFF", 4);
    record_put(out, 4, (uint32_t)(size - 8), 4);
    memcpy(out + 8, "WAVEfmt ", 8);
    record_put(out, 16, 16, 4);
    record_put(out, 20, 1, 2); /* PCM */
    record_put(out, 22, 1, 2);
    record_put(out, 24, RATE, 4);
    record_put(out, 28, RATE * 2, 4);
    record_put(out, 32, 2, 2);
    record_put(out, 34, 16, 2);
    memcpy(out + 36, "data", 4);
    record_put(out, 40, (uint32_t)(samples * 2), 4);
    for (size_t i = 0; i < samples; i++) {
        unsigned note = i < NOTE ? first : second;
        size_t at = i % NOTE;
        double in = (double)at / 220.0;              /* ten milliseconds */
        double away = (double)(NOTE - at) / 660.0;
        double loud = (in < 1.0 ? in : 1.0) * (away < 1.0 ? away : 1.0);
        double wave = sin(6.283185307179586 * note * (double)i / RATE);
        int value = (int)(wave * loud * 6500.0);
        record_put(out, HEADER + i * 2, (uint32_t)(uint16_t)(int16_t)value, 2);
    }
    return size;
}
