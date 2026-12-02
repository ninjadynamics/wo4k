/* The game's sound, from a thread of its own: what its process (and the movie
 * player it starts) plays, or everything the default device plays where
 * Windows cannot tell them apart. 48 kHz, 16-bit stereo. */
#ifndef WO_RECORD_SOUND_H
#define WO_RECORD_SOUND_H

#include <stdbool.h>
#include <stdint.h>
#include <windows.h>

typedef struct RecordSound RecordSound;

/* Called in the sound's thread: `frames` of sound that began at `time` (100 ns
 * units of the performance counter); NULL is silence, and no frames at all
 * says only that it is now `time`. */
typedef void (*RecordSoundFn)(void *context, const int16_t *sound,
    uint32_t frames, int64_t time);

/* Where no sound can be had, the thread goes on telling the time. */
RecordSound *record_sound_start(uint32_t process, RecordSoundFn take,
    void *context);
/* Returns once the thread has ended. */
void record_sound_stop(RecordSound *sound);

#endif
