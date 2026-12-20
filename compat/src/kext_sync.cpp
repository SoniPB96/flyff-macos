// kext package: Ex variants of the synchronisation objects, one-time initialisation, interlocked lists,
// thread/fiber local storage, pointer encoding and the Vista thread pool (timers, waits, work items).
// Compiled with the game's flags: never write `long`. Rules: compat/ff_api_kext.h. Test: tests/run_kext_test.sh.
#include "kext_native.h"
#include "kext_internal.h"

// ================================================================= Ex objects (the kernel's events and semaphores)
HANDLE CreateEventExA(LPSECURITY_ATTRIBUTES sa, LPCSTR name, DWORD flags, DWORD) {
    return CreateEvent(sa, (flags & CREATE_EVENT_MANUAL_RESET) != 0, (flags & CREATE_EVENT_INITIAL_SET) != 0, name);
}
HANDLE CreateEventExW(LPSECURITY_ATTRIBUTES sa, LPCWSTR name, DWORD flags, DWORD access) {
    std::string n = ff_kx_u8(name);
    return CreateEventExA(sa, name ? n.c_str() : NULL, flags, access);
}
HANDLE CreateSemaphoreExA(LPSECURITY_ATTRIBUTES sa, LONG initial, LONG maximum, LPCSTR name, DWORD, DWORD) {
    return CreateSemaphore(sa, initial, maximum, name);
}
HANDLE CreateSemaphoreExW(LPSECURITY_ATTRIBUTES sa, LONG initial, LONG maximum, LPCWSTR name, DWORD flags, DWORD access) {
    std::string n = ff_kx_u8(name);
    return CreateSemaphoreExA(sa, initial, maximum, name ? n.c_str() : NULL, flags, access);
}
BOOL InitializeCriticalSectionEx(LPCRITICAL_SECTION cs, DWORD, DWORD) {
    InitializeCriticalSection(cs);
    return TRUE;
}

