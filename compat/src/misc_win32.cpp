// Registry, version-info and wincrypt MD5 for the client (declarations: compat/ff_api_misc.h, compat/ff_api_sys.h).
//
// Registry: a per-user store (the DC client writes settings), kept in memory and rewritten after every change to
//   ~/Library/Application Support/<process name>/registry.ini
//     [HKEY_CURRENT_USER\Software\Foo]     one section per key, empty keys included
//     Name=1:68656c6c6f00                  value name = type (decimal) : data as hex; an empty name is the default value
//   Key paths and value names escape % = [ ] and control characters as %XX. Names compare case-insensitively.
// Keys the base client reads (it never writes - DXUtil_Write*RegKey have no caller):
//   HKLM\Hardware\Description\System\CentralProcessor\0  ProcessorNameString, Identifier  (xUtil.cpp GetCPUInfo,
//        only logged into the crash notes)                 -> read-only, sysctl machdep.cpu.brand_string
//   HKLM\Software\Microsoft\DirectX SDK  DX9SDK Samples Path   (dxutil.cpp media path)  -> not found
//   HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\IEXPLORE.EXE  Path (WndTitle.cpp, French "About"
//        button launches IE)                               -> not found: the button does nothing
//   HKCU\software\microsoft\windows\currentversion\MSTCIPH|TINTLGNT  Keyboard Mapping (Chinese IME) -> not found
// This file is also linked without the kernel objects (tests/run_sound_test.sh): no fopen/printf/SetLastError here.
#include <CommonCrypto/CommonDigest.h>  // no `long` in it, safe after the prefix
#include "ff_api_sys.h"

extern "C" int sysctlbyname(const char* name, void* oldp, size_t* oldlenp, void* newp, size_t newlen);

namespace {
struct NoCase {
    bool operator()(const std::string& a, const std::string& b) const { return strcasecmp(a.c_str(), b.c_str()) < 0; }
};
struct RegValue { std::string name; DWORD type; std::string data; };
typedef std::vector<RegValue> RegValues;          // creation order, like Windows' enumeration
std::map<std::string, RegValues, NoCase> s_keys;  // "HKEY_CURRENT_USER\Software\Foo" -> values (roots are implicit)
std::map<HKEY, std::string> s_open;               // open handles -> key path
uintptr_t s_nextHandle = 0x1000;
bool s_loaded = false;
pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
void load();
struct Lock {  // every public function takes it; loads the file on first use
    Lock() { pthread_mutex_lock(&s_lock); if (!s_loaded) load(); }
    ~Lock() { pthread_mutex_unlock(&s_lock); }
};
char s_cpuKey;  // the read-only sysctl key
const char kCpuPath[] = "HKEY_LOCAL_MACHINE\\Hardware\\Description\\System\\CentralProcessor\\0";

std::string regFile() {
    const char* home = getenv("HOME");
    if (!home || !*home) return std::string();  // no persistence
    return std::string(home) + "/Library/Application Support/" + getprogname() + "/registry.ini";
}
int hexval(char c) {
    c = (char)tolower((unsigned char)c);
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}
std::string esc(const std::string& s) {
    static const char hex[] = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : s) {
        if (c == '%' || c == '=' || c == '[' || c == ']' || c < 0x20) { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
        else o += (char)c;
    }
    return o;
}
std::string unesc(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        int h, l;
        if (s[i] == '%' && i + 2 < s.size() && (h = hexval(s[i + 1])) >= 0 && (l = hexval(s[i + 2])) >= 0) { o += (char)(h * 16 + l); i += 2; }
        else o += s[i];
    }
    return o;
}
void load() {
    s_loaded = true;
    std::string file = regFile(), all;
    int fd = file.empty() ? -1 : open(file.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    char buf[65536];
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0) all.append(buf, (size_t)n);
    close(fd);
    RegValues* cur = NULL;
    for (size_t i = 0; i < all.size();) {
        size_t e = all.find('\n', i);
        if (e == std::string::npos) e = all.size();
        std::string line = all.substr(i, e - i);
        i = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == ';') continue;
        if (line[0] == '[') {
            size_t r = line.rfind(']');
            cur = r == std::string::npos ? NULL : &s_keys[unesc(line.substr(1, r - 1))];
            continue;
        }
        size_t eq = line.find('='), colon = eq == std::string::npos ? eq : line.find(':', eq);
        if (!cur || colon == std::string::npos) continue;
        RegValue v = {unesc(line.substr(0, eq)), (DWORD)strtoul(line.c_str() + eq + 1, NULL, 10), std::string()};
        for (size_t j = colon + 1; j + 1 < line.size() && hexval(line[j]) >= 0 && hexval(line[j + 1]) >= 0; j += 2)
            v.data += (char)(hexval(line[j]) * 16 + hexval(line[j + 1]));
        cur->push_back(v);
    }
}
// ponytail: the whole file is rewritten on every change - fine for a few settings; batch if a caller ever writes in a loop.
void save() {
    std::string file = regFile();
    if (file.empty()) return;
    static const char hex[] = "0123456789abcdef";
    std::string out = "; registry of the FlyFF client (macport compat/src/misc_win32.cpp)\n";
    for (const auto& k : s_keys) {
        out += "[" + esc(k.first) + "]\n";
        for (const RegValue& v : k.second) {
            out += esc(v.name) + "=" + std::to_string(v.type) + ":";
            for (unsigned char c : v.data) { out += hex[c >> 4]; out += hex[c & 15]; }
            out += "\n";
        }
    }
    for (size_t i = 1; i < file.size(); i++)  // mkdir -p
        if (file[i] == '/') mkdir(file.substr(0, i).c_str(), 0755);
    std::string tmp = file + ".tmp";
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    bool ok = fd >= 0 && write(fd, out.data(), out.size()) == (ssize_t)out.size();
    if (fd >= 0 && close(fd) != 0) ok = false;
    if (ok && rename(tmp.c_str(), file.c_str()) == 0) return;
    unlink(tmp.c_str());
    static const char msg[] = "[registry] cannot write ~/Library/Application Support/.../registry.ini; changes stay in memory\n";
    write(2, msg, sizeof(msg) - 1);
}

