/* A setting changed by a key, in a race: the file is written by a thread of its own. On the
 * game's it took eight milliseconds, and that frame was late. The latest value counts. */
#define SETTING_SLOTS 8u
static struct { const WCHAR *path, *section, *key; WCHAR value[8]; volatile LONG dirty; } setting_slot[SETTING_SLOTS];
static volatile LONG setting_held;
static HANDLE setting_wake;
static BOOL setting_busy; /* one is being written */
static volatile LONG setting_state; /* 1: being made; 2: it runs; 3: there is none, and the caller writes */
static void setting_take(void) { while (InterlockedExchange(&setting_held, 1)) Sleep(0); }
static void setting_give(void) { InterlockedExchange(&setting_held, 0); }
static BOOL setting_one(void) { /* the first of them that is not written */
    for (UINT i = 0; i < SETTING_SLOTS; ++i) {
        const WCHAR *path, *section, *key;
        WCHAR value[8];
        setting_take();
        BOOL dirty = setting_slot[i].dirty;
        setting_slot[i].dirty = 0;
        if (dirty) setting_busy = TRUE;
        path = setting_slot[i].path; section = setting_slot[i].section; key = setting_slot[i].key;
        for (UINT k = 0; k < 8; ++k) value[k] = setting_slot[i].value[k];
        setting_give();
        if (dirty) {
            WritePrivateProfileStringW(section, key, value, path);
            setting_take();
            setting_busy = FALSE;
            setting_give();
            return TRUE;
        }
    }
    return FALSE;
}
static DWORD WINAPI setting_thread(void *unused) {
    DWORD_PTR own = 0, all = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &own, &all) && own) SetThreadAffinityMask(GetCurrentThread(), own);
    for (;;) {
        while (setting_one()) {}
        if (WaitForSingleObject(setting_wake, INFINITE) != WAIT_OBJECT_0) return 0;
    }
}
static void setting_write(const WCHAR *section, const WCHAR *key, const WCHAR *value, const WCHAR *path) {
    if (!setting_state && !InterlockedExchange(&setting_state, 1)) {
        setting_wake = CreateEventW(0, FALSE, FALSE, 0);
        HANDLE t = setting_wake ? CreateThread(0, 65536, setting_thread, 0, 0, 0) : 0;
        if (t) { CloseHandle(t); InterlockedExchange(&setting_state, 2); }
        else InterlockedExchange(&setting_state, 3);
    }
    UINT n = 0, at = SETTING_SLOTS;
    while (value[n]) ++n;
    if (setting_state != 2 || n > 7) { WritePrivateProfileStringW(section, key, value, path); return; }
    setting_take();
    for (UINT i = 0; i < SETTING_SLOTS; ++i) {
        if (setting_slot[i].key == key && setting_slot[i].path == path) { at = i; break; }
        if (!setting_slot[i].key && at == SETTING_SLOTS) at = i;
    }
    if (at < SETTING_SLOTS) {
        setting_slot[at].path = path; setting_slot[at].section = section; setting_slot[at].key = key;
        for (UINT k = 0; k <= n; ++k) setting_slot[at].value[k] = value[k];
        setting_slot[at].dirty = 1;
    }
    setting_give();
    if (at == SETTING_SLOTS) { WritePrivateProfileStringW(section, key, value, path); return; }
    SetEvent(setting_wake);
}