// ================================================================= one-time initialisation
// Ptr: 0 = not run, 1 = running, (context & ~3) | 2 = done.
void InitOnceInitialize(PINIT_ONCE once) { once->Ptr = NULL; }
BOOL InitOnceExecuteOnce(PINIT_ONCE once, PINIT_ONCE_FN fn, PVOID param, LPVOID* context) {
    uintptr_t* state = (uintptr_t*)&once->Ptr;
    for (;;) {
        uintptr_t s = __atomic_load_n(state, __ATOMIC_ACQUIRE);
        if ((s & 3) == 2) { if (context) *context = (void*)(s & ~(uintptr_t)3); return TRUE; }
        uintptr_t expected = 0;
        if (s == 0 && __atomic_compare_exchange_n(state, &expected, (uintptr_t)1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            void* ctx = NULL;
            if (!fn(once, param, &ctx)) { __atomic_store_n(state, (uintptr_t)0, __ATOMIC_RELEASE); return FALSE; }
            __atomic_store_n(state, ((uintptr_t)ctx & ~(uintptr_t)3) | 2, __ATOMIC_RELEASE);
            if (context) *context = (void*)((uintptr_t)ctx & ~(uintptr_t)3);
            return TRUE;
        }
        if (s == 1) Sleep(0); // another thread is running the function
    }
}

// ================================================================= interlocked singly linked lists
// ponytail: one global mutex instead of a 128-bit compare-and-swap; lock-free only matters under heavy
// contention, which the client's few threads do not produce.
static pthread_mutex_t g_slistLock = PTHREAD_MUTEX_INITIALIZER;
void InitializeSListHead(PSLIST_HEADER head) { memset(head, 0, sizeof *head); }
PSLIST_ENTRY InterlockedPushEntrySList(PSLIST_HEADER head, PSLIST_ENTRY entry) {
    pthread_mutex_lock(&g_slistLock);
    PSLIST_ENTRY first = (PSLIST_ENTRY)(uintptr_t)head->Region;
    entry->Next = first;
    head->Region = (ULONGLONG)(uintptr_t)entry;
    head->HeaderX64.Depth++;
    head->HeaderX64.Sequence++;
    pthread_mutex_unlock(&g_slistLock);
    return first;
}
PSLIST_ENTRY InterlockedPopEntrySList(PSLIST_HEADER head) {
    pthread_mutex_lock(&g_slistLock);
    PSLIST_ENTRY first = (PSLIST_ENTRY)(uintptr_t)head->Region;
    if (first) {
        head->Region = (ULONGLONG)(uintptr_t)first->Next;
        head->HeaderX64.Depth--;
        head->HeaderX64.Sequence++;
    }
    pthread_mutex_unlock(&g_slistLock);
    return first;
}
PSLIST_ENTRY InterlockedFlushSList(PSLIST_HEADER head) {
    pthread_mutex_lock(&g_slistLock);
    PSLIST_ENTRY first = (PSLIST_ENTRY)(uintptr_t)head->Region;
    head->Region = 0;
    head->HeaderX64.Depth = 0;
    pthread_mutex_unlock(&g_slistLock);
    return first;
}
USHORT QueryDepthSList(PSLIST_HEADER head) {
    pthread_mutex_lock(&g_slistLock);
    USHORT d = (USHORT)head->HeaderX64.Depth;
    pthread_mutex_unlock(&g_slistLock);
    return d;
}

// ================================================================= TLS / FLS: pthread keys
static DWORD keyAlloc(void (*dtor)(void*)) {
    pthread_key_t k;
    if (pthread_key_create(&k, dtor)) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return TLS_OUT_OF_INDEXES; }
    return (DWORD)k;
}
static BOOL keyFree(DWORD i) {
    if (pthread_key_delete((pthread_key_t)i)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return TRUE;
}
static BOOL keySet(DWORD i, void* v) {
    if (pthread_setspecific((pthread_key_t)i, v)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return TRUE;
}
DWORD TlsAlloc(void) { return keyAlloc(NULL); }
BOOL TlsFree(DWORD i) { return keyFree(i); }
LPVOID TlsGetValue(DWORD i) { SetLastError(0); return pthread_getspecific((pthread_key_t)i); } // clears the error, as documented
BOOL TlsSetValue(DWORD i, LPVOID v) { return keySet(i, v); }
DWORD FlsAlloc(PFLS_CALLBACK_FUNCTION cb) { return keyAlloc(cb); }
BOOL FlsFree(DWORD i) { return keyFree(i); }
PVOID FlsGetValue(DWORD i) { SetLastError(0); return pthread_getspecific((pthread_key_t)i); }
BOOL FlsSetValue(DWORD i, PVOID v) { return keySet(i, v); }

// ================================================================= pointers, fences, threads
static uintptr_t cookie() {
    static const uintptr_t c = ((uintptr_t)arc4random() << 32) | arc4random();
    return c;
}
PVOID EncodePointer(PVOID p) {
    uintptr_t v = (uintptr_t)p ^ cookie(), r = cookie() & 63;
    return (PVOID)(r ? (v >> r) | (v << (64 - r)) : v);
}
PVOID DecodePointer(PVOID p) {
    uintptr_t v = (uintptr_t)p, r = cookie() & 63;
    return (PVOID)((r ? (v << r) | (v >> (64 - r)) : v) ^ cookie());
}
void FlushProcessWriteBuffers(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
BOOL SetThreadStackGuarantee(PULONG size) {
    if (size) *size = 0;
    return TRUE;
}
BOOL IsThreadAFiber(void) { return FALSE; }
DWORD GetCurrentProcessorNumber(void) {
    size_t n = 0;
    return pthread_cpu_number_np(&n) == 0 ? (DWORD)n : 0;
}

// ================================================================= thread pool
struct _TP_CALLBACK_INSTANCE { HMODULE unload; };
static void callbackDone(TP_CALLBACK_INSTANCE& inst) { if (inst.unload) FreeLibrary(inst.unload); }
VOID FreeLibraryWhenCallbackReturns(PTP_CALLBACK_INSTANCE pci, HMODULE mod) { if (pci) pci->unload = mod; }

// Relative (negative) or absolute FILETIME -> nanoseconds from now; NULL = infinite (-1).
static int64_t dueNs(const FILETIME* ft) {
    if (!ft) return -1;
    int64_t v = (int64_t)(((uint64_t)ft->dwHighDateTime << 32) | ft->dwLowDateTime);
    if (v < 0) return -v * 100;
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    int64_t d = v - (int64_t)(((uint64_t)now.dwHighDateTime << 32) | now.dwLowDateTime);
    return d > 0 ? d * 100 : 0;
}

struct Pool { // what timers and waits share: a lock, a condition and the number of running callbacks
    pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
    int running = 0;
    void waitIdle() { pthread_mutex_lock(&m); while (running) pthread_cond_wait(&cv, &m); pthread_mutex_unlock(&m); }
};

struct _TP_TIMER : Pool {
    PTP_TIMER_CALLBACK cb;
    void* ctx;
    void* src = NULL;
    bool armed = false, periodic = false;
};
static void timerFire(void* p) {
    _TP_TIMER* t = (_TP_TIMER*)p;
    pthread_mutex_lock(&t->m);
    bool go = t->armed;
    if (go) { t->running++; if (!t->periodic) t->armed = false; }
    pthread_mutex_unlock(&t->m);
    if (!go) return;
    TP_CALLBACK_INSTANCE inst = {};
    t->cb(&inst, t->ctx, t);
    callbackDone(inst);
    pthread_mutex_lock(&t->m);
    t->running--;
    pthread_cond_broadcast(&t->cv);
    pthread_mutex_unlock(&t->m);
}
static void timerFree(void* p) { delete (_TP_TIMER*)p; } // GCD: after the last handler
PTP_TIMER CreateThreadpoolTimer(PTP_TIMER_CALLBACK cb, PVOID ctx, PTP_CALLBACK_ENVIRON) {
    if (!cb) { SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    _TP_TIMER* t = new _TP_TIMER();
    t->cb = cb;
    t->ctx = ctx;
    t->src = ff_kx_timer_new(timerFire, timerFree, t);
    if (!t->src) { delete t; SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    return t;
}
VOID SetThreadpoolTimer(PTP_TIMER t, PFILETIME due, DWORD period, DWORD window) {
    pthread_mutex_lock(&t->m);
    t->armed = due != NULL;
    t->periodic = period != 0;
    pthread_mutex_unlock(&t->m);
    ff_kx_timer_set(t->src, due ? dueNs(due) : -1, (uint64_t)period * 1000000u, (uint64_t)window * 1000000u);
}
BOOL IsThreadpoolTimerSet(PTP_TIMER t) {
    pthread_mutex_lock(&t->m);
    bool a = t->armed;
    pthread_mutex_unlock(&t->m);
    return a;
}
VOID WaitForThreadpoolTimerCallbacks(PTP_TIMER t, BOOL cancelPending) {
    if (cancelPending) SetThreadpoolTimer(t, NULL, 0, 0);
    t->waitIdle();
}
VOID CloseThreadpoolTimer(PTP_TIMER t) {
    pthread_mutex_lock(&t->m);
    t->armed = false;
    pthread_mutex_unlock(&t->m);
    ff_kx_timer_close(t->src); // frees t once no handler runs any more
}

// A wait is a job on the GCD pool that polls the handle in slices, so a newer SetThreadpoolWait or a
// close can abandon it (generation counter). refs: the owner + every live job.
struct _TP_WAIT : Pool {
    PTP_WAIT_CALLBACK cb;
    void* ctx;
    uint64_t gen = 0;
    int refs = 1;
};
struct WaitJob { _TP_WAIT* w; uint64_t gen; HANDLE h; int64_t ns; };
static void waitUnref(_TP_WAIT* w) { // called with w->m held; unlocks
    bool last = --w->refs == 0;
    pthread_mutex_unlock(&w->m);
    if (last) delete w;
}
static void waitJob(void* p) {
    WaitJob job = *(WaitJob*)p;
    delete (WaitJob*)p;
    _TP_WAIT* w = job.w;
    uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC);
    TP_WAIT_RESULT result = WAIT_TIMEOUT;
    for (;;) {
        pthread_mutex_lock(&w->m);
        bool stale = w->gen != job.gen;
        pthread_mutex_unlock(&w->m);
        if (stale) break;
        int64_t left = job.ns < 0 ? INT64_MAX : job.ns - (int64_t)(clock_gettime_nsec_np(CLOCK_MONOTONIC) - start);
        DWORD slice = left <= 0 ? 0 : left >= 50000000 ? 50 : (DWORD)(left / 1000000);
        DWORD r = WaitForSingleObject(job.h, slice);
        if (r == WAIT_OBJECT_0 || r == WAIT_ABANDONED || r == WAIT_FAILED || left <= 0) {
            result = r == WAIT_OBJECT_0 ? WAIT_OBJECT_0 : r == WAIT_ABANDONED ? WAIT_ABANDONED : WAIT_TIMEOUT;
            pthread_mutex_lock(&w->m);
            stale = w->gen != job.gen;
            if (!stale) { w->gen++; w->running++; } // the wait is used up: it becomes inactive
            pthread_mutex_unlock(&w->m);
            if (!stale) {
                TP_CALLBACK_INSTANCE inst = {};
                w->cb(&inst, w->ctx, w, result);
                callbackDone(inst);
                pthread_mutex_lock(&w->m);
                w->running--;
                pthread_cond_broadcast(&w->cv);
                pthread_mutex_unlock(&w->m);
            }
            break;
        }
    }
    pthread_mutex_lock(&w->m);
    waitUnref(w);
}
PTP_WAIT CreateThreadpoolWait(PTP_WAIT_CALLBACK cb, PVOID ctx, PTP_CALLBACK_ENVIRON) {
    if (!cb) { SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    _TP_WAIT* w = new _TP_WAIT();
    w->cb = cb;
    w->ctx = ctx;
    return w;
}
VOID SetThreadpoolWait(PTP_WAIT w, HANDLE h, PFILETIME timeout) {
    pthread_mutex_lock(&w->m);
    uint64_t gen = ++w->gen; // abandons the previous wait
    if (h) w->refs++;
    pthread_mutex_unlock(&w->m);
    if (h) ff_kx_async(waitJob, new WaitJob{ w, gen, h, dueNs(timeout) });
}
VOID WaitForThreadpoolWaitCallbacks(PTP_WAIT w, BOOL cancelPending) {
    if (cancelPending) SetThreadpoolWait(w, NULL, NULL);
    w->waitIdle();
}
VOID CloseThreadpoolWait(PTP_WAIT w) {
    pthread_mutex_lock(&w->m);
    w->gen++;
    waitUnref(w);
}

struct WorkItem { LPTHREAD_START_ROUTINE fn; void* ctx; };
static void workItem(void* p) {
    WorkItem item = *(WorkItem*)p;
    delete (WorkItem*)p;
    item.fn(item.ctx);
}
BOOL QueueUserWorkItem(LPTHREAD_START_ROUTINE fn, PVOID ctx, ULONG) {
    if (!fn) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    ff_kx_async(workItem, new WorkItem{ fn, ctx });
    return TRUE;
}
