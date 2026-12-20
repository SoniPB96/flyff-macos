# FlyFF client – native macOS (arm64) port layer

The game code in `../SourceFlyFF/Program` stays as close to the original as possible. This folder
replaces what sits underneath it: Win32, MFC utility classes, D3DX, Direct3D 9 (through DXVK),
windowing, text, sound and sockets.

## Setting up from a fresh clone

```sh
# expected layout:  <somewhere>/SourceFlyFF/Program   (game sources, patched - see game-source.patch)
#                   <somewhere>/macport               (this folder)
# a game tree elsewhere:  make PROG=/path/to/Program   and   export FF_SRC=/path/to/Program   for tools/
brew install sdl3 pkg-config          # prerequisites: Xcode command line tools, Homebrew
deps/build_dxvk.sh                    # DXVK 3.2.1 (D3D9 -> Vulkan), built natively into deps/dxvk-install
deps/setup_vulkan_runtime.sh          # Vulkan loader + drivers into deps/vk (or: brew install mesa vulkan-loader)
deps/fetch_lua.sh                     # Lua 5.1.5 sources into deps/lua-5.1.5
git -C ../SourceFlyFF apply --unidiff-zero ../macport/game-source.patch   # once, on an unmodified base tree
make -j10                             # -> build/Neuz
```

`game-source.patch` is a zero-context diff against github.com/domz1/SourceFlyFF, commit ce48973 (2013-10-15):
it holds only the changed lines. The game sources themselves are not part of this repository.

## Layout

| Path | What |
|---|---|
| `cflags.txt` | Compiler flags for every client source (one per line) |
| `sources.txt` | The 302 sources of `Neuz.vcxproj` (configuration `NoGameguard`) |
| `compat/ff_prefix.h` | Force-included first in every translation unit |
| `compat/ff_win32.h`, `ff_win32_api.h`, `ff_afx.h` | Win32 types/API declarations, MFC utility classes |
| `compat/ff_api_<area>.h` | Extra declarations, one owner per file |
| `compat/<name>.h` (two lines) | Forwarders so `#include <windows.h>` etc. resolve to the prefix |
| `compat/src/` | Implementations (`.cpp`, or `.mm` for Cocoa) |
| `compat/third_party/` | Vendored single-header libraries |
| `deps/` | DXVK 3.2.1 built natively (`dxvk-install/`), Vulkan loader + drivers (`vk/`) |
| `tests/` | Headless tests; `make -C tests smoke` renders a D3D9 scene through DXVK |
| `tools/` | `check.sh` (syntax-check sources), `cc.sh` (compile one file), `agg.py`, `bsub.py` |

## Rules that are easy to get wrong

1. **`long` is 32 bit in game code.** `ff_prefix.h` ends its system-header block with
   `#define long int`, because packets, files, hashes and CRCs assume Windows' integer model.
   - Never write `long` in `compat/` headers; use `int32_t`/`int64_t`/`intptr_t`.
   - A system header that is first included *after* that define breaks. Add it to the list in
     `ff_prefix.h` instead of including it elsewhere.
   - `.mm`/Cocoa files are compiled **without** the prefix and expose plain C/C++ functions.
2. **Game sources are CP949 with CRLF.** Edit them only with
   `tools/bsub.py <file> [--all] [--re] <old> <new> ...` (byte-exact; fails if `<old>` is missing).
   Do not open them in an editor that re-encodes.
3. **Keep the Windows build working.** Prefer edits that are valid for MSVC too. Mac-only code goes
   under `#ifdef FF_MACPORT`. Never change behaviour or the wire/file format, and do not touch code
   inside `#ifdef __WORLDSERVER` and other server-only blocks.
4. **Types.** `DWORD`/`ULONG`/`UINT` = `uint32_t`, `LONG`/`HRESULT` = `int32_t`, `BOOL` = `int`,
   `TCHAR` = `char` (MBCS build), `WCHAR` = `wchar_t` (32 bit here), `HANDLE` = `void*`,
   `LPARAM`/`LRESULT`/`*_PTR` = pointer sized. The main window's `HWND` is the `SDL_Window*`.
