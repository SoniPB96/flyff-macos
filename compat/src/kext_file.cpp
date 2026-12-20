// kext package: files by name and by handle, pipes, file mappings, handle duplication, the W file
// functions DC imports, module handles and resources. Compiled with the game's flags: never write `long`.
// Rules: compat/ff_api_kext.h. Test: tests/run_kext_test.sh.
#include "kext_native.h"
#include "kext_internal.h"

DWORD ff_file_attributes(const struct stat& st, const char* leaf); // kernel_handles.cpp

// ff_handle_fd / ff_fd_handle / ff_handle_ref live in kernel_handles.cpp (declared in ff_api_kext.h).

static int fdOf(HANDLE h) {
    int fd = ff_handle_fd(h);
    if (fd < 0) SetLastError(ERROR_INVALID_HANDLE);
    return fd;
}
static LONGLONG ft64(const struct timespec& ts) {
    FILETIME ft;
    ff_kx_ft(ts, &ft);
    return (LONGLONG)(((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime);
}
static struct timespec fromFt64(LONGLONG v) {
    struct timespec ts = { (time_t)((int64_t)((uint64_t)v / 10000000u) - 11644473600ll), (int)(((uint64_t)v % 10000000u) * 100u) };
    return ts;
}
static std::string pathOf(int fd) { // POSIX path of an open descriptor ("" if unknown)
    char p[PATH_MAX] = "";
    return fcntl(fd, F_GETPATH, p) == 0 ? std::string(p) : std::string();
}

// ================================================================= files by name
BOOL GetFileAttributesExA(LPCSTR name, GET_FILEEX_INFO_LEVELS level, LPVOID out) {
    if (!name || !out || level != GetFileExInfoStandard) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    char p[1024];
    ff_path(name, p, sizeof p);
    struct stat st;
    if (stat(p, &st)) { SetLastError(ff_win_error(errno)); return FALSE; }
    WIN32_FILE_ATTRIBUTE_DATA* d = (WIN32_FILE_ATTRIBUTE_DATA*)out;
    const char* leaf = strrchr(p, '/');
    d->dwFileAttributes = ff_file_attributes(st, leaf ? leaf + 1 : p);
    ff_kx_ft(st.st_birthtimespec, &d->ftCreationTime);
    ff_kx_ft(st.st_atimespec, &d->ftLastAccessTime);
    ff_kx_ft(st.st_mtimespec, &d->ftLastWriteTime);
    uint64_t size = S_ISDIR(st.st_mode) ? 0 : (uint64_t)st.st_size;
    d->nFileSizeHigh = (DWORD)(size >> 32);
    d->nFileSizeLow = (DWORD)size;
    return TRUE;
}
BOOL GetFileAttributesExW(LPCWSTR name, GET_FILEEX_INFO_LEVELS level, LPVOID out) {
    std::string n = ff_kx_u8(name);
    return GetFileAttributesExA(name ? n.c_str() : NULL, level, out);
}

BOOL MoveFileExA(LPCSTR from, LPCSTR to, DWORD flags) {
    if (!from) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    char a[1024], b[1024];
    ff_path(from, a, sizeof a);
    struct stat sa, sb;
    if (lstat(a, &sa)) { SetLastError(ff_win_error(errno)); return FALSE; }
    if (!to) { // delete "at reboot": done now
        if (!(flags & MOVEFILE_DELAY_UNTIL_REBOOT)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
        if (S_ISDIR(sa.st_mode) ? rmdir(a) : unlink(a)) { SetLastError(ff_win_error(errno)); return FALSE; }
        return TRUE;
    }
    ff_path(to, b, sizeof b);
    bool exists = lstat(b, &sb) == 0 && !(sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino); // same file: a case change
    if (exists && !(flags & MOVEFILE_REPLACE_EXISTING)) { SetLastError(ERROR_ALREADY_EXISTS); return FALSE; }
    if (exists && S_ISDIR(sb.st_mode)) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    if (rename(a, b) == 0) return TRUE;
    if (errno == EXDEV && (flags & MOVEFILE_COPY_ALLOWED) && !S_ISDIR(sa.st_mode)) return CopyFile(from, to, FALSE) && DeleteFile(from);
    SetLastError(ff_win_error(errno));
    return FALSE;
}
BOOL MoveFileExW(LPCWSTR from, LPCWSTR to, DWORD flags) {
    std::string a = ff_kx_u8(from), b = ff_kx_u8(to);
    return MoveFileExA(from ? a.c_str() : NULL, to ? b.c_str() : NULL, flags);
}

BOOL ReplaceFileA(LPCSTR replaced, LPCSTR replacement, LPCSTR backup, DWORD, LPVOID, LPVOID) {
    if (!replaced || !replacement) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    char a[1024], b[1024], c[1024];
    ff_path(replaced, a, sizeof a);
    ff_path(replacement, b, sizeof b);
    struct stat st;
    if (stat(a, &st) || access(b, F_OK)) { SetLastError(ERROR_FILE_NOT_FOUND); return FALSE; }
    if (backup && rename(a, ff_path(backup, c, sizeof c))) { SetLastError(ERROR_UNABLE_TO_REMOVE_REPLACED); return FALSE; }
    if (rename(b, a)) { SetLastError(backup ? ERROR_UNABLE_TO_MOVE_REPLACEMENT_2 : ERROR_UNABLE_TO_MOVE_REPLACEMENT); return FALSE; }
    chmod(a, st.st_mode & 07777); // the result keeps the replaced file's attributes, as on Windows
    return TRUE;
}

UINT GetTempFileNameA(LPCSTR path, LPCSTR prefix, UINT unique, LPSTR out) {
    if (!path || !out) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    std::string dir = path, pre = prefix ? std::string(prefix).substr(0, 3) : std::string();
    if (!dir.empty() && dir.back() != '\\' && dir.back() != '/') dir += '\\';
    if (dir.size() + pre.size() + 8 >= MAX_PATH) { SetLastError(ERROR_BUFFER_OVERFLOW); return 0; }
    auto make = [&](UINT n) { char b[16]; snprintf(b, sizeof b, "%X.TMP", n & 0xFFFF); return dir + pre + b; };
    if (unique) { strcpy(out, make(unique).c_str()); return unique; }
    UINT start = GetTickCount();
    for (UINT i = 0; i < 0xFFFF; i++) {
        UINT n = (start + i) % 0xFFFF + 1; // 1 .. 0xFFFF
        std::string name = make(n);
        HANDLE h = CreateFile(name.c_str(), GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); strcpy(out, name.c_str()); return n; }
        if (GetLastError() != ERROR_FILE_EXISTS) return 0; // e.g. the folder does not exist
    }
    SetLastError(ERROR_FILE_EXISTS);
    return 0;
}

DWORD GetShortPathNameA(LPCSTR longPath, LPSTR shortPath, DWORD n) {
    if (!longPath) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    char p[1024];
    if (access(ff_path(longPath, p, sizeof p), F_OK)) { SetLastError(ff_win_error(errno)); return 0; }
    return ff_kx_put(std::string(longPath), shortPath, n);
}

DWORD SearchPathA(LPCSTR path, LPCSTR file, LPCSTR ext, DWORD n, LPSTR buf, LPSTR* filePart) {
    if (!file || !*file) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    std::string name = file;
    const char* base = file;
    for (const char* s = file; *s; s++) if (*s == '\\' || *s == '/' || *s == ':') base = s + 1;
    if (ext && *ext && !strchr(base, '.')) name += ext;
    std::vector<std::string> dirs;
    auto split = [&](const char* list, char sep) {
        for (const char* s = list; s && *s;) {
            const char* e = strchr(s, sep);
            std::string d(s, e ? (size_t)(e - s) : strlen(s));
            if (!d.empty()) dirs.push_back(d);
            s = e ? e + 1 : NULL;
        }
    };
    if (base != file) dirs.push_back(std::string()); // the name has a folder: only there
    else if (path) split(path, ';');
    else {
        char exe[1024];
        if (GetModuleFileName(NULL, exe, sizeof exe)) { char* s = strrchr(exe, '\\'); if (s) { *s = 0; dirs.push_back(exe); } }
        dirs.push_back(".");
        split(getenv("PATH"), ':');
    }
    for (const std::string& d : dirs) {
        std::string cand = d.empty() ? name : d + "\\" + name;
        char p[1024];
        if (access(ff_path(cand.c_str(), p, sizeof p), F_OK)) continue;
        char full[1024];
        GetFullPathName(cand.c_str(), sizeof full, full, NULL);
        DWORD r = ff_kx_put(std::string(full), buf, n);
        if (filePart && buf && r < n) { char* s = strrchr(buf, '\\'); *filePart = s ? s + 1 : buf; }
        return r;
    }
    SetLastError(ERROR_FILE_NOT_FOUND);
    return 0;
}

BOOLEAN CreateSymbolicLinkA(LPCSTR link, LPCSTR target, DWORD) {
    if (!link || !target) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    char l[1024], t[1024];
    if (symlink(ff_path(target, t, sizeof t), ff_path(link, l, sizeof l))) { SetLastError(ff_win_error(errno)); return FALSE; }
    return TRUE;
}
BOOLEAN CreateSymbolicLinkW(LPCWSTR link, LPCWSTR target, DWORD flags) {
    std::string l = ff_kx_u8(link), t = ff_kx_u8(target);
    return CreateSymbolicLinkA(link ? l.c_str() : NULL, target ? t.c_str() : NULL, flags);
}

// ================================================================= find handles (the kernel's)
static void toFindW(const WIN32_FIND_DATA& a, WIN32_FIND_DATAW* w) {
    w->dwFileAttributes = a.dwFileAttributes;
    w->ftCreationTime = a.ftCreationTime;
    w->ftLastAccessTime = a.ftLastAccessTime;
    w->ftLastWriteTime = a.ftLastWriteTime;
    w->nFileSizeHigh = a.nFileSizeHigh;
    w->nFileSizeLow = a.nFileSizeLow;
    w->dwReserved0 = a.dwReserved0;
    w->dwReserved1 = a.dwReserved1;
    std::wstring n = ff_kx_w(a.cFileName), alt = ff_kx_w(a.cAlternateFileName);
    wcsncpy(w->cFileName, n.c_str(), MAX_PATH - 1);
    w->cFileName[MAX_PATH - 1] = 0;
    wcsncpy(w->cAlternateFileName, alt.c_str(), 13);
    w->cAlternateFileName[13] = 0;
}
HANDLE FindFirstFileExA(LPCSTR name, FINDEX_INFO_LEVELS level, LPVOID data, FINDEX_SEARCH_OPS op, LPVOID filter, DWORD) {
    if (!data || filter || level >= FindExInfoMaxInfoLevel || op >= FindExSearchLimitToDevices) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    return FindFirstFile(name, (WIN32_FIND_DATA*)data);
}
HANDLE FindFirstFileExW(LPCWSTR name, FINDEX_INFO_LEVELS level, LPVOID data, FINDEX_SEARCH_OPS op, LPVOID filter, DWORD flags) {
    WIN32_FIND_DATA a;
    std::string n = ff_kx_u8(name);
    HANDLE h = FindFirstFileExA(name ? n.c_str() : NULL, level, data ? &a : NULL, op, filter, flags);
    if (h != INVALID_HANDLE_VALUE) toFindW(a, (WIN32_FIND_DATAW*)data);
    return h;
}
BOOL FindNextFileW(HANDLE h, LPWIN32_FIND_DATAW out) {
    WIN32_FIND_DATA a;
    if (!FindNextFile(h, &a)) return FALSE;
    toFindW(a, out);
    return TRUE;
}

// ================================================================= W wrappers
HANDLE CreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags, HANDLE tmpl) {
    return CreateFile(ff_kx_u8(name).c_str(), access, share, sa, disp, flags, tmpl);
}
BOOL DeleteFileW(LPCWSTR name) { return DeleteFile(ff_kx_u8(name).c_str()); }
BOOL CreateDirectoryW(LPCWSTR path, LPSECURITY_ATTRIBUTES sa) { return CreateDirectory(ff_kx_u8(path).c_str(), sa); }
DWORD GetModuleFileNameW(HMODULE mod, LPWSTR buf, DWORD n) {
    char a[4096];
    if (!GetModuleFileName(mod, a, sizeof a)) return 0;
    std::wstring w = ff_kx_w(a);
    if (!buf || !n) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    if (w.size() >= n) { wmemcpy(buf, w.c_str(), n - 1); buf[n - 1] = 0; SetLastError(ERROR_INSUFFICIENT_BUFFER); return n; }
    wmemcpy(buf, w.c_str(), w.size() + 1);
    SetLastError(0);
    return (DWORD)w.size();
}
DWORD GetTempPathW(DWORD n, LPWSTR buf) {
    char a[1024];
    return GetTempPath(sizeof a, a) ? ff_kx_put(ff_kx_w(a), buf, n) : 0;
}
UINT GetSystemDirectoryW(LPWSTR buf, UINT n) {
    char a[MAX_PATH];
    GetSystemDirectory(a, sizeof a);
    return ff_kx_put(ff_kx_w(a), buf, n);
}

// ================================================================= files by handle
BOOL GetFileSizeEx(HANDLE h, PLARGE_INTEGER size) {
    int fd = fdOf(h);
    struct stat st;
    if (fd < 0) return FALSE;
    if (fstat(fd, &st)) { SetLastError(ff_win_error(errno)); return FALSE; }
    size->QuadPart = (LONGLONG)st.st_size;
    return TRUE;
}
BOOL SetFilePointerEx(HANDLE h, LARGE_INTEGER dist, PLARGE_INTEGER newPos, DWORD method) {
    int fd = fdOf(h);
    if (fd < 0) return FALSE;
    if (method > FILE_END) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    off_t r = lseek(fd, (off_t)dist.QuadPart, method == FILE_BEGIN ? SEEK_SET : method == FILE_CURRENT ? SEEK_CUR : SEEK_END);
    if (r < 0) { SetLastError(errno == EINVAL ? ERROR_NEGATIVE_SEEK : ff_win_error(errno)); return FALSE; }
    if (newPos) newPos->QuadPart = (LONGLONG)r;
    return TRUE;
}
DWORD GetFileType(HANDLE h) {
    int fd = fdOf(h);
    struct stat st;
    if (fd < 0) return FILE_TYPE_UNKNOWN;
    if (fstat(fd, &st)) { SetLastError(ff_win_error(errno)); return FILE_TYPE_UNKNOWN; }
    SetLastError(0);
    if (S_ISREG(st.st_mode) || S_ISDIR(st.st_mode)) return FILE_TYPE_DISK;
    if (S_ISCHR(st.st_mode)) return FILE_TYPE_CHAR;
    if (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)) return FILE_TYPE_PIPE;
    return FILE_TYPE_UNKNOWN;
}

