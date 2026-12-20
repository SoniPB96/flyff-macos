// Process entry: main() -> the game's WinMain (Neuz/NeuzMsgProc.cpp).
#include <string>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>
#include "ff_update.h"

extern "C" int _NSGetExecutablePath(char* buf, uint32_t* size);   // <mach-o/dyld.h>; not included after ff_prefix.h

bool ff_user_sdl();
int APIENTRY WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdLine, int show);

static bool exists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }
static std::string g_data;   // the data folder setupBundle() chose (may not exist yet)

// Inside an .app built by tools/make_app.sh: point the Vulkan loader at the bundled Metal driver and
// start in the game data folder. Explicit environment variables (make run / run-headless) always win.
static void setupBundle() {
    char exe[4096]; uint32_t n = sizeof exe;
    if (_NSGetExecutablePath(exe, &n) != 0) return;
    std::string path(exe);
    size_t pos = path.rfind("/Contents/MacOS/");
    if (pos == std::string::npos) return;
    std::string contents = path.substr(0, pos) + "/Contents";
    std::string icd = contents + "/Resources/vulkan/icd.d/kosmickrisp_icd.json";
    if (exists(icd)) setenv("VK_DRIVER_FILES", icd.c_str(), 0);
    const char* home = getenv("HOME");
    if (home && !getenv("DXVK_SHADER_CACHE_PATH")) {
        std::string cache = std::string(home) + "/Library/Caches/FlyffMacport";
        mkdir(cache.c_str(), 0755);
        setenv("DXVK_SHADER_CACHE_PATH", cache.c_str(), 0);
        setenv("DXVK_LOG_PATH", cache.c_str(), 0);
    }
    // Game data: FF_DATA, else Resources/Data inside the bundle, else ~/Library/Application Support/<app>/Data.
    std::string data;
    if (const char* d = getenv("FF_DATA")) data = d;
    else if (exists(contents + "/Resources/Data")) data = contents + "/Resources/Data";
    else if (home) {
        std::string app = path.substr(0, pos);
        app = app.substr(app.rfind('/') + 1);
        if (app.size() > 4 && app.compare(app.size() - 4, 4, ".app") == 0) app.resize(app.size() - 4);
        data = std::string(home) + "/Library/Application Support/" + app + "/Data";
    }
    g_data = data;
    if (!data.empty() && exists(data)) chdir(data.c_str());
}

int main(int argc, char** argv) {
    setupBundle();
    // DC kit "update" (compat/ff_update.h): refresh the data folder from the patch server in Info.plist FFUpdateURL
    // (tools/make_app.sh --update-url) or FF_UPDATE_URL. Never for data inside the bundle: that would break the
    // app's signature. Runs before FF_MODULE_DIR is taken from the working directory below.
    if (const char* url = ff_update_url()) {
        char here[4096];
        std::string dir = !g_data.empty() ? g_data : getcwd(here, sizeof here) ? here : "";
        if (!dir.empty() && dir.find(".app/Contents/") == std::string::npos) {
            ff_user_sdl();   // NSApp for the progress window (none with SDL_VIDEODRIVER=offscreen)
            if (ff_run_update(url, dir.c_str()) == FF_UPDATE_QUIT) return 1;
            chdir(dir.c_str());   // a first install created the folder only now
        }
    }
    // Inside an .app the working directory is "/" when started from Finder. Without the data folder the client's
    // resource scan (CResFile::ScanResource) would walk the whole disk, so stop here with a clear message.
    if (!g_data.empty() && !exists(g_data)) {
        std::string msg = "Game data not found.\n\nExpected folder:\n" + g_data +
                          "\n\nStart again with an internet connection, or copy the game data there.";
        MessageBoxA(NULL, msg.c_str(), "Game data missing", MB_OK | MB_ICONERROR);
        return 1;
    }
    // Windows clients often SetCurrentDirectory() to their exe folder (DC's crash handler does, first thing in
    // WinMain). Here the binary is not in the data folder, so GetModuleFileName(NULL) reports
    // <FF_MODULE_DIR>\Neuz.exe and that call keeps us where we are.
    char cwd[4096];
    if (!getenv("FF_MODULE_DIR") && getcwd(cwd, sizeof cwd)) setenv("FF_MODULE_DIR", cwd, 1);
    setenv("DXVK_WSI_DRIVER", "SDL3", 0);   // must be set before the first Direct3DCreate9 (InitApp)
    // The Windows launcher starts Neuz.exe with "sunkist" (ParseCmdLine rejects anything else); default to it.
    std::string cmd;
    for (int i = 1; i < argc; i++) {
        if (strncmp(argv[i], "-psn_", 5) == 0) continue;   // Finder adds a process serial number argument
        if (!cmd.empty()) cmd += ' ';
        cmd += argv[i];
    }
    if (cmd.empty()) cmd = "sunkist";
    ff_user_sdl();
    // The exe's own module handle, so GetModuleFileName(hInstance, ...) works like GetModuleFileName(NULL, ...).
    return WinMain((HINSTANCE)GetModuleHandle(NULL), nullptr, (LPSTR)cmd.c_str(), SW_SHOWNORMAL);
}
