/* The MP4 file: H.264 video, of even pictures, by the graphics card's
 * encoder (Windows' own where there is none), and AAC sound. */
#ifndef WO_RECORD_FILE_H
#define WO_RECORD_FILE_H

#include <stdbool.h>
#include <stdint.h>
#include <windows.h>
#include <d3d11.h>
#include <mfidl.h>

#include "record/record_core.h"

typedef struct RecordFile RecordFile;

/* Pictures of width x height are to come, on this device. NULL on failure,
 * with the reason in the log. The video is the same size, or smaller where
 * the encoder has a limit. */
RecordFile *record_file_open(const wchar_t *path, ID3D11Device *device,
    uint32_t width, uint32_t height, RecordRate rate);
uint32_t record_file_width(const RecordFile *file);
uint32_t record_file_height(const RecordFile *file);

/* An empty picture to draw into: its NV12 texture and which slice of it.
 * Waits while the encoder has all of them. The caller releases both. */
bool record_file_picture(RecordFile *file, IMFSample **picture,
    ID3D11Texture2D **texture, UINT *slice);
/* Any thread. The caller keeps its reference. */
bool record_file_video(RecordFile *file, IMFSample *picture, int64_t slot);
/* 16-bit stereo, from sound frame `at` of the video on; NULL is silence. */
bool record_file_audio(RecordFile *file, const int16_t *sound, uint32_t frames,
    int64_t at);
/* Finishes the file. False: it is not whole. */
bool record_file_close(RecordFile *file);

#endif
