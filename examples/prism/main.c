#include "prism.h"
#include <SDL3/SDL.h>
#include <png.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool save(prism *a, int w, int h, const char *path) {
    png_image image = {
        .version = PNG_IMAGE_VERSION, .width = (png_uint_32)w, .height = (png_uint_32)h, .format = PNG_FORMAT_RGBA};
    bool ok = png_image_write_to_file(&image, path, 0, a->screen, 0, NULL) != 0;
    png_image_free(&image);
    return ok;
}

static void step(prism *a, int delta) {
    usp_spring_set_target(&a->cursor, a->cursor.target + delta, a->reduced);
    a->hover = 0;
}

static void adjust(prism *a, double position) {
    usp_expr_value v = {.scalar = position};
    if (usp_instance_accepts(&a->lamp, "light", &v)) {
        a->level = fmin(1, fmax(0, position));
    }
}

static void activate(prism *a, int id) {
    if (id >= PRISM_DOT && id < PRISM_DOT + PRISM_COUNT) {
        id -= PRISM_DOT - 1;
        if (id == prism_index(a->cursor.target) + 1) {
            return;
        }
    }
    if (id == PRISM_PREV || id == PRISM_NEXT) {
        step(a, id == PRISM_NEXT ? 1 : -1);
    } else if (id >= 1 && id <= PRISM_COUNT && usp_instance_accepts(&a->album, "select", NULL)) {
        int delta = id - 1 - prism_index(a->cursor.target);
        if (delta > 3) {
            delta -= PRISM_COUNT;
        }
        if (delta < -3) {
            delta += PRISM_COUNT;
        }
        if (delta) {
            step(a, delta);
        } else {
            usp_spring_set_target(&a->zoom, 1 - a->zoom.target, a->reduced);
        }
    }
}

static void key(prism *a, SDL_KeyboardEvent e) {
    a->held = 0;
    const usp_node *node = usp_surface_focused(a->surface);
    bool lamp = a->keyboard && node && node->action == PRISM_LIGHT;
    switch (e.key) {
    case SDLK_HOME:
    case SDLK_END:
        if (lamp) {
            adjust(a, e.key == SDLK_HOME ? 0 : 1);
        } else {
            activate(a, PRISM_DOT + (e.key == SDLK_HOME ? 0 : PRISM_COUNT - 1));
        }
        break;
    case SDLK_TAB:
        a->keyboard = true;
        usp_surface_tab(a->surface, (e.mod & SDL_KMOD_SHIFT) != 0);
        break;
    case SDLK_LEFT:
    case SDLK_RIGHT:
        if (lamp) {
            adjust(a, a->level + (e.key == SDLK_LEFT ? -.05 : .05));
        } else {
            step(a, e.key == SDLK_LEFT ? -1 : 1);
            a->keyboard = false;
        }
        break;
    case SDLK_RETURN:
    case SDLK_SPACE:
        if (!e.repeat && !lamp) {
            if (a->keyboard && node) {
                usp_command cmd = usp_surface_invoke(a->surface, node->token, USP_ACTIVATE);
                if (cmd.effect) {
                    activate(a, (int)cmd.action);
                }
            } else {
                activate(a, prism_index(a->cursor.target) + 1);
            }
        }
        break;
    case SDLK_R:
        if (!e.repeat) {
            a->reduced = !a->reduced;
            if (a->reduced) {
                usp_spring_reset(&a->cursor, a->cursor.target);
                usp_spring_reset(&a->zoom, a->zoom.target);
            }
        }
        break;
    default:
        break;
    }
}

static void pointer(prism *a, const prism_frame *f, Uint32 type, double x, double y) {
    a->keyboard = false;
    int target = prism_pick(f, x, y);
    a->hover = target;
    if (type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        a->held = target;
    }
    if (a->held == PRISM_LIGHT) {
        adjust(a, (x - f->slider.x) / f->slider.width);
    }
    if (type == SDL_EVENT_MOUSE_BUTTON_UP) {
        if (a->held == target) {
            activate(a, target);
        }
        a->held = 0;
    }
}

