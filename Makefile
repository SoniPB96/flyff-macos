# Native macOS (arm64) build of the FlyFF client.   make -j12         -> build/Neuz
#                                                   make run-headless -> start without a display (CPU Vulkan driver)
# Game sources: sources.txt minus build/*.exclude.  Port layer: build/*.sources (see tools/srclist.py).
ROOT  := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
# game tree: make PROG=/path/to/Program (or FF_SRC in the environment for the tools)
FF_SRC ?= $(ROOT)/../SourceFlyFF/Program
PROG  := $(abspath $(FF_SRC))
export FF_SRC := $(PROG)
OBJ   ?= $(ROOT)/build/obj
BIN   ?= $(ROOT)/build/Neuz
OPT   ?= -O1 -g
CXX   := xcrun clang++
PY    := /usr/bin/python3 -I

# cflags.txt uses include paths relative to Program/Neuz; make them absolute so dependency files work.
CFLAGS := $(shell grep -v '^\#' $(ROOT)/cflags.txt | sed -e 's|@MACPORT@|$(ROOT)|g' -e 's|^-I\.$$|-I$(PROG)/Neuz|' -e 's|^-I\.\./|-I$(PROG)/Neuz/../|' | tr '\n' ' ') \
          -I$(ROOT)/compat/third_party
# extra flags for another game tree (e.g. its own include dirs/defines): make FF_EXTRA_CFLAGS="-I… -D…"
CFLAGS += $(FF_EXTRA_CFLAGS)
SDL_CFLAGS := $(shell pkg-config --cflags sdl3)
SDL_LIBS   := $(shell pkg-config --libs sdl3)
SDL_LIBDIR := $(shell pkg-config --variable=libdir sdl3)
PLAIN_FLAGS := -arch arm64 -I$(ROOT)/compat -I$(ROOT)/compat/third_party -I$(ROOT)/deps/dxvk-install/include/dxvk $(SDL_CFLAGS)

# make 3.81 does not pass exported or command-line variables to $(shell): hand them over explicitly.
SRCLIST_ENV := FF_SRC='$(PROG)' FF_SOURCES='$(FF_SOURCES)'
GAME_SRCS   := $(shell $(SRCLIST_ENV) $(PY) $(ROOT)/tools/srclist.py game)
COMPAT_SRCS := $(shell $(SRCLIST_ENV) $(PY) $(ROOT)/tools/srclist.py compat)
PLAIN_SRCS  := $(shell $(SRCLIST_ENV) $(PY) $(ROOT)/tools/srclist.py plain)

objname = $(subst /,_,$(patsubst $(ROOT)/%,%,$(patsubst $(PROG)/%,%,$(1)))).o
GAME_OBJS   := $(foreach s,$(GAME_SRCS),$(OBJ)/game/$(call objname,$(s)))
COMPAT_OBJS := $(foreach s,$(COMPAT_SRCS),$(OBJ)/compat/$(call objname,$(s)))
PLAIN_OBJS  := $(foreach s,$(PLAIN_SRCS),$(OBJ)/plain/$(call objname,$(s)))

LDFLAGS := -arch arm64 -L$(ROOT)/deps/dxvk-install/lib -ldxvk_d3d9 $(SDL_LIBS) -liconv -lcurl -lz \
           -framework Foundation -framework AppKit -framework CoreFoundation -framework CoreGraphics -framework CoreText \
           -framework CoreAudio -framework AudioToolbox -framework AudioUnit -framework Security \
           -Wl,-rpath,$(ROOT)/deps/dxvk-install/lib -Wl,-rpath,$(ROOT)/deps/vk/lib -Wl,-rpath,$(SDL_LIBDIR)

all: $(BIN)

$(BIN): $(GAME_OBJS) $(COMPAT_OBJS) $(PLAIN_OBJS)
	@echo "LINK $(notdir $@)  ($(words $(GAME_OBJS)) game + $(words $(COMPAT_OBJS) $(PLAIN_OBJS)) port objects)"
	@$(CXX) $^ $(LDFLAGS) -o $@

define PREFIX_RULE
$(OBJ)/$(2)/$(call objname,$(1)): $(1)
	@mkdir -p $$(@D)
	@echo "CXX  $$(notdir $$<)"
	@$(CXX) $(CFLAGS) $(SDL_CFLAGS) $(OPT) -MMD -MF $$(@:.o=.d) -c $$< -o $$@
endef
define PLAIN_RULE
$(OBJ)/plain/$(call objname,$(1)): $(1)
	@mkdir -p $$(@D)
	@echo "CC   $$(notdir $$<)"
	@$(if $(filter %.c %.m,$(1)),xcrun clang,$(CXX) -std=gnu++17) $(PLAIN_FLAGS) $(OPT) -w -MMD -MF $$(@:.o=.d) -c $$< -o $$@
endef
$(foreach s,$(GAME_SRCS),$(eval $(call PREFIX_RULE,$(s),game)))
$(foreach s,$(COMPAT_SRCS),$(eval $(call PREFIX_RULE,$(s),compat)))
$(foreach s,$(PLAIN_SRCS),$(eval $(call PLAIN_RULE,$(s))))
-include $(GAME_OBJS:.o=.d) $(COMPAT_OBJS:.o=.d) $(PLAIN_OBJS:.o=.d)

# DATA = folder holding the client's data files (the game is started from there).
DATA ?= $(abspath $(PROG)/../Resource)
RUNENV := DXVK_WSI_DRIVER=SDL3 DXVK_LOG_PATH=$(ROOT)/build DXVK_SHADER_CACHE_PATH=$(ROOT)/build

# No display needed: SDL offscreen video + lavapipe CPU Vulkan driver.
run-headless: $(BIN)
	cd $(DATA) && SDL_VIDEODRIVER=offscreen VK_DRIVER_FILES=$(ROOT)/deps/vk/icd.d/lvp_icd.json $(RUNENV) $(BIN) $(ARGS)

# Real window on the Metal GPU driver; start from a normal Terminal session.
run: $(BIN)
	cd $(DATA) && VK_DRIVER_FILES=$(ROOT)/deps/vk/icd.d/kosmickrisp_icd.json $(RUNENV) $(BIN) $(ARGS)

.PHONY: all run run-headless
