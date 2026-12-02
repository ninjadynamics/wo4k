#include "record/record_capture.h"

#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <dxgi1_4.h>
#include <stdlib.h>
#include <string.h>

#include "record/record_core.h"
#include "record/record_log.h"

struct RecordCapture {
    ID3D11Device *device;
    ID3D11DeviceContext *context;
    IDXGIOutput1 *output;
    IDXGIOutputDuplication *duplication;
    ID3D11Texture2D *fresh;  /* as acquired */
    ID3D11Texture2D *copy;   /* as taken */
    uint32_t width, height;  /* the display's, at first */
    uint32_t refreshes, seconds;
    uint32_t pictures, pictures_seconds; /* the video's */
    uint32_t copy_width, copy_height;
    ID3D11VideoDevice *video_device;
    ID3D11VideoContext *video;
    ID3D11VideoProcessorEnumerator *ways;
    ID3D11VideoProcessor *processor;
    ID3D11VideoProcessorInputView *input;
    uint32_t out_width, out_height; /* the processor's */
    ULONGLONG retry_at;
    unsigned lost;
    bool holding;
    bool draw_failed;
    int64_t frequency;
};

typedef HRESULT (WINAPI *CreateDeviceFn)(IDXGIAdapter *, D3D_DRIVER_TYPE,
    HMODULE, UINT, const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **,
    D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
typedef HRESULT (WINAPI *CreateFactoryFn)(REFIID, void **);
typedef void (*AnyFunction)(void);

static AnyFunction symbol(const wchar_t *library, const char *name)
{
    HMODULE module = LoadLibraryExW(library, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return module != NULL ? (AnyFunction)GetProcAddress(module, name) : NULL;
}

static HRESULT capture_device(RecordCapture *capture, IDXGIAdapter *adapter)
{
    CreateDeviceFn create = (CreateDeviceFn)symbol(L"d3d11.dll", "D3D11CreateDevice");
    if (create == NULL) {
        return E_NOTIMPL;
    }
    HRESULT hr = create(adapter, adapter != NULL ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
        NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
        NULL, 0, D3D11_SDK_VERSION, &capture->device, NULL, &capture->context);
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_QueryInterface(capture->device, &IID_ID3D11VideoDevice, (void **)&capture->video_device);
    }
    if (SUCCEEDED(hr)) {
        hr = ID3D11DeviceContext_QueryInterface(capture->context, &IID_ID3D11VideoContext, (void **)&capture->video);
    }
    return hr;
}

/* The display's own graphics card: no other can duplicate it. */
static HRESULT capture_output(RecordCapture *capture, HWND window)
{
    CreateFactoryFn create = (CreateFactoryFn)symbol(L"dxgi.dll", "CreateDXGIFactory1");
    const POINT corner = {0, 0};
    HMONITOR monitor = window != NULL ? MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY)
                                      : MonitorFromPoint(corner, MONITOR_DEFAULTTOPRIMARY);
    IDXGIFactory1 *factory = NULL;
    IDXGIAdapter1 *adapter = NULL;
    HRESULT hr = create != NULL ? create(&IID_IDXGIFactory1, (void **)&factory) : E_NOTIMPL;
    for (UINT i = 0; SUCCEEDED(hr) && capture->output == NULL &&
         IDXGIFactory1_EnumAdapters1(factory, i, &adapter) == S_OK; i++) {
        IDXGIOutput *output = NULL;
        for (UINT k = 0; capture->output == NULL &&
             IDXGIAdapter1_EnumOutputs(adapter, k, &output) == S_OK; k++) {
            DXGI_OUTPUT_DESC desc;
            if (SUCCEEDED(IDXGIOutput_GetDesc(output, &desc)) && desc.Monitor == monitor) {
                hr = IDXGIOutput_QueryInterface(output, &IID_IDXGIOutput1, (void **)&capture->output);
                if (SUCCEEDED(hr)) {
                    hr = capture_device(capture, (IDXGIAdapter *)adapter);
                }
            }
            IDXGIOutput_Release(output);
        }
        IDXGIAdapter1_Release(adapter);
    }
    if (factory != NULL) {
        IDXGIFactory1_Release(factory);
    }
    if (SUCCEEDED(hr) && capture->output == NULL) {
        hr = DXGI_ERROR_NOT_FOUND;
    }
    return hr;
}

static void capture_release(RecordCapture *capture)
{
    if (capture->fresh != NULL) {
        ID3D11Texture2D_Release(capture->fresh);
        capture->fresh = NULL;
    }
    if (capture->holding) {
        IDXGIOutputDuplication_ReleaseFrame(capture->duplication);
        capture->holding = false;
    }
}

static void capture_stop(RecordCapture *capture)
{
    capture_release(capture);
    if (capture->duplication != NULL) {
        IDXGIOutputDuplication_Release(capture->duplication);
        capture->duplication = NULL;
    }
}

