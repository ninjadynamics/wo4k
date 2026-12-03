/* End-to-end checks of runtime/wo4k-video.exe --record, run from the repository root:
 * command-line errors, and the file --probe makes of two seconds of made-up
 * pictures and sound: H.264 of the right size, 120 pictures a sixtieth of a
 * second apart, and AAC sound as long. It opens no window and records no
 * display. Without a graphics card that does video (a virtual machine), the
 * file is not asked for.
 *
 * Files go to build\test-work\record-probe. */
#include <windows.h>
#include <d3d11.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WORK_DIR L"build\\test-work\\record-probe"
#define RECORDER L"runtime\\wo4k-video.exe"
#define RUN_TIMEOUT_MS 60000

static int failures;
#define CHECK(expression, message) \
    do { \
        if (!(expression)) { \
            fprintf(stderr, "FAIL: %s (%s:%d: %s)\n", message, __FILE__, __LINE__, #expression); \
            ++failures; \
        } \
    } while (0)

/* The exit code, or 0xffffffff. What the recorder writes goes to `log` when there is one
 * (it is a window program: without handles of its own it writes nowhere). */
static DWORD run_logged(const wchar_t *arguments, const wchar_t *log)
{
    wchar_t command[1024];
    STARTUPINFOW startup;
    PROCESS_INFORMATION child;
    SECURITY_ATTRIBUTES passed = {sizeof(passed), NULL, TRUE};
    HANDLE out = INVALID_HANDLE_VALUE;
    DWORD code = 0xffffffff;
    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_FORCEOFFFEEDBACK;
    if (_snwprintf(command, 1024, L"\"%ls\" --record %ls", RECORDER, arguments) < 0) {
        return code;
    }
    command[1023] = L'\0';
    if (log != NULL) {
        out = CreateFileW(log, GENERIC_WRITE, FILE_SHARE_READ, &passed, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    if (out != INVALID_HANDLE_VALUE) {
        startup.dwFlags |= STARTF_USESTDHANDLES;
        startup.hStdInput = NULL;
        startup.hStdOutput = startup.hStdError = out;
    }
    BOOL started = CreateProcessW(RECORDER, command, NULL, NULL, out != INVALID_HANDLE_VALUE, 0, NULL, NULL,
        &startup, &child);
    if (out != INVALID_HANDLE_VALUE) {
        CloseHandle(out);
    }
    if (!started) {
        return code;
    }
    if (WaitForSingleObject(child.hProcess, RUN_TIMEOUT_MS) == WAIT_OBJECT_0) {
        GetExitCodeProcess(child.hProcess, &code);
    } else {
        TerminateProcess(child.hProcess, 99);
    }
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return code;
}

static DWORD run(const wchar_t *arguments)
{
    return run_logged(arguments, NULL);
}

/* Whether what the recorder wrote holds `text`. */
static bool log_says(const wchar_t *log, const char *text)
{
    char all[4096];
    DWORD got = 0;
    HANDLE in = CreateFileW(log, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (in == INVALID_HANDLE_VALUE) {
        return false;
    }
    BOOL read = ReadFile(in, all, sizeof(all) - 1, &got, NULL);
    CloseHandle(in);
    all[read ? got : 0] = '\0';
    return strstr(all, text) != NULL;
}

/* After a failed recording: its exit code and what it wrote, so a build machine's log says why. */
static void show_log(const wchar_t *log, DWORD code)
{
    char text[4096];
    DWORD got = 0;
    HANDLE in = CreateFileW(log, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    fprintf(stderr, "  the recorder exited with %lu; it wrote:\n", (unsigned long)code);
    if (in != INVALID_HANDLE_VALUE) {
        if (ReadFile(in, text, sizeof(text) - 1, &got, NULL)) {
            text[got] = '\0';
            fprintf(stderr, "%s\n", got != 0 ? text : "  (nothing)");
        }
        CloseHandle(in);
    } else {
        fprintf(stderr, "  (no log)\n");
    }
}

static bool has_video_device(void)
{
    typedef HRESULT (WINAPI *CreateFn)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT,
        const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
    typedef void (*AnyFunction)(void);
    HMODULE module = LoadLibraryW(L"d3d11.dll");
    CreateFn create = module != NULL ? (CreateFn)(AnyFunction)GetProcAddress(module, "D3D11CreateDevice") : NULL;
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *context = NULL;
    /* The device the recorder asks for (record_capture.c). */
    if (create == NULL || LoadLibraryW(L"mfplat.dll") == NULL || LoadLibraryW(L"mfreadwrite.dll") == NULL ||
        FAILED(create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, NULL, 0,
            D3D11_SDK_VERSION, &device, NULL, &context))) {
        return false;
    }
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(device);
    return true;
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* A box inside another's contents; its contents and their size. */
static const uint8_t *box(const uint8_t *in, size_t size, const char *name, unsigned number, size_t *found)
{
    size_t at = 0;
    while (in != NULL && at + 8 <= size) {
        uint64_t length = be32(in + at);
        size_t header = 8;
        if (length == 1 && at + 16 <= size) {
            length = (uint64_t)be32(in + at + 8) << 32 | be32(in + at + 12);
            header = 16;
        }
        if (length < header || length > size - at) {
            return NULL;
        }
        if (memcmp(in + at + 4, name, 4) == 0 && number-- == 0) {
            *found = (size_t)length - header;
            return in + at + header;
        }
        at += (size_t)length;
    }
    return NULL;
}

typedef struct Track {
    char kind[5];
    uint32_t samples;
    uint32_t scale;
    uint64_t duration;
    bool even; /* all samples as long */
    unsigned width, height;
} Track;

static bool track_read(const uint8_t *moov, size_t moov_size, unsigned number, Track *track)
{
    size_t trak_size = 0, mdia_size = 0, minf_size = 0, stbl_size = 0, size = 0;
    memset(track, 0, sizeof(*track));
    const uint8_t *trak = box(moov, moov_size, "trak", number, &trak_size);
    const uint8_t *mdia = trak != NULL ? box(trak, trak_size, "mdia", 0, &mdia_size) : NULL;
    const uint8_t *minf = mdia != NULL ? box(mdia, mdia_size, "minf", 0, &minf_size) : NULL;
    const uint8_t *stbl = minf != NULL ? box(minf, minf_size, "stbl", 0, &stbl_size) : NULL;
    if (stbl == NULL) {
        return false;
    }
    const uint8_t *mdhd = box(mdia, mdia_size, "mdhd", 0, &size);
    if (mdhd != NULL && size >= 24) {
        track->scale = mdhd[0] == 1 ? be32(mdhd + 20) : be32(mdhd + 12);
    }
    const uint8_t *stsd = box(stbl, stbl_size, "stsd", 0, &size);
    if (stsd != NULL && size >= 44) {
        memcpy(track->kind, stsd + 12, 4);
        track->width = (unsigned)stsd[40] << 8 | stsd[41];
        track->height = (unsigned)stsd[42] << 8 | stsd[43];
    }
    const uint8_t *stsz = box(stbl, stbl_size, "stsz", 0, &size);
    if (stsz != NULL && size >= 12) {
        track->samples = be32(stsz + 8);
    }
    const uint8_t *stts = box(stbl, stbl_size, "stts", 0, &size);
    if (stts != NULL && size >= 8) {
        uint32_t entries = be32(stts + 4);
        uint32_t least = UINT32_MAX, most = 0;
        for (uint32_t i = 0; i < entries && 16 + (size_t)i * 8 <= size; i++) {
            uint32_t count = be32(stts + 8 + i * 8);
            uint32_t delta = be32(stts + 12 + i * 8);
            track->duration += (uint64_t)count * delta;
            least = delta < least ? delta : least;
            most = delta > most ? delta : most;
        }
        /* A sixtieth of a second may not be a whole number of the units. */
        track->even = entries != 0 && most - least <= 1 + track->scale / 10000;
    }
    return true;
}

static void check_file(const wchar_t *path, unsigned pictures)
{
    HANDLE handle = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER length;
    length.QuadPart = 0;
    DWORD got = 0;
    uint8_t *file = NULL;
    CHECK(handle != INVALID_HANDLE_VALUE && GetFileSizeEx(handle, &length), "the probe's file exists");
    if (handle == INVALID_HANDLE_VALUE) {
        return;
    }
    if (length.QuadPart > 0 && length.QuadPart < 64 << 20) {
        file = malloc((size_t)length.QuadPart);
    }
    bool read = file != NULL && ReadFile(handle, file, (DWORD)length.QuadPart, &got, NULL) &&
        got == (DWORD)length.QuadPart;
    CloseHandle(handle);
    CHECK(read, "the probe's file can be read");
    size_t size = 0;
    const uint8_t *moov = read ? box(file, got, "moov", 0, &size) : NULL;
    CHECK(read && box(file, got, "ftyp", 0, &size) != NULL, "it is an MP4 file");
    moov = read ? box(file, got, "moov", 0, &size) : NULL;
    CHECK(moov != NULL, "it is whole");
    bool video = false;
    bool sound = false;
    Track track;
    for (unsigned i = 0; moov != NULL && track_read(moov, size, i, &track); i++) {
        double seconds = track.scale != 0 ? (double)track.duration / track.scale : 0;
        if (strcmp(track.kind, "avc1") == 0) {
            video = true;
            CHECK(track.width == 1280 && track.height == 720, "the pictures' size");
            CHECK(track.samples == pictures, "every picture is there");
            CHECK(track.even, "as many pictures a second as asked, evenly");
            CHECK(seconds > 1.97 && seconds < 2.03, "the video's length");
        } else if (strcmp(track.kind, "mp4a") == 0) {
            sound = true;
            CHECK(seconds > 1.95 && seconds < 2.15, "the sound's length");
        }
        printf("track %u: %s, %u samples, %.3f s\n", i, track.kind, (unsigned)track.samples, seconds);
    }
    CHECK(video, "H.264 video");
    CHECK(sound, "AAC sound");
    free(file);
}

int main(void)
{
    CreateDirectoryW(L"build\\test-work", NULL);
    CreateDirectoryW(WORK_DIR, NULL);
    CHECK(run(L"") == 2, "no arguments");
    CHECK(run(L"--game-root C:\\ --game-pid 1") == 2, "no stop event");
    CHECK(run(L"--nonsense 1") == 2, "an unknown option");
    const bool device = has_video_device();
    DWORD code = 0;
    if (device) {
        DeleteFileW(WORK_DIR L"\\probe.mp4");
        code = run_logged(L"--quiet --probe " WORK_DIR L"\\probe.mp4", WORK_DIR L"\\probe.log");
    }
    /* The recorder loads only from System32 and may still be refused the device this process got
     * (GitHub's runner: D3D11CreateDevice 0x80004002); what it says decides, not this process. */
    const bool no_device = code != 0 && log_says(WORK_DIR L"\\probe.log", "\"call\":\"D3D11CreateDevice\"");
    if (no_device) {
        show_log(WORK_DIR L"\\probe.log", code);
    }
    if (device && !no_device) {
        CHECK(code == 0, "the probe records");
        if (code != 0) {
            show_log(WORK_DIR L"\\probe.log", code);
        }
        check_file(WORK_DIR L"\\probe.mp4", 120);
        /* Of a 165 Hz display: fifty-five a second, each three refreshes after the last. */
        DeleteFileW(WORK_DIR L"\\probe55.mp4");
        code = run_logged(L"--quiet --probe " WORK_DIR L"\\probe55.mp4 --probe-refresh 165", WORK_DIR L"\\probe55.log");
        CHECK(code == 0, "the probe records at 55");
        if (code != 0) {
            show_log(WORK_DIR L"\\probe55.log", code);
        }
        check_file(WORK_DIR L"\\probe55.mp4", 110);
    } else if (no_device) {
        printf("SKIP: the recorder is refused a graphics device here; the file is not made.\n");
    } else {
        printf("SKIP: no graphics card that does video; the file is not made.\n");
    }
    if (failures == 0) {
        printf("PASS: wo4k-video.exe's command line and the file it makes.\n");
    }
    return failures != 0;
}
