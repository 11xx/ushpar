PREFIX ?= $(HOME)/.local
OUT ?= build
CC ?= cc
PKG_CONFIG ?= pkg-config
NOTO_DIR ?= /usr/share/fonts/noto
CFLAGS ?= -O2
WARN = -std=c11 -ffp-contract=off -Wall -Wextra -Wpedantic -Werror -ffunction-sections -fdata-sections
FLAGS = -I../../include $(CPPFLAGS) $(CFLAGS) $(WARN)
LINK = $(LDFLAGS) -Wl,--gc-sections
SDK = $(abspath $(OUT)/sdk)
RUNTIME = $(SDK)/libushpar.a
REGISTRY = $(SDK)/libushpar-registry.a
AUTHOR = $(SDK)/libushpar-author.a
DEPS = $(wildcard ../../src/*.[ch] ../../include/ushpar/*.h) ../../Makefile
CORE = $(OUT)/desk.o $(OUT)/sound.o $(RUNTIME)
PC = PKG_CONFIG_PATH="$(PREFIX)/lib/pkgconfig:$$PKG_CONFIG_PATH" $(PKG_CONFIG)
CPU = umber freetype2 harfbuzz
PAINT = -L$(shell $(PC) --variable=libdir umber) -lumber_cpu $(shell $(PC) --libs $(CPU))

.PHONY: all events check check-contract size window check-window
all: events
$(OUT):
	mkdir -p $@
$(RUNTIME) $(REGISTRY) $(AUTHOR) &: $(DEPS) | $(OUT)
	$(MAKE) -C ../.. OUT=$(SDK) sdk
$(OUT)/%.o: %.c | $(OUT)
	$(CC) $(FLAGS) -MMD -MP -c $< -o $@
$(OUT)/bake: $(OUT)/bake.o $(OUT)/desk.o $(REGISTRY) $(AUTHOR) $(RUNTIME)
	$(CC) $(LINK) $^ -lm -o $@
$(OUT)/sound.c: sound.ush $(OUT)/bake
	$(OUT)/bake < $< >$@.tmp && mv $@.tmp $@
$(OUT)/sound.o: $(OUT)/sound.c
	$(CC) $(FLAGS) -MMD -MP -c $< -o $@
$(OUT)/events: $(OUT)/replay.o $(CORE)
	$(CC) $(LINK) $^ -lm -o $@
events: $(OUT)/events
	$<
$(OUT)/paint.o: paint.c | $(OUT)
	$(CC) $(FLAGS) '-DNOTO_DIR="$(NOTO_DIR)"' $(shell $(PC) --cflags $(CPU)) -MMD -MP -c $< -o $@
$(OUT)/png.o: replay.c | $(OUT)
	$(CC) $(FLAGS) -DDESK_PNG $(shell $(PC) --cflags libpng) -MMD -MP -c $< -o $@
$(OUT)/replay: $(OUT)/png.o $(OUT)/paint.o $(CORE)
	$(CC) $(LINK) $^ $(PAINT) $(shell $(PC) --libs libpng) -lm -o $@
$(OUT)/window.o: window.c | $(OUT)
	$(CC) $(FLAGS) $(shell $(PC) --cflags sdl3) -MMD -MP -c $< -o $@
$(OUT)/sound-desk: $(OUT)/window.o $(OUT)/paint.o $(CORE)
	$(CC) $(LINK) $^ $(PAINT) $(shell $(PC) --libs sdl3) -lm -o $@
window: $(OUT)/sound-desk
check-window: $(OUT)/sound-desk
	$< --check
size: $(OUT)/events $(OUT)/replay
	size $^ $(SDK)/surface.o
	size -A $^ | grep -E '(events|replay|^\.text |^\.rodata )'
	readelf -d $^ >$(OUT)/dynamic.txt
	grep NEEDED $(OUT)/dynamic.txt
	! grep -Ei 'NEEDED.*(vulkan|SDL|studio)' $(OUT)/dynamic.txt
	nm -S $^ >$(OUT)/symbols.txt
	! grep -E ' (usp_(compile|emit_c|expr_compile|expr_emit_c|edit_|editor_|package_|registry_|instance_)|umber_(vulkan|studio)|vk[A-Z]|SDL_)' $(OUT)/symbols.txt
check-contract: $(OUT)/bake sound.ush check-contract.sh
	bash check-contract.sh $(OUT)/bake sound.ush $(OUT)
check: events size check-contract
	$(OUT)/replay $(OUT)/wide.png $(OUT)/changed.png $(OUT)/narrow.png
-include $(wildcard $(OUT)/*.d)
