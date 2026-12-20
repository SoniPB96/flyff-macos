// update package (DC kit): keeps the game data current from DC's patch server, like the Windows launcher.
// Protocol: GET <base>/list.txt.gz (gzip'd Windows "dir /s" listing, first line "ver: N"), then
// GET <base>/<path>.gz for every file whose local size differs. Files are never deleted; Windows binaries
// (see kSkipExt in compat/src/update.cpp) are never downloaded.
// Plain C++ interface: safe to include from prefix-compiled code (no system headers, no `long`).
#pragma once

#define FF_UPDATE_OK     0   // data is current
#define FF_UPDATE_FAILED 1   // update failed or incomplete; existing data kept, the game may start
#define FF_UPDATE_QUIT   2   // do not start the game: first install failed, or the player cancelled

// Patch server base URL: env FF_UPDATE_URL (set but empty = updates off), else the main bundle's
// Info.plist key FFUpdateURL. NULL when none is configured.
const char* ff_update_url();

// Brings dataDir (created if missing) up to date from baseUrl (http/https only). Never aborts or exits.
// Shows a small Cocoa progress window only when something must be downloaded and NSApp exists (call it
// after SDL's video init, on the main thread); FF_UPDATE_HEADLESS=1 or no NSApp: stderr only.
// Log of the last run: <dataDir>/../update.log.
int ff_run_update(const char* baseUrl, const char* dataDir);
