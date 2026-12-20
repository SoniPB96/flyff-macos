// update package: the patch-server client behind compat/ff_update.h (reference: dc-patch.py). Compiled WITHOUT
// the game prefix ("plain" in build/update.sources): real `long`, plain macOS headers. Links libcurl and zlib from
// the macOS SDK (-lcurl -lz). The progress window is in update_mac.mm. Everything runs on the calling thread:
// curl's multi interface does the parallel downloads, the UI is pumped between polls.
#include "ff_update.h"

#include <CoreFoundation/CoreFoundation.h>
#include <curl/curl.h>
#include <zlib.h>

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include <deque>
#include <set>
#include <string>
#include <vector>

static_assert(sizeof(long) == 8, "compile update.cpp without the game prefix (\"plain\"): curl needs real longs");

// update_mac.mm
bool ff_update_ui_open();
bool ff_update_ui_pump(double fraction, const char* status);   // false: the player cancelled
void ff_update_ui_close();
void ff_update_ui_alert(const char* title, const char* text);

// Windows-only files in the manifest that a Mac client never needs (compared case-insensitively).
static const char* const kSkipExt[] = { ".exe", ".dll", ".asi", ".ocx", ".sys", ".drv", ".cpl", ".scr", ".msi", ".bat", ".cmd" };
static const int kParallel = 4;                     // concurrent downloads
static const uint64_t kMaxFile = 4ull << 30;        // per file (DC's largest is 40 MB)
static const size_t kMaxManifest = 64u << 20;       // decompressed list.txt (DC's is 100 KB)
static const char* const kIncomplete = ".ffupdate-incomplete";   // in the data folder while a first install runs

// The manifest's names are Windows ANSI, cp1252: DC's list.txt says "Datentr\xE4ger" in its header and DC's own
// patcher is a narrow-char program. 0xA0-0xFF equal Latin-1; this is 0x80-0x9F (undefined bytes -> C1 controls,
// as MultiByteToWideChar maps them). For cp850 replace this with a full 128-entry table.
static const uint16_t kCp1252_80[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
};

static std::string toUtf8(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        unsigned u = c < 0x80 ? c : c < 0xA0 ? kCp1252_80[c - 0x80] : c;
        if (u < 0x80) o += (char)u;
        else if (u < 0x800) { o += (char)(0xC0 | u >> 6); o += (char)(0x80 | (u & 63)); }
        else { o += (char)(0xE0 | u >> 12); o += (char)(0x80 | (u >> 6 & 63)); o += (char)(0x80 | (u & 63)); }
    }
    return o;
}

