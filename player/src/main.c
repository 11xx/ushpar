#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <png.h>

#include "../scenarios/scene_data.h"
#include "gw_program.h"

#ifndef GW_AUTHORING
#define GW_AUTHORING 0
#endif

#if GW_AUTHORING
#include "open_design.h"
#include "replay.h"

typedef struct adjustment {
    char name[USP_NAME];
    double value;
} adjustment;
#endif

typedef struct options {
    const char *shot;
    bool cpu, reduced, paused, empty, fullscreen;
    int w, h, bench, film, fps, slot;
    double time, position;
    gw_style style;
    float scale;
#if GW_AUTHORING
    const char *source, *replay;
    adjustment knobs[4];
    size_t count;
#endif
} options;

static void usage(FILE *out, const char *name) {
    fprintf(out,
            "Usage: %s [options]\n"
#ifndef GW_SINGLE_STYLE
            "  --style glasswave|sleeve|groove|aurora  Choose a built-in design (--sleeve for Sleeve)\n"
#endif
            "  --scale auto|1|0.75|0.5  Vulkan backdrop resolution\n"
            "  --size WxH  --fullscreen  --cpu  --reduced\n"
            "  --track 1..6  --position 0..1  --paused  --empty\n"
            "  --shot FILE.png | --film N (raw RGBA8 on stdout) | --bench N\n"
            "  --time SECONDS  --fps HZ  --help\n"
#if GW_AUTHORING
            "  --source FILE.ush|FILE.ushpack  Load a player design. Press R to reload.\n"
            "  --set KNOB=0..1  Set a source knob at startup. Repeat for other knobs.\n"
            "  --replay FILE.replay [--source PATCH.ush] --shot FILE.png [--cpu]\n"
#endif
            "Without an output option the demo opens a window."
#ifndef GW_SINGLE_STYLE
            " Use 1..4 or V to switch designs."
#endif
            "\n",
            name);
}

static bool integer(const char *s, int min, int max, char separator, int *out) {
    if (*s < '0' || *s > '9') {
        return false;
    }
    errno = 0;
    char *end;
    long value = strtol(s, &end, 10);
    if (errno || *end != separator || value < min || value > max) {
        return false;
    }
    *out = (int)value;
    return true;
}

static bool number(const char *s, double min, double max, double *out) {
    if (!*s || s[strspn(s, "+-.0123456789Ee")]) {
        return false;
    }
    errno = 0;
    char *end;
    double value = strtod(s, &end);
    if (errno || *end || !isfinite(value) || value < min || value > max) {
        return false;
    }
    *out = value;
    return true;
}

#if GW_AUTHORING
static bool set_knob(options *o, const char *s) {
    size_t n = strcspn(s, "=");
    if (!n || n >= USP_NAME || !s[n] || o->count == sizeof o->knobs / sizeof *o->knobs) {
        return false;
    }
    adjustment *a = o->knobs + o->count;
    if (!number(s + n + 1, 0, 1, &a->value)) {
        return false;
    }
    memcpy(a->name, s, n);
    a->name[n] = 0;
    for (size_t i = 0; i < o->count; i++) {
        if (!strcmp(a->name, o->knobs[i].name)) {
            return false;
        }
    }
    o->count++;
    return true;
}
#endif

static bool select_style(options *o, const char *id) {
    for (int i = 0; i < GW_STYLES; i++) {
        if (!strcmp(id, gw_style_id((gw_style)i))) {
            o->style = (gw_style)i;
            return true;
        }
    }
    return false;
}

