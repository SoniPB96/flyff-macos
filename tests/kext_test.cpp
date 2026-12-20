// Self-checking test of the kext package (compat/ff_api_kext.h). Built with the game's flags by tests/run_kext_test.sh.
//   kext_test            everything. Environment from the script: FF_TEST_SCRATCH (empty folder), FF_TEST_SERIAL (the
//                        expected "%d" hardware id, computed from ioreg independently), FF_TEST_VOLNAME (diskutil's name of /),
//                        HOME pointing at an empty folder, FF_CODEPAGE=949, no FF_VOLUME_SERIAL.
//   kext_test --serial   prints GetVolumeInformationA("C:\\") serial with "%d" (override checks).
#include "ff_api_kext.h"
#include "ff_api_msvc.h" // __try emulation (msvc package)

static int g_fail = 0, g_pass = 0;
#define CHECK(c) do { if (c) g_pass++; else { g_fail++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
static std::string str(const char* s) { return s ? s : "(null)"; }
#define CHECK_STR(a, b) do { std::string _a = str(a), _b = str(b); if (_a == _b) g_pass++; else { g_fail++; fprintf(stderr, "FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, _a.c_str(), _b.c_str()); } } while (0)
static std::string u8(const WCHAR* w) {
    char b[1024] = "";
    WideCharToMultiByte(CP_UTF8, 0, w, -1, b, sizeof b, NULL, NULL);
    return b;
}
static std::wstring wd(const char* s) {
    WCHAR b[1024] = L"";
    MultiByteToWideChar(CP_UTF8, 0, s, -1, b, 1024);
    return b;
}

// Stand-ins for functions of packages this binary does not link (user_misc.cpp).
int LoadString(HINSTANCE, UINT, char*, int) { return 0; }
int MessageBox(HWND, const char*, const char*, UINT) { return IDOK; }
static int g_findResource = 0;
HRSRC FindResource(HMODULE, const char* name, const char* type) {
    g_findResource++;
    return IS_INTRESOURCE(name) && (uintptr_t)name == 42 && type && !IS_INTRESOURCE(type) && strcmp(type, "PNG") == 0 ? (HRSRC)(uintptr_t)0x1234 : NULL;
}

static std::string g_dir; // scratch folder, POSIX form
static std::string at(const char* leaf) { return g_dir + "/" + leaf; }
static std::string slurp(const std::string& file) {
    std::string s;
    FILE* f = fopen(file.c_str(), "rb");
    if (!f) return s;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
    fclose(f);
    return s;
}
static void spit(const std::string& file, const std::string& data) {
    FILE* f = fopen(file.c_str(), "wb");
    fwrite(data.data(), 1, data.size(), f);
    fclose(f);
}

// SDK layouts (Win64; WCHAR structures differ, WCHAR is 32 bit here)
static_assert(sizeof(WIN32_FILE_ATTRIBUTE_DATA) == 36, "fad");
static_assert(sizeof(MEMORY_BASIC_INFORMATION) == 48 && offsetof(MEMORY_BASIC_INFORMATION, RegionSize) == 24, "mbi");
static_assert(sizeof(PROCESS_MEMORY_COUNTERS) == 72 && sizeof(PROCESS_MEMORY_COUNTERS_EX) == 80, "pmc");
static_assert(sizeof(SLIST_HEADER) == 16 && alignof(SLIST_HEADER) == 16, "slist");
static_assert(sizeof(FILE_BASIC_INFO) == 40 && sizeof(FILE_STANDARD_INFO) == 24, "file info");
static_assert(sizeof(OSVERSIONINFOEXA) == 156, "osvi");
static_assert(sizeof(CPINFO) == 20, "cpinfo");
static_assert(sizeof(EXCEPTION_RECORD) == 152 && sizeof(CONTEXT) == 716, "exception");
static_assert(sizeof(TP_CALLBACK_ENVIRON) == 72, "tp env");
static_assert(sizeof(INIT_ONCE) == 8, "init once");

// ================================================================= hardware id
static void testVolume() {
    char name[MAX_PATH + 1] = "", fs[MAX_PATH + 1] = "";
    DWORD serial = 0, maxComp = 0, flags = 0;
    CHECK(GetVolumeInformationA("C:\\", name, sizeof name, &serial, &maxComp, &flags, fs, sizeof fs));
    char text[16];
    sprintf(text, "%d", serial); // printed the way clients print it
    CHECK_STR(text, getenv("FF_TEST_SERIAL"));
    CHECK_STR(fs, "NTFS");
    CHECK(maxComp == 255 && (flags & FILE_CASE_PRESERVED_NAMES) && (flags & FILE_UNICODE_ON_DISK));
    if (getenv("FF_TEST_VOLNAME") && *getenv("FF_TEST_VOLNAME")) CHECK_STR(name, getenv("FF_TEST_VOLNAME"));
    else CHECK(name[0] != 0);
    // the same volume and serial under every name for C:
    const char* roots[] = { NULL, "C:", "c:\\", "\\", "\\Users\\someone\\FlyFF\\", "\\Us" };
    for (const char* r : roots) {
        DWORD s = 0;
        CHECK(GetVolumeInformationA(r, NULL, 0, &s, NULL, NULL, NULL, 0) && s == serial);
    }
    SetLastError(0);
    CHECK(!GetVolumeInformationA("D:\\", NULL, 0, &serial, NULL, NULL, NULL, 0) && GetLastError() == ERROR_PATH_NOT_FOUND);
    CHECK(!GetVolumeInformationA("\\\\server\\share\\", NULL, 0, NULL, NULL, NULL, NULL, 0) && GetLastError() == ERROR_BAD_NETPATH);
    char tiny[3];
    CHECK(!GetVolumeInformationA("C:\\", NULL, 0, NULL, NULL, NULL, tiny, sizeof tiny) && GetLastError() == ERROR_BAD_LENGTH);
    WCHAR wname[MAX_PATH + 1], wfs[16];
    DWORD wserial = 0;
    CHECK(GetVolumeInformationW(L"C:\\", wname, MAX_PATH + 1, &wserial, NULL, NULL, wfs, 16) && wserial == serial);
    CHECK_STR(u8(wname).c_str(), name);
    CHECK(wcscmp(wfs, L"NTFS") == 0);

    ULARGE_INTEGER avail, total, freeBytes, wa, wt, wf;
    CHECK(GetDiskFreeSpaceExA(NULL, &avail, &total, &freeBytes));
    CHECK(total.QuadPart > ((ULONGLONG)1 << 30) && avail.QuadPart <= total.QuadPart && freeBytes.QuadPart <= total.QuadPart);
    CHECK(GetDiskFreeSpaceExW(L"C:\\", &wa, &wt, &wf) && wt.QuadPart == total.QuadPart);
    CHECK(GetDiskFreeSpaceExA(g_dir.c_str(), &wa, &wt, &wf) && wt.QuadPart == total.QuadPart);
    CHECK(!GetDiskFreeSpaceExA("C:\\no\\such\\folder", &wa, NULL, NULL) && GetLastError() == ERROR_PATH_NOT_FOUND);
    DWORD spc = 0, bps = 0, fc = 0, tc = 0;
    CHECK(GetDiskFreeSpaceA("C:\\", &spc, &bps, &fc, &tc) && bps == 512 && spc >= 8 && tc >= fc && tc > 0);
}