static bool event(prism *a, const prism_frame *f, SDL_Window *window, SDL_Event e) {
    switch (e.type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        return false;
    case SDL_EVENT_WINDOW_HIDDEN:
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        a->hover = a->held = 0;
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        a->held = 0;
        if (e.wheel.y != 0) {
            step(a, e.wheel.y > 0 ? -1 : 1);
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        int w = 0, h = 0, pw = 0, ph = 0;
        bool motion = e.type == SDL_EVENT_MOUSE_MOTION;
        if (!motion && e.button.button != SDL_BUTTON_LEFT) {
            break;
        }
        if (SDL_GetWindowSize(window, &w, &h) && w && h && SDL_GetWindowSizeInPixels(window, &pw, &ph) &&
            f->width == pw && f->height == ph) {
            double x = motion ? e.motion.x : e.button.x, y = motion ? e.motion.y : e.button.y;
            pointer(a, f, e.type, x * pw / w, y * ph / h);
        } else {
            a->held = 0;
        }
        break;
    }
    case SDL_EVENT_KEY_DOWN:
        if (e.key.key == SDLK_ESCAPE) {
            if (a->held) {
                a->held = 0;
            } else if (a->zoom.target > 0) {
                usp_spring_set_target(&a->zoom, 0, a->reduced);
            } else {
                return false;
            }
        } else {
            key(a, e.key);
        }
        break;
    default:
        break;
    }
    return true;
}

/* Pointer coordinates only affect the display through picking and the light
   slider. Compare the end of a drained batch with the last submitted frame. */
typedef struct appearance {
    double cursor, zoom, level;
    int hover, held;
    uint32_t focus;
} appearance;

static appearance visible(const prism *a) {
    const usp_node *node = a->keyboard ? usp_surface_focused(a->surface) : NULL;
    int selected = PRISM_DOT + prism_index(a->cursor.value);
    int held = a->held == PRISM_LIGHT || a->held >= PRISM_DOT ? 0 : a->held;
    int hover = a->hover == selected || (a->hover == held && held <= PRISM_COUNT) ? 0 : a->hover;
    return (appearance){
        .cursor = a->cursor.value,
        .zoom = a->zoom.value,
        .level = a->level,
        .hover = hover,
        .held = held,
        .focus = node ? node->action : 0,
    };
}

static bool changed(appearance a, appearance b) {
    return a.cursor != b.cursor || a.zoom != b.zoom || a.level != b.level || a.hover != b.hover || a.held != b.held ||
           a.focus != b.focus;
}

static bool hover_only(appearance a, appearance b) {
    return a.cursor == b.cursor && a.zoom == b.zoom && a.level == b.level && !a.held && !b.held && !a.focus &&
           !b.focus && a.hover != b.hover;
}

static bool present(prism *a, prism_frame *f, SDL_Window *window, bool refresh, appearance shown) {
    SDL_Surface *s = SDL_GetWindowSurface(window);
    if (!s) {
        return false;
    }
    appearance state = visible(a);
    usp_rect damage;
    bool patch = !refresh && f->width == s->w && f->height == s->h && hover_only(shown, state) &&
                 prism_swap_hover(a, f, shown.hover, state.hover, &damage);
    if (!patch && !prism_draw(a, f, s->w, s->h)) {
        return false;
    }
    SDL_Rect rect = {0, 0, s->w, s->h};
    if (patch) {
        rect = (SDL_Rect){(int)damage.x, (int)damage.y, (int)damage.width, (int)damage.height};
    }
    /* SDL can rotate the surface buffer or present beyond the requested rectangle. */
    if (!SDL_ConvertPixels(s->w, s->h, SDL_PIXELFORMAT_RGBA32, a->screen, s->w * 4, s->format, s->pixels, s->pitch) ||
        !SDL_UpdateWindowSurfaceRects(window, &rect, 1)) {
        return false;
    }
    usp_surface_presented(a->surface);
    return true;
}

