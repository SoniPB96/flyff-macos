# DC kit – what the Dragon Crusade client needs beyond the v19 base

The Dragon Crusade (DC) client is a customized build of the same v15–19 code line this port targets
(github.com/domz1/SourceFlyFF). We do **not** have DC's source. The DC admin will compile his own tree
against this port. Everything here must therefore expose the **exact Windows SDK names, signatures,
constants and class layouts** his unchanged code uses, and implement the behaviour on macOS.

Evidence for the list below: the import table and strings of DC's `Neuz.exe` (build "rel1550"),
minus every function the v19 base sources already use. Functions that only the statically linked MFC
or MSVC CRT pull in (Fls*, Tls*, thread pool, printing, OLE container) are not listed.

## Gap list

| Package | Windows API DC uses | macOS backing |
|---|---|---|
| `img` | GDI+ flat API (26 functions, see below) + the `Gdiplus::` C++ wrapper classes; WIC (`WICConvertBitmapSource`, `IWICImagingFactory` via `CoCreateInstance`); `AlphaBlend` | stb_image + the port's GDI |
| `mss` | Miles Sound System stream API: `AIL_startup`, `AIL_shutdown`, `AIL_open_digital_driver`, `AIL_close_digital_driver`, `AIL_set_digital_master_volume_level`, `AIL_open_stream`, `AIL_close_stream`, `AIL_start_stream`, `AIL_pause_stream`, `AIL_service_stream`, `AIL_set_stream_loop_count`, `AIL_stream_status`, `AIL_last_error` | miniaudio (+ stb_vorbis) |
| `sys` | shlwapi `Path*`, shell32 subset, registry **writes**, UxTheme, OLEACC, XInput (loaded with `LoadLibrary`/`GetProcAddress` from `xinput1_4/1_3/9_1_0.dll`), `DiscordCreate`, a built-in module table for `LoadLibrary`/`GetProcAddress` | SDL3 gamepad, NSWorkspace, a file-backed registry |
| `fx` | `D3DXCreateEffect`, `D3DXCreateEffectFromFileA`, `D3DXCreateEffectFromResourceA`, `ID3DXEffect`; `D3DXFloat32To16Array`, `D3DXFilterTexture`, `D3DXLoadSurfaceFromFileInMemory` | own fx_2_0 binary loader on top of DXVK's D3D9 |
| `kext` | the rest of DC's kernel32 imports: W file/module wrappers, `GetVolumeInformationA` (volume serial), file mappings, thread-pool timers and waits, `InitOnce`, SLists, NLS (`GetLocaleInfoW`, `CompareStringW`, `LCMapStringW`), `VerifyVersionInfoA`, `FormatMessageA`, `WriteProcessMemory` (own process, refuses unmapped pages) | POSIX, mach, GCD, `gethostuuid()` |
| `msvc` | MSVC compiler surface: `<intrin.h>`/`<xmmintrin.h>`… SSE through SSE4.2, `_Interlocked*`, `_BitScan*`, `__cpuid`, SEH `__try`/`__except`/`__finally`, the `*_s` CRT, `_set_invalid_parameter_handler` | sse2neon 1.9.1 (MIT), C++ exceptions |
| `user2` | `MsgWaitForMultipleObjects(Ex)`, `GetLastInputInfo`, `GetWindowThreadProcessId`, monitors (`MonitorFrom*`, `GetMonitorInfo`, `EnumDisplayMonitors`, `EnumDisplayDevices`), `Get/SetDeviceGammaRamp`, `UpdateLayeredWindow`, `FlashWindowEx`, `EnumWindows`, `OleInitialize`, MFC `AfxBeginThread`/`CWinThread` | SDL3, CoreGraphics, AppKit (`NSProcessInfo` activity, Dock bounce) |
| `update` | DC's launcher/patcher (`AlternativePatcher.exe`): `<url>/list.txt.gz` manifest, files as `<path>.gz`, compared by size | libcurl + zlib from the macOS SDK, Cocoa progress window |
| `web` | WebView2: `CreateCoreWebView2EnvironmentWithOptions`, `GetAvailableCoreWebView2BrowserVersionString` (loaded dynamically from `WebView2Loader.dll`), environment / controller / core webview, handlers `…EnvironmentCompletedHandler`, `…ControllerCompletedHandler`, `…NewWindowRequestedEventHandler` | WKWebView inside the SDL window |