// ================================================================= files
static void testFiles() {
    std::string fileA = at("kext_\xC3\xBC.txt");
    std::wstring fileW = wd(fileA.c_str());
    HANDLE h = CreateFileW(fileW.c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    CHECK(h != INVALID_HANDLE_VALUE);
    CHECK(ff_handle_fd(h) >= 0);
    DWORD put = 0;
    CHECK(WriteFile(h, "0123456789", 10, &put, NULL) && put == 10);
    LARGE_INTEGER sz = {}, pos = {}, dist = {};
    CHECK(GetFileSizeEx(h, &sz) && sz.QuadPart == 10);
    dist.QuadPart = -3;
    CHECK(SetFilePointerEx(h, dist, &pos, FILE_END) && pos.QuadPart == 7);
    dist.QuadPart = -20;
    CHECK(!SetFilePointerEx(h, dist, &pos, FILE_BEGIN) && GetLastError() == ERROR_NEGATIVE_SEEK);
    CHECK(GetFileType(h) == FILE_TYPE_DISK);
    CHECK(GetFileType(GetStdHandle(STD_INPUT_HANDLE)) != FILE_TYPE_UNKNOWN);
    HANDLE notFile = CreateEvent(NULL, FALSE, FALSE, NULL); // a handle of another kind
    CHECK(GetFileType(notFile) == FILE_TYPE_UNKNOWN && GetLastError() == ERROR_INVALID_HANDLE && ff_handle_fd(notFile) == -1);
    CloseHandle(notFile);

    WIN32_FILE_ATTRIBUTE_DATA fad = {}, fadW = {};
    CHECK(GetFileAttributesExA(fileA.c_str(), GetFileExInfoStandard, &fad) && fad.nFileSizeLow == 10 && !(fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY));
    CHECK(GetFileAttributesExW(fileW.c_str(), GetFileExInfoStandard, &fadW) && fadW.ftLastWriteTime.dwLowDateTime == fad.ftLastWriteTime.dwLowDateTime);
    CHECK(!GetFileAttributesExA(at("missing").c_str(), GetFileExInfoStandard, &fad) && GetLastError() == ERROR_FILE_NOT_FOUND);
    CHECK(GetFileAttributesExA(g_dir.c_str(), GetFileExInfoStandard, &fad) && (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY));

    FILE_BASIC_INFO basic = {};
    FILE_STANDARD_INFO stdi = {};
    CHECK(GetFileInformationByHandleEx(h, FileBasicInfo, &basic, sizeof basic) && basic.LastWriteTime.QuadPart > 0);
    CHECK(GetFileInformationByHandleEx(h, FileStandardInfo, &stdi, sizeof stdi) && stdi.EndOfFile.QuadPart == 10 && !stdi.Directory && stdi.NumberOfLinks == 1);
    char nameBuf[sizeof(FILE_NAME_INFO) + 1024 * sizeof(WCHAR)];
    FILE_NAME_INFO* ni = (FILE_NAME_INFO*)nameBuf;
    CHECK(GetFileInformationByHandleEx(h, FileNameInfo, ni, sizeof nameBuf));
    std::wstring got(ni->FileName, ni->FileNameLength / sizeof(WCHAR));
    CHECK(got.size() > 11 && got.compare(got.size() - 11, 11, L"\\kext_\u00fc.txt") == 0 && got[0] == L'\\');
    CHECK(!GetFileInformationByHandleEx(h, FileNameInfo, ni, sizeof(FILE_NAME_INFO)) && GetLastError() == ERROR_MORE_DATA);
    CHECK(!GetFileInformationByHandleEx(h, FileIdInfo, nameBuf, sizeof nameBuf) && GetLastError() == ERROR_INVALID_PARAMETER);
    FILE_END_OF_FILE_INFO eof = {};
    eof.EndOfFile.QuadPart = 4;
    CHECK(SetFileInformationByHandle(h, FileEndOfFileInfo, &eof, sizeof eof) && GetFileSizeEx(h, &sz) && sz.QuadPart == 4);
    basic.LastAccessTime.QuadPart = 0;
    basic.LastWriteTime.QuadPart = 116444736000000000ll + 10000000ll * 86400; // 1970-01-02
    basic.FileAttributes = 0;
    struct stat st;
    CHECK(SetFileInformationByHandle(h, FileBasicInfo, &basic, sizeof basic) && stat(fileA.c_str(), &st) == 0 && st.st_mtime == 86400);

    // byte-range locks: per handle
    HANDLE h2 = CreateFileW(fileW.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(LockFile(h, 0, 0, 2, 0));
    CHECK(!LockFile(h2, 1, 0, 1, 0) && GetLastError() == ERROR_LOCK_VIOLATION);
    CHECK(LockFile(h2, 2, 0, 2, 0));
    CHECK(UnlockFile(h, 0, 0, 2, 0) && LockFile(h2, 0, 0, 1, 0));
    CHECK(LockFile(h, 100, 0, 0xFFFFFFFF, 0xFFFFFFFF) || GetLastError() == ERROR_LOCK_VIOLATION);
    CloseHandle(h2);

    // rename through the handle, then delete it while open
    std::wstring renamed = wd(at("renamed.txt").c_str());
    std::vector<char> rb(sizeof(FILE_RENAME_INFO) + renamed.size() * sizeof(WCHAR));
    FILE_RENAME_INFO* ri = (FILE_RENAME_INFO*)rb.data();
    ri->ReplaceIfExists = FALSE;
    ri->RootDirectory = NULL;
    ri->FileNameLength = (DWORD)(renamed.size() * sizeof(WCHAR));
    wmemcpy(ri->FileName, renamed.c_str(), renamed.size());
    CHECK(SetFileInformationByHandle(h, FileRenameInfo, ri, (DWORD)rb.size()) && access(at("renamed.txt").c_str(), F_OK) == 0);
    FILE_DISPOSITION_INFO del = { TRUE };
    CHECK(SetFileInformationByHandle(h, FileDispositionInfo, &del, sizeof del) && access(at("renamed.txt").c_str(), F_OK) != 0);
    CHECK(GetFileInformationByHandleEx(h, FileStandardInfo, &stdi, sizeof stdi) && stdi.DeletePending);
    CloseHandle(h);

    // by name
    spit(at("a.txt"), "AAA");
    spit(at("b.txt"), "BBB");
    CHECK(!MoveFileExA(at("a.txt").c_str(), at("b.txt").c_str(), 0) && GetLastError() == ERROR_ALREADY_EXISTS);
    CHECK(MoveFileExA(at("a.txt").c_str(), at("b.txt").c_str(), MOVEFILE_REPLACE_EXISTING) && slurp(at("b.txt")) == "AAA");
    CHECK(MoveFileExW(wd(at("b.txt").c_str()).c_str(), wd(at("c.txt").c_str()).c_str(), MOVEFILE_COPY_ALLOWED) && slurp(at("c.txt")) == "AAA");
    CHECK(!MoveFileExA(at("c.txt").c_str(), NULL, 0) && GetLastError() == ERROR_INVALID_PARAMETER);
    spit(at("new.txt"), "NEW");
    CHECK(ReplaceFileA(at("c.txt").c_str(), at("new.txt").c_str(), at("c.bak").c_str(), 0, NULL, NULL));
    CHECK(slurp(at("c.txt")) == "NEW" && slurp(at("c.bak")) == "AAA" && access(at("new.txt").c_str(), F_OK) != 0);
    CHECK(!ReplaceFileA(at("nope.txt").c_str(), at("c.bak").c_str(), NULL, 0, NULL, NULL) && GetLastError() == ERROR_FILE_NOT_FOUND);
    CHECK(MoveFileExA(at("c.bak").c_str(), NULL, MOVEFILE_DELAY_UNTIL_REBOOT) && access(at("c.bak").c_str(), F_OK) != 0);

    char winDir[1024], tmp[MAX_PATH];
    ff_winpath(g_dir.c_str(), winDir, sizeof winDir);
    UINT u = GetTempFileNameA(winDir, "kxtemp", 0, tmp);
    char posix[1024];
    CHECK(u > 0 && u <= 0xFFFF && access(ff_path(tmp, posix, sizeof posix), F_OK) == 0);
    char expect[64];
    snprintf(expect, sizeof expect, "\\kxt%X.TMP", u);
    CHECK(strstr(tmp, expect) != NULL);
    CHECK(GetTempFileNameA(winDir, "q", 0x1ABCD, tmp) == 0x1ABCD && strstr(tmp, "\\qABCD.TMP") && access(ff_path(tmp, posix, sizeof posix), F_OK) != 0);

    char sp[1024];
    CHECK(GetShortPathNameA(at("c.txt").c_str(), sp, sizeof sp) == at("c.txt").size() && at("c.txt") == sp);
    CHECK(GetShortPathNameA(at("c.txt").c_str(), sp, 3) == at("c.txt").size() + 1);
    CHECK(GetShortPathNameA(at("zzz").c_str(), sp, sizeof sp) == 0);
    char* part = NULL;
    DWORD n = SearchPathA(winDir, "c", ".txt", sizeof sp, sp, &part);
    CHECK(n > 0 && part && strcmp(part, "c.txt") == 0);
    n = SearchPathA(NULL, "ls", NULL, sizeof sp, sp, &part);
    CHECK(n > 0 && part && strcmp(part, "ls") == 0 && sp[0] == '\\');
    CHECK(SearchPathA(winDir, "nothing-here", ".txt", sizeof sp, sp, NULL) == 0 && GetLastError() == ERROR_FILE_NOT_FOUND);

    CHECK(CreateSymbolicLinkW(wd(at("link.txt").c_str()).c_str(), L"c.txt", 0));
    char target[256] = "";
    CHECK(readlink(at("link.txt").c_str(), target, sizeof target - 1) == 5 && slurp(at("link.txt")) == "NEW");

    WIN32_FIND_DATAW fd;
    std::wstring pat = wd((g_dir + "/*.txt").c_str());
    HANDLE f = FindFirstFileExW(pat.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    int count = 0;
    bool sawC = false;
    if (f != INVALID_HANDLE_VALUE) {
        do { count++; sawC |= wcscmp(fd.cFileName, L"c.txt") == 0; } while (FindNextFileW(f, &fd));
        CHECK(GetLastError() == ERROR_NO_MORE_FILES);
        FindClose(f);
    }
    CHECK(count == 2 && sawC); // c.txt, link.txt
    WIN32_FIND_DATA fa;
    f = FindFirstFileExA((g_dir + "/c.*").c_str(), FindExInfoStandard, &fa, FindExSearchLimitToDirectories, NULL, 0);
    CHECK(f != INVALID_HANDLE_VALUE && strcmp(fa.cFileName, "c.txt") == 0);
    FindClose(f);

    CHECK(CreateDirectoryW(wd(at("sub").c_str()).c_str(), NULL) && DeleteFileW(wd(at("link.txt").c_str()).c_str()));
    WCHAR wbuf[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL, wbuf, MAX_PATH);
    CHECK(len > 9 && wcscmp(wbuf + len - 9, L"kext_test") == 0 && wbuf[0] == L'\\');
    CHECK(GetModuleFileNameW(NULL, wbuf, 4) == 4 && GetLastError() == ERROR_INSUFFICIENT_BUFFER && wbuf[3] == 0);
    CHECK(GetTempPathW(MAX_PATH, wbuf) > 0 && wbuf[wcslen(wbuf) - 1] == L'\\');
    CHECK(GetSystemDirectoryW(wbuf, MAX_PATH) == 19 && wcscmp(wbuf, L"C:\\Windows\\system32") == 0);
    CHECK(GetSystemDirectoryW(wbuf, 5) == 20);
    HMODULE mod = NULL;
    CHECK(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&testFiles, &mod) && mod == GetModuleHandle(NULL));
    CHECK(GetModuleHandleExA(0, NULL, &mod) && mod == GetModuleHandle(NULL));
    CHECK(!GetModuleHandleExW(0, L"nosuch.dll", &mod) && mod == NULL && GetLastError() == ERROR_MOD_NOT_FOUND);
    CHECK(FindResourceExW(NULL, L"PNG", MAKEINTRESOURCEW(42), 0) == (HRSRC)(uintptr_t)0x1234);
    CHECK(FindResourceW(NULL, MAKEINTRESOURCEW(42), L"PNG") == (HRSRC)(uintptr_t)0x1234 && g_findResource == 2);
    CHECK(FindResourceExA(NULL, "PNG", MAKEINTRESOURCE(42), 0) == (HRSRC)(uintptr_t)0x1234);
}

static void testPipesAndHandles() {
    HANDLE r = NULL, w = NULL;
    CHECK(CreatePipe(&r, &w, NULL, 0));
    CHECK(GetFileType(r) == FILE_TYPE_PIPE && GetFileType(w) == FILE_TYPE_PIPE);
    DWORD n = 0;
    CHECK(WriteFile(w, "hello", 5, &n, NULL) && n == 5);
    HANDLE w2 = NULL;
    CHECK(DuplicateHandle(GetCurrentProcess(), w, GetCurrentProcess(), &w2, 0, FALSE, DUPLICATE_SAME_ACCESS) && w2 == w);
    CHECK(WriteFile(w2, "!", 1, &n, NULL));
    CloseHandle(w2);
    CHECK(WriteConsoleW(w, L"\u00e4", 1, &n, NULL) && n == 1); // UTF-8: 2 bytes
    CloseHandle(w);
    char buf[16] = "";
    CHECK(ReadFile(r, buf, 8, &n, NULL) && n == 8 && memcmp(buf, "hello!\xC3\xA4", 8) == 0);
    CloseHandle(r);

    HANDLE ev = CreateEvent(NULL, TRUE, FALSE, NULL), dupEv = NULL;
    CHECK(DuplicateHandle(GetCurrentProcess(), ev, GetCurrentProcess(), &dupEv, 0, FALSE, DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE));
    CHECK(SetEvent(dupEv) && WaitForSingleObject(dupEv, 0) == WAIT_OBJECT_0);
    CloseHandle(dupEv);
    HANDLE pseudo = NULL;
    CHECK(DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &pseudo, 0, FALSE, DUPLICATE_SAME_ACCESS) && pseudo == GetCurrentThread());
    CHECK(!DuplicateHandle((HANDLE)(uintptr_t)0x777777, ev, GetCurrentProcess(), &dupEv, 0, FALSE, 0) && GetLastError() == ERROR_ACCESS_DENIED);
    CHECK(!DuplicateHandle(GetCurrentProcess(), (HANDLE)(uintptr_t)0x10, GetCurrentProcess(), &dupEv, 0, FALSE, 0) && GetLastError() == ERROR_INVALID_HANDLE);
    CHECK(ff_handle_fd(GetStdHandle(STD_OUTPUT_HANDLE)) == 1 && ff_handle_fd(GetCurrentProcess()) == -1);

    // SetStdHandle: dup2 onto fd 0, then restore
    HANDLE pr, pw;
    CHECK(CreatePipe(&pr, &pw, NULL, 0));
    int saved = dup(0);
    CHECK(SetStdHandle(STD_INPUT_HANDLE, pr));
    WriteFile(pw, "in", 2, &n, NULL);
    char in[4] = "";
    CHECK(read(0, in, 2) == 2 && memcmp(in, "in", 2) == 0);
    dup2(saved, 0);
    close(saved);
    CloseHandle(pr);
    CloseHandle(pw);

    // file mappings
    HANDLE m = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 65536, "Local\\kext");
    CHECK(m != NULL && GetLastError() == 0);
    char* v1 = (char*)MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    char* v2 = (char*)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 4096);
    CHECK(v1 && v2 && v1 != v2);
    if (v1 && v2) { strcpy(v1, "shared"); CHECK(strcmp(v2, "shared") == 0); }
    CHECK(UnmapViewOfFile(v1) && UnmapViewOfFile(v2) && !UnmapViewOfFile(v2) && GetLastError() == ERROR_INVALID_ADDRESS);
    CHECK(MapViewOfFile(m, FILE_MAP_READ, 0, 100, 10) == NULL && GetLastError() == ERROR_MAPPED_ALIGNMENT);
    CloseHandle(m);
    CHECK(CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 0, NULL) == NULL && GetLastError() == ERROR_INVALID_PARAMETER);

    spit(at("map.bin"), std::string(70000, 'x'));
    HANDLE file = CreateFile(at("map.bin").c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    m = CreateFileMappingA(file, NULL, PAGE_READWRITE, 0, 0, NULL);
    char* v = (char*)MapViewOfFile(m, FILE_MAP_WRITE, 0, 65536, 0);
    CHECK(v != NULL);
    if (v) {
        CHECK(v[0] == 'x' && v[70000 - 65536 - 1] == 'x');
        memcpy(v, "MAPPED", 6);
        CHECK(FlushViewOfFile(v + 3, 2));
        CHECK(slurp(at("map.bin")).compare(65536, 6, "MAPPED") == 0);
        CHECK(UnmapViewOfFile(v));
    }
    CloseHandle(m);
    m = CreateFileMappingA(file, NULL, PAGE_READWRITE, 0, 131072, NULL); // grows the file
    LARGE_INTEGER sz;
    CHECK(m && GetFileSizeEx(file, &sz) && sz.QuadPart == 131072);
    CloseHandle(m);
    CloseHandle(file);
    file = CreateFile(at("map.bin").c_str(), GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    m = CreateFileMappingA(file, NULL, PAGE_READONLY, 0, 0, NULL);
    CHECK(m && MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 0) == NULL && GetLastError() == ERROR_ACCESS_DENIED);
    v = (char*)MapViewOfFile(m, FILE_MAP_COPY, 0, 0, 0); // copy-on-write over a read-only file
    CHECK(v && (v[0] = 'C') == 'C' && slurp(at("map.bin"))[0] == 'x');
    UnmapViewOfFile(v);
    CloseHandle(m);
    CloseHandle(file);
}

