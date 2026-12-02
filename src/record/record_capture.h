/* The game's pictures, from DXGI desktop duplication, drawn into the video's
 * own. Exclusive fullscreen too: what the display shows is what is taken. */
#ifndef WO_RECORD_CAPTURE_H
#define WO_RECORD_CAPTURE_H

#include <stdbool.h>
#include <stdint.h>
#include <windows.h>
#include <d3d11.h>

typedef struct RecordCapture RecordCapture;

/* The display `window` is on (the primary one if NULL). NULL on failure, with
 * the reason in the log. */
RecordCapture *record_capture_open(HWND window);
ID3D11Device *record_capture_device(RecordCapture *capture);
void record_capture_size(const RecordCapture *capture, uint32_t *width,
    uint32_t *height);
/* The display's refreshes, so many in so many seconds; 0 and 0: not known. */
void record_capture_refresh(const RecordCapture *capture, uint32_t *refreshes,
    uint32_t *seconds);
/* What the pictures are drawn at. */
void record_capture_rate(RecordCapture *capture, uint32_t pictures,
    uint32_t seconds);
/* A new picture of the display within `wait` milliseconds? *shown is when it
 * was shown, in 100 ns units of the performance counter. It is kept apart
 * until record_capture_take. A change of display mode is got over here. */
bool record_capture_next(RecordCapture *capture, DWORD wait, int64_t *shown);
/* How many times the display changed so far. */
unsigned record_capture_changes(const RecordCapture *capture);
/* Takes the new picture: it is now the one that is drawn. */
void record_capture_take(RecordCapture *capture);
/* The picture as it is, in the video's size and colours. */
bool record_capture_draw(RecordCapture *capture, ID3D11Texture2D *picture,
    UINT slice, uint32_t width, uint32_t height);
void record_capture_close(RecordCapture *capture);

/* For the probe: no display; pictures of its own making. */
RecordCapture *record_capture_made_up(uint32_t width, uint32_t height);
void record_capture_paint(RecordCapture *capture, unsigned number);

#endif