static bool parse_sample(options *o, const char *arg, const char *value) {
    if (!strcmp(arg, "--size")) {
        const char *height = strchr(value, 'x');
        return height && integer(value, 120, 8192, 'x', &o->w) && integer(height + 1, 120, 8192, 0, &o->h);
    }
    if (!strcmp(arg, "--track")) {
        int track;
        if (!integer(value, 1, GW_TRACKS, 0, &track)) {
            return false;
        }
        o->slot = track - 1;
        return true;
    }
    if (!strcmp(arg, "--scale")) {
        if (!strcmp(value, "auto")) {
            o->scale = 0;
        } else if (!strcmp(value, "1")) {
            o->scale = 1;
        } else if (!strcmp(value, "0.75")) {
            o->scale = .75f;
        } else if (!strcmp(value, "0.5")) {
            o->scale = .5f;
        } else {
            return false;
        }
        return true;
    }
    if (!strcmp(arg, "--position")) {
        return number(value, 0, 1, &o->position);
    }
    if (!strcmp(arg, "--time")) {
        return number(value, -1e9, 1e9, &o->time);
    }
    if (!strcmp(arg, "--fps")) {
        return integer(value, 1, 1000, 0, &o->fps);
    }
    if (!strcmp(arg, "--film") || !strcmp(arg, "--bench")) {
        return !o->film && !o->bench && integer(value, 1, 500000, 0, !strcmp(arg, "--film") ? &o->film : &o->bench);
    }
    return false;
}

static bool parse(int argc, char **argv, options *o) {
    bool sample = false;
#ifdef GW_SINGLE_STYLE
    o->style = GW_SINGLE_STYLE;
    bool style = true;
#else
    bool style = false;
#endif
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!strcmp(arg, "--cpu")) {
            o->cpu = true;
            continue;
        }
        if (!strcmp(arg, "--shot") && !o->shot && i + 1 < argc) {
            o->shot = argv[++i];
            if (!*o->shot || !strncmp(o->shot, "--", 2)) {
                return false;
            }
            continue;
        }
#if GW_AUTHORING
        if (!strcmp(arg, "--source") && !o->source && i + 1 < argc) {
            o->source = argv[++i];
            continue;
        }
        if (!strcmp(arg, "--replay") && !o->replay && i + 1 < argc) {
            o->replay = argv[++i];
            continue;
        }
        if (!strcmp(arg, "--set") && i + 1 < argc) {
            if (!set_knob(o, argv[++i])) {
                return false;
            }
            continue;
        }
#endif
        sample = true;
        if (!strcmp(arg, "--reduced")) {
            o->reduced = true;
        } else if (!strcmp(arg, "--paused")) {
            o->paused = true;
        } else if (!strcmp(arg, "--empty")) {
            o->empty = true;
        } else if (!strcmp(arg, "--fullscreen")) {
            o->fullscreen = true;
        } else if (!strcmp(arg, "--sleeve") || !strcmp(arg, "--style")) {
            if (style || (!strcmp(arg, "--style") && i + 1 >= argc)) {
                return false;
            }
            style = true;
            if (!select_style(o, !strcmp(arg, "--sleeve") ? "sleeve" : argv[++i])) {
                return false;
            }
        } else if (i + 1 >= argc || !parse_sample(o, arg, argv[++i])) {
            return false;
        }
    }
#if GW_AUTHORING
    if ((o->source && (style || !*o->source || !strncmp(o->source, "--", 2))) || (o->count && !o->source) ||
        (o->replay && (sample || !o->shot || o->count || !*o->replay || !strncmp(o->replay, "--", 2)))) {
        return false;
    }
    if (gw_output_conflict(o->shot, o->source) || gw_output_conflict(o->shot, o->replay)) {
        fprintf(stderr, "Choose an output file separate from the input.\n");
        return false;
    }
#else
    (void)sample;
#endif
    return !(o->shot && (o->bench || o->film));
}