// ================================================================= synchronisation
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static LONG g_onceCalls = 0;
static BOOL onceFn(PINIT_ONCE, PVOID param, PVOID* ctx) {
    InterlockedIncrement(&g_onceCalls);
    Sleep(20);
    *ctx = param;
    return TRUE;
}
static DWORD onceThread(void*) {
    void* ctx = NULL;
    return InitOnceExecuteOnce(&g_once, onceFn, (void*)(uintptr_t)0x5550, &ctx) && ctx == (void*)(uintptr_t)0x5550 ? 1 : 0;
}
static DWORD g_tls, g_fls;
static LONG g_flsFreed = 0;
static void flsCallback(void* p) { if (p == (void*)(uintptr_t)7) InterlockedIncrement(&g_flsFreed); }
static DWORD tlsThread(void*) {
    if (TlsGetValue(g_tls) != NULL) return 0;
    TlsSetValue(g_tls, (void*)(uintptr_t)2);
    FlsSetValue(g_fls, (void*)(uintptr_t)7);
    return TlsGetValue(g_tls) == (void*)(uintptr_t)2 ? 1 : 0;
}
static LONG g_timerCalls = 0, g_workCalls = 0;
static HANDLE g_timerEvent, g_waitDone;
static TP_WAIT_RESULT g_waitResult = 0xFFFF;
static void CALLBACK timerCb(PTP_CALLBACK_INSTANCE inst, PVOID ctx, PTP_TIMER) {
    InterlockedIncrement(&g_timerCalls);
    FreeLibraryWhenCallbackReturns(inst, GetModuleHandle(NULL));
    if (ctx) SetEvent((HANDLE)ctx);
}
static void CALLBACK waitCb(PTP_CALLBACK_INSTANCE, PVOID, PTP_WAIT, TP_WAIT_RESULT r) {
    g_waitResult = r;
    SetEvent(g_waitDone);
}
static DWORD workFn(void* ev) {
    InterlockedIncrement(&g_workCalls);
    SetEvent((HANDLE)ev);
    return 0;
}

