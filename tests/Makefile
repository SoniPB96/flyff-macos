# D3D9 smoke test for the native DXVK build.
#   make smoke       headless, CPU driver (lavapipe); needs no window server
#   make smoke-gpu   real GPU via KosmicKrisp (Metal), shows a window for ~3 s; run from a normal Terminal session
DEPS := $(abspath ../deps)
DXVK := $(DEPS)/dxvk-install
VK   := $(DEPS)/vk

CXXFLAGS := -std=c++17 -O1 -g -I$(DXVK)/include/dxvk $(shell pkg-config --cflags sdl3)
# DXVK dlopen()s libvulkan.1.dylib and libSDL3.0.dylib by leaf name; the executable's rpaths are what make them findable
# (pkg-config already adds the rpath for SDL3's own lib directory).
LDFLAGS  := $(shell pkg-config --libs sdl3) -L$(DXVK)/lib -ldxvk_d3d9 -Wl,-rpath,$(DXVK)/lib -Wl,-rpath,$(VK)/lib

d3d9_smoke: d3d9_smoke.cpp $(DXVK)/lib/libdxvk_d3d9.0.dylib
	xcrun clang++ $(CXXFLAGS) $< -o $@ $(LDFLAGS)

smoke: d3d9_smoke
	mkdir -p out/cache
	SDL_VIDEODRIVER=offscreen VK_DRIVER_FILES=$(VK)/icd.d/lvp_icd.json ./d3d9_smoke
	sips -s format png out/d3d9_smoke.bmp --out out/d3d9_smoke.png >/dev/null

smoke-gpu: d3d9_smoke
	mkdir -p out/cache
	VK_DRIVER_FILES=$(VK)/icd.d/kosmickrisp_icd.json ./d3d9_smoke --window
	sips -s format png out/d3d9_smoke.bmp --out out/d3d9_smoke_gpu.png >/dev/null

clean:
	rm -rf d3d9_smoke d3d9_smoke.dSYM out

.PHONY: smoke smoke-gpu clean
