PREFIX ?= $(HOME)/.local
export PKG_CONFIG_PATH := $(PREFIX)/lib/pkgconfig:$(HOME)/.local/lib/pkgconfig:$(PKG_CONFIG_PATH)
PKG_CONFIG ?= pkg-config
OUT ?= build
SDK = json-c libsystemd umber gishur harfbuzz freetype2 fontconfig libpng sdl3
ROOT ?= ../build
CPPFLAGS += -I../include -I$(OUT) -Isrc -Ivendor -D_POSIX_C_SOURCE=200809L $(shell $(PKG_CONFIG) --cflags $(SDK))
CFLAGS ?= -O3 -g
CFLAGS += -std=c11 -ffp-contract=off -Wall -Wextra -Wpedantic -Werror
LDLIBS += -L$(shell $(PKG_CONFIG) --variable=libdir umber) -lush_plat -lumber_cpu $(shell $(PKG_CONFIG) --libs $(SDK)) -lm -pthread -ldl
PLANS = $(addprefix $(OUT)/plan-,glasswave.o sleeve.o groove.o aurora.o)
CORE = $(addprefix $(OUT)/,view.o profile.o layout.o input.o art.o labels.o gpu.o software.o viscous.o edition_cpu.o platter.o carousel.o loupe.o schema.o gw_program.o builtins.o) $(PLANS) $(ROOT)/libushpar.a
TOOLS = $(OUT)/replay.o $(OUT)/plan-sources.o $(ROOT)/libushpar-package.a $(ROOT)/libushpar-author.a $(ROOT)/libushpar.a
$(OUT)/plan-%.o: $(ROOT)/%.c | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@
.PHONY: all run clean check
all: $(OUT)/glasswave $(OUT)/ushpar-player $(OUT)/ushpar-compare $(OUT)/libushpar-player.a $(OUT)/libushpar-player-tools.a
$(OUT)/test-warm: tests/warm.c $(OUT)/gpu.o $(OUT)/software.o $(OUT)/edition_cpu.o $(OUT)/loupe.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@
run: all
	$(OUT)/glasswave $(ARGS)
$(OUT):
	mkdir -p $@
