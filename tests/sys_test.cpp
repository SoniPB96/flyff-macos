// Self-checking test of the sys package (compat/ff_api_sys.h). Built with the game's flags by tests/run_sys_test.sh.
//   sys_test             everything; writes the registry under $HOME (the script points HOME at an empty folder)
//   sys_test --reopen    second process: the registry written above must be there; then deletes it
//   sys_test --modules   module table only (the script runs it from a build with strong WebView2 functions)
// Expects FF_CODEPAGE=932 (DBCS path checks) and no real game controller attached (XInput slot checks).
#pragma push_macro("long")
#undef long
#include <SDL3/SDL.h>
#pragma pop_macro("long")
#include <xinput.h>    // the forwarders must resolve
#include <shlwapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <oleacc.h>

static int g_fail = 0, g_pass = 0;
#define CHECK(c) do { if (c) g_pass++; else { g_fail++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
static std::string str(const char* s) { return s ? s : "(null)"; }
#define CHECK_STR(a, b) do { std::string _a = str(a), _b = str(b); if (_a == _b) g_pass++; else { g_fail++; fprintf(stderr, "FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, _a.c_str(), _b.c_str()); } } while (0)

// SDK struct layouts (Win64)
static_assert(sizeof(XINPUT_GAMEPAD) == 12 && sizeof(XINPUT_STATE) == 16 && sizeof(XINPUT_VIBRATION) == 4, "xinput");
static_assert(sizeof(XINPUT_CAPABILITIES) == 20 && offsetof(XINPUT_CAPABILITIES, Gamepad) == 4 && offsetof(XINPUT_CAPABILITIES, Vibration) == 16, "caps");
static_assert(sizeof(XINPUT_BATTERY_INFORMATION) == 2, "battery");
static_assert(sizeof(SHELLEXECUTEINFOA) == 112 && offsetof(SHELLEXECUTEINFOA, nShow) == 48 && offsetof(SHELLEXECUTEINFOA, hProcess) == 104, "sei");
static_assert(sizeof(SHFILEINFOA) == 360 && sizeof(APPBARDATA) == 48 && sizeof(SHITEMID) == 3, "shell");

// Functions of other packages the linked objects reference; stand-ins for this binary only.
int LoadString(HINSTANCE, UINT, char*, int) { return 0; }
int MessageBox(HWND, const char*, const char*, UINT) { return IDOK; }
static std::string g_seOp, g_seFile;
static INT_PTR g_seResult = 33;
HINSTANCE ShellExecute(HWND, const char* op, const char* file, const char*, const char*, int) {  // user_misc.cpp
    g_seOp = str(op);
    g_seFile = str(file);
    return (HINSTANCE)g_seResult;
}

struct ICoreWebView2EnvironmentOptions;
struct ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler;
#ifdef FF_TEST_STRONG_WEBVIEW2  // what the web package does: strong definitions replace the weak defaults
extern "C" HRESULT CreateCoreWebView2EnvironmentWithOptions(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
                                                            ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*) { return S_OK; }
extern "C" HRESULT GetAvailableCoreWebView2BrowserVersionString(PCWSTR, LPWSTR* v) { if (v) *v = NULL; return S_OK; }
#endif
struct DiscordCreateParams;
struct IDiscordCore;
extern "C" int DiscordCreate(int32_t version, DiscordCreateParams* params, IDiscordCore** result);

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
static std::string home() { const char* h = getenv("HOME"); return h ? h : ""; }
static std::string win(const std::string& posix) { char w[1024]; return ff_winpath(posix.c_str(), w, sizeof w); }
static std::wstring wide(const std::string& utf8) {
    WCHAR w[1024];
    return MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, w, 1024) ? w : L"";
}