static bool command(gw_view *v, gw_frame *f, gw_intent m) {
    switch (m.action) {
    case GW_ADJUST:
    case GW_NONE:
        break;
    case GW_QUEUE:
    case GW_EXIT:
        return false;
    case GW_SWITCH: {
#ifndef GW_SINGLE_STYLE
        gw_style style = m.value >= 0 && m.value < (double)GW_STYLES
                             ? (gw_style)m.value
                             : (gw_style)((gw_current_style(v) + 1) % GW_STYLES);
        if (style == gw_current_style(v) && gw_active(v) != gw_builtin(style)) {
            gw_activate(v, NULL, NULL);
        } else {
            gw_select(v, style, gw_reduced(v));
        }
#endif
        break;
    }
    case GW_MOTION:
        gw_select(v, gw_current_style(v), !gw_reduced(v));
        break;
    case GW_SEEK:
        f->elapsed = m.value * f->duration;
        break;
    case GW_VOLUME:
        f->volume = (float)m.value;
        break;
    case GW_SHUFFLE:
        f->shuffle = !f->shuffle;
        break;
    case GW_LIKE:
        f->liked = !f->liked;
        break;
    case GW_REPEAT:
        f->repeat = (f->repeat + 1) % 3;
        break;
    case GW_TOGGLE:
        f->playing = !f->playing;
        break;
    case GW_MOVE: {
        gw_track thumb = f->tracks[m.slot];
        int step = m.slot < m.target ? 1 : -1;
        for (int i = m.slot; i != m.target; i += step) {
            f->tracks[i] = f->tracks[i + step];
        }
        f->tracks[m.target] = thumb;
        f->revision++;
        break;
    }
    case GW_PREVIOUS:
    case GW_FORWARD:
    case GW_PLAY: {
        gw_frame before = *f;
        int n = m.action == GW_PREVIOUS ? f->count - 1 : m.action == GW_FORWARD ? 1 : m.slot;
        for (int i = 0; i < f->count; i++) {
            f->tracks[i] = before.tracks[(i + n) % f->count];
        }
        f->elapsed = 0;
        f->playing = true;
        f->epoch++;
        f->revision++;
        f->liked = false;
        break;
    }
    }
    return true;
}

static double refresh_rate(SDL_Window *window) {
    const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    return mode && mode->refresh_rate >= 20 && mode->refresh_rate <= 1000 ? mode->refresh_rate : 60;
}

static bool live(gw_view *v, gw_frame *f, SDL_Window *win, const options *o) {
    double now = o->time;
    double hz = refresh_rate(win);
    Uint64 previous = SDL_GetTicksNS();
    bool idle = false, fault = false, redraw = true;
    const char *driver = gw_driver(v);
    Uint64 deadline = 0;
    for (;;) {
        Uint64 start = SDL_GetTicksNS();
        double elapsed = idle ? 0.0 : (double)(start - previous) * 1.e-9;
        previous = start;
        now += elapsed;
        if (f->playing) {
            f->elapsed += elapsed;
            if (f->elapsed >= f->duration) {
                command(v, f, (gw_intent){.action = GW_FORWARD});
            }
        }
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                return true;
            }
            if (e.type >= SDL_EVENT_WINDOW_FIRST && e.type <= SDL_EVENT_WINDOW_LAST) {
                redraw = true;
            }
            if (e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED || e.type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED) {
                hz = refresh_rate(win);
            }
#if GW_AUTHORING
            if (o->source && e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_R && !e.key.repeat &&
                !(e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI))) {
                gw_reload_design(v, f, o->source);
                redraw = true;
                continue;
            }