static void testSync() {
    HANDLE e = CreateEventExW(NULL, L"kext-event", CREATE_EVENT_MANUAL_RESET | CREATE_EVENT_INITIAL_SET, EVENT_ALL_ACCESS);
    CHECK(e && WaitForSingleObject(e, 0) == WAIT_OBJECT_0 && WaitForSingleObject(e, 0) == WAIT_OBJECT_0);
    HANDLE same = CreateEventExA(NULL, "kext-event", 0, EVENT_ALL_ACCESS);
    CHECK(same == e && GetLastError() == ERROR_ALREADY_EXISTS);
    CloseHandle(same);
    CloseHandle(e);
    HANDLE s = CreateSemaphoreExW(NULL, 1, 2, NULL, 0, SEMAPHORE_ALL_ACCESS);
    CHECK(s && WaitForSingleObject(s, 0) == WAIT_OBJECT_0 && WaitForSingleObject(s, 0) == WAIT_TIMEOUT);
    CloseHandle(s);
    CRITICAL_SECTION cs;
    CHECK(InitializeCriticalSectionEx(&cs, 4000, CRITICAL_SECTION_NO_DEBUG_INFO));
    EnterCriticalSection(&cs);
    EnterCriticalSection(&cs); // recursive
    LeaveCriticalSection(&cs);
    LeaveCriticalSection(&cs);
    DeleteCriticalSection(&cs);

    HANDLE th[8];
    for (HANDLE& t : th) t = CreateThread(NULL, 0, onceThread, NULL, 0, NULL);
    CHECK(WaitForMultipleObjects(8, th, TRUE, 5000) == WAIT_OBJECT_0);
    DWORD ok = 1, code;
    for (HANDLE t : th) { GetExitCodeThread(t, &code); ok &= code; CloseHandle(t); }
    CHECK(ok == 1 && g_onceCalls == 1);
    INIT_ONCE fail;
    InitOnceInitialize(&fail);
    CHECK(!InitOnceExecuteOnce(&fail, [](PINIT_ONCE, PVOID, PVOID*) -> BOOL { return FALSE; }, NULL, NULL) && fail.Ptr == NULL);

    g_tls = TlsAlloc();
    g_fls = FlsAlloc(flsCallback);
    CHECK(g_tls != TLS_OUT_OF_INDEXES && g_fls != FLS_OUT_OF_INDEXES);
    CHECK(TlsSetValue(g_tls, (void*)(uintptr_t)1));
    SetLastError(5);
    CHECK(TlsGetValue(g_tls) == (void*)(uintptr_t)1 && GetLastError() == 0);
    HANDLE t = CreateThread(NULL, 0, tlsThread, NULL, 0, NULL);
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0 && GetExitCodeThread(t, &code) && code == 1);
    CloseHandle(t);
    for (int i = 0; i < 100 && !g_flsFreed; i++) Sleep(5); // the key destructor runs as the thread unwinds
    CHECK(g_flsFreed == 1 && TlsGetValue(g_tls) == (void*)(uintptr_t)1);
    CHECK(TlsFree(g_tls) && FlsFree(g_fls));

    SLIST_HEADER head;
    InitializeSListHead(&head);
    struct alignas(16) Item { SLIST_ENTRY e; int v; } items[3];
    for (int i = 0; i < 3; i++) { items[i].v = i; InterlockedPushEntrySList(&head, &items[i].e); }
    CHECK(QueryDepthSList(&head) == 3);
    CHECK(InterlockedPopEntrySList(&head) == &items[2].e && QueryDepthSList(&head) == 2);
    PSLIST_ENTRY all = InterlockedFlushSList(&head);
    CHECK(all == &items[1].e && all->Next == &items[0].e && !all->Next->Next && QueryDepthSList(&head) == 0 && !InterlockedPopEntrySList(&head));

    int x;
    CHECK(EncodePointer(&x) != (PVOID)&x && DecodePointer(EncodePointer(&x)) == (PVOID)&x && DecodePointer(EncodePointer(NULL)) == NULL);
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    CHECK(GetCurrentProcessorNumber() < si.dwNumberOfProcessors);
    CHECK(!IsThreadAFiber());
    ULONG guarantee = 1234;
    CHECK(SetThreadStackGuarantee(&guarantee) && guarantee == 0);
    FlushProcessWriteBuffers();

    // thread pool: one-shot, periodic, cancel
    g_timerEvent = CreateEvent(NULL, FALSE, FALSE, NULL);
    PTP_TIMER tm = CreateThreadpoolTimer(timerCb, g_timerEvent, NULL);
    CHECK(tm && !IsThreadpoolTimerSet(tm));
    FILETIME due;
    LONGLONG rel = -20 * 10000; // 20 ms relative
    due.dwLowDateTime = (DWORD)rel;
    due.dwHighDateTime = (DWORD)((ULONGLONG)rel >> 32);
    SetThreadpoolTimer(tm, &due, 0, 0);
    CHECK(IsThreadpoolTimerSet(tm));
    CHECK(WaitForSingleObject(g_timerEvent, 2000) == WAIT_OBJECT_0);
    Sleep(50);
    CHECK(g_timerCalls == 1 && !IsThreadpoolTimerSet(tm));
    SetThreadpoolTimer(tm, &due, 10, 0); // periodic
    Sleep(150);
    WaitForThreadpoolTimerCallbacks(tm, TRUE);
    LONG after = g_timerCalls;
    CHECK(after >= 4);
    Sleep(60);
    CHECK(g_timerCalls == after && !IsThreadpoolTimerSet(tm));
    FILETIME abs;
    GetSystemTimeAsFileTime(&abs); // absolute due time (now) fires at once
    SetThreadpoolTimer(tm, &abs, 0, 0);
    CHECK(WaitForSingleObject(g_timerEvent, 2000) == WAIT_OBJECT_0);
    CloseThreadpoolTimer(tm);

    g_waitDone = CreateEvent(NULL, FALSE, FALSE, NULL);
    HANDLE target = CreateEvent(NULL, FALSE, FALSE, NULL);
    PTP_WAIT wt = CreateThreadpoolWait(waitCb, NULL, NULL);
    SetThreadpoolWait(wt, target, NULL);
    Sleep(20);
    SetEvent(target);
    CHECK(WaitForSingleObject(g_waitDone, 2000) == WAIT_OBJECT_0 && g_waitResult == WAIT_OBJECT_0);
    CHECK(WaitForSingleObject(target, 0) == WAIT_TIMEOUT); // the wait consumed the auto-reset event
    rel = -30 * 10000;
    due.dwLowDateTime = (DWORD)rel;
    due.dwHighDateTime = (DWORD)((ULONGLONG)rel >> 32);
    SetThreadpoolWait(wt, target, &due);
    CHECK(WaitForSingleObject(g_waitDone, 2000) == WAIT_OBJECT_0 && g_waitResult == WAIT_TIMEOUT);
    g_waitResult = 0xFFFF;
    SetThreadpoolWait(wt, target, NULL);
    SetThreadpoolWait(wt, NULL, NULL); // cancelled before it is signalled
    SetEvent(target);
    Sleep(150);
    CHECK(g_waitResult == 0xFFFF && WaitForSingleObject(target, 0) == WAIT_OBJECT_0);
    WaitForThreadpoolWaitCallbacks(wt, TRUE);
    CloseThreadpoolWait(wt);
    CloseHandle(target);

    HANDLE workDone = CreateEvent(NULL, FALSE, FALSE, NULL);
    CHECK(QueueUserWorkItem(workFn, workDone, WT_EXECUTEDEFAULT) && WaitForSingleObject(workDone, 2000) == WAIT_OBJECT_0 && g_workCalls == 1);
    CloseHandle(workDone);
}