// ---------------------------------------------------------------- LoadLibrary / GetProcAddress
typedef DWORD (WINAPI* PFN_XInputGetState)(DWORD, XINPUT_STATE*);
typedef HRESULT (*PFN_CreateEnv)(PCWSTR, PCWSTR, void*, void*);
typedef HRESULT (*PFN_Version)(PCWSTR, LPWSTR*);
typedef int (*PFN_DiscordCreate)(int32_t, void*, void**);
static void testModules() {
    HMODULE x4 = LoadLibraryA("xinput1_4.dll");
    CHECK(x4 != NULL);
    CHECK(LoadLibraryA("XINPUT1_4") == x4 && LoadLibraryA("xinput1_4.") == x4);
    CHECK(LoadLibraryA("C:\\Windows\\System32\\XInput1_4.DLL") == x4 && LoadLibraryA("./xinput1_4.dll") == x4);
    CHECK(LoadLibraryW(L"xInput1_4.dll") == x4);
    HMODULE x3 = LoadLibraryExA("xinput1_3.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32), x9 = LoadLibraryExW(L"XInput9_1_0.dll", NULL, 0);
    CHECK(x3 && x9 && x3 != x4 && x9 != x4 && x3 != x9);
    CHECK(GetModuleHandleA("xinput1_4.dll") == x4 && GetModuleHandleW(L"XINPUT1_3") == x3);
    HMODULE exe = GetModuleHandle(NULL);
    CHECK(exe != NULL && exe != x4 && GetModuleHandleW(NULL) == exe);
    SetLastError(0);
    CHECK(LoadLibraryA("shell32.dll") == NULL && GetLastError() == ERROR_MOD_NOT_FOUND);
    CHECK(LoadLibraryA("xinput1_4.dll.mui") == NULL && LoadLibraryA("xinput1_45.dll") == NULL && LoadLibraryA("") == NULL);
    CHECK(LoadLibraryA(NULL) == NULL && LoadLibraryW(L"d3dx9_43.dll") == NULL && LoadLibraryExA("discord_game_sdk.so", NULL, 0) == NULL);
    SetLastError(0);
    CHECK(GetModuleHandleA("kernel32.dll") == NULL && GetLastError() == ERROR_MOD_NOT_FOUND);

    CHECK(GetProcAddress(x4, "XInputGetState") == (void*)&XInputGetState);
    CHECK(GetProcAddress(x9, "XInputSetState") == (void*)&XInputSetState);
    CHECK(GetProcAddress(x3, "XInputGetCapabilities") == (void*)&XInputGetCapabilities);
    CHECK(GetProcAddress(x3, "XInputEnable") == (void*)&XInputEnable);
    CHECK(GetProcAddress(x4, "XInputGetBatteryInformation") == (void*)&XInputGetBatteryInformation);
    SetLastError(0);
    CHECK(GetProcAddress(x4, "xinputgetstate") == NULL && GetLastError() == ERROR_PROC_NOT_FOUND); // case-sensitive
    CHECK(GetProcAddress(x4, (LPCSTR)100) == NULL);  // ordinals (XInputGetStateEx) are not provided
    CHECK(GetProcAddress(x4, "DiscordCreate") == NULL);
    CHECK(GetProcAddress(exe, "XInputGetState") == NULL && GetProcAddress(NULL, "XInputGetState") == NULL);
    CHECK(GetProcAddress((HMODULE)0x1234, "XInputGetState") == NULL);
    PFN_XInputGetState get = (PFN_XInputGetState)GetProcAddress(x4, "XInputGetState");
    XINPUT_STATE st;
    CHECK(get != NULL && get(0, &st) == ERROR_DEVICE_NOT_CONNECTED);

    HMODULE wv = LoadLibraryA("WebView2Loader.dll");
    CHECK(wv != NULL && wv == LoadLibraryW(L"webview2loader"));
    PFN_CreateEnv create = (PFN_CreateEnv)GetProcAddress(wv, "CreateCoreWebView2EnvironmentWithOptions");
    PFN_Version version = (PFN_Version)GetProcAddress(wv, "GetAvailableCoreWebView2BrowserVersionString");
    LPWSTR v = (LPWSTR)1;
#ifdef FF_TEST_STRONG_WEBVIEW2
    const HRESULT want = S_OK;
#else
    const HRESULT want = E_NOTIMPL;
#endif
    CHECK(create != NULL && create(NULL, NULL, NULL, NULL) == want);
    CHECK(version != NULL && version(NULL, &v) == want && v == NULL);

    HMODULE dc = LoadLibraryA("discord_game_sdk.dll");
    CHECK(dc != NULL);
    PFN_DiscordCreate dcreate = (PFN_DiscordCreate)GetProcAddress(dc, "DiscordCreate");
    void* core = (void*)1;
    CHECK(dcreate != NULL && dcreate(3, NULL, &core) == 27 && core == NULL); // DiscordResult_NotRunning
    IDiscordCore* core2 = (IDiscordCore*)1;
    CHECK(DiscordCreate(3, NULL, &core2) == 27 && core2 == NULL && DiscordCreate(3, NULL, NULL) == 27);

    CHECK(FreeLibrary(x4) && FreeLibrary(wv) && FreeLibrary(dc) && FreeLibrary(exe));
    CHECK(GetProcAddress(x4, "XInputGetState") != NULL);  // built-ins are never unloaded
    SetLastError(0);
    CHECK(!FreeLibrary((HMODULE)0x1234) && GetLastError() == ERROR_INVALID_HANDLE);
}

// ---------------------------------------------------------------- XInput
static void testXInputNoPad() {
    XINPUT_STATE st;
    XINPUT_VIBRATION vib = {100, 200};
    XINPUT_CAPABILITIES caps;
    XINPUT_BATTERY_INFORMATION bi;
    for (DWORD i = 0; i < XUSER_MAX_COUNT; i++) {
        CHECK(XInputGetState(i, &st) == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(XInputSetState(i, &vib) == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(XInputGetCapabilities(i, XINPUT_FLAG_GAMEPAD, &caps) == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(XInputGetBatteryInformation(i, BATTERY_DEVTYPE_GAMEPAD, &bi) == ERROR_DEVICE_NOT_CONNECTED);
    }
    CHECK(XInputGetState(XUSER_MAX_COUNT, &st) == ERROR_BAD_ARGUMENTS && XInputGetState(0, NULL) == ERROR_BAD_ARGUMENTS);
    CHECK(XInputSetState(XUSER_INDEX_ANY, &vib) == ERROR_BAD_ARGUMENTS && XInputGetCapabilities(0, 2, &caps) == ERROR_BAD_ARGUMENTS);
    XInputEnable(FALSE);
    XInputEnable(TRUE);
}

static Uint16 g_low, g_high;
static bool SDLCALL vRumble(void*, Uint16 low, Uint16 high) { g_low = low; g_high = high; return true; }
static SDL_JoystickID attachPad(SDL_Joystick** joy) {
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    d.name = "sys_test pad";
    d.Rumble = vRumble;
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
    *joy = id ? SDL_OpenJoystick(id) : NULL;
    if (*joy) {  // triggers released (works for either SDL trigger mapping)
        SDL_SetJoystickVirtualAxis(*joy, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
        SDL_SetJoystickVirtualAxis(*joy, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
    }
    return id;
}
// A virtual SDL gamepad stands in for a controller: checks the button/axis mapping, packet numbers, rumble, slots.
static void testXInputVirtual() {
    SDL_Joystick* j = NULL;
    SDL_JoystickID id = attachPad(&j);
    CHECK(id != 0 && j != NULL);
    if (!j) { fprintf(stderr, "virtual joystick: %s\n", SDL_GetError()); return; }
    XINPUT_STATE st;
    memset(&st, 0xCC, sizeof st);
    CHECK(XInputGetState(0, &st) == ERROR_SUCCESS);
    CHECK(st.Gamepad.wButtons == 0 && st.Gamepad.bLeftTrigger == 0 && st.Gamepad.bRightTrigger == 0 && st.Gamepad.sThumbLX == 0 && st.Gamepad.sThumbLY == 0);
    DWORD pk = st.dwPacketNumber;
    CHECK(XInputGetState(0, &st) == ERROR_SUCCESS && st.dwPacketNumber == pk);  // unchanged state, same packet
    SDL_SetJoystickVirtualButton(j, SDL_GAMEPAD_BUTTON_SOUTH, true);
    SDL_SetJoystickVirtualButton(j, SDL_GAMEPAD_BUTTON_NORTH, true);
    SDL_SetJoystickVirtualButton(j, SDL_GAMEPAD_BUTTON_DPAD_UP, true);
    SDL_SetJoystickVirtualButton(j, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
    SDL_SetJoystickVirtualButton(j, SDL_GAMEPAD_BUTTON_BACK, true);
    SDL_SetJoystickVirtualButton(j, SDL_GAMEPAD_BUTTON_LEFT_STICK, true);
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFTX, 1234);
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFTY, -32768);  // pushed up
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_RIGHTX, -20000);
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_RIGHTY, 32767);  // pulled down
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767);
    CHECK(XInputGetState(0, &st) == ERROR_SUCCESS && st.dwPacketNumber == pk + 1);
    CHECK(st.Gamepad.wButtons == (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_RIGHT_SHOULDER |
                                  XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_LEFT_THUMB));
    CHECK(st.Gamepad.sThumbLX == 1234 && st.Gamepad.sThumbLY == 32767 && st.Gamepad.sThumbRX == -20000 && st.Gamepad.sThumbRY == -32767);
    CHECK(st.Gamepad.bLeftTrigger == 255 && st.Gamepad.bRightTrigger == 0);
    CHECK(XInputGetState(0, &st) == ERROR_SUCCESS && st.dwPacketNumber == pk + 1);

    XINPUT_CAPABILITIES caps;
    CHECK(XInputGetCapabilities(0, XINPUT_FLAG_GAMEPAD, &caps) == ERROR_SUCCESS && caps.Type == XINPUT_DEVTYPE_GAMEPAD &&
          caps.SubType == XINPUT_DEVSUBTYPE_GAMEPAD && caps.Gamepad.wButtons == 0xF3FF && caps.Vibration.wLeftMotorSpeed == 0xFFFF);
    XINPUT_BATTERY_INFORMATION bi;
    CHECK(XInputGetBatteryInformation(0, BATTERY_DEVTYPE_GAMEPAD, &bi) == ERROR_SUCCESS && bi.BatteryType != BATTERY_TYPE_DISCONNECTED);
    CHECK(XInputGetBatteryInformation(0, BATTERY_DEVTYPE_HEADSET, &bi) == ERROR_SUCCESS && bi.BatteryType == BATTERY_TYPE_DISCONNECTED);

    XINPUT_VIBRATION vib = {0x1234, 0x5678};
    CHECK(XInputSetState(0, &vib) == ERROR_SUCCESS && g_low == 0x1234 && g_high == 0x5678);
    XInputEnable(FALSE);
    CHECK(g_low == 0 && g_high == 0);
    CHECK(XInputGetState(0, &st) == ERROR_SUCCESS && st.Gamepad.wButtons == 0 && st.Gamepad.sThumbLX == 0 && st.Gamepad.bLeftTrigger == 0);
    XInputEnable(TRUE);
    CHECK(g_low == 0x1234 && g_high == 0x5678);  // the last vibration comes back
    CHECK(XInputGetState(0, &st) == ERROR_SUCCESS && st.Gamepad.sThumbLX == 1234);
    CHECK(XInputGetState(1, &st) == ERROR_DEVICE_NOT_CONNECTED);

    SDL_Joystick* j2 = NULL;  // a second pad takes slot 1 and keeps it when the first one leaves
    SDL_JoystickID id2 = attachPad(&j2);
    CHECK(id2 != 0 && XInputGetState(1, &st) == ERROR_SUCCESS);
    SDL_CloseJoystick(j);
    SDL_DetachVirtualJoystick(id);
    CHECK(XInputGetState(0, &st) == ERROR_DEVICE_NOT_CONNECTED && XInputGetState(1, &st) == ERROR_SUCCESS);
    SDL_Joystick* j3 = NULL;  // a new pad fills the free slot 0
    SDL_JoystickID id3 = attachPad(&j3);
    CHECK(id3 != 0 && XInputGetState(0, &st) == ERROR_SUCCESS && XInputGetState(2, &st) == ERROR_DEVICE_NOT_CONNECTED);
    SDL_CloseJoystick(j2);
    SDL_DetachVirtualJoystick(id2);
    SDL_CloseJoystick(j3);
    SDL_DetachVirtualJoystick(id3);
    CHECK(XInputGetState(0, &st) == ERROR_DEVICE_NOT_CONNECTED && XInputGetState(1, &st) == ERROR_DEVICE_NOT_CONNECTED);
}

// ---------------------------------------------------------------- shlwapi
static void testShlwapi() {
    const char* p = "c:\\dir\\file.txt";
    CHECK(PathFindExtensionA(p) == p + 11);
    CHECK_STR(PathFindExtensionA("file.tar.gz"), ".gz");
    CHECK_STR(PathFindExtensionA(".hidden"), ".hidden");
    const char* noext[] = {"file", "c:\\dir.d\\file", "c:\\dir\\file.txt name", "dir/x.y/z", ""};
    for (const char* s : noext) CHECK(PathFindExtensionA(s) == s + strlen(s));
    CHECK(PathFindExtensionA(NULL) == NULL);
    CHECK(wcscmp(PathFindExtensionW(L"a\\b.c"), L".c") == 0);

    CHECK_STR(PathFindFileNameA(p), "file.txt");
    CHECK_STR(PathFindFileNameA("c:\\dir\\"), "dir\\");
    CHECK_STR(PathFindFileNameA("file"), "file");
    CHECK_STR(PathFindFileNameA("c:file"), "file");
    CHECK_STR(PathFindFileNameA("c:\\"), "c:\\");
    CHECK_STR(PathFindFileNameA("\\\\server\\share"), "share");
    CHECK_STR(PathFindFileNameA("/usr/lib/x.dylib"), "x.dylib");
    const char* dbcs = "dir\\\x95\x5c.txt";  // CP932: 0x95 0x5C is one character whose trail byte looks like '\'
    CHECK(PathFindFileNameA(dbcs) == dbcs + 4);
    CHECK(wcscmp(PathFindFileNameW(L"c:\\a\\b.txt"), L"b.txt") == 0);

    CHECK(PathIsUNCA("\\\\server\\share") && PathIsUNCA("\\\\server") && PathIsUNCA("\\\\?\\UNC\\server\\share"));
    CHECK(!PathIsUNCA("c:\\x") && !PathIsUNCA("\\x") && !PathIsUNCA("\\\\?\\c:\\x") && !PathIsUNCA("x") && !PathIsUNCA(NULL));
    CHECK(PathIsUNCW(L"\\\\s\\x") && !PathIsUNCW(L"c:\\"));

    char b[64];
    strcpy(b, "c:\\a\\b.txt"); PathRemoveExtensionA(b); CHECK_STR(b, "c:\\a\\b");
    strcpy(b, "c:\\a.b\\c"); PathRemoveExtensionA(b); CHECK_STR(b, "c:\\a.b\\c");
    WCHAR w[64];
    wcscpy(w, L"x.y.z"); PathRemoveExtensionW(w); CHECK(wcscmp(w, L"x.y") == 0);

    static const struct { const char* in; const char* out; BOOL r; } spec[] = {
        {"c:\\path1\\file.txt", "c:\\path1", TRUE}, {"c:\\file", "c:\\", TRUE}, {"c:\\", "c:\\", FALSE},
        {"\\file", "\\", TRUE}, {"file", "", TRUE}, {"", "", FALSE}, {"c:\\dir\\", "c:\\dir", TRUE},
        {"\\\\server\\share", "\\\\server", TRUE}, {"c:file", "c:", TRUE}, {"a/b/c", "a/b", TRUE},
        {"a\\\x95\x5c", "a", TRUE}};
    for (const auto& t : spec) {
        strcpy(b, t.in);
        BOOL r = PathRemoveFileSpecA(b);
        CHECK(r == t.r);
        CHECK_STR(b, t.out);
    }
    wcscpy(w, L"c:\\path1\\file.txt"); CHECK(PathRemoveFileSpecW(w) && wcscmp(w, L"c:\\path1") == 0);
    wcscpy(w, L"c:\\"); CHECK(!PathRemoveFileSpecW(w) && wcscmp(w, L"c:\\") == 0);

    static const struct { const char* in; const char* out; BOOL r; } root[] = {
        {"c:\\path1\\path2", "c:\\", TRUE}, {"c:\\", "c:\\", TRUE}, {"\\\\server\\share\\dir\\f", "\\\\server\\share", TRUE},
        {"\\\\server", "\\\\server", TRUE}, {"\\dir\\f", "\\", TRUE}, {"dir\\f", "", FALSE}, {"c:dir", "c:", FALSE}};
    for (const auto& t : root) {
        strcpy(b, t.in);
        BOOL r = PathStripToRootA(b);
        CHECK(r == t.r);
        CHECK_STR(b, t.out);
    }
    wcscpy(w, L"d:\\x\\y"); CHECK(PathStripToRootW(w) && wcscmp(w, L"d:\\") == 0);

    static const struct { LONGLONG v; const char* s; } kb[] = {
        {0, "0 KB"}, {1, "1 KB"}, {1024, "1 KB"}, {1025, "2 KB"}, {999 * 1024, "999 KB"}, {1000 * 1024, "1,000 KB"},
        {1048576, "1,024 KB"}, {123456789012LL, "120,563,271 KB"}, {-5, "0 KB"}};
    for (const auto& t : kb) CHECK_STR(StrFormatKBSizeA(t.v, b, sizeof b), t.s);
    CHECK(StrFormatKBSizeA(1048576, b, 8) == NULL && StrFormatKBSizeA(1048576, b, 9) == b);  // "1,024 KB" needs 9
    CHECK(StrFormatKBSizeW(1048576, w, 64) == w && wcscmp(w, L"1,024 KB") == 0);
}

// ---------------------------------------------------------------- shell32, CoTaskMem, file security
static void testShell() {
    SHELLEXECUTEINFOA sei = {};
    sei.cbSize = sizeof sei;
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = "open";
    sei.lpFile = "https://example.com/";
    sei.nShow = SW_SHOWNORMAL;
    sei.hProcess = (HANDLE)1;
    CHECK(ShellExecuteExA(&sei) && g_seOp == "open" && g_seFile == "https://example.com/" && (INT_PTR)sei.hInstApp == 33 && sei.hProcess == NULL);
    g_seResult = SE_ERR_NOASSOC;
    CHECK(!ShellExecuteExA(&sei) && GetLastError() == ERROR_NO_ASSOCIATION && (INT_PTR)sei.hInstApp == SE_ERR_NOASSOC);
    g_seResult = SE_ERR_FNF;
    CHECK(!ShellExecuteEx(&sei) && GetLastError() == ERROR_FILE_NOT_FOUND);
    sei.cbSize = 4;
    CHECK(!ShellExecuteExA(&sei) && GetLastError() == ERROR_INVALID_PARAMETER);
    g_seResult = 42;
    CHECK((INT_PTR)ShellExecuteW(NULL, L"open", L"https://example.com/w", NULL, NULL, SW_SHOW) == 42 && g_seFile == "https://example.com/w" && g_seOp == "open");
    CHECK((INT_PTR)ShellExecuteW(NULL, NULL, L"x.txt", NULL, NULL, SW_SHOW) == 42 && g_seOp == "(null)");

    // folders ($HOME is an empty scratch folder here)
    std::string appdata = home() + "/Library/Application Support", docs = home() + "/Documents";
    char got[MAX_PATH];
    WCHAR wgot[MAX_PATH];
    CHECK(SHGetFolderPathA(NULL, CSIDL_APPDATA, NULL, SHGFP_TYPE_CURRENT, got) == S_FALSE);  // not created yet
    CHECK_STR(got, win(appdata).c_str());
    CHECK(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, wgot) == E_FAIL);
    CHECK(SHGetFolderPath(NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, got) == S_OK);
    CHECK_STR(got, win(appdata).c_str());
    struct stat st;
    CHECK(stat(appdata.c_str(), &st) == 0 && S_ISDIR(st.st_mode));
    CHECK(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, wgot) == S_OK && wgot == wide(win(appdata)));
    CHECK(SHGetFolderPathA(NULL, CSIDL_PERSONAL | CSIDL_FLAG_DONT_VERIFY, NULL, 0, got) == S_OK);
    CHECK_STR(got, win(docs).c_str());
    CHECK(SHGetFolderPathA(NULL, CSIDL_PROFILE, NULL, 0, got) == S_OK);
    CHECK_STR(got, win(home()).c_str());
    CHECK(SHGetFolderPathA(NULL, CSIDL_COMMON_APPDATA, NULL, 0, got) == S_OK);
    CHECK_STR(got, "\\Users\\Shared");
    CHECK(SHGetFolderPathA(NULL, CSIDL_STARTUP, NULL, 0, got) == E_INVALIDARG && got[0] == 0);
    CHECK(SHGetFolderPathW(NULL, CSIDL_WINDOWS, NULL, 0, wgot) == E_INVALIDARG && wgot[0] == 0);

    PIDLIST_ABSOLUTE pidl = NULL;
    CHECK(SHGetSpecialFolderLocation(NULL, CSIDL_PERSONAL, &pidl) == S_OK && pidl != NULL);
    CHECK(SHGetPathFromIDListA(pidl, got));
    CHECK_STR(got, win(docs).c_str());
    CHECK(SHGetPathFromIDListW(pidl, wgot) && wgot == wide(win(docs)));
    CoTaskMemFree(pidl);
    CHECK(SHGetSpecialFolderLocation(NULL, CSIDL_DESKTOP, &pidl) == S_OK && SHGetPathFromIDList(pidl, got));
    CHECK_STR(got, win(home() + "/Desktop").c_str());
    ILFree(pidl);
    pidl = (PIDLIST_ABSOLUTE)1;
    CHECK(SHGetSpecialFolderLocation(NULL, CSIDL_STARTUP, &pidl) == E_INVALIDARG && pidl == NULL);
    CHECK(!SHGetPathFromIDListA(NULL, got) && got[0] == 0);

    std::string file = home() + "/f.txt";
    FILE* f = fopen(file.c_str(), "wb");
    if (f) fclose(f);
    SHFILEINFOA sfi;
    CHECK(SHGetFileInfoA(win(file).c_str(), 0, &sfi, sizeof sfi, SHGFI_DISPLAYNAME | SHGFI_TYPENAME) == 1);
    CHECK_STR(sfi.szDisplayName, "f.txt");
    CHECK_STR(sfi.szTypeName, "File");
    CHECK(SHGetFileInfo(win(home()).c_str(), 0, &sfi, sizeof sfi, SHGFI_TYPENAME) == 1);
    CHECK_STR(sfi.szTypeName, "File folder");
    CHECK(SHGetFileInfoA("\\nope\\x.txt", 0, &sfi, sizeof sfi, SHGFI_DISPLAYNAME) == 0);
    CHECK(SHGetFileInfoA("x.dat", FILE_ATTRIBUTE_NORMAL, &sfi, sizeof sfi, SHGFI_USEFILEATTRIBUTES | SHGFI_DISPLAYNAME) == 1);
    CHECK_STR(sfi.szDisplayName, "x.dat");
    CHECK(SHGetFileInfoA(win(file).c_str(), 0, &sfi, sizeof sfi, SHGFI_SYSICONINDEX | SHGFI_SMALLICON) == 0);
    CHECK(SHGetSpecialFolderLocation(NULL, CSIDL_PROFILE, &pidl) == S_OK);
    CHECK(SHGetFileInfoA((LPCSTR)pidl, 0, &sfi, sizeof sfi, SHGFI_PIDL | SHGFI_TYPENAME) == 1);
    CHECK_STR(sfi.szTypeName, "File folder");
    CoTaskMemFree(pidl);

    char drop[8] = "x";
    CHECK(DragQueryFileA(NULL, 0xFFFFFFFF, NULL, 0) == 0 && DragQueryFile(NULL, 0, drop, sizeof drop) == 0 && drop[0] == 0);
    DragFinish(NULL);
    CHECK(ExtractIconA(NULL, "game.exe", 0) == NULL);
    SHAddToRecentDocs(SHARD_PATH, "x.txt");
    APPBARDATA abd = {sizeof(abd)};
    CHECK(SHAppBarMessage(ABM_GETSTATE, &abd) == 0 && SHAppBarMessage(ABM_GETTASKBARPOS, &abd) == 0);
    IShellFolder* desk = (IShellFolder*)1;
    CHECK(SHGetDesktopFolder(&desk) == E_NOTIMPL && desk == NULL);

    void* m = CoTaskMemAlloc(16);
    CHECK(m != NULL);
    m = CoTaskMemRealloc(m, 64);
    CHECK(m != NULL);
    CoTaskMemFree(m);
    CoTaskMemFree(NULL);

    DWORD need = 7;
    SetLastError(0);
    CHECK(!GetFileSecurityA(win(file).c_str(), DACL_SECURITY_INFORMATION, NULL, 0, &need) && GetLastError() == ERROR_NOT_SUPPORTED);
    SetLastError(0);
    CHECK(!SetFileSecurity(win(file).c_str(), DACL_SECURITY_INFORMATION, NULL) && GetLastError() == ERROR_NOT_SUPPORTED);
}

