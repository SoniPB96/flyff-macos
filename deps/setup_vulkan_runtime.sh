#!/bin/sh
# Collects a Vulkan loader and drivers into ./vk WITHOUT installing anything into Homebrew:
#   kosmickrisp  Metal driver (Mesa). The GPU driver DXVK is meant to run on.
#   lvp          lavapipe, CPU rasteriser. For headless tests where Metal's compiler service is unreachable.
# On a normally working Homebrew, `brew install mesa vulkan-loader` provides the same drivers system-wide and this
# script is not needed; it exists because `brew install` fails in shells without user-directory lookups.
#
# ponytail: the Mesa bottle links Homebrew's zstd/libxcb/libx11/llvm from /opt/homebrew, so ./vk is NOT
# self-contained. For shipping, build Mesa with only the kosmickrisp driver or take it from the LunarG SDK.
set -eu
cd "$(dirname "$0")"
D=$PWD
BOTTLES="mesa vulkan-loader vulkan-tools spirv-tools xcb-util-keysyms"

# shellcheck disable=SC2086
brew fetch --force-bottle $BOTTLES >/dev/null
CACHE=$(brew --cache)/downloads
mkdir -p vk/bottles vk/lib vk/icd.d vk/bin
for b in $BOTTLES; do tar xzf "$CACHE"/*--"$b"--*.bottle.tar.gz -C vk/bottles; done

cp -L vk/bottles/vulkan-loader/*/lib/libvulkan.1.dylib vk/lib/
cp vk/bottles/mesa/*/lib/libvulkan_kosmickrisp.dylib vk/bottles/mesa/*/lib/libvulkan_lvp.dylib vk/lib/
cp vk/bottles/spirv-tools/*/lib/libSPIRV-Tools.dylib vk/bottles/xcb-util-keysyms/*/lib/libxcb-keysyms.1.dylib vk/lib/
cp vk/bottles/vulkan-tools/*/bin/vulkaninfo vk/bin/
chmod u+w vk/lib/*.dylib

# Bottles carry @@HOMEBREW_PREFIX@@ placeholders that `brew install` would rewrite; do the same here.
for f in vk/lib/*.dylib; do
  install_name_tool -id "@rpath/$(basename "$f")" "$f" 2>/dev/null
  otool -L "$f" | sed 1d | awk '{print $1}' | grep '@@HOMEBREW_PREFIX@@' | while read -r dep; do
    base=$(basename "$dep")
    if [ -e "vk/lib/$base" ]; then new="@loader_path/$base"; else new="$(brew --prefix)${dep#@@HOMEBREW_PREFIX@@}"; fi
    install_name_tool -change "$dep" "$new" "$f" 2>/dev/null
  done
  codesign -f -s - "$f" 2>/dev/null
done

for drv in kosmickrisp lvp; do
  printf '{\n  "file_format_version": "1.0.1",\n  "ICD": { "api_version": "1.4.363", "library_path": "../lib/libvulkan_%s.dylib" }\n}\n' "$drv" > "vk/icd.d/${drv}_icd.json"
done

# Fail if a dependency that should exist in Homebrew does not.
for f in vk/lib/*.dylib; do
  otool -L "$f" | sed 1d | awk '{print $1}' | grep "^$(brew --prefix)" | while read -r dep; do
    [ -e "$dep" ] || { echo "missing Homebrew library needed by $f: $dep" >&2; exit 1; }
  done
done
echo "OK: use VK_DRIVER_FILES=$D/vk/icd.d/kosmickrisp_icd.json (GPU) or .../lvp_icd.json (CPU)"
