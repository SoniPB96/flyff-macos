// Kernel package: Windows paths, path-translating CRT wrappers, directories / attributes, module and
// current directory, private-profile (INI) files, DLL loading (only the built-in modules of ff_api_sys.h).
// Compiled with the game's flags (tools/cc.sh): `long` is int here, never write it.
#undef fopen
#include "ff_api_sys.h"  // built-in module table (sys package)

DWORD ff_win_error(int e);                                  // kernel_crt.cpp
DWORD ff_file_attributes(const struct stat& st, const char* leaf); // kernel_handles.cpp
extern "C" int _NSGetExecutablePath(char* buf, uint32_t* size); // <mach-o/dyld.h>

// ================================================================= paths
char* ff_path(const char* win, char* out, size_t n) {
    if (!n) return out;
    size_t o = 0;
    if (win) {
        if (isalpha((unsigned char)win[0]) && win[1] == ':') win += 2; // drop "C:"
        for (; *win && o + 1 < n; win++) out[o++] = *win == '\\' ? '/' : *win;
    }
    out[o] = 0;
    return out;
}
char* ff_winpath(const char* posix, char* out, size_t n) {
    if (!n) return out;
    size_t o = 0;
    for (; posix && *posix && o + 1 < n; posix++) out[o++] = *posix == '/' ? '\\' : *posix;
    out[o] = 0;
    return out;
}
struct WinPath { // a translated copy on the stack
    char p[1024];
    explicit WinPath(const char* w) { ff_path(w, p, sizeof p); }
    operator const char*() const { return p; }
};

FILE* ff_fopen(const char* name, const char* mode) {
    char m[16];
    size_t o = 0;
    for (const char* s = mode ? mode : "r"; *s && o + 1 < sizeof m; s++)
        if (strchr("rwa+bx", *s)) m[o++] = *s; // drop MSVC's t, c, n, S, R, T, D, N
    m[o] = 0;
    return fopen(WinPath(name), m);
}
int ff_access(const char* name, int mode) { return access(WinPath(name), mode & 6); }
int _mkdir(const char* path) { return mkdir(WinPath(path), 0777); }
int _rmdir(const char* path) { return rmdir(WinPath(path)); }

// Copies with the Win32 contract: returns the length without the terminator when it fits, otherwise
// the size needed including it.
static DWORD putStr(const char* s, char* buf, DWORD n) {
    DWORD len = (DWORD)strlen(s);
    if (!buf || len >= n) return len + 1;
    memcpy(buf, s, len + 1);
    return len;
}

DWORD GetCurrentDirectory(DWORD n, char* buf) {
    char cwd[1024], w[1024];
    if (!getcwd(cwd, sizeof cwd)) { SetLastError(ff_win_error(errno)); return 0; }
    return putStr(ff_winpath(cwd, w, sizeof w), buf, n);
}
BOOL SetCurrentDirectory(const char* path) {
    if (chdir(WinPath(path))) { SetLastError(ff_win_error(errno)); return FALSE; }
    return TRUE;
}

// Absolute, normalised Windows form of `name` (relative to the current directory).
static std::string fullWin(const char* name) {
    std::string in(name ? name : "");
    if (in.size() >= 2 && isalpha((unsigned char)in[0]) && in[1] == ':') in.erase(0, 2);
    for (char& c : in) if (c == '/') c = '\\';
    if (in.empty() || in[0] != '\\') {
        char cwd[1024];
        GetCurrentDirectory(sizeof cwd, cwd);
        in = std::string(cwd) + "\\" + in;
    }
    std::vector<std::string> parts;
    size_t i = 0;
    while (i <= in.size()) {
        size_t j = in.find('\\', i);
        if (j == std::string::npos) j = in.size();
        std::string c = in.substr(i, j - i);
        if (c == "..") { if (!parts.empty()) parts.pop_back(); }
        else if (!c.empty() && c != ".") parts.push_back(c);
        i = j + 1;
    }
    std::string out;
    for (auto& c : parts) out += "\\" + c;
    if (out.empty() || (!in.empty() && in.back() == '\\')) out += "\\";
    return out;
}
DWORD GetFullPathName(const char* name, DWORD n, char* buf, char** filePart) {
    if (!name || !*name) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    std::string f = fullWin(name);
    DWORD r = putStr(f.c_str(), buf, n);
    if (filePart && buf && r < n) {
        char* s = strrchr(buf, '\\');
        *filePart = (s && s[1]) ? s + 1 : NULL;
    }
    return r;
}
char* _fullpath(char* abs, const char* rel, size_t max) {
    std::string f = fullWin(rel && *rel ? rel : ".");
    if (!abs) return strdup(f.c_str());
    if (f.size() >= max) { errno = ERANGE; return NULL; }
    memcpy(abs, f.c_str(), f.size() + 1);
    return abs;
}

