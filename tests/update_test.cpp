// Self-checking test of the update package (compat/ff_update.h). Built and driven by tests/run_update_test.sh.
//   update_test               all scenarios. Environment from the script: FF_TEST_DIR (empty work folder),
//                             FF_TEST_URL (local mock server, http://127.0.0.1:<port>) serving FF_TEST_DIR/srv,
//                             FF_TEST_SRVLOG (the server's request log), FF_UPDATE_HEADLESS=1.
//   update_test --dump <f>    prints the parsed manifest of a list.txt(.gz) (real-manifest comparison).
#include "ff_update.h"

#include <zlib.h>

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <map>
#include <string>
#include <vector>

int ff_update_dump_manifest(const char* file);   // update.cpp, not in the header

static int g_fail = 0, g_pass = 0;
#define CHECK(c) do { if (c) g_pass++; else { g_fail++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static std::string g_dir, g_srv, g_url, g_srvLog;

static std::string slurp(const std::string& file) {
    std::string s;
    FILE* f = fopen(file.c_str(), "rb");
    if (!f) return "<missing>";
    char buf[65536];
    for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) s.append(buf, n);
    fclose(f);
    return s;
}
static void mkdirs(const std::string& p) {
    for (size_t i = 1; i <= p.size(); i++)
        if (i == p.size() || p[i] == '/') mkdir(p.substr(0, i).c_str(), 0755);
}
static void put(const std::string& file, const std::string& data) {
    mkdirs(file.substr(0, file.rfind('/')));
    FILE* f = fopen(file.c_str(), "wb");
    fwrite(data.data(), 1, data.size(), f);
    fclose(f);
}
static bool exists(const std::string& p) { struct stat st; return lstat(p.c_str(), &st) == 0; }
static bool isDir(const std::string& p) { struct stat st; return lstat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
static bool isFile(const std::string& p) { struct stat st; return lstat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }

static std::string gz(const std::string& data) {
    z_stream z = {};
    deflateInit2(&z, 9, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    std::string out(deflateBound(&z, data.size()) + 64, '\0');
    z.next_in = (Bytef*)data.data();
    z.avail_in = (uInt)data.size();
    z.next_out = (Bytef*)&out[0];
    z.avail_out = (uInt)out.size();
    deflate(&z, Z_FINISH);
    out.resize(z.total_out);
    deflateEnd(&z);
    return out;
}
static std::string noise(size_t n, unsigned seed) {   // incompressible
    std::string s(n, '\0');
    for (size_t i = 0; i < n; i++) { seed = seed * 1103515245u + 12345u; s[i] = (char)(seed >> 16); }
    return s;
}
static std::string latin1ToUtf8(const std::string& s) {   // enough for the test's names (no 0x80-0x9F)
    std::string o;
    for (unsigned char c : s) {
        if (c < 0x80) o += (char)c;
        else { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
    }
    return o;
}

// ---------------------------------------------------------------- mock patch server content
struct F {
    std::string sec, name, data;   // sec/name as in the manifest (cp1252, sec with '\')
    long long listed = -1;         // size written into the manifest (-1: the real one)
};
static std::vector<F> g_set;
static std::string g_extra;   // raw manifest text appended after the generated sections

static std::string rel(const F& f) {
    std::string s = f.sec;
    for (char& c : s) if (c == '\\') c = '/';
    return latin1ToUtf8(s.empty() ? f.name : s + "/" + f.name);
}
static F& file(const std::string& relUtf8) {
    for (F& f : g_set) if (rel(f) == relUtf8) return f;
    static F none;
    fprintf(stderr, "no test file %s\n", relUtf8.c_str());
    return none;
}

// Writes list.txt.gz (a German "dir /s" listing, CRLF, cp1252) and every file's .gz into the served folder.
static void publish(int version) {
    char line[512];
    std::string m = "ver: " + std::to_string(version) + "\r\n\r\n Datentr\xE4ger in Laufwerk C: ist Windows\r\n"
                    " Volumeseriennummer: 1234-ABCD\r\n\r\n";
    std::vector<std::string> secs = { "" };
    for (const F& f : g_set) {
        bool known = false;
        for (const std::string& s : secs) known |= s == f.sec;
        if (!known) secs.push_back(f.sec);
    }
    for (const std::string& s : secs) {
        m += " Y:\\RESCLIENT" + (s.empty() ? "" : "\\" + s) + "\r\n\r\n";
        m += "2026-12-10  10:03p    <DIR>          .\r\n2026-11-16  04:53p    <DIR>          ..\r\n";
        if (s.empty()) m += "2022-11-24  01:39a    <DIR>          Cursor\r\n2026-12-11  12:34a    <DIR>          Data\r\n";
        for (const F& f : g_set) {
            if (f.sec != s) continue;
            snprintf(line, sizeof line, "2026-12-04  12:21a %19lld %s\r\n", f.listed >= 0 ? f.listed : (long long)f.data.size(), f.name.c_str());
            m += line;
        }
        m += "               3 Datei(en)       21861338 Bytes\r\n\r\n";
    }
    m += g_extra;
    m += "     Anzahl der angezeigten Dateien:\r\n            1361 Datei(en)    13851237367 Bytes\r\n";
    put(g_srv + "/list.txt.gz", gz(m));
    for (const F& f : g_set) put(g_srv + "/" + rel(f) + ".gz", gz(f.data));
}

// ---------------------------------------------------------------- helpers around a run
static size_t g_logMark = 0;
static int run(const std::string& url, const std::string& data) {
    g_logMark = slurp(g_srvLog).size();
    return ff_run_update(url.c_str(), data.c_str());
}
static std::string requests() {   // server log lines since the last run()
    std::string s = slurp(g_srvLog);
    return s.size() > g_logMark ? s.substr(g_logMark) : "";
}
static bool requested(const std::string& urlPath) { return requests().find("\"GET /" + urlPath + " ") != std::string::npos; }
static int countGz() {
    int n = 0;
    std::string r = requests();
    for (size_t p = 0; (p = r.find(".gz HTTP", p)) != std::string::npos; p++) n++;
    return n - (int)(r.find("GET /list.txt.gz ") != std::string::npos);
}

// Recursive snapshot: relative path -> content (or "dir" / "-> target" for symlinks).
static void snap(const std::string& root, const std::string& sub, std::map<std::string, std::string>& out) {
    DIR* d = opendir((root + sub).c_str());
    if (!d) return;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n == "." || n == "..") continue;
        std::string p = sub + "/" + n, full = root + p;
        struct stat st;
        lstat(full.c_str(), &st);
        if (S_ISLNK(st.st_mode)) { char t[1024] = ""; readlink(full.c_str(), t, sizeof t - 1); out[p] = std::string("-> ") + t; }
        else if (S_ISDIR(st.st_mode)) { out[p] = "dir"; snap(root, p, out); }
        else out[p] = slurp(full);
    }
    closedir(d);
}
static bool noTemps(const std::string& root) {
    std::map<std::string, std::string> s;
    snap(root, "", s);
    for (auto& kv : s) if (kv.first.find(".ffupdate") != std::string::npos && kv.first.find(".ffupdate-incomplete") == std::string::npos) return false;
    return true;
}

int main(int argc, char** argv) {
    if (argc == 3 && strcmp(argv[1], "--dump") == 0) return ff_update_dump_manifest(argv[2]) < 0;
    const char* d = getenv("FF_TEST_DIR"); const char* u = getenv("FF_TEST_URL"); const char* l = getenv("FF_TEST_SRVLOG");
    if (!d || !u || !l) { fprintf(stderr, "run through tests/run_update_test.sh\n"); return 2; }
    g_dir = d, g_url = u, g_srvLog = l, g_srv = g_dir + "/srv";
    const std::string data = g_dir + "/install/Data", outside = g_dir + "/outside";
    const std::string apfel = "Data/\xC3\x84pfel.txt";   // "Äpfel.txt", cp1252 0xC4 in the manifest

    // ff_update_url: environment first, then the Info.plist the script linked in (-sectcreate __TEXT __info_plist).
    setenv("FF_UPDATE_URL", "http://127.0.0.1:9/env", 1);
    CHECK(ff_update_url() && strcmp(ff_update_url(), "http://127.0.0.1:9/env") == 0);
    setenv("FF_UPDATE_URL", "", 1);
    CHECK(ff_update_url() == nullptr);
    unsetenv("FF_UPDATE_URL");
    CHECK(ff_update_url() && strcmp(ff_update_url(), "http://127.0.0.1:9/fromplist") == 0);

    g_set = {
        { "", "readme.txt", std::string(1000, 'r') },
        { "", "Neuz.exe", noise(5000, 1) },
        { "", "WebView2Loader.dll", noise(3000, 2) },
        { "", "mssogg.asi", noise(2000, 3) },
        { "", "Launcher.EXE", noise(1000, 4) },
        { "Data", "big.bin", noise(700000, 5) },          // incompressible, many chunks
        { "Data", "zeros.bin", std::string(3 << 20, '\0') },   // tiny input, lots of output per chunk
        { "Data", "empty.dat", "" },
        { "Data", "\xC4pfel.txt", "apple" },
        { "Music", "m.ogg", noise(50000, 6) },
    };
    for (int i = 0; i < 12; i++) g_set.push_back({ "Data", "many" + std::to_string(i) + ".dat", noise(3000 + i, 100 + i) });
    publish(1);

    // 1. First install, one file corrupt on the server: do not start the game, keep the "incomplete" marker.
    std::string goodOgg = slurp(g_srv + "/Music/m.ogg.gz");
    std::string bad = goodOgg;
    for (size_t i = 20; i < 200; i++) bad[i] ^= 0x5A;
    put(g_srv + "/Music/m.ogg.gz", bad);
    CHECK(run(g_url, data) == FF_UPDATE_QUIT);
    CHECK(exists(data + "/.ffupdate-incomplete"));
    CHECK(!exists(data + "/Music/m.ogg"));
    CHECK(slurp(data + "/Data/big.bin") == file("Data/big.bin").data);
    CHECK(noTemps(data));
    CHECK(isFile(g_dir + "/install/update.log"));

    // 2. Server fixed: finishes the install, downloading only what is missing.
    put(g_srv + "/Music/m.ogg.gz", goodOgg);
    CHECK(run(g_url, data) == FF_UPDATE_OK);
    CHECK(!exists(data + "/.ffupdate-incomplete"));
    CHECK(countGz() == 1 && requested("Music/m.ogg.gz"));
    for (const F& f : g_set) {
        bool win = f.name.find(".exe") != std::string::npos || f.name.find(".EXE") != std::string::npos ||
                   f.name.find(".dll") != std::string::npos || f.name.find(".asi") != std::string::npos;
        if (win) CHECK(!exists(data + "/" + rel(f)));
        else CHECK(slurp(data + "/" + rel(f)) == f.data);
    }
    CHECK(isFile(data + "/" + apfel) && slurp(data + "/" + apfel) == "apple");
    CHECK(isDir(data + "/Cursor"));
    std::string log = slurp(g_dir + "/install/update.log");
    CHECK(log.find("Windows files skipped") != std::string::npos);

    // Windows binaries were never requested, in any run so far.
    g_logMark = 0;
    CHECK(!requested("Neuz.exe.gz") && !requested("WebView2Loader.dll.gz") && !requested("mssogg.asi.gz") && !requested("Launcher.EXE.gz"));
    CHECK(requested("Data/%C3%84pfel.txt.gz"));   // UTF-8, percent-encoded like dc-patch.py

    // 3. Nothing changed: only the manifest is fetched.
    CHECK(run(g_url, data) == FF_UPDATE_OK);
    CHECK(requested("list.txt.gz") && countGz() == 0);

    // 4. A changed size is downloaded again, nothing else.
    file("readme.txt").data = "new readme, other size";
    publish(2);
    CHECK(run(g_url, data) == FF_UPDATE_OK);
    CHECK(slurp(data + "/readme.txt") == "new readme, other size");
    CHECK(countGz() == 1 && requested("readme.txt.gz"));

    // 5. Bad downloads on a normal update: old file kept, no temp file left, the game may start (FAILED).
    std::string oldOgg = slurp(data + "/Music/m.ogg");
    file("Music/m.ogg").data = noise(60000, 7);
    publish(3);
    std::string good = slurp(g_srv + "/Music/m.ogg.gz");
    struct { const char* what; std::string gz; long long listed; } cases[] = {
        { "corrupt", bad, -1 },
        { "truncated", good.substr(0, good.size() - 8), -1 },
        { "not gzip", "this is not gzip data at all", -1 },
        { "decompresses to fewer bytes than listed", good, 60010 },
        { "decompresses to more bytes than listed", good, 59990 },
        { "trailing garbage", good + "garbage", -1 },
    };
    for (auto& c : cases) {
        file("Music/m.ogg").listed = c.listed;
        publish(3);
        put(g_srv + "/Music/m.ogg.gz", c.gz);
        int rc = run(g_url, data);
        if (rc != FF_UPDATE_FAILED) fprintf(stderr, "case %s: rc %d\n", c.what, rc);
        CHECK(rc == FF_UPDATE_FAILED);
        CHECK(slurp(data + "/Music/m.ogg") == oldOgg);
        CHECK(noTemps(data));
    }
    file("Music/m.ogg").listed = -1;
    publish(3);
    unlink((g_srv + "/Music/m.ogg.gz").c_str());   // 404
    CHECK(run(g_url, data) == FF_UPDATE_FAILED);
    CHECK(slurp(data + "/Music/m.ogg") == oldOgg);
    publish(3);
    put(g_srv + "/Music/m.ogg.gz", gz(file("Music/m.ogg").data.substr(0, 30000)) + gz(file("Music/m.ogg").data.substr(30000)));
    CHECK(run(g_url, data) == FF_UPDATE_OK);   // concatenated gzip members are fine
    CHECK(slurp(data + "/Music/m.ogg") == file("Music/m.ogg").data);

    // 6. Server down: error, data untouched. On a first install: do not start.
    std::map<std::string, std::string> before, after;
    snap(data, "", before);
    file("readme.txt").data = "would change";
    publish(4);
    CHECK(run("http://127.0.0.1:1", data) == FF_UPDATE_FAILED);
    snap(data, "", after);
    CHECK(before == after);
    CHECK(run("http://127.0.0.1:1", g_dir + "/fresh/Data") == FF_UPDATE_QUIT);
    CHECK(exists(g_dir + "/fresh/Data/.ffupdate-incomplete"));
    CHECK(run(g_url, "") == FF_UPDATE_FAILED);
    // Only http/https.
    CHECK(run("ftp://127.0.0.1/x", data) == FF_UPDATE_FAILED);
    CHECK(run("file:///etc", data) == FF_UPDATE_FAILED);
    CHECK(run("http://127.0.0.1:1/a b", data) == FF_UPDATE_FAILED);
    snap(data, "", after);
    CHECK(before == after);
    file("readme.txt").data = "new readme, other size";

    // 7. Hostile manifest entries are refused; the rest of the update still runs.
    mkdirs(outside);
    put(outside + "/target.txt", "outside target");
    symlink(outside.c_str(), (data + "/link").c_str());            // directory symlink leaving the data folder
    symlink((outside + "/target.txt").c_str(), (data + "/readme2.txt").c_str());   // file symlink leaving it
    symlink("Data", (data + "/alias").c_str());                    // directory symlink staying inside: allowed
    g_set.push_back({ "", "readme2.txt", "replaces the symlink" });
    g_set.push_back({ "link", "pwned.txt", "escaped" });
    g_set.push_back({ "link\\deeper", "pwned2.txt", "escaped" });
    g_set.push_back({ "alias", "a.txt", "through an inside symlink" });
    std::string abs = g_dir + "/evil3.txt";
    g_extra = " Y:\\RESCLIENT\r\n"
              "2026-12-04  12:21a                 5 ..\\..\\evil1.txt\r\n"
              "2026-12-04  12:21a                 5 ../evil1b.txt\r\n"
              "2026-12-04  12:21a                 5 " + abs + "\r\n"
              "2026-12-04  12:21a                 5 C:evil4.txt\r\n"
              "2026-12-04  12:21a                 5 ev" + std::string(1, '\0') + "il5.txt\r\n"
              "2026-12-04  12:21a       99999999999 huge.bin\r\n"
              " Y:\\RESCLIENT\\..\r\n"
              "2026-12-04  12:21a                 5 evil2.txt\r\n"
              " Y:\\RESCLIENT\\Data\\..\\..\r\n"
              "2026-12-04  12:21a                 5 evil6.txt\r\n"
              " Y:\\OTHER\r\n"
              "2026-12-04  12:21a                 5 evil7.txt\r\n";
    publish(5);
    for (const char* n : { "evil1.txt", "evil1b.txt", "evil2.txt", "evil6.txt", "evil7.txt" }) {
        put(g_dir + "/" + n + ".gz", gz("EVIL!"));        // what a naive client would fetch and write
        put(g_dir + "/install/" + n + ".gz", gz("EVIL!"));
    }
    put(g_srv + "/C:evil4.txt.gz", gz("EVIL!"));
    put(g_srv + "/huge.bin.gz", gz("EVIL!"));
    int rc = run(g_url, data);
    CHECK(rc == FF_UPDATE_OK);
    CHECK(slurp(outside + "/target.txt") == "outside target");
    std::map<std::string, std::string> out;
    snap(outside, "", out);
    CHECK(out.size() == 1);                                         // no pwned.txt, no deeper/
    CHECK(isFile(data + "/readme2.txt") && slurp(data + "/readme2.txt") == "replaces the symlink");
    CHECK(slurp(data + "/Data/a.txt") == "through an inside symlink");
    for (const char* n : { "/evil1.txt", "/evil1b.txt", "/evil2.txt", "/evil3.txt", "/evil6.txt", "/evil7.txt",
                           "/install/evil1.txt", "/install/evil2.txt", "/install/evil6.txt" })
        CHECK(!exists(g_dir + n));
    CHECK(!exists(data + "/C:evil4.txt") && !exists(data + "/huge.bin") && !exists(data + "/ev"));
    CHECK(!requested("link/pwned.txt.gz") && !requested("huge.bin.gz"));
    log = slurp(g_dir + "/install/update.log");
    int refused = 0;
    for (size_t p = 0; (p = log.find("refused manifest entry", p)) != std::string::npos; p++) refused++;
    CHECK(refused == 10);   // evil1, evil1b, absolute, C:, NUL, huge, evil2, evil6, link/pwned, link/deeper/pwned2
    if (refused != 10) fprintf(stderr, "refused %d entries:\n%s\n", refused, log.c_str());

    printf("update tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail != 0;
}
