#include "record/record_sound.h"

#include <windows.h>
/* No library of MinGW has the audio devices' IDs: they are made here. */
#include <initguid.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <objidl.h>
#include <stdlib.h>
#include <string.h>

#include "record/record_core.h"
#include "record/record_log.h"

struct RecordSound {
    HANDLE thread;
    HANDLE stop;
    uint32_t process;
    RecordSoundFn take;
    void *context;
    int64_t frequency;
    uint64_t loud;
    bool began;
};

/* audioclientactivationparams.h, which MinGW does not have. */
typedef struct LoopbackParams {
    int activation; /* 1: process loopback */
    DWORD process;
    int mode;       /* 0: the process and what it started */
} LoopbackParams;
#define LOOPBACK_DEVICE L"VAD\\Process_Loopback"

typedef HRESULT (WINAPI *ActivateFn)(LPCWSTR, REFIID, PROPVARIANT *,
    IActivateAudioInterfaceCompletionHandler *,
    IActivateAudioInterfaceAsyncOperation **);
typedef void (*AnyFunction)(void);

/* The answer comes in a thread of Windows' own. */
typedef struct Answer {
    IActivateAudioInterfaceCompletionHandler handler;
    volatile LONG references;
    HANDLE done;
    HRESULT result;
    IAudioClient *client;
} Answer;

static HRESULT STDMETHODCALLTYPE answer_query(IActivateAudioInterfaceCompletionHandler *self,
    REFIID id, void **out)
{
    if (IsEqualGUID(id, &IID_IUnknown) || IsEqualGUID(id, &IID_IAgileObject) ||
        IsEqualGUID(id, &IID_IActivateAudioInterfaceCompletionHandler)) {
        *out = self;
        IActivateAudioInterfaceCompletionHandler_AddRef(self);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE answer_add(IActivateAudioInterfaceCompletionHandler *self)
{
    return (ULONG)InterlockedIncrement(&((Answer *)(void *)self)->references);
}

static ULONG STDMETHODCALLTYPE answer_release(IActivateAudioInterfaceCompletionHandler *self)
{
    Answer *answer = (Answer *)(void *)self;
    LONG left = InterlockedDecrement(&answer->references);
    if (left == 0) {
        if (answer->client != NULL) {
            IAudioClient_Release(answer->client);
        }
        CloseHandle(answer->done);
        free(answer);
    }
    return (ULONG)left;
}

static HRESULT STDMETHODCALLTYPE answer_completed(IActivateAudioInterfaceCompletionHandler *self,
    IActivateAudioInterfaceAsyncOperation *operation)
{
    Answer *answer = (Answer *)(void *)self;
    HRESULT result = E_FAIL;
    IUnknown *object = NULL;
    HRESULT hr = IActivateAudioInterfaceAsyncOperation_GetActivateResult(operation, &result, &object);
    if (SUCCEEDED(hr)) {
        hr = result;
    }
    if (SUCCEEDED(hr)) {
        hr = object != NULL ? IUnknown_QueryInterface(object, &IID_IAudioClient, (void **)&answer->client) : E_FAIL;
    }
    if (object != NULL) {
        IUnknown_Release(object);
    }
    answer->result = hr;
    SetEvent(answer->done);
    return S_OK;
}

static IActivateAudioInterfaceCompletionHandlerVtbl answer_table = {
    answer_query, answer_add, answer_release, answer_completed};

static void sound_format(WAVEFORMATEX *format)
{
    memset(format, 0, sizeof(*format));
    format->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    format->nChannels = 2;
    format->nSamplesPerSec = RECORD_AUDIO_RATE;
    format->wBitsPerSample = 32;
    format->nBlockAlign = 8;
    format->nAvgBytesPerSec = RECORD_AUDIO_RATE * 8;
}

/* Windows 10 of 2020 on. */
static HRESULT sound_of_process(uint32_t process, HANDLE ready, IAudioClient **client)
{
    HMODULE module = LoadLibraryExW(L"mmdevapi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ActivateFn activate = module != NULL
        ? (ActivateFn)(AnyFunction)GetProcAddress(module, "ActivateAudioInterfaceAsync") : NULL;
    Answer *answer = activate != NULL ? calloc(1, sizeof(*answer)) : NULL;
    if (answer == NULL) {
        return E_NOTIMPL;
    }
    answer->handler.lpVtbl = &answer_table;
    answer->references = 1;
    answer->done = CreateEventW(NULL, TRUE, FALSE, NULL);
    LoopbackParams params = {1, process, 0};
    PROPVARIANT variant;
    memset(&variant, 0, sizeof(variant));
    variant.vt = VT_BLOB;
    variant.blob.cbSize = sizeof(params);
    variant.blob.pBlobData = (BYTE *)&params;
    IActivateAudioInterfaceAsyncOperation *operation = NULL;
    HRESULT hr = activate(LOOPBACK_DEVICE, &IID_IAudioClient, &variant, &answer->handler, &operation);
    if (SUCCEEDED(hr)) {
        hr = WaitForSingleObject(answer->done, 3000) == WAIT_OBJECT_0 ? answer->result : E_ABORT;
    }
    if (SUCCEEDED(hr)) {
        *client = answer->client;
        answer->client = NULL;
    }
    if (operation != NULL) {
        IActivateAudioInterfaceAsyncOperation_Release(operation);
    }
    IActivateAudioInterfaceCompletionHandler_Release(&answer->handler);
    if (FAILED(hr)) {
        return hr;
    }
    WAVEFORMATEX format;
    sound_format(&format);
    hr = IAudioClient_Initialize(*client, AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 2000000, 0, &format, NULL);
    if (SUCCEEDED(hr)) {
        hr = IAudioClient_SetEventHandle(*client, ready);
    }
    if (FAILED(hr)) {
        IAudioClient_Release(*client);
        *client = NULL;
    }
    return hr;
}

static HRESULT sound_of_device(IAudioClient **client)
{
    IMMDeviceEnumerator *devices = NULL;
    IMMDevice *device = NULL;
    WAVEFORMATEX format;
    sound_format(&format);
    HRESULT hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator,
        (void **)&devices);
    if (SUCCEEDED(hr)) {
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(devices, eRender, eConsole, &device);
    }
    if (SUCCEEDED(hr)) {
        hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)client);
    }
    if (SUCCEEDED(hr)) {
        hr = IAudioClient_Initialize(*client, AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
            2000000, 0, &format, NULL);
        if (FAILED(hr)) {
            IAudioClient_Release(*client);
            *client = NULL;
        }
    }
    if (device != NULL) {
        IMMDevice_Release(device);
    }
    if (devices != NULL) {
        IMMDeviceEnumerator_Release(devices);
    }
    return hr;
}