static bool invalidated(Uint32 type) {
    switch (type) {
    case SDL_EVENT_WINDOW_SHOWN:
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    case SDL_EVENT_WINDOW_ICCPROF_CHANGED:
        return true;
    default:
        return false;
    }
}

static bool run(prism *a, SDL_Window *win) {
    const usp_spring_config spring = {18, 1, .0003, .001};
    const SDL_WindowFlags invisible = SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED;
    const uint64_t period = SDL_NS_PER_SECOND / 60;
    uint64_t stamp = SDL_GetTicksNS(), deadline = 0;
    bool repaint = true;
    appearance shown = {0};
    prism_frame f = {0};
    for (;;) {
        bool hidden = (SDL_GetWindowFlags(win) & invisible) != 0;
        bool moving = !a->cursor.settled || !a->zoom.settled;
        uint64_t now = SDL_GetTicksNS();
        if (hidden) {
            repaint = true;
            deadline = 0;
        } else if (now >= deadline && (repaint || moving || changed(visible(a), shown))) {
            double dt = fmin(.06, (double)(now - stamp) * 1e-9);
            stamp = now;
            usp_spring_step(&a->cursor, &spring, dt, a->reduced);
            usp_spring_step(&a->zoom, &spring, dt, a->reduced);
            if (!present(a, &f, win, repaint, shown)) {
                return false;
            }
            shown = visible(a);
            repaint = false;
            deadline = now + period;
            moving = !a->cursor.settled || !a->zoom.settled;
        }
        SDL_Event e;
        if (hidden || (!moving && !repaint && !changed(visible(a), shown))) {
            if (!SDL_WaitEvent(&e)) {
                return false;
            }
            stamp = SDL_GetTicksNS();
        } else {
            now = SDL_GetTicksNS();
            int delay = deadline > now ? (int)SDL_NS_TO_MS(deadline - now + SDL_NS_PER_MS - 1) : 0;
            if (!SDL_WaitEventTimeout(&e, delay)) {
                continue;
            }
        }
        do {
            repaint |= invalidated(e.type);
            if (!event(a, &f, win, e)) {
                return true;
            }
        } while (SDL_PollEvent(&e));
    }
}

static bool display(prism *a, int w, int h) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return false;
    }
    SDL_Window *win = SDL_CreateWindow("Prism", w, h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    bool ok = win && SDL_SetWindowMinimumSize(win, 360, 320) && run(a, win);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return ok;
}

static bool check_motion(prism *a, prism_frame *f) {
    appearance rest = visible(a);
    for (int i = 0; i < 1024; i++) {
        pointer(a, f, SDL_EVENT_MOUSE_MOTION, 400 + i % 57, 42 + i % 20);
        if (changed(visible(a), rest)) {
            return false;
        }
    }
    pointer(a, f, SDL_EVENT_MOUSE_MOTION, 520, 270);
    appearance cover = visible(a);
    if (!changed(rest, cover) || !hover_only(rest, cover) || cover.hover != 1) {
        return false;
    }
    for (int i = 0; i < 1024; i++) {
        pointer(a, f, SDL_EVENT_MOUSE_MOTION, 480 + i % 77, 220 + i % 100);
        if (changed(visible(a), cover)) {
            return false;
        }
    }
    pointer(a, f, SDL_EVENT_MOUSE_BUTTON_DOWN, 520, 270);
    if (!changed(visible(a), cover) || hover_only(cover, visible(a))) {
        return false;
    }
    event(a, f, NULL, (SDL_Event){.type = SDL_EVENT_WINDOW_FOCUS_LOST});
    if (changed(rest, visible(a))) {
        return false;
    }
    key(a, (SDL_KeyboardEvent){.key = SDLK_TAB});
    if (!changed(rest, visible(a))) {
        return false;
    }
    pointer(a, f, SDL_EVENT_MOUSE_MOTION, 40, 48);
    if (changed(rest, visible(a))) {
        return false;
    }
    pointer(a, f, SDL_EVENT_MOUSE_MOTION, f->points[0].x + 1, f->points[0].y + 1);
    if (changed(rest, visible(a))) {
        return false;
    }
    pointer(a, f, SDL_EVENT_MOUSE_MOTION, 40, 48);
    return invalidated(SDL_EVENT_WINDOW_EXPOSED) && invalidated(SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) &&
           !invalidated(SDL_EVENT_MOUSE_MOTION);
}

