# Instructions for AI agents working with this port

You are porting a FlyFF client (v15–19 lineage, possibly heavily customized) to native macOS arm64 using this
repository. Read `README.md` (rules), `DC-KIT.md` (extra Windows APIs and their status) and, when integrating a
private tree, the `MACPORT-INTEGRATION.md` that `tools/integrate.sh` wrote into it.

## Non-negotiable

- **Never change game behaviour, the network/packet format, file formats or server code.** The client must stay
  wire-compatible with the existing server.
- **Keep the Windows build working.** Mac-only code goes inside `#ifdef FF_MACPORT`; prefer edits valid for MSVC.
- Game sources are often **CP949 with CRLF**: edit them only with `tools/bsub.py` (byte-exact replace). Never open
  and re-save them with a tool that re-encodes.
- `long` is redefined to `int` after the system headers (`compat/ff_prefix.h`), so `long` is 32 bit in game code,
  as on Windows. Never write `long` in `compat/`; include new system headers only through the list in `ff_prefix.h`.
- A missing Windows API belongs in `compat/` (declaration in the matching `compat/ff_api_<area>.h`, implementation in
  `compat/src/`), not as scattered `#ifdef`s in game code. Wrap new structs/typedefs in `FF_HAVE_<NAME>` guards.
- **Never change the `compat/` API surface to make the client's code compile** (a signature, type or constant)
  before checking `DC-KIT.md`: the API may already exist in another package, and names, signatures and layouts must
  stay exactly the Windows SDK's. If the client's code is what deviates from the SDK, fix the client's code.
- Do not copy code from Wine, ReactOS or other (L)GPL projects.

## Pointers in 32-bit values

A pointer is 64 bit here, but the game keeps pointers in `DWORD`/`int` fields, list item data and packets. Those
keep their size; the casts go through a table: `(DWORD)FF_P2D(p)` stores, `(T*)FF_D2P(dw)` reads back.

- The number is a **handle, not an address**: same pointer → same number, NULL → 0, values below 4 GB pass
  through unchanged (integers parked in pointers keep working). Never do arithmetic, bit tests (`& 3`), ordering
  compares or `== -1` on it. The table never shrinks.
- If the integer is not stored anywhere 32-bit (a temporary, a local), do not use the table: write `(char*)p + n`,
  `(char*)a - (char*)b`, `DWORD_PTR`/`INT_PTR`/`UINT_PTR`, `h != INVALID_HANDLE_VALUE`.
- On Windows both macros expand to their argument (`_Common/DefineCommon.h`): the Windows build is unchanged.

## Integration loop (cheap in tokens – follow it)

1. `tools/integrate.sh … --autofix` once (see INTEGRATION.md). Read only the report, not the whole tree. The
   autofix already did the mechanical work on the client's own code (for-scope hoisting, `FF_LV`, `(LPCTSTR)`,
   implicit int, `FF_P2D`/`FF_D2P`, pointer differences); its diff is named in the report.
2. Work through the report in this order:
   1. **Fatal errors** (missing headers): fix them, then re-run `tools/autofix.sh --src <src> --sources
      <repo>/macport-sources.txt` – a fatal error hid the rest of that file from the fixers. Re-running is safe.
   2. **Rejected hunks** (`*.rej`): delete the ones marked "all done". For the others apply the intent of the hunks
      the autofix did not cover (usually `#ifdef FF_MACPORT` blocks) to the changed code, then delete the .rej.
   3. **Compiler errors**: `FF_SRC=<src> FF_SOURCES=<repo>/macport-sources.txt make -C macport -k -j 2>&1 | grep -E
      "error:|referenced from" | head -40` – fix the **first** error per file, rebuild, repeat. Do not read full logs.
      (Environment variables, not make arguments: make 3.81 would build the port's base tree instead.)
   4. **Manual pointer casts** (file:line + what to do), with the rules above.
   5. **Undefined symbols** at link: a Windows API → implement it in `compat/` (check `DC-KIT.md` first – it may
      exist already under another package); a Windows-only feature (anti-cheat, crash uploader, tray icon, inline
      `__asm`) → guard the code with `#ifndef FF_MACPORT`.
3. After a batch of manual fixes re-run `tools/autofix.sh`: code that parses now may hold more mechanical cases.
   Do not hand-edit what a fixer can do.
4. Verify visually without a window: `FF_AUTOSHOT=10,30 FF_AUTOSHOT_DIR=/tmp/shots` + `SDL_VIDEODRIVER=offscreen`
   + `FF_AUDIO_BACKEND=null` + lavapipe (`deps/vk/icd.d/lvp_icd.json`), then look at the PNGs.
5. Run `tests/run_*_test.sh` after changing anything in `compat/` or `tools/`.

## Environment notes

- Shells started inside some terminal multiplexers on macOS cannot reach the window server or Metal's shader
  compiler: real-window/GPU runs (`make run`) must then be started by the user from a normal Terminal.
- `brew install` may fail in such shells; the `deps/` scripts avoid installing anything system-wide.