// GetModuleFileName returns the executable's real path in Windows form ("\Users\me\FlyFF\Neuz"):
// the game cuts it at strrchr(p, '\\') to find its folder, and the result maps back through ff_path().
static char g_exeModule; // the HMODULE/HINSTANCE of the executable
static const FF_BUILTIN_MODULE* findBuiltin(const char* name);
HMODULE GetModuleHandle(const char* name) {
    if (!name) return (HMODULE)&g_exeModule;
    const FF_BUILTIN_MODULE* m = findBuiltin(name); // built-in modules count as always loaded
    if (!m) SetLastError(ERROR_MOD_NOT_FOUND);
    return (HMODULE)m;
}
DWORD GetModuleFileName(HMODULE mod, char* buf, DWORD n) {
    if (mod && mod != (HMODULE)&g_exeModule) { SetLastError(ERROR_MOD_NOT_FOUND); return 0; }
    char raw[1024], real[1024], w[1024];
    uint32_t sz = sizeof raw;
    if (_NSGetExecutablePath(raw, &sz) != 0) raw[0] = 0;
    const char* p = realpath(raw, real) ? real : raw;
    // FF_MODULE_DIR (app_main.cpp sets it to the data folder): report "<dir>\Neuz.exe", so a client that does
    // SetCurrentDirectory(<module folder>) early in WinMain (DC's crash handler) stays in its data folder.
    const char* dir = getenv("FF_MODULE_DIR");
    if (dir && *dir) {
        int k = (int)strlen(dir);
        while (k > 0 && (dir[k - 1] == '/' || dir[k - 1] == '\\')) k--;
        snprintf(raw, sizeof raw, "%.*s/Neuz.exe", k, dir);
        p = raw;
    }
    ff_winpath(p, w, sizeof w);
    DWORD len = (DWORD)strlen(w);
    if (!buf || !n) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    if (len >= n) { memcpy(buf, w, n - 1); buf[n - 1] = 0; SetLastError(ERROR_INSUFFICIENT_BUFFER); return n; }
    memcpy(buf, w, len + 1);
    SetLastError(0);
    return len;
}
DWORD GetTempPath(DWORD n, char* buf) {
    const char* t = getenv("TMPDIR");
    std::string s = t && *t ? t : "/tmp/";
    if (s.back() != '/') s += '/';
    char w[1024];
    return putStr(ff_winpath(s.c_str(), w, sizeof w), buf, n);
}
UINT GetWindowsDirectory(char* buf, UINT n) { return putStr("C:\\Windows", buf, n); }
UINT GetSystemDirectory(char* buf, UINT n) { return putStr("C:\\Windows\\system32", buf, n); }