const char* rootName(HKEY k) {
    switch ((uintptr_t)k) {
    case 0x80000000: return "HKEY_CLASSES_ROOT";
    case 0x80000001: return "HKEY_CURRENT_USER";
    case 0x80000002: return "HKEY_LOCAL_MACHINE";
    case 0x80000003: return "HKEY_USERS";
    case 0x80000005: return "HKEY_CURRENT_CONFIG";
    default: return NULL;
    }
}
bool isRoot(const std::string& p) { return p.find('\\') == std::string::npos; }
bool exists(const std::string& p) { return isRoot(p) || s_keys.count(p) != 0; }
// key handle + relative sub key -> key path; empty components (leading, trailing, doubled '\') are skipped
LONG resolve(HKEY key, LPCSTR sub, std::string& path) {
    if (const char* r = rootName(key)) path = r;
    else if (key == (HKEY)&s_cpuKey) path = kCpuPath;
    else {
        auto it = s_open.find(key);
        if (it == s_open.end()) return ERROR_INVALID_HANDLE;
        if (!exists(it->second)) return ERROR_KEY_DELETED;
        path = it->second;
    }
    for (const char* p = sub; p && *p;) {
        const char* e = strchr(p, '\\');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n) path.append("\\").append(p, n);
        p += n + (e ? 1 : 0);
    }
    return ERROR_SUCCESS;
}
HKEY newHandle(const std::string& path) {
    HKEY h = (HKEY)(s_nextHandle += 4);  // small numbers: survive the game's 32-bit fields like Windows handles
    s_open[h] = path;
    return h;
}
// index-th direct sub key of path (keys under a prefix are contiguous in the case-insensitive order)
bool child(const std::string& path, DWORD index, std::string& leaf) {
    std::string pre = path + "\\";
    for (auto it = s_keys.lower_bound(pre); it != s_keys.end() && strncasecmp(it->first.c_str(), pre.c_str(), pre.size()) == 0; ++it) {
        const char* l = it->first.c_str() + pre.size();
        if (!strchr(l, '\\') && index-- == 0) { leaf = l; return true; }
    }
    return false;
}
RegValue* findValue(RegValues& vs, LPCSTR name) {
    for (RegValue& v : vs) if (strcasecmp(v.name.c_str(), name ? name : "") == 0) return &v;
    return NULL;
}
LONG copyOut(const void* src, DWORD n, DWORD t, LPDWORD type, LPBYTE data, LPDWORD cb) {
    if (data && !cb) return ERROR_INVALID_PARAMETER;
    if (type) *type = t;
    if (!data) { if (cb) *cb = n; return ERROR_SUCCESS; }
    if (*cb < n) { *cb = n; return ERROR_MORE_DATA; }
    memcpy(data, src, n);
    *cb = n;
    return ERROR_SUCCESS;
}
bool isCpuPath(HKEY key, LPCSTR sub) {
    if (key != HKEY_LOCAL_MACHINE || !sub) return false;
    const char* b = "hardware\\description\\system\\centralprocessor\\0";
    for (const char* a = sub; ; a++, b++) {
        char x = *a == '/' ? '\\' : (char)tolower((unsigned char)*a), y = *b;
        if (x != y) return false;
        if (!x) return true;
    }
}
} // namespace
#define CPU_KEY ((HKEY)&s_cpuKey)

