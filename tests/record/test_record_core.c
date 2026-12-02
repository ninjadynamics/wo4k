/* Unit tests for src/record/record_core.c. */
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "record/record_core.h"

static int failures;
#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            failures++; \
        } \
    } while (0)

static void test_arguments(void)
{
    RecordOptions options;
    const char *error = NULL;
    wchar_t program[] = L"wo4k-video.exe", root[] = L"--game-root",
        folder[] = L"C:\\wo", pid[] = L"--game-pid", number[] = L"1234",
        stop[] = L"--stop-event", handle[] = L"88", window[] = L"--window",
        quiet[] = L"--quiet", probe[] = L"--probe",
        file[] = L"out.mp4", zero[] = L"0", bad[] = L"12x", large[] = L"4294967296";
    wchar_t *all[] = {program, root, folder, pid, number, stop, handle, window,
        handle, quiet};
    CHECK(record_parse_arguments(10, all, &options, &error));
    CHECK(options.game_pid == 1234 && options.stop_event == (HANDLE)(uintptr_t)88 &&
        options.window == (HWND)(uintptr_t)88 &&
        options.quiet && wcscmp(options.game_root, L"C:\\wo") == 0);
    wchar_t *short_one[] = {program, root, folder, pid, number};
    CHECK(!record_parse_arguments(5, short_one, &options, &error) && error != NULL);
    wchar_t *no_value[] = {program, root};
    CHECK(!record_parse_arguments(2, no_value, &options, &error) && error != NULL);
    wchar_t *no_pid[] = {program, root, folder, pid, zero, stop, handle};
    CHECK(!record_parse_arguments(7, no_pid, &options, &error));
    wchar_t *bad_pid[] = {program, root, folder, pid, bad, stop, handle};
    CHECK(!record_parse_arguments(7, bad_pid, &options, &error));
    wchar_t *big_pid[] = {program, root, folder, pid, large, stop, handle};
    CHECK(!record_parse_arguments(7, big_pid, &options, &error));
    wchar_t *probing[] = {program, probe, file};
    CHECK(record_parse_arguments(3, probing, &options, &error) && options.probe != NULL);
}

/* A game as fast as its display: the video's pictures are as many refreshes
 * apart all the time, however the clocks of both run away from each other. */
static void test_clock_even(uint32_t refreshes, uint32_t seconds, double off,
    unsigned each)
{
    RecordClock clock;
    const RecordRate rate = record_rate(refreshes, seconds);
    record_clock_init(&clock, rate);
    CHECK(!record_clock_started(&clock));
    const double refresh = 1e7 * seconds / refreshes * off;
    int64_t last = -1;
    unsigned slips = 0, taken = 0, late = 0;
    const int count = (int)(6e8 / refresh); /* a minute */
    for (int i = 0; i < count; i++) {
        const int64_t shown = 5000000 + (int64_t)(i * refresh) + (i * 7919 % 13 - 6) * 100; /* it is known to a tenth of a millisecond */
        const int64_t due = record_clock_due(&clock);
        RecordStep step = record_clock_frame(&clock, shown);
        CHECK(step.repeats == 0);
        if (step.drop) {
            continue;
        }
        CHECK(step.slot == (int64_t)taken);
        late += due != 0 && due > shown - (int64_t)(0.2 * refresh);
        slips += last >= 0 && i - last != (int64_t)each;
        last = i;
        taken++;
    }
    CHECK(late == 0);
    CHECK(slips <= 12 && (off != 1.0 || slips == 0));
    CHECK(fabs((double)taken - 60.0 * rate.pictures / rate.seconds) < 2.0);
}