void _splitpath(const char* path, char* drive, char* dir, char* fname, char* ext) {
    const char* p = path ? path : "";
    if (drive) { drive[0] = 0; }
    if (isalpha((unsigned char)p[0]) && p[1] == ':') { if (drive) { drive[0] = p[0]; drive[1] = ':'; drive[2] = 0; } p += 2; }
    const char* slash = NULL;
    for (const char* s = p; *s; s++) if (*s == '\\' || *s == '/') slash = s;
    const char* base = slash ? slash + 1 : p;
    if (dir) { size_t k = (size_t)(base - p); if (k >= _MAX_DIR) k = _MAX_DIR - 1; memcpy(dir, p, k); dir[k] = 0; }
    const char* dot = strrchr(base, '.');
    if (!dot) dot = base + strlen(base);
    if (fname) { size_t k = (size_t)(dot - base); if (k >= _MAX_FNAME) k = _MAX_FNAME - 1; memcpy(fname, base, k); fname[k] = 0; }
    if (ext) { size_t k = strlen(dot); if (k >= _MAX_EXT) k = _MAX_EXT - 1; memcpy(ext, dot, k); ext[k] = 0; }
}
void _makepath(char* path, const char* drive, const char* dir, const char* fname, const char* ext) {
    std::string s;
    if (drive && *drive) { s += drive[0]; s += ':'; }
    if (dir && *dir) { s += dir; if (s.back() != '\\' && s.back() != '/') s += '\\'; }
    if (fname) s += fname;
    if (ext && *ext) { if (*ext != '.') s += '.'; s += ext; }
    strcpy(path, s.c_str());
}

// ================================================================= files and directories by name
DWORD GetFileAttributes(const char* name) {
    WinPath p(name);
    struct stat st;
    if (stat(p, &st)) { SetLastError(ff_win_error(errno)); return INVALID_FILE_ATTRIBUTES; }
    const char* leaf = strrchr(p.p, '/');
    return ff_file_attributes(st, leaf ? leaf + 1 : p.p);
}
BOOL SetFileAttributes(const char* name, DWORD attr) {
    WinPath p(name);
    struct stat st;
    if (stat(p, &st)) { SetLastError(ff_win_error(errno)); return FALSE; }
    mode_t m = (attr & FILE_ATTRIBUTE_READONLY) ? (st.st_mode & ~(mode_t)0222) : (st.st_mode | S_IWUSR);
    if (chmod(p, m & 07777)) { SetLastError(ff_win_error(errno)); return FALSE; }
    return TRUE;
}
BOOL DeleteFile(const char* name) {
    WinPath p(name);
    struct stat st;
    if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    if (unlink(p)) { SetLastError(ff_win_error(errno)); return FALSE; }
    return TRUE;
}
BOOL CopyFile(const char* from, const char* to, BOOL failIfExists) {
    WinPath a(from), b(to);
    int in = open(a, O_RDONLY | O_CLOEXEC);
    if (in < 0) { SetLastError(ff_win_error(errno)); return FALSE; }
    struct stat st;
    fstat(in, &st);
    int out = open(b, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | (failIfExists ? O_EXCL : 0), st.st_mode & 0777);
    if (out < 0) { SetLastError(errno == EEXIST ? ERROR_FILE_EXISTS : ff_win_error(errno)); close(in); return FALSE; }
    char buf[65536];
    ssize_t k;
    BOOL ok = TRUE;
    while ((k = read(in, buf, sizeof buf)) > 0)
        if (write(out, buf, (size_t)k) != k) { ok = FALSE; SetLastError(ff_win_error(errno)); break; }
    if (k < 0) { ok = FALSE; SetLastError(ff_win_error(errno)); }
    close(in);
    close(out);
    return ok;
}
BOOL MoveFile(const char* from, const char* to) {
    WinPath a(from), b(to);
    if (access(b, F_OK) == 0 && strcasecmp(a, b) != 0) { SetLastError(ERROR_ALREADY_EXISTS); return FALSE; }
    if (rename(a, b)) { SetLastError(ff_win_error(errno)); return FALSE; }
    return TRUE;
}
BOOL CreateDirectory(const char* path, SECURITY_ATTRIBUTES*) {
    if (mkdir(WinPath(path), 0777)) { SetLastError(ff_win_error(errno)); return FALSE; }
    return TRUE;
}
BOOL RemoveDirectory(const char* path) {
    if (rmdir(WinPath(path))) { SetLastError(ff_win_error(errno)); return FALSE; }
    return TRUE;
}