LONG RegOpenKeyEx(HKEY key, LPCSTR subKey, DWORD, REGSAM, PHKEY result) {
    if (!result) return ERROR_INVALID_PARAMETER;
    *result = NULL;
    if (isCpuPath(key, subKey)) { *result = CPU_KEY; return ERROR_SUCCESS; }
    Lock l;
    std::string p;
    LONG e = resolve(key, subKey, p);
    if (e) return e;
    if (!exists(p)) return ERROR_FILE_NOT_FOUND;
    *result = newHandle(p);
    return ERROR_SUCCESS;
}

LSTATUS RegCreateKeyExA(HKEY key, LPCSTR subKey, DWORD, LPSTR, DWORD, REGSAM, const LPSECURITY_ATTRIBUTES, PHKEY result,
                        LPDWORD disposition) {
    if (!result) return ERROR_INVALID_PARAMETER;
    *result = NULL;
    bool created = false;
    if (isCpuPath(key, subKey)) *result = CPU_KEY;
    else {
        Lock l;
        std::string p;
        LONG e = resolve(key, subKey, p);
        if (e) return e;
        if ((created = !exists(p))) {  // with every missing parent
            size_t i = p.find('\\');
            while ((i = p.find('\\', i + 1)) != std::string::npos) s_keys[p.substr(0, i)];
            s_keys[p];
            save();
        }
        *result = newHandle(p);
    }
    if (disposition) *disposition = created ? REG_CREATED_NEW_KEY : REG_OPENED_EXISTING_KEY;
    return ERROR_SUCCESS;
}

LONG RegQueryValueEx(HKEY key, LPCSTR name, LPDWORD, LPDWORD type, LPBYTE data, LPDWORD cbData) {
    if (key == CPU_KEY) {
        if (!name || (strcasecmp(name, "ProcessorNameString") != 0 && strcasecmp(name, "Identifier") != 0)) return ERROR_FILE_NOT_FOUND;
        char cpu[256] = "";
        size_t n = sizeof(cpu) - 1;
        if (sysctlbyname("machdep.cpu.brand_string", cpu, &n, NULL, 0) != 0 || !cpu[0]) strcpy(cpu, "Apple");
        return copyOut(cpu, (DWORD)strlen(cpu) + 1, REG_SZ, type, data, cbData);
    }
    Lock l;
    std::string p;
    LONG e = resolve(key, NULL, p);
    if (e) return e;
    auto it = s_keys.find(p);
    RegValue* v = it == s_keys.end() ? NULL : findValue(it->second, name);
    if (!v) return ERROR_FILE_NOT_FOUND;
    return copyOut(v->data.data(), (DWORD)v->data.size(), v->type, type, data, cbData);
}

