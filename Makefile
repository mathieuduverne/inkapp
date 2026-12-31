# InkApp - build
#
# core/        the shared library: util, gfx, ui, ink, paper, recog, platform (kobo, sim)
# apps/        what is built on it: math (Math Lab), chess, playground, and the
#              launcher and sync, which come with the core
#
#   make            desktop build of Math Lab with the headless simulator (build/host/mathlab)
#   make core       the core alone, as a static library (build/host/libinkapp-core.a)
#   make test       unit tests + content check + simulator tours
#   make check      validate the course files in apps/math/content/
#   make kobo       cross-compile for Kobo (needs zig, see docs/building.md)
#   make package    every package for the Kobo, ready to copy to it (build/kobo/.adds)
#   make dist       one package as a release publishes it
#   make clean
#
# An app of your own (docs/your-app.md):
#   make new APP=notes  start apps/notes/ from an example (FROM=hello or reader)
#   make play APP=notes try it, or any other app, in a web browser
#   make shot APP=notes run its script sim.txt, pictures in build/shots-notes/
#   make package-notes  build it for the Kobo

CC      ?= cc
ZIG     ?= zig
CFLAGS  ?= -O2 -g
WARN    := -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers

CORE        := core/src
MATH        := apps/math
CORE_SRC    := $(wildcard $(CORE)/util/*.c $(CORE)/gfx/*.c $(CORE)/ui/*.c $(CORE)/ink/*.c $(CORE)/recog/*.c)
CORE_HDR    := $(wildcard $(CORE)/*/*.h $(CORE)/*.h)
MATH_HDR    := $(wildcard $(MATH)/src/*/*.h)
# Sources in the order the single-command builds compile them.
COMMON_SRC  := $(MATH)/src/expr/expr.c $(wildcard $(CORE)/util/*.c $(CORE)/gfx/*.c $(CORE)/ui/*.c $(CORE)/ink/*.c) \
               $(wildcard $(MATH)/src/content/*.c $(MATH)/src/learn/*.c $(MATH)/src/lab/*.c $(CORE)/recog/*.c)
PAPER_SRC   := $(wildcard $(CORE)/paper/*.c)
KIT_SRC     := $(wildcard $(CORE)/kit/*.c)
APP_SRC     := $(wildcard $(MATH)/src/app/*.c) $(PAPER_SRC) $(CORE)/platform/io.c $(CORE)/platform/job.c $(CORE)/platform/screen.c $(CORE)/platform/trace.c
INC         := -I$(CORE)
FONTS       := core/assets/fonts
MODELS      := core/models
CONTENT     := $(MATH)/content/courses
FIXTURES    := tests/fixtures/courses

HOST_BIN   := build/host/mathlab
TEST_BIN   := build/host/tests

# Apps other than Math Lab link only the core (no recogniser).
UI_CORE_SRC := $(wildcard $(CORE)/util/*.c $(CORE)/gfx/*.c $(CORE)/ui/*.c) \
               $(CORE)/platform/io.c $(CORE)/platform/job.c $(CORE)/platform/screen.c $(CORE)/platform/trace.c
CHESS       := apps/chess
CHESS_SRC   := $(CHESS)/src/chess.c $(CHESS)/src/engine.c
CHESS_BIN   := build/host/chess
ENGINE_TEST := build/host/engine_test

FBINK_DIR  := third_party/FBInk
KOBO_TARGET := arm-linux-musleabihf
KOBO_CFLAGS := -target $(KOBO_TARGET) -mcpu=cortex_a7 -O2 -static
KOBO_BIN   := build/kobo/mathlab-bin
FBINK_OBJ  := build/kobo/fbink.o
FBINK_DEFS := -DFBINK_FOR_KOBO -DFBINK_MINIMAL -DFBINK_WITH_DRAW -DFBINK_WITH_IMAGE -DFBINK_VERSION='"vendored"'

.PHONY: all core new play shot test test-examples test-private test-unit test-content test-sim test-engine test-apps test-playground test-trace check kobo package clean screenshots preview check-boundaries models-test chess playground launcher sync test-sync dist traced $(PACKAGES:%=package-%)

all: $(HOST_BIN)

$(HOST_BIN): $(COMMON_SRC) $(APP_SRC) $(CORE)/platform/sim/sim.c $(CORE_HDR) $(MATH_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) $(INC) -DMB_SIM -o $@ $(COMMON_SRC) $(APP_SRC) $(CORE)/platform/sim/sim.c -lm

$(TEST_BIN): $(COMMON_SRC) tests/test_main.c $(CORE)/platform/job.c $(CORE_HDR) $(MATH_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) $(INC) -o $@ $(COMMON_SRC) $(CORE)/platform/job.c tests/test_main.c -lm

# The core compiles on its own: it never includes an app.
CORE_LIB   := build/host/libinkapp-core.a
CORE_OBJ   := $(patsubst $(CORE)/%.c,build/host/core/%.o,$(CORE_SRC) $(PAPER_SRC) $(KIT_SRC) $(CORE)/platform/io.c $(CORE)/platform/job.c $(CORE)/platform/screen.c $(CORE)/platform/trace.c)
core: $(CORE_LIB) check-boundaries
$(CORE_LIB): $(CORE_OBJ)
	ar rcs $@ $^
build/host/core/%.o: $(CORE)/%.c $(CORE_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) -c $< -o $@
# Chess (apps/chess): the engine is compact, search-heavy C; one warning is off
CHESS_WARN := $(WARN) -Wno-unused-but-set-variable
chess: $(CHESS_BIN) $(ENGINE_TEST)
$(CHESS_BIN): $(UI_CORE_SRC) $(CHESS_SRC) $(CORE)/platform/sim/sim.c $(CORE_HDR) $(CHESS)/src/engine.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(CHESS_WARN) $(INC) -I$(CHESS)/src -DMB_SIM -o $@ $(UI_CORE_SRC) $(CHESS_SRC) $(CORE)/platform/sim/sim.c -lm
$(ENGINE_TEST): $(CHESS)/tests/engine_test.c $(CHESS)/src/engine.c $(CHESS)/src/engine.h
	@mkdir -p $(dir $@)
	$(CC) -O2 $(CHESS_WARN) -o $@ $(CHESS)/tests/engine_test.c $(CHESS)/src/engine.c

# Playground (apps/playground): the scratch paper and the recognisers, for any network
PLAY     := apps/playground
PLAY_SRC := $(CORE_SRC) $(PAPER_SRC) $(CORE)/platform/io.c $(CORE)/platform/job.c $(CORE)/platform/screen.c $(CORE)/platform/trace.c $(PLAY)/src/playground.c
PLAY_BIN := build/host/playground
playground: $(PLAY_BIN)
$(PLAY_BIN): $(PLAY_SRC) $(CORE)/platform/sim/sim.c $(CORE_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) $(INC) -DMB_SIM -o $@ $(PLAY_SRC) $(CORE)/platform/sim/sim.c -lm

# Launcher (apps/launcher): the app list shown by inkapp.sh
LAUNCHER     := apps/launcher
LAUNCHER_SRC := $(wildcard $(LAUNCHER)/src/*.c)
LAUNCHER_BIN := build/host/launcher
launcher: $(LAUNCHER_BIN)
$(LAUNCHER_BIN): $(UI_CORE_SRC) $(LAUNCHER_SRC) $(LAUNCHER)/src/settings_page.h $(CORE)/platform/sim/sim.c $(CORE_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) $(INC) -DMB_SIM -o $@ $(UI_CORE_SRC) $(LAUNCHER_SRC) $(CORE)/platform/sim/sim.c -lm

# Sync (apps/sync): the screen in C, the network half in Go (it needs HTTPS)
GO        ?= go
SYNC      := apps/sync
SYNC_BIN  := build/host/sync
SYNC_GO   := $(wildcard $(SYNC)/helper/*.go) $(SYNC)/helper/go.mod
# written into the packages; a release gives vX.Y.Z
VERSION   ?= $(shell git describe --tags --match 'v*' --always --dirty 2>/dev/null || echo unknown)
sync: $(SYNC_BIN)
$(SYNC_BIN): $(UI_CORE_SRC) $(SYNC)/src/sync.c $(CORE)/platform/sim/sim.c $(CORE_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) $(INC) -DMB_SIM -o $@ $(UI_CORE_SRC) $(SYNC)/src/sync.c $(CORE)/platform/sim/sim.c -lm
build/kobo/inkapp-sync: $(SYNC_GO)
	@mkdir -p $(dir $@)
	cd $(SYNC)/helper && CGO_ENABLED=0 GOOS=linux GOARCH=arm GOARM=7 $(GO) build -trimpath -ldflags="-s -w" -o $(CURDIR)/$@ .

# Apps made with the kit (core/src/kit, docs/your-app.md): every other folder of
# apps/ or examples/ with an app.txt and its C files in src/. Nothing to add here.
OWN_RULES := launcher math chess playground sync
KIT_DIRS  := $(filter-out $(OWN_RULES:%=apps/%),$(patsubst %/app.txt,%,$(wildcard apps/*/app.txt examples/*/app.txt)))
KIT_ALL   := $(CORE_SRC) $(PAPER_SRC) $(KIT_SRC) $(CORE)/platform/io.c $(CORE)/platform/job.c $(CORE)/platform/screen.c $(CORE)/platform/trace.c
SIM_LIVE  := $(CORE)/platform/sim/live.h
define kit_app
build/host/$(notdir $(1)): $(wildcard $(1)/src/*.c) $(CORE)/platform/sim/sim.c $(CORE_LIB) $(SIM_LIVE) $(wildcard $(1)/src/*.h)
	$(CC) $(CFLAGS) $(WARN) $(INC) -DMB_SIM -o $$@ $$(filter %.c,$$^) $(CORE_LIB) -lm
endef
$(foreach d,$(KIT_DIRS),$(eval $(call kit_app,$(d))))
$(HOST_BIN) $(CHESS_BIN) $(PLAY_BIN) $(LAUNCHER_BIN) $(SYNC_BIN): $(SIM_LIVE)

APP  ?= hello
FROM ?= hello
PORT ?= 8000
new:
	@tools/new-app.sh $(APP) $(FROM)
play shot: build/host/$(patsubst math,mathlab,$(APP))
	@PORT=$(PORT) tools/try-app.sh $(notdir $<) $@
test-examples: $(patsubst examples/%,build/host/%,$(filter examples/%,$(KIT_DIRS)))
	./tests/run_examples.sh

check-boundaries:
	@! grep -rn -E '#include "[^"]*(apps/|examples/|content/|learn/|lab/|expr/|app/)' $(CORE) || { echo "core must not include app code"; exit 1; }

check: $(HOST_BIN)
	$(HOST_BIN) --check $(CONTENT)

# Independent parts: `make -j test` runs them side by side.
test: core test-private test-unit test-content test-sim test-engine test-apps test-examples test-playground test-trace test-sync
test-private:
	./tests/run_private.sh
test-unit: $(TEST_BIN)
	$(TEST_BIN)
test-content: $(HOST_BIN)
	$(HOST_BIN) --check $(CONTENT)
	$(HOST_BIN) --check $(FIXTURES)
	./tests/run_notions.sh
	./tests/run_languages.sh $(HOST_BIN)
	./tests/run_package.sh
test-sim: $(HOST_BIN)
	./tests/run_sim.sh $(HOST_BIN)
test-engine: $(ENGINE_TEST)
	$(ENGINE_TEST)
test-apps: chess launcher
	./tests/run_apps.sh
test-playground: playground
	./tests/run_playground.sh
test-sync: sync
	cd $(SYNC)/helper && $(GO) vet . && $(GO) test .
	./tests/run_sync.sh
test-trace: chess launcher traced $(HOST_BIN)
	./tests/run_trace.sh

# inkapp-traced: the system watcher that runs beside the apps (core/src/platform/kobo/traced.c)
TRACED_SRC := $(CORE)/platform/kobo/traced.c $(CORE)/platform/trace.c $(CORE)/util/util.c $(CORE)/util/utf8.c
traced: build/host/inkapp-traced
build/host/inkapp-traced: $(TRACED_SRC) $(CORE_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) $(INC) -o $@ $(TRACED_SRC) -lm
build/kobo/inkapp-traced: $(TRACED_SRC) $(CORE_HDR)
	@mkdir -p $(dir $@)
	$(ZIG) cc $(KOBO_CFLAGS) $(WARN) $(INC) -o $@ $(TRACED_SRC) -lm

preview: $(HOST_BIN)
	@mkdir -p build/root && ln -sfn ../../$(FONTS) build/root/fonts && ln -sfn ../../$(CONTENT) build/root/content && ln -sfn ../../$(MODELS) build/root/models
	INKAPP_DEBUG=1 $(HOST_BIN) --root build/root --data build/preview-data --preview build/preview

screenshots: $(HOST_BIN)
	./tests/run_sim.sh $(HOST_BIN) build/shots
	@echo "README images (docs/screenshots) are downscaled copies: 08-ink.png for ink.png, a lab card of the real courses for lab.png."

$(FBINK_OBJ): $(FBINK_DIR)/fbink.c
	@test -f $(FBINK_DIR)/stb/stb_image.h || (echo "Run: git submodule update --init --recursive (see docs/building.md)"; exit 1)
	@mkdir -p $(dir $@)
	$(ZIG) cc $(KOBO_CFLAGS) -std=gnu11 -D_GNU_SOURCE $(FBINK_DEFS) -Ithird_party/fbink-shim -I$(FBINK_DIR) -w -c $< -o $@

build/kobo/cutef8.o: $(FBINK_DIR)/cutef8/utf8.c
	$(ZIG) cc $(KOBO_CFLAGS) -std=gnu11 -D_GNU_SOURCE -w -c $< -o $@

build/kobo/dfa.o: $(FBINK_DIR)/cutef8/dfa.c
	$(ZIG) cc $(KOBO_CFLAGS) -std=gnu11 -D_GNU_SOURCE -w -c $< -o $@

build/kobo/qimagescale.o: $(FBINK_DIR)/qimagescale/qimagescale.c
	$(ZIG) cc $(KOBO_CFLAGS) -std=gnu11 -D_GNU_SOURCE $(FBINK_DEFS) -I$(FBINK_DIR) -w -c $< -o $@

kobo: $(KOBO_BIN)

# Optional ExecuTorch backend for the line recogniser (docs/executorch.md):
#   make package ML=executorch ET_BUILD=<runtime build> ET_SRC=<executorch checkout> PTE_DIR=<.pte folder>
# The runtime comes from tools/executorch/build-runtime.sh, the programs from
# tools/executorch/convert_seq.py. Without ML=executorch nothing changes.
ML ?= c
ifeq ($(ML),executorch)
ifeq ($(ET_BUILD),)
$(error ML=executorch needs ET_BUILD=<folder made by tools/executorch/build-runtime.sh>)
endif
ET_SRC  ?= ../executorch
PTE_DIR ?= build/pte
ET_OBJ  := build/kobo/seq_et.o build/kobo/line_et.o build/kobo/net_et.o build/kobo/cpuinfo_musl.o
ET_LIBS := -Wl,--whole-archive $(ET_BUILD)/backends/xnnpack/libxnnpack_backend.a $(ET_BUILD)/libexecutorch_selected_kernels.a \
	$(ET_BUILD)/libexecutorch.a -Wl,--no-whole-archive \
	$(ET_BUILD)/backends/xnnpack/libxnnpack_profiler.a \
	$(ET_BUILD)/extension/module/libextension_module_static.a $(ET_BUILD)/extension/data_loader/libextension_data_loader.a \
	$(ET_BUILD)/extension/flat_tensor/libextension_flat_tensor.a $(ET_BUILD)/extension/named_data_map/libextension_named_data_map.a \
	$(ET_BUILD)/extension/tensor/libextension_tensor.a $(ET_BUILD)/extension/threadpool/libextension_threadpool.a \
	$(ET_BUILD)/kernels/portable/libportable_kernels.a $(ET_BUILD)/kernels/portable/cpu/util/libkernels_util_all_deps.a \
	$(ET_BUILD)/libexecutorch_core.a \
	$(ET_BUILD)/backends/xnnpack/third-party/XNNPACK/libXNNPACK.a $(ET_BUILD)/backends/xnnpack/third-party/XNNPACK/libxnnpack-microkernels-prod.a \
	$(ET_BUILD)/backends/xnnpack/third-party/pthreadpool/libpthreadpool.a $(ET_BUILD)/backends/xnnpack/third-party/cpuinfo/libcpuinfo.a \
	$(ET_BUILD)/third-party/flatcc/lib/libflatccrt.a -lpthread
KOBO_ML_DEFS := -DINKAPP_EXECUTORCH
KOBO_LINK    := $(ZIG) c++
build/kobo/%_et.o: $(CORE)/ml/%_et.cpp $(CORE)/ml/%_et.h
	@mkdir -p $(dir $@)
	$(ZIG) c++ $(KOBO_CFLAGS) -Os -std=c++17 -DNDEBUG -DC10_USING_CUSTOM_GENERATED_MACROS \
		-I$(ET_SRC)/.. -I$(ET_SRC)/runtime/core/portable_type/c10 -I$(ET_BUILD) -c $< -o $@

# cpuinfo built against musl does not read the CPU features: see the file
build/kobo/cpuinfo_musl.o: $(CORE)/ml/cpuinfo_musl.c
	@mkdir -p $(dir $@)
	$(ZIG) cc $(KOBO_CFLAGS) $(WARN) -c $< -o $@

# The packaged models on ARM, with tests/check_package.sh: tests/models_test.c
# reads with those of handwriting, playground-sim runs those of the Playground.
MODELS_TEST_SRC := tests/models_test.c $(wildcard $(CORE)/recog/*.c) $(CORE)/util/util.c $(CORE)/util/utf8.c
models-test: build/kobo/models-test build/kobo/playground-sim
build/kobo/models-test: $(MODELS_TEST_SRC) $(CORE_HDR) $(ET_OBJ)
	@mkdir -p build/kobo/mt-objs
	cd build/kobo/mt-objs && $(ZIG) cc $(KOBO_CFLAGS) -std=c11 $(WARN) $(KOBO_ML_DEFS) -I$(CURDIR)/$(CORE) -c $(addprefix $(CURDIR)/,$(MODELS_TEST_SRC))
	$(KOBO_LINK) $(KOBO_CFLAGS) -o $@ build/kobo/mt-objs/*.o $(ET_OBJ) $(ET_LIBS) -lm
else
KOBO_LINK := $(ZIG) cc
endif

# $(call kobo_with_et,name,C sources[,every]): ExecuTorch is C++, so C first, then
# the link. "every": with all of ExecuTorch's operators, not only those of the
# handwriting models, for networks that are not known yet.
define kobo_with_et
	@rm -rf build/kobo/$(1)-objs && mkdir -p build/kobo/$(1)-objs
	cd build/kobo/$(1)-objs && $(ZIG) cc $(KOBO_CFLAGS) -std=c11 $(WARN) $(KOBO_ML_DEFS) $(addprefix -I$(CURDIR)/,$(patsubst -I%,%,$(INC)) $(FBINK_DIR)) -c $(addprefix $(CURDIR)/,$(2))
	$(KOBO_LINK) $(KOBO_CFLAGS) -o $@ build/kobo/$(1)-objs/*.o $(KOBO_OBJS) $(ET_OBJ) \
		$(if $(3),$(subst $(ET_BUILD)/libexecutorch_selected_kernels.a,$(ET_BUILD)/kernels/portable/libportable_ops_lib.a,$(ET_LIBS)),$(ET_LIBS)) -lm
endef

KOBO_OBJS := $(FBINK_OBJ) build/kobo/cutef8.o build/kobo/dfa.o build/kobo/qimagescale.o
$(KOBO_BIN): $(COMMON_SRC) $(APP_SRC) $(CORE)/platform/kobo/kobo.c $(KOBO_OBJS) $(ET_OBJ) build/kobo/.ml-$(ML)
ifeq ($(ML),executorch)
	$(call kobo_with_et,mathlab,$(COMMON_SRC) $(APP_SRC) $(CORE)/platform/kobo/kobo.c)
else
	$(ZIG) cc $(KOBO_CFLAGS) $(WARN) $(INC) -I$(FBINK_DIR) -o $@ $(COMMON_SRC) $(APP_SRC) $(CORE)/platform/kobo/kobo.c $(KOBO_OBJS) -lm
endif

build/kobo/playground-bin: $(PLAY_SRC) $(CORE_HDR) $(CORE)/platform/kobo/kobo.c $(KOBO_OBJS) $(ET_OBJ) build/kobo/.ml-$(ML)
ifeq ($(ML),executorch)
	$(call kobo_with_et,playground,$(PLAY_SRC) $(CORE)/platform/kobo/kobo.c,every)
else
	$(ZIG) cc $(KOBO_CFLAGS) $(WARN) $(INC) -I$(FBINK_DIR) -o $@ $(PLAY_SRC) $(CORE)/platform/kobo/kobo.c $(KOBO_OBJS) -lm
endif

# the same with the simulator in place of the screen and the pen: tests/check_package.sh runs it with qemu
build/kobo/playground-sim: $(PLAY_SRC) $(CORE_HDR) $(CORE)/platform/sim/sim.c $(KOBO_OBJS) $(ET_OBJ) build/kobo/.ml-$(ML)
	$(call kobo_with_et,playground-sim,$(PLAY_SRC) $(CORE)/platform/sim/sim.c,every)

KOBO_UI_SRC := $(UI_CORE_SRC) $(CORE)/platform/kobo/kobo.c
build/kobo/chess-bin: $(KOBO_UI_SRC) $(CHESS_SRC) $(KOBO_OBJS)
	$(ZIG) cc $(KOBO_CFLAGS) $(CHESS_WARN) $(INC) -I$(CHESS)/src -I$(FBINK_DIR) -o $@ $(KOBO_UI_SRC) $(CHESS_SRC) $(KOBO_OBJS) -lm
build/kobo/launcher-bin: $(KOBO_UI_SRC) $(LAUNCHER_SRC) $(KOBO_OBJS)
	$(ZIG) cc $(KOBO_CFLAGS) $(WARN) $(INC) -I$(FBINK_DIR) -o $@ $(KOBO_UI_SRC) $(LAUNCHER_SRC) $(KOBO_OBJS) -lm
build/kobo/sync-bin: $(KOBO_UI_SRC) $(SYNC)/src/sync.c $(KOBO_OBJS)
	$(ZIG) cc $(KOBO_CFLAGS) $(WARN) $(INC) -I$(FBINK_DIR) -o $@ $(KOBO_UI_SRC) $(SYNC)/src/sync.c $(KOBO_OBJS) -lm
# rebuild the binary when ML changes
build/kobo/.ml-$(ML):
	@mkdir -p build/kobo && rm -f build/kobo/.ml-* && touch $@

# Packages (core/src/util/apps.h): inkapp itself, the handwriting models, and the
# apps, each with its own version. All of them, laid out like the Kobo drive:
#   make package                        build/kobo/.adds
# One, as a release publishes it (docs/sync.md):
#   make dist APP=chess VERSION=v0.4.0  dist/chess-v0.4.0.zip and dist/notes.md
PACKAGES := inkapp handwriting mathlab chess playground $(notdir $(filter apps/%,$(KIT_DIRS)))
package: $(PACKAGES:%=package-%)
	rm -rf build/kobo/.adds && mkdir -p build/kobo/.adds
	for p in $(PACKAGES); do cp -R build/kobo/packages/$$p/.adds/. build/kobo/.adds/; done
	@echo "Ready in build/kobo/.adds (see docs/installing.md)"
# they travel with what contains ExecuTorch or the reader of text
ET_LICENSES = $(if $(filter executorch,$(ML)),$(PTE_DIR)/LICENSES-executorch.txt)
package-inkapp: $(addprefix build/kobo/,launcher-bin sync-bin inkapp-sync inkapp-traced)
	tools/pack.sh inkapp $(VERSION) $(LAUNCHER)/app.txt $(LAUNCHER)/packaging/* build/kobo/launcher-bin build/kobo/inkapp-traced \
		fonts/: $(FONTS)/*.ttf $(FONTS)/LICENSES.md sync/: $(SYNC)/packaging/* build/kobo/sync-bin build/kobo/inkapp-sync
package-handwriting:
	tools/pack.sh handwriting $(VERSION) $(MODELS)/app.txt $(MODELS)/*.seq $(MODELS)/math.lm $(MODELS)/lexicon-*.txt $(MODELS)/phrases-*.lm $(MODELS)/LICENSES.md \
		$(if $(filter executorch,$(ML)),$(PTE_DIR)/*.pte) $(ET_LICENSES)
package-mathlab: $(KOBO_BIN) check
	tools/pack.sh mathlab $(VERSION) $(MATH)/app.txt $(MATH)/packaging/* $(KOBO_BIN) $(ET_LICENSES) content/: $(CONTENT)/*
package-chess: build/kobo/chess-bin
	tools/pack.sh chess $(VERSION) $(CHESS)/app.txt $(CHESS)/packaging/* build/kobo/chess-bin
package-playground: build/kobo/playground-bin
	tools/pack.sh playground $(VERSION) $(PLAY)/app.txt $(PLAY)/packaging/* build/kobo/playground-bin $(ET_LICENSES) $(PLAY)/models
# Apps made with the kit. "with=handwriting" in app.txt: it reads writing, so it gets ExecuTorch when there is one
reads = $(shell grep -l '^with=handwriting' $(1)/app.txt)
define kit_package
build/kobo/$(notdir $(1))-bin: $(wildcard $(1)/src/*.[ch]) $(KIT_ALL) $(CORE_HDR) $(CORE)/platform/kobo/kobo.c $(KOBO_OBJS) $(ET_OBJ) build/kobo/.ml-$(ML)
ifneq ($(and $(filter executorch,$(ML)),$(call reads,$(1))),)
	$$(call kobo_with_et,$(notdir $(1)),$(wildcard $(1)/src/*.c) $$(KIT_ALL) $$(CORE)/platform/kobo/kobo.c)
else
	$$(ZIG) cc $$(KOBO_CFLAGS) $$(WARN) $$(INC) -I$$(FBINK_DIR) -o $$@ $(wildcard $(1)/src/*.c) $$(KIT_ALL) $$(CORE)/platform/kobo/kobo.c $$(KOBO_OBJS) -lm
endif
package-$(notdir $(1)): build/kobo/$(notdir $(1))-bin
	cp tools/app-start.sh build/kobo/$(notdir $(1)).sh
	tools/pack.sh $(notdir $(1)) $$(VERSION) $(1)/app.txt $(wildcard $(1)/files/*) build/kobo/$(notdir $(1)).sh build/kobo/$(notdir $(1))-bin $(if $(call reads,$(1)),$$(ET_LICENSES))
endef
$(foreach d,$(KIT_DIRS),$(eval $(call kit_package,$(d))))
dist: package-$(APP)
	tools/dist.sh $(APP) $(VERSION)

clean:
	rm -rf build dist
