# Build rules for a web app on the Biscotti engine (.wuhb). The project's Makefile sets TARGET, WIIU
# and BISCOTTI, the engine's folder, then includes this. TITLE, the name on the Wii U Menu, and
# AUTHOR default to TARGET, and FFMPEG_SET, the FFmpeg codecs the app registers, to web.
#
#   make             the engine, then the app: TARGET.wuhb next to the Makefile
#   make engine      the engine alone, fetching its sources the first time
#   make app         the app alone, against the engine as it stands
#   make syntax      src through devkitPPC's compiler with -fsyntax-only
#   make page-check  the page's scripts through node --check
#
# The app links the engine built with JavaScriptCore's baseline and DFG JITs, in BISCOTTI/build/
# jsc-wiiu-dfg. JSC_DFG=0 JSC_JIT=1 links the baseline JIT only (jsc-wiiu-jit, build-jit/) and
# JSC_DFG=0 neither (jsc-wiiu, build-nojit/). The link runs the engine's checks on the ELF and
# deletes it when the Wii U's loader would refuse it or it would break at run time: section
# alignment, calls inside the static constructor tables, stubs in front of libgcc's register save
# helpers, stwcx. without a dcbst, the 64 MiB code area and malloc's lock.
#
# A project can add targets after the include. An app whose page is fetched or built has a web rule
# for it, a prerequisite of all from before the include. The release workflow runs make web on
# the runner, then make app REQUIRE_WEB=1, so the app's content.cmake can fail without the page.

# page-check, web and clean run where there's no toolchain.
ifneq ($(filter-out page-check web clean,$(or $(MAKECMDGOALS),all)),)
ifeq ($(wildcard $(BISCOTTI)/Makefile),)
$(error Biscotti is missing from $(BISCOTTI). Run git submodule update --init in the app folder)
endif
ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif
endif

TITLE ?= $(TARGET)
AUTHOR ?= $(TARGET)
FFMPEG_SET ?= web
JOBS ?= 4
BISCOTTI_ABS := $(abspath $(BISCOTTI))
JSC_DFG ?= 1
JSC_JIT ?= 0
ifeq ($(JSC_DFG),1)
ENGINE_BUILD := $(BISCOTTI_ABS)/build/jsc-wiiu-dfg
BUILD := $(TOPDIR)/build
else ifeq ($(JSC_JIT),1)
ENGINE_BUILD := $(BISCOTTI_ABS)/build/jsc-wiiu-jit
BUILD := $(TOPDIR)/build-jit
else
ENGINE_BUILD := $(BISCOTTI_ABS)/build/jsc-wiiu
BUILD := $(TOPDIR)/build-nojit
endif
DEPS_PREFIX ?= $(BISCOTTI_ABS)/build/deps-wiiu
APP_FOLDER := $(shell printf '%s' '$(TARGET)' | tr 'A-Z' 'a-z')

.PHONY: all engine app syntax page-check clean

all:
	$(MAKE) engine
	$(MAKE) app

engine:
	@[ -d "$(BISCOTTI_ABS)/src/webkitty" ] || $(MAKE) -C "$(BISCOTTI_ABS)" fetch
	$(MAKE) -C "$(BISCOTTI_ABS)" webcore JOBS=$(JOBS) JSC_JIT=$(JSC_JIT) JSC_DFG=$(JSC_DFG)
	ninja -C "$(ENGINE_BUILD)" -j$(JOBS) WebKitLegacy

app:
	cmake -G Ninja -S "$(WIIU)/mk/webapp" -B "$(BUILD)" -DCMAKE_TOOLCHAIN_FILE=$(DEVKITPRO)/cmake/WiiU.cmake \
		-DAPP_DIR="$(TOPDIR)" -DAPP_NAME="$(TARGET)" -DAPP_TITLE="$(TITLE)" -DAPP_AUTHOR="$(AUTHOR)" -DFFMPEG_SET="$(FFMPEG_SET)" \
		-DENGINE_DIR="$(BISCOTTI_ABS)" -DENGINE_BUILD="$(ENGINE_BUILD)"
	ninja -C "$(BUILD)"
	cp "$(BUILD)/$(TARGET).wuhb" "$(TOPDIR)/$(TARGET).wuhb"

# The default syntax check only needs the headers in the checkout and the toolchain.
SYNTAX_FLAGS := -std=gnu++20 -mcpu=750 -meabi -mhard-float -ffunction-sections -fdata-sections -O0 -Wall -Wextra \
	-Werror -D__WIIU__ -D__WUT__ -DAPP_NAME=\"$(TARGET)\" '-DAPP_TITLE="$(TITLE)"' -DAPP_FOLDER=\"$(APP_FOLDER)\" \
	-isystem $(DEVKITPRO)/wut/include -isystem $(DEVKITPRO)/wut/usr/include -isystem $(DEVKITPRO)/portlibs/ppc/include \
	-isystem $(DEPS_PREFIX)/include -I$(TOPDIR)/src -I$(BISCOTTI_ABS)/port/Source/WebKitLegacy/wiiu \
	-I$(BISCOTTI_ABS)/present -I$(BISCOTTI_ABS)/media -I$(BISCOTTI_ABS)/deps/compat

# An app with its own syntax.sh runs that from its Makefile instead.
ifeq ($(wildcard $(TOPDIR)/syntax.sh),)
syntax:
	@failed=0; for file in $(wildcard $(TOPDIR)/src/*.cpp); do \
		if $(DEVKITPRO)/devkitPPC/bin/powerpc-eabi-g++ $(SYNTAX_FLAGS) -fsyntax-only "$$file"; then \
			echo "ok   $${file#$(TOPDIR)/}"; \
		else \
			echo "FAIL $${file#$(TOPDIR)/}"; failed=1; \
		fi; \
	done; exit $$failed
endif

page-check:
	@for file in $(wildcard $(TOPDIR)/data/web/*.js); do node --check "$$file" && echo "ok   $${file#$(TOPDIR)/}" || exit 1; done

clean:
	rm -rf "$(TOPDIR)/build" "$(TOPDIR)/build-jit" "$(TOPDIR)/build-nojit" "$(TOPDIR)/$(TARGET).wuhb"