#endif
            gw_intent m;
            if (gw_event(v, f, &e, &m)) {
                redraw = true;
                if (!command(v, f, m)) {
                    return true;
                }
            }
        }
        int w = 0, h = 0;
        SDL_WindowFlags hidden = SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED | SDL_WINDOW_HIDDEN;
        if (!(SDL_GetWindowFlags(win) & hidden) && !SDL_GetWindowSizeInPixels(win, &w, &h)) {
            return false;
        }
        idle = w <= 0 || h <= 0;
        gw_timing(v, hz, !idle);
        if (idle) {
            redraw = true;
            deadline = 0;
            if (!SDL_WaitEvent(NULL)) {
                return false;
            }
            continue;
        }
        if (!redraw && gw_reduced(v) && !f->playing && !gw_art_waiting(v) && !gw_animating(v)) {
            idle = true;
            deadline = 0;
            /* Pipeline completion can require a frame without an SDL event. */
            while (!SDL_WaitEventTimeout(NULL, 250) && !gw_art_waiting(v)) {
            }
            continue;
        }
        if (deadline > start && !(redraw && gw_reduced(v))) {
            SDL_WaitEventTimeout(NULL, (Sint32)ceil((double)(deadline - start) * 1.e-6));
            continue;
        }
        redraw = false;
        if (f->playing) {
            gw_demo_pulse(f, now);
        }
        gw_intent released;
        if (gw_advance(v, f, &released) && !command(v, f, released)) {
            return true;
        }
        if (!gw_draw(v, f, w, h, now, NULL)) {
            return false;
        }
        if (!fault && gw_fault(v)) {
            fprintf(stderr, "Design evaluation failed. %s\n", gw_fault(v)->message);
        }
        fault = gw_fault(v) != NULL;
        if (strcmp(driver, gw_driver(v))) {
            driver = gw_driver(v);
            fprintf(stderr, "Renderer switched to %s.\n", driver);
        }
        double rate = !strcmp(driver, "cpu") ? fmin(hz, 60) : hz;
        if (gw_reduced(v) && !gw_art_waiting(v) && !gw_animating(v)) {
            if (!f->playing) {
                idle = true;
                deadline = 0;
                continue;
            }
            rate = fmin(rate, 15);
        }
        Uint64 period = (Uint64)(1.e9 / rate);
        deadline = deadline && deadline <= start && start - deadline < period ? deadline + period : start + period;
        Uint64 end = SDL_GetTicksNS();
        if (end < deadline) {
            SDL_WaitEventTimeout(NULL, (Sint32)ceil((double)(deadline - end) * 1.e-6));
        }
    }
}

static bool write_png(const char *path, int width, int height, const uint8_t *pixels) {
    png_image img = {
        .version = PNG_IMAGE_VERSION,
        .format = PNG_FORMAT_RGBA,
        .width = (png_uint_32)width,
        .height = (png_uint_32)height,
    };
    if (!png_image_write_to_file(&img, path, 0, pixels, 0, NULL)) {
        fprintf(stderr, "PNG write failed. %s\n", img.message);
        return false;
    }
    return true;
}

#if GW_AUTHORING
static bool replay(const options *o, const gw_program *patch) {
    usp_error err = {0};
    gw_replay *record = gw_replay_open(o->replay, &err);
    if (!record) {
        fprintf(stderr, "Replay open failed. %s\n", err.message);
        return false;
    }
    int w = gw_replay_width(record), h = gw_replay_height(record);
    gw_gpu *gpu = o->cpu ? NULL : gw_gpu_open(NULL);
    uint8_t *pixels = NULL;
    bool ok = false;
    if (!o->cpu && !gpu) {
        fprintf(stderr, "Vulkan unavailable. Use --cpu for software replay. %s\n", SDL_GetError());
        goto done;
    }
    pixels = malloc((size_t)w * (size_t)h * 4);
    if (!pixels) {
        perror("Cannot allocate replay frame");
        goto done;
    }
    if (!gw_replay_render(record, gpu, patch, pixels, &err)) {
        fprintf(stderr, "Replay failed. %s\n", err.message);
        goto done;
    }
    fprintf(stderr, "Replay · %s · %dx%d\n", gpu ? "vulkan" : "cpu", w, h);
    ok = write_png(o->shot, w, h, pixels);
done:
    free(pixels);
    gw_gpu_close(gpu);
    gw_replay_close(record);
    return ok;
}

static bool activate(gw_view *v, const gw_program *design, const options *o) {
    usp_error err = {0};
    if (design && !gw_activate(v, design, &err)) {
        fprintf(stderr, "Activation failed. %s\n", err.message);
        return false;
    }
    for (size_t i = 0; i < o->count; i++) {
        if (!gw_adjust(v, o->knobs[i].name, o->knobs[i].value)) {
            fprintf(stderr, "Unknown knob '%s'.\n", o->knobs[i].name);
            return false;
        }
    }
    return true;
}
#endif