static HRESULT capture_start(RecordCapture *capture)
{
    DXGI_OUTDUPL_DESC desc;
    HRESULT hr = IDXGIOutput1_DuplicateOutput(capture->output, (IUnknown *)capture->device, &capture->duplication);
    if (FAILED(hr)) {
        capture->duplication = NULL;
    } else if (capture->width == 0) {
        IDXGIOutputDuplication_GetDesc(capture->duplication, &desc);
        capture->width = desc.ModeDesc.Width;
        capture->height = desc.ModeDesc.Height;
        capture->refreshes = desc.ModeDesc.RefreshRate.Numerator;
        capture->seconds = desc.ModeDesc.RefreshRate.Denominator;
    }
    return hr;
}

static RecordCapture *capture_new(void)
{
    RecordCapture *capture = calloc(1, sizeof(*capture));
    LARGE_INTEGER frequency;
    if (capture != NULL) {
        QueryPerformanceFrequency(&frequency);
        capture->frequency = frequency.QuadPart;
    }
    return capture;
}

RecordCapture *record_capture_open(HWND window)
{
    RecordCapture *capture = capture_new();
    if (capture == NULL) {
        return NULL;
    }
    const char *what = "display";
    HRESULT hr = capture_output(capture, window);
    if (SUCCEEDED(hr)) {
        what = "DuplicateOutput";
        /* The display may be changing its mode just now. */
        for (int i = 0; i < 40; i++) {
            hr = capture_start(capture);
            if (SUCCEEDED(hr)) {
                break;
            }
            Sleep(50);
        }
    }
    if (FAILED(hr)) {
        record_log_failed("record_failed", what, hr);
        record_capture_close(capture);
        return NULL;
    }
    return capture;
}

ID3D11Device *record_capture_device(RecordCapture *capture)
{
    return capture->device;
}

void record_capture_size(const RecordCapture *capture, uint32_t *width,
    uint32_t *height)
{
    *width = capture->width;
    *height = capture->height;
}

void record_capture_refresh(const RecordCapture *capture, uint32_t *refreshes,
    uint32_t *seconds)
{
    *refreshes = capture->refreshes;
    *seconds = capture->seconds;
}

void record_capture_rate(RecordCapture *capture, uint32_t pictures,
    uint32_t seconds)
{
    capture->pictures = pictures;
    capture->pictures_seconds = seconds;
}

bool record_capture_next(RecordCapture *capture, DWORD wait, int64_t *shown)
{
    capture_release(capture);
    if (capture->duplication == NULL) {
        if (GetTickCount64() < capture->retry_at || FAILED(capture_start(capture))) {
            if (GetTickCount64() >= capture->retry_at) {
                capture->retry_at = GetTickCount64() + 20;
            }
            Sleep(wait < 5 ? wait : 5);
            return false;
        }
    }
    DXGI_OUTDUPL_FRAME_INFO info;
    IDXGIResource *resource = NULL;
    HRESULT hr = IDXGIOutputDuplication_AcquireNextFrame(capture->duplication, wait, &info, &resource);
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
        return false;
    }
    if (FAILED(hr)) {
        /* Another display mode, another fullscreen program, the lock screen. */
        if (capture->lost++ < 20) {
            record_log_failed("record_display_changed", "AcquireNextFrame", hr);
        }
        capture_stop(capture);
        capture->retry_at = 0;
        return false;
    }
    capture->holding = true;
    /* Without a time only the pointer moved. */
    bool fresh = info.LastPresentTime.QuadPart != 0 &&
        SUCCEEDED(IDXGIResource_QueryInterface(resource, &IID_ID3D11Texture2D, (void **)&capture->fresh));
    IDXGIResource_Release(resource);
    if (!fresh) {
        capture_release(capture);
        return false;
    }
    const int64_t whole = info.LastPresentTime.QuadPart / capture->frequency;
    const int64_t rest = info.LastPresentTime.QuadPart % capture->frequency;
    *shown = whole * RECORD_SECOND + rest * RECORD_SECOND / capture->frequency;
    return true;
}

unsigned record_capture_changes(const RecordCapture *capture)
{
    return capture->lost;
}

static void capture_no_processor(RecordCapture *capture)
{
    if (capture->input != NULL) {
        ID3D11VideoProcessorInputView_Release(capture->input);
        capture->input = NULL;
    }
    if (capture->processor != NULL) {
        ID3D11VideoProcessor_Release(capture->processor);
        capture->processor = NULL;
    }
    if (capture->ways != NULL) {
        ID3D11VideoProcessorEnumerator_Release(capture->ways);
        capture->ways = NULL;
    }
}