// ---------------------------------------------------------------- log (stderr + <dataDir>/../update.log)
static FILE* g_log;
static void say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char* fmt, ...) {
    char msg[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    fprintf(stderr, "[update] %s\n", msg);
    if (g_log) {
        time_t t = time(nullptr);
        char ts[32];
        strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", localtime(&t));
        fprintf(g_log, "%s %s\n", ts, msg);
        fflush(g_log);
    }
}

// Types stay local to this file: the game has its own Entry/Job-like names (inline members would collide).
namespace {

// ---------------------------------------------------------------- gunzip
// Streaming gunzip. Concatenated members are allowed (like Python's gzip), anything else after a member is an error.
struct Gunzip {
    z_stream z = {};
    bool init = false, end = false;   // end: the last member is complete
    Gunzip() { init = inflateInit2(&z, 16 + MAX_WBITS) == Z_OK; }
    ~Gunzip() { if (init) inflateEnd(&z); }
    Gunzip(const Gunzip&) = delete;   // zlib's state points back at z
    Gunzip& operator=(const Gunzip&) = delete;
    // sink(bytes, n) returns an error text or nullptr. Returns an error text or nullptr.
    template <class Sink> const char* feed(const void* p, size_t n, Sink&& sink) {
        if (!init) return "zlib init failed";
        z.next_in = (Bytef*)p;
        z.avail_in = (uInt)n;
        unsigned char buf[1 << 16];
        // Output zlib still holds when the input runs out is flushed by the next call; the gzip trailer that
        // completes a member is only consumed after all of its output, so `end` implies nothing is pending.
        while (z.avail_in) {
            if (end) {
                if (inflateReset(&z) != Z_OK) return "zlib error";
                end = false;
            }
            z.next_out = buf;
            z.avail_out = sizeof buf;
            int r = inflate(&z, Z_NO_FLUSH);
            if (r != Z_OK && r != Z_STREAM_END) return "corrupt gzip data";   // incl. Z_BUF_ERROR: no progress despite room
            if (size_t got = sizeof buf - z.avail_out)
                if (const char* e = sink(buf, got)) return e;
            end = r == Z_STREAM_END;
        }
        return nullptr;
    }
};

// ---------------------------------------------------------------- manifest
struct Entry {
    std::string path;   // UTF-8, '/'-separated, relative to the data folder; NOT validated yet (see safeRel)
    uint64_t size;
    bool dir;
};

struct ManifestSink { Gunzip gz; std::string text; uint64_t in = 0; const char* err = nullptr; };

struct Job {
    const Entry* e;
    std::string dest, tmp;   // tmp: ".<name>.ffupdate" next to dest, renamed over it once verified
    uint64_t old = 0;        // size of the file it replaces
    int fd = -1;
    Gunzip gz;
    uint64_t in = 0, out = 0;
    const char* err = nullptr;
    char errbuf[CURL_ERROR_SIZE] = "";
    CURL* h = nullptr;
};

}  // namespace

static bool ws(char c) { return c == ' ' || c == '\t'; }
static bool digits(const char* p, int n) { for (int i = 0; i < n; i++) if (p[i] < '0' || p[i] > '9') return false; return true; }

// Same entries as dc-patch.py's parse_manifest on DC's list. Differences on purpose: nested sections
// ("X:\RESCLIENT\a\b") work, and entries under a drive path outside RESCLIENT are dropped instead of being
// filed under the previous section.
static void parseManifest(const std::string& text, int& version, std::vector<Entry>& out) {
    static const char kBreaks[] = "\r\n\v\f\x1c\x1d\x1e";   // Python's str.splitlines() within cp1252
    version = 0;
    std::string cur;
    bool curOk = true, first = true;
    for (size_t pos = 0; pos <= text.size();) {
        size_t e = pos;
        while (e < text.size() && !memchr(kBreaks, text[e], sizeof kBreaks - 1)) e++;
        std::string line = text.substr(pos, e - pos);
        if (e < text.size() && text[e] == '\r' && e + 1 < text.size() && text[e + 1] == '\n') e++;
        pos = e + 1;
        while (!line.empty() && ws(line.back())) line.pop_back();
        if (first) {
            first = false;
            if (strncasecmp(line.c_str(), "ver:", 4) == 0) { version = atoi(line.c_str() + 4); continue; }
        }
        const char* p = line.c_str();
        while (ws(*p)) p++;
        if (((*p | 0x20) >= 'a' && (*p | 0x20) <= 'z') && p[1] == ':' && p[2] == '\\') {   // section: " Y:\RESCLIENT\Data"
            const char* d = p + 3;
            if (strcasecmp(d, "RESCLIENT") == 0) { cur.clear(); curOk = true; }
            else if (strncasecmp(d, "RESCLIENT\\", 10) == 0) {
                if (d[10]) {
                    cur = d + 10;
                    for (char& c : cur) if (c == '\\') c = '/';
                    curOk = true;
                }
            } else curOk = false;
            continue;
        }
        // entry: "2026-12-04  12:21a            13739520 Neuz.exe" or "... <DIR>          Data"
        if (!(digits(p, 4) && p[4] == '-' && digits(p + 5, 2) && p[7] == '-' && digits(p + 8, 2) && ws(p[10]))) continue;
        p += 10;
        while (ws(*p)) p++;
        if (!(digits(p, 2) && p[2] == ':' && digits(p + 3, 2) && (p[5] == 'a' || p[5] == 'p') && ws(p[6]))) continue;
        p += 6;
        while (ws(*p)) p++;
        bool dir = strncmp(p, "<DIR>", 5) == 0;
        uint64_t size = 0;
        if (dir) p += 5;
        else {
            if (*p < '0' || *p > '9') continue;
            for (; *p >= '0' && *p <= '9'; p++) size = size > kMaxFile ? UINT64_MAX : size * 10 + (*p - '0');
        }
        if (!ws(*p)) continue;
        while (ws(*p)) p++;
        std::string name(p, line.c_str() + line.size() - p);   // the rest, NULs included (rejected by safeRel)
        if (name.empty() || name == "." || name == ".." || !curOk) continue;
        out.push_back({ toUtf8(cur.empty() ? name : cur + "/" + name), dir ? 0 : size, dir });
    }
}

// Manifest paths come from the network: plain relative names only. No empty, "." or ".." components, no
// backslashes, drive colons or control characters (NUL included), bounded length. Symlinks: see safeDir.
static bool safeRel(const std::string& p) {
    if (p.empty() || p.size() > 1024) return false;
    for (unsigned char c : p) if (c < 0x20 || c == 0x7F || c == '\\' || c == ':') return false;
    for (size_t s = 0;;) {
        size_t e = p.find('/', s);
        std::string c = p.substr(s, e == std::string::npos ? std::string::npos : e - s);
        if (c.empty() || c == "." || c == ".." || c.size() > 200) return false;
        if (e == std::string::npos) return true;
        s = e + 1;
    }
}

static bool inside(const std::string& root, const char* p) {
    size_t n = root.size();
    return strncmp(p, root.c_str(), n) == 0 && (p[n] == '/' || p[n] == 0);
}

// root/rel as a directory, created as needed. Every existing component is checked: a symlink must resolve to a
// directory inside root (root itself is canonical). Returns the resolved directory, "" if refused or on error.
static std::string safeDir(const std::string& root, const std::string& rel) {
    std::string p = root;
    for (size_t s = 0; s < rel.size();) {
        size_t e = rel.find('/', s);
        if (e == std::string::npos) e = rel.size();
        p += "/" + rel.substr(s, e - s);
        s = e + 1;
        struct stat st;
        if (lstat(p.c_str(), &st) != 0) {
            if (errno != ENOENT || (mkdir(p.c_str(), 0755) != 0 && errno != EEXIST)) return "";
        } else if (S_ISLNK(st.st_mode)) {
            char r[PATH_MAX];
            if (!realpath(p.c_str(), r) || !inside(root, r) || stat(r, &st) != 0 || !S_ISDIR(st.st_mode)) return "";
            p = r;
        } else if (!S_ISDIR(st.st_mode)) return "";
    }
    return p;
}

static bool skipped(const std::string& path) {
    for (const char* x : kSkipExt) {
        size_t n = strlen(x);
        if (path.size() > n && strcasecmp(path.c_str() + path.size() - n, x) == 0) return true;
    }
    return false;
}

// Percent-encodes like Python's urllib.parse.quote(path): unreserved characters and '/' stay.
static std::string urlPath(const std::string& p) {
    static const char hex[] = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : p) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '/' || c == '_' || c == '.' || c == '-' || c == '~') o += (char)c;
        else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
    }
    return o;
}

