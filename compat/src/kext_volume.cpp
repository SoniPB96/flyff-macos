// kext package: GetVolumeInformation (clients often derive a hardware id from the volume serial number) and
// disk space. Compiled with the game's flags (tools/cc.sh): never write `long`.
// Rules: compat/ff_api_kext.h. Test: tests/run_kext_test.sh.
#include "kext_native.h"
#include "kext_internal.h"

// FNV-1a, 32 bit (offset basis 0x811C9DC5, prime 0x01000193) - fixed forever: changing it would change
// every Mac player's hardware id.
static DWORD fnv1a(const char* s) {
    uint32_t h = 0x811C9DC5u;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 0x01000193u; }
    return h;
}

// FF_VOLUME_SERIAL: "0x1A2B3C4D" or decimal ("1547513375", "-123" as "%d" prints it). The file: hex
// digits with or without 0x, i.e. exactly what Wine keeps in drive_c/.windows-serial.
static bool parseSerial(const char* s, bool hexOnly, DWORD* out) {
    while (*s == ' ' || *s == '\t') s++;
    bool hex = hexOnly || (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'));
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    bool neg = !hex && *s == '-';
    if (neg) s++;
    if (!*s) return false;
    char* end;
    errno = 0;
    uint64_t v = strtoull(s, &end, hex ? 16 : 10);
    while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') end++;
    if (*end || errno || v > (neg ? 0x80000000ull : 0xFFFFFFFFull) || !isxdigit((unsigned char)*s)) return false;
    *out = neg ? (DWORD)(0u - (uint32_t)v) : (DWORD)v;
    return true;
}

static std::string serialFile() {
    const char* home = getenv("HOME");
    if (!home || !*home) return std::string();
    return std::string(home) + "/Library/Application Support/" + getprogname() + "/volume_serial";
}

static DWORD machineSerial() {
    static const DWORD serial = [] {
        DWORD v;
        const char* e = getenv("FF_VOLUME_SERIAL");
        if (e && parseSerial(e, false, &v)) return v;
        std::string file = serialFile();
        if (FILE* f = file.empty() ? NULL : fopen(file.c_str(), "r")) {
            char buf[64] = "";
            bool ok = fgets(buf, sizeof buf, f) && parseSerial(buf, true, &v);
            fclose(f);
            if (ok) return v;
        }
        char uuid[37];
        if (ff_kx_host_uuid(uuid) == 0) {
            v = fnv1a((std::string("FlyFF-C:") + uuid).c_str());
            return v ? v : 1u;
        }
        // No platform UUID (sandbox): a random serial, stored so that it stays the same.
        v = arc4random() | 1u;
        if (!file.empty()) {
            mkdir(file.substr(0, file.rfind('/')).c_str(), 0755);
            if (FILE* f = fopen(file.c_str(), "w")) { fprintf(f, "%08X\n", v); fclose(f); }
        }
        return v;
    }();
    return serial;
}

// Which volume a root names: 0 = "C:" (the Mac's boot volume), otherwise the Win32 error.
static DWORD classify(const char* root) {
    if (!root || !*root) return 0;
    if ((root[0] == '\\' || root[0] == '/') && (root[1] == '\\' || root[1] == '/')) return ERROR_BAD_NETPATH;
    if (isalpha((unsigned char)root[0]) && root[1] == ':') return toupper((unsigned char)root[0]) == 'C' ? 0 : ERROR_PATH_NOT_FOUND;
    return 0; // no drive letter: the form in which the port hands out paths
}

static const DWORD kFsFlags = FILE_CASE_SENSITIVE_SEARCH | FILE_CASE_PRESERVED_NAMES | FILE_UNICODE_ON_DISK |
                              FILE_SUPPORTS_SPARSE_FILES | FILE_SUPPORTS_REPARSE_POINTS | FILE_SUPPORTS_HARD_LINKS;

BOOL GetVolumeInformationA(LPCSTR root, LPSTR volName, DWORD volSize, LPDWORD serial, LPDWORD maxComponent, LPDWORD fsFlags,
                           LPSTR fsName, DWORD fsSize) {
    DWORD err = classify(root);
    if (err) { SetLastError(err); return FALSE; }
    ff_kx_volume v;
    std::string name = ff_kx_volume_info("/", &v) == 0 && v.name[0] ? v.name : "Macintosh HD";
    if ((volName && !ff_kx_copy(name, volName, volSize)) || (fsName && !ff_kx_copy(std::string("NTFS"), fsName, fsSize))) {
        SetLastError(ERROR_BAD_LENGTH);
        return FALSE;
    }
    if (serial) *serial = machineSerial();
    if (maxComponent) *maxComponent = 255;
    if (fsFlags) *fsFlags = kFsFlags;
    SetLastError(0);
    return TRUE;
}

BOOL GetVolumeInformationW(LPCWSTR root, LPWSTR volName, DWORD volSize, LPDWORD serial, LPDWORD maxComponent, LPDWORD fsFlags,
                           LPWSTR fsName, DWORD fsSize) {
    std::string r = ff_kx_u8(root);
    char name[512], fs[64];
    if (!GetVolumeInformationA(root ? r.c_str() : NULL, name, sizeof name, serial, maxComponent, fsFlags, fs, sizeof fs)) return FALSE;
    if ((volName && !ff_kx_copy(ff_kx_w(name), volName, volSize)) || (fsName && !ff_kx_copy(ff_kx_w(fs), fsName, fsSize))) {
        SetLastError(ERROR_BAD_LENGTH);
        return FALSE;
    }
    return TRUE;
}

// statfs() of the volume holding `dir` ("C:\..." and drive-less paths; NULL = current directory).
static bool volumeOf(const char* dir, ff_kx_volume* v) {
    DWORD err = classify(dir);
    if (err) { SetLastError(err); return false; }
    char p[1024];
    ff_path(dir ? dir : ".", p, sizeof p);
    int e = ff_kx_volume_info(*p ? p : "/", v);
    if (e) { SetLastError(e == ENOENT || e == ENOTDIR ? ERROR_PATH_NOT_FOUND : ff_win_error(e)); return false; }
    return true;
}

BOOL GetDiskFreeSpaceExA(LPCSTR dir, PULARGE_INTEGER availToCaller, PULARGE_INTEGER total, PULARGE_INTEGER totalFree) {
    ff_kx_volume v;
    if (!volumeOf(dir, &v)) return FALSE;
    if (availToCaller) availToCaller->QuadPart = v.avail;
    if (total) total->QuadPart = v.total;
    if (totalFree) totalFree->QuadPart = v.free;
    return TRUE;
}
BOOL GetDiskFreeSpaceExW(LPCWSTR dir, PULARGE_INTEGER availToCaller, PULARGE_INTEGER total, PULARGE_INTEGER totalFree) {
    std::string d = ff_kx_u8(dir);
    return GetDiskFreeSpaceExA(dir ? d.c_str() : NULL, availToCaller, total, totalFree);
}

BOOL GetDiskFreeSpaceA(LPCSTR root, LPDWORD sectorsPerCluster, LPDWORD bytesPerSector, LPDWORD freeClusters, LPDWORD totalClusters) {
    ff_kx_volume v;
    if (!volumeOf(root, &v)) return FALSE;
    DWORD cluster = v.bsize >= 512 ? v.bsize : 4096;
    auto cap = [](uint64_t n) { return n > 0xFFFFFFFFull ? 0xFFFFFFFFu : (DWORD)n; };
    if (sectorsPerCluster) *sectorsPerCluster = cluster / 512;
    if (bytesPerSector) *bytesPerSector = 512;
    if (freeClusters) *freeClusters = cap(v.avail / cluster);
    if (totalClusters) *totalClusters = cap(v.total / cluster);
    return TRUE;
}
