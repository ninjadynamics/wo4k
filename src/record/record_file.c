#include "record/record_file.h"

#include <codecapi.h>
#include <d3d10.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfreadwrite.h>
#include <mftransform.h>
#include <stdlib.h>
#include <string.h>

#include "record/record_core.h"
#include "record/record_log.h"

/* codecapi.h only has these where it declares COM classes. */
static const GUID record_rate_control = {0x1c0608e9, 0x370c, 0x4710,
    {0x8a, 0x58, 0xcb, 0x61, 0x81, 0xc4, 0x24, 0x23}};
static const GUID record_mean_rate = {0xf7222374, 0x2144, 0x4815,
    {0xb5, 0x50, 0xa3, 0x7f, 0x8e, 0x12, 0xee, 0x52}};
static const GUID record_most_rate = {0x9651eae4, 0x39b9, 0x4ebf,
    {0x85, 0xef, 0xd7, 0xf4, 0x44, 0xec, 0x74, 0x65}};
static const GUID record_gop = {0x95f31b26, 0x95a4, 0x41aa,
    {0x93, 0x03, 0x24, 0x6a, 0x7f, 0xc6, 0xee, 0xf1}};

/* Some pictures wait (record_capture.c), the rest are the encoder's. */
enum { PICTURES_FIRST = 10, PICTURES_MOST = 28 };

typedef HRESULT (WINAPI *StartupFn)(ULONG, DWORD);
typedef HRESULT (WINAPI *ShutdownFn)(void);
typedef HRESULT (WINAPI *CreateAttributesFn)(IMFAttributes **, UINT32);
typedef HRESULT (WINAPI *CreateMediaTypeFn)(IMFMediaType **);
typedef HRESULT (WINAPI *CreateSampleFn)(IMFSample **);
typedef HRESULT (WINAPI *CreateMemoryBufferFn)(DWORD, IMFMediaBuffer **);
typedef HRESULT (WINAPI *CreateManagerFn)(UINT *, IMFDXGIDeviceManager **);
typedef HRESULT (WINAPI *CreateAllocatorFn)(REFIID, void **);
typedef HRESULT (WINAPI *CreateWriterFn)(LPCWSTR, IMFByteStream *,
    IMFAttributes *, IMFSinkWriter **);

static struct {
    StartupFn startup;
    ShutdownFn shutdown;
    CreateAttributesFn create_attributes;
    CreateMediaTypeFn create_media_type;
    CreateSampleFn create_sample;
    CreateMemoryBufferFn create_memory_buffer;
    CreateManagerFn create_manager;
    CreateAllocatorFn create_allocator;
    CreateWriterFn create_writer;
} mf;

struct RecordFile {
    IMFDXGIDeviceManager *manager;
    IMFVideoSampleAllocatorEx *allocator;
    IMFSinkWriter *writer;
    CRITICAL_SECTION lock; /* of the writer */
    DWORD video;
    DWORD audio;
    uint32_t width;
    uint32_t height;
    RecordRate rate;
    int64_t pictures;
    bool failed;
};

typedef void (*AnyFunction)(void);

static AnyFunction symbol(HMODULE module, const char *name)
{
    return module != NULL ? (AnyFunction)GetProcAddress(module, name) : NULL;
}

