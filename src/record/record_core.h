/* Pure helpers for wo4k-video.exe --record: its command line, how many pictures
 * a second the video has and which of them a frame is, where sound goes, sizes, rates and names. Nothing
 * here touches COM or the screen, so tests/record/test_record_core.c covers
 * it. Times are in 100 ns units, as Media Foundation's are. */
#ifndef WO_RECORD_CORE_H
#define WO_RECORD_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <windows.h>

#define RECORD_FPS 60 /* the most */
#define RECORD_SECOND 10000000LL
#define RECORD_AUDIO_RATE 48000
#define RECORD_PATH_CAPACITY 1024
/* A recording ends by itself when the disk has no more than this left. */
#define RECORD_DISK_START (1024ULL << 20)
#define RECORD_DISK_STOP (512ULL << 20)

/* Exit codes, documented in src/record/record_program.c. */
enum { RECORD_EXIT_OK = 0, RECORD_EXIT_FAILED = 1, RECORD_EXIT_USAGE = 2 };

typedef struct RecordOptions {
    const wchar_t *game_root;
    const wchar_t *probe; /* a file to make from made-up pictures and sound */
    uint32_t probe_refresh; /* of a made-up display; 0: not known */
    uint32_t game_pid;
    HWND window;
    HANDLE stop_event;
    bool quiet; /* no tones */
} RecordOptions;

/* Parses argv (argv[0] is the program). On failure *error names the problem
 * in plain ASCII. */
bool record_parse_arguments(int argc, wchar_t **argv, RecordOptions *options,
    const char **error);

/* The video's rate: the display's, divided by a whole number, so that a picture
 * is as many refreshes after the one before it as any other is, and what moves
 * moves evenly. A hundred and sixty-five is fifty-five; sixty of it would be
 * three refreshes, three, three and two. Only where that comes to less than
 * forty-five (75 Hz) it is sixty all the same. */
typedef struct RecordRate {
    uint32_t pictures; /* so many */
    uint32_t seconds;  /* in as many seconds */
    double refresh;    /* what of a picture's time one of the display's refreshes is */
} RecordRate;
/* Of a display with so many refreshes in so many seconds; 0: not known. */
RecordRate record_rate(uint32_t refreshes, uint32_t seconds);
/* How often frames are shown, from when `count` of them were (in 100 ns, in
 * order): the middle of the times between them, in thousandths of a hertz; 0
 * if that is not to be told. */
uint32_t record_measured_mhz(const int64_t *shown, unsigned count);

/* The game runs as fast as it does, and the display shows its frames at its
 * own moments. Every so-manyth of them is a picture of the video, as many
 * after the last one whatever the two clocks are apart by now: only what is
 * half a picture out goes a frame forward or back. Only a frame that is really
 * missing changes the count. */
typedef struct RecordClock {
    RecordRate rate;
    double out;        /* how long after its time the last picture was shown, in pictures */
    int64_t origin;    /* when the first frame was shown */
    int64_t last;      /* the last picture's number; -1 before the first */
    int64_t paused_at; /* 0: not paused */
} RecordClock;

typedef struct RecordStep {
    bool drop;       /* not this frame: one too many */
    int64_t repeats; /* the picture before it again, that many times, first */
    int64_t slot;    /* this picture's number */
} RecordStep;

void record_clock_init(RecordClock *clock, RecordRate rate);
bool record_clock_started(const RecordClock *clock);
/* A new frame, shown at `time`. */
RecordStep record_clock_frame(RecordClock *clock, int64_t time);
/* When the next frame that is to be a picture is worth waiting for; 0: at once.
 * Till then whatever is shown is not. */
int64_t record_clock_due(const RecordClock *clock);
/* Nothing new by `now`: how many pictures to repeat to keep up, from
 * clock->last + 1 before the call. It stays a little behind, for frames that
 * are on their way. */
int64_t record_clock_idle(RecordClock *clock, int64_t now);
/* While another program is in front nothing is recorded, and that time is not
 * in the video. */
void record_clock_pause(RecordClock *clock, int64_t now);
void record_clock_resume(RecordClock *clock, int64_t now);
/* Pauses, and takes back the pictures from `slot` on: they were made when
 * the other program may already have been in front. */
void record_clock_unwind(RecordClock *clock, int64_t slot, int64_t now);
/* A moment in the video's own time; negative before its beginning. */
int64_t record_clock_time(const RecordClock *clock, int64_t time);
int64_t record_slot_time(RecordRate rate, int64_t slot);

/* Sound comes in packets, with gaps where there is none. `written` frames are
 * in the video, the packet begins at `expected`: how much silence to put
 * before it, or how much of it has no place any more. What is out by less
 * than a fiftieth of a second is left so. */
typedef struct RecordAudioStep {
    uint32_t silence;
    uint32_t skip;
} RecordAudioStep;
RecordAudioStep record_audio_place(int64_t written, int64_t expected,
    uint32_t frames);

/* Windows mixes in floating point, and what is louder than a 16-bit sample
 * can be is rounded off rather than cut. Returns how many were. */
uint32_t record_sound_samples(const float *in, uint32_t count, int16_t *out);

/* The video's size: the display's, or as much of it as fits, even. */
bool record_fit(uint32_t width, uint32_t height, uint32_t most_width,
    uint32_t most_height, uint32_t *out_width, uint32_t *out_height);
uint32_t record_bitrate(uint32_t width, uint32_t height, RecordRate rate);

/* wo4k-YYYYMMDD-HHMMSS.mp4, in UTC like the logs and the screenshots. */
bool record_file_name(const SYSTEMTIME *time, wchar_t *out, size_t capacity);

/* A short tune as a WAV file in memory: two notes, of so many hertz.
 * Returns its size, 0 if it does not fit. */
size_t record_tone(uint8_t *out, size_t capacity, unsigned first,
    unsigned second);

#endif
