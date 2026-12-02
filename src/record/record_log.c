#include "record/record_log.h"

#include <stdio.h>
#include <windows.h>

#include "video/video_core.h"
#include "wo_version.h"

static wchar_t record_log_path[VIDEO_PATH_CAPACITY];
static bool record_log_ready;
static bool record_log_console;

static void record_log_write(const char *event, const char *data, bool truncate)
{
    char storage[2048];
    JsonBuffer json;
    FILETIME now;
    GetSystemTimePreciseAsFileTime(&now);
    json_init(&json, storage, sizeof(storage));
    char time_text[VIDEO_TIME_TEXT_SIZE];
    if (!video_format_time(((uint64_t)now.dwHighDateTime << 32) |
            now.dwLowDateTime, time_text)) {
        return;
    }
    json_object_begin(&json);
    json_member_string(&json, "time", time_text);
    json_member_string(&json, "mod_version", WO_VERSION_STRING);
    json_member_string(&json, "event", event);
    json_key(&json, "data");
    json_raw(&json, data != NULL ? data : "null");
    json_object_end(&json);
    json_raw(&json, "\r\n");
    if (!json_ok(&json)) {
        return;
    }
    if (record_log_console) {
        printf("%s: %s\n", event, data != NULL ? data : "");
        return;
    }
    if (!record_log_ready) {
        return;
    }
    HANDLE file = CreateFileW(record_log_path,
        truncate ? GENERIC_WRITE : FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        truncate ? CREATE_ALWAYS : OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(file, storage, (DWORD)json.length, &written, NULL);
        CloseHandle(file);
    }
}

void record_log_open(const wchar_t *mod_root)
{
    record_log_ready = false;
    record_log_console = mod_root == NULL;
    if (mod_root == NULL) {
        return;
    }
    wchar_t directory[VIDEO_PATH_CAPACITY];
    if (!video_join(directory, VIDEO_PATH_CAPACITY, mod_root, L"logs") ||
        (!CreateDirectoryW(directory, NULL) &&
            GetLastError() != ERROR_ALREADY_EXISTS)) {
        return;
    }
    record_log_ready = video_join(record_log_path, VIDEO_PATH_CAPACITY,
        directory, L"record.log");
    record_log_write("record_opened", NULL, true);
}

void record_log_text(const char *event, const wchar_t *text)
{
    char storage[1600];
    JsonBuffer json;
    json_init(&json, storage, sizeof(storage));
    json_wide_string(&json, text);
    record_log_write(event, json_ok(&json) ? storage : NULL, false);
}

void record_log_number(const char *event, int64_t number)
{
    char text[32];
    snprintf(text, sizeof(text), "%lld", (long long)number);
    record_log_write(event, text, false);
}

void record_log_failed(const char *event, const char *what, long result)
{
    char text[160];
    snprintf(text, sizeof(text), "{\"call\":\"%s\",\"result\":\"0x%08lx\"}",
        what, (unsigned long)result);
    record_log_write(event, text, false);
}