GDI+ flat functions DC imports: `GdiplusStartup`, `GdiplusShutdown`, `GdipAlloc`, `GdipFree`,
`GdipCreateBitmapFromFile`, `GdipCreateBitmapFromFileICM`, `GdipCreateBitmapFromStream`,
`GdipCreateBitmapFromStreamICM`, `GdipCreateBitmapFromScan0`, `GdipCreateBitmapFromHBITMAP`,
`GdipBitmapLockBits`, `GdipBitmapUnlockBits`, `GdipCloneImage`, `GdipDisposeImage`, `GdipGetImageWidth`,
`GdipGetImageHeight`, `GdipGetImagePixelFormat`, `GdipGetImagePalette`, `GdipGetImagePaletteSize`,
`GdipGetImageGraphicsContext`, `GdipCreateFromHDC`, `GdipDeleteGraphics`, `GdipDrawImageI`,
`GdipDrawImageRectI`, `GdipSetInterpolationMode`.

Known DC content that uses these: the shop window `CWndWebView2Shop`
(`https://system.dragon-crusade.one/Login.php?p=Donate`), the HQ water/grass/weather effects
(`SFX\shader\WaterHQ.fxo`, `Grass.fxo`, `Weather.fxo`), PNG item icons, Miles music streams (`mssogg.asi`).

## Status (2026-12-20)

All nine packages are implemented and wired in (`compat/ff_win32.h` includes `ff_api_sys.h`, `ff_api_img.h`,
`ff_api_mss.h`, `ff_api_kext.h`, `ff_api_msvc.h`, `ff_api_user2.h`; `update` through `ff_update.h` in `app_main.cpp`; WebView2 is reached through `<WebView2.h>` after
`deps/fetch_webview2.sh`). Full build links (295 game + 73 port objects); every suite in `tests/run_*_test.sh` and
`make -C tests smoke` passes; the client renders the login screen headless and in a real window on Metal
(M5 Pro, KosmicKrisp).