static bool check_patches(prism *a, int w, int h) {
    prism_frame f;
    const int states[] = {1, 2, PRISM_COUNT, 0};
    uint64_t hashes[PRISM_COUNT + 1] = {0};
    size_t bytes = (size_t)w * (size_t)h * 4;
    for (size_t i = 0; i < sizeof states / sizeof *states; i++) {
        a->hover = states[i];
        if (!prism_draw(a, &f, w, h)) {
            return false;
        }
        hashes[a->hover] = usp_hash(a->screen, bytes);
    }
    if (hashes[0] == hashes[1]) {
        return false;
    }
    const int path[] = {1, 2, 0, PRISM_COUNT, 1, 0, 2, 1, PRISM_COUNT, 0};
    for (size_t i = 0; i < sizeof path / sizeof *path; i++) {
        usp_rect damage;
        int previous = a->hover;
        a->hover = path[i];
        if (!prism_swap_hover(a, &f, previous, a->hover, &damage) || damage.width <= 0 || damage.width > w ||
            damage.height <= 0 || damage.height >= h || usp_hash(a->screen, bytes) != hashes[a->hover]) {
            fprintf(stderr, "Hover patch %d to %d disagrees at %dx%d\n", previous, a->hover, w, h);
            return false;
        }
    }
    usp_rect damage;
    if (prism_swap_hover(a, &f, 0, PRISM_LIGHT, &damage)) {
        return false;
    }
    /* Changing the light invalidates the saved alternates even at the same size. */
    double original = a->level;
    adjust(a, 1 - original);
    if (!prism_draw(a, &f, w, h) || f.cached[0]) {
        return false;
    }
    a->hover = 1;
    if (!prism_swap_hover(a, &f, 0, 1, &damage)) {
        return false;
    }
    uint64_t relit = usp_hash(a->screen, bytes);
    if (!prism_draw(a, &f, w, h) || relit != usp_hash(a->screen, bytes)) {
        return false;
    }
    a->hover = 0;
    adjust(a, original);
    return true;
}

