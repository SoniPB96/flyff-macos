#!/bin/bash
# Packs build/Neuz into a self-contained, double-clickable macOS app.
#
#   tools/make_app.sh [--bin build/Neuz] [--name "Dragon Crusade"] [--id one.dragon-crusade.client]
#                     [--version 1.0] [--icon icon.icns] [--data <game data folder to copy into the app>]
#                     [--out build/app] [--sign "Developer ID Application: …"] [--hardened]
#                     [--dmg] [--notarize <notarytool keychain profile>] [--update-url http(s)://<patch server>/<dir>]
#
# Bundles every non-system library the client loads (DXVK, SDL3, Vulkan loader, the KosmicKrisp Metal driver
# and their Homebrew dependencies) into Contents/Frameworks and rewrites the load paths, so the app runs on
# Macs without Homebrew. Without --sign the app is signed ad hoc (fine for testing). For distribution:
#   1. once: xcrun notarytool store-credentials dc-notary --apple-id <id> --team-id <TEAM> --password <app pw>
#   2. tools/make_app.sh --sign "Developer ID Application: Name (TEAM)" --dmg --notarize dc-notary
# A Developer ID signature always uses the hardened runtime (required for notarization); --hardened tries the
# same with an ad hoc signature. --dmg also writes <out>/<name>.dmg (signed and notarized with the options above).
# Without --data the app looks for its data in FF_DATA or ~/Library/Application Support/<name>/Data
# (see compat/src/app_main.cpp). --update-url makes every start fetch that folder up to date from the patch
# server (Info.plist key FFUpdateURL; compat/ff_update.h); it excludes --data, the app must not modify itself.
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
BIN="$HERE/build/Neuz" NAME="FlyFF" ID="org.flyff.macport" VER="1.0" ICON= DATA= OUT="$HERE/build/app" SIGN=-
HARDENED=0 DMG=0 NOTARIZE= UPDATE_URL=
while [ $# -gt 0 ]; do
  case $1 in
    --bin) BIN=$2; shift ;; --name) NAME=$2; shift ;; --id) ID=$2; shift ;; --version) VER=$2; shift ;;
    --icon) ICON=$2; shift ;; --data) DATA=$2; shift ;; --out) OUT=$2; shift ;; --sign) SIGN=$2; shift ;;
    --hardened) HARDENED=1 ;; --dmg) DMG=1 ;; --notarize) NOTARIZE=$2; shift ;; --update-url) UPDATE_URL=$2; shift ;;
    *) echo "unknown option $1" >&2; exit 2 ;;
  esac; shift
done
[ -x "$BIN" ] || { echo "no client binary at $BIN – run make first" >&2; exit 1; }
[ -z "$NOTARIZE" ] || [ "$SIGN" != - ] || { echo "--notarize needs --sign \"Developer ID Application: …\"" >&2; exit 2; }
case "$UPDATE_URL" in *[\&\<\>\"\ ]*) echo "--update-url: no & < > \" or spaces" >&2; exit 2 ;; ""|http://*|https://*) ;;
  *) echo "--update-url must start with http:// or https://" >&2; exit 2 ;; esac