BOOL GetFileInformationByHandleEx(HANDLE h, FILE_INFO_BY_HANDLE_CLASS cls, LPVOID out, DWORD size) {
    int fd = fdOf(h);
    if (fd < 0) return FALSE;
    struct stat st;
    if (fstat(fd, &st)) { SetLastError(ff_win_error(errno)); return FALSE; }
    std::string path = pathOf(fd);
    size_t slash = path.rfind('/');
    DWORD attrs = ff_file_attributes(st, path.c_str() + (slash == std::string::npos ? 0 : slash + 1));
    auto fits = [&](size_t need) {
        if (out && size >= need) return true;
        SetLastError(ERROR_BAD_LENGTH);
        return false;
    };
    switch (cls) {
    case FileBasicInfo: {
        if (!fits(sizeof(FILE_BASIC_INFO))) return FALSE;
        FILE_BASIC_INFO* b = (FILE_BASIC_INFO*)out;
        b->CreationTime.QuadPart = ft64(st.st_birthtimespec);
        b->LastAccessTime.QuadPart = ft64(st.st_atimespec);
        b->LastWriteTime.QuadPart = ft64(st.st_mtimespec);
        b->ChangeTime.QuadPart = ft64(st.st_ctimespec);
        b->FileAttributes = attrs;
        return TRUE;
    }
    case FileStandardInfo: {
        if (!fits(sizeof(FILE_STANDARD_INFO))) return FALSE;
        FILE_STANDARD_INFO* s = (FILE_STANDARD_INFO*)out;
        s->AllocationSize.QuadPart = (LONGLONG)st.st_blocks * 512;
        s->EndOfFile.QuadPart = S_ISDIR(st.st_mode) ? 0 : (LONGLONG)st.st_size;
        s->NumberOfLinks = st.st_nlink;
        s->DeletePending = st.st_nlink == 0; // unlinked while open
        s->Directory = S_ISDIR(st.st_mode);
        return TRUE;
    }
    case FileAttributeTagInfo: {
        if (!fits(sizeof(FILE_ATTRIBUTE_TAG_INFO))) return FALSE;
        ((FILE_ATTRIBUTE_TAG_INFO*)out)->FileAttributes = attrs;
        ((FILE_ATTRIBUTE_TAG_INFO*)out)->ReparseTag = 0;
        return TRUE;
    }
    case FileNameInfo: {
        const size_t head = offsetof(FILE_NAME_INFO, FileName);
        if (!fits(head)) return FALSE;
        char win[1024];
        std::wstring w = ff_kx_w(ff_winpath(path.c_str(), win, sizeof win));
        FILE_NAME_INFO* n = (FILE_NAME_INFO*)out;
        n->FileNameLength = (DWORD)(w.size() * sizeof(WCHAR));
        size_t room = (size - head) / sizeof(WCHAR);
        wmemcpy(n->FileName, w.c_str(), w.size() < room ? w.size() : room); // not terminated, like Windows
        if (room < w.size()) { SetLastError(ERROR_MORE_DATA); return FALSE; }
        return TRUE;
    }
    default:
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
}

BOOL SetFileInformationByHandle(HANDLE h, FILE_INFO_BY_HANDLE_CLASS cls, LPVOID in, DWORD size) {
    int fd = fdOf(h);
    if (fd < 0) return FALSE;
    auto fits = [&](size_t need) {
        if (in && size >= need) return true;
        SetLastError(ERROR_BAD_LENGTH);
        return false;
    };
    auto fail = [] { SetLastError(ff_win_error(errno)); return FALSE; };
    switch (cls) {
    case FileBasicInfo: {
        if (!fits(sizeof(FILE_BASIC_INFO))) return FALSE;
        const FILE_BASIC_INFO* b = (const FILE_BASIC_INFO*)in;
        struct timespec ts[2] = { { 0, UTIME_OMIT }, { 0, UTIME_OMIT } }; // 0 (and -1) leave a time alone
        if (b->LastAccessTime.QuadPart > 0) ts[0] = fromFt64(b->LastAccessTime.QuadPart);
        if (b->LastWriteTime.QuadPart > 0) ts[1] = fromFt64(b->LastWriteTime.QuadPart);
        if (futimens(fd, ts)) return fail();
        struct stat st;
        if (b->FileAttributes && fstat(fd, &st) == 0) {
            mode_t m = (b->FileAttributes & FILE_ATTRIBUTE_READONLY) ? (st.st_mode & ~(mode_t)0222) : (st.st_mode | S_IWUSR);
            if (fchmod(fd, m & 07777)) return fail();
        }
        return TRUE;
    }
    case FileEndOfFileInfo:
        if (!fits(sizeof(FILE_END_OF_FILE_INFO))) return FALSE;
        if (ftruncate(fd, (off_t)((const FILE_END_OF_FILE_INFO*)in)->EndOfFile.QuadPart)) return fail();
        return TRUE;
    case FileAllocationInfo:
        return fits(sizeof(FILE_ALLOCATION_INFO)); // the file system allocates on its own
    case FileDispositionInfo: {
        if (!fits(sizeof(FILE_DISPOSITION_INFO))) return FALSE;
        if (!((const FILE_DISPOSITION_INFO*)in)->DeleteFile) return TRUE;
        std::string p = pathOf(fd);
        struct stat st;
        if (p.empty() || fstat(fd, &st)) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
        if (S_ISDIR(st.st_mode) ? rmdir(p.c_str()) : unlink(p.c_str())) return fail();
        return TRUE;
    }
    case FileRenameInfo: {
        const size_t head = offsetof(FILE_RENAME_INFO, FileName);
        const FILE_RENAME_INFO* r = (const FILE_RENAME_INFO*)in;
        if (!fits(head) || size < head + r->FileNameLength || r->RootDirectory) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
        std::string to = ff_kx_u8(r->FileName, (int)(r->FileNameLength / sizeof(WCHAR))), from = pathOf(fd);
        char b[1024];
        ff_path(to.c_str(), b, sizeof b);
        if (!r->ReplaceIfExists && access(b, F_OK) == 0) { SetLastError(ERROR_ALREADY_EXISTS); return FALSE; }
        if (from.empty() || rename(from.c_str(), b)) return fail();
        return TRUE;
    }
    default:
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
}

// fcntl open-file-description locks: owned by the handle, so a second handle of this process conflicts too.
static BOOL lockRange(HANDLE h, DWORD offLow, DWORD offHigh, DWORD lenLow, DWORD lenHigh, short type) {
    int fd = fdOf(h);
    if (fd < 0) return FALSE;
    uint64_t off = ((uint64_t)offHigh << 32) | offLow, len = ((uint64_t)lenHigh << 32) | lenLow;
    if (!len) return TRUE;
    struct flock fl = {};
    fl.l_whence = SEEK_SET;
    fl.l_type = type;
    fl.l_start = (off_t)(off > (uint64_t)INT64_MAX ? INT64_MAX : off);
    fl.l_len = off + len < off || off + len > (uint64_t)INT64_MAX ? 0 : (off_t)len; // 0 = up to infinity
    if (fcntl(fd, F_OFD_SETLK, &fl) == 0) return TRUE;
    SetLastError(type == F_UNLCK ? ERROR_NOT_LOCKED : ERROR_LOCK_VIOLATION);
    return FALSE;
}
BOOL LockFile(HANDLE h, DWORD offLow, DWORD offHigh, DWORD lenLow, DWORD lenHigh) { return lockRange(h, offLow, offHigh, lenLow, lenHigh, F_WRLCK); }
BOOL UnlockFile(HANDLE h, DWORD offLow, DWORD offHigh, DWORD lenLow, DWORD lenHigh) { return lockRange(h, offLow, offHigh, lenLow, lenHigh, F_UNLCK); }

// ================================================================= pipes, duplicates
BOOL CreatePipe(PHANDLE readEnd, PHANDLE writeEnd, LPSECURITY_ATTRIBUTES, DWORD) {
    int fds[2];
    if (!readEnd || !writeEnd) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (pipe(fds)) { SetLastError(ff_win_error(errno)); return FALSE; }
    HANDLE r = ff_fd_handle(fds[0]), w = ff_fd_handle(fds[1]);
    if (!r || !w) {
        if (r) CloseHandle(r);
        if (w) CloseHandle(w);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    *readEnd = r;
    *writeEnd = w;
    return TRUE;
}

BOOL DuplicateHandle(HANDLE srcProcess, HANDLE src, HANDLE dstProcess, LPHANDLE dst, DWORD, BOOL, DWORD options) {
    // OpenProcess(own pid) hands out the pseudo handle as well.
    if (srcProcess != GetCurrentProcess() || dstProcess != GetCurrentProcess()) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    bool pseudo = src == GetCurrentProcess() || src == GetCurrentThread();
    HANDLE r = pseudo ? src : ff_handle_ref(src);
    if (!r) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (dst) *dst = r;
    else if (!pseudo) CloseHandle(r);
    if (options & DUPLICATE_CLOSE_SOURCE) CloseHandle(src);
    return TRUE;
}

// ================================================================= file mappings
static pthread_mutex_t g_viewLock = PTHREAD_MUTEX_INITIALIZER;
static std::map<uintptr_t, uint64_t>& views() { static std::map<uintptr_t, uint64_t> m; return m; }

HANDLE CreateFileMappingA(HANDLE file, LPSECURITY_ATTRIBUTES, DWORD protect, DWORD sizeHigh, DWORD sizeLow, LPCSTR) {
    uint64_t size = ((uint64_t)sizeHigh << 32) | sizeLow;
    DWORD p = protect & 0xFF;
    bool writable = p == PAGE_READWRITE || p == PAGE_WRITECOPY || p == PAGE_EXECUTE_READWRITE || p == PAGE_EXECUTE_WRITECOPY;
    int fd;
    if (file == INVALID_HANDLE_VALUE) { // backed by the "paging file": an unlinked temporary file
        if (!size) { SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
        const char* t = getenv("TMPDIR");
        std::string tmpl = t && *t ? t : "/tmp";
        if (tmpl.back() != '/') tmpl += '/';
        tmpl += "ffmap.XXXXXX";
        fd = mkstemp(&tmpl[0]);
        if (fd < 0) { SetLastError(ff_win_error(errno)); return NULL; }
        unlink(tmpl.c_str());
        if (ftruncate(fd, (off_t)size)) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); close(fd); return NULL; }
    } else {
        int src = fdOf(file);
        struct stat st;
        if (src < 0) return NULL;
        if (fstat(src, &st)) { SetLastError(ff_win_error(errno)); return NULL; }
        if (!size && !st.st_size) { SetLastError(ERROR_FILE_INVALID); return NULL; }
        if (size > (uint64_t)st.st_size) { // a larger mapping grows the file
            if (!writable) { SetLastError(ERROR_ACCESS_DENIED); return NULL; }
            if (ftruncate(src, (off_t)size)) { SetLastError(ff_win_error(errno)); return NULL; }
        }
        fd = fcntl(src, F_DUPFD_CLOEXEC, 0);
        if (fd < 0) { SetLastError(ff_win_error(errno)); return NULL; }
    }
    HANDLE h = ff_fd_handle(fd);
    SetLastError(h ? 0 : ERROR_NOT_ENOUGH_MEMORY);
    return h;
}

LPVOID MapViewOfFile(HANDLE mapping, DWORD access, DWORD offHigh, DWORD offLow, SIZE_T bytes) {
    int fd = fdOf(mapping);
    struct stat st;
    if (fd < 0) return NULL;
    uint64_t off = ((uint64_t)offHigh << 32) | offLow;
    if (off % 65536) { SetLastError(ERROR_MAPPED_ALIGNMENT); return NULL; }
    if (fstat(fd, &st)) { SetLastError(ff_win_error(errno)); return NULL; }
    uint64_t size = bytes ? (uint64_t)bytes : ((uint64_t)st.st_size > off ? (uint64_t)st.st_size - off : 0);
    if (!size || off + size > (uint64_t)st.st_size) { SetLastError(ERROR_ACCESS_DENIED); return NULL; }
    bool cow = (access & FILE_MAP_COPY) && !(access & FILE_MAP_WRITE);
    int prot = 1 | ((access & FILE_MAP_WRITE) || cow ? 2 : 0) | (access & FILE_MAP_EXECUTE ? 4 : 0);
    void* v = ff_kx_map(fd, off, size, prot, cow);
    if (!v && (prot & 4)) v = ff_kx_map(fd, off, size, prot & 3, cow); // no executable file mappings on arm64 macOS
    if (!v) { SetLastError(errno == EACCES ? ERROR_ACCESS_DENIED : ff_win_error(errno)); return NULL; }
    pthread_mutex_lock(&g_viewLock);
    views()[(uintptr_t)v] = size;
    pthread_mutex_unlock(&g_viewLock);
    return v;
}
BOOL UnmapViewOfFile(LPCVOID base) {
    pthread_mutex_lock(&g_viewLock);
    auto it = views().find((uintptr_t)base);
    uint64_t size = it == views().end() ? 0 : it->second;
    if (size) views().erase(it);
    pthread_mutex_unlock(&g_viewLock);
    if (!size) { SetLastError(ERROR_INVALID_ADDRESS); return FALSE; }
    ff_kx_unmap((void*)base, size);
    return TRUE;
}
BOOL FlushViewOfFile(LPCVOID addr, SIZE_T bytes) {
    uintptr_t a = (uintptr_t)addr, base = 0;
    uint64_t size = 0;
    pthread_mutex_lock(&g_viewLock);
    auto it = views().upper_bound(a);
    if (it != views().begin() && a < (--it)->first + it->second) { base = it->first; size = it->second; }
    pthread_mutex_unlock(&g_viewLock);
    if (!size) { SetLastError(ERROR_INVALID_ADDRESS); return FALSE; }
    uintptr_t page = (uintptr_t)ff_kx_page_size(), start = a & ~(page - 1), end = bytes ? a + bytes : base + size;
    if (end > base + size) end = base + size;
    if (ff_kx_sync((void*)start, end - start)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return TRUE;
}

// ================================================================= modules and resources
BOOL GetModuleHandleExA(DWORD flags, LPCSTR name, HMODULE* out) {
    if (!out) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    *out = (flags & GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS) ? (name ? GetModuleHandle(NULL) : NULL) : GetModuleHandle(name);
    if (!*out) { SetLastError(ERROR_MOD_NOT_FOUND); return FALSE; }
    return TRUE;
}
BOOL GetModuleHandleExW(DWORD flags, LPCWSTR name, HMODULE* out) {
    if ((flags & GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS) || !name) return GetModuleHandleExA(flags, (LPCSTR)name, out);
    return GetModuleHandleExA(flags, ff_kx_u8(name).c_str(), out);
}
HRSRC FindResourceW(HMODULE mod, LPCWSTR name, LPCWSTR type) {
    std::string n = IS_INTRESOURCE(name) ? std::string() : ff_kx_u8(name), t = IS_INTRESOURCE(type) ? std::string() : ff_kx_u8(type);
    return FindResource(mod, IS_INTRESOURCE(name) ? (LPCSTR)name : n.c_str(), IS_INTRESOURCE(type) ? (LPCSTR)type : t.c_str());
}
HRSRC FindResourceExA(HMODULE mod, LPCSTR type, LPCSTR name, WORD) { return FindResource(mod, name, type); }
HRSRC FindResourceExW(HMODULE mod, LPCWSTR type, LPCWSTR name, WORD) { return FindResourceW(mod, name, type); }
void FreeLibraryAndExitThread(HMODULE mod, DWORD code) {
    FreeLibrary(mod);
    ExitThread(code);
}