5. **Declarations.** If the game needs something Win32 that is not declared yet, add it to the
   `ff_api_<area>.h` you own. Wrap every struct/typedef in `#ifndef FF_HAVE_<NAME>` /
   `#define FF_HAVE_<NAME>` so two people adding the same thing cannot collide. Identical function
   prototypes and identical `#define`s may be repeated safely.
6. **Helpers for MSVC-only constructs** (already defined; no-ops on Windows):
   - `FF_LV(expr)` – pass a temporary where a non-const reference is expected.
   - A `CString` passed through `...` needs an explicit `(LPCTSTR)` cast.

## Commands

```sh
tools/check.sh <logdir> '<regex over sources.txt>' [max-errors] [jobs]   # syntax-check, then:
python3 -I tools/agg.py <logdir>                                         # summary of diagnostics
tools/cc.sh compat/src/foo.cpp -c -o build/foo.o                         # compile like the game
make -C tests smoke                                                      # D3D9 through DXVK, headless
```

## Runtime facts (verified with `tests/d3d9_smoke.cpp`)

- Link: `-L deps/dxvk-install/lib -ldxvk_d3d9` plus SDL3; rpaths to that folder, `deps/vk/lib` and
  SDL3's lib folder.
- Environment: `DXVK_WSI_DRIVER=SDL3` (mandatory) and `VK_DRIVER_FILES=deps/vk/icd.d/<driver>.json`
  – `lvp_icd.json` (CPU, works headless) or `kosmickrisp_icd.json` (Metal GPU).
- Texture formats: A8R8G8B8, X8R8G8B8, A4R4G4B4, X4R4G4B4, R5G6B5, A1R5G5B5, X1R5G5B5, A8, L8,
  A8L8, DXT1–5. **Not** R8G8B8 or P8. Depth: D16, D24S8, D24X8.
- `IDirect3DSurface9::GetDC` returns a null HDC.
- DXVK ships D3DX *headers* only; implementations live in `compat/src/d3dx9_*.cpp`.
- Headless screenshots: `FF_AUTOSHOT=10,30,60 FF_AUTOSHOT_DIR=/tmp/shots make run-headless` saves the back buffer as
  `autoshot_<sec>.png` at those seconds (hook `ff_autoshot()` before `Present` in `_DirectX/d3dapp.cpp`).
  Verified 2026-12-20: with the assets of the FlyffPC5 archive the client renders the login screen headless.

## Mass-fix tools for MSVC-only constructs (game sources)

Both are driven by clang diagnostics from a `tools/check.sh <logdir> <regex> 0` run (0 = unlimited
errors) and edit game files in place, byte-exact. Always pass `--only '<regex>'` (paths relative
to `Program/`) so you touch only files you own. Dry run first; add `--apply` to write.