LONG RegSetValueEx(HKEY key, LPCSTR name, DWORD, DWORD type, const BYTE* data, DWORD cbData) {
    if (key == CPU_KEY) return ERROR_ACCESS_DENIED;
    if (!data && cbData) return ERROR_INVALID_PARAMETER;
    Lock l;
    std::string p;
    LONG e = resolve(key, NULL, p);
    if (e) return e;
    RegValues& vs = s_keys[p];  // a root gets its entry with its first value
    RegValue* v = findValue(vs, name);
    if (!v) { vs.push_back(RegValue{name ? name : "", type, std::string()}); v = &vs.back(); }
    v->type = type;
    v->data = cbData ? std::string((const char*)data, cbData) : std::string();
    save();
    return ERROR_SUCCESS;
}

LSTATUS RegSetValueA(HKEY key, LPCSTR subKey, DWORD type, LPCSTR data, DWORD) {
    if (type != REG_SZ || !data) return ERROR_INVALID_PARAMETER;
    HKEY h;
    LONG e = RegCreateKeyExA(key, subKey, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, NULL, &h, NULL);
    if (e) return e;
    e = RegSetValueEx(h, NULL, 0, REG_SZ, (const BYTE*)data, (DWORD)strlen(data) + 1);  // the length comes from data
    RegCloseKey(h);
    return e;
}

LSTATUS RegQueryValueA(HKEY key, LPCSTR subKey, LPSTR data, PLONG cbData) {
    HKEY h;
    LONG e = RegOpenKeyEx(key, subKey, 0, KEY_QUERY_VALUE, &h);
    if (e) return e;
    DWORD n = cbData ? (DWORD)*cbData : 0;
    e = RegQueryValueEx(h, NULL, NULL, NULL, (LPBYTE)data, cbData ? &n : NULL);
    if (e == ERROR_FILE_NOT_FOUND) e = copyOut("", 1, REG_SZ, NULL, (LPBYTE)data, cbData ? &n : NULL);  // no default value: ""
    if (cbData) *cbData = (LONG)n;
    RegCloseKey(h);
    return e;
}

LSTATUS RegDeleteKeyA(HKEY key, LPCSTR subKey) {
    if (!subKey) return ERROR_INVALID_PARAMETER;
    Lock l;
    std::string p, leaf;
    LONG e = resolve(key, subKey, p);
    if (e) return e;
    if (isRoot(p) || p == kCpuPath) return ERROR_ACCESS_DENIED;
    auto it = s_keys.find(p);
    if (it == s_keys.end()) return ERROR_FILE_NOT_FOUND;
    if (child(p, 0, leaf)) return ERROR_ACCESS_DENIED;  // sub keys must be deleted first
    s_keys.erase(it);
    save();
    return ERROR_SUCCESS;
}

LSTATUS RegDeleteValueA(HKEY key, LPCSTR name) {
    if (key == CPU_KEY) return ERROR_ACCESS_DENIED;
    Lock l;
    std::string p;
    LONG e = resolve(key, NULL, p);
    if (e) return e;
    auto it = s_keys.find(p);
    RegValue* v = it == s_keys.end() ? NULL : findValue(it->second, name);
    if (!v) return ERROR_FILE_NOT_FOUND;
    it->second.erase(it->second.begin() + (v - it->second.data()));
    save();
    return ERROR_SUCCESS;
}

LSTATUS RegEnumKeyExA(HKEY key, DWORD index, LPSTR name, LPDWORD cchName, LPDWORD, LPSTR cls, LPDWORD cchClass, PFILETIME lastWrite) {
    if (!name || !cchName) return ERROR_INVALID_PARAMETER;
    Lock l;
    std::string p, leaf;
    LONG e = resolve(key, NULL, p);
    if (e) return e;
    if (!child(p, index, leaf)) return ERROR_NO_MORE_ITEMS;
    if (leaf.size() + 1 > *cchName) return ERROR_MORE_DATA;
    memcpy(name, leaf.c_str(), leaf.size() + 1);
    *cchName = (DWORD)leaf.size();
    if (cls && cchClass && *cchClass) cls[0] = 0;
    if (cchClass) *cchClass = 0;
    if (lastWrite) memset(lastWrite, 0, sizeof(*lastWrite));
    return ERROR_SUCCESS;
}
LSTATUS RegEnumKeyA(HKEY key, DWORD index, LPSTR name, DWORD cchName) {
    return RegEnumKeyExA(key, index, name, &cchName, NULL, NULL, NULL, NULL);
}

