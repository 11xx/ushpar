#define _POSIX_C_SOURCE 200809L
#include "replay.h"

#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <zlib.h>

#include "gw_source.h"

#define CHECK(expr)                                                                                                    \
    do {                                                                                                               \
        if (!(expr)) {                                                                                                 \
            fprintf(stderr, "replay:%d %s (%s)\n", __LINE__, #expr, SDL_GetError());                                   \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

enum { WIDTH = 360, HEIGHT = 640, BYTES = WIDTH * HEIGHT * 4 };

static const char design[] = "ushpar 1 player fixture\r\n"
                             "title Étude\r\n"
                             "version 4\r\n"
                             "require transport\r\n"
                             "site scene glasswave\r\n"
                             "  param intensity 1 0 2\r\n"
                             "  bind key = warm\r\n"
                             "  bind fill = cool\r\n"
                             "site play sphere\r\n"
                             "  bind amber = scene.intensity *\tvolume * precision.angle  // lumière\r\n"
                             "site water pool\r\n"
                             "site wave fins\r\n"
                             "site lens crystal\r\n"
                             "site cover print\r\n"
                             "site volume bead\r\n"
                             "site title text\r\n"
                             "site byline text\r\n"
                             "site timeline ruler\r\n"
                             "site queue strip\r\n"
                             "  param mode 1 0 1\r\n"
                             "site backdrop haze\r\n"
                             "site transport controls\r\n"
                             "site precision knob\r\n"
                             "  param angle .5 0 1\r\n"
                             "  bind cx = width * .18\r\n"
                             "  bind cy = height * .21\r\n"
                             "  bind size = dp * 90\r\n"
                             "site magnifier crystal\r\n"
                             "  param lens 1 0 2\r\n"
                             "  bind cx = width * mix(.3,.7,precision.angle)\r\n"
                             "  bind cy = height * .42\r\n"
                             "  bind size = dp * 140\r\n";

static char *read_text(const char *path) {
    struct stat st;
    CHECK(!stat(path, &st) && (st.st_mode & 0777) == 0600 && st.st_size > 0);
    size_t n = (size_t)st.st_size;
    char *text = malloc(n + 1);
    FILE *file = fopen(path, "rb");
    CHECK(text && file && fread(text, 1, n, file) == n && !fclose(file));
    text[n] = 0;
    return text;
}

static void check_metadata(const char *source, bool custom, SDL_GPUDevice *device) {
    char *copy = read_text("pin.ush");
    char *metadata = read_text("pin.replay.json");
    CHECK(!strcmp(copy, source));
    char hash[32];
    CHECK(snprintf(hash, sizeof hash, "%016" PRIx64, usp_hash(source, strlen(source))) == 16);
    CHECK(strstr(metadata, hash) && strstr(metadata, "\"site\": \"play\""));
    CHECK(strstr(metadata, "\"scene_properties\": [") && strstr(metadata, "\"bind\":\"key\""));
    CHECK(strstr(metadata, device ? "\"renderer\": \"vulkan\"" : "\"renderer\": \"cpu\""));
#if SDL_VERSION_ATLEAST(3, 4, 0)
    if (device && *SDL_GetStringProperty(SDL_GetGPUDeviceProperties(device), SDL_PROP_GPU_DEVICE_NAME_STRING, "")) {
        CHECK(strstr(metadata, "\"adapter\": "));
    }
#endif
    CHECK(!strstr(metadata, "occurrence-") && !strstr(metadata, "Undertow"));
    if (custom) {
        CHECK(strstr(metadata, "\"clock\": 2.75, \"frozen\": true"));
        CHECK(strstr(metadata, "\"package\": \"fixture\""));
        CHECK(strstr(metadata, "\"source\":\"scene.intensity *\\u0009volume * precision.angle\""));
        CHECK(strstr(metadata, "\"bind\":\"amber\",\"value\":0.63"));
        CHECK(strstr(metadata, "\"precision.angle\":0.875"));
        CHECK(strstr(metadata, "\"param\":\"angle\",\"authored\":0.5,\"value\":0.875"));
        CHECK(strstr(metadata, "\"scene.intensity\":1"));
    }
    free(copy);
    free(metadata);
}

static void check_archive(size_t source_size, size_t visible, bool custom) {
    CHECK(visible < GW_TRACKS);
    size_t n;
    const usp_signal *signals = gw_signals(&n);
    size_t expected = 56 + source_size + sizeof(gw_uniforms) + visible * GW_ART_SIDE * GW_ART_SIDE * 4u + BYTES;
    for (size_t i = 0; i < n; i++) {
        expected += strlen(signals[i].name) + 2 + 3 * sizeof(double);
    }
    if (!visible) {
        expected += 4;
    }
    if (custom) {
        expected += sizeof(uint32_t) + sizeof "precision" + sizeof "angle" + 2 * sizeof(double);
    }
    gzFile file = gzopen("pin.replay", "rb");
    CHECK(file);
    uint8_t *data = malloc(expected + 1);
    CHECK(data && gzread(file, data, (unsigned)expected + 1u) == (int)expected && gzclose(file) == Z_OK);
    const char hidden[] = "occurrence-";
    for (size_t i = 0; i + sizeof hidden <= expected; i++) {
        CHECK(memcmp(data + i, hidden, sizeof hidden - 1));
    }
    free(data);
}

static void reject_collisions(gw_view *view, usp_editor *editor, const gw_target *target) {
    CHECK(!symlink("pin.ush", "collision.replay"));
    CHECK(!gw_replay_save("collision", view, editor, target, .5f, .5f, NULL));
    CHECK(access("collision.ush", F_OK) && access("collision.replay.json", F_OK));
    struct stat st;
    CHECK(!lstat("collision.replay", &st) && S_ISLNK(st.st_mode));
    CHECK(!unlink("collision.replay"));
    CHECK(!gw_replay_save("pin", view, editor, target, .5f, .5f, NULL));
}

static void check_knob(gw_view *view, usp_editor *editor) {
    gw_target target;
    CHECK(gw_site_target(view, "precision", &target));
    CHECK(gw_replay_save("knob", view, editor, &target, .5f, .5f, NULL));
    char *metadata = read_text("knob.replay.json");
    CHECK(strstr(metadata, "\"site\": \"precision\""));
    CHECK(strstr(metadata, "\"param\":\"angle\",\"min\":0,\"max\":1,\"value\":0.875"));
    CHECK(strstr(metadata, "\"source\":\".5\""));
    free(metadata);
    CHECK(!unlink("knob.ush") && !unlink("knob.replay.json") && !unlink("knob.replay"));
}

static void reject_damage(void) {
    struct stat st;
    CHECK(!stat("pin.replay", &st) && (st.st_mode & 0777) == 0600 && st.st_size > 10);
    CHECK(!symlink("pin.replay", "link") && !gw_replay_open("link", NULL) && !unlink("link"));
    CHECK(!truncate("pin.replay", st.st_size - 1));
    CHECK(!gw_replay_open("pin.replay", NULL));
    CHECK(!unlink("pin.replay"));
    CHECK(!mkfifo("fifo", 0600) && !gw_replay_open("fifo", NULL) && !unlink("fifo"));
}

static void check_pixels(const gw_replay *r, const uint8_t *expected, const uint8_t *actual) {
    if (!memcmp(expected, actual, BYTES)) {
        return;
    }
    size_t changed = 0, index = 0;
    int maximum = 0;
    for (size_t i = 0; i < BYTES; i++) {
        int delta = abs((int)expected[i] - actual[i]);
        if (delta) {
            changed++;
        }
        if (delta > maximum) {
            index = i;
            maximum = delta;
        }
    }
    fprintf(stderr, "%.60s\n%zu differing bytes. Largest delta %d at (%zu, %zu), channel %zu, expected %u, got %u.\n",
            gw_replay_source(r, NULL), changed, maximum, index / 4 % WIDTH, index / 4 / WIDTH, index % 4,
            (unsigned)expected[index], (unsigned)actual[index]);
    exit(1);
}

static void verify_render(const gw_replay *r, gw_gpu *gpu, const uint8_t *clean, uint8_t *out, usp_editor *editor,
                          bool custom) {
    CHECK(gw_replay_width(r) == WIDTH && gw_replay_height(r) == HEIGHT && gw_replay_vulkan(r) == (gpu != NULL));
    CHECK(gw_replay_render(r, gpu, NULL, out, NULL));
    check_pixels(r, clean, out);
    if (custom) {
        CHECK(usp_editor_undo(editor, NULL));
    }
    CHECK(gw_replay_render(r, gpu, usp_editor_program(editor), out, NULL));
    check_pixels(r, clean, out);
    if (custom) {
        CHECK(usp_editor_redo(editor, NULL));
        CHECK(!gw_replay_render(r, gpu, gw_builtin(GW_SLEEVE), out, NULL));
        CHECK(gw_replay_render(r, gpu, usp_editor_program(editor), out, NULL) && memcmp(clean, out, BYTES));
        CHECK(gw_replay_render(r, gpu, NULL, out, NULL));
        check_pixels(r, clean, out);
    }
}

static gw_target draw_sample(gw_view *view, bool custom, bool empty, uint8_t *out) {
    uint8_t *layer = malloc(BYTES);
    CHECK(layer);
    memset(layer, 255, BYTES);
    gw_frame frame = {
        .count = empty ? 0 : GW_TRACKS,
        .duration = empty ? 0 : 240,
        .elapsed = empty ? 0 : 72,
        .volume = .72f,
        .connected = true,
        .playing = !empty,
        .can_volume = true,
        .can_seek = !empty,
        .bands = {.21f, .7f, .03f},
    };
    uint8_t colors[GW_TRACKS][4];
    for (int i = 0; i < frame.count; i++) {
        colors[i][0] = (uint8_t)(8 + 40 * i);
        colors[i][1] = (uint8_t)(214 - 9 * i);
        colors[i][2] = (uint8_t)(38 + 19 * i);
        colors[i][3] = 255;
        gw_track *track = frame.tracks + i;
        int written = snprintf(track->id, sizeof track->id, "occurrence-%d", i);
        CHECK(written > 0 && (size_t)written < sizeof track->id);
        CHECK(SDL_strlcpy(track->title, "Undertow", sizeof track->title) < sizeof track->title);
        track->rgba = colors[i];
        track->width = 1;
        track->height = 1;
        track->image_revision = 1;
    }
    gw_quality(view, .75f);
    CHECK(gw_draw(view, &frame, WIDTH, HEIGHT, 2.75, out));
    if (custom) {
        CHECK(gw_adjust(view, "precision", .875));
    }
    gw_freeze(view, custom);
    gw_overlay(view, layer, WIDTH, HEIGHT, 1);
    CHECK(gw_draw(view, &frame, WIDTH, HEIGHT, 2.875, out));
    free(layer);
    gw_target target;
    gw_box dial = gw_controls(view)->dial;
    CHECK(gw_pick(view, dial.x + dial.w * .5f, dial.y + dial.h * .5f, &target));
    CHECK(!strcmp(gw_target_site(&target), "play"));
    return target;
}

static bool write_fixture(const char *base) {
    size_t length, count;
    const char *source = gw_builtin_source(GW_GLASS, &length);
    const usp_signal *signals = gw_signals(&count);
    usp_error error = {0};
    usp_editor *editor = usp_editor_open(source, length, signals, count, gw_validate, NULL, &error);
    gw_view *view = gw_open(NULL, GW_GLASS, false, true);
    CHECK(view && editor && gw_activate(view, usp_editor_program(editor), &error));
    gw_target play = draw_sample(view, false, false, NULL);
    bool ok = gw_replay_save(base, view, editor, &play, .5f, .5f, &error);
    if (!ok) {
        fprintf(stderr, "Saving fixture failed. %s\n", error.message);
    }
    gw_close(view);
    usp_editor_close(editor);
    return ok;
}

static void roundtrip(gw_style style, bool custom, SDL_GPUDevice *device, bool empty) {
    size_t n, count;
    const char *source = gw_builtin_source(style, &n);
    if (custom) {
        source = design;
        n = sizeof design - 1;
    }
    const usp_signal *signals = gw_signals(&count);
    usp_error error = {0};
    usp_editor *editor = usp_editor_open(source, n, signals, count, gw_validate, NULL, &error);
    gw_host host = {.device = device};
    gw_view *view = gw_open_on(NULL, style, false, &host);
    CHECK(view && editor && gw_activate(view, usp_editor_program(editor), &error));
    uint8_t *clean = malloc(BYTES);
    uint8_t *out = malloc(BYTES);
    CHECK(clean && out);
    gw_target target = draw_sample(view, custom, empty, out);
    CHECK(gw_capture(view, clean, WIDTH, HEIGHT) && memcmp(clean, out, BYTES));
    if (!gw_replay_save("pin", view, editor, &target, .5f, .5f, &error)) {
        fprintf(stderr, "Saving pin failed. %s\n", error.message);
        exit(1);
    }
    reject_collisions(view, editor, &target);
    check_metadata(source, custom, device);
    check_archive(n, empty ? 0 : (size_t)gw_controls(view)->visible + 1u, custom);
    if (custom) {
        check_knob(view, editor);
        usp_edit change = {.site = "precision", .name = "angle", .param = {.expected = .5, .value = .25}};
        CHECK(usp_editor_apply(editor, usp_editor_revision(editor), &change, 1, NULL, &error));
        CHECK(!gw_replay_save("stale", view, editor, &target, .5f, .5f, &error) && access("stale.ush", F_OK));
    }
    gw_close(view);
    CHECK(!unlink("pin.ush") && !unlink("pin.replay.json"));
    gw_replay *r = gw_replay_open("pin.replay", &error);
    CHECK(r && !strcmp(gw_replay_source(r, &count), source) && count == n);
    gw_gpu *gpu = device ? gw_gpu_open_on(NULL, device) : NULL;
    CHECK(!device || gpu);
    verify_render(r, gpu, clean, out, editor, custom);
    gw_gpu_close(gpu);
    gw_replay_close(r);
    usp_editor_close(editor);
    reject_damage();
    free(out);
    free(clean);
}

static const char optics_design[] = "ushpar 1 player optics_fixture\n"
                                    "title Optics\n"
                                    "version 1\n"
                                    "require transport\n"
                                    "site scene glasswave\n"
                                    "  param light_yaw -35 -180 180\n"
                                    "  param light_elev 42 2 88\n"
                                    "  param highlight_gain 1.25 0 2\n"
                                    "  param env_angle 0 -180 180\n"
                                    "  param env_blur 0.25 0 1\n"
                                    "  param env_parallax 0.65 0 1\n"
                                    "  bind key = warm\n"
                                    "  bind fill = cool\n"
                                    "site water pool\n"
                                    "  param surface_mode 0 0 1\n"
                                    "  param waterline 0.46 0.1 0.9\n"
                                    "  param depth 1.2 0.05 4\n"
                                    "  param meniscus 1.1 0 2\n"
                                    "  param absorb_r 1.2 0 4\n"
                                    "  param absorb_g 0.42 0 4\n"
                                    "  param absorb_b 0.22 0 4\n"
                                    "  param caustic_min 0.50 0 1\n"
                                    "  param caustic_max 0.72 0 1\n"
                                    "  param caustic_spread 1.0 0 2\n"
                                    "  param caustic_gain 1.3 0 2\n"
                                    "site wave fins\n"
                                    "site lens crystal\n"
                                    "  param ior 1.50 1 1.8\n"
                                    "  param dispersion 0.85 0 2\n"
                                    "  param entry_exit 0.60 0 1\n"
                                    "  param env_reflect 1.15 0 2\n"
                                    "  param focal_x 0 -0.5 0.5\n"
                                    "  param focal_y 0 -0.5 0.5\n"
                                    "  param tint_r 1.0 0 2\n"
                                    "  param tint_g 1.0 0 2\n"
                                    "  param tint_b 1.0 0 2\n"
                                    "  param transmit_gain 1.0 0 2\n"
                                    "site play sphere\n"
                                    "site cover print\n"
                                    "site volume bead\n"
                                    "site title text\n"
                                    "site byline text\n"
                                    "site timeline ruler\n"
                                    "site queue strip\n"
                                    "site backdrop haze\n"
                                    "site transport controls\n";

static void roundtrip_optics(SDL_GPUDevice *device) {
    size_t count;
    const usp_signal *signals = gw_signals(&count);
    usp_error error = {0};
    usp_editor *editor =
        usp_editor_open(optics_design, sizeof optics_design - 1, signals, count, gw_validate, NULL, &error);
    gw_host host = {.device = device};
    gw_view *view = gw_open_on(NULL, GW_GLASS, false, &host);
    CHECK(view && editor && gw_activate(view, usp_editor_program(editor), &error));
    uint8_t *clean = malloc(BYTES);
    uint8_t *out = malloc(BYTES);
    uint8_t *patched = malloc(BYTES);
    CHECK(clean && out && patched);
    gw_target target = draw_sample(view, false, false, out);
    CHECK(gw_capture(view, clean, WIDTH, HEIGHT));
    CHECK(gw_replay_save("optpin", view, editor, &target, .5f, .5f, &error));
    gw_close(view);

    gw_replay *r = gw_replay_open("optpin.replay", &error);
    CHECK(r);
    gw_gpu *gpu = device ? gw_gpu_open_on(NULL, device) : NULL;
    CHECK(!device || gpu);
    /* Re-rendering with captured uniforms AND re-evaluating optics_design must match bit-for-bit! */
    CHECK(gw_replay_render(r, gpu, NULL, out, &error));
    check_pixels(r, clean, out);
    CHECK(gw_replay_render(r, gpu, usp_editor_program(editor), out, &error));
    check_pixels(r, clean, out);

    /* Patching water.surface_mode (0 -> 1) and scene.light_yaw (-35 -> 65) updates replay visibly. */
    usp_edit edits[2] = {
        {.site = "water", .name = "surface_mode", .param = {.expected = 0.0, .value = 1.0}},
        {.site = "scene", .name = "light_yaw", .param = {.expected = -35.0, .value = 65.0}},
    };
    CHECK(usp_editor_apply(editor, usp_editor_revision(editor), edits, 2, NULL, &error));
    CHECK(gw_replay_render(r, gpu, usp_editor_program(editor), patched, &error));
    CHECK(memcmp(clean, patched, BYTES) != 0);

    gw_gpu_close(gpu);
    gw_replay_close(r);
    usp_editor_close(editor);
    CHECK(!unlink("optpin.ush") && !unlink("optpin.replay.json") && !unlink("optpin.replay"));
    free(clean);
    free(out);
    free(patched);
}

int main(int argc, char **argv) {
    bool vulkan = argc == 2 && !strcmp(argv[1], "--gpu");
    bool fixture = argc == 3 && !strcmp(argv[1], "--fixture");
    CHECK(argc == 1 || vulkan || fixture);
    CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE));
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    if (fixture) {
        bool ok = write_fixture(argv[2]);
        SDL_Quit();
        return ok ? 0 : 1;
    }
    const char *root = getenv("XDG_CACHE_HOME");
    char path[PATH_MAX];
    int n = snprintf(path, sizeof path, "%s/replay-XXXXXX", root && *root ? root : ".");
    CHECK(n > 0 && (size_t)n < sizeof path && mkdtemp(path) && !chdir(path));
    /* Independently selected Vulkan devices may resolve to different adapters.
       The view and replay use separate renderers on one physical device. */
    SDL_GPUDevice *device = vulkan ? SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan") : NULL;
    CHECK(!vulkan || device);
    for (int i = 0; i < GW_STYLES; i++) {
        roundtrip((gw_style)i, false, device, false);
    }
    roundtrip(GW_GLASS, true, device, false);
    roundtrip(GW_GROOVE, false, device, true);
    roundtrip_optics(device);
    if (device) {
        SDL_DestroyGPUDevice(device);
    }
    CHECK(!chdir("..") && !rmdir(strrchr(path, '/') + 1));
    SDL_Quit();
    printf("Replay, source provenance, optics and privacy passed (%s)\n", vulkan ? "Vulkan" : "software");
    return 0;
}
