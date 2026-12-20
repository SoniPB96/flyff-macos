// Kernel package: HANDLE objects (events, mutexes, semaphores, threads, files, find handles, I/O
// completion ports) behind one tagged base, waits, critical sections, Interlocked*, the
// _beginthread / _findfirst families, console / toolhelp / process stubs.
// Compiled with the game's flags (tools/cc.sh): `long` is int here, never write it.

DWORD ff_win_error(int e); // kernel_crt.cpp

// ponytail: one global lock + condition variable for every waitable object. Correct for wait-any and
// wait-all without lock ordering; the client has a handful of threads. Per-object waiter lists if
// a profile ever shows contention here.
static pthread_mutex_t g_lk = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;
struct Lock {
    Lock() { pthread_mutex_lock(&g_lk); }
    ~Lock() { pthread_mutex_unlock(&g_lk); }
};

enum : int { T_EVENT = 1, T_MUTEX, T_SEM, T_THREAD, T_FILE, T_FIND, T_PORT };
static const uint32_t kMagic = 0x46464F42; // "FFOB"

struct FFObj {
    uint32_t magic = kMagic;
    int type;
    int refs = 1; // __atomic_* builtins (no <atomic> in the prefix list)
    std::string name; // named kernel objects (process-local)
    explicit FFObj(int t) : type(t) {}
    virtual ~FFObj() { magic = 0; }
};
struct FFEvent : FFObj { bool manual, state; FFEvent(bool m, bool s) : FFObj(T_EVENT), manual(m), state(s) {} };
struct FFMutex : FFObj { DWORD owner = 0; int count = 0; FFMutex() : FFObj(T_MUTEX) {} };
struct FFSem : FFObj { LONG count, limit; FFSem(LONG c, LONG m) : FFObj(T_SEM), count(c), limit(m) {} };
struct FFThread : FFObj {
    LPTHREAD_START_ROUTINE fn = NULL;
    void (*fn1)(void*) = NULL;
    unsigned (*fnx)(void*) = NULL;
    void* arg = NULL;
    bool done = false;
    DWORD code = STILL_ACTIVE, tid = 0;
    int suspend = 0;
    FFThread() : FFObj(T_THREAD) {}
};
struct FFFile : FFObj {
    int fd;
    bool own;
    FFFile(int f, bool o) : FFObj(T_FILE), fd(f), own(o) {}
    ~FFFile() { if (own && fd >= 0) close(fd); }
};
struct FFFind : FFObj { std::vector<WIN32_FIND_DATA> items; size_t pos = 0; FFFind() : FFObj(T_FIND) {} };
struct FFPacket { DWORD bytes; ULONG_PTR key; OVERLAPPED* ov; DWORD error; };
struct FFPort : FFObj { std::deque<FFPacket> q; FFPort() : FFObj(T_PORT) {} };

static std::map<std::string, FFObj*>& names() { static std::map<std::string, FFObj*> m; return m; }

static FFObj* obj(HANDLE h) {
    if ((uintptr_t)h < 0x10000 || (intptr_t)h < 0 && (intptr_t)h > -16) return NULL; // NULL, pseudo handles
    FFObj* o = (FFObj*)h;
    return o->magic == kMagic ? o : NULL;
}
template <class T> static T* objOf(HANDLE h, int type) {
    FFObj* o = obj(h);
    if (!o || o->type != type) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    return (T*)o;
}
static void release(FFObj* o) {
    if (__atomic_sub_fetch(&o->refs, 1, __ATOMIC_ACQ_REL) > 0) return;
    if (!o->name.empty()) { Lock l; names().erase(o->name); }
    delete o;
}

// Named objects: same name and type -> same object plus ERROR_ALREADY_EXISTS.
template <class T, class Make> static HANDLE createNamed(const char* name, int type, Make make) {
    if (name && *name) {
        Lock l;
        auto it = names().find(name);
        if (it != names().end()) {
            if (it->second->type != type) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
            __atomic_add_fetch(&it->second->refs, 1, __ATOMIC_RELAXED);
            SetLastError(ERROR_ALREADY_EXISTS);
            return it->second;
        }
        T* o = make();
        o->name = name;
        names()[name] = o;
        SetLastError(0);
        return o;
    }
    SetLastError(0);
    return make();
}
static HANDLE openNamed(const char* name, int type) {
    Lock l;
    auto it = name ? names().find(name) : names().end();
    if (it == names().end() || it->second->type != type) { SetLastError(ERROR_FILE_NOT_FOUND); return NULL; }
    __atomic_add_fetch(&it->second->refs, 1, __ATOMIC_RELAXED);
    return it->second;
}

