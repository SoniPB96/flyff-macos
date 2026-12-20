// Self-checking test of the kernel package (Win32 kernel / CRT / strings / MFC utility classes).
// Built with the game's flags by tests/run_kernel_test.sh; exits non-zero on the first summary with failures.
// Expects FF_CODEPAGE=949 (the script sets it) and an empty scratch directory as argv[1].

static int g_fail = 0, g_pass = 0;
#define CHECK(c) do { if (c) g_pass++; else { g_fail++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
static std::string str(const char* s) { return s ? s : "(null)"; } // copies before a CString temporary dies
#define CHECK_STR(a, b) do { std::string _a = str(a), _b = str(b); if (_a == _b) g_pass++; else { g_fail++; fprintf(stderr, "FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, _a.c_str(), _b.c_str()); } } while (0)

// USER-package functions the kernel objects reference; stubs for this test binary only.
int LoadString(HINSTANCE, UINT id, char* buf, int max) { return id == 7 ? (int)strlen(lstrcpyn(buf, "seven", max)) : 0; }
int MessageBox(HWND, const char*, const char*, UINT) { return IDOK; }

static void testCString() {
    CString s;
    s.Format("%d|%s|%I64d|%I64u|%I64x|%ld|%5.2f", 42, "abc", (int64_t)-123456789012ll, (uint64_t)18446744073709551615ull, (uint64_t)0x1234567890ull, (LONG)-7, 3.14159);
    CHECK_STR(s, "42|abc|-123456789012|18446744073709551615|1234567890|-7| 3.14");
    CString t("Hello, World");
    CHECK_STR(t.Mid(7), "World");
    CHECK_STR(t.Mid(7, 3), "Wor");
    CHECK_STR(t.Mid(50), "");
    CHECK_STR(t.Left(5), "Hello");
    CHECK_STR(t.Right(5), "World");
    CHECK_STR(t.Right(99), "Hello, World");
    CHECK(t.Find('o') == 4 && t.Find('o', 5) == 8 && t.Find("World") == 7 && t.Find('z') == -1);
    CHECK(t.ReverseFind('o') == 8 && t.ReverseFind('q') == -1);
    CString r("a.b.c");
    CHECK(r.Replace(".", "::") == 2);
    CHECK_STR(r, "a::b::c");
    CHECK(r.Replace(':', '-') == 4);
    CHECK_STR(r, "a--b--c");
    CString w("  \t padded \r\n");
    w.TrimLeft();
    CHECK_STR(w, "padded \r\n");
    w.TrimRight();
    CHECK_STR(w, "padded");
    CString x("xxabcxx");
    x.TrimLeft('x');
    x.TrimRight("x");
    CHECK_STR(x, "abc");
    CString b;
    char* p = b.GetBuffer(64);
    strcpy(p, "buffered text");
    b.ReleaseBuffer();
    CHECK(b.GetLength() == 13);
    p = b.GetBuffer(0);
    p[3] = 0;
    b.ReleaseBuffer();
    CHECK_STR(b, "buf");
    b.ReleaseBuffer(); // no-op on an already released buffer
    CHECK(CString("abc") == "abc" && CString("abc") != CString("abd") && CString("abc") < "abd");
    CHECK(CString("ABC").CompareNoCase("abc") == 0);
    CString self("x");
    self.Format("%s%s", (const char*)self, (const char*)self); // aliasing
    CHECK_STR(self, "xx");
    CString big;
    big.Format("%0600d", 1); // longer than the inline format buffer
    CHECK(big.GetLength() == 600 && big.Right(1) == "1");
    CString wide(L"wide \x00e9");
    CHECK(wide.GetLength() == 6 && wide[5] == '?'); // CP949 has no U+00E9 -> default char
    CString ld;
    CHECK(ld.LoadString(7) && ld == "seven" && !ld.LoadString(8));
}

static void testCollections() {
    CMapStringToPtr m;
    for (int i = 0; i < 100; i++) { char k[16]; sprintf(k, "key%d", i); m.SetAt(k, (void*)(intptr_t)(i + 1)); }
    CHECK(m.GetCount() == 100);
    void* v = NULL;
    CHECK(m.Lookup("key42", v) && (intptr_t)v == 43 && !m.Lookup("nope", v));
    int seen = 0;
    intptr_t sum = 0;
    for (POSITION pos = m.GetStartPosition(); pos;) {
        CString k;
        m.GetNextAssoc(pos, k, v);
        seen++;
        sum += (intptr_t)v;
    }
    CHECK(seen == 100 && sum == 5050);
    for (int i = 0; i < 100; i += 2) { char k[16]; sprintf(k, "key%d", i); CHECK(m.RemoveKey(k)); }
    CHECK(!m.RemoveKey("key0") && m.GetCount() == 50);
    seen = 0;
    for (POSITION pos = m.GetStartPosition(); pos;) {
        CString k;
        m.GetNextAssoc(pos, k, v);
        seen++;
        CHECK(((intptr_t)v - 1) % 2 == 1);
    }
    CHECK(seen == 50);
    m.RemoveAll();
    CHECK(m.GetCount() == 0 && m.GetStartPosition() == NULL);

    CList<int, int> l;
    l.AddTail(2); l.AddTail(3); l.AddHead(1);
    POSITION p3 = l.Find(3);
    l.InsertBefore(p3, 25);
    l.InsertAfter(p3, 4);
    int want[] = { 1, 2, 25, 3, 4 }, i = 0;
    for (POSITION pos = l.GetHeadPosition(); pos; i++) CHECK(l.GetNext(pos) == want[i]);
    CHECK(i == 5 && l.GetCount() == 5);
    l.RemoveAt(l.Find(25));
    CHECK(l.RemoveHead() == 1 && l.RemoveTail() == 4 && l.GetCount() == 2 && l.GetHead() == 2 && l.GetTail() == 3);
    CHECK(l.FindIndex(1) == l.GetTailPosition() && l.FindIndex(2) == NULL);

    CArray<int, int> a;
    for (int k = 0; k < 5; k++) a.Add(k * 10);
    a.InsertAt(2, 15);
    a.InsertAt(0, -1, 2);
    CHECK(a.GetSize() == 8 && a[0] == -1 && a[1] == -1 && a[2] == 0 && a[4] == 15 && a[5] == 20);
    a.RemoveAt(0, 2);
    a.RemoveAt(2);
    CHECK(a.GetSize() == 5 && a[0] == 0 && a[1] == 10 && a[2] == 20 && a[4] == 40);
    a.SetAtGrow(7, 70);
    CHECK(a.GetSize() == 8 && a[7] == 70 && a[6] == 0);
}

