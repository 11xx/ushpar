PREFIX ?= $(HOME)/.local
OUT ?= build
SDK_LIBS = ushpar ushpar-author ushpar-package ushpar-player-contract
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
OPTIONAL = $(OUT)/evaluation.o $(OUT)/surface.o $(OUT)/gesture.o $(OUT)/quality.o $(OUT)/palette.o
MODULES = $(RUNTIME) $(AUTHOR) $(OPTIONAL) $(OUT)/package.o
.PHONY: all sdk check check-sdk plans clean
all: sdk plans cli gishur
sdk: $(SDK_LIBS:%=$(OUT)/lib%.a)
$(OUT):
	mkdir -p $@
$(OUT)/%.o: src/%.c | $(OUT)
	$(CC) $(FLAGS) -MMD -MP -c $< -o $@
$(OUT)/libushpar.a: $(RUNTIME) $(OPTIONAL)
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
CHECKS = bake evaluation surface expr compiler edit package gesture quality palette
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
check: check-sdk check-cli check-gishur
.PHONY: cli check-cli
cli: $(OUT)/ushpar
$(OUT)/ushpar: tools/ushpar.c $(OUT)/schema.o $(AUTHOR) $(RUNTIME) $(OUT)/package.o
	$(CC) $(FLAGS) $(shell pkg-config --cflags json-c) $^ $(shell pkg-config --libs json-c) $(LDLIBS) -o $@
check-cli: cli plans
	python3 -IB tests/cli.py $(abspath $(OUT)/ushpar)
clean:
	rm -rf -- "$(OUT)"
-include $(wildcard $(OUT)/*.d)

.PHONY: install-sdk install-cli install
install-sdk: sdk
	install -d "$(DEST)/include/ushpar" "$(DEST)/lib/pkgconfig"
	install -m644 $(CORE_HEADERS) "$(DEST)/include/ushpar"
	install -m644 $(SDK_LIBS:%=$(OUT)/lib%.a) "$(DEST)/lib"
	install -m644 $(SDK_LIBS:%=pkgconfig/%.pc) "$(DEST)/lib/pkgconfig"
install-cli: cli
	install -Dm755 $(OUT)/ushpar "$(DEST)/bin/ushpar"
install: install-cli install-gishur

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
