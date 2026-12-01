/* Where the game's own thread spends a race: a thousand times a second another thread looks at
 * where it is. For finding what a frame's time goes to; nothing of it runs, or is made, unless
 * there is a file profile.txt in the game's folder. Every ten seconds of racing the places it
 * was at most are logged, by the sixteenth of a kilobyte for the game and for this mod (the
 * addresses are looked up in wohr.map), and by the module for the others; and by what the frame
 * is at (profile_phase). */
#define PROFILE_SLOTS 2048u
#define PROFILE_SHOWN 96u
typedef struct ProfileSlot { DWORD key, hits; } ProfileSlot; /* key: the address's module, or in it */
static struct {
    HANDLE thread, timer;
    BOOL asked, on;
    volatile LONG racing, held;
    DWORD samples;
    BYTE *own; /* where this mod is */
    ProfileSlot slot[PROFILE_SLOTS];
    DWORD (WINAPI *suspend)(HANDLE);
    DWORD (WINAPI *resume)(HANDLE);
    BOOL (WINAPI *context)(HANDLE, CONTEXT *);
    BOOL (WINAPI *set)(HANDLE, const LARGE_INTEGER *, LONG, void *, void *, BOOL);
    DWORD (WINAPI *file)(HMODULE, char *, DWORD);
} profile;
static BYTE *profile_base(const void *at, DWORD *kind) {
    MEMORY_BASIC_INFORMATION m;
    if (!VirtualQuery(at, &m, sizeof(m)) || m.State != MEM_COMMIT) { *kind = 0; return 0; }
    *kind = m.Type;
    return (BYTE *)m.AllocationBase;
}
static void profile_add(DWORD at, UINT phase) {
    DWORD kind;
    BYTE *base = profile_base((const void *)(UINT_PTR)at, &kind);
    DWORD key = base == game || base == profile.own ? (at & ~63u) | 1u : (DWORD)(UINT_PTR)base;
    key |= (phase & 7u) << 1;
    for (UINT n = 0, i = (key >> 6) * 2654435761u >> 21; n < PROFILE_SLOTS; ++n, i = (i + 1) % PROFILE_SLOTS) {
        if (profile.slot[i].key != key && profile.slot[i].hits) continue;
        profile.slot[i].key = key;
        ++profile.slot[i].hits;
        return;
    }
}
static DWORD WINAPI profile_run(void *unused) {
    DWORD_PTR own = 0, all = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &own, &all) && own) SetThreadAffinityMask(GetCurrentThread(), own);
    for (;;) {
        LARGE_INTEGER due;
        due.QuadPart = -10000; /* a millisecond */
        if (!profile.set(profile.timer, &due, 0, 0, 0, FALSE) || WaitForSingleObject(profile.timer, 1000) != WAIT_OBJECT_0) return 0;
        if (!profile.racing || profile.held) continue;
        static CONTEXT context; /* (nothing else is done while the other is stopped) */
        context.ContextFlags = CONTEXT_CONTROL;
        if (profile.suspend(profile.thread) == (DWORD)-1) return 0;
        BOOL known = profile.context(profile.thread, &context);
        UINT phase = profile_phase;
        profile.resume(profile.thread);
        if (known && !profile.held) { ++profile.samples; profile_add(context.Eip, phase); }
    }
}
static void profile_start(void) {
    WCHAR path[MAX_PATH];
    DWORD kind;
    path[0] = 0;
    profile.asked = TRUE;
    if (!hd_append(path, MAX_PATH, ui_hd_game_root) || !hd_append(path, MAX_PATH, L"profile.txt") || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return;
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    typedef HANDLE (WINAPI *MakeTimer)(void *, const WCHAR *, DWORD, DWORD);
    typedef BOOL (WINAPI *Duplicate)(HANDLE, HANDLE, HANDLE, HANDLE *, DWORD, BOOL, DWORD);
    MakeTimer make = (MakeTimer)(void *)GetProcAddress(k, "CreateWaitableTimerExW");
    Duplicate duplicate = (Duplicate)(void *)GetProcAddress(k, "DuplicateHandle");
    profile.suspend = (DWORD (WINAPI *)(HANDLE))(void *)GetProcAddress(k, "SuspendThread");
    profile.resume = (DWORD (WINAPI *)(HANDLE))(void *)GetProcAddress(k, "ResumeThread");
    profile.context = (BOOL (WINAPI *)(HANDLE, CONTEXT *))(void *)GetProcAddress(k, "GetThreadContext");
    profile.set = (BOOL (WINAPI *)(HANDLE, const LARGE_INTEGER *, LONG, void *, void *, BOOL))(void *)GetProcAddress(k, "SetWaitableTimer");
    profile.file = (DWORD (WINAPI *)(HMODULE, char *, DWORD))(void *)GetProcAddress(k, "GetModuleFileNameA");
    profile.own = profile_base((const void *)profile_run, &kind);
    if (!make || !duplicate || !profile.suspend || !profile.resume || !profile.context || !profile.set || !profile.file || !profile.own) return;
    profile.timer = make(0, 0, 2 /* as fine as it can be */, TIMER_ALL_ACCESS);
    if (!profile.timer) profile.timer = make(0, 0, 0, TIMER_ALL_ACCESS);
    if (!profile.timer || !duplicate(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &profile.thread, 0, FALSE, DUPLICATE_SAME_ACCESS)) return;
    HANDLE thread = CreateThread(0, 65536, profile_run, 0, 0, 0);
    if (!thread) return;
    CloseHandle(thread);
    profile.on = TRUE;
    wo_render_event("profile_sampling", 1);
    wo_render_event("profile_mod_at", (DWORD)(UINT_PTR)profile.own);
}
/* On the game's thread: at a race's every frame, and once a second. */
static void profile_frame(BOOL race) {
    if (!profile.asked && race) profile_start();
    if (profile.on) InterlockedExchange(&profile.racing, race);
}
static void profile_name(const BYTE *base, char *name) { /* the file's, without its folder: at most 20 */
    char path[MAX_PATH];
    UINT n = profile.file((HMODULE)base, path, MAX_PATH), from = 0, to = 0;
    for (UINT i = 0; i < n; ++i) if (path[i] == '\\') from = i + 1;
    while (from < n && path[from] != '.' && to < 20) name[to++] = path[from++];
    name[to] = 0;
}
static void profile_report(void) {
    if (!profile.on || profile.samples < 10000) return;
    InterlockedExchange(&profile.held, 1);
    wo_render_event("profile_samples", profile.samples);
    for (UINT shown = 0; shown < PROFILE_SHOWN; ++shown) {
        UINT best = PROFILE_SLOTS;
        for (UINT i = 0; i < PROFILE_SLOTS; ++i)
            if (profile.slot[i].hits && (best == PROFILE_SLOTS || profile.slot[i].hits > profile.slot[best].hits)) best = i;
        if (best == PROFILE_SLOTS) break;
        DWORD key = profile.slot[best].key, at = key & ~63u;
        char name[48], *out = name;
        const char *as = "profile_at_";
        while (*as) *out++ = *as++;
        *out++ = (char)('0' + (key >> 1 & 7u)); *out++ = '_';
        if (key & 1) {
            DWORD of_mod = at - (DWORD)(UINT_PTR)profile.own, of_game = at - (DWORD)(UINT_PTR)game;
            BOOL mine = of_mod < of_game;
            DWORD rva = mine ? of_mod : of_game;
            as = mine ? "mod_" : "game_";
            while (*as) *out++ = *as++;
            for (int s = 20; s >= 0; s -= 4) *out++ = "0123456789abcdef"[rva >> s & 15];
            *out = 0;
        } else if (at) profile_name((const BYTE *)(UINT_PTR)at, out);
        else { *out++ = '-'; *out = 0; }
        wo_render_event(name, profile.slot[best].hits);
        profile.slot[best].hits = 0;
    }
    for (UINT i = 0; i < PROFILE_SLOTS; ++i) profile.slot[i].key = profile.slot[i].hits = 0;
    profile.samples = 0;
    InterlockedExchange(&profile.held, 0);
}