// ================================================================= DLLs: only the port's built-in modules
// No Windows DLL can be loaded. The modules the port implements itself (table: sys_win32.cpp, see
// ff_api_sys.h) resolve to a fake HMODULE = the address of their table entry. Without the sys package
// linked (kernel test) this weak default applies: no modules, every load fails as before.
__attribute__((weak)) const FF_BUILTIN_MODULE* ff_builtin_modules() {
    static const FF_BUILTIN_MODULE none[1] = {};
    return none;
}
// "C:\Windows\System32\XInput1_4.DLL", "xinput1_4" and "xinput1_4.dll" all name xinput1_4 ("name." = no extension).
static const FF_BUILTIN_MODULE* findBuiltin(const char* name) {
    if (!name) return NULL;
    const char* base = name;
    for (const char* p = name; *p; p++) if (*p == '\\' || *p == '/' || *p == ':') base = p + 1;
    size_t n = strlen(base);
    if (n > 4 && strcasecmp(base + n - 4, ".dll") == 0) n -= 4;
    else if (n && base[n - 1] == '.') n--;
    for (const FF_BUILTIN_MODULE* m = ff_builtin_modules(); m->name; m++)
        if (strlen(m->name) == n && strncasecmp(base, m->name, n) == 0) return m;
    return NULL;
}
static bool isBuiltin(HMODULE h) {
    for (const FF_BUILTIN_MODULE* m = ff_builtin_modules(); m->name; m++) if ((HMODULE)m == h) return true;
    return false;
}
HMODULE LoadLibrary(const char* name) {
    const FF_BUILTIN_MODULE* m = findBuiltin(name);
    if (!m) SetLastError(ERROR_MOD_NOT_FOUND);
    return (HMODULE)m;
}
BOOL FreeLibrary(HMODULE h) {
    if (h == (HMODULE)&g_exeModule || isBuiltin(h)) return TRUE; // never unloaded
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}
void* GetProcAddress(HMODULE h, const char* name) {
    if (isBuiltin(h) && !IS_INTRESOURCE(name)) // by name only, case-sensitive like Windows
        for (const FF_BUILTIN_EXPORT* e = ((const FF_BUILTIN_MODULE*)h)->exports; e->name; e++)
            if (strcmp(e->name, name) == 0) return e->proc;
    SetLastError(ERROR_PROC_NOT_FOUND);
    return NULL;
}