| Package | Test | Result | What the DC admin must know |
|---|---|---|---|
| `fx` | `tests/run_fx_test.sh` | 217/0; DC's `Grass.fxo` (2 techniques) and `WaterHQ.fxo` (6) load and render every technique | Precompiled `.fxo` only – HLSL source (`WaterRipple.fx`) fails cleanly, as under Wine. `Weather.fxo` untested: run once with `FF_FX_DUMP=1`. Preshaders with relative addressing, indexed state selectors and effect pools are unsupported (logged). Constants are re-sent on every `CommitChanges` (no dirty tracking). |
| `web` | `tests/run_web_test.sh` (+ `run_web_gui_test.sh` in a real Terminal) | 123/0 headless | Engine is WebKit with Safari's user agent. WRL/WIL helpers (`Callback<>`, `ComPtr`, `Make<CoreWebView2EnvironmentOptions>`) are not provided – hand-written handlers work. Later interface versions (`ICoreWebView2_N`) answer E_NOINTERFACE. userDataFolder is ignored (WebKit default store). Do not keep a copy of `WebView2.h` next to the client sources. Real-window test passed on 2026-12-20: navigation, ExecuteScript, messages in both directions, NewWindowRequested. |
| `img` | `tests/run_img_test.sh` | 147/0 | Palette images are expanded (no indexed formats); 96 dpi always; drawing only into memory-DC DIB sections; bilinear instead of bicubic. |
| `mss` | `tests/run_mss_test.sh` | 55/0, plays the game's own `Music2.cpp` and real `.ogg` music | Miles 8.0b semantics. RAD's `mss.h` does not compile on macOS – `ff_api_mss.h` takes its include guards (`MSS_H`, `MSS_VERSION`). To use the client's own `_Common/Music2.cpp` instead of the port's `sound_music.cpp`, swap them in `build/sound.exclude` / `build/sound.sources`. |
| `sys` | `tests/run_sys_test.sh` | 261 + 20 + 31 / 0 | `GetProcAddress` returns `void*` (cast before calling). Discord reports "not running". XInput has no guide button (ordinal 100). Registry is a per-user file; `vssym32.h`/`vsstyle.h` are empty. |
| `kext` | `tests/run_kext_test.sh` | 308/0 + 8 serial checks | Volume serial of `C:`: FNV-1a of the Mac's IOPlatformUUID, stable per machine; overrides `FF_VOLUME_SERIAL`, then `~/Library/Application Support/<exe>/volume_serial` (hex, Wine's `.windows-serial` format). Compare/LCMap use code-point order, not Windows' linguistic sort; 16 locales. File mappings and named objects are process-local. `RtlUnwind` aborts; `SetUnhandledExceptionFilter` is stored but not hooked to signals. A pipe `ReadFile` blocks until the full count or EOF. WCHAR is 32-bit, so W structs are larger than on Windows. `GetCommandLineA` appends ` sunkist` without arguments (keep in sync with `app_main.cpp`). |
| `msvc` | `tests/run_msvc_test.sh` (`--all-sources` syntax-checks every source) | 196/0 | **SEH does not catch hardware faults** (access violation, divide by zero); `__finally` is skipped by `return`/`break`/`goto` out of `__try` (use RAII). No AVX (`__m256` fails to compile); `__m128` has no `m128_f32` member, index with `v[i]`. CPUID reports GenuineIntel family 6 with SSE4.2/AES/POPCNT. `__rdtsc` is a 1 GHz monotonic clock. `*_s` errors never terminate. Not covered: `strsafe.h`, `mbstring.h`, `fscanf_s`, `__readfsdword`. |
| `user2` | `tests/run_user2_test.sh` (`--gui` in a real Terminal) | 94/0 | `GetActiveWindow`/`GetFocus` return NULL off the UI thread (as on Windows); App Nap is disabled for the process. `GetModuleFileName` honours `FF_MODULE_DIR` (set by `app_main.cpp` to the data folder). Layered windows (DC's splash) are never shown. Gamma changes the whole display; `FF_GAMMA=0` opts out. `EnumWindows` sees only the game's own windows. `AfxBeginThread` has no `CRuntimeClass` overload; no `PostThreadMessage`. |
| `update` | `tests/run_update_test.sh` (local mock server) | 92/0; DC's real `list.txt` parses identically to `dc-patch.py` (1367 entries) | Set once: `tools/make_app.sh --update-url http://patch.dragon-crusade.one/DragonCrusade/Resclient` (Info.plist `FFUpdateURL`; env `FF_UPDATE_URL` overrides, empty disables). Every start updates `~/Library/Application Support/<app>/Data` (4 parallel downloads, temp file + atomic rename, gzip and size verified); a window appears only when something downloads. Windows binaries (`kSkipExt` in `compat/src/update.cpp`) are never fetched, nothing is deleted. Server down: the game starts with what it has; a failed first install or Cancel quits. Compared by size only, like DC's launcher. Plain http has no integrity check, prefer https. Manifest paths that are absolute, contain `..`, or escape through symlinks are refused. Names are decoded as cp1252 (DC's list header is cp1252, not cp850). Log: `<data folder>/../update.log`. The Cocoa window has not been seen on screen yet. |


## Shipping the app

```sh
xcrun notarytool store-credentials dc-notary --apple-id <id> --team-id <TEAM> --password <app-specific pw>  # once
tools/make_app.sh --name "Dragon Crusade" --id one.dragon-crusade.client --version 15.5 --icon dc.icns \
  --update-url http://patch.dragon-crusade.one/DragonCrusade/Resclient \
  --sign "Developer ID Application: <Name> (<TEAM>)" --dmg --notarize dc-notary
```

- A Developer ID signature always uses the hardened runtime; every bundled library is signed separately, inside out
  (notarization rejects `--deep`). No entitlements are needed: all libraries carry the same Team ID, KosmicKrisp
  compiles shaders out of process (no JIT), and outgoing network is only restricted by App Sandbox, which is not used.
- `--hardened` builds the same layout with an ad hoc signature for local testing; it adds only
  `com.apple.security.cs.disable-library-validation`, because ad hoc signatures have no Team ID. Lavapipe (the
  headless test driver) needs JIT and therefore does not run in a hardened app; test hardened builds on Metal.
- Without game data the app now stops with "Game data missing" instead of letting `CResFile::ScanResource` walk the
  disk from `/` (Finder's working directory).
- Notarization needs an Apple Developer account (99 USD/year). Without it the ad hoc signed app still runs, but a
  browser download is blocked on first start: since macOS 15 players allow it once in System Settings → Privacy &
  Security → "Open Anyway" (or `xattr -dr com.apple.quarantine <app>`). Downloads via curl or a script are not
  quarantined and open without a prompt.

## Rules for working on a package (in addition to README.md)

- **One owner per file.** Only touch the files your package lists. New sources go into your own
  `build/<package>.sources`. New declarations go into your own `compat/ff_api_<package>.h`, forwarding
  headers named like the SDK header (`compat/gdiplus.h`, `compat/wincodec.h`, …) are two-line forwarders
  to it, like the existing ones.
- Never edit game sources (`../SourceFlyFF`), never run the top-level `make` while other packages are being
  worked on – build and test only through your own `tests/run_<package>_test.sh`, which writes into
  `build/<package>/`.
- Headless only: no window server, no GPU, no Metal shader compiler in the shells we work in.
  Rendering tests use lavapipe (`deps/vk/icd.d/lvp_icd.json`) and `SDL_VIDEODRIVER=offscreen`.
- Write implementations from the public API documentation. **Do not copy code from Wine, ReactOS or
  any other (L)GPL project.**
- DC test data (not part of this repository, tests must skip cleanly when it is missing):
  `../dc-testdata/fx/WaterHQ.fxo`, `Grass.fxo` (compiled fx_2_0), `WaterRipple.fx` (HLSL source).
