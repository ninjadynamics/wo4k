/* A level's loading, shared out: the bake and the pages. DDrawCompat keeps every thread
 * the game's folder starts on one processor, for the game's sake. A worker here, which
 * touches nothing of the game's, lets itself onto any the process may have; but it begins
 * on that one, where the game's own thread is busy, and has to be let onto it once to
 * leave. So they are made once, at the first work there is, and kept: made anew for every
 * piece of work they took a round of time slices to set off each time, and a level three
 * times as long to load. The game's own thread stays where it is, does its part and waits. */
#define WORK_THREADS 16u
typedef struct Work { void (*item)(UINT, void *); void *arg; UINT count, lot; volatile LONG next; } Work;
/* The gate: how many are at the work, and whether more may come. One that wakes when all of it
 * is taken finds it shut and sleeps on; nobody waits for it. */
#define WORK_OPEN 0x40000000
#define WORK_WAITED 0x20000000
static struct { HANDLE go[WORK_THREADS], done; Work *work; volatile LONG busy, gate; UINT threads; BOOL made; } work_pool;
static void work_do(Work *w) {
    for (;;) {
        UINT from = (UINT)InterlockedExchangeAdd(&w->next, (LONG)w->lot), to = from + w->lot;
        if (from >= w->count) return;
        if (to > w->count) to = w->count;
        for (UINT i = from; i < to; ++i) w->item(i, w->arg);
    }
}
static volatile LONG work_frame; /* a frame waits for it: as it is not to be put off by what else there is */
static DWORD WINAPI work_thread(void *param) {
    LONG first = 0;
    for (;;) {
        if (WaitForSingleObject(*(HANDLE *)param, INFINITE) != WAIT_OBJECT_0) return 0;
        /* Each time: DDrawCompat may have put all there are back since (it does as it starts). */
        DWORD_PTR own = 0, all = 0;
        if (GetProcessAffinityMask(GetCurrentProcess(), &own, &all) && own) SetThreadAffinityMask(GetCurrentThread(), own);
        LONG now = work_frame;
        if (now != first) { first = now; SetThreadPriority(GetCurrentThread(), now ? THREAD_PRIORITY_TIME_CRITICAL : THREAD_PRIORITY_NORMAL); }
        for (;;) {
            LONG at = work_pool.gate;
            if (!(at & WORK_OPEN)) break;
            if (InterlockedCompareExchange(&work_pool.gate, at + 1, at) != at) continue;
            work_do(work_pool.work);
            if (InterlockedDecrement(&work_pool.gate) == WORK_WAITED) SetEvent(work_pool.done);
            break;
        }
    }
}
static void work_make(void) {
    DWORD_PTR own = 0, all = 0;
    UINT n = 0;
    work_pool.made = TRUE;
    work_pool.done = CreateEventW(0, FALSE, FALSE, 0);
    if (!work_pool.done || !GetProcessAffinityMask(GetCurrentProcess(), &own, &all)) return;
    for (; own; own &= own - 1) ++n;
    if (n > WORK_THREADS) n = WORK_THREADS;
    for (UINT i = 1; i < n; ++i) {
        HANDLE *go = work_pool.go + work_pool.threads, thread;
        *go = CreateEventW(0, FALSE, FALSE, 0);
        thread = *go ? CreateThread(0, 65536, work_thread, go, 0, 0) : 0;
        if (!thread) { if (*go) CloseHandle(*go); break; }
        CloseHandle(thread); /* it goes on by itself */
        ++work_pool.threads;
    }
}
/* item(0..count-1, arg), in no order, `lot` of them taken at a time, by `most` at once. */
static void work_run_as(BOOL frame, UINT most, void (*item)(UINT, void *), void *arg, UINT count, UINT lot) {
    Work w = {item, arg, count, lot, 0};
    UINT n = count / lot;
    if (n > most) n = most;
    /* Alone, when there is little of it, or when others are at some already. */
    if (n > 1 && !InterlockedExchange(&work_pool.busy, 1)) {
        if (!work_pool.made) work_make();
        n = n - 1u < work_pool.threads ? n - 1u : work_pool.threads;
        if (n) {
            work_pool.work = &w;
            work_frame = frame;
            InterlockedExchange(&work_pool.gate, WORK_OPEN);
            for (UINT i = 0; i < n; ++i) SetEvent(work_pool.go[i]);
            work_do(&w);
            InterlockedExchangeAdd(&work_pool.gate, -WORK_OPEN);
            for (UINT spin = 0; spin < 2000u && work_pool.gate; ++spin) _mm_pause(); /* what is left of it is short */
            if (work_pool.gate && InterlockedExchangeAdd(&work_pool.gate, WORK_WAITED)) WaitForSingleObject(work_pool.done, INFINITE);
            InterlockedExchange(&work_pool.gate, 0);
        }
        InterlockedExchange(&work_pool.busy, 0);
    }
    work_do(&w);
}
static void work_run_by(UINT most, void (*item)(UINT, void *), void *arg, UINT count, UINT lot) { work_run_as(FALSE, most, item, arg, count, lot); }
static void work_run(void (*item)(UINT, void *), void *arg, UINT count, UINT lot) { work_run_by(WORK_THREADS, item, arg, count, lot); }