// ================================================================= time
static SYSTEMTIME st(WORD y, WORD m, WORD d, WORD h, WORD mi) {
    SYSTEMTIME s = {};
    s.wYear = y; s.wMonth = m; s.wDay = d; s.wHour = h; s.wMinute = mi;
    return s;
}
static void testTime() {
    ULONGLONG t64 = GetTickCount64();
    DWORD t32 = GetTickCount();
    CHECK(t64 > 0 && (DWORD)t64 - t32 + 50 < 100);

    setenv("TZ", "Europe/Berlin", 1);
    tzset();
    TIME_ZONE_INFORMATION tz;
    DWORD id = GetTimeZoneInformation(&tz);
    CHECK(id == TIME_ZONE_ID_STANDARD || id == TIME_ZONE_ID_DAYLIGHT);
    CHECK(tz.Bias == -60 && tz.StandardBias == 0 && tz.DaylightBias == -60);
    CHECK(tz.DaylightDate.wMonth == 3 && tz.DaylightDate.wDay == 5 && tz.DaylightDate.wDayOfWeek == 0 && tz.DaylightDate.wHour == 2 && tz.DaylightDate.wYear == 0);
    CHECK(tz.StandardDate.wMonth == 10 && tz.StandardDate.wDay == 5 && tz.StandardDate.wDayOfWeek == 0 && tz.StandardDate.wHour == 3);
    CHECK(u8(tz.StandardName) == "CET" && u8(tz.DaylightName) == "CEST");
    SYSTEMTIME summer = st(2026, 7, 1, 12, 0), winter = st(2026, 1, 15, 12, 0), edge = st(2026, 3, 29, 0, 59), edge2 = st(2026, 3, 29, 1, 0), out;
    CHECK(SystemTimeToTzSpecificLocalTime(&tz, &summer, &out) && out.wHour == 14 && out.wDay == 1);
    CHECK(SystemTimeToTzSpecificLocalTime(&tz, &winter, &out) && out.wHour == 13);
    CHECK(SystemTimeToTzSpecificLocalTime(&tz, &edge, &out) && out.wHour == 1 && out.wMinute == 59); // 2026-03-29 01:00 UTC: DST starts
    CHECK(SystemTimeToTzSpecificLocalTime(&tz, &edge2, &out) && out.wHour == 3 && out.wMinute == 0);
    CHECK(SystemTimeToTzSpecificLocalTime(NULL, &summer, &out) && out.wHour == 14);
    CHECK(SystemTimeToTzSpecificLocalTime(NULL, &winter, &out) && out.wHour == 13);
    FILETIME utc, local, back;
    SystemTimeToFileTime(&summer, &utc);
    FileTimeToLocalFileTime(&utc, &local);
    CHECK(LocalFileTimeToFileTime(&local, &back) && CompareFileTime(&utc, &back) == 0);
    SystemTimeToFileTime(&winter, &utc);
    FileTimeToLocalFileTime(&utc, &local);
    CHECK(LocalFileTimeToFileTime(&local, &back) && CompareFileTime(&utc, &back) == 0);

    setenv("TZ", "Australia/Sydney", 1); // southern hemisphere: DST around new year
    tzset();
    id = GetTimeZoneInformation(&tz);
    CHECK(tz.Bias == -600 && tz.DaylightBias == -60 && tz.DaylightDate.wMonth == 10 && tz.StandardDate.wMonth == 4);
    CHECK(SystemTimeToTzSpecificLocalTime(&tz, &winter, &out) && out.wHour == 23); // January: +11
    CHECK(SystemTimeToTzSpecificLocalTime(&tz, &summer, &out) && out.wHour == 22); // July: +10

    setenv("TZ", "Asia/Seoul", 1);
    tzset();
    CHECK(GetTimeZoneInformation(&tz) == TIME_ZONE_ID_UNKNOWN && tz.Bias == -540 && tz.DaylightDate.wMonth == 0);
    CHECK(SystemTimeToTzSpecificLocalTime(&tz, &summer, &out) && out.wHour == 21);
    CHECK(!SystemTimeToTzSpecificLocalTime(&tz, NULL, &out));
    unsetenv("TZ");
    tzset();
}