static void testFiles(const char* scratch) {
    char win[1024];
    ff_winpath(scratch, win, sizeof win);
    CHECK(SetCurrentDirectory(win)); // a backslash path
    char cwd[1024], back[1024], real[1024];
    DWORD n = GetCurrentDirectory(sizeof cwd, cwd);
    CHECK(n == strlen(cwd) && strchr(cwd, '\\') && !strchr(cwd, '/'));
    CHECK(GetCurrentDirectory(3, cwd + 900) == n + 1); // too small -> size needed
    CHECK(realpath(ff_path(cwd, back, sizeof back), real) && getcwd(cwd + 500, 400) && !strcmp(real, cwd + 500));

    char exe[MAX_PATH];
    n = GetModuleFileName(NULL, exe, sizeof exe);
    char* slash = strrchr(exe, '\\');
    CHECK(n > 0 && slash && !strcmp(slash + 1, "kernel_test"));
    CHECK(GetModuleHandle(NULL) != NULL && LoadLibrary("shell32.dll") == NULL && GetLastError() == ERROR_MOD_NOT_FOUND);

    CHECK(CreateDirectory("Data", NULL));
    CHECK(!CreateDirectory("Data", NULL) && GetLastError() == ERROR_ALREADY_EXISTS);
    CHECK(CreateDirectory("Data\\Sub", NULL));
    FILE* f = fopen("Data\\Alpha.TXT", "wt");
    CHECK(f != NULL);
    if (f) { fprintf(f, "line1\r\nline2\r\n"); fclose(f); }
    f = fopen("data\\alpha.txt", "rb"); // mixed case, other separators
    CHECK(f != NULL);
    if (f) fclose(f);
    CHECK(_access("Data\\Alpha.TXT", 0) == 0 && _access("Data\\missing", 0) == -1);

    HANDLE h = CreateFile("Data\\beta.res", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(h != INVALID_HANDLE_VALUE);
    DWORD done = 0;
    CHECK(WriteFile(h, "0123456789", 10, &done, NULL) && done == 10);
    CHECK(GetFileSize(h, NULL) == 10);
    CHECK(SetFilePointer(h, 4, NULL, FILE_BEGIN) == 4 && SetEndOfFile(h) && GetFileSize(h, NULL) == 4);
    CHECK(CloseHandle(h));
    h = CreateFile("Data/BETA.res", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    char buf[64] = {};
    CHECK(h != INVALID_HANDLE_VALUE && ReadFile(h, buf, sizeof buf, &done, NULL) && done == 4 && !memcmp(buf, "0123", 4));
    CHECK(ReadFile(h, buf, sizeof buf, &done, NULL) && done == 0); // EOF is success with 0 bytes
    CHECK(WaitForSingleObject(h, 0) == WAIT_OBJECT_0);
    CloseHandle(h);
    CHECK(CreateFile("Data\\none.res", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND);
    CHECK(CreateFile("Data\\beta.res", GENERIC_READ, 0, NULL, CREATE_NEW, 0, NULL) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_EXISTS);
    f = fopen("Data\\gamma", "wb");
    if (f) fclose(f);

    CHECK(GetFileAttributes("Data\\Sub") & FILE_ATTRIBUTE_DIRECTORY);
    CHECK(!(GetFileAttributes("Data\\beta.res") & FILE_ATTRIBUTE_DIRECTORY));
    CHECK(GetFileAttributes("Data\\nothing") == INVALID_FILE_ATTRIBUTES);

    WIN32_FIND_DATA fd;
    std::vector<std::string> names;
    h = FindFirstFile("Data\\*.txt", &fd);
    CHECK(h != INVALID_HANDLE_VALUE);
    if (h != INVALID_HANDLE_VALUE) { do names.push_back(fd.cFileName); while (FindNextFile(h, &fd)); FindClose(h); }
    CHECK(names.size() == 1 && names[0] == "Alpha.TXT");
    CHECK(GetLastError() == ERROR_NO_MORE_FILES);
    names.clear();
    h = FindFirstFile("Data\\*.*", &fd); // all names, including the extension-less one, sorted
    if (h != INVALID_HANDLE_VALUE) { do names.push_back(fd.cFileName); while (FindNextFile(h, &fd)); FindClose(h); }
    CHECK(names.size() == 6 && names[0] == "." && names[1] == ".." && names[2] == "Alpha.TXT" && names[3] == "beta.res" && names[4] == "gamma" && names[5] == "Sub");
    CHECK(FindFirstFile("Data\\?eta.RES", &fd) != INVALID_HANDLE_VALUE && !strcmp(fd.cFileName, "beta.res") && fd.nFileSizeLow == 4);
    CHECK(FindFirstFile("Data\\*.zip", &fd) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND);
    CHECK(FindFirstFile("Nowhere\\*.*", &fd) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PATH_NOT_FOUND);

    struct _finddata_t c;
    int hf = (int)_findfirst("Data\\*.*", &c); // the game keeps it in a 32-bit long
    int count = 0, dirs = 0;
    if (hf != -1) { do { count++; if (c.attrib & _A_SUBDIR) dirs++; } while (_findnext(hf, &c) == 0); _findclose(hf); }
    CHECK(hf != -1 && count == 6 && dirs == 3);
    CHECK(_findfirst("Data\\*.none", &c) == -1);

    CHECK(CopyFile("Data\\beta.res", "Data\\copy.res", TRUE) && !CopyFile("Data\\beta.res", "Data\\copy.res", TRUE));
    CHECK(MoveFile("Data\\copy.res", "Data\\Sub\\moved.res") && GetFileAttributes("Data\\Sub\\moved.res") != INVALID_FILE_ATTRIBUTES);
    CHECK(DeleteFile("Data\\Sub\\moved.res") && !DeleteFile("Data\\Sub\\moved.res"));
    CHECK(_mkdir("Data\\mk") == 0 && _rmdir("Data\\mk") == 0 && RemoveDirectory("Data\\Sub"));

    char full[MAX_PATH], *part = NULL;
    GetFullPathName("Data\\.\\x\\..\\beta.res", sizeof full, full, &part);
    CHECK(part && !strcmp(part, "beta.res") && strstr(full, "\\Data\\beta.res") && full[0] == '\\');

    // _splitpath / _makepath
    char dr[_MAX_DRIVE], di[_MAX_DIR], fn[_MAX_FNAME], ex[_MAX_EXT];
    _splitpath("C:\\Game\\Model\\mvr_m.o3d", dr, di, fn, ex);
    CHECK_STR(dr, "C:"); CHECK_STR(di, "\\Game\\Model\\"); CHECK_STR(fn, "mvr_m"); CHECK_STR(ex, ".o3d");
    _splitpath("Texture\\a.b.dds", dr, di, fn, ex);
    CHECK_STR(dr, ""); CHECK_STR(di, "Texture\\"); CHECK_STR(fn, "a.b"); CHECK_STR(ex, ".dds");
    _splitpath("noext", NULL, di, fn, ex);
    CHECK_STR(di, ""); CHECK_STR(fn, "noext"); CHECK_STR(ex, "");
    char mp[MAX_PATH];
    _makepath(mp, "D", "World\\Map", "field", "wld");
    CHECK_STR(mp, "D:World\\Map\\field.wld");
    _makepath(mp, NULL, "", "a", ".txt");
    CHECK_STR(mp, "a.txt");

    // CFile / CStdioFile
    CFile cf;
    CHECK(cf.Open("Data\\cfile.bin", CFile::modeCreate | CFile::modeWrite));
    int vals[3] = { 1, 2, 3 };
    cf.Write(vals, sizeof vals);
    CHECK(cf.GetLength() == 12 && cf.GetPosition() == 12);
    cf.Close();
    CHECK(cf.m_hFile == (UINT_PTR)CFile::hFileNull && !cf.Open("Data\\absent.bin", CFile::modeRead));
    CHECK(cf.Open("Data\\cfile.bin", CFile::modeReadWrite));
    CHECK(cf.Seek(4, CFile::begin) == 4);
    int got = 0;
    CHECK(cf.Read(&got, 4) == 4 && got == 2);
    CHECK(cf.SeekToEnd() == 12 && cf.Read(&got, 4) == 0);
    cf.Seek(-4, CFile::end);
    int nine = 9;
    cf.Write(&nine, 4);
    cf.SeekToBegin();
    int all[3] = {};
    CHECK(cf.Read(all, 12) == 12 && all[0] == 1 && all[2] == 9);
    cf.Close();
    CFile keep;
    CHECK(keep.Open("Data\\cfile.bin", CFile::modeCreate | CFile::modeNoTruncate | CFile::modeWrite) && keep.GetLength() == 12);
    keep.Close();

    CStdioFile sf;
    CHECK(sf.Open("Data\\Alpha.TXT", CFile::modeRead | CFile::typeText));
    CString line;
    CHECK(sf.ReadString(line) && line == "line1");
    char lb[32];
    CHECK(sf.ReadString(lb, sizeof lb) && !strcmp(lb, "line2\n"));
    CHECK(!sf.ReadString(line) && line.IsEmpty());
    sf.Close();
    CStdioFile wf;
    CHECK(wf.Open("Data\\out.txt", CFile::modeCreate | CFile::modeWrite));
    wf.WriteString("one\n");
    wf.WriteString("two");
    wf.Close();
    CHECK(wf.Open("Data\\out.txt", CFile::modeRead) && wf.ReadString(line) && line == "one" && wf.ReadString(line) && line == "two" && !wf.ReadString(line));
    wf.Close();
}

static void testIni() {
    const char* ini = "Data\\test.ini";
    CHECK(WritePrivateProfileString("Option", "Width", "1024", ini));
    CHECK(WritePrivateProfileString("Option", "Name", "  spaced value ", ini));
    CHECK(WritePrivateProfileString("Other", "Key", "x", ini));
    CHECK(WritePrivateProfileString("option", "HEIGHT", "768", ini)); // same section, other case
    char buf[64];
    CHECK(GetPrivateProfileString("OPTION", "width", "", buf, sizeof buf, ini) == 4 && !strcmp(buf, "1024"));
    CHECK(GetPrivateProfileInt("Option", "Height", 0, ini) == 768);
    CHECK(GetPrivateProfileInt("Option", "Missing", -5, ini) == (UINT)-5);
    CHECK(GetPrivateProfileString("Option", "Name", "", buf, sizeof buf, ini) == 12 && !strcmp(buf, "spaced value"));
    CHECK(GetPrivateProfileString("Option", "Nope", "dflt  ", buf, sizeof buf, ini) == 4 && !strcmp(buf, "dflt"));
    CHECK(GetPrivateProfileString("Option", "Width", "", buf, 3, ini) == 2 && !strcmp(buf, "10")); // truncated
    CHECK(GetPrivateProfileString("Nope", "Width", NULL, buf, sizeof buf, ini) == 0 && buf[0] == 0);
    CHECK(GetPrivateProfileString("X", "Y", "d", buf, sizeof buf, "Data\\no_such.ini") == 1 && !strcmp(buf, "d"));
    // section and key lists (double-NUL terminated)
    DWORD n = GetPrivateProfileString(NULL, NULL, "", buf, sizeof buf, ini);
    CHECK(n == 13 && !memcmp(buf, "Option\0Other\0\0", 14));
    n = GetPrivateProfileString("Option", NULL, "", buf, sizeof buf, ini);
    CHECK(n == 18 && !memcmp(buf, "Width\0Name\0HEIGHT\0\0", 19));
    CHECK(WritePrivateProfileString("Option", "Width", "800", ini) && GetPrivateProfileInt("Option", "Width", 0, ini) == 800);
    CHECK(WritePrivateProfileString("Option", "Name", NULL, ini));                     // delete a key
    CHECK(GetPrivateProfileString("Option", "Name", "gone", buf, sizeof buf, ini) == 4);
    CHECK(WritePrivateProfileString("Other", NULL, NULL, ini));                        // delete a section
    CHECK(GetPrivateProfileString(NULL, NULL, "", buf, sizeof buf, ini) == 7 && !memcmp(buf, "Option\0\0", 8));
    FILE* f = fopen(ini, "rb");
    char raw[256] = {};
    if (f) { fread(raw, 1, sizeof raw - 1, f); fclose(f); }
    CHECK_STR(raw, "[Option]\r\nWidth=800\r\nHEIGHT=768\r\n");
}

// ---------------------------------------------------------------- threads / sync
static HANDLE g_evGo, g_evDone;
static LONG volatile g_counter = 0;
static DWORD workerWaitGo(void*) {
    if (WaitForSingleObject(g_evGo, 5000) != WAIT_OBJECT_0) return 99;
    InterlockedIncrement(&g_counter);
    SetEvent(g_evDone);
    return 7;
}
static CRITICAL_SECTION g_cs;
static DWORD tryEnterOther(void*) { BOOL got = TryEnterCriticalSection(&g_cs); if (got) LeaveCriticalSection(&g_cs); return got; }
static HANDLE g_mtx;
static DWORD grabMutex(void*) { return WaitForSingleObject(g_mtx, 0); }
static void beginthreadFn(void* p) { InterlockedExchange((LONG volatile*)p, 5); }
static unsigned beginthreadexFn(void* p) { Sleep(20); return (unsigned)(uintptr_t)p; }

static void testSync() {
    // auto-reset event + thread + exit code
    g_evGo = CreateEvent(NULL, FALSE, FALSE, NULL);
    g_evDone = CreateEvent(NULL, TRUE, FALSE, NULL);
    DWORD tid = 0;
    HANDLE th = CreateThread(NULL, 0, workerWaitGo, NULL, 0, &tid);
    CHECK(th && tid && tid != GetCurrentThreadId());
    CHECK(WaitForSingleObject(th, 30) == WAIT_TIMEOUT);
    DWORD code = 0;
    CHECK(GetExitCodeThread(th, &code) && code == STILL_ACTIVE);
    SetEvent(g_evGo);
    CHECK(WaitForSingleObject(th, 5000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeThread(th, &code) && code == 7 && g_counter == 1);
    CHECK(WaitForSingleObject(g_evGo, 0) == WAIT_TIMEOUT);            // auto-reset was consumed
    CHECK(WaitForSingleObject(g_evDone, 0) == WAIT_OBJECT_0);         // manual stays set
    CHECK(WaitForSingleObject(g_evDone, 0) == WAIT_OBJECT_0);
    CHECK(ResetEvent(g_evDone) && WaitForSingleObject(g_evDone, 0) == WAIT_TIMEOUT);
    CHECK(CloseHandle(th));

    // WaitForMultipleObjects: any, all, timeout
    HANDLE ev[3] = { CreateEvent(NULL, TRUE, FALSE, NULL), CreateEvent(NULL, FALSE, FALSE, NULL), CreateEvent(NULL, TRUE, FALSE, NULL) };
    DWORD t0 = GetTickCount();
    CHECK(WaitForMultipleObjects(3, ev, FALSE, 60) == WAIT_TIMEOUT);
    DWORD dt = GetTickCount() - t0;
    CHECK(dt >= 55 && dt < 1000);
    SetEvent(ev[2]);
    CHECK(WaitForMultipleObjects(3, ev, FALSE, 0) == WAIT_OBJECT_0 + 2);
    SetEvent(ev[1]);
    CHECK(WaitForMultipleObjects(3, ev, FALSE, INFINITE) == WAIT_OBJECT_0 + 1); // lowest signaled index
    CHECK(WaitForMultipleObjects(3, ev, TRUE, 20) == WAIT_TIMEOUT);             // ev[0], ev[1] not set
    SetEvent(ev[0]); SetEvent(ev[1]);
    CHECK(WaitForMultipleObjects(3, ev, TRUE, 0) == WAIT_OBJECT_0);
    CHECK(WaitForSingleObject(ev[1], 0) == WAIT_TIMEOUT && WaitForSingleObject(ev[0], 0) == WAIT_OBJECT_0); // wait-all consumed the auto event
    ResetEvent(ev[0]);
    // wait-all completed by another thread
    g_evGo = ev[0];
    g_evDone = ev[1];
    HANDLE th2 = CreateThread(NULL, 0, workerWaitGo, NULL, CREATE_SUSPENDED, NULL);
    CHECK(WaitForSingleObject(th2, 20) == WAIT_TIMEOUT);
    CHECK(ResumeThread(th2) == 1);
    SetEvent(ev[0]);
    HANDLE pair[2] = { th2, ev[1] };
    CHECK(WaitForMultipleObjects(2, pair, TRUE, 5000) == WAIT_OBJECT_0 && g_counter == 2);
    for (HANDLE e : ev) CloseHandle(e);
    CloseHandle(th2);
    CHECK(WaitForSingleObject(NULL, 0) == WAIT_FAILED && GetLastError() == ERROR_INVALID_HANDLE);

    // named mutex, recursion, ownership across threads
    g_mtx = CreateMutex(NULL, TRUE, "neuz");
    CHECK(g_mtx && GetLastError() == 0);
    HANDLE again = OpenMutex(MUTEX_ALL_ACCESS, TRUE, "neuz");
    CHECK(again == g_mtx && OpenMutex(MUTEX_ALL_ACCESS, TRUE, "other") == NULL);
    CHECK(CreateMutex(NULL, FALSE, "neuz") == g_mtx && GetLastError() == ERROR_ALREADY_EXISTS);
    CHECK(WaitForSingleObject(g_mtx, 0) == WAIT_OBJECT_0); // recursive
    HANDLE tm = CreateThread(NULL, 0, grabMutex, NULL, 0, NULL);
    WaitForSingleObject(tm, INFINITE);
    CHECK(GetExitCodeThread(tm, &code) && code == WAIT_TIMEOUT);
    CloseHandle(tm);
    CHECK(ReleaseMutex(g_mtx) && ReleaseMutex(g_mtx) && !ReleaseMutex(g_mtx) && GetLastError() == ERROR_NOT_OWNER);
    tm = CreateThread(NULL, 0, grabMutex, NULL, 0, NULL);
    WaitForSingleObject(tm, INFINITE);
    CHECK(GetExitCodeThread(tm, &code) && code == WAIT_OBJECT_0);
    CloseHandle(tm);
    CloseHandle(again); CloseHandle(g_mtx); CloseHandle(g_mtx);

    // semaphore
    HANDLE sem = CreateSemaphore(NULL, 1, 2, NULL);
    LONG prev = -1;
    CHECK(WaitForSingleObject(sem, 0) == WAIT_OBJECT_0 && WaitForSingleObject(sem, 0) == WAIT_TIMEOUT);
    CHECK(ReleaseSemaphore(sem, 2, &prev) && prev == 0 && !ReleaseSemaphore(sem, 1, NULL));
    CloseHandle(sem);

    // critical section recursion
    InitializeCriticalSection(&g_cs);
    EnterCriticalSection(&g_cs);
    EnterCriticalSection(&g_cs);
    CHECK(TryEnterCriticalSection(&g_cs));
    HANDLE tc = CreateThread(NULL, 0, tryEnterOther, NULL, 0, NULL);
    WaitForSingleObject(tc, INFINITE);
    CHECK(GetExitCodeThread(tc, &code) && code == FALSE);
    CloseHandle(tc);
    LeaveCriticalSection(&g_cs); LeaveCriticalSection(&g_cs); LeaveCriticalSection(&g_cs);
    tc = CreateThread(NULL, 0, tryEnterOther, NULL, 0, NULL);
    WaitForSingleObject(tc, INFINITE);
    CHECK(GetExitCodeThread(tc, &code) && code == TRUE);
    CloseHandle(tc);
    DeleteCriticalSection(&g_cs);
    CCriticalSection ccs;
    CHECK(ccs.Lock() && ccs.Lock() && ccs.Unlock() && ccs.Unlock());

    // _beginthread family
    LONG volatile flag = 0;
    HANDLE bt = (HANDLE)_beginthread(beginthreadFn, 0, (void*)&flag);
    CHECK(bt != (HANDLE)(intptr_t)-1 && WaitForSingleObject(bt, 5000) == WAIT_OBJECT_0 && flag == 5);
    unsigned btid = 0;
    HANDLE bx = (HANDLE)_beginthreadex(NULL, 0, beginthreadexFn, (void*)(uintptr_t)33, 0, &btid);
    CHECK(bx && btid && WaitForSingleObject(bx, 5000) == WAIT_OBJECT_0 && GetExitCodeThread(bx, &code) && code == 33);
    CloseHandle(bx);

    // interlocked
    LONG volatile v = 5;
    CHECK(InterlockedExchangeAdd(&v, 3) == 5 && v == 8);
    CHECK(InterlockedCompareExchange(&v, 1, 8) == 8 && v == 1 && InterlockedCompareExchange(&v, 9, 8) == 1 && v == 1);
    CHECK(InterlockedExchange(&v, 4) == 1 && InterlockedDecrement(&v) == 3);

    // completion port
    HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0);
    CHECK(port && CreateIoCompletionPort((HANDLE)(intptr_t)77, port, 1234, 0) == port);
    HANDLE pp = NULL;
    ULONG_PTR key = 0;
    CHECK(ff_iocp_lookup((HANDLE)(intptr_t)77, &pp, &key) && pp == port && key == 1234);
    OVERLAPPED ov, *pov = NULL;
    DWORD bytes = 0;
    CHECK(!GetQueuedCompletionStatus(port, &bytes, &key, &pov, 10) && pov == NULL && GetLastError() == WAIT_TIMEOUT);
    CHECK(PostQueuedCompletionStatus(port, 42, 99, &ov));
    CHECK(GetQueuedCompletionStatus(port, &bytes, &key, &pov, INFINITE) && bytes == 42 && key == 99 && pov == &ov);
    CHECK(ff_iocp_post(port, 0, 5, &ov, 64 /*ERROR_NETNAME_DELETED*/));
    CHECK(!GetQueuedCompletionStatus(port, &bytes, &key, &pov, 0) && pov == &ov && GetLastError() == 64);

    // overlapped result contract
    memset(&ov, 0, sizeof ov);
    ov.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    ov.Internal = STATUS_PENDING;
    CHECK(!GetOverlappedResult(NULL, &ov, &bytes, FALSE) && GetLastError() == ERROR_IO_INCOMPLETE);
    ov.InternalHigh = 17; ov.Internal = 0; SetEvent(ov.hEvent);
    CHECK(GetOverlappedResult(NULL, &ov, &bytes, TRUE) && bytes == 17);
    CloseHandle(ov.hEvent);
    CloseHandle(port);
}

static void testTime() {
    DWORD a = GetTickCount(), last = a;
    bool mono = true;
    for (int i = 0; i < 20000; i++) { DWORD t = GetTickCount(); if ((LONG)(t - last) < 0) mono = false; last = t; }
    CHECK(mono);
    Sleep(50);
    DWORD d = GetTickCount() - a;
    CHECK(d >= 49 && d < 1000);
    CHECK(timeGetTime() - GetTickCount() < 5);
    if (getenv("FF_TICK_START")) { // the script starts the counter just below 2^32: watch it wrap
        DWORD s = GetTickCount(), e = s;
        CHECK(s > 0xFFFF0000u);
        for (int i = 0; i < 2000 && e >= s; i++) { Sleep(5); e = GetTickCount(); }
        CHECK(e < s && e - s < 10000); // wrapped, and unsigned differences still work across the wrap
    }
    LARGE_INTEGER f, c1, c2;
    CHECK(QueryPerformanceFrequency(&f) && f.QuadPart == 10000000);
    QueryPerformanceCounter(&c1);
    Sleep(10);
    QueryPerformanceCounter(&c2);
    CHECK(c2.QuadPart - c1.QuadPart >= 90000);

    SYSTEMTIME st = { 2024, 2, 0, 29, 13, 45, 30, 250 };
    FILETIME ft;
    CHECK(SystemTimeToFileTime(&st, &ft));
    uint64_t v = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    CHECK(v == 133536879302500000ull);
    SYSTEMTIME back;
    CHECK(FileTimeToSystemTime(&ft, &back) && back.wYear == 2024 && back.wMonth == 2 && back.wDay == 29 && back.wDayOfWeek == 4 && back.wHour == 13 && back.wMilliseconds == 250);
    FILETIME later = ft;
    later.dwLowDateTime += 1;
    CHECK(CompareFileTime(&ft, &later) == -1 && CompareFileTime(&later, &ft) == 1 && CompareFileTime(&ft, &ft) == 0);

    // CTime / CTimeSpan
    CTime t(2024, 1, 31, 12, 0, 0);
    CHECK(t.GetYear() == 2024 && t.GetMonth() == 1 && t.GetDay() == 31 && t.GetHour() == 12 && t.GetDayOfWeek() == 4);
    CTimeSpan span(1, 2, 3, 4);
    CHECK(span.GetTotalSeconds() == 93784 && span.GetDays() == 1 && span.GetHours() == 2 && span.GetMinutes() == 3 && span.GetSeconds() == 4);
    CTime u = t + span;
    CHECK_STR(u.Format("%Y-%m-%d %H:%M:%S"), "2024-02-01 14:03:04");
    CHECK((u - t) == span && (u - span) == t && u > t);
    CHECK_STR(span.Format("%D days %H:%M:%S %%"), "1 days 02:03:04 %");
    CHECK_STR(CTimeSpan(0, 0, 0, 59).Format("%H:%M:%S"), "00:00:59");
    CTime z(st);
    CHECK(z.GetDay() == 29 && z.GetMinute() == 45 && z.GetSecond() == 30);
    SYSTEMTIME zs;
    CHECK(z.GetAsSystemTime(zs) && zs.wYear == 2024 && zs.wMonth == 2 && zs.wDay == 29);
    CTime fromFt(ft);
    CHECK(fromFt.GetTime() == 1709214330);
    CHECK_STR(fromFt.FormatGmt("%H:%M"), "13:45");
    CHECK(CTime::GetCurrentTime().GetTime() - time(NULL) <= 1);
    char date[32];
    CHECK(GetDateFormat(LOCALE_USER_DEFAULT, 0, &zs, NULL, date, sizeof date) == 11 && !strcmp(date, "2024-02-29")); // 949
    CHECK(GetDateFormat(LOCALE_USER_DEFAULT, 0, &zs, "d MMM yy", date, sizeof date) == 10 && !strcmp(date, "29 Feb 24"));
}

static void testStrings() {
    // printf family
    char b[256];
    CHECK(sprintf(b, "%I64d/%I64u/%Id/%lu/%ld/%S/%hs", (int64_t)1 << 40, (uint64_t)-1, (size_t)7, (DWORD)4000000000u, (LONG)-1, L"wide", "narrow") > 0);
    CHECK_STR(b, "1099511627776/18446744073709551615/7/4000000000/-1/wide/narrow");
    CHECK(snprintf(b, 6, "%I64d", (int64_t)1234567890123ll) == 13 && !strcmp(b, "12345"));
    CHECK(wsprintf(b, "%s=%d", "x", 5) == 3 && !strcmp(b, "x=5"));
    CHECK_STR(ff_msfmt("100%% plain %s", b, sizeof b), "100%% plain %s");
    char tmp[64];
    CHECK(ff_msfmt("%lld %lf %ls", tmp, sizeof tmp) != tmp); // already portable: untouched
    // rand: MSVC's sequence and range
    srand(1);
    CHECK(rand() == 41 && rand() == 18467 && rand() == 6334);
    srand(12345);
    int hi = 0;
    int lo = RAND_MAX;
    for (int i = 0; i < 100000; i++) { int r = rand(); hi = max(hi, r); lo = min(lo, r); }
    CHECK(RAND_MAX == 0x7fff && lo >= 0 && hi <= RAND_MAX && hi > 0x7f00);
    // CRT names
    CHECK_STR(_itoa(-255, b, 10), "-255");
    CHECK_STR(_itoa(-1, b, 16), "ffffffff");
    CHECK_STR(_i64toa(-((int64_t)1 << 40), b, 10), "-1099511627776");
    CHECK_STR(_ultoa(255, b, 2), "11111111");
    strcpy(b, "MiXeD");
    CHECK_STR(_strlwr(b), "mixed");
    CHECK_STR(_strupr(b), "MIXED");
    CHECK_STR(_strrev(b), "DEXIM");
    CHECK(lstrlen(NULL) == 0 && lstrcmpi("abc", "ABC") == 0 && lstrcmp("a", "b") < 0);
    CHECK_STR(lstrcpyn(b, "truncate", 4), "tru");
    CHECK(MulDiv(10, 3, 4) == 8 && MulDiv(-10, 3, 4) == -8 && MulDiv(7, 1, 2) == 4 && MulDiv(1, 1, 0) == -1);

    // code pages
    CHECK(GetACP() == 949);
    WCHAR w[32];
    CHECK(MultiByteToWideChar(1252, 0, "\x80\xe9\x81z", 4, w, 32) == 4 && w[0] == 0x20AC && w[1] == 0xE9 && w[2] == 0x81 && w[3] == 'z');
    char m[32];
    CHECK(WideCharToMultiByte(1252, 0, w, 4, m, 32, NULL, NULL) == 4 && !memcmp(m, "\x80\xe9\x81z", 4));
    BOOL used = FALSE;
    WCHAR han[] = { 0xD55C, 0xAE00, 0 }; // "한글"
    CHECK(WideCharToMultiByte(1252, 0, han, -1, m, 32, NULL, &used) == 3 && used && !strcmp(m, "??"));
    const char* kor = "\xc7\xd1\xb1\xdb!";
    CHECK(MultiByteToWideChar(949, 0, kor, -1, NULL, 0) == 4);
    CHECK(MultiByteToWideChar(CP_ACP, 0, kor, -1, w, 32) == 4 && w[0] == 0xD55C && w[1] == 0xAE00 && w[2] == '!' && w[3] == 0);
    CHECK(WideCharToMultiByte(949, 0, w, -1, NULL, 0, NULL, NULL) == 6);
    CHECK(WideCharToMultiByte(CP_ACP, 0, w, -1, m, 32, NULL, NULL) == 6 && !strcmp(m, kor));
    CHECK(MultiByteToWideChar(949, 0, kor, -1, w, 2) == 0 && GetLastError() == ERROR_INSUFFICIENT_BUFFER);
    CHECK(MultiByteToWideChar(CP_UTF8, 0, "\xed\x95\x9c", 3, w, 32) == 1 && w[0] == 0xD55C);
    CHECK(MultiByteToWideChar(932, 0, "\x82\xa0\xb1", 3, w, 32) == 2 && w[0] == 0x3042 && w[1] == 0xFF71); // あ, half-width ｱ
    CHECK(MultiByteToWideChar(936, 0, "\xd6\xd0", 2, w, 32) == 1 && w[0] == 0x4E2D);                   // 中 (GBK)
    CHECK(MultiByteToWideChar(950, 0, "\xa4\xa4", 2, w, 32) == 1 && w[0] == 0x4E2D);                   // 中 (Big5)
    CHECK(MultiByteToWideChar(874, 0, "\xa1", 1, w, 32) == 1 && w[0] == 0x0E01);                       // Thai ko kai
    CHECK(MultiByteToWideChar(1251, 0, "\xc0", 1, w, 32) == 1 && w[0] == 0x0410);                      // Cyrillic А
    CHECK(MultiByteToWideChar(949, 0, "\xc7", 1, w, 32) == 1 && w[0] == '?');                          // truncated pair
    CHECK(WideCharToMultiByte(CP_UTF8, 0, han, 2, m, 32, NULL, NULL) == 6 && !memcmp(m, "\xed\x95\x9c\xea\xb8\x80", 6));
    CString fromWide(han);
    CHECK_STR(fromWide, "\xc7\xd1\xb1\xdb");
    WCHAR zw[8];
    CHECK(ATL::_mbstowcsz(zw, "ab", 8) == 3 && zw[0] == 'a' && zw[2] == 0);
    // DBCS helpers
    CHECK(IsDBCSLeadByte(0xC7) && !IsDBCSLeadByte('A') && !IsDBCSLeadByteEx(1252, 0xC7));
    CHECK(IsDBCSLeadByteEx(932, 0x82) && !IsDBCSLeadByteEx(932, 0xA5) && IsDBCSLeadByteEx(936, 0xFE) && IsDBCSLeadByteEx(950, 0x81));
    CHECK(CharNext(kor) == kor + 2 && CharNext(kor + 2) == kor + 4 && CharNext(kor + 4) == kor + 5 && CharNext(kor + 5) == kor + 5);
    CHECK(CharPrev(kor, kor + 4) == kor + 2 && CharPrev(kor, kor + 5) == kor + 4 && CharPrev(kor, kor) == kor);
    CHECK(CharNextExA(1252, kor, 0) == kor + 1 && CharPrevExA(1252, kor, kor + 2, 0) == kor + 1);
    const char lone[] = "\xc7"; // lone lead byte at the end: no step past the NUL
    CHECK(CharNextExA(949, lone, 0) == lone + 1);
}

static void testMisc() {
    RECT a, b, c;
    SetRect(&a, 0, 0, 10, 10);
    SetRect(&b, 5, 5, 20, 20);
    CHECK(IntersectRect(&c, &a, &b) && c.left == 5 && c.top == 5 && c.right == 10 && c.bottom == 10);
    CHECK(UnionRect(&c, &a, &b) && c.left == 0 && c.right == 20 && c.bottom == 20);
    SetRect(&b, 10, 0, 20, 10); // touching only
    CHECK(!IntersectRect(&c, &a, &b) && IsRectEmpty(&c));
    POINT in = { 9, 9 }, out = { 10, 5 };
    CHECK(PtInRect(&a, in) && !PtInRect(&a, out));
    OffsetRect(&a, 1, 2);
    InflateRect(&a, 1, 1);
    CHECK(a.left == 0 && a.top == 1 && a.right == 12 && a.bottom == 13);
    CopyRect(&c, &a);
    CHECK(EqualRect(&c, &a) && SetRectEmpty(&c) && IsRectEmpty(&c));

    OSVERSIONINFO vi = { sizeof vi };
    CHECK(GetVersionEx(&vi) && vi.dwMajorVersion == 6 && vi.dwPlatformId == VER_PLATFORM_WIN32_NT && (GetVersion() & 0xff) == 6);
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    CHECK(si.dwPageSize >= 4096 && si.dwNumberOfProcessors >= 1);
    char name[64];
    DWORD n = sizeof name;
    CHECK(GetComputerName(name, &n) && n == strlen(name) && n <= MAX_COMPUTERNAME_LENGTH);
    n = 1;
    CHECK(!GetUserName(name, &n) && n > 1);
    CHECK(GetUserName(name, &n) && n == strlen(name) + 1);
    MEMORYSTATUS ms;
    GlobalMemoryStatus(&ms);
    CHECK(ms.dwTotalPhys > 0);
    CHECK(SUCCEEDED(CoInitialize(NULL)));
    void* obj = (void*)1;
    CHECK(FAILED(CoCreateInstance(GUID_NULL, NULL, CLSCTX_ALL, GUID_NULL, &obj)) && obj == NULL);
    CoUninitialize();

    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 100);
    char* p = (char*)GlobalLock(g);
    CHECK(p && p[99] == 0 && GlobalSize(g) == 100);
    strcpy(p, "clip");
    GlobalUnlock(g);
    g = GlobalReAlloc(g, 200, GMEM_ZEROINIT);
    CHECK(GlobalSize(g) == 200 && !strcmp((char*)GlobalLock(g), "clip") && ((char*)g)[199] == 0);
    CHECK(GlobalFree(g) == NULL);
    HANDLE heap = HeapCreate(0, 4096, 0);
    void* hp = HeapAlloc(heap, HEAP_ZERO_MEMORY, 64);
    CHECK(hp && HeapSize(heap, 0, hp) == 64 && ((char*)hp)[63] == 0 && HeapFree(heap, 0, hp));
    void* va = VirtualAlloc(NULL, 65536, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK(va && ((uintptr_t)va & 0xffff) == 0 && VirtualFree(va, 0, MEM_RELEASE));

    SetLastError(1234);
    CHECK(GetLastError() == 1234);
    DWORD wr = 0;
    CHECK(WriteConsole(GetStdHandle(STD_ERROR_HANDLE), "", 0, &wr, NULL) && CloseHandle(GetStdHandle(STD_OUTPUT_HANDLE)) && GetStdHandle(STD_OUTPUT_HANDLE));
    CHECK(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0) == INVALID_HANDLE_VALUE);
    CHECK(GetCurrentProcessId() == (DWORD)getpid());
    CHECK((_controlfp(0, 0) & MCW_EM) == MCW_EM);
}

int main(int argc, char** argv) {
    if (argc < 2) { fprintf(stderr, "usage: kernel_test <empty scratch dir>\n"); return 2; }
    testCString();
    testCollections();
    testStrings();
    testTime();
    testSync();
    testFiles(argv[1]);
    testIni();
    testMisc();
    printf("kernel_test: %d checks passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
