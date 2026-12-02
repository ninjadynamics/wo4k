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
/* And each frame, as it was: what the game and the mod took up to its presentation, its buffers and
 * the water's, its presentation, and how long after the last it was shown; in microseconds, into
 * logs\frames.bin, by that other thread. */
#define PROFILE_FRAMES 8192u
typedef struct ProfileFrame { DWORD at; WORD work, execute, mirror, present, interval, buffers, in[8]; } ProfileFrame; /* in: by profile_phase */
static ProfileFrame profile_kept[PROFILE_FRAMES];
static volatile LONG profile_made, profile_written;
static DWORD profile_text; /* this mod's code, from 1000h */
static HANDLE profile_out = INVALID_HANDLE_VALUE;
static WORD profile_short(double us) { return (WORD)(us < 0 ? 0 : (us > 65535.0 ? 65535.0 : us)); }
static void profile_frame_was(double work, double execute, double mirror, double present, double interval, UINT buffers) {
    if (!profile.on || profile_made - profile_written >= (LONG)PROFILE_FRAMES) return;
    ProfileFrame *f = profile_kept + ((UINT)profile_made & (PROFILE_FRAMES - 1u));
    f->at = GetTickCount();
    f->work = profile_short(work); f->execute = profile_short(execute); f->mirror = profile_short(mirror); f->present = profile_short(present); f->interval = profile_short(interval);
    f->buffers = (WORD)buffers;
    LARGE_INTEGER each;
    QueryPerformanceFrequency(&each);
    for (UINT i = 0; i < 8; ++i) { f->in[i] = profile_short((double)profile_in[i] * 1000000.0 / (double)each.QuadPart); profile_in[i] = 0; }
    InterlockedIncrement(&profile_made);
}
static void profile_frames_write(void) { /* the other thread */
    UINT n = (UINT)(profile_made - profile_written);
    DWORD wrote;
    if (!n || (n < 512u && profile.racing)) return;
    if (profile_out == INVALID_HANDLE_VALUE) {
        WCHAR path[MAX_PATH];
        path[0] = 0;
        if (hd_append(path, MAX_PATH, ui_hd_game_root) && hd_append(path, MAX_PATH, L"..\\logs\\frames.bin")) profile_out = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    }
    while (n && profile_out != INVALID_HANDLE_VALUE) {
        UINT from = (UINT)profile_written & (PROFILE_FRAMES - 1u), some = PROFILE_FRAMES - from < n ? PROFILE_FRAMES - from : n;
        WriteFile(profile_out, profile_kept + from, some * sizeof(ProfileFrame), &wrote, 0);
        InterlockedExchangeAdd(&profile_written, (LONG)some);
        n -= some;
    }
}
static BYTE *profile_base(const void *at, DWORD *kind) {
    MEMORY_BASIC_INFORMATION m;
    if (!VirtualQuery(at, &m, sizeof(m)) || m.State != MEM_COMMIT) { *kind = 0; return 0; }
    *kind = m.Type;
    return (BYTE *)m.AllocationBase;
}
static void profile_add(DWORD at, UINT phase, UINT via) {
    DWORD kind;
    BYTE *base = profile_base((const void *)(UINT_PTR)at, &kind);
    DWORD key = base == game || base == profile.own ? (at & ~63u) | 1u : (DWORD)(UINT_PTR)base;
    key |= (phase & 7u) << 1 | (via ? 16u : 0u);
    for (UINT n = 0, i = (key >> 6) * 2654435761u >> 21; n < PROFILE_SLOTS; ++n, i = (i + 1) % PROFILE_SLOTS) {
        if (profile.slot[i].key != key && profile.slot[i].hits) continue;
        profile.slot[i].key = key;
        ++profile.slot[i].hits;
        return;
    }
}
/* A frame held up: where every thread is then, as the numbers on its stack, into logs/stalls.bin; only
 * where the file begins with an s. (f: the frames alone, and nothing is ever stopped.) */