BOOL CloseHandle(HANDLE h) {
    if (h == GetCurrentProcess() || h == GetCurrentThread()) return TRUE;
    FFObj* o = obj(h);
    if (!o) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    release(o);
    return TRUE;
}

// ================================================================= critical sections / interlocked
void InitializeCriticalSection(CRITICAL_SECTION* cs) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&cs->m, &a);
    pthread_mutexattr_destroy(&a);
}
BOOL InitializeCriticalSectionAndSpinCount(CRITICAL_SECTION* cs, DWORD) { InitializeCriticalSection(cs); return TRUE; }
void DeleteCriticalSection(CRITICAL_SECTION* cs) { pthread_mutex_destroy(&cs->m); }
void EnterCriticalSection(CRITICAL_SECTION* cs) { pthread_mutex_lock(&cs->m); }
BOOL TryEnterCriticalSection(CRITICAL_SECTION* cs) { return pthread_mutex_trylock(&cs->m) == 0; }
void LeaveCriticalSection(CRITICAL_SECTION* cs) { pthread_mutex_unlock(&cs->m); }

LONG InterlockedIncrement(LONG volatile* p) { return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }
LONG InterlockedDecrement(LONG volatile* p) { return __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST); }
LONG InterlockedExchange(LONG volatile* p, LONG v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
LONG InterlockedExchangeAdd(LONG volatile* p, LONG v) { return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST); }
LONG InterlockedCompareExchange(LONG volatile* p, LONG exch, LONG cmp) {
    __atomic_compare_exchange_n(p, &cmp, exch, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return cmp; // the initial value either way
}

// ================================================================= events / mutexes / semaphores
HANDLE CreateEvent(SECURITY_ATTRIBUTES*, BOOL manualReset, BOOL initial, const char* name) {
    return createNamed<FFEvent>(name, T_EVENT, [&] { return new FFEvent(manualReset, initial); });
}
HANDLE OpenEvent(DWORD, BOOL, const char* name) { return openNamed(name, T_EVENT); }
BOOL SetEvent(HANDLE h) {
    FFEvent* e = objOf<FFEvent>(h, T_EVENT);
    if (!e) return FALSE;
    Lock l; e->state = true; pthread_cond_broadcast(&g_cv);
    return TRUE;
}
BOOL ResetEvent(HANDLE h) {
    FFEvent* e = objOf<FFEvent>(h, T_EVENT);
    if (!e) return FALSE;
    Lock l; e->state = false;
    return TRUE;
}
// ponytail: set+reset under the lock wakes nobody reliably; nothing in the client calls PulseEvent.
BOOL PulseEvent(HANDLE h) { return ResetEvent(h); }

HANDLE CreateMutex(SECURITY_ATTRIBUTES*, BOOL owned, const char* name) {
    HANDLE h = createNamed<FFMutex>(name, T_MUTEX, [&] { return new FFMutex(); });
    if (h && owned && GetLastError() != ERROR_ALREADY_EXISTS) { Lock l; ((FFMutex*)h)->owner = GetCurrentThreadId(); ((FFMutex*)h)->count = 1; }
    return h;
}
HANDLE OpenMutex(DWORD, BOOL, const char* name) { return openNamed(name, T_MUTEX); }
BOOL ReleaseMutex(HANDLE h) {
    FFMutex* m = objOf<FFMutex>(h, T_MUTEX);
    if (!m) return FALSE;
    Lock l;
    if (m->count == 0 || m->owner != GetCurrentThreadId()) { SetLastError(ERROR_NOT_OWNER); return FALSE; }
    if (--m->count == 0) { m->owner = 0; pthread_cond_broadcast(&g_cv); }
    return TRUE;
}
HANDLE CreateSemaphore(SECURITY_ATTRIBUTES*, LONG initial, LONG maximum, const char* name) {
    if (maximum <= 0 || initial < 0 || initial > maximum) { SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    return createNamed<FFSem>(name, T_SEM, [&] { return new FFSem(initial, maximum); });
}
BOOL ReleaseSemaphore(HANDLE h, LONG count, LONG* prev) {
    FFSem* s = objOf<FFSem>(h, T_SEM);
    if (!s) return FALSE;
    Lock l;
    if (count <= 0 || count > s->limit - s->count) { SetLastError(count <= 0 ? ERROR_INVALID_PARAMETER : ERROR_TOO_MANY_POSTS); return FALSE; }
    if (prev) *prev = s->count;
    s->count += count;
    pthread_cond_broadcast(&g_cv);
    return TRUE;
}

// ================================================================= waits (g_lk held)
static bool signaled(FFObj* o, DWORD self) {
    switch (o->type) {
    case T_EVENT: return ((FFEvent*)o)->state;
    case T_MUTEX: return ((FFMutex*)o)->count == 0 || ((FFMutex*)o)->owner == self;
    case T_SEM: return ((FFSem*)o)->count > 0;
    case T_THREAD: return ((FFThread*)o)->done;
    case T_PORT: return !((FFPort*)o)->q.empty();
    default: return true; // files and find handles count as signaled, like completed I/O
    }
}
static void consume(FFObj* o, DWORD self) {
    switch (o->type) {
    case T_EVENT: if (!((FFEvent*)o)->manual) ((FFEvent*)o)->state = false; break;
    case T_MUTEX: ((FFMutex*)o)->owner = self; ((FFMutex*)o)->count++; break;
    case T_SEM: ((FFSem*)o)->count--; break;
    default: break;
    }
}
// Waits on g_cv until pred() holds or the timeout passes. Caller holds g_lk.
template <class Pred> static bool waitUntil(DWORD ms, Pred pred) {
    uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC);
    while (!pred()) {
        if (ms == 0) return false;
        if (ms == INFINITE) { pthread_cond_wait(&g_cv, &g_lk); continue; }
        uint64_t spent = clock_gettime_nsec_np(CLOCK_MONOTONIC) - start, total = (uint64_t)ms * 1000000u;
        if (spent >= total) return pred();
        uint64_t left = total - spent;
        struct timespec ts = { (time_t)(left / 1000000000u), (int)(left % 1000000000u) };
        pthread_cond_timedwait_relative_np(&g_cv, &g_lk, &ts);
    }
    return true;
}

DWORD WaitForMultipleObjects(DWORD n, const HANDLE* hs, BOOL all, DWORD ms) {
    if (n == 0 || n > 64 || !hs) { SetLastError(ERROR_INVALID_PARAMETER); return WAIT_FAILED; }
    FFObj* o[64];
    for (DWORD i = 0; i < n; i++)
        if (!(o[i] = obj(hs[i]))) { SetLastError(ERROR_INVALID_HANDLE); return WAIT_FAILED; }
    DWORD self = GetCurrentThreadId(), hit = WAIT_TIMEOUT;
    Lock l;
    bool ok = waitUntil(ms, [&] {
        if (all) {
            for (DWORD i = 0; i < n; i++) if (!signaled(o[i], self)) return false;
            for (DWORD i = 0; i < n; i++) consume(o[i], self);
            hit = WAIT_OBJECT_0;
            return true;
        }
        for (DWORD i = 0; i < n; i++)
            if (signaled(o[i], self)) { consume(o[i], self); hit = WAIT_OBJECT_0 + i; return true; }
        return false;
    });
    return ok ? hit : WAIT_TIMEOUT;
}
DWORD WaitForSingleObject(HANDLE h, DWORD ms) { return WaitForMultipleObjects(1, &h, FALSE, ms); }

// ================================================================= threads
static thread_local FFThread* t_self = NULL;
static void finishThread(FFThread* t, DWORD code) {
    { Lock l; t->code = code; t->done = true; pthread_cond_broadcast(&g_cv); }
    release(t);
}
static void* threadMain(void* p) {
    FFThread* t = (FFThread*)p;
    { Lock l; waitUntil(INFINITE, [&] { return t->suspend <= 0; }); }
    t_self = t;
    DWORD code = 0;
    if (t->fn) code = t->fn(t->arg);
    else if (t->fnx) code = t->fnx(t->arg);
    else t->fn1(t->arg);
    finishThread(t, code);
    return NULL;
}
// Windows' default stack is 1 MB; macOS gives secondary threads only 512 KB.
static FFThread* startThread(FFThread* t, SIZE_T stack, bool suspended) {
    t->suspend = suspended ? 1 : 0;
    t->refs = 2; // the caller's handle + the running thread
    pthread_attr_t a;
    pthread_attr_init(&a);
    size_t sz = stack ? (size_t)stack : (size_t)1 << 20;
    if (sz < PTHREAD_STACK_MIN) sz = PTHREAD_STACK_MIN;
    sz = (sz + 16383) & ~(size_t)16383;
    pthread_attr_setstacksize(&a, sz);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_t th;
    int r = pthread_create(&th, &a, threadMain, t);
    pthread_attr_destroy(&a);
    if (r) { delete t; SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    t->tid = pthread_mach_thread_np(th);
    return t;
}
HANDLE CreateThread(SECURITY_ATTRIBUTES*, SIZE_T stack, LPTHREAD_START_ROUTINE fn, void* arg, DWORD flags, DWORD* id) {
    FFThread* t = new FFThread();
    t->fn = fn; t->arg = arg;
    if (!startThread(t, stack, flags & CREATE_SUSPENDED)) return NULL;
    if (id) *id = t->tid;
    return t;
}
// MSVC closes a _beginthread handle when the thread ends; Neuz.cpp still waits on it afterwards, so
// ponytail: the handle is simply never freed (one small object per _beginthread call).
uintptr_t _beginthread(void (*fn)(void*), unsigned stack, void* arg) {
    FFThread* t = new FFThread();
    t->fn1 = fn; t->arg = arg;
    return startThread(t, stack, false) ? (uintptr_t)t : (uintptr_t)-1;
}
uintptr_t _beginthreadex(void*, unsigned stack, unsigned (*fn)(void*), void* arg, unsigned flags, unsigned* id) {
    FFThread* t = new FFThread();
    t->fnx = fn; t->arg = arg;
    if (!startThread(t, stack, flags & CREATE_SUSPENDED)) return 0;
    if (id) *id = t->tid;
    return (uintptr_t)t;
}
void ExitThread(DWORD code) {
    if (t_self) { FFThread* t = t_self; t_self = NULL; finishThread(t, code); }
    pthread_exit(NULL);
}
void _endthread() { ExitThread(0); }
void _endthreadex(unsigned code) { ExitThread(code); }
BOOL TerminateThread(HANDLE, DWORD) { SetLastError(ERROR_CALL_NOT_IMPLEMENTED); return FALSE; } // no safe equivalent
BOOL GetExitCodeThread(HANDLE h, DWORD* code) {
    FFThread* t = objOf<FFThread>(h, T_THREAD);
    if (!t) return FALSE;
    Lock l; *code = t->done ? t->code : STILL_ACTIVE;
    return TRUE;
}
DWORD ResumeThread(HANDLE h) {
    FFThread* t = objOf<FFThread>(h, T_THREAD);
    if (!t) return (DWORD)-1;
    Lock l;
    int prev = t->suspend;
    if (prev > 0 && --t->suspend == 0) pthread_cond_broadcast(&g_cv);
    return (DWORD)prev;
}
// ponytail: only a thread that has not started yet can be held; a running thread keeps running.
DWORD SuspendThread(HANDLE h) {
    FFThread* t = objOf<FFThread>(h, T_THREAD);
    if (!t) return (DWORD)-1;
    Lock l;
    int prev = t->suspend;
    if (prev > 0) t->suspend++;
    return (DWORD)prev;
}
BOOL SetThreadPriority(HANDLE, int) { return TRUE; }
HANDLE GetCurrentThread() { return (HANDLE)(intptr_t)-2; }
DWORD GetCurrentThreadId() { return pthread_mach_thread_np(pthread_self()); }
HANDLE GetCurrentProcess() { return (HANDLE)(intptr_t)-1; }
DWORD GetCurrentProcessId() { return (DWORD)getpid(); }
BOOL TerminateProcess(HANDLE h, UINT code) {
    if (h != GetCurrentProcess()) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    fflush(NULL);
    _exit((int)code);
}
// No static destructors (other threads may still run), like ExitProcess from a statically linked CRT;
// stdio is flushed so the logs survive.
void ExitProcess(UINT code) { fflush(NULL); _exit((int)code); }
BOOL SetPriorityClass(HANDLE, DWORD) { return TRUE; }

// ================================================================= files
static void toFt(const struct timespec& ts, FILETIME* ft) {
    uint64_t v = ((uint64_t)ts.tv_sec + 11644473600ull) * 10000000u + (uint64_t)ts.tv_nsec / 100u;
    ft->dwLowDateTime = (DWORD)v; ft->dwHighDateTime = (DWORD)(v >> 32);
}
static struct timespec fromFt(const FILETIME* ft) {
    uint64_t v = ((uint64_t)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
    struct timespec ts = { (time_t)((int64_t)(v / 10000000u) - 11644473600ll), (int)((v % 10000000u) * 100u) };
    return ts;
}
static DWORD attrsOf(const struct stat& st, const char* leaf) {
    DWORD a = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_ARCHIVE;
    if (!(st.st_mode & S_IWUSR)) a |= FILE_ATTRIBUTE_READONLY;
    if (leaf && leaf[0] == '.' && strcmp(leaf, ".") && strcmp(leaf, "..")) a |= FILE_ATTRIBUTE_HIDDEN;
    return a;
}
DWORD ff_file_attributes(const struct stat& st, const char* leaf) { return attrsOf(st, leaf); } // kernel_fs.cpp

HANDLE CreateFile(const char* name, DWORD access, DWORD, SECURITY_ATTRIBUTES*, DWORD disp, DWORD flags, HANDLE) {
    char p[1024];
    ff_path(name, p, sizeof p);
    int of = O_CLOEXEC;
    bool r = access & (GENERIC_READ | 0x0001 /*FILE_READ_DATA*/), w = access & (GENERIC_WRITE | 0x0002 | 0x0004 | 0x10000000 /*GENERIC_ALL*/);
    of |= (r || !w) ? (w ? O_RDWR : O_RDONLY) : O_WRONLY;
    switch (disp) {
    case CREATE_NEW: of |= O_CREAT | O_EXCL; break;
    case CREATE_ALWAYS: of |= O_CREAT | O_TRUNC; break;
    case OPEN_EXISTING: break;
    case OPEN_ALWAYS: of |= O_CREAT; break;
    case TRUNCATE_EXISTING: of |= O_TRUNC; break;
    default: SetLastError(ERROR_INVALID_PARAMETER); return INVALID_HANDLE_VALUE;
    }
    bool existed = ::access(p, F_OK) == 0;
    int fd = open(p, of, 0666);
    if (fd < 0) { SetLastError(errno == EEXIST ? ERROR_FILE_EXISTS : ff_win_error(errno)); return INVALID_HANDLE_VALUE; }
    struct stat st;
    if (fstat(fd, &st) == 0 && S_ISDIR(st.st_mode) && !(flags & 0x02000000 /*FILE_FLAG_BACKUP_SEMANTICS*/)) {
        close(fd); SetLastError(ERROR_ACCESS_DENIED); return INVALID_HANDLE_VALUE;
    }
    SetLastError(existed && (disp == CREATE_ALWAYS || disp == OPEN_ALWAYS) ? ERROR_ALREADY_EXISTS : 0);
    return new FFFile(fd, true);
}
static FFFile* fileOf(HANDLE h) { return objOf<FFFile>(h, T_FILE); }

// Bridges for the kext package (declared in ff_api_kext.h): fd of a file handle, a handle owning fd, one more reference.
int ff_handle_fd(HANDLE h) { FFObj* o = obj(h); return o && o->type == T_FILE ? ((FFFile*)o)->fd : -1; }
HANDLE ff_fd_handle(int fd) { return new FFFile(fd, true); }
HANDLE ff_handle_ref(HANDLE h) { FFObj* o = obj(h); if (o) __atomic_add_fetch(&o->refs, 1, __ATOMIC_RELAXED); return o; }
BOOL ReadFile(HANDLE h, void* buf, DWORD n, DWORD* got, OVERLAPPED* ov) {
    FFFile* f = fileOf(h);
    if (got) *got = 0;
    if (!f) return FALSE;
    DWORD total = 0;
    off_t at = ov ? (off_t)(((uint64_t)ov->OffsetHigh << 32) | ov->Offset) : 0;
    while (total < n) {
        ssize_t k = ov ? pread(f->fd, (char*)buf + total, n - total, at + total) : read(f->fd, (char*)buf + total, n - total);
        if (k < 0 && errno == EINTR) continue;
        if (k < 0) { SetLastError(ff_win_error(errno)); if (got) *got = total; return FALSE; }
        if (k == 0) break;
        total += (DWORD)k;
    }
    if (got) *got = total;
    if (ov) { ov->Internal = 0; ov->InternalHigh = total; if (ov->hEvent) SetEvent(ov->hEvent); }
    return TRUE;
}
BOOL WriteFile(HANDLE h, const void* buf, DWORD n, DWORD* put, OVERLAPPED* ov) {
    FFFile* f = fileOf(h);
    if (put) *put = 0;
    if (!f) return FALSE;
    DWORD total = 0;
    off_t at = ov ? (off_t)(((uint64_t)ov->OffsetHigh << 32) | ov->Offset) : 0;
    while (total < n) {
        ssize_t k = ov ? pwrite(f->fd, (const char*)buf + total, n - total, at + total) : write(f->fd, (const char*)buf + total, n - total);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) { SetLastError(ff_win_error(errno)); if (put) *put = total; return FALSE; }
        total += (DWORD)k;
    }
    if (put) *put = total;
    if (ov) { ov->Internal = 0; ov->InternalHigh = total; if (ov->hEvent) SetEvent(ov->hEvent); }
    return TRUE;
}
DWORD SetFilePointer(HANDLE h, LONG dist, LONG* distHigh, DWORD method) {
    FFFile* f = fileOf(h);
    if (!f) return INVALID_SET_FILE_POINTER;
    int64_t off = distHigh ? (int64_t)(((uint64_t)(DWORD)*distHigh << 32) | (DWORD)dist) : (int64_t)dist;
    int wh = method == FILE_BEGIN ? SEEK_SET : method == FILE_CURRENT ? SEEK_CUR : SEEK_END;
    off_t r = lseek(f->fd, (off_t)off, wh);
    if (r < 0) { SetLastError(errno == EINVAL ? 131 /*ERROR_NEGATIVE_SEEK*/ : ff_win_error(errno)); return INVALID_SET_FILE_POINTER; }
    if (distHigh) *distHigh = (LONG)((uint64_t)r >> 32);
    SetLastError(0);
    return (DWORD)r;
}
DWORD GetFileSize(HANDLE h, DWORD* high) {
    FFFile* f = fileOf(h);
    struct stat st;
    if (!f || fstat(f->fd, &st)) return INVALID_FILE_SIZE;
    if (high) *high = (DWORD)((uint64_t)st.st_size >> 32);
    SetLastError(0);
    return (DWORD)st.st_size;
}
BOOL SetEndOfFile(HANDLE h) {
    FFFile* f = fileOf(h);
    if (!f) return FALSE;
    if (ftruncate(f->fd, lseek(f->fd, 0, SEEK_CUR))) { SetLastError(ff_win_error(errno)); return FALSE; }
    return TRUE;
}
BOOL FlushFileBuffers(HANDLE h) { FFFile* f = fileOf(h); return f && fsync(f->fd) == 0; }
BOOL GetFileTime(HANDLE h, FILETIME* c, FILETIME* a, FILETIME* w) {
    FFFile* f = fileOf(h);
    struct stat st;
    if (!f || fstat(f->fd, &st)) return FALSE;
    if (c) toFt(st.st_birthtimespec, c);
    if (a) toFt(st.st_atimespec, a);
    if (w) toFt(st.st_mtimespec, w);
    return TRUE;
}
BOOL SetFileTime(HANDLE h, const FILETIME*, const FILETIME* a, const FILETIME* w) {
    FFFile* f = fileOf(h);
    if (!f) return FALSE;
    struct timespec ts[2] = { { 0, UTIME_OMIT }, { 0, UTIME_OMIT } };
    if (a) ts[0] = fromFt(a);
    if (w) ts[1] = fromFt(w);
    if (futimens(f->fd, ts)) { SetLastError(ff_win_error(errno)); return FALSE; }
    return TRUE;
}

// ================================================================= find handles
// Windows wildcards, case-insensitive. "*.*" matches every name, "x.*" also matches "x".
static bool wild(const char* p, const char* s) {
    for (; *p; p++, s++) {
        if (*p == '*') {
            while (p[1] == '*') p++;
            if (!p[1]) return true;
            for (; *s; s++) if (wild(p + 1, s)) return true;
            return false;
        }
        if (!*s) return false;
        if (*p != '?' && tolower((unsigned char)*p) != tolower((unsigned char)*s)) return false;
    }
    return !*s;
}
bool ff_wildmatch(const char* pat, const char* name) {
    if (wild(pat, name)) return true;
    size_t n = strlen(pat);
    if (n >= 2 && pat[n - 2] == '.' && pat[n - 1] == '*') { std::string q(pat, n - 2); return wild(q.c_str(), name); }
    return false;
}
// Entries come back sorted case-insensitively, the order NTFS returns them in.
static FFFind* findAll(const char* pattern) {
    if (!pattern || !*pattern) { SetLastError(ERROR_PATH_NOT_FOUND); return NULL; }
    std::string pat(pattern);
    size_t cut = pat.find_last_of("\\/");
    std::string dirWin = cut == std::string::npos ? std::string() : pat.substr(0, cut + 1), mask = pat.substr(cut == std::string::npos ? 0 : cut + 1);
    if (dirWin.size() == 2 && dirWin[1] == ':') dirWin.clear(); // "C:" -> current directory
    char dir[1024];
    ff_path(dirWin.c_str(), dir, sizeof dir);
    if (!*dir) strcpy(dir, ".");
    if (mask.empty()) mask = "*";
    DIR* d = opendir(dir);
    if (!d) { SetLastError(errno == ENOENT || errno == ENOTDIR ? ERROR_PATH_NOT_FOUND : ff_win_error(errno)); return NULL; }
    FFFind* f = new FFFind();
    while (struct dirent* e = readdir(d)) {
        if (!ff_wildmatch(mask.c_str(), e->d_name) || strlen(e->d_name) >= MAX_PATH) continue;
        std::string full = std::string(dir) + "/" + e->d_name;
        struct stat st;
        if (stat(full.c_str(), &st)) continue;
        WIN32_FIND_DATA fd = {};
        fd.dwFileAttributes = attrsOf(st, e->d_name);
        toFt(st.st_birthtimespec, &fd.ftCreationTime);
        toFt(st.st_atimespec, &fd.ftLastAccessTime);
        toFt(st.st_mtimespec, &fd.ftLastWriteTime);
        uint64_t size = S_ISDIR(st.st_mode) ? 0 : (uint64_t)st.st_size;
        fd.nFileSizeHigh = (DWORD)(size >> 32); fd.nFileSizeLow = (DWORD)size;
        strcpy(fd.cFileName, e->d_name);
        f->items.push_back(fd);
    }
    closedir(d);
    std::sort(f->items.begin(), f->items.end(), [](const WIN32_FIND_DATA& a, const WIN32_FIND_DATA& b) { return strcasecmp(a.cFileName, b.cFileName) < 0; });
    if (f->items.empty()) { delete f; SetLastError(ERROR_FILE_NOT_FOUND); return NULL; }
    return f;
}
HANDLE FindFirstFile(const char* pattern, WIN32_FIND_DATA* out) {
    FFFind* f = findAll(pattern);
    if (!f) return INVALID_HANDLE_VALUE;
    *out = f->items[f->pos++];
    return f;
}
BOOL FindNextFile(HANDLE h, WIN32_FIND_DATA* out) {
    FFFind* f = objOf<FFFind>(h, T_FIND);
    if (!f) return FALSE;
    if (f->pos >= f->items.size()) { SetLastError(ERROR_NO_MORE_FILES); return FALSE; }
    *out = f->items[f->pos++];
    return TRUE;
}
BOOL FindClose(HANDLE h) {
    FFFind* f = objOf<FFFind>(h, T_FIND);
    if (!f) return FALSE;
    release(f);
    return TRUE;
}

// _findfirst handles are small integers: file.cpp keeps them in a (32-bit) `long`.
static std::vector<FFFind*>& findSlots() { static std::vector<FFFind*> v(1, (FFFind*)NULL); return v; }
static time_t ftToTime(const FILETIME& ft) { return fromFt(&ft).tv_sec; }
static void toFinddata(const WIN32_FIND_DATA& w, struct _finddata_t* out) {
    out->attrib = w.dwFileAttributes & (_A_RDONLY | _A_HIDDEN | _A_SYSTEM | _A_SUBDIR | _A_ARCH);
    out->time_create = ftToTime(w.ftCreationTime);
    out->time_access = ftToTime(w.ftLastAccessTime);
    out->time_write = ftToTime(w.ftLastWriteTime);
    out->size = w.nFileSizeLow;
    strcpy(out->name, w.cFileName);
}
intptr_t _findfirst(const char* pattern, struct _finddata_t* out) {
    FFFind* f = findAll(pattern);
    if (!f) { errno = ENOENT; return -1; }
    toFinddata(f->items[f->pos++], out);
    Lock l;
    auto& v = findSlots();
    for (size_t i = 1; i < v.size(); i++) if (!v[i]) { v[i] = f; return (intptr_t)i; }
    v.push_back(f);
    return (intptr_t)v.size() - 1;
}
static FFFind* findSlot(intptr_t h) {
    Lock l;
    auto& v = findSlots();
    return h > 0 && (size_t)h < v.size() ? v[(size_t)h] : NULL;
}
int _findnext(intptr_t h, struct _finddata_t* out) {
    FFFind* f = findSlot(h);
    if (!f) { errno = EINVAL; return -1; }
    if (f->pos >= f->items.size()) { errno = ENOENT; return -1; }
    toFinddata(f->items[f->pos++], out);
    return 0;
}
int _findclose(intptr_t h) {
    FFFind* f = findSlot(h);
    if (!f) { errno = EINVAL; return -1; }
    { Lock l; findSlots()[(size_t)h] = NULL; }
    release(f);
    return 0;
}

// ================================================================= I/O completion ports
// The queue itself; an association (CreateIoCompletionPort(socket, port, key)) is recorded so the
// socket layer can find its port and key with ff_iocp_lookup() and post with ff_iocp_post().
static std::map<HANDLE, std::pair<FFPort*, ULONG_PTR>>& assoc() { static std::map<HANDLE, std::pair<FFPort*, ULONG_PTR>> m; return m; }
HANDLE CreateIoCompletionPort(HANDLE file, HANDLE port, ULONG_PTR key, DWORD) {
    FFPort* p = port ? objOf<FFPort>(port, T_PORT) : new FFPort();
    if (!p) return NULL;
    if (file != INVALID_HANDLE_VALUE) { Lock l; assoc()[file] = std::make_pair(p, key); }
    return p;
}
BOOL ff_iocp_lookup(HANDLE file, HANDLE* port, ULONG_PTR* key) {
    Lock l;
    auto it = assoc().find(file);
    if (it == assoc().end()) return FALSE;
    *port = it->second.first; *key = it->second.second;
    return TRUE;
}
void ff_iocp_forget(HANDLE file) { Lock l; assoc().erase(file); }
BOOL ff_iocp_post(HANDLE port, DWORD bytes, ULONG_PTR key, OVERLAPPED* ov, DWORD error) {
    FFPort* p = objOf<FFPort>(port, T_PORT);
    if (!p) return FALSE;
    Lock l;
    p->q.push_back(FFPacket{ bytes, key, ov, error });
    pthread_cond_broadcast(&g_cv);
    return TRUE;
}
BOOL PostQueuedCompletionStatus(HANDLE port, DWORD bytes, ULONG_PTR key, OVERLAPPED* ov) { return ff_iocp_post(port, bytes, key, ov, 0); }
BOOL GetQueuedCompletionStatus(HANDLE port, DWORD* bytes, ULONG_PTR* key, OVERLAPPED** ov, DWORD ms) {
    FFPort* p = objOf<FFPort>(port, T_PORT);
    if (!p) { if (ov) *ov = NULL; return FALSE; }
    Lock l;
    if (!waitUntil(ms, [&] { return !p->q.empty(); })) { if (ov) *ov = NULL; SetLastError(WAIT_TIMEOUT); return FALSE; }
    FFPacket k = p->q.front();
    p->q.pop_front();
    if (bytes) *bytes = k.bytes;
    if (key) *key = k.key;
    if (ov) *ov = k.ov;
    if (k.error) { SetLastError(k.error); return FALSE; }
    return TRUE;
}

// ================================================================= console / toolhelp / processes
HANDLE GetStdHandle(DWORD which) {
    static FFFile in(0, false), out(1, false), err(2, false);
    static bool pinned = (in.refs = out.refs = err.refs = 1 << 30, true); // CloseHandle never frees them
    (void)pinned;
    return which == STD_INPUT_HANDLE ? (HANDLE)&in : which == STD_OUTPUT_HANDLE ? (HANDLE)&out : which == STD_ERROR_HANDLE ? (HANDLE)&err : INVALID_HANDLE_VALUE;
}
BOOL WriteConsole(HANDLE h, const void* buf, DWORD n, DWORD* written, void*) { return WriteFile(h, buf, n, written, NULL); }
BOOL SetConsoleTextAttribute(HANDLE, WORD) { return TRUE; }
BOOL SetConsoleTitle(const char*) { return TRUE; }
BOOL AllocConsole() { return TRUE; }
BOOL FreeConsole() { return TRUE; }
HANDLE CreateToolhelp32Snapshot(DWORD, DWORD) { SetLastError(ERROR_CALL_NOT_IMPLEMENTED); return INVALID_HANDLE_VALUE; }
BOOL Process32First(HANDLE, PROCESSENTRY32*) { SetLastError(ERROR_NO_MORE_FILES); return FALSE; }
BOOL Process32Next(HANDLE, PROCESSENTRY32*) { SetLastError(ERROR_NO_MORE_FILES); return FALSE; }
HANDLE OpenProcess(DWORD, BOOL, DWORD pid) {
    SetLastError(pid == (DWORD)getpid() ? 0 : ERROR_ACCESS_DENIED);
    return pid == (DWORD)getpid() ? GetCurrentProcess() : NULL;
}
BOOL GetExitCodeProcess(HANDLE h, DWORD* code) {
    if (h != GetCurrentProcess()) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    *code = STILL_ACTIVE;
    return TRUE;
}

// ================================================================= overlapped results (see ff_api_kernel.h)
BOOL GetOverlappedResult(HANDLE, OVERLAPPED* ov, DWORD* bytes, BOOL wait) {
    if (!ov) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    while (__atomic_load_n(&ov->Internal, __ATOMIC_ACQUIRE) == STATUS_PENDING) {
        if (!wait) { SetLastError(ERROR_IO_INCOMPLETE); return FALSE; }
        if (obj(ov->hEvent)) WaitForSingleObject(ov->hEvent, 10); // re-checks Internal at least every 10 ms
        else Sleep(1);
    }
    if (bytes) *bytes = (DWORD)ov->InternalHigh;
    if (ov->Internal) { SetLastError((DWORD)ov->Internal); return FALSE; }
    return TRUE;
}