// ---------------------------------------------------------------- UxTheme, OLEACC
static void testThemeAccessibility() {
    CHECK(OpenThemeData(NULL, L"BUTTON") == NULL && GetWindowTheme(NULL) == NULL && !IsAppThemed());
    RECT rc = {0, 0, 10, 10};
    SIZE sz;
    COLORREF c = 1;
    CHECK(DrawThemeBackground(NULL, NULL, 1, 1, &rc, NULL) == E_FAIL && DrawThemeParentBackground(NULL, NULL, &rc) == E_FAIL);
    CHECK(DrawThemeText(NULL, NULL, 1, 1, L"x", 1, 0, 0, &rc) == E_FAIL);
    CHECK(GetThemeColor(NULL, 1, 1, 0, &c) == E_FAIL && GetThemePartSize(NULL, NULL, 1, 1, &rc, TS_TRUE, &sz) == E_FAIL);
    CHECK(GetThemeSysColor(NULL, 15) == 0 && !IsThemeBackgroundPartiallyTransparent(NULL, 1, 1) && CloseThemeData(NULL) == E_FAIL);
    WCHAR a[8] = L"x", b[8] = L"y", s[8] = L"z";
    CHECK(GetCurrentThemeName(a, 8, b, 8, s, 8) == E_FAIL && !a[0] && !b[0] && !s[0]);

    void* p = (void*)1;
    CHECK(AccessibleObjectFromWindow(NULL, OBJID_CLIENT, GUID_NULL, &p) == E_NOTIMPL && p == NULL);
    p = (void*)1;
    CHECK(CreateStdAccessibleObject(NULL, OBJID_WINDOW, GUID_NULL, &p) == E_NOTIMPL && p == NULL);
    CHECK(LresultFromObject(GUID_NULL, 0, NULL) == 0 && WM_GETOBJECT == 0x003D);
}

