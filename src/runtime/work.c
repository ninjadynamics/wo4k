/* A level's loading, shared out: the bake and the pages. DDrawCompat keeps every thread
 * the game's folder starts on one processor, for the game's sake; a worker here, which
 * touches nothing of the game's, takes any the process may have, and is gone with its
 * work. The game's own thread stays where it is, does its part and waits. */
#define WORK_THREADS 16u
typedef struct Work { void (*item)(UINT, void *); void *arg; UINT count, lot; volatile LONG next; } Work;
static void work_do(Work *w) {
    for (;;) {
        UINT from = (UINT)InterlockedExchangeAdd(&w->next, (LONG)w->lot), to = from + w->lot;
        if (from >= w->count) return;
        if (to > w->count) to = w->count;
        for (UINT i = from; i < to; ++i) w->item(i, w->arg);
    }
}
static DWORD WINAPI work_thread(void *param) {
    DWORD_PTR own = 0, all = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &own, &all) && own) SetThreadAffinityMask(GetCurrentThread(), own);
    work_do((Work *)param);
    return 0;
}
/* item(0..count-1, arg), in no order, `lot` of them taken at a time, by `most` at once. */
static void work_run_by(UINT most, void (*item)(UINT, void *), void *arg, UINT count, UINT lot) {
    Work w = {item, arg, count, lot, 0};
    HANDLE threads[WORK_THREADS];
    DWORD_PTR own = 0, all = 0;
    UINT n = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &own, &all)) for (; own; own &= own - 1) ++n;
    if (most > WORK_THREADS) most = WORK_THREADS;
    if (most > count / lot) most = count / lot;
    if (n > most) n = most;
    for (UINT i = 1; i < n; ++i) threads[i] = CreateThread(0, 65536, work_thread, &w, 0, 0);
    work_do(&w);
    for (UINT i = 1; i < n; ++i) if (threads[i]) {
        WaitForSingleObject(threads[i], INFINITE);
        CloseHandle(threads[i]);
    }
}
static void work_run(void (*item)(UINT, void *), void *arg, UINT count, UINT lot) { work_run_by(WORK_THREADS, item, arg, count, lot); }