/* Editions of Windows without its media features have neither DLL. */
static bool load(void)
{
    HMODULE plat = LoadLibraryExW(L"mfplat.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE rw = LoadLibraryExW(L"mfreadwrite.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    mf.startup = (StartupFn)symbol(plat, "MFStartup");
    mf.shutdown = (ShutdownFn)symbol(plat, "MFShutdown");
    mf.create_attributes = (CreateAttributesFn)symbol(plat, "MFCreateAttributes");
    mf.create_media_type = (CreateMediaTypeFn)symbol(plat, "MFCreateMediaType");
    mf.create_sample = (CreateSampleFn)symbol(plat, "MFCreateSample");
    mf.create_memory_buffer = (CreateMemoryBufferFn)symbol(plat, "MFCreateMemoryBuffer");
    mf.create_manager = (CreateManagerFn)symbol(plat, "MFCreateDXGIDeviceManager");
    mf.create_allocator = (CreateAllocatorFn)symbol(plat, "MFCreateVideoSampleAllocatorEx");
    mf.create_writer = (CreateWriterFn)symbol(rw, "MFCreateSinkWriterFromURL");
    return mf.startup != NULL && mf.shutdown != NULL &&
        mf.create_attributes != NULL && mf.create_media_type != NULL &&
        mf.create_sample != NULL && mf.create_memory_buffer != NULL &&
        mf.create_manager != NULL && mf.create_allocator != NULL &&
        mf.create_writer != NULL && SUCCEEDED(mf.startup(MF_VERSION, MFSTARTUP_LITE));
}

static void set_pair(IMFMediaType *type, const GUID *key, uint32_t high,
    uint32_t low)
{
    IMFMediaType_SetUINT64(type, key, ((UINT64)high << 32) | low);
}

static IMFMediaType *video_type(const GUID *subtype, uint32_t width,
    uint32_t height, RecordRate rate)
{
    IMFMediaType *type = NULL;
    if (FAILED(mf.create_media_type(&type))) {
        return NULL;
    }
    IMFMediaType_SetGUID(type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(type, &MF_MT_SUBTYPE, subtype);
    IMFMediaType_SetUINT32(type, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    set_pair(type, &MF_MT_FRAME_SIZE, width, height);
    set_pair(type, &MF_MT_FRAME_RATE, rate.pictures, rate.seconds);
    set_pair(type, &MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    IMFMediaType_SetUINT32(type, &MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
    IMFMediaType_SetUINT32(type, &MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
    IMFMediaType_SetUINT32(type, &MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
    IMFMediaType_SetUINT32(type, &MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
    return type;
}

static IMFMediaType *audio_type(const GUID *subtype)
{
    IMFMediaType *type = NULL;
    if (FAILED(mf.create_media_type(&type))) {
        return NULL;
    }
    IMFMediaType_SetGUID(type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(type, &MF_MT_SUBTYPE, subtype);
    IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, RECORD_AUDIO_RATE);
    IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_NUM_CHANNELS, 2);
    if (IsEqualGUID(subtype, &MFAudioFormat_AAC)) {
        IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
    } else {
        IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, RECORD_AUDIO_RATE * 4);
    }
    return type;
}

/* A key picture every two seconds, for seeking; more bits where a picture
 * needs them. An encoder that will not have it keeps its own ways. */
static IMFAttributes *encoder_settings(uint32_t rate, RecordRate pictures)
{
    IMFAttributes *settings = NULL;
    if (FAILED(mf.create_attributes(&settings, 4))) {
        return NULL;
    }
    IMFAttributes_SetUINT32(settings, &record_rate_control,
        eAVEncCommonRateControlMode_PeakConstrainedVBR);
    IMFAttributes_SetUINT32(settings, &record_mean_rate, rate);
    IMFAttributes_SetUINT32(settings, &record_most_rate, rate + rate / 2);
    IMFAttributes_SetUINT32(settings, &record_gop,
        (UINT32)(((uint64_t)pictures.pictures * 2 + pictures.seconds / 2) / pictures.seconds));
    return settings;
}

static HRESULT file_writer(RecordFile *file, const wchar_t *path, bool hardware,
    const char **what)
{
    IMFAttributes *options = NULL;
    IMFMediaType *out = NULL;
    IMFMediaType *in = NULL;
    IMFAttributes *settings = NULL;
    const uint32_t rate = record_bitrate(file->width, file->height, file->rate);
    *what = "MFCreateAttributes";
    HRESULT hr = mf.create_attributes(&options, 4);
    if (SUCCEEDED(hr)) {
        IMFAttributes_SetUINT32(options, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, hardware);
        /* It never waits in the capture's or the sound's thread. */
        IMFAttributes_SetUINT32(options, &MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
        IMFAttributes_SetGUID(options, &MF_TRANSCODE_CONTAINERTYPE, &MFTranscodeContainerType_MPEG4);
        if (hardware) {
            IMFAttributes_SetUnknown(options, &MF_SINK_WRITER_D3D_MANAGER, (IUnknown *)file->manager);
        }
        *what = "MFCreateSinkWriterFromURL";
        hr = mf.create_writer(path, NULL, options, &file->writer);
    }
    if (SUCCEEDED(hr)) {
        *what = "AddStream(video)";
        out = video_type(&MFVideoFormat_H264, file->width, file->height, file->rate);
        hr = out != NULL ? S_OK : E_OUTOFMEMORY;
    }
    if (SUCCEEDED(hr)) {
        IMFMediaType_SetUINT32(out, &MF_MT_AVG_BITRATE, rate);
        IMFMediaType_SetUINT32(out, &MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
        hr = IMFSinkWriter_AddStream(file->writer, out, &file->video);
    }
    if (SUCCEEDED(hr)) {
        *what = "SetInputMediaType(video)";
        in = video_type(&MFVideoFormat_NV12, file->width, file->height, file->rate);
        settings = encoder_settings(rate, file->rate);
        hr = in == NULL ? E_OUTOFMEMORY : IMFSinkWriter_SetInputMediaType(
            file->writer, file->video, in, settings);
        if (FAILED(hr) && in != NULL) {
            hr = IMFSinkWriter_SetInputMediaType(file->writer, file->video, in, NULL);
        }
    }
    if (out != NULL) {
        IMFMediaType_Release(out);
        out = NULL;
    }
    if (SUCCEEDED(hr)) {
        IMFMediaType *pcm = audio_type(&MFAudioFormat_PCM);
        out = audio_type(&MFAudioFormat_AAC);
        *what = "AddStream(audio)";
        hr = pcm == NULL || out == NULL ? E_OUTOFMEMORY
            : IMFSinkWriter_AddStream(file->writer, out, &file->audio);
        if (SUCCEEDED(hr)) {
            *what = "SetInputMediaType(audio)";
            hr = IMFSinkWriter_SetInputMediaType(file->writer, file->audio, pcm, NULL);
        }
        if (pcm != NULL) {
            IMFMediaType_Release(pcm);
        }
    }
    if (SUCCEEDED(hr)) {
        *what = "BeginWriting";
        hr = IMFSinkWriter_BeginWriting(file->writer);
    }
    if (SUCCEEDED(hr)) {
        IMFAttributes *pool = NULL;
        *what = "MFCreateVideoSampleAllocatorEx";
        hr = mf.create_allocator(&IID_IMFVideoSampleAllocatorEx, (void **)&file->allocator);
        if (SUCCEEDED(hr)) {
            hr = IMFVideoSampleAllocatorEx_SetDirectXManager(file->allocator, (IUnknown *)file->manager);
        }
        if (SUCCEEDED(hr)) {
            hr = mf.create_attributes(&pool, 2);
        }
        if (SUCCEEDED(hr)) {
            *what = "InitializeSampleAllocatorEx";
            IMFAttributes_SetUINT32(pool, &MF_SA_D3D11_BINDFLAGS, D3D11_BIND_RENDER_TARGET);
            IMFAttributes_SetUINT32(pool, &MF_SA_D3D11_USAGE, D3D11_USAGE_DEFAULT);
            hr = IMFVideoSampleAllocatorEx_InitializeSampleAllocatorEx(file->allocator,
                PICTURES_FIRST, PICTURES_MOST, pool, in);
            IMFAttributes_Release(pool);
        }
    }
    if (in != NULL) {
        IMFMediaType_Release(in);
    }
    if (out != NULL) {
        IMFMediaType_Release(out);
    }
    if (settings != NULL) {
        IMFAttributes_Release(settings);
    }
    if (options != NULL) {
        IMFAttributes_Release(options);
    }
    return hr;
}

static void file_drop(RecordFile *file)
{
    if (file->allocator != NULL) {
        IMFVideoSampleAllocatorEx_UninitializeSampleAllocator(file->allocator);
        IMFVideoSampleAllocatorEx_Release(file->allocator);
        file->allocator = NULL;
    }
    if (file->writer != NULL) {
        IMFSinkWriter_Release(file->writer);
        file->writer = NULL;
    }
}

RecordFile *record_file_open(const wchar_t *path, ID3D11Device *device,
    uint32_t width, uint32_t height, RecordRate rate)
{
    if (!load()) {
        record_log_failed("record_failed", "MFStartup", E_NOTIMPL);
        return NULL;
    }
    RecordFile *file = calloc(1, sizeof(*file));
    if (file == NULL) {
        return NULL;
    }
    InitializeCriticalSection(&file->lock);
    file->rate = rate;
    /* The encoder works on this device from threads of its own. */
    ID3D10Multithread *guard = NULL;
    if (SUCCEEDED(ID3D11Device_QueryInterface(device, &IID_ID3D10Multithread, (void **)&guard))) {
        ID3D10Multithread_SetMultithreadProtected(guard, TRUE);
        ID3D10Multithread_Release(guard);
    }
    const char *what = "MFCreateDXGIDeviceManager";
    UINT token = 0;
    HRESULT hr = mf.create_manager(&token, &file->manager);
    if (SUCCEEDED(hr)) {
        what = "ResetDevice";
        hr = IMFDXGIDeviceManager_ResetDevice(file->manager, (IUnknown *)device, token);
    }
    if (SUCCEEDED(hr)) {
        /* The card's encoder takes pictures of up to 4096; Windows' own is
         * asked for no more than 1080p, to keep up. */
        static const uint32_t most[2][2] = {{4096, 4096}, {1920, 1080}};
        for (int i = 0; i < 2; i++) {
            if (!record_fit(width, height, most[i][0], most[i][1], &file->width, &file->height)) {
                hr = E_INVALIDARG;
                break;
            }
            hr = file_writer(file, path, i == 0, &what);
            if (SUCCEEDED(hr)) {
                record_log_text("record_encoder", i == 0 ? L"hardware" : L"software");
                break;
            }
            record_log_failed("record_encoder_failed", what, hr);
            file_drop(file);
        }
    }
    if (FAILED(hr)) {
        record_log_failed("record_failed", what, hr);
        file_drop(file);
        if (file->manager != NULL) {
            IMFDXGIDeviceManager_Release(file->manager);
        }
        DeleteCriticalSection(&file->lock);
        free(file);
        mf.shutdown();
        return NULL;
    }
    return file;
}

uint32_t record_file_width(const RecordFile *file)
{
    return file->width;
}

uint32_t record_file_height(const RecordFile *file)
{
    return file->height;
}

bool record_file_picture(RecordFile *file, IMFSample **picture,
    ID3D11Texture2D **texture, UINT *slice)
{
    HRESULT hr = E_FAIL;
    *picture = NULL;
    *texture = NULL;
    for (int wait = 0; wait < 200; wait++) {
        hr = IMFVideoSampleAllocatorEx_AllocateSample(file->allocator, picture);
        if (hr != MF_E_SAMPLEALLOCATOR_EMPTY) {
            break;
        }
        Sleep(1);
    }
    IMFMediaBuffer *buffer = NULL;
    IMFDXGIBuffer *surface = NULL;
    IMF2DBuffer *plane = NULL;
    if (SUCCEEDED(hr)) {
        hr = IMFSample_GetBufferByIndex(*picture, 0, &buffer);
    }
    if (SUCCEEDED(hr) && SUCCEEDED(IMFMediaBuffer_QueryInterface(buffer, &IID_IMF2DBuffer, (void **)&plane))) {
        DWORD length = 0;
        if (SUCCEEDED(IMF2DBuffer_GetContiguousLength(plane, &length))) {
            IMFMediaBuffer_SetCurrentLength(buffer, length);
        }
        IMF2DBuffer_Release(plane);
    }
    if (SUCCEEDED(hr)) {
        hr = IMFMediaBuffer_QueryInterface(buffer, &IID_IMFDXGIBuffer, (void **)&surface);
    }
    if (SUCCEEDED(hr)) {
        hr = IMFDXGIBuffer_GetResource(surface, &IID_ID3D11Texture2D, (void **)texture);
    }
    if (SUCCEEDED(hr)) {
        hr = IMFDXGIBuffer_GetSubresourceIndex(surface, slice);
    }
    if (surface != NULL) {
        IMFDXGIBuffer_Release(surface);
    }
    if (buffer != NULL) {
        IMFMediaBuffer_Release(buffer);
    }
    if (FAILED(hr)) {
        record_log_failed("record_picture_failed", "AllocateSample", hr);
        if (*texture != NULL) {
            ID3D11Texture2D_Release(*texture);
            *texture = NULL;
        }
        if (*picture != NULL) {
            IMFSample_Release(*picture);
            *picture = NULL;
        }
    }
    return SUCCEEDED(hr);
}

static bool file_write(RecordFile *file, DWORD stream, IMFSample *sample)
{
    HRESULT hr = E_FAIL;
    EnterCriticalSection(&file->lock);
    if (!file->failed) {
        hr = IMFSinkWriter_WriteSample(file->writer, stream, sample);
        if (FAILED(hr)) {
            file->failed = true;
            record_log_failed("record_failed", stream == file->video
                ? "WriteSample(video)" : "WriteSample(audio)", hr);
        }
    }
    LeaveCriticalSection(&file->lock);
    return SUCCEEDED(hr);
}

bool record_file_video(RecordFile *file, IMFSample *picture, int64_t slot)
{
    int64_t time = record_slot_time(file->rate, slot);
    IMFSample_SetSampleTime(picture, time);
    IMFSample_SetSampleDuration(picture, record_slot_time(file->rate, slot + 1) - time);
    if (!file_write(file, file->video, picture)) {
        return false;
    }
    file->pictures++;
    return true;
}

bool record_file_audio(RecordFile *file, const int16_t *sound, uint32_t frames,
    int64_t at)
{
    while (frames != 0) {
        uint32_t count = frames < RECORD_AUDIO_RATE / 10 ? frames : RECORD_AUDIO_RATE / 10;
        IMFMediaBuffer *buffer = NULL;
        IMFSample *sample = NULL;
        BYTE *bytes = NULL;
        bool ok = SUCCEEDED(mf.create_memory_buffer(count * 4, &buffer)) &&
            SUCCEEDED(IMFMediaBuffer_Lock(buffer, &bytes, NULL, NULL));
        if (ok) {
            if (sound != NULL) {
                memcpy(bytes, sound, count * 4);
            } else {
                memset(bytes, 0, count * 4);
            }
            IMFMediaBuffer_Unlock(buffer);
            IMFMediaBuffer_SetCurrentLength(buffer, count * 4);
            ok = SUCCEEDED(mf.create_sample(&sample)) &&
                SUCCEEDED(IMFSample_AddBuffer(sample, buffer));
        }
        if (ok) {
            IMFSample_SetSampleTime(sample, at * RECORD_SECOND / RECORD_AUDIO_RATE);
            IMFSample_SetSampleDuration(sample, (int64_t)count * RECORD_SECOND / RECORD_AUDIO_RATE);
            ok = file_write(file, file->audio, sample);
        }
        if (sample != NULL) {
            IMFSample_Release(sample);
        }
        if (buffer != NULL) {
            IMFMediaBuffer_Release(buffer);
        }
        if (!ok) {
            return false;
        }
        at += count;
        frames -= count;
        if (sound != NULL) {
            sound += (size_t)count * 2;
        }
    }
    return true;
}

bool record_file_close(RecordFile *file)
{
    HRESULT hr = IMFSinkWriter_Finalize(file->writer);
    if (FAILED(hr)) {
        record_log_failed("record_failed", "Finalize", hr);
    }
    bool whole = SUCCEEDED(hr) && !file->failed && file->pictures != 0;
    file_drop(file);
    IMFDXGIDeviceManager_Release(file->manager);
    DeleteCriticalSection(&file->lock);
    free(file);
    mf.shutdown();
    return whole;
}