static int64_t sound_now(const RecordSound *sound)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart / sound->frequency * RECORD_SECOND +
        now.QuadPart % sound->frequency * RECORD_SECOND / sound->frequency;
}

static void sound_hand(RecordSound *sound, const float *in, uint32_t frames, int64_t time)
{
    int16_t out[960 * 2];
    while (frames != 0) {
        const uint32_t count = frames < 960 ? frames : 960;
        if (in != NULL) {
            sound->loud += record_sound_samples(in, count * 2, out);
            in += (size_t)count * 2;
        }
        sound->take(sound->context, in != NULL ? out : NULL, count, time);
        time += (int64_t)count * RECORD_SECOND / RECORD_AUDIO_RATE;
        frames -= count;
    }
}

/* Hands on all that has come. */
static HRESULT sound_drain(RecordSound *sound, IAudioCaptureClient *packets)
{
    UINT32 size = 0;
    HRESULT hr;
    while (SUCCEEDED(hr = IAudioCaptureClient_GetNextPacketSize(packets, &size)) && size != 0) {
        BYTE *data = NULL;
        UINT32 frames = 0;
        DWORD flags = 0;
        UINT64 position = 0;
        UINT64 time = 0;
        hr = IAudioCaptureClient_GetBuffer(packets, &data, &frames, &flags, &position, &time);
        if (FAILED(hr)) {
            break;
        }
        if (frames != 0 && !(flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR)) {
            const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            if (!sound->began) {
                sound->began = true;
                record_log_number("record_sound_behind_us", (sound_now(sound) - (int64_t)time) / 10);
            }
            sound_hand(sound, silent ? NULL : (const float *)(const void *)data, frames, (int64_t)time);
        }
        IAudioCaptureClient_ReleaseBuffer(packets, frames);
    }
    return hr;
}

static DWORD WINAPI sound_thread(void *argument)
{
    RecordSound *sound = argument;
    HANDLE ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    HANDLE events[2] = {sound->stop, ready};
    IAudioClient *client = NULL;
    IAudioCaptureClient *packets = NULL;
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    sound->frequency = frequency.QuadPart;
    const bool com = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    const char *from = "process";
    HRESULT hr = sound_of_process(sound->process, ready, &client);
    if (FAILED(hr)) {
        record_log_failed("record_process_sound_failed", from, hr);
        from = "device";
        hr = sound_of_device(&client);
    }
    if (SUCCEEDED(hr)) {
        hr = IAudioClient_GetService(client, &IID_IAudioCaptureClient, (void **)&packets);
    }
    if (SUCCEEDED(hr)) {
        hr = IAudioClient_Start(client);
    }
    bool live = SUCCEEDED(hr);
    if (live) {
        record_log_text("record_sound", strcmp(from, "process") == 0 ? L"process" : L"device");
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    } else {
        record_log_failed("record_no_sound", from, hr);
    }
    while (WaitForMultipleObjects(2, events, FALSE, 10) != WAIT_OBJECT_0) {
        if (live) {
            hr = sound_drain(sound, packets);
            if (FAILED(hr)) {
                /* The device went away. */
                record_log_failed("record_sound_lost", from, hr);
                live = false;
            }
        }
        sound->take(sound->context, NULL, 0, sound_now(sound));
    }
    record_log_number("record_sound_loud", (int64_t)sound->loud);
    if (client != NULL) {
        IAudioClient_Stop(client);
        if (packets != NULL) {
            IAudioCaptureClient_Release(packets);
        }
        IAudioClient_Release(client);
    }
    if (com) {
        CoUninitialize();
    }
    CloseHandle(ready);
    return 0;
}

RecordSound *record_sound_start(uint32_t process, RecordSoundFn take,
    void *context)
{
    RecordSound *sound = calloc(1, sizeof(*sound));
    if (sound == NULL) {
        return NULL;
    }
    sound->process = process;
    sound->take = take;
    sound->context = context;
    sound->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    sound->thread = sound->stop != NULL ? CreateThread(NULL, 0, sound_thread, sound, 0, NULL) : NULL;
    if (sound->thread == NULL) {
        if (sound->stop != NULL) {
            CloseHandle(sound->stop);
        }
        free(sound);
        return NULL;
    }
    return sound;
}

void record_sound_stop(RecordSound *sound)
{
    if (sound == NULL) {
        return;
    }
    SetEvent(sound->stop);
    WaitForSingleObject(sound->thread, INFINITE);
    CloseHandle(sound->thread);
    CloseHandle(sound->stop);
    free(sound);
}