static bool check(prism *a) {
    prism_frame f;
    a->reduced = true;
    usp_spring_reset(&a->cursor, 0);
    usp_spring_reset(&a->zoom, 0);
    if (!prism_draw(a, &f, 1040, 680) || prism_pick(&f, 520, 270) != 1) {
        return false;
    }
    if (!check_motion(a, &f) || !check_patches(a, 901, 567) || !check_patches(a, 420, 730) ||
        !prism_draw(a, &f, 1040, 680)) {
        return false;
    }
    puts("Unchanged motion and byte-exact hover patches passed");
    pointer(a, &f, SDL_EVENT_MOUSE_BUTTON_DOWN, 520, 270);
    pointer(a, &f, SDL_EVENT_MOUSE_BUTTON_UP, 1, 1);
    if (a->zoom.target != 0) {
        return false;
    }
    for (int i = 0; i < PRISM_COUNT; i++) {
        activate(a, PRISM_NEXT);
        if (!prism_draw(a, &f, 420, 730) || prism_pick(&f, 210, 310) != 1 + (i + 1) % PRISM_COUNT) {
            return false;
        }
    }
    int card = prism_pick(&f, 20, 290);
    if (card < 1 || card > PRISM_COUNT || card == 1) {
        return false;
    }
    pointer(a, &f, SDL_EVENT_MOUSE_BUTTON_DOWN, 20, 290);
    event(a, &f, NULL, (SDL_Event){.type = SDL_EVENT_WINDOW_FOCUS_LOST});
    pointer(a, &f, SDL_EVENT_MOUSE_BUTTON_UP, 20, 290);
    if (prism_index(a->cursor.value) != 0) {
        return false;
    }
    pointer(a, &f, SDL_EVENT_MOUSE_BUTTON_DOWN, 20, 290);
    pointer(a, &f, SDL_EVENT_MOUSE_BUTTON_UP, 20, 290);
    if (prism_index(a->cursor.value) != card - 1 || !prism_draw(a, &f, 800, 550)) {
        return false;
    }
    if (!usp_surface_count(a->surface)) {
        return false;
    }
    key(a, (SDL_KeyboardEvent){.key = SDLK_TAB});
    const usp_node *selected = usp_surface_focused(a->surface);
    if (!selected || selected->action > PRISM_COUNT) {
        return false;
    }
    int album = (int)selected->action;
    key(a, (SDL_KeyboardEvent){.key = SDLK_RETURN});
    if (prism_index(a->cursor.value) != album - 1) {
        return false;
    }
    pointer(a, &f, SDL_EVENT_MOUSE_BUTTON_DOWN, f.slider.x + 1, f.slider.y + 2);
    pointer(a, &f, SDL_EVENT_MOUSE_MOTION, f.slider.x + f.slider.width + 3, 1);
    pointer(a, &f, SDL_EVENT_MOUSE_BUTTON_UP, f.slider.x + f.slider.width + 3, 1);
    if (a->level != 1 || a->held) {
        return false;
    }
    if (!prism_draw(a, &f, 800, 550)) {
        return false;
    }
    uint64_t bright = usp_hash(a->screen, 800 * 550 * 4);
    adjust(a, 0);
    if (!prism_draw(a, &f, 800, 550) || usp_hash(a->screen, 800 * 550 * 4) == bright) {
        return false;
    }
    puts("Prism selection, cancellation, focus, light and navigation passed");
    return true;
}

int main(int argc, char **argv) {
    int w = 1280, h = 800;
    double position = 0, level = .27;
    const char *shot = NULL;
    bool tests = false, reduced = false, zoom = false;
    for (int i = 1; i < argc; i++) {
        char extra;
        const char *arg = argv[i], *value = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(arg, "--check")) {
            tests = true;
        } else if (!strcmp(arg, "--reduced")) {
            reduced = true;
        } else if (!strcmp(arg, "--zoom")) {
            zoom = true;
        } else if (!strcmp(arg, "--shot") && value) {
            shot = argv[++i];
        } else if (!strcmp(arg, "--size") && value && sscanf(value, "%4dx%4d%c", &w, &h, &extra) == 2 && w >= 320 &&
                   h >= 240 && w <= 8192 && h <= 8192) {
            ++i;
        } else if (!strcmp(arg, "--light") && value && sscanf(value, "%lf%c", &level, &extra) == 1 && level >= 0 &&
                   level <= 1) {
            ++i;
        } else if (!strcmp(arg, "--position") && value && sscanf(value, "%lf%c", &position, &extra) == 1 &&
                   position >= 0 && position <= 6) {
            ++i;
        } else {
            fprintf(
                stderr,
                "prism [--size WxH] [--shot FILE] [--position 0..6] [--light 0..1] [--zoom] [--reduced] [--check]\n");
            return 2;
        }
    }
    prism *a = calloc(1, sizeof *a);
    if (!a) {
        return 1;
    }
    bool ok = prism_open(a);
    if (ok) {
        usp_spring_reset(&a->cursor, position);
        if (!shot && !tests) {
            usp_spring_set_target(&a->cursor, round(position), reduced);
        }
        usp_spring_reset(&a->zoom, zoom);
        a->reduced = reduced;
        adjust(a, level);
        prism_frame f;
        ok = tests ? check(a) : shot ? (prism_draw(a, &f, w, h) && save(a, w, h, shot)) : display(a, w, h);
    }
    if (!ok) {
        fprintf(stderr, "Prism could not finish. %s\n", SDL_GetError());
    }
    prism_close(a);
    free(a);
    return ok ? 0 : 1;
}