LSTATUS RegEnumValueA(HKEY key, DWORD index, LPSTR name, LPDWORD cchName, LPDWORD, LPDWORD type, LPBYTE data, LPDWORD cbData) {
    if (!name || !cchName) return ERROR_INVALID_PARAMETER;
    Lock l;
    std::string p;
    LONG e = resolve(key, NULL, p);
    if (e) return e;
    auto it = s_keys.find(p);
    if (it == s_keys.end() || index >= it->second.size()) return ERROR_NO_MORE_ITEMS;
    const RegValue& v = it->second[index];
    if (v.name.size() + 1 > *cchName) return ERROR_MORE_DATA;
    memcpy(name, v.name.c_str(), v.name.size() + 1);
    *cchName = (DWORD)v.name.size();
    return copyOut(v.data.data(), (DWORD)v.data.size(), v.type, type, data, cbData);
}

LONG RegCloseKey(HKEY key) {  // any value is accepted (the game closes keys it failed to open)
    Lock l;
    s_open.erase(key);
    return ERROR_SUCCESS;
}

// Version resources only matter for the Chinese IME check; macOS IMEs have none.
DWORD GetFileVersionInfoSize(LPCSTR, LPDWORD handle) {
    if (handle) *handle = 0;
    return 0;
}
BOOL GetFileVersionInfo(LPCSTR, DWORD, DWORD, LPVOID) { return FALSE; }
BOOL VerQueryValue(LPCVOID, LPCSTR, LPVOID* buffer, PUINT len) {
    if (buffer) *buffer = NULL;
    if (len) *len = 0;
    return FALSE;
}

// ---------------------------------------------------------------- wincrypt, MD5 only
BOOL CryptAcquireContext(HCRYPTPROV* prov, LPCSTR, LPCSTR, DWORD, DWORD) {
    if (!prov) return FALSE;
    *prov = 1;  // stateless provider
    return TRUE;
}
BOOL CryptReleaseContext(HCRYPTPROV, DWORD) { return TRUE; }

BOOL CryptCreateHash(HCRYPTPROV prov, ALG_ID alg, HCRYPTKEY, DWORD, HCRYPTHASH* hash) {
    if (!prov || !hash || alg != CALG_MD5) return FALSE;
    CC_MD5_CTX* c = new CC_MD5_CTX;
    CC_MD5_Init(c);
    *hash = (HCRYPTHASH)c;
    return TRUE;
}

BOOL CryptHashData(HCRYPTHASH hash, const BYTE* data, DWORD len, DWORD) {
    if (!hash) return FALSE;
    CC_MD5_Update((CC_MD5_CTX*)hash, data, len);
    return TRUE;
}

BOOL CryptGetHashParam(HCRYPTHASH hash, DWORD param, BYTE* data, DWORD* len, DWORD) {
    if (!hash || !len) return FALSE;
    DWORD value, need = param == HP_HASHVAL ? CC_MD5_DIGEST_LENGTH : sizeof(DWORD);
    if (param != HP_HASHVAL && param != HP_HASHSIZE && param != HP_ALGID) return FALSE;
    if (data == NULL || *len < need) {
        *len = need;
        return data == NULL;  // size query succeeds, short buffer fails (ERROR_MORE_DATA)
    }
    if (param == HP_HASHVAL) {
        CC_MD5_CTX copy = *(CC_MD5_CTX*)hash;  // Windows finalizes the object; a copy keeps it harmless
        CC_MD5_Final(data, &copy);
    } else {
        value = param == HP_HASHSIZE ? CC_MD5_DIGEST_LENGTH : CALG_MD5;
        memcpy(data, &value, sizeof value);
    }
    *len = need;
    return TRUE;
}

BOOL CryptDestroyHash(HCRYPTHASH hash) {
    delete (CC_MD5_CTX*)hash;
    return TRUE;
}