// ================================================================= memory and process
static void testMemory() {
    char* heap = (char*)malloc(100);
    MEMORY_BASIC_INFORMATION mbi;
    CHECK(VirtualQuery(heap, &mbi, sizeof mbi) == sizeof mbi);
    CHECK(mbi.State == MEM_COMMIT && mbi.Protect == PAGE_READWRITE && mbi.Type == MEM_PRIVATE);
    CHECK((char*)mbi.BaseAddress <= heap && heap < (char*)mbi.BaseAddress + mbi.RegionSize && mbi.AllocationBase <= mbi.BaseAddress);
    free(heap);
    CHECK(VirtualQuery((void*)&testMemory, &mbi, sizeof mbi) == sizeof mbi && mbi.Protect == PAGE_EXECUTE_READ && mbi.State == MEM_COMMIT);
    CHECK(VirtualQuery(heap, &mbi, 10) == 0 && GetLastError() == ERROR_BAD_LENGTH);

    char* page = (char*)VirtualAlloc(NULL, 65536, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    strcpy(page, "original");
    DWORD old = 0;
    CHECK(VirtualProtect(page, 4096, PAGE_READONLY, &old) && old == PAGE_READWRITE);
    CHECK(VirtualQuery(page, &mbi, sizeof mbi) && mbi.Protect == PAGE_READONLY);
    SIZE_T written = 0;
    CHECK(WriteProcessMemory(GetCurrentProcess(), page + 2, "XY", 2, &written) && written == 2 && strcmp(page, "orXYinal") == 0);
    CHECK(VirtualQuery(page, &mbi, sizeof mbi) && mbi.Protect == PAGE_READONLY); // restored
    CHECK(WriteProcessMemory(OpenProcess(PROCESS_ALL_ACCESS, FALSE, GetCurrentProcessId()), page, "o", 1, NULL));
    CHECK(!WriteProcessMemory((HANDLE)(uintptr_t)0x4444, page, "o", 1, &written) && GetLastError() == ERROR_ACCESS_DENIED && written == 0);
    // a patch of a module the port does not have -> NULL or a small offset; unmapped and code addresses
    void* bad[] = { NULL, (void*)(uintptr_t)0x10, (void*)(uintptr_t)0x1000, (void*)(uintptr_t)0x7FFF00000000ull, (void*)(uintptr_t)0xFFFFFFFFFFFFFFF0ull, (void*)&testMemory };
    for (void* p : bad) {
        written = 7;
        CHECK(!WriteProcessMemory(GetCurrentProcess(), p, "\xC3", 1, &written) && GetLastError() == ERROR_NOACCESS && written == 0);
        if (p != (void*)&testMemory) CHECK(!VirtualProtect(p, 16, PAGE_EXECUTE_READWRITE, &old));
    }
    CHECK(!WriteProcessMemory(GetCurrentProcess(), page, NULL, 1, &written) && GetLastError() == ERROR_NOACCESS);
    CHECK(!WriteProcessMemory(GetCurrentProcess(), page, (void*)(uintptr_t)0x20, 4, &written) && GetLastError() == ERROR_NOACCESS);
    CHECK(VirtualQuery(NULL, &mbi, sizeof mbi) == sizeof mbi && mbi.State == MEM_FREE && mbi.Protect == PAGE_NOACCESS);
    CHECK(!VirtualProtect(NULL, 16, PAGE_READWRITE, &old) && GetLastError() == ERROR_INVALID_ADDRESS);
    CHECK(VirtualProtect(page, 4096, PAGE_EXECUTE_READWRITE, &old) && old == PAGE_READONLY);
    page[0] = 'W'; // writable whether or not execute was granted
    CHECK(VirtualProtect(page, 4096, PAGE_READWRITE, &old));
    CHECK(!VirtualProtect(page, 4096, 0x1234, &old) && GetLastError() == ERROR_INVALID_PARAMETER);
    VirtualFree(page, 0, MEM_RELEASE);

    PROCESS_MEMORY_COUNTERS_EX pmc = {};
    CHECK(GetProcessMemoryInfo(GetCurrentProcess(), (PPROCESS_MEMORY_COUNTERS)&pmc, sizeof pmc));
    CHECK(pmc.cb == sizeof pmc && pmc.WorkingSetSize > (1u << 20) && pmc.PeakWorkingSetSize >= pmc.WorkingSetSize && pmc.PrivateUsage > 0 && pmc.PageFaultCount > 0);
    CHECK(!K32GetProcessMemoryInfo(GetCurrentProcess(), (PPROCESS_MEMORY_COUNTERS)&pmc, 8) && GetLastError() == ERROR_INSUFFICIENT_BUFFER);

    HLOCAL l = LocalAlloc(LMEM_FIXED, 8);
    CHECK(LocalLock(l) == l && GlobalHandle(l) == l && GlobalFlags(l) == 0 && GlobalFlags(NULL) == GMEM_INVALID_HANDLE);
    SetLastError(5);
    CHECK(!LocalUnlock(l) && GetLastError() == 0);
    l = LocalReAlloc(l, 4096, LMEM_MOVEABLE | LMEM_ZEROINIT);
    CHECK(l && GlobalSize(l) == 4096 && ((char*)l)[4000] == 0);
    CHECK(LocalReAlloc(l, 10, LMEM_MODIFY) == l);
    LocalFree(l);
    ULONG info = 0;
    SIZE_T retLen = 0;
    CHECK(HeapQueryInformation(GetProcessHeap(), HeapCompatibilityInformation, &info, sizeof info, &retLen) && info == 2 && retLen == sizeof(ULONG));
    CHECK(!HeapQueryInformation(GetProcessHeap(), HeapTag, &info, sizeof info, NULL));

    CHECK(IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE) && IsProcessorFeaturePresent(PF_SSE4_1_INSTRUCTIONS_AVAILABLE));
    CHECK(IsProcessorFeaturePresent(PF_SSSE3_INSTRUCTIONS_AVAILABLE) && IsProcessorFeaturePresent(PF_ARM_NEON_INSTRUCTIONS_AVAILABLE));
    CHECK(!IsProcessorFeaturePresent(PF_AVX_INSTRUCTIONS_AVAILABLE) && !IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE));
    CHECK(IsProcessorFeaturePresent(PF_SSE4_2_INSTRUCTIONS_AVAILABLE) && IsProcessorFeaturePresent(PF_MMX_INSTRUCTIONS_AVAILABLE) && IsProcessorFeaturePresent(PF_RDTSC_INSTRUCTION_AVAILABLE));
    CHECK(!IsProcessorFeaturePresent(PF_AVX512F_INSTRUCTIONS_AVAILABLE) && !IsProcessorFeaturePresent(PF_3DNOW_INSTRUCTIONS_AVAILABLE) && !IsProcessorFeaturePresent(999));
}

// ================================================================= atoms, environment, version, exceptions, messages
static LONG g_filterCalls = 0;
static LONG filterContinue(EXCEPTION_POINTERS* ep) {
    InterlockedIncrement(&g_filterCalls);
    return ep->ExceptionRecord->ExceptionCode == 0xE0001234 && ep->ExceptionRecord->NumberParameters == 2 &&
                   ep->ExceptionRecord->ExceptionInformation[1] == 99
               ? EXCEPTION_CONTINUE_EXECUTION
               : EXCEPTION_CONTINUE_SEARCH;
}
static DWORD fmtVa(char* buf, DWORD n, const char* f, ...) {
    va_list ap;
    va_start(ap, f);
    DWORD r = FormatMessageA(FORMAT_MESSAGE_FROM_STRING, f, 0, 0, buf, n, &ap);
    va_end(ap);
    return r;
}