// ---------------------------------------------------------------- HTTP
static CURL* newHandle(const std::string& url) {
    CURL* h = curl_easy_init();
    if (!h) return nullptr;
    curl_easy_setopt(h, CURLOPT_URL, url.c_str());
    curl_easy_setopt(h, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(h, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(h, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(h, CURLOPT_LOW_SPEED_LIMIT, 1L);   // give up on a transfer that stalls for a minute
    curl_easy_setopt(h, CURLOPT_LOW_SPEED_TIME, 60L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(h, CURLOPT_USERAGENT, "ff-macport-update/1.0");
    return h;
}

static size_t onManifest(char* p, size_t n, size_t m, void* ud) {
    ManifestSink& s = *(ManifestSink*)ud;
    if ((s.in += n * m) > kMaxManifest) { s.err = "manifest too large"; return 0; }
    s.err = s.gz.feed(p, n * m, [&](const unsigned char* b, size_t k) -> const char* {
        if (s.text.size() + k > kMaxManifest) return "manifest too large";
        s.text.append((const char*)b, k);
        return nullptr;
    });
    return s.err ? 0 : n * m;
}

static uint64_t g_bytes;   // decompressed bytes written in this run (progress)

static size_t onFile(char* p, size_t n, size_t m, void* ud) {
    Job& j = *(Job*)ud;
    size_t len = n * m;
    if ((j.in += len) > j.e->size + j.e->size / 64 + 65536) { j.err = "more compressed data than the file can need"; return 0; }
    j.err = j.gz.feed(p, len, [&](const unsigned char* b, size_t k) -> const char* {
        if (j.out + k > j.e->size) return "file larger than the manifest says";
        for (size_t o = 0; o < k;) {
            ssize_t w = write(j.fd, b + o, k - o);
            if (w < 0 && errno == EINTR) continue;
            if (w < 0) return strerror(errno);
            o += (size_t)w;
        }
        j.out += k;
        g_bytes += k;
        return nullptr;
    });
    return j.err ? 0 : len;
}

static bool finishJob(Job& j, CURLcode rc) {
    long code = 0;
    curl_easy_getinfo(j.h, CURLINFO_RESPONSE_CODE, &code);
    const char* err = j.err;
    if (!err && rc != CURLE_OK) err = j.errbuf[0] ? j.errbuf : curl_easy_strerror(rc);
    if (!err && code != 200) err = "unexpected HTTP status";
    if (!err && !j.gz.end) err = "truncated gzip data";
    if (!err && j.out != j.e->size) err = "size differs from the manifest";
    if (close(j.fd) != 0 && !err) err = strerror(errno);
    j.fd = -1;
    if (!err && rename(j.tmp.c_str(), j.dest.c_str()) != 0) err = strerror(errno);
    if (err) {
        unlink(j.tmp.c_str());
        say("FAILED %s: %s (HTTP %ld)", j.e->path.c_str(), err, code);
        return false;
    }
    say("updated %s (%llu bytes)", j.e->path.c_str(), (unsigned long long)j.out);
    return true;
}

// ---------------------------------------------------------------- update
static int update(const std::string& base, const std::string& root, bool& uiShown, std::string& why) {
    char msg[512];
    ManifestSink ms;
    CURL* h = newHandle(base + "/list.txt.gz");
    if (!h) { why = "curl init failed"; return FF_UPDATE_FAILED; }
    char errbuf[CURL_ERROR_SIZE] = "";
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, onManifest);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, &ms);
    curl_easy_setopt(h, CURLOPT_ERRORBUFFER, errbuf);
    CURLcode rc = curl_easy_perform(h);
    curl_easy_cleanup(h);
    if (rc != CURLE_OK || ms.err || !ms.gz.end) {
        snprintf(msg, sizeof msg, "patch server: %s", ms.err ? ms.err : rc != CURLE_OK ? (errbuf[0] ? errbuf : curl_easy_strerror(rc)) : "truncated manifest");
        why = msg;
        return FF_UPDATE_FAILED;
    }
    int version;
    std::vector<Entry> entries;
    parseManifest(ms.text, version, entries);

    std::deque<Job> todo;   // deque: elements never move (curl and zlib hold pointers into them)
    std::set<std::string> seen;
    size_t files = 0, current = 0, skip = 0, refused = 0;
    uint64_t total = 0, need = 0;
    for (const Entry& e : entries) {
        if (!e.dir) files++;
        if (!e.dir && skipped(e.path)) { skip++; continue; }
        std::string key = e.path;
        for (char& c : key) c = (char)tolower((unsigned char)c);
        if (!seen.insert(key).second) continue;   // listed twice (or differing only in case): once is enough
        size_t slash = e.path.rfind('/');
        std::string dir;
        if (safeRel(e.path) && e.size <= kMaxFile)
            dir = e.dir ? safeDir(root, e.path) : slash == std::string::npos ? root : safeDir(root, e.path.substr(0, slash));
        if (dir.empty()) { refused++; say("refused manifest entry \"%s\" (unsafe path, outside the data folder or too large)", e.path.c_str()); continue; }
        if (e.dir) continue;
        std::string name = slash == std::string::npos ? e.path : e.path.substr(slash + 1);
        struct stat st;
        bool have = stat((dir + "/" + name).c_str(), &st) == 0 && S_ISREG(st.st_mode);
        if (have && (uint64_t)st.st_size == e.size) { current++; continue; }
        todo.emplace_back();
        Job& j = todo.back();
        j.e = &e;
        j.dest = dir + "/" + name;
        j.tmp = dir + "/." + name + ".ffupdate";
        j.old = have ? (uint64_t)st.st_size : 0;
        total += e.size;
        if (e.size > j.old) need += e.size - j.old;
    }
    say("manifest version %d: %zu files, %zu current, %zu to download (%.1f MB), %zu Windows files skipped, %zu refused",
        version, files, current, todo.size(), total / 1e6, skip, refused);
    if (!files) { why = "the patch server sent an empty or unreadable file list"; return FF_UPDATE_FAILED; }
    if (todo.empty()) return FF_UPDATE_OK;

    struct statvfs vfs;
    if (statvfs(root.c_str(), &vfs) == 0 && (uint64_t)vfs.f_bavail * vfs.f_frsize < need + (256u << 20)) {
        snprintf(msg, sizeof msg, "not enough disk space: %.1f GB needed, %.1f GB free",
                 (need + (256u << 20)) / 1e9, (double)vfs.f_bavail * vfs.f_frsize / 1e9);
        why = msg;
        return FF_UPDATE_FAILED;
    }

    uiShown = ff_update_ui_open();
    CURLM* m = curl_multi_init();
    size_t next = 0, active = 0, done = 0, failed = 0;
    bool cancelled = false;
    g_bytes = 0;
    while (next < todo.size() || active) {
        while (active < (size_t)kParallel && next < todo.size()) {
            Job& j = todo[next++];
            j.fd = open(j.tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
            j.h = j.fd < 0 ? nullptr : newHandle(base + "/" + urlPath(j.e->path) + ".gz");
            if (!j.h) {
                say("FAILED %s: %s", j.e->path.c_str(), j.fd < 0 ? strerror(errno) : "curl init failed");
                if (j.fd >= 0) { close(j.fd); unlink(j.tmp.c_str()); j.fd = -1; }
                failed++, done++;
                continue;
            }
            curl_easy_setopt(j.h, CURLOPT_WRITEFUNCTION, onFile);
            curl_easy_setopt(j.h, CURLOPT_WRITEDATA, &j);
            curl_easy_setopt(j.h, CURLOPT_PRIVATE, &j);
            curl_easy_setopt(j.h, CURLOPT_ERRORBUFFER, j.errbuf);
            curl_multi_add_handle(m, j.h);
            active++;
        }
        int running = 0, left = 0;
        curl_multi_perform(m, &running);
        while (CURLMsg* cm = curl_multi_info_read(m, &left)) {
            if (cm->msg != CURLMSG_DONE) continue;
            Job* j = nullptr;
            curl_easy_getinfo(cm->easy_handle, CURLINFO_PRIVATE, (char**)&j);
            CURLcode res = cm->data.result;
            if (!finishJob(*j, res)) failed++;
            curl_multi_remove_handle(m, j->h);
            curl_easy_cleanup(j->h);
            j->h = nullptr;
            active--, done++;
        }
        snprintf(msg, sizeof msg, "Downloading file %zu of %zu (%.1f of %.1f MB)", done + (active ? 1 : 0), todo.size(), g_bytes / 1e6, total / 1e6);
        if (!ff_update_ui_pump(total ? (double)g_bytes / total : 1.0, msg)) { cancelled = true; break; }
        if (active) curl_multi_poll(m, nullptr, 0, 100, nullptr);
    }
    for (Job& j : todo) {   // after a cancel: drop what is still running, keep the old files
        if (j.h) { curl_multi_remove_handle(m, j.h); curl_easy_cleanup(j.h); }
        if (j.fd >= 0) { close(j.fd); unlink(j.tmp.c_str()); }
    }
    curl_multi_cleanup(m);
    if (cancelled) { say("cancelled by the player after %zu of %zu files", done, todo.size()); return FF_UPDATE_QUIT; }
    if (failed) {
        snprintf(msg, sizeof msg, "%zu of %zu files could not be downloaded", failed, todo.size());
        why = msg;
        return FF_UPDATE_FAILED;
    }
    return FF_UPDATE_OK;
}

static void mkdirs(const std::string& path) {
    for (size_t i = 1; i <= path.size(); i++)
        if (i == path.size() || path[i] == '/') mkdir(path.substr(0, i).c_str(), 0755);
}

// Empty data folder (dotfiles aside), or a first install that did not finish.
static bool firstInstall(const std::string& root) {
    if (access((root + "/" + kIncomplete).c_str(), F_OK) == 0) return true;
    DIR* d = opendir(root.c_str());
    if (!d) return true;
    bool empty = true;
    while (dirent* de = readdir(d)) if (de->d_name[0] != '.') { empty = false; break; }
    closedir(d);
    return empty;
}

int ff_run_update(const char* baseUrl, const char* dataDir) {
    if (!dataDir || !*dataDir) return FF_UPDATE_FAILED;
    std::string base = baseUrl ? baseUrl : "";
    while (!base.empty() && base.back() == '/') base.pop_back();
    mkdirs(dataDir);
    char real[PATH_MAX];
    std::string root = realpath(dataDir, real) ? real : dataDir;
    std::string logPath = root.substr(0, root.rfind('/')) + "/update.log";
    g_log = fopen(logPath.c_str(), "w");
    bool fresh = firstInstall(root), uiShown = false;
    say("%s from %s into %s", fresh ? "first install" : "update check", base.c_str(), root.c_str());

    std::string why;
    int rc = FF_UPDATE_FAILED;
    bool urlOk = (strncasecmp(base.c_str(), "http://", 7) == 0 || strncasecmp(base.c_str(), "https://", 8) == 0) &&
                 base.find_first_of(" \t\r\n\"<>\\^`{|}") == std::string::npos;
    if (!urlOk) why = "the update URL must start with http:// or https:// (" + base + ")";
    else if (access(root.c_str(), W_OK) != 0) why = "the data folder is not writable: " + root;
    else {
        if (fresh) close(open((root + "/" + kIncomplete).c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0644));
        curl_global_init(CURL_GLOBAL_DEFAULT);
        rc = update(base, root, uiShown, why);
        curl_global_cleanup();
    }
    ff_update_ui_close();
    if (rc == FF_UPDATE_OK) {
        unlink((root + "/" + kIncomplete).c_str());
        say("game data is current");
    } else if (rc == FF_UPDATE_FAILED) {
        say("update failed: %s", why.c_str());
        std::string text = why + ".\n\nDetails: " + logPath;
        if (fresh) {
            rc = FF_UPDATE_QUIT;
            ff_update_ui_alert("The game files could not be downloaded",
                               (text + "\n\nCheck your internet connection and start the game again.").c_str());
        } else if (uiShown) {
            ff_update_ui_alert("The update is incomplete", (text + "\n\nThe game starts with the files it has.").c_str());
        }
    }
    if (g_log) { fclose(g_log); g_log = nullptr; }
    return rc;
}

const char* ff_update_url() {
    static std::string url;
    if (const char* e = getenv("FF_UPDATE_URL")) return *e ? (url = e).c_str() : nullptr;
    CFBundleRef b = CFBundleGetMainBundle();
    CFTypeRef v = b ? CFBundleGetValueForInfoDictionaryKey(b, CFSTR("FFUpdateURL")) : nullptr;
    char buf[2048];
    if (!v || CFGetTypeID(v) != CFStringGetTypeID() || !CFStringGetCString((CFStringRef)v, buf, sizeof buf, kCFStringEncodingUTF8) || !*buf)
        return nullptr;
    return (url = buf).c_str();
}

// Support/test hook (not in ff_update.h): prints what the updater reads from a list.txt (plain or gzip'd), one
// "D|F <tab> size <tab> path" line per entry, unfiltered. Returns the number of entries, -1 if unreadable.
int ff_update_dump_manifest(const char* file) {
    FILE* f = fopen(file, "rb");
    if (!f) return -1;
    std::string raw;
    char buf[1 << 16];
    for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) raw.append(buf, n);
    fclose(f);
    if (raw.size() > 2 && (unsigned char)raw[0] == 0x1f && (unsigned char)raw[1] == 0x8b) {
        Gunzip gz;
        std::string text;
        if (gz.feed(raw.data(), raw.size(), [&](const unsigned char* b, size_t k) -> const char* { text.append((const char*)b, k); return nullptr; }) || !gz.end) return -1;
        raw.swap(text);
    }
    int version;
    std::vector<Entry> entries;
    parseManifest(raw, version, entries);
    for (const Entry& e : entries) printf("%c\t%llu\t%s\n", e.dir ? 'D' : 'F', (unsigned long long)e.size, e.path.c_str());
    return (int)entries.size();
}