static bool capture_copy(RecordCapture *capture, const D3D11_TEXTURE2D_DESC *like)
{
    if (capture->copy != NULL && capture->copy_width == like->Width &&
        capture->copy_height == like->Height) {
        return true;
    }
    capture_no_processor(capture);
    if (capture->copy != NULL) {
        ID3D11Texture2D_Release(capture->copy);
        capture->copy = NULL;
    }
    D3D11_TEXTURE2D_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.Width = like->Width;
    desc.Height = like->Height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = like->Format;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    /* The video processor takes a texture that can be drawn into. */
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    HRESULT hr = ID3D11Device_CreateTexture2D(capture->device, &desc, NULL, &capture->copy);
    if (FAILED(hr)) {
        record_log_failed("record_picture_failed", "CreateTexture2D", hr);
        return false;
    }
    capture->copy_width = like->Width;
    capture->copy_height = like->Height;
    return true;
}

void record_capture_take(RecordCapture *capture)
{
    D3D11_TEXTURE2D_DESC desc;
    if (capture->fresh == NULL) {
        return;
    }
    ID3D11Texture2D_GetDesc(capture->fresh, &desc);
    if (capture_copy(capture, &desc)) {
        ID3D11DeviceContext_CopyResource(capture->context, (ID3D11Resource *)capture->copy,
            (ID3D11Resource *)capture->fresh);
    }
    /* The frame itself is kept till the next is wanted: while it is, Windows
     * copies nothing of what else is shown, and the game has the card. */
    ID3D11Texture2D_Release(capture->fresh);
    capture->fresh = NULL;
}

/* The whole picture, of its own shape, in the middle. */
static RECT capture_place(const RecordCapture *capture, uint32_t width, uint32_t height)
{
    uint32_t w = width;
    uint32_t h = height;
    if ((uint64_t)capture->copy_width * height > (uint64_t)capture->copy_height * width) {
        h = (uint32_t)((uint64_t)width * capture->copy_height / capture->copy_width);
    } else {
        w = (uint32_t)((uint64_t)height * capture->copy_width / capture->copy_height);
    }
    /* The video's size is even: no bars for that. */
    if (w + 2 >= width) {
        w = width;
    }
    if (h + 2 >= height) {
        h = height;
    }
    RECT to = {(LONG)((width - w) / 2) & ~1L, (LONG)((height - h) / 2) & ~1L, 0, 0};
    to.right = to.left + (LONG)w;
    to.bottom = to.top + (LONG)h;
    return to;
}