static void testProcess() {
    ATOM a = GlobalAddAtomA("KextAtom");
    CHECK(a >= 0xC000 && GlobalAddAtomA("kextatom") == a && GlobalFindAtomA("KEXTATOM") == a);
    char name[64];
    CHECK(GlobalGetAtomNameA(a, name, sizeof name) == 8 && strcmp(name, "KextAtom") == 0);
    CHECK(GetAtomNameA(a, name, 5) == 4 && strcmp(name, "Kext") == 0);
    CHECK(GlobalDeleteAtom(a) == 0 && GlobalFindAtomA("KextAtom") == a && GlobalDeleteAtom(a) == 0);
    CHECK(GlobalFindAtomA("KextAtom") == 0 && GetLastError() == ERROR_FILE_NOT_FOUND && GlobalDeleteAtom(a) == a);
    CHECK(GlobalAddAtomA("#123") == 123 && GlobalAddAtomA(MAKEINTATOM(77)) == 77 && GlobalGetAtomNameA(123, name, sizeof name) == 4 && strcmp(name, "#123") == 0);
    CHECK(GlobalAddAtomA("#70000") >= 0xC000); // not an integer atom: a string
    CHECK(GlobalAddAtomA(std::string(256, 'x').c_str()) == 0 && GetLastError() == ERROR_INVALID_PARAMETER);

    const char* cl = GetCommandLineA();
    size_t cn = strlen(cl);
    CHECK(cl[0] == '"' && strstr(cl, "kext_test\" ") && cn > 8 && strcmp(cl + cn - 8, " sunkist") == 0);
    CHECK(u8(GetCommandLineW()) == cl);
    STARTUPINFOW si;
    GetStartupInfoW(&si);
    CHECK(si.cb == sizeof si && si.lpTitle && wcsstr(si.lpTitle, L"kext_test") && si.dwFlags == 0);
    STARTUPINFOA sa;
    GetStartupInfoA(&sa);
    CHECK(sa.cb == sizeof sa && strstr(sa.lpTitle, "kext_test"));
    CHECK(SetEnvironmentVariableW(L"KEXT_VAR", L"\u00e4\u00f6") && str(getenv("KEXT_VAR")) == "\xC3\xA4\xC3\xB6");
    LPWCH env = GetEnvironmentStringsW();
    bool found = false;
    for (LPWCH p = env; *p; p += wcslen(p) + 1) found |= wcscmp(p, L"KEXT_VAR=\u00e4\u00f6") == 0;
    CHECK(found && FreeEnvironmentStringsW(env));
    LPCH envA = GetEnvironmentStringsA();
    found = false;
    for (LPCH p = envA; *p; p += strlen(p) + 1) found |= strncmp(p, "KEXT_VAR=", 9) == 0;
    CHECK(found && FreeEnvironmentStringsA(envA));
    CHECK(SetEnvironmentVariableA("KEXT_VAR", NULL) && getenv("KEXT_VAR") == NULL);
    CHECK(!SetEnvironmentVariableA("A=B", "x") && GetLastError() == ERROR_INVALID_PARAMETER);
    CHECK(GetProfileIntA("windows", "DoubleClickSpeed", 500) == 500);
    PROCESS_INFORMATION pi;
    STARTUPINFOW siw = { sizeof siw };
    WCHAR cmd[] = L"notepad.exe";
    CHECK(!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &siw, &pi));

    // IsWindowsVersionOrGreater(major, minor, sp) as versionhelpers.h builds it
    auto orGreater = [](WORD major, WORD minor, WORD sp) {
        OSVERSIONINFOEXA vi = { sizeof vi };
        vi.dwMajorVersion = major; vi.dwMinorVersion = minor; vi.wServicePackMajor = sp;
        DWORDLONG m = 0;
        VER_SET_CONDITION(m, VER_MAJORVERSION, VER_GREATER_EQUAL);
        VER_SET_CONDITION(m, VER_MINORVERSION, VER_GREATER_EQUAL);
        VER_SET_CONDITION(m, VER_SERVICEPACKMAJOR, VER_GREATER_EQUAL);
        return VerifyVersionInfoA(&vi, VER_MAJORVERSION | VER_MINORVERSION | VER_SERVICEPACKMAJOR, m);
    };
    CHECK(orGreater(10, 0, 0) && orGreater(6, 3, 0) && orGreater(6, 1, 1) && orGreater(5, 1, 3));
    CHECK(!orGreater(10, 1, 0) && GetLastError() == ERROR_OLD_WIN_VERSION && !orGreater(11, 0, 0));
    CHECK(VerSetConditionMask(0, VER_MINORVERSION, VER_EQUAL) == 1 && VerSetConditionMask(0, VER_MAJORVERSION, VER_GREATER_EQUAL) == 0x18);
    OSVERSIONINFOEXA vi = { sizeof vi };
    vi.dwBuildNumber = 22000; // Windows 11
    CHECK(!VerifyVersionInfoA(&vi, VER_BUILDNUMBER, VerSetConditionMask(0, VER_BUILDNUMBER, VER_GREATER_EQUAL)));
    vi.dwPlatformId = VER_PLATFORM_WIN32_NT;
    vi.wProductType = VER_NT_WORKSTATION;
    CHECK(VerifyVersionInfoA(&vi, VER_PLATFORMID | VER_PRODUCT_TYPE, VerSetConditionMask(VerSetConditionMask(0, VER_PLATFORMID, VER_EQUAL), VER_PRODUCT_TYPE, VER_EQUAL)));
    CHECK(!VerifyVersionInfoA(&vi, 0, 0) && GetLastError() == ERROR_BAD_ARGUMENTS);

    CHECK(SetUnhandledExceptionFilter(filterContinue) == NULL && SetUnhandledExceptionFilter(filterContinue) == filterContinue);
    ULONG_PTR args[2] = { 1, 99 };
    RaiseException(0xE0001234, 0, 2, args); // the filter continues it
    CHECK(g_filterCalls == 1);
    EXCEPTION_RECORD rec = {};
    rec.ExceptionCode = 0xC0000005;
    EXCEPTION_POINTERS ep = { &rec, NULL };
    CHECK(UnhandledExceptionFilter(&ep) == EXCEPTION_EXECUTE_HANDLER && g_filterCalls == 2);
    struct { DWORD dwType; LPCSTR szName; DWORD dwThreadID; DWORD dwFlags; } tn = { 0x1000, "kext-main", (DWORD)-1, 0 };
    RaiseException(0x406D1388, 0, sizeof tn / sizeof(ULONG_PTR), (const ULONG_PTR*)&tn);
    char tname[64] = "";
    pthread_getname_np(pthread_self(), tname, sizeof tname);
    CHECK_STR(tname, "kext-main");
    int caught = 0; // inside an emulated __try, RaiseException reaches the __except instead of the filter
    __try { RaiseException(0xE0004321, 0, 0, NULL); }
    __except (GetExceptionCode() == 0xE0004321 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { caught = 1; }
    CHECK(caught == 1 && g_filterCalls == 2);
    SetUnhandledExceptionFilter(NULL);
    CHECK(SetErrorMode(SEM_FAILCRITICALERRORS) == 0 && SetErrorMode(0) == SEM_FAILCRITICALERRORS);

    char buf[256];
    CHECK(FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM, NULL, ERROR_FILE_NOT_FOUND, 0, buf, sizeof buf, NULL) == 44);
    CHECK_STR(buf, "The system cannot find the file specified.\r\n");
    LPSTR alloc = NULL;
    CHECK(FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_MAX_WIDTH_MASK,
                         NULL, 10061, 0, (LPSTR)&alloc, 0, NULL) > 0);
    CHECK(alloc && strstr(alloc, "actively refused it. ") && !strchr(alloc, '\n'));
    LocalFree(alloc);
    DWORD_PTR arr[3] = { (DWORD_PTR)"x", 5, (DWORD_PTR)"y" };
    CHECK(FormatMessageA(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ARGUMENT_ARRAY, "%1 has %2!d! items, %3 too%n100%% %0ignored", 0, 0, buf, sizeof buf, (va_list*)arr) > 0);
    CHECK_STR(buf, "x has 5 items, y too\r\n100% ");
    CHECK(fmtVa(buf, sizeof buf, "%2!04X!-%1!s!-%3!.1f!", "abc", 255, 2.25) > 0);
    CHECK_STR(buf, "00FF-abc-2.2");
    CHECK(FormatMessageA(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_IGNORE_INSERTS, "keep %1 and %2!d!", 0, 0, buf, sizeof buf, NULL) > 0);
    CHECK_STR(buf, "keep %1 and %2!d!");
    CHECK(FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM, NULL, 0x12345, 0, buf, sizeof buf, NULL) == 0 && GetLastError() == ERROR_MR_MID_NOT_FOUND);
    CHECK(FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM, NULL, 2, 0, buf, 5, NULL) == 0 && GetLastError() == ERROR_INSUFFICIENT_BUFFER);

    DWORD mode;
    CHECK(!GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode) && GetConsoleOutputCP() == CP_UTF8);
    WCHAR rd[4];
    CHECK(!ReadConsoleW(GetStdHandle(STD_INPUT_HANDLE), rd, 4, &mode, NULL) && mode == 0);
    CHECK(SetConsoleCtrlHandler(NULL, TRUE));
    OutputDebugStringW(L"");
}