// ---------------------------------------------------------------- registry
static const char kWeird[] = "we=ird[x]%\n";  // needs every escape of the file format
static std::string regFile() { return home() + "/Library/Application Support/sys_test/registry.ini"; }
static void testRegistryWrite() {
    HKEY k = NULL, k2 = NULL;
    DWORD disp = 0;
    CHECK(RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\DCTest\\Sub", 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &k, &disp) == ERROR_SUCCESS);
    CHECK(k != NULL && disp == REG_CREATED_NEW_KEY);
    CHECK(RegCreateKeyEx(HKEY_CURRENT_USER, "software\\dctest\\SUB", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k2, &disp) == ERROR_SUCCESS);
    CHECK(disp == REG_OPENED_EXISTING_KEY && k2 != NULL && k2 != k);
    RegCloseKey(k2);
    DWORD ten = 10, nine = 9;
    BYTE bin[3] = {1, 0, 0xff};
    CHECK(RegSetValueExA(k, "Name", 0, REG_SZ, (const BYTE*)"hello", 6) == ERROR_SUCCESS);
    CHECK(RegSetValueExA(k, "Count", 0, REG_DWORD, (const BYTE*)&nine, 4) == ERROR_SUCCESS);
    CHECK(RegSetValueExA(k, kWeird, 0, REG_BINARY, bin, 3) == ERROR_SUCCESS);
    CHECK(RegSetValueExA(k, NULL, 0, REG_SZ, (const BYTE*)"def", 4) == ERROR_SUCCESS);
    CHECK(RegSetValueExA(k, "COUNT", 0, REG_DWORD, (const BYTE*)&ten, 4) == ERROR_SUCCESS);  // replaces "Count"
    CHECK(RegSetValueExA(k, "Empty", 0, REG_SZ, NULL, 0) == ERROR_SUCCESS && RegSetValueExA(k, "Bad", 0, REG_SZ, NULL, 3) == ERROR_INVALID_PARAMETER);

    char buf[64];
    DWORD type = 0, cb = 0, d = 0;
    CHECK(RegQueryValueExA(k, "Name", NULL, &type, NULL, &cb) == ERROR_SUCCESS && type == REG_SZ && cb == 6);
    cb = 3;
    CHECK(RegQueryValueExA(k, "Name", NULL, NULL, (LPBYTE)buf, &cb) == ERROR_MORE_DATA && cb == 6);
    cb = sizeof buf;
    CHECK(RegQueryValueExA(k, "NAME", NULL, &type, (LPBYTE)buf, &cb) == ERROR_SUCCESS && cb == 6 && strcmp(buf, "hello") == 0);
    cb = 4;
    CHECK(RegQueryValueEx(k, "Count", NULL, &type, (LPBYTE)&d, &cb) == ERROR_SUCCESS && type == REG_DWORD && d == 10);
    CHECK(RegQueryValueExA(k, "Missing", NULL, NULL, NULL, &cb) == ERROR_FILE_NOT_FOUND);
    CHECK(RegQueryValueExA(k, "Name", NULL, NULL, (LPBYTE)buf, NULL) == ERROR_INVALID_PARAMETER);
    cb = 1;
    CHECK(RegQueryValueExA(k, "Empty", NULL, &type, (LPBYTE)buf, &cb) == ERROR_SUCCESS && cb == 0);

    const char* names[] = {"Name", "Count", kWeird, "", "Empty"};  // creation order
    for (DWORD i = 0; i < 5; i++) {
        char n[64];
        DWORD cn = sizeof n;
        type = 0;
        CHECK(RegEnumValueA(k, i, n, &cn, NULL, &type, NULL, NULL) == ERROR_SUCCESS && cn == strlen(names[i]));
        CHECK_STR(n, names[i]);
    }
    {
        char n[64];
        DWORD cn = 3;
        CHECK(RegEnumValueA(k, 0, n, &cn, NULL, NULL, NULL, NULL) == ERROR_MORE_DATA);  // "Name" + NUL needs 5
        cn = sizeof n;
        cb = sizeof buf;
        CHECK(RegEnumValue(k, 1, n, &cn, NULL, &type, (LPBYTE)&d, &cb) == ERROR_SUCCESS && type == REG_DWORD && cb == 4 && d == 10);
        cn = sizeof n;
        CHECK(RegEnumValueA(k, 5, n, &cn, NULL, NULL, NULL, NULL) == ERROR_NO_MORE_ITEMS);
    }

    HKEY parent = NULL;
    CHECK(RegOpenKeyExA(HKEY_CURRENT_USER, "SOFTWARE\\DCTEST", 0, KEY_READ, &parent) == ERROR_SUCCESS);
    CHECK(RegSetValueA(parent, "Other", REG_SZ, "x", 0) == ERROR_SUCCESS && RegSetValue(parent, "Other", REG_DWORD, "x", 0) == ERROR_INVALID_PARAMETER);
    LONG lcb = sizeof buf;
    CHECK(RegQueryValueA(parent, "Other", buf, &lcb) == ERROR_SUCCESS && lcb == 2 && strcmp(buf, "x") == 0);
    lcb = sizeof buf;
    CHECK(RegQueryValue(parent, NULL, buf, &lcb) == ERROR_SUCCESS && lcb == 1 && buf[0] == 0);  // no default value: ""
    lcb = 0;
    CHECK(RegQueryValueA(parent, "Other", NULL, &lcb) == ERROR_SUCCESS && lcb == 2);
    CHECK(RegQueryValueA(parent, "Nope", buf, &lcb) == ERROR_FILE_NOT_FOUND);
    char kn[64];
    CHECK(RegEnumKeyA(parent, 0, kn, sizeof kn) == ERROR_SUCCESS);
    CHECK_STR(kn, "Other");
    CHECK(RegEnumKey(parent, 1, kn, sizeof kn) == ERROR_SUCCESS);
    CHECK_STR(kn, "Sub");
    CHECK(RegEnumKeyA(parent, 2, kn, sizeof kn) == ERROR_NO_MORE_ITEMS);
    DWORD ck = 3;
    CHECK(RegEnumKeyExA(parent, 1, kn, &ck, NULL, NULL, NULL, NULL) == ERROR_MORE_DATA);
    ck = sizeof kn;
    char cls[8] = "q";
    DWORD ccls = sizeof cls;
    FILETIME ft = {1, 1};
    CHECK(RegEnumKeyExA(parent, 1, kn, &ck, NULL, cls, &ccls, &ft) == ERROR_SUCCESS && ck == 3 && cls[0] == 0 && ccls == 0 && ft.dwLowDateTime == 0);
    CHECK_STR(kn, "Sub");
    HKEY sw = NULL;
    CHECK(RegOpenKeyExA(HKEY_CURRENT_USER, "Software", 0, KEY_READ, &sw) == ERROR_SUCCESS);
    CHECK(RegEnumKeyA(sw, 0, kn, sizeof kn) == ERROR_SUCCESS && RegEnumKeyA(sw, 1, kn, sizeof kn) == ERROR_NO_MORE_ITEMS);
    CHECK_STR(kn, "DCTest");
    HKEY sub2 = NULL;
    CHECK(RegOpenKeyExA(sw, "\\DCTest\\\\Sub\\", 0, KEY_READ, &sub2) == ERROR_SUCCESS);  // empty components are ignored
    RegCloseKey(sub2);
    RegCloseKey(sw);
    RegCloseKey(parent);
    RegCloseKey(k);
    parent = (HKEY)1;
    CHECK(RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Nope", 0, KEY_READ, &parent) == ERROR_FILE_NOT_FOUND && parent == NULL);
    CHECK(RegCloseKey(parent) == ERROR_SUCCESS);
    CHECK(RegQueryValueExA((HKEY)0x7777, "x", NULL, NULL, NULL, &cb) == ERROR_INVALID_HANDLE);

    HKEY cpu = NULL;  // the sysctl key stays read-only
    CHECK(RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Hardware\\Description\\System\\CentralProcessor\\0", 0, KEY_READ, &cpu) == ERROR_SUCCESS);
    cb = sizeof buf;
    CHECK(RegQueryValueExA(cpu, "ProcessorNameString", NULL, &type, (LPBYTE)buf, &cb) == ERROR_SUCCESS && type == REG_SZ && cb == strlen(buf) + 1);
    CHECK(RegSetValueExA(cpu, "x", 0, REG_SZ, (const BYTE*)"y", 2) == ERROR_ACCESS_DENIED && RegDeleteValueA(cpu, "Identifier") == ERROR_ACCESS_DENIED);
    RegCloseKey(cpu);

    std::string ini = slurp(regFile());
    CHECK(ini.find("[HKEY_CURRENT_USER\\Software\\DCTest\\Sub]\n") != std::string::npos);
    CHECK(ini.find("\nwe%3Dird%5Bx%5D%25%0A=3:0100ff\n") != std::string::npos);
    CHECK(ini.find("\nName=1:68656c6c6f00\n") != std::string::npos && ini.find("\n=1:64656600\n") != std::string::npos);
}
static void testRegistryReopen() {  // a new process: everything below comes from the file
    HKEY k = NULL;
    char buf[64];
    DWORD type = 0, cb, d = 0;
    CHECK(RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\DCTest\\Sub", 0, KEY_ALL_ACCESS, &k) == ERROR_SUCCESS);
    cb = sizeof buf;
    CHECK(RegQueryValueExA(k, "Name", NULL, &type, (LPBYTE)buf, &cb) == ERROR_SUCCESS && type == REG_SZ && cb == 6 && strcmp(buf, "hello") == 0);
    cb = 4;
    CHECK(RegQueryValueExA(k, "count", NULL, &type, (LPBYTE)&d, &cb) == ERROR_SUCCESS && type == REG_DWORD && d == 10);
    BYTE bin[8];
    cb = sizeof bin;
    CHECK(RegQueryValueExA(k, kWeird, NULL, &type, bin, &cb) == ERROR_SUCCESS && type == REG_BINARY && cb == 3 && bin[0] == 1 && bin[1] == 0 && bin[2] == 0xff);
    cb = sizeof buf;
    CHECK(RegQueryValueExA(k, "", NULL, &type, (LPBYTE)buf, &cb) == ERROR_SUCCESS && strcmp(buf, "def") == 0);
    char n[64];
    DWORD cn = sizeof n;
    CHECK(RegEnumValueA(k, 2, n, &cn, NULL, NULL, NULL, NULL) == ERROR_SUCCESS);
    CHECK_STR(n, kWeird);
    LONG lcb = sizeof buf;
    CHECK(RegQueryValueA(HKEY_CURRENT_USER, "Software\\DCTest\\Other", buf, &lcb) == ERROR_SUCCESS && strcmp(buf, "x") == 0);

    CHECK(RegDeleteValueA(k, "Name") == ERROR_SUCCESS && RegDeleteValue(k, "Name") == ERROR_FILE_NOT_FOUND);
    cn = sizeof n;
    CHECK(RegEnumValueA(k, 0, n, &cn, NULL, NULL, NULL, NULL) == ERROR_SUCCESS);
    CHECK_STR(n, "Count");
    HKEY sw = NULL;
    CHECK(RegOpenKeyExA(HKEY_CURRENT_USER, "Software", 0, KEY_ALL_ACCESS, &sw) == ERROR_SUCCESS);
    CHECK(RegDeleteKeyA(sw, "DCTest") == ERROR_ACCESS_DENIED);  // still has sub keys
    CHECK(RegDeleteKeyA(sw, "DCTest\\Sub") == ERROR_SUCCESS);
    cb = sizeof buf;
    CHECK(RegQueryValueExA(k, "Count", NULL, NULL, (LPBYTE)buf, &cb) == ERROR_KEY_DELETED);
    CHECK(RegDeleteKey(sw, "DCTest\\Other") == ERROR_SUCCESS && RegDeleteKeyA(sw, "DCTest") == ERROR_SUCCESS);
    CHECK(RegDeleteKeyA(sw, "DCTest") == ERROR_FILE_NOT_FOUND && RegDeleteKeyA(HKEY_CURRENT_USER, "") == ERROR_ACCESS_DENIED);
    CHECK(RegDeleteKeyA(sw, NULL) == ERROR_INVALID_PARAMETER);
    RegCloseKey(k);
    RegCloseKey(sw);
    HKEY gone = NULL;
    CHECK(RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\DCTest", 0, KEY_READ, &gone) == ERROR_FILE_NOT_FOUND);
    std::string ini = slurp(regFile());
    CHECK(ini.find("DCTest") == std::string::npos && ini.find("[HKEY_CURRENT_USER\\Software]\n") != std::string::npos);
}

int main(int argc, char** argv) {
    std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "--modules") testModules();
    else if (mode == "--reopen") testRegistryReopen();
    else {
        testModules();
        testXInputNoPad();
        testXInputVirtual();
        testShlwapi();
        testShell();
        testThemeAccessibility();
        testRegistryWrite();
    }
    printf("sys_test %s: %d passed, %d failed\n", mode.empty() ? "(all)" : mode.c_str(), g_pass, g_fail);
    return g_fail ? 1 : 0;
}