- `tools/fix_forscope.py <logdir> --only '^_Common/'` – loop variable used after its `for`
  (MSVC's old scoping). Hoists the declaration in front of the loop. Run it on a file only while
  that file is untouched by earlier partial fixes of this kind, or when you have read the remaining
  cases: after one loop is hoisted, a use that belongs to a *later* loop with the same variable name
  stops being an error and silently reads the wrong variable. The tool prevents that only when it
  sees all errors of the file in one run.
- `tools/fix_wrap.py <logdir> --only '^_Common/'` – `CString` through `...`, address of a
  temporary, temporary bound to a non-const reference (directly diagnosed cases).

## Status (2026-12-19)

- All 295 client sources compile for arm64 and link with the port layer: `make -j10` → `build/Neuz`
  (0 undefined, 0 duplicate symbols).
- Package tests, all passing: `tests/run_{kernel,net,gdi,d3dx,app,sound,fx,img,mss,sys,web,kext,msvc,user2,update,autofix}_test.sh`, `make -C tests smoke`.
- DC kit (2026-12-20): GDI+/WIC, Miles streams, D3DX effects, WebView2 on WKWebView, XInput, registry writes – see DC-KIT.md and INTEGRATION.md.
- Headless start (`make run-headless`): window and D3D9 device are created, string tables and
  property tables load, the loading thread finishes, and the game starts building the login window.
  It stops there because the repository has no art assets (`Theme\`, `Model\`, `World\`, `Weather\`,
  …): without `Theme\` no fonts exist and the login window cannot be created.
- **Not tested at all:** a real window, the Metal GPU driver (KosmicKrisp), audio output, anything
  past the login window, and a connection to a real server. This shell has no window server.

## Build and run

```sh
make -j10                         # build/Neuz              (OPT="-O0 -g" OBJ=$PWD/build/obj0 for debugging)
make run-headless DATA=/path/to/client/data ARGS=sunkist    # CPU driver, no display
make run          DATA=/path/to/client/data ARGS=sunkist    # real window, from a normal Terminal
```

- The game must be started **in its data folder**, and the first argument must be `sunkist`
  (`main()` supplies it when there are no arguments).
- Server address: `IDS_SERVER_IP` in the resource string table (see `compat/src/user_misc.cpp`),
  overridden by an `ip "<address>"` line in `neuz.ini`.
- Environment: `FF_CODEPAGE` (default 1252), `FF_AUDIO_BACKEND=null` (no sound device),
  `DXVK_WSI_DRIVER=SDL3` and `VK_DRIVER_FILES` are set by the Makefile targets.

## Data files

- Text tables must have Windows line endings (CRLF): the game's parser reads lines up to `\r`.
  A Git checkout on macOS turns 181 of the repository's `Resource` files into LF; convert them back.
- The repository's `Resource` tables do not match the source's `__VER 19`: e.g. `propSkill.txt` lacks
  the three columns read under `__VER >= 18/19`. Use the data of a client that matches the source.
- `.res` archives: the width of the time stamp in the index (4 or 8 bytes) is detected at load time.

## Decisions the server owner has to confirm

- `time_t` in packets is 8 bytes, as a server built with Visual Studio 2005 or later sends it.
  For a server built with Visual Studio 2003 compile with `-DFF_WIRE_TIME32` (4 bytes).
- Game sources not in `Neuz.vcxproj` but needed to link were added to `sources.txt`
  (`_Interface/WndShopCtrl.cpp`, `WndColosseum.cpp`, `WndChangeJobEx.cpp`,
  `WndMonsterInformation.cpp`); `_Common/Colosseum.cpp` is server code and is excluded.

## Changes to the game sources

`game-source.patch` is the complete diff against the base repository (156 files, about 970 changed
lines). Nearly all of it is mechanical and also valid for MSVC:

| Kind | Count | Form |
|---|---|---|
| Temporary passed to a non-const reference, address of a temporary | ~350 | `FF_LV(expr)` |
| `CString` passed through `...` | ~190 | `(LPCTSTR)(expr)` |
| Pointer kept in a 32-bit field | 155 | `(DWORD)FF_P2D(p)` / `(T*)FF_D2P(dw)` |
| Pointer differences through `(int)` casts | 19 | `(int)( (char*)(a) - (char*)(b) )` |
| Loop variable used after its loop | ~130 | declaration hoisted in front of the `for` |
| Mac-only code | 34 places | `#ifdef FF_MACPORT` |

The no-op Windows definitions of the `FF_*` helpers are in `_Common/DefineCommon.h`.

## Known gaps

- IME (Korean/Japanese/Chinese input composition) is stubbed; committed text arrives as `WM_CHAR`.
- The in-game web windows (item shop) open the page in the system browser and do not send the
  account data the Windows client posted.
- Bloom (`blur.fx`) needs an effect compiler and is unavailable; the option is forced off by the game.
- Flying mode re-centres the cursor through the D3D device, which DXVK ignores
  (`_Interface/WndWorld.cpp` ~7701).
- CJK fonts are substituted with macOS fonts of slightly different widths.
- Distribution: no `.app` bundle yet; the Metal Vulkan driver in `deps/vk` links Homebrew libraries.