// ================================================================= national language support
static int g_enumCount = 0;
static BOOL CALLBACK enumLocale(LPWSTR id) { g_enumCount++; return wcslen(id) == 8; }
static void testNls() {
    CPINFO cp;
    CHECK(GetCPInfo(949, &cp) && cp.MaxCharSize == 2 && cp.LeadByte[0] == 0x81 && cp.LeadByte[1] == 0xFE && cp.LeadByte[2] == 0 && cp.DefaultChar[0] == '?');
    CHECK(GetCPInfo(CP_ACP, &cp) && cp.MaxCharSize == 2); // FF_CODEPAGE=949
    CHECK(GetCPInfo(932, &cp) && cp.LeadByte[2] == 0xE0 && GetCPInfo(1252, &cp) && cp.MaxCharSize == 1 && GetCPInfo(CP_UTF8, &cp) && cp.MaxCharSize == 4);
    CHECK(IsValidCodePage(949) && IsValidCodePage(1252) && IsValidCodePage(CP_UTF8) && !IsValidCodePage(0) && !IsValidCodePage(12345));
    CHECK(!GetCPInfo(12345, &cp) && GetLastError() == ERROR_INVALID_PARAMETER);

    WCHAR buf[128];
    CHECK(GetLocaleInfoEx(L"ko-KR", LOCALE_SNAME, buf, 128) == 6 && wcscmp(buf, L"ko-KR") == 0);
    CHECK(GetLocaleInfoEx(L"de-de", LOCALE_SDECIMAL, buf, 128) == 2 && wcscmp(buf, L",") == 0);
    CHECK(GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IDEFAULTANSICODEPAGE, buf, 128) && wcscmp(buf, L"949") == 0);
    CHECK(GetLocaleInfoEx(LOCALE_NAME_INVARIANT, LOCALE_SENGLISHLANGUAGENAME, buf, 128) && wcscmp(buf, L"Invariant Language") == 0);
    CHECK(GetLocaleInfoEx(L"ja-JP", LOCALE_SNAME, NULL, 0) == 6);
    CHECK(GetLocaleInfoEx(L"ja-JP", LOCALE_SNAME, buf, 3) == 0 && GetLastError() == ERROR_INSUFFICIENT_BUFFER);
    DWORD num = 0;
    CHECK(GetLocaleInfoEx(L"ja-JP", LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER, (LPWSTR)&num, sizeof num / sizeof(WCHAR)) == 1 && num == 932);
    CHECK(GetLocaleInfoEx(L"xx-YY", LOCALE_SNAME, buf, 128) == 0 && GetLastError() == ERROR_INVALID_PARAMETER);
    CHECK(GetLocaleInfoW(0x0407, LOCALE_SENGLISHCOUNTRYNAME, buf, 128) && wcscmp(buf, L"Germany") == 0);
    CHECK(GetLocaleInfoW(0x0412, LOCALE_ILANGUAGE, buf, 128) == 5 && wcscmp(buf, L"0412") == 0);
    CHECK(GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SISO639LANGNAME, buf, 128) && wcscmp(buf, L"ko") == 0);
    CHECK(GetLocaleInfoW(0x0409, 0x0044 /*LOCALE_SMONTHNAME1*/, buf, 128) == 0 && GetLastError() == ERROR_INVALID_FLAGS);
    CHECK(IsValidLocale(0x0412, LCID_INSTALLED) && !IsValidLocale(0x0999, LCID_SUPPORTED));
    CHECK(EnumSystemLocalesW(enumLocale, LCID_INSTALLED) && g_enumCount == 16);
    CHECK(GetThreadLocale() == 0x0412 && GetUserDefaultUILanguage() == 0x0412 && GetSystemDefaultUILanguage() == 0x0412);

    CHECK(CompareStringEx(NULL, NORM_IGNORECASE, L"\u00c4bc", -1, L"\u00e4BC", -1, NULL, NULL, 0) == CSTR_EQUAL);
    CHECK(CompareStringEx(NULL, 0, L"abc", -1, L"abd", -1, NULL, NULL, 0) == CSTR_LESS_THAN);
    CHECK(CompareStringEx(L"en-US", SORT_DIGITSASNUMBERS, L"file2", -1, L"file10", -1, NULL, NULL, 0) == CSTR_LESS_THAN);
    CHECK(CompareStringEx(L"en-US", 0, L"file2", -1, L"file10", -1, NULL, NULL, 0) == CSTR_GREATER_THAN);
    CHECK(CompareStringW(0x0409, NORM_IGNORESYMBOLS, L"a-b c", -1, L"abc", 3) == CSTR_EQUAL);
    CHECK(CompareStringW(0x0409, NORM_IGNOREWIDTH | NORM_IGNOREKANATYPE, L"\uff21\u30ab", -1, L"A\u304b", -1) == CSTR_EQUAL);
    CHECK(CompareStringW(0x0409, 0, L"abc", 2, L"abd", 2) == CSTR_EQUAL);
    CHECK(CompareStringW(0x0409, 0, NULL, 2, L"abd", 2) == 0 && GetLastError() == ERROR_INVALID_PARAMETER);
    CHECK(lstrcmpW(L"a", L"b") < 0 && lstrcmpW(L"b", L"a") > 0 && lstrcmpW(L"x", L"x") == 0);

    CHECK(LCMapStringEx(NULL, LCMAP_UPPERCASE, L"\u00e4rger", -1, buf, 128, NULL, NULL, 0) == 6 && wcscmp(buf, L"\u00c4RGER") == 0);
    CHECK(LCMapStringW(0x0409, LCMAP_LOWERCASE, L"ABC", 3, buf, 128) == 3 && wmemcmp(buf, L"abc", 3) == 0);
    CHECK(LCMapStringW(0x0409, LCMAP_TITLECASE, L"hello wORLD", -1, buf, 128) == 12 && wcscmp(buf, L"Hello World") == 0);
    CHECK(LCMapStringW(0x0411, LCMAP_KATAKANA, L"\u304b\u306a", -1, buf, 128) == 3 && wcscmp(buf, L"\u30ab\u30ca") == 0);
    CHECK(LCMapStringW(0x0411, LCMAP_HALFWIDTH, L"\uff21\u3000", -1, buf, 128) == 3 && wcscmp(buf, L"A ") == 0);
    CHECK(LCMapStringW(0x0411, LCMAP_FULLWIDTH, L"A1", -1, NULL, 0) == 3);
    CHECK(LCMapStringW(0x0409, LCMAP_UPPERCASE, L"abc", -1, buf, 2) == 0 && GetLastError() == ERROR_INSUFFICIENT_BUFFER);
    BYTE k1[64], k2[64], k3[64];
    CHECK(LCMapStringW(0x0409, LCMAP_SORTKEY, L"abc", -1, (LPWSTR)k1, sizeof k1) == 10);
    CHECK(LCMapStringW(0x0409, LCMAP_SORTKEY, L"abd", -1, (LPWSTR)k2, sizeof k2) && strcmp((char*)k1, (char*)k2) < 0);
    CHECK(LCMapStringW(0x0409, LCMAP_SORTKEY | NORM_IGNORECASE, L"ABC", -1, (LPWSTR)k3, sizeof k3) && strcmp((char*)k1, (char*)k3) == 0);
    CHECK(LCMapStringW(0x0409, LCMAP_SORTKEY, L"ab", -1, (LPWSTR)k3, sizeof k3) && strcmp((char*)k3, (char*)k1) < 0);

    WORD t[8];
    CHECK(GetStringTypeW(CT_CTYPE1, L"A1 .", 4, t));
    CHECK(t[0] == (C1_UPPER | C1_ALPHA | C1_XDIGIT | C1_DEFINED) && t[1] == (C1_DIGIT | C1_XDIGIT | C1_DEFINED));
    CHECK((t[2] & C1_SPACE) && (t[2] & C1_BLANK) && (t[3] & C1_PUNCT));
    CHECK(GetStringTypeW(CT_CTYPE3, L"\u4e00\u30abA", -1, t) && (t[0] & C3_IDEOGRAPH) && (t[1] & C3_KATAKANA) && (t[2] & C3_HALFWIDTH) && (t[2] & C3_ALPHA));
    CHECK(GetStringTypeW(CT_CTYPE2, L"a1 ", 3, t) && t[0] == C2_LEFTTORIGHT && t[1] == C2_EUROPENUMBER && t[2] == C2_WHITESPACE);
    CHECK(!GetStringTypeW(CT_CTYPE1 | CT_CTYPE2, L"a", 1, t) && GetLastError() == ERROR_INVALID_PARAMETER);
    CHECK(GetStringTypeExA(0x0412, CT_CTYPE1, "\xB0\xA1z", 3, t) && (t[0] & C1_ALPHA) && t[0] == t[1] && (t[2] & C1_LOWER)); // 가 in CP949
    CHECK(GetStringTypeExA(LOCALE_USER_DEFAULT, CT_CTYPE3, "\xB0\xA1", -1, t) && (t[0] & C3_FULLWIDTH) && t[2] == 0);

    SYSTEMTIME s = st(2026, 12, 20, 9, 5);
    s.wDayOfWeek = 0;
    CHECK(GetDateFormatW(0x0412, 0, &s, L"yyyy-MM-dd", buf, 128) == 11 && wcscmp(buf, L"2026-12-20") == 0);
    CHECK(GetDateFormatW(0x0412, 0, &s, L"ddd", NULL, 0) == 4);
    CHECK(GetTimeFormatW(0x0412, 0, &s, NULL, buf, 128) == 9 && wcscmp(buf, L"09:05:00") == 0);
}

int main(int argc, char** argv) {
    if (argc > 1 && strcmp(argv[1], "--serial") == 0) {
        DWORD serial = 0;
        if (!GetVolumeInformationA("C:\\", NULL, 0, &serial, NULL, NULL, NULL, 0)) return 1;
        printf("%d\n", serial);
        return 0;
    }
    const char* dir = getenv("FF_TEST_SCRATCH");
    if (!dir || !*dir) { fprintf(stderr, "FF_TEST_SCRATCH not set\n"); return 2; }
    g_dir = dir;
    testVolume();
    testFiles();
    testPipesAndHandles();
    testSync();
    testTime();
    testMemory();
    testProcess();
    testNls();
    printf("kext_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