// ================================================================= private-profile (INI) files
// Windows semantics: case-insensitive sections and keys, values trimmed and unquoted, default used
// when the key is missing. A bare file name is taken relative to the current directory (Windows would
// look in %WINDIR%; the client never relies on that).
static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
static bool readLines(const char* file, std::vector<std::string>& lines, std::string& eol) {
    lines.clear();
    eol = "\r\n";
    FILE* f = fopen(WinPath(file), "rb");
    if (!f) return false;
    std::string all;
    char buf[4096];
    size_t k;
    while ((k = fread(buf, 1, sizeof buf, f)) > 0) all.append(buf, k);
    fclose(f);
    size_t nl = all.find('\n');
    if (nl != std::string::npos && (nl == 0 || all[nl - 1] != '\r')) eol = "\n";
    size_t i = 0;
    while (i < all.size()) {
        size_t j = all.find('\n', i);
        if (j == std::string::npos) j = all.size();
        std::string line = all.substr(i, j - i);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
        i = j + 1;
    }
    return true;
}
static bool sectionName(const std::string& line, std::string& name) {
    std::string t = trim(line);
    if (t.size() < 2 || t[0] != '[') return false;
    size_t e = t.find(']');
    name = trim(t.substr(1, (e == std::string::npos ? t.size() : e) - 1));
    return true;
}
static bool keyValue(const std::string& line, std::string& key, std::string& value) {
    std::string t = trim(line);
    if (t.empty() || t[0] == ';' || t[0] == '[') return false;
    size_t eq = t.find('=');
    if (eq == std::string::npos) return false;
    key = trim(t.substr(0, eq));
    value = trim(t.substr(eq + 1));
    if (value.size() >= 2 && (value[0] == '"' || value[0] == '\'') && value.back() == value[0]) value = value.substr(1, value.size() - 2);
    return true;
}
// [first, last) line indices of the section's body; first == -1 if the section is missing.
static void findSection(const std::vector<std::string>& lines, const char* app, int& head, int& last) {
    head = -1; last = -1;
    std::string n;
    for (int i = 0; i < (int)lines.size(); i++) {
        if (!sectionName(lines[(size_t)i], n)) continue;
        if (head >= 0) { last = i; return; }
        if (strcasecmp(n.c_str(), app) == 0) head = i;
    }
    if (head >= 0) last = (int)lines.size();
}
static DWORD putMulti(const std::vector<std::string>& v, char* out, DWORD n) {
    if (n < 2) { if (n) out[0] = 0; return 0; }
    std::string all;
    for (auto& s : v) { all += s; all += '\0'; }
    if (all.size() + 1 > n) { memcpy(out, all.data(), n - 2); out[n - 2] = out[n - 1] = 0; return n - 2; } // truncated
    memcpy(out, all.data(), all.size());
    out[all.size()] = 0;
    return (DWORD)all.size();
}
static bool profileLookup(const char* app, const char* key, const char* file, std::string& value) {
    std::vector<std::string> lines;
    std::string eol, k, v;
    if (!readLines(file, lines, eol)) return false;
    int head, last;
    findSection(lines, app, head, last);
    for (int i = head + 1; head >= 0 && i < last; i++)
        if (keyValue(lines[(size_t)i], k, v) && strcasecmp(k.c_str(), key) == 0) { value = v; return true; }
    return false;
}
DWORD GetPrivateProfileString(const char* app, const char* key, const char* def, char* out, DWORD n, const char* file) {
    if (!out || !n) return 0;
    if (!app || !key) { // list section names / key names
        std::vector<std::string> lines, names;
        std::string eol, s, k, v;
        readLines(file, lines, eol);
        if (!app) { for (auto& l : lines) if (sectionName(l, s)) names.push_back(s); }
        else {
            int head, last;
            findSection(lines, app, head, last);
            for (int i = head + 1; head >= 0 && i < last; i++) if (keyValue(lines[(size_t)i], k, v)) names.push_back(k);
        }
        return putMulti(names, out, n);
    }
    std::string v;
    if (!profileLookup(app, key, file, v)) {
        v = def ? def : "";
        while (!v.empty() && v.back() == ' ') v.pop_back();
    }
    size_t len = v.size();
    if (len >= n) len = n - 1;
    memcpy(out, v.data(), len);
    out[len] = 0;
    return (DWORD)len;
}
UINT GetPrivateProfileInt(const char* app, const char* key, int def, const char* file) {
    std::string v;
    if (!app || !key || !profileLookup(app, key, file, v)) return (UINT)def;
    return (UINT)strtol(v.c_str(), NULL, 10);
}
BOOL WritePrivateProfileString(const char* app, const char* key, const char* value, const char* file) {
    if (!app || !file) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    std::vector<std::string> lines;
    std::string eol, k, v;
    readLines(file, lines, eol);
    if (!lines.empty() && lines.back().empty()) lines.pop_back(); // final newline
    int head, last;
    findSection(lines, app, head, last);
    if (!key) { // delete the whole section
        if (head >= 0) lines.erase(lines.begin() + head, lines.begin() + last);
    } else {
        int at = -1;
        for (int i = head + 1; head >= 0 && i < last; i++)
            if (keyValue(lines[(size_t)i], k, v) && strcasecmp(k.c_str(), key) == 0) { at = i; break; }
        if (!value) { if (at >= 0) lines.erase(lines.begin() + at); }
        else if (at >= 0) lines[(size_t)at] = std::string(key) + "=" + value;
        else if (head >= 0) {
            int ins = last;
            while (ins > head + 1 && trim(lines[(size_t)ins - 1]).empty()) ins--; // after the section's last entry
            lines.insert(lines.begin() + ins, std::string(key) + "=" + value);
        } else {
            lines.push_back("[" + std::string(app) + "]");
            lines.push_back(std::string(key) + "=" + value);
        }
    }
    FILE* f = fopen(WinPath(file), "wb");
    if (!f) { SetLastError(ff_win_error(errno)); return FALSE; }
    for (auto& l : lines) { fputs(l.c_str(), f); fputs(eol.c_str(), f); }
    fclose(f);
    return TRUE;
}