$(OUT)/glass_%.inc: shaders/glass.% $(wildcard shaders/*.glsl) | $(OUT)
	glslangValidator -V --spirv-val -x $< -o $@
SHADER_FILES = $(OUT)/glass_vert.inc $(OUT)/glass_frag.inc $(OUT)/backdrop_frag.inc $(OUT)/resolve_frag.inc \
               $(OUT)/caustic_vert.inc $(OUT)/caustic_frag.inc $(OUT)/aot_bake_comp.inc $(OUT)/art_bake_comp.inc
$(OUT)/backdrop_frag.inc: shaders/backdrop.frag $(wildcard shaders/*.glsl) | $(OUT)
	glslangValidator -V --spirv-val -x $< -o $@
$(OUT)/resolve_frag.inc: shaders/glass.frag $(wildcard shaders/*.glsl) | $(OUT)
	glslangValidator -DGW_RESOLVE=1 -V --spirv-val -x $< -o $@
$(OUT)/caustic_vert.inc: shaders/caustic.vert shaders/ocean_common.glsl | $(OUT)
	glslangValidator -Ishaders -V --spirv-val -x $< -o $@
$(OUT)/caustic_frag.inc: shaders/caustic.frag | $(OUT)
	glslangValidator -V --spirv-val -x $< -o $@
$(OUT)/aot_bake_comp.inc: shaders/aot_bake.comp | $(OUT)
	glslangValidator -V --spirv-val -x $< -o $@
$(OUT)/art_bake_comp.inc: shaders/art_bake.comp | $(OUT)
	glslangValidator -V --spirv-val -x $< -o $@
$(OUT)/gpu.o: $(SHADER_FILES)
$(OUT)/profile.inc: tools/compile.py | $(OUT)
	python3 -IB $< > $@.new
	mv $@.new $@
$(OUT)/profile.o: $(OUT)/profile.inc
$(OUT)/%.o: src/%.c | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@
$(OUT)/glasswave: $(OUT)/main.o $(CORE)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@
$(OUT)/ushpar-compare: $(OUT)/compare.o $(CORE)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@
$(OUT)/test-%: tests/%.c $(OUT)/%.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@
check: $(OUT)/test-projections $(OUT)/test-focus $(OUT)/test-occlusion $(OUT)/test-timeline $(OUT)/test-loupe $(OUT)/test-carousel $(OUT)/test-platter $(OUT)/test-edition_cpu $(OUT)/test-replay $(OUT)/test-viscous $(OUT)/test-motion $(OUT)/test-art $(OUT)/test-input $(OUT)/test-software $(OUT)/test-labels $(OUT)/test-layout $(OUT)/test-profile $(OUT)/test-tuning
	python3 -IB tools/compile.py --check
	@for t in $^; do $$t || exit 1; done
clean:
	rm -rf -- $(OUT)
-include $(wildcard $(OUT)/*.d)

.PHONY: check-gpu
$(OUT)/slots/glass_frag.inc: tests/slots.frag $(wildcard shaders/*.glsl) | $(OUT)
	mkdir -p $(@D)
	glslangValidator -Ishaders -V --spirv-val -x $< -o $@
$(OUT)/test-gpu: tests/gpu.c $(OUT)/gpu.o $(OUT)/software.o $(OUT)/edition_cpu.o $(OUT)/loupe.o $(OUT)/layout.o $(OUT)/profile.o $(OUT)/viscous.o $(ROOT)/libushpar.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@
$(OUT)/test-slots: src/gpu.c tests/slots.c $(OUT)/slots/glass_frag.inc $(SHADER_FILES) src/gpu.h
	$(CC) -I$(OUT)/slots $(CPPFLAGS) $(CFLAGS) src/gpu.c tests/slots.c $(LDLIBS) -o $@
check-gpu: $(OUT)/test-retained $(OUT)/test-adaptive $(OUT)/test-replay $(OUT)/test-slots $(OUT)/test-gpu $(OUT)/test-tuning $(OUT)/test-motion $(OUT)/test-focus
	$(OUT)/test-slots
	$(OUT)/test-gpu
	$(OUT)/test-focus --gpu
	$(OUT)/test-tuning --gpu
	$(OUT)/test-adaptive
	$(OUT)/test-retained
	$(OUT)/test-replay --gpu
	$(OUT)/test-motion --gpu

$(OUT)/test-labels: tests/labels.c $(OUT)/labels.o $(OUT)/layout.o $(ROOT)/libushpar.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@

$(OUT)/test-input: tests/input.c $(OUT)/input.o $(OUT)/layout.o $(ROOT)/libushpar.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@

$(OUT)/test-layout: tests/layout.c $(OUT)/layout.o $(OUT)/input.o $(ROOT)/libushpar.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@

$(OUT)/test-profile: tests/profile.c $(OUT)/profile.o $(OUT)/layout.o $(OUT)/viscous.o $(ROOT)/libushpar.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@

$(OUT)/projections: scenarios/projections.c scenarios/scene_data.h $(CORE)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(CORE) $(LDLIBS) -o $@

$(OUT)/test-projections: tests/projections.c $(CORE)
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@

$(OUT)/test-focus: tests/focus.c $(CORE)
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@

$(OUT)/test-timeline: tests/timeline.c $(CORE)
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@

$(OUT)/test-tuning: tests/tuning.c $(CORE) $(ROOT)/libushpar-author.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@

$(OUT)/replay: scenarios/replay.c scenarios/scene_data.h $(CORE)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(CORE) $(LDLIBS) -o $@

.PHONY: check-response
check-response: $(OUT)/replay
	$(OUT)/replay < measurements/tide/spectrum.txt | python3 -IB measurements/tide/check.py


$(OUT)/test-adaptive: tests/adaptive.c $(OUT)/gpu.o $(OUT)/layout.o $(OUT)/profile.o $(OUT)/viscous.o $(ROOT)/libushpar.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@

$(OUT)/test-software: tests/software.c $(OUT)/software.o $(OUT)/edition_cpu.o $(OUT)/loupe.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@
$(OUT)/test-occlusion: tests/occlusion.c $(CORE) $(TOOLS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(CORE) $(TOOLS) $(LDLIBS) -lz -o $@

$(OUT)/test-replay: tests/replay.c $(CORE) $(TOOLS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(CORE) $(TOOLS) $(LDLIBS) -lz -o $@
$(OUT)/test-motion: tests/motion.c $(CORE) $(TOOLS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(CORE) $(TOOLS) $(LDLIBS) -lz -o $@
$(OUT)/test-platter: tests/platter.c $(OUT)/platter.o $(OUT)/layout.o $(ROOT)/libushpar.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@

$(OUT)/test-carousel: tests/carousel.c $(OUT)/carousel.o $(OUT)/layout.o $(OUT)/input.o $(ROOT)/libushpar.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@

$(OUT)/test-retained: tests/retained.c $(OUT)/gpu.o $(OUT)/layout.o $(OUT)/profile.o $(OUT)/viscous.o $(ROOT)/libushpar.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -o $@

$(OUT)/author.o: src/main.c | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -DGW_AUTHORING=1 -MMD -MP -c $< -o $@
$(OUT)/ushpar-player: $(OUT)/author.o $(OUT)/open_design.o $(CORE) $(TOOLS)
	$(CC) $(LDFLAGS) $(OUT)/author.o $(OUT)/open_design.o $(CORE) $(TOOLS) $(LDLIBS) -lz -o $@
$(OUT)/libushpar-player-tools.a: $(filter %.o,$(TOOLS))
	$(AR) rcs $@ $^
$(OUT)/libushpar-player.a: $(filter %.o,$(CORE))
	$(AR) rcs $@ $^
.PHONY: check-cli
check-cli: $(OUT)/glasswave $(OUT)/ushpar-player $(OUT)/test-replay
	python3 -IB tests/cli.py $^

$(OUT)/test-handoff: tests/handoff.c $(CORE) $(TOOLS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(CORE) $(TOOLS) $(LDLIBS) -lz -Wl,--wrap=SDL_AcquireGPUCommandBuffer \
	    -Wl,--wrap=SDL_WaitAndAcquireGPUSwapchainTexture -Wl,--wrap=SDL_CreateGPUGraphicsPipeline -o $@
.PHONY: check-window
check-window: $(OUT)/test-handoff $(OUT)/test-warm $(OUT)/test-gpu
	@for t in $^; do ./tests/isolated-window "$$t" --window || exit 1; done