#define STALL_WORDS 512u
static char profile_how;
static HANDLE stall_out = INVALID_HANDLE_VALUE;
typedef struct StallThread { DWORD frame, phase, thread, eip, esp, words[STALL_WORDS]; } StallThread;
static void stall_write(UINT phase) {
    typedef HANDLE (WINAPI *Snapshot)(DWORD, DWORD);
    typedef struct { DWORD size, used, thread, process; LONG base, delta; DWORD flags; } Entry;
    typedef BOOL (WINAPI *Next)(HANDLE, Entry *);
    typedef HANDLE (WINAPI *Open)(DWORD, BOOL, DWORD);
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    static StallThread s;
    static CONTEXT c;
    static DWORD thread[256];
    static UINT threads;
    static DWORD listed;
    Open open = (Open)(void *)GetProcAddress(k, "OpenThread");
    if (stall_out == INVALID_HANDLE_VALUE) {
        WCHAR path[MAX_PATH];
        path[0] = 0;
        if (!hd_append(path, MAX_PATH, ui_hd_game_root) || !hd_append(path, MAX_PATH, L"..\\logs\\stalls.bin")) return;
        stall_out = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        if (stall_out == INVALID_HANDLE_VALUE) return;
    }
    if (!threads || GetTickCount() - listed > 60000u) { /* (listing them takes longer than a stall does) */
        Snapshot snapshot = (Snapshot)(void *)GetProcAddress(k, "CreateToolhelp32Snapshot");
        Next first = (Next)(void *)GetProcAddress(k, "Thread32First"), next = (Next)(void *)GetProcAddress(k, "Thread32Next");
        HANDLE all = snapshot(4, 0);
        Entry e;
        e.size = sizeof(e);
        threads = 0;
        listed = GetTickCount();
        for (BOOL ok = first(all, &e); ok && threads < 256u; ok = next(all, &e))
            if (e.process == GetCurrentProcessId() && e.thread != GetCurrentThreadId()) thread[threads++] = e.thread;
        CloseHandle(all);
        return;
    }
    for (UINT i = 0; i < threads; ++i) {
        HANDLE h = open(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, thread[i]);
        if (!h) continue;
        c.ContextFlags = CONTEXT_CONTROL;
        if (profile.suspend(h) != (DWORD)-1) {
            s.frame = (DWORD)profile_made; s.phase = phase; s.thread = thread[i]; s.esp = 0;
            for (UINT w = 0; w < STALL_WORDS; ++w) s.words[w] = 0;
            if (profile.context(h, &c)) {
                MEMORY_BASIC_INFORMATION m;
                s.eip = c.Eip; s.esp = c.Esp;
                UINT most = VirtualQuery((const void *)(UINT_PTR)c.Esp, &m, sizeof(m)) ? (UINT)((BYTE *)m.BaseAddress + m.RegionSize - (const BYTE *)(UINT_PTR)c.Esp) / 4u : 0;
                for (UINT w = 0; w < most && w < STALL_WORDS; ++w) s.words[w] = ((const DWORD *)(UINT_PTR)c.Esp)[w];
            }
            profile.resume(h);
            DWORD wrote;
            if (s.esp) WriteFile(stall_out, &s, sizeof(s), &wrote, 0);
        }
        CloseHandle(h);
    }
}
static DWORD WINAPI profile_run(void *unused) {
    DWORD_PTR own = 0, all = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &own, &all) && own) SetThreadAffinityMask(GetCurrentThread(), own);
    for (;;) {
        LARGE_INTEGER due;
        due.QuadPart = -10000; /* a millisecond */
        if (!profile.set(profile.timer, &due, 0, 0, 0, FALSE) || WaitForSingleObject(profile.timer, 1000) != WAIT_OBJECT_0) return 0;
        profile_frames_write();
        if (!profile.racing || profile.held || profile_how == 'f') continue;
        if (profile_how == 's') {
            static LONG stalled = -1;
            LARGE_INTEGER now, each;
            UINT at_phase = profile_phase;
            LONGLONG since = profile_since;
            QueryPerformanceCounter(&now);
            QueryPerformanceFrequency(&each);
            if (at_phase && at_phase != 3 && stalled != profile_made && (now.QuadPart - since) * 1000 > each.QuadPart * 5 / 2) { stalled = profile_made; stall_write(at_phase); }
            continue;
        }
        static CONTEXT context; /* (nothing else is done while the other is stopped) */
        context.ContextFlags = CONTEXT_CONTROL;
        if (profile.suspend(profile.thread) == (DWORD)-1) return 0;
        BOOL known = profile.context(profile.thread, &context);
        UINT phase = profile_phase;
        DWORD caller = 0; /* where in this mod what is not its own was called from */
        if (known && phase != 3) {
            const DWORD *stack = (const DWORD *)(UINT_PTR)context.Esp;
            MEMORY_BASIC_INFORMATION m;
            UINT most = VirtualQuery(stack, &m, sizeof(m)) ? (UINT)((BYTE *)m.BaseAddress + m.RegionSize - (const BYTE *)stack) / 4u : 0;
            for (UINT i = 0; i < most && i < 400u && !caller; ++i) if (stack[i] - (DWORD)(UINT_PTR)profile.own - 0x1000u < profile_text) caller = stack[i];
        }
        profile.resume(profile.thread);
        if (known && !profile.held) { ++profile.samples; profile_add(context.Eip, phase, 0); if (caller && context.Eip - (DWORD)(UINT_PTR)profile.own - 0x1000u >= profile_text && context.Eip - (DWORD)(UINT_PTR)game >= 0x7ee000u) profile_add(caller, phase, 1); }
    }
}
/* The game ends from within a race as well: its thread must not be stopped when the others go. */
static void (WINAPI *profile_exit_was)(UINT);
static void WINAPI profile_exit(UINT code) {
    InterlockedExchange(&profile.held, 1);
    Sleep(20);
    profile_exit_was(code);
}
static void profile_start(void) {
    WCHAR path[MAX_PATH];
    DWORD kind;
    path[0] = 0;
    profile.asked = TRUE;
    if (!hd_append(path, MAX_PATH, ui_hd_game_root) || !hd_append(path, MAX_PATH, L"profile.txt") || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return;
    {
        HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
        DWORD got = 0;
        if (f != INVALID_HANDLE_VALUE) { ReadFile(f, &profile_how, 1, &got, 0); CloseHandle(f); }
    }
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
    { const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(profile.own + ((const IMAGE_DOS_HEADER *)profile.own)->e_lfanew); profile_text = nt->OptionalHeader.SizeOfCode; }
    /* (the game's own import of ExitProcess) */
    void **slot = (void **)(game + 0x7ce43c);
    DWORD protection;
    if (*slot != (void *)GetProcAddress(k, "ExitProcess") || !VirtualProtect(slot, 4, PAGE_READWRITE, &protection)) { wo_render_event("profile_no_exit", 1); return; }
    profile_exit_was = (void (WINAPI *)(UINT))*slot;
    *slot = (void *)profile_exit;
    VirtualProtect(slot, 4, protection, &protection);
    profile.on = profile_timed = TRUE;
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
        *out++ = (char)('0' + (key >> 1 & 7u)); *out++ = key & 16u ? 'v' : '_';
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
