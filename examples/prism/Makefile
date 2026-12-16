OUT ?= build
ROOT ?= ../../build
PREFIX ?= $(HOME)/.local
NOTO_DIR ?= /usr/share/fonts/noto
CC ?= cc
PKG_CONFIG ?= pkg-config
export PKG_CONFIG_PATH := $(PREFIX)/lib/pkgconfig:$(HOME)/.local/lib/pkgconfig:$(PKG_CONFIG_PATH)
PC = PKG_CONFIG_PATH="$(PKG_CONFIG_PATH)" $(PKG_CONFIG)
LIBS = umber harfbuzz freetype2 sdl3 libpng
WARN = -std=c11 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off
CFLAGS ?= -O3
PARALLEL ?= $(shell echo "int main(void) { return 0; }" | $(CC) -fopenmp -x c - -o /dev/null 2>/dev/null && echo -fopenmp)
FLAGS = $(PARALLEL) $(WARN) $(CPPFLAGS) $(CFLAGS) -I../../include -I../../player/vendor '-DNOTO_DIR="$(NOTO_DIR)"' $(shell $(PC) --cflags $(LIBS))
LINK = -L$(shell $(PC) --variable=libdir umber) -lumber_cpu $(shell $(PC) --libs $(LIBS)) -lm
OBJS = $(addprefix $(OUT)/,main.o scene.o paint.o caption.o glass.o room.o shelf.o)
.PHONY: all check
all: $(OUT)/prism
$(OUT):
	mkdir -p "$@"
$(OUT)/%.o: %.c | $(OUT)
	$(CC) $(FLAGS) -MMD -MP -c $< -o $@
$(OUT)/shelf.c: shelf.ush $(ROOT)/ushpar | $(OUT)
	$(ROOT)/ushpar compile $< --symbol prism_load --compact >$@.tmp && mv $@.tmp $@
$(OUT)/shelf.o: $(OUT)/shelf.c
	$(CC) $(FLAGS) -MMD -MP -c $< -o $@
$(OUT)/prism: $(OBJS) $(ROOT)/libushpar-registry.a $(ROOT)/libushpar.a
	$(CC) $(PARALLEL) $(LDFLAGS) $^ $(LINK) -o $@
check: all
	$(OUT)/prism --check
-include $(wildcard $(OUT)/*.d)