static void test_rates(void)
{
    int64_t shown[60];
    for (int k = 0; k < 60; k++) {
        shown[k] = 1000 + (int64_t)(k * (1e7 / 165.0)) + (k == 30 ? 60606 : 0); /* one of them late */
    }
    CHECK(llabs((int64_t)record_measured_mhz(shown, 60) - 165000) < 300);
    CHECK(record_measured_mhz(shown, 5) == 0);
    static const struct { uint32_t refreshes, seconds, pictures, span; } is[] = {
        {60, 1, 60, 1}, {60000, 1001, 60000, 1001}, {120, 1, 60, 1}, {144, 1, 48, 1},
        {165, 1, 55, 1}, {165000, 1000, 55, 1}, {240, 1, 60, 1}, {50, 1, 50, 1}, {100, 1, 50, 1},
        {75, 1, 60, 1}, {0, 0, 60, 1}, {1, 1, 60, 1}, {59951, 1000, 59951, 1000}, {119880, 1000, 2997, 50}};
    for (size_t i = 0; i < sizeof(is) / sizeof(is[0]); i++) {
        const RecordRate rate = record_rate(is[i].refreshes, is[i].seconds);
        CHECK(rate.pictures == is[i].pictures && rate.seconds == is[i].span);
        CHECK(rate.pictures <= rate.seconds * 60.5 && rate.refresh > 0.0 && rate.refresh <= 1.0);
    }
    const RecordRate fine = record_rate(4123456789u, 24999999u); /* a display's own numbers */
    CHECK(fine.seconds <= 1001000 && fabs((double)fine.pictures / fine.seconds - 164.938 / 3.0) < 0.01);
    test_clock_even(60, 1, 1.0, 1);
    test_clock_even(120, 1, 1.0, 2);
    test_clock_even(144, 1, 1.0, 3);
    test_clock_even(165, 1, 1.0, 3);
    test_clock_even(165, 1, 1.0004, 3); /* 164.93, and said to be 165 */
    test_clock_even(165, 1, 0.9996, 3);
    test_clock_even(240, 1, 1.0, 4);
    test_clock_even(60000, 1001, 1.0, 1);
    /* A frame that comes a refresh late, once: those after it are as far apart as ever. */
    RecordClock clock;
    record_clock_init(&clock, record_rate(165, 1));
    unsigned odd = 0;
    int64_t last = -1;
    for (int i = 0; i < 1650; i++) {
        if (i == 300) {
            continue; /* a multiple of three: it would have been a picture */
        }
        if (!record_clock_frame(&clock, 1000 + i * RECORD_SECOND / 165).drop) {
            odd += last >= 0 && i - last != 3;
            last = i;
        }
    }
    CHECK(odd <= 2);
    /* A game of forty frames a second: each is in the video, and it keeps up. */
    record_clock_init(&clock, record_rate(165, 1));
    unsigned repeats = 0, drops = 0, worst = 0;
    for (int i = 0; i < 400; i++) {
        RecordStep step = record_clock_frame(&clock, 1000 + i * RECORD_SECOND / 40);
        drops += step.drop;
        repeats += (unsigned)step.repeats;
        worst = (unsigned)step.repeats > worst ? (unsigned)step.repeats : worst;
    }
    CHECK(drops == 0 && worst == 1 && repeats > 140 && repeats < 160);
}

static void test_clock(void)
{
    RecordClock clock;
    RecordStep step;
    const RecordRate sixty = record_rate(60, 1);
    const int64_t frame = RECORD_SECOND / RECORD_FPS;
    /* Frames that never came: the picture before them again. */
    record_clock_init(&clock, sixty);
    record_clock_frame(&clock, 1000);
    step = record_clock_frame(&clock, 1000 + frame * 5);
    CHECK(step.slot == 5 && step.repeats == 4 && !step.drop);
    /* More than sixty a second: the rest are left out. */
    record_clock_init(&clock, record_rate(75, 1));
    unsigned kept = 0;
    for (int i = 0; i < 75; i++) {
        kept += !record_clock_frame(&clock, 1000 + i * RECORD_SECOND / 75).drop;
    }
    CHECK(kept >= 60 && kept <= 62);
    /* Nothing new for a second: the picture goes on, a little behind. */
    record_clock_init(&clock, sixty);
    CHECK(record_clock_idle(&clock, 99999999) == 0);
    record_clock_frame(&clock, 1000);
    CHECK(record_clock_idle(&clock, 1000 + RECORD_SECOND) == 57);
    CHECK(record_clock_idle(&clock, 1000 + RECORD_SECOND) == 0);
    step = record_clock_frame(&clock, 1000 + RECORD_SECOND);
    CHECK(!step.drop && step.slot >= 58 && step.slot <= 60);
    /* Another program in front: that time is not in the video. */
    record_clock_init(&clock, sixty);
    record_clock_frame(&clock, 1000);
    record_clock_pause(&clock, 1000 + frame);
    record_clock_pause(&clock, 1000 + frame * 90);
    CHECK(record_clock_idle(&clock, 1000 + frame * 400) == 0);
    record_clock_resume(&clock, 1000 + frame * 601);
    step = record_clock_frame(&clock, 1000 + frame * 602);
    CHECK(!step.drop && step.repeats == 0 && step.slot == 1);
    CHECK(record_clock_time(&clock, 1000 + frame * 602) == frame * 2);
    /* The last pictures before it are taken back, and the next one is put
     * where they were. */
    record_clock_init(&clock, sixty);
    for (int i = 0; i < 20; i++) {
        record_clock_frame(&clock, 1000 + frame * i);
    }
    record_clock_unwind(&clock, 14, 1000 + frame * 20);
    CHECK(clock.last == 13);
    record_clock_resume(&clock, 1000 + frame * 214);
    step = record_clock_frame(&clock, 1000 + frame * 214);
    CHECK(!step.drop && step.repeats == 0 && step.slot == 14);
    record_clock_unwind(&clock, 99, 1000 + frame * 215);
    CHECK(clock.last == 14 && clock.paused_at == 1000 + frame * 215);
    CHECK(record_slot_time(sixty, 0) == 0 && record_slot_time(sixty, 60) == RECORD_SECOND &&
        record_slot_time(sixty, 1) == 166667 && record_slot_time(sixty, 3) == 500000 &&
        record_slot_time(record_rate(60000, 1001), 60000LL * 36000) == 1001LL * 36000 * RECORD_SECOND &&
        record_slot_time(record_rate(165, 1), 55) == RECORD_SECOND);
}

