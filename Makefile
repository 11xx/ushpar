PREFIX ?= $(HOME)/.local
OUT ?= build
PLAYER_OUT ?= $(if $(filter build,$(OUT)),player/build,$(OUT)/player)
DESK_OUT ?= $(if $(filter build,$(OUT)),examples/console/build,$(OUT)/console)
PRISM_OUT ?= $(if $(filter build,$(OUT)),examples/prism/build,$(OUT)/prism)
PRISM_ARGS = ROOT="$(abspath $(OUT))" OUT="$(abspath $(PRISM_OUT))"
PLAYER_ARGS = ROOT="$(abspath $(OUT))" OUT="$(abspath $(PLAYER_OUT))"
SDK_LIBS = ushpar ushpar-registry ushpar-author ushpar-package ushpar-player-contract
PLAYER_LIBS = ushpar-player ushpar-player-tools
PLAYER_HEADERS = glasswave.h gpu.h gw_program.h gw_snapshot.h gw_source.h profile.h replay.h scene.h tuning.h viscous.h
DEST = $(DESTDIR)$(PREFIX)
.DELETE_ON_ERROR:
CC ?= cc
PKG_CONFIG ?= pkg-config
export PKG_CONFIG_PATH := $(PREFIX)/lib/pkgconfig:$(HOME)/.local/lib/pkgconfig:$(PKG_CONFIG_PATH)
PC = PKG_CONFIG_PATH="$(PKG_CONFIG_PATH)" $(PKG_CONFIG)
CORE_HEADERS = $(filter-out include/ushpar/gishur.h,$(wildcard include/ushpar/*.h))
CFLAGS ?= -O2 -g
WARN = -std=c11 -ffp-contract=off -Wall -Wextra -Wpedantic -Werror -fvisibility=hidden -ffunction-sections -fdata-sections
CPPFLAGS += -Iinclude -Iplayer/src -I$(OUT)
FLAGS = $(CPPFLAGS) $(CFLAGS) $(WARN)
LDLIBS += -lm
NAMES = glasswave sleeve groove aurora
PLANS = $(NAMES:%=$(OUT)/%.c)
DESIGNS = $(NAMES:%=designs/%.ush)
RUNTIME = $(OUT)/expr.o $(OUT)/program.o $(OUT)/thaw.o
AUTHOR = $(OUT)/bake.o $(OUT)/compiler.o $(OUT)/expr_compile.o $(OUT)/emit.o $(OUT)/edit.o
OPTIONAL = $(OUT)/projection.o $(OUT)/evaluation.o $(OUT)/surface.o $(OUT)/collection.o $(OUT)/gesture.o $(OUT)/quality.o $(OUT)/palette.o $(OUT)/path.o
MODULES = $(OUT)/registry.o $(RUNTIME) $(AUTHOR) $(OPTIONAL) $(OUT)/package.o
.PHONY: all sdk check check-sdk plans clean
all: sdk plans cli player gishur
sdk: $(SDK_LIBS:%=$(OUT)/lib%.a)
$(OUT):
	mkdir -p $@
$(OUT)/%.o: src/%.c | $(OUT)
	$(CC) $(FLAGS) -MMD -MP -c $< -o $@
$(OUT)/libushpar.a: $(RUNTIME) $(OPTIONAL)
	$(AR) rcs $@ $^
$(OUT)/libushpar-registry.a: $(OUT)/registry.o
	$(AR) rcs $@ $^
$(OUT)/libushpar-author.a: $(AUTHOR)
	$(AR) rcs $@ $^
$(OUT)/libushpar-package.a: $(OUT)/package.o
	$(AR) rcs $@ $^
$(OUT)/libushpar-player-contract.a: $(OUT)/schema.o
	$(AR) rcs $@ $^
$(OUT)/schema.o: player/src/schema.c | $(OUT)
	$(CC) $(FLAGS) -MMD -MP -c $< -o $@
$(OUT)/bake: tools/bake.c $(OUT)/schema.o $(AUTHOR) $(RUNTIME)
	$(CC) $(FLAGS) $^ $(LDLIBS) -o $@
$(OUT)/%.c: designs/%.ush $(OUT)/bake
	$(OUT)/bake $< $* >$@.tmp && mv $@.tmp $@
$(OUT)/sources.c: tools/embed.py $(DESIGNS) | $(OUT)
	python3 -IB $^ >$@.tmp && mv $@.tmp $@
plans: $(PLANS) $(OUT)/sources.c
$(OUT)/test-%: tests/%.c $(MODULES)
	$(CC) $(FLAGS) $^ $(LDLIBS) -o $@
CHECKS = projection projection_ids light registry bake evaluation surface collection path expr compiler edit package gesture quality palette
check-sdk: $(addprefix $(OUT)/test-,$(CHECKS))
	set -e; for t in $^; do "$$t"; done
	$(OUT)/test-expr --emit >$(OUT)/expr-sample.h
	$(CC) $(FLAGS) '-DUSP_EXPR_GENERATED="expr-sample.h"' tests/expr.c $(OUT)/expr.o $(LDLIBS) -o $(OUT)/expr-runtime
	$(OUT)/expr-runtime
	$(OUT)/test-compiler $(OUT)/checked.c
	$(CC) $(FLAGS) -DUSP_TEST_GENERATED tests/compiler.c $(OUT)/checked.c $(RUNTIME) $(LDLIBS) -o $(OUT)/recompiled
	$(OUT)/recompiled
	$(OUT)/test-bake $(OUT)/baked.c
	$(CC) $(FLAGS) -DUSP_TEST_GENERATED tests/bake.c $(OUT)/baked.c $(RUNTIME) $(LDLIBS) -o $(OUT)/baked-runtime
	$(OUT)/baked-runtime
check: check-sdk check-cli check-player check-gishur check-console check-prism
.PHONY: cli player check-cli check-player check-gpu
cli: $(OUT)/ushpar $(OUT)/ushpar-compose
$(OUT)/ushpar-compose: tools/compose.py | $(OUT)
	install -m755 $< $@
$(OUT)/ushpar: tools/ushpar.c $(OUT)/registry.o $(OUT)/schema.o $(AUTHOR) $(RUNTIME) $(OUT)/package.o
	$(CC) $(FLAGS) $(shell pkg-config --cflags json-c) $^ $(shell pkg-config --libs json-c) $(LDLIBS) -o $@
check-cli: cli plans
	python3 -IB tests/cli.py $(abspath $(OUT)/ushpar)
	python3 -IB tests/compose.py $(abspath $(OUT)/ushpar-compose)
player: sdk plans
	$(MAKE) -C player $(PLAYER_ARGS) all
check-player: player
	$(MAKE) -C player $(PLAYER_ARGS) check check-response check-cli
check-gpu: player
	$(MAKE) -C player $(PLAYER_ARGS) check-gpu
clean:
	rm -rf -- "$(OUT)" "$(PLAYER_OUT)" "$(DESK_OUT)" "$(PRISM_OUT)"
-include $(wildcard $(OUT)/*.d)

.PHONY: install-sdk install-cli install-player install check-install check-window check-console check-standalone standalone
install-sdk: sdk
	install -d "$(DEST)/include/ushpar" "$(DEST)/lib/pkgconfig"
	install -m644 $(CORE_HEADERS) "$(DEST)/include/ushpar"
	install -m644 $(SDK_LIBS:%=$(OUT)/lib%.a) "$(DEST)/lib"
	install -m644 $(SDK_LIBS:%=pkgconfig/%.pc) "$(DEST)/lib/pkgconfig"
install-cli: cli
	install -Dm755 $(OUT)/ushpar "$(DEST)/bin/ushpar"
	install -Dm755 $(OUT)/ushpar-compose "$(DEST)/bin/ushpar-compose"
install-player: install-sdk player install-sleeve-license
	install -d "$(DEST)/include/ushpar/player" "$(DEST)/share/ushpar/designs" "$(DEST)/share/ushpar/examples"
	install -m644 $(PLAYER_HEADERS:%=player/src/%) "$(DEST)/include/ushpar/player"
	install -m644 $(PLAYER_LIBS:%=$(PLAYER_OUT)/lib%.a) "$(DEST)/lib"
	install -m644 $(PLAYER_LIBS:%=pkgconfig/%.pc) "$(DEST)/lib/pkgconfig"
	install -Dm755 $(PLAYER_OUT)/glasswave "$(DEST)/bin/ushpar-listen"
	install -Dm755 $(PLAYER_OUT)/ushpar-player "$(DEST)/bin/ushpar-player"
	install -m644 $(DESIGNS) "$(DEST)/share/ushpar/designs"
	install -m644 examples/loupe.ush examples/orrery.ush "$(DEST)/share/ushpar/examples"
	install -d "$(DEST)/share/ushpar/examples/workshop"
	install -m644 examples/workshop/*.ushc examples/workshop/*.ushx "$(DEST)/share/ushpar/examples/workshop"
install: install-cli install-player install-gishur install-prism
.PHONY: prism check-prism install-prism
prism: sdk cli
	$(MAKE) -C examples/prism $(PRISM_ARGS) all
check-prism: prism
	$(MAKE) -C examples/prism $(PRISM_ARGS) check
install-prism: prism install-sleeve-license
	install -Dm755 "$(PRISM_OUT)/prism" "$(DEST)/bin/ushpar-prism"
	install -Dm644 examples/prism/shelf.ush "$(DEST)/share/ushpar/examples/prism/shelf.ush"
.PHONY: install-sleeve-license
install-sleeve-license:
	install -Dm644 player/vendor/SLEEVE-UNLICENSE "$(DEST)/share/licenses/ushpar/SLEEVE-UNLICENSE"
check-install: all prism
	+tests/install "$(OUT)" "$(PLAYER_OUT)"
check-console:
	$(MAKE) -C examples/console OUT="$(abspath $(DESK_OUT))" check
check-window: player
	$(MAKE) -C player $(PLAYER_ARGS) check-window
	$(MAKE) -C examples/console OUT="$(abspath $(DESK_OUT))" window
	player/tests/isolated-window "$(abspath $(DESK_OUT))/sound-desk" --check
DESIGN ?= examples/loupe.ush
BINARY ?= $(OUT)/loupe
standalone: sdk cli
	python3 -IB tools/standalone.py --sdk "$(OUT)" "$(DESIGN)" -o "$(BINARY)"
check-standalone: cli player
	python3 -IB tests/standalone.py --sdk "$(OUT)" --player "$(PLAYER_OUT)/ushpar-player" $(ARGS)

.PHONY: gishur check-gishur install-gishur
gishur: $(OUT)/libushpar-gishur.a
$(OUT)/gishur.o: src/gishur.c | $(OUT)
	$(CC) $(FLAGS) $(shell $(PC) --cflags gishur) -MMD -MP -c $< -o $@
$(OUT)/libushpar-gishur.a: $(OUT)/gishur.o
	$(AR) rcs $@ $^
$(OUT)/test-gishur: tests/gishur.c $(OUT)/libushpar-gishur.a $(OUT)/libushpar-author.a $(OUT)/libushpar.a
	$(CC) $(FLAGS) $(shell $(PC) --cflags gishur) $^ $(shell $(PC) --libs gishur) $(LDLIBS) -o $@
check-gishur: $(OUT)/test-gishur
	$<
install-gishur: install-sdk gishur
	install -m644 include/ushpar/gishur.h "$(DEST)/include/ushpar"
	install -m644 $(OUT)/libushpar-gishur.a "$(DEST)/lib"
	install -m644 pkgconfig/ushpar-gishur.pc "$(DEST)/lib/pkgconfig"