[ -z "$UPDATE_URL" ] || [ -z "$DATA" ] || { echo "--update-url and --data exclude each other (the app must not modify itself)" >&2; exit 2; }
APP="$OUT/$NAME.app"; C="$APP/Contents"
case "$APP" in "$OUT"/*.app) ;; *) echo "bad output path" >&2; exit 1 ;; esac
[ -e "$APP" ] && rm -r -- "$APP"
mkdir -p "$C/MacOS" "$C/Frameworks" "$C/Resources/vulkan/icd.d"
cp "$BIN" "$C/MacOS/Neuz"
cp "$HERE/deps/vk/lib/libvulkan.1.dylib" "$HERE/deps/vk/lib/libvulkan_kosmickrisp.dylib" "$C/Frameworks/"
cat > "$C/Resources/vulkan/icd.d/kosmickrisp_icd.json" <<'EOF'
{ "file_format_version": "1.0.1",
  "ICD": { "api_version": "1.4.0", "library_path": "../../../Frameworks/libvulkan_kosmickrisp.dylib" } }
EOF

# Copy every non-system dependency (recursively) and point all references at @rpath / @loader_path.
/usr/bin/python3 -I - "$C" "$HERE/deps/dxvk-install/lib" "$HERE/deps/vk/lib" <<'EOF'
import os, re, shutil, subprocess, sys
C, *search = sys.argv[1:]
FW = os.path.join(C, "Frameworks")
def deps(f):
    out = subprocess.run(["otool", "-L", f], capture_output=True, text=True, check=True).stdout.splitlines()[1:]
    return [l.strip().split(" (")[0] for l in out]
def rpaths(f):
    out = subprocess.run(["otool", "-l", f], capture_output=True, text=True, check=True).stdout
    return re.findall(r"cmd LC_RPATH\n\s+cmdsize \d+\n\s+path (.+?) \(offset", out)
def resolve(ref, owner):
    if ref.startswith(("/System/", "/usr/lib/")): return None
    name = os.path.basename(ref)
    if ref.startswith(("@rpath/", "@loader_path/", "@executable_path/")):
        for d in search + [os.path.dirname(owner)]:
            if os.path.exists(os.path.join(d, name)): return os.path.realpath(os.path.join(d, name))
        sys.exit(f"cannot find {ref} (needed by {owner})")
    return os.path.realpath(ref)
todo = [os.path.join(C, "MacOS", "Neuz")] + [os.path.join(FW, n) for n in os.listdir(FW)]
done = set()
while todo:
    f = todo.pop()
    if f in done: continue
    done.add(f)
    subprocess.run(["chmod", "u+w", f], check=True)
    for ref in deps(f):
        src = resolve(ref, f)
        if not src: continue
        name = os.path.basename(ref)
        dst = os.path.join(FW, name)
        if not os.path.exists(dst):
            shutil.copy2(src, dst); todo.append(dst)
        if ref != "@rpath/" + name and os.path.basename(f) != name:
            subprocess.run(["install_name_tool", "-change", ref, "@rpath/" + name, f], check=True, capture_output=True)
    if os.path.dirname(f) == FW:
        subprocess.run(["install_name_tool", "-id", "@rpath/" + os.path.basename(f), f], check=True, capture_output=True)
    for rp in rpaths(f):
        subprocess.run(["install_name_tool", "-delete_rpath", rp, f], check=True, capture_output=True)
    rp = "@executable_path/../Frameworks" if f.endswith("/MacOS/Neuz") else "@loader_path"
    subprocess.run(["install_name_tool", "-add_rpath", rp, f], check=True, capture_output=True)
left = [(f, r) for f in done for r in deps(f) if r.startswith(("/opt/", "/usr/local/", "/Users/"))]
if left: sys.exit("absolute references left: %r" % left)
print(f"bundled {len(done) - 1} libraries")
EOF

cat > "$C/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleExecutable</key><string>Neuz</string>
  <key>CFBundleIdentifier</key><string>$ID</string>
  <key>CFBundleName</key><string>$NAME</string>
  <key>CFBundleDisplayName</key><string>$NAME</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$VER</string>
  <key>CFBundleVersion</key><string>$VER</string>
  <key>LSMinimumSystemVersion</key><string>14.0</string>
  <key>LSArchitecturePriority</key><array><string>arm64</string></array>
  <key>LSApplicationCategoryType</key><string>public.app-category.role-playing-games</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSSupportsAutomaticGraphicsSwitching</key><true/>
  $( [ -n "$ICON" ] && echo "<key>CFBundleIconFile</key><string>AppIcon</string>" )
  $( [ -n "$UPDATE_URL" ] && echo "<key>FFUpdateURL</key><string>$UPDATE_URL</string>" )
</dict></plist>
EOF
[ -n "$ICON" ] && cp "$ICON" "$C/Resources/AppIcon.icns"
if [ -n "$DATA" ]; then
  echo "copying game data from $DATA"
  rsync -aL "$DATA/" "$C/Resources/Data/"   # -L: copy what symlinks point to
fi
# Sign inside-out (libraries first, then the app); notarization rejects --deep signatures.
if [ "$SIGN" = - ]; then OPTS=(--timestamp=none); [ $HARDENED = 1 ] && OPTS+=(--options runtime)
else OPTS=(--timestamp --options runtime); fi
for f in "$C"/Frameworks/*.dylib; do codesign --force --sign "$SIGN" "${OPTS[@]}" "$f"; done
ENT=()
if [ "$SIGN" = - ] && [ $HARDENED = 1 ]; then
  # Ad hoc signatures carry no Team ID, so the hardened runtime's library validation would refuse the bundled
  # libraries. Test builds turn only that check off; a Developer ID build needs no entitlements.
  ENT=(--entitlements "$OUT/.adhoc-hardened.entitlements")
  printf '%s\n' '<?xml version="1.0" encoding="UTF-8"?>' \
    '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">' \
    '<plist version="1.0"><dict><key>com.apple.security.cs.disable-library-validation</key><true/></dict></plist>' \
    > "$OUT/.adhoc-hardened.entitlements"
fi
codesign --force --sign "$SIGN" "${OPTS[@]}" "${ENT[@]+"${ENT[@]}"}" "$APP"
codesign --verify --deep --strict "$APP" && echo "app: $APP"

SHIP="$APP"
if [ $DMG = 1 ]; then
  SHIP="$OUT/$NAME.dmg"; rm -f -- "$SHIP"
  hdiutil create -quiet -volname "$NAME" -srcfolder "$APP" -ov -format UDZO "$SHIP"
  [ "$SIGN" = - ] || codesign --force --sign "$SIGN" --timestamp "$SHIP"
  echo "dmg: $SHIP"
fi
if [ -n "$NOTARIZE" ]; then
  UP="$SHIP"; [ $DMG = 1 ] || { UP="$OUT/$NAME.zip"; ditto -c -k --keepParent "$APP" "$UP"; }
  xcrun notarytool submit "$UP" --keychain-profile "$NOTARIZE" --wait
  xcrun stapler staple "$SHIP"
  [ $DMG = 1 ] || rm -f -- "$UP"
  spctl -a -vv -t "$([ $DMG = 1 ] && echo open --context context:primary-signature || echo exec)" "$SHIP" && echo "notarized: $SHIP"
fi
