#!/bin/sh
# Builds DXVK's Direct3D 9 implementation as a native arm64 macOS dylib into ./dxvk-install.
#
# Needs: Xcode command line tools, git, python3 >= 3.9, pkg-config, SDL3 (brew install sdl3), network.
# Everything else (meson, ninja, cmake, glslang) is bootstrapped into this folder; nothing is installed system-wide.
# Behind a broken system trust store / resolver, run with e.g.
#   HTTPS_PROXY=http://127.0.0.1:18080 PIP_ARGS=--use-deprecated=legacy-certs ./build_dxvk.sh
set -eu
cd "$(dirname "$0")"
D=$PWD
DXVK_TAG=v3.2.1
GLSLANG_TAG=16.7.0

if [ ! -x tools-venv/bin/meson ]; then
  "${PYTHON:-python3}" -m venv tools-venv
  # shellcheck disable=SC2086
  tools-venv/bin/pip install --quiet --disable-pip-version-check ${PIP_ARGS:-} meson ninja cmake
fi
export PATH="$D/tools-venv/bin:$D/tools/bin:$PATH"

# DXVK compiles its built-in GLSL shaders with glslang at build time.
if ! command -v glslang >/dev/null && ! command -v glslangValidator >/dev/null; then
  [ -d glslang-src ] || git clone -q --depth 1 --branch "$GLSLANG_TAG" https://github.com/KhronosGroup/glslang.git glslang-src
  cmake -S glslang-src -B glslang-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DENABLE_OPT=OFF -DGLSLANG_TESTS=OFF -DBUILD_SHARED_LIBS=OFF -DCMAKE_INSTALL_PREFIX="$D/tools" >/dev/null
  ninja -C glslang-build install >/dev/null
fi

[ -d dxvk ] || git clone -q --depth 1 --branch "$DXVK_TAG" --recurse-submodules --shallow-submodules \
  https://github.com/doitsujin/dxvk.git dxvk

# Apply the macOS patch once; then insist the tree really is in the patched state.
if git -C dxvk apply --check "$D/dxvk-macos.patch" 2>/dev/null; then
  git -C dxvk apply "$D/dxvk-macos.patch"
fi
git -C dxvk apply --reverse --check "$D/dxvk-macos.patch"

# D3D9 only: no DXGI / D3D8 / D3D10 / D3D11. Window backend: SDL3 (HWND == SDL_Window*).
[ -f dxvk-build/build.ninja ] || meson setup dxvk-build dxvk --buildtype release --prefix "$D/dxvk-install" \
  -Denable_dxgi=false -Denable_d3d8=false -Denable_d3d10=false -Denable_d3d11=false \
  -Dnative_sdl3=enabled -Dnative_sdl2=disabled -Dnative_glfw=disabled -Dnative_xcb=disabled -Dnative_wayland=disabled
ninja -C dxvk-build install

# Meson bakes the absolute install path into the dylib id; make it relocatable (and re-sign, arm64 requires it).
install_name_tool -id @rpath/libdxvk_d3d9.0.dylib dxvk-install/lib/libdxvk_d3d9.0.dylib
codesign -f -s - dxvk-install/lib/libdxvk_d3d9.0.dylib

echo "OK: $D/dxvk-install/lib/libdxvk_d3d9.0.dylib  (headers: $D/dxvk-install/include/dxvk)"