static void test_audio(void)
{
    RecordAudioStep step = record_audio_place(1000, 1000, 480);
    CHECK(step.silence == 0 && step.skip == 0);
    step = record_audio_place(1000, 1900, 480);
    CHECK(step.silence == 0 && step.skip == 0);
    step = record_audio_place(1000, 5000, 480);
    CHECK(step.silence == 4000 && step.skip == 0);
    step = record_audio_place(5000, 3000, 480);
    CHECK(step.skip == 480 && step.silence == 0);
    step = record_audio_place(5000, 4000, 4800);
    CHECK(step.skip == 1000);
    step = record_audio_place(0, (int64_t)RECORD_AUDIO_RATE * 4000, 480);
    CHECK(step.silence == 0);
}

static void test_samples(void)
{
    const float in[9] = {0.0f, 0.5f, -0.5f, 0.92f, 1.0f, -1.5f, 40.0f, 1e9f, NAN};
    int16_t out[9];
    CHECK(record_sound_samples(in, 9, out) == 2);
    CHECK(out[0] == 0 && out[1] == 16384 && out[2] == -16384 && out[3] == 30146);
    CHECK(out[4] > out[3] && out[4] < 32767 && out[5] < -out[4] && out[5] > -32767);
    CHECK(out[6] > -out[5] && out[6] <= 32767 && out[7] == 0 && out[8] == 0);
}

static void test_sizes(void)
{
    uint32_t w = 0, h = 0;
    CHECK(record_fit(3840, 2160, 4096, 4096, &w, &h) && w == 3840 && h == 2160);
    CHECK(record_fit(3840, 2160, 1920, 1080, &w, &h) && w == 1920 && h == 1080);
    CHECK(record_fit(3440, 1440, 1920, 1080, &w, &h) && w == 1920 && h == 802);
    CHECK(record_fit(1366, 769, 4096, 4096, &w, &h) && w == 1366 && h == 768);
    CHECK(record_fit(1080, 1920, 1920, 1080, &w, &h) && w == 606 && h == 1080);
    CHECK(!record_fit(10, 2160, 4096, 4096, &w, &h));
    CHECK(record_bitrate(3840, 2160, record_rate(60, 1)) == 79626240 && record_bitrate(1920, 1080, record_rate(120, 1)) == 19906560);
    CHECK(record_bitrate(640, 480, record_rate(60, 1)) == 8000000 && record_bitrate(7680, 4320, record_rate(165, 1)) == 120000000);
    SYSTEMTIME time = {0};
    time.wYear = 2026; time.wMonth = 12; time.wDay = 1; time.wHour = 9; time.wMinute = 5; time.wSecond = 3;
    wchar_t name[64];
    CHECK(record_file_name(&time, name, 64) && wcscmp(name, L"wo4k-20261201-090503.mp4") == 0);
    CHECK(!record_file_name(&time, name, 20));
    static uint8_t tone[16384];
    size_t size = record_tone(tone, sizeof(tone), 880, 1175);
    CHECK(size > 44 && memcmp(tone, "RIFF", 4) == 0 && memcmp(tone + 36, "data", 4) == 0);
    CHECK(tone[4] + tone[5] * 256u + 8u == size && record_tone(tone, 100, 880, 1175) == 0);
    int16_t most = 0;
    for (size_t i = 44; i + 1 < size; i += 2) {
        int16_t v = (int16_t)(tone[i] | tone[i + 1] << 8);
        most = v > most ? v : most;
    }
    CHECK(most > 3000 && most < 7000);
}

int main(void)
{
    test_arguments();
    test_rates();
    test_clock();
    test_audio();
    test_samples();
    test_sizes();
    if (failures == 0) {
        printf("PASS: the recorder's command line, frame clock, sound placement and sizes.\n");
    }
    return failures != 0;
}