static HRESULT capture_processor(RecordCapture *capture, uint32_t width,
    uint32_t height)
{
    if (capture->processor != NULL && capture->out_width == width && capture->out_height == height) {
        return S_OK;
    }
    capture_no_processor(capture);
    capture->out_width = width;
    capture->out_height = height;
    D3D11_VIDEO_PROCESSOR_CONTENT_DESC content;
    memset(&content, 0, sizeof(content));
    content.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    content.InputFrameRate.Numerator = content.OutputFrameRate.Numerator =
        capture->pictures != 0 ? capture->pictures : RECORD_FPS;
    content.InputFrameRate.Denominator = content.OutputFrameRate.Denominator =
        capture->pictures != 0 ? capture->pictures_seconds : 1;
    content.InputWidth = capture->copy_width;
    content.InputHeight = capture->copy_height;
    content.OutputWidth = width;
    content.OutputHeight = height;
    content.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
    HRESULT hr = ID3D11VideoDevice_CreateVideoProcessorEnumerator(capture->video_device, &content, &capture->ways);
    if (SUCCEEDED(hr)) {
        hr = ID3D11VideoDevice_CreateVideoProcessor(capture->video_device, capture->ways, 0, &capture->processor);
    }
    if (SUCCEEDED(hr)) {
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC view;
        memset(&view, 0, sizeof(view));
        view.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
        hr = ID3D11VideoDevice_CreateVideoProcessorInputView(capture->video_device,
            (ID3D11Resource *)capture->copy, capture->ways, &view, &capture->input);
    }
    if (FAILED(hr)) {
        capture_no_processor(capture);
        return hr;
    }
    ID3D11VideoContext *video = capture->video;
    ID3D11VideoProcessor *processor = capture->processor;
    const RECT all = {0, 0, (LONG)width, (LONG)height};
    const RECT to = capture_place(capture, width, height);
    /* Without the driver's own touches. */
    ID3D11VideoContext_VideoProcessorSetStreamAutoProcessingMode(video, processor, 0, FALSE);
    ID3D11VideoContext_VideoProcessorSetStreamFrameFormat(video, processor, 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
    ID3D11VideoContext_VideoProcessorSetOutputTargetRect(video, processor, TRUE, &all);
    ID3D11VideoContext_VideoProcessorSetStreamDestRect(video, processor, 0, TRUE, &to);
    /* The display's colours in, the video's (BT.709, 16 to 235) out. */
    ID3D11VideoContext1 *one = NULL;
    if (SUCCEEDED(ID3D11VideoContext_QueryInterface(video, &IID_ID3D11VideoContext1, (void **)&one))) {
        ID3D11VideoContext1_VideoProcessorSetStreamColorSpace1(one, processor, 0,
            DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
        ID3D11VideoContext1_VideoProcessorSetOutputColorSpace1(one, processor,
            DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709);
        ID3D11VideoContext1_Release(one);
    } else {
        D3D11_VIDEO_PROCESSOR_COLOR_SPACE in, out;
        memset(&in, 0, sizeof(in));
        memset(&out, 0, sizeof(out));
        in.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255;
        out.YCbCr_Matrix = 1;
        out.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
        ID3D11VideoContext_VideoProcessorSetStreamColorSpace(video, processor, 0, &in);
        ID3D11VideoContext_VideoProcessorSetOutputColorSpace(video, processor, &out);
    }
    return S_OK;
}

bool record_capture_draw(RecordCapture *capture, ID3D11Texture2D *picture,
    UINT slice, uint32_t width, uint32_t height)
{
    const char *what = "VideoProcessor";
    if (capture->copy == NULL) {
        return false;
    }
    HRESULT hr = capture_processor(capture, width, height);
    ID3D11VideoProcessorOutputView *view = NULL;
    if (SUCCEEDED(hr)) {
        D3D11_TEXTURE2D_DESC whole;
        D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC desc;
        ID3D11Texture2D_GetDesc(picture, &whole);
        memset(&desc, 0, sizeof(desc));
        if (whole.ArraySize > 1) {
            desc.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2DARRAY;
            desc.Texture2DArray.FirstArraySlice = slice;
            desc.Texture2DArray.ArraySize = 1;
        } else {
            desc.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
        }
        what = "CreateVideoProcessorOutputView";
        hr = ID3D11VideoDevice_CreateVideoProcessorOutputView(capture->video_device,
            (ID3D11Resource *)picture, capture->ways, &desc, &view);
    }
    if (SUCCEEDED(hr)) {
        D3D11_VIDEO_PROCESSOR_STREAM stream;
        memset(&stream, 0, sizeof(stream));
        stream.Enable = TRUE;
        stream.pInputSurface = capture->input;
        what = "VideoProcessorBlt";
        hr = ID3D11VideoContext_VideoProcessorBlt(capture->video, capture->processor, view, 0, 1, &stream);
    }
    if (view != NULL) {
        ID3D11VideoProcessorOutputView_Release(view);
    }
    if (FAILED(hr) && !capture->draw_failed) {
        capture->draw_failed = true;
        record_log_failed("record_picture_failed", what, hr);
    }
    return SUCCEEDED(hr);
}

void record_capture_close(RecordCapture *capture)
{
    if (capture == NULL) {
        return;
    }
    capture_stop(capture);
    capture_no_processor(capture);
    if (capture->copy != NULL) {
        ID3D11Texture2D_Release(capture->copy);
    }
    if (capture->video != NULL) {
        ID3D11VideoContext_Release(capture->video);
    }
    if (capture->video_device != NULL) {
        ID3D11VideoDevice_Release(capture->video_device);
    }
    if (capture->output != NULL) {
        IDXGIOutput1_Release(capture->output);
    }
    if (capture->context != NULL) {
        ID3D11DeviceContext_Release(capture->context);
    }
    if (capture->device != NULL) {
        ID3D11Device_Release(capture->device);
    }
    free(capture);
}

RecordCapture *record_capture_made_up(uint32_t width, uint32_t height)
{
    RecordCapture *capture = capture_new();
    if (capture == NULL) {
        return NULL;
    }
    HRESULT hr = capture_device(capture, NULL);
    if (FAILED(hr)) {
        record_log_failed("record_failed", "D3D11CreateDevice", hr);
        record_capture_close(capture);
        return NULL;
    }
    capture->width = width;
    capture->height = height;
    return capture;
}

void record_capture_paint(RecordCapture *capture, unsigned number)
{
    D3D11_TEXTURE2D_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.Width = capture->width;
    desc.Height = capture->height;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    if (!capture_copy(capture, &desc)) {
        return;
    }
    /* Grey, and lighter by and by. */
    const FLOAT level = 0.2f + 0.6f * (FLOAT)(number % 120) / 120.0f;
    const FLOAT colour[4] = {level, level, level, 1};
    ID3D11RenderTargetView *view = NULL;
    if (SUCCEEDED(ID3D11Device_CreateRenderTargetView(capture->device, (ID3D11Resource *)capture->copy, NULL, &view))) {
        ID3D11DeviceContext_ClearRenderTargetView(capture->context, view, colour);
        ID3D11RenderTargetView_Release(view);
    }
}
