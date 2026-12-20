# Building your own client for macOS with this port

For server owners who have a customized client of the v15–19 code line (domz1/SourceFlyFF lineage). Your code
stays private: you run every step yourself, locally or on your own GitHub runner. What this repository gives you:

| Piece | What it does |
|---|---|
| `compat/` | Win32/MFC/D3DX/sound/network replacements. Your game code compiles against them unchanged. |
| `game-source.ctx.patch` | The few edits the base game needs (all inside `#ifdef FF_MACPORT`, Windows build unaffected). |
| `tools/integrate.sh` | Applies that patch to **your** tree, derives the source list from **your** `.vcxproj`, builds, and writes a to-do list. |
| `tools/make_app.sh` | Packs the result into a self-contained `.app` (all libraries bundled, runs without Homebrew). |
| `ci/macos-client.yml` | GitHub Actions template that builds the app from your private repo. |
| `DC-KIT.md` | The Windows APIs a customized client typically adds (GDI+, WIC, WebView2, D3DX effects, Miles, XInput, …) and their macOS implementations. |
| `CLAUDE.md` | Rules for an AI agent finishing the integration. |

## 1. Prerequisites (once)

Apple Silicon Mac (or the GitHub runner), Xcode command line tools, Homebrew:

```sh
brew install sdl3 pkg-config mesa vulkan-loader
git submodule add <url of this repository> macport     # inside your client repository
cd macport && deps/build_dxvk.sh && deps/setup_vulkan_runtime.sh && deps/fetch_lua.sh && deps/fetch_webview2.sh
```

## 2. Integrate (one command)

From your repository root, with a clean working tree:

```sh
macport/tools/integrate.sh --repo . --src Source --vcxproj Source/Neuz/Neuz.vcxproj --config "Release|Win32" --autofix
```

It works on a new branch `macport` and commits nothing. `--autofix` (`tools/autofix.sh`) then makes the same
mechanical edits the base got, on your own code: loop variables used after their `for`, temporaries passed by
non-const reference (`FF_LV`), `CString` through `...` (`(LPCTSTR)`), implicit `int`, pointers kept in 32-bit
values (`FF_P2D`/`FF_D2P`) and `(int)p1 - (int)p2`. All edits are byte-exact (CP949 stays CP949), limited to your
source tree, written to one reviewable diff, and running it again changes nothing. Pointer casts the base keeps on
purpose (`tools/ptr_baseline.txt`, file + hash of the line, no code) are neither touched nor reported.

Result: `MACPORT-INTEGRATION.md` with

1. **rejected patch hunks** (`*.rej`), with how many of their hunks the autofix already covered,
2. **autofix**: errors and pointer casts before/after, the diff, and what is left by hand with `file:line`
   (casts used in address arithmetic or `-1` compares, `static_cast`/functional casts, fatal errors),
3. **sources** your project has that the base does not, **defines/include dirs** your project adds,
4. **compiler errors grouped by file** and **missing Windows functions** at link time.

Fatal errors (a missing header) hide the rest of a file. Fix them and run the autofix again on its own:
`macport/tools/autofix.sh --src Source --sources macport-sources.txt`.

Pass `FF_SRC`/`FF_SOURCES` to `make` as environment variables (as below), not as `make` arguments: macOS's
make 3.81 does not hand arguments to the Makefile's source-list step, which then builds the port's own base tree.

Tested on a simulated customized tree (upstream base; port edits of 5 base files blocked by changed context lines,
so all their 173 hunks were rejected; two new DC-style sources): 226 compiler errors → 6; of 117 pointer casts 112
were wrapped and 5 reported with file:line (address arithmetic, a `-1` compare, functional casts); 164 of the 173
rejected hunks done by the autofix, for the two largest files byte-identical to the hand-made port. Left by hand:
9 hunks (`#ifdef FF_MACPORT` code, `&v[i]` as an iterator, a const cast), one `__asm` block, one missing header
(after fixing it, a second autofix run handled the rest of that file).

## 3. Finish the to-do list

Work through `MACPORT-INTEGRATION.md` – fatal errors, rejected hunks, compiler errors, manual pointer casts,
missing Windows functions – re-running `FF_SRC=$PWD/Source FF_SOURCES=$PWD/macport-sources.txt make -C macport -k`
until it links. With an AI agent: point it at `macport/CLAUDE.md` and the report – the rules there keep it from
changing game behaviour or the network format.

Typical work in a customized client:

- Windows-only code you added (browser windows, Discord, crash reporters, anti-cheat checks): either it compiles
  against the shims listed in `DC-KIT.md`, or guard it with `#ifndef FF_MACPORT`.
- New Windows API calls: add them to `compat/` (see README.md), not as `#ifdef`s spread over game code.

## 4. Test

```sh
cd <your client data folder>      # the folder with your .ini, Data/, Theme/ …
FF_AUTOSHOT=10,30 FF_AUTOSHOT_DIR=/tmp/shots SDL_VIDEODRIVER=offscreen \
  VK_DRIVER_FILES=<repo>/macport/deps/vk/icd.d/lvp_icd.json <repo>/macport/build/Neuz      # headless screenshots
FF_SRC=… FF_SOURCES=… make -C <repo>/macport run DATA=<your client data folder>          # real window, Metal GPU
```

## 5. Ship

```sh
macport/tools/make_app.sh --name "Your Server" --id com.example.client --sign "Developer ID Application: …"
xcrun notarytool submit … && xcrun stapler staple "build/app/Your Server.app"
```

Without a Developer ID the app is signed ad hoc: it runs on the machine that built it, other users have to
allow it once in System Settings → Privacy & Security. The app looks for the game data in
`~/Library/Application Support/<app name>/Data` (or `Contents/Resources/Data` if you bundle it with `--data`).
A macOS updater for your patch server is not part of this repository yet.

Automated builds: copy `ci/macos-client.yml` to `.github/workflows/` of your private repository.