static int compare(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static bool offline(gw_view *v, gw_frame *f, const options *o) {
    size_t size = (size_t)o->w * (size_t)o->h * 4;
    uint8_t *pixels = o->bench ? NULL : malloc(size);
    int n = o->bench ? o->bench : o->film ? o->film : 1;
    double *times = o->bench ? calloc((size_t)n, sizeof *times) : NULL;
    bool ok = false;
    if (o->bench ? !times : !pixels) {
        perror("Cannot allocate render buffers");
        goto done;
    }
    int warm = o->bench ? 16 : 0;
    double dt = 1. / o->fps;
    for (int i = -warm; i < n; i++) {
        if (!o->shot && f->playing) {
            double sec = i * dt;
            gw_demo_pulse(f, sec);
            f->elapsed = fmod(f->duration * (1 + o->position) + sec, f->duration);
        }
        Uint64 start = SDL_GetTicksNS();
        if (!gw_draw(v, f, o->w, o->h, o->time + i * dt, pixels)) {
            fprintf(stderr, "Draw failed. %s\n", SDL_GetError());
            goto done;
        }
        if (gw_fault(v)) {
            fprintf(stderr, "Design evaluation failed. %s\n", gw_fault(v)->message);
            goto done;
        }
        if (times && i >= 0) {
            times[i] = (double)(SDL_GetTicksNS() - start) * 1.e-6;
        }
        if (o->film && fwrite(pixels, 1, size, stdout) != size) {
            perror("Cannot write film");
            goto done;
        }
    }
    if (o->shot) {
        ok = write_png(o->shot, o->w, o->h, pixels);
        goto done;
    }
    if (times) {
        qsort(times, (size_t)n, sizeof *times, compare);
        printf("driver=%s size=%dx%d frames=%d fps=%d median_ms=%.4f p95_ms=%.4f p99_ms=%.4f max_ms=%.4f\n",
               gw_driver(v), o->w, o->h, n, o->fps, times[n / 2], times[(95 * n) / 100], times[(99 * n) / 100],
               times[n - 1]);
    }
    ok = !fflush(stdout) && !ferror(stdout);
    if (!ok) {
        perror("Cannot write output");
    }
done:
    free(pixels);
    free(times);
    return ok;
}

static bool run(const options *o, const gw_program *design, bool window) {
#if GW_AUTHORING
    if (o->replay) {
        return replay(o, design);
    }
#endif
    SDL_Window *win = NULL;
    if (window) {
        SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
        win = SDL_CreateWindow("Ushpar · Now Playing", o->w, o->h, flags | (o->fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
        if (!win) {
            fprintf(stderr, "Window creation failed. %s\n", SDL_GetError());
            return false;
        }
    }
    gw_frame frame = gw_demo_sample(o->position, o->slot, o->paused, o->empty);
    gw_style style = design ? gw_program_style(design) : o->style;
    gw_view *v = gw_open(win, style, o->reduced, o->cpu);
    bool ok = false;
    if (!v) {
        fprintf(stderr, "Player initialization failed. %s\n", SDL_GetError());
        goto done;
    }
#if GW_AUTHORING
    if (!activate(v, design, o)) {
        goto done;
    }
#endif
    gw_quality(v, o->scale);
    fprintf(stderr, "%s · %s · %dx%d\n", gw_active(v)->manifest.title, gw_driver(v), o->w, o->h);
    ok = window ? live(v, &frame, win, o) : offline(v, &frame, o);
    if (window && !ok) {
        fprintf(stderr, "Player stopped. %s\n", SDL_GetError());
    }
done:
    gw_close(v);
    if (win) {
        SDL_DestroyWindow(win);
    }
    return ok;
}

int main(int argc, char **argv) {
    options o = {.w = 1672, .h = 941, .position = 98. / 272, .fps = 60};
    if (argc == 2 && !strcmp(argv[1], "--help")) {
        usage(stdout, argv[0]);
        return 0;
    }
    if (!parse(argc, argv, &o)) {
        usage(stderr, argv[0]);
        return 2;
    }
    gw_program *design = NULL;
#if GW_AUTHORING
    if (o.source) {
        design = gw_open_design(o.source);
        if (!design) {
            return 1;
        }
    }
#endif
    bool window = !(o.shot || o.bench || o.film);
    bool ok = false;
    if ((!window && !SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE)) ||
        !SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "Video initialization failed. %s\n", SDL_GetError());
    } else {
        ok = run(&o, design, window);
        SDL_Quit();
    }
    free(design);
    return !ok;
}
