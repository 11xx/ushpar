#include "desk.h"

static usp_program sound_desk;
#include "paint.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

typedef struct app {
    SDL_Window *window;
    desk_paint *paint;
    usp_surface *s;
    desk_state state;
    int width, height;
    int window_width, window_height;
    SDL_TouchID touch;
    SDL_FingerID finger;
    bool touching;
} app;

static bool present(app *a) {
    SDL_Surface *target = SDL_GetWindowSurface(a->window);
    if (!target) {
        return false;
    }
    uint8_t *pixels = desk_pixels(a->paint, a->s, a->width, a->height);
    if (!pixels) {
        return SDL_SetError("Cannot rasterize sound desk");
    }
    SDL_Surface *src = SDL_CreateSurfaceFrom(a->width, a->height, SDL_PIXELFORMAT_RGBA32, pixels, a->width * 4);
    if (!src) {
        return false;
    }
    bool ok =
        SDL_BlitSurfaceScaled(src, NULL, target, NULL, SDL_SCALEMODE_LINEAR) && SDL_UpdateWindowSurface(a->window);
    SDL_DestroySurface(src);
    if (ok) {
        usp_surface_presented(a->s);
    }
    return ok;
}

static void cancel(app *a) {
    a->touching = false;
    usp_surface_cancel(a->s);
}

static bool resize(app *a) {
    cancel(a);
    if (!SDL_GetWindowSize(a->window, &a->window_width, &a->window_height)) {
        return false;
    }
    a->width = SDL_clamp(a->window_width, DESK_MIN_WIDTH, DESK_MAX_EXTENT);
    a->height = SDL_clamp(a->window_height, DESK_MIN_HEIGHT, DESK_MAX_EXTENT);
    return desk_layout(a->s, &sound_desk, &a->state, a->width, a->height) && present(a);
}

static usp_command key(app *a, const SDL_KeyboardEvent *e) {
    usp_request request = USP_ACTIVATE;
    switch (e->key) {
    case SDLK_TAB:
        usp_surface_tab(a->s, (e->mod & SDL_KMOD_SHIFT) != 0);
        return (usp_command){0};
    case SDLK_ESCAPE:
        cancel(a);
        return (usp_command){0};
    case SDLK_SPACE:
    case SDLK_KP_ENTER:
    case SDLK_RETURN:
        if (e->repeat) {
            return (usp_command){0};
        }
        break;
    case SDLK_LEFT:
    case SDLK_DOWN:
        request = USP_DECREASE;
        break;
    case SDLK_RIGHT:
    case SDLK_UP:
        request = USP_INCREASE;
        break;
    case SDLK_HOME:
        request = USP_MINIMUM;
        break;
    case SDLK_END:
        request = USP_MAXIMUM;
        break;
    default:
        return (usp_command){0};
    }
    const usp_node *focus = usp_surface_focused(a->s);
    return focus ? usp_surface_invoke(a->s, focus->token, request) : (usp_command){0};
}

static usp_command finger(app *a, const SDL_TouchFingerEvent *e) {
    if (e->touchID == SDL_MOUSE_TOUCHID) {
        return (usp_command){0};
    }
    if (e->type == SDL_EVENT_FINGER_DOWN && !a->touching) {
        a->touching = true;
        a->touch = e->touchID;
        a->finger = e->fingerID;
    }
    if (!a->touching || a->finger != e->fingerID || a->touch != e->touchID) {
        return (usp_command){0};
    }
    usp_pointer_phase phase = USP_MOVE;
    if (e->type == SDL_EVENT_FINGER_DOWN) {
        phase = USP_DOWN;
    } else if (e->type != SDL_EVENT_FINGER_MOTION) {
        a->touching = false;
        phase = e->type == SDL_EVENT_FINGER_UP ? USP_UP : USP_CANCEL;
    }
    return usp_surface_pointer(a->s, phase, UINT64_MAX, (double)e->x * a->width, (double)e->y * a->height);
}

static usp_command mouse(app *a, const SDL_Event *e) {
    SDL_MouseID which;
    usp_pointer_phase phase;
    double x, y;
    if (e->type == SDL_EVENT_MOUSE_MOTION) {
        which = e->motion.which;
        x = e->motion.x;
        y = e->motion.y;
        phase = USP_MOVE;
    } else {
        if (e->button.button != SDL_BUTTON_LEFT) {
            return (usp_command){0};
        }
        which = e->button.which;
        x = e->button.x;
        y = e->button.y;
        phase = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN ? USP_DOWN : USP_UP;
    }
    if (which == SDL_TOUCH_MOUSEID || a->window_width < 1 || a->window_height < 1) {
        return (usp_command){0};
    }
    return usp_surface_pointer(a->s, phase, which, x * a->width / a->window_width, y * a->height / a->window_height);
}

static bool dispatch(app *a, const SDL_Event *e) {
    usp_command cmd = {0};
    switch (e->type) {
    case SDL_EVENT_WINDOW_EXPOSED:
        return present(a);
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        return resize(a);
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_HIDDEN:
    case SDL_EVENT_WINDOW_MINIMIZED:
        cancel(a);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_MOTION:
        cmd = mouse(a, e);
        break;
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_CANCELED:
        cmd = finger(a, &e->tfinger);
        break;
    case SDL_EVENT_KEY_DOWN:
        cmd = key(a, &e->key);
        break;
    }
    if (cmd.effect && desk_apply(&a->state, cmd) && !desk_layout(a->s, &sound_desk, &a->state, a->width, a->height)) {
        return SDL_SetError("Invalid sound desk layout");
    }
    return usp_surface_dirty(a->s).width == 0 || present(a);
}

static bool verify(app *a) {
    const SDL_Event next = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_TAB}};
    const SDL_Event activate = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_RETURN}};
    const SDL_Event lose = {.type = SDL_EVENT_WINDOW_FOCUS_LOST};
    const usp_rect b = usp_surface_at(a->s, 4)->rect;
    float x = (float)(b.x + b.width / 2);
    float y = (float)(b.y + b.height / 2);
    SDL_Event touch = {.tfinger = {
                           .type = SDL_EVENT_FINGER_DOWN,
                           .touchID = 7,
                           .fingerID = 9,
                           .x = x / (float)a->width,
                           .y = y / (float)a->height,
                       }};
    SDL_Event click = {.button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = SDL_BUTTON_LEFT, .x = x, .y = y}};
    if (!dispatch(a, &click) || !dispatch(a, &lose)) {
        return false;
    }
    click.type = SDL_EVENT_MOUSE_BUTTON_UP;
    if (!dispatch(a, &click) || a->state.selected[0] || !dispatch(a, &touch)) {
        return false;
    }
    touch.tfinger.fingerID = 8;
    touch.type = SDL_EVENT_FINGER_UP;
    if (!dispatch(a, &touch) || a->state.selected[0]) {
        return false;
    }
    touch.tfinger.fingerID = 9;
    return dispatch(a, &touch) && a->state.selected[0] == 1 && dispatch(a, &next) && dispatch(a, &activate) &&
           a->state.selected[0] == 2;
}

static bool run(app *a, bool check) {
    if (!resize(a)) {
        return false;
    }
    if (check) {
        return verify(a);
    }
    SDL_Event event;
    while (SDL_WaitEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
            return true;
        }
        if (!dispatch(a, &event)) {
            return false;
        }
    }
    return false;
}

int main(int argc, char **argv) {
    desk_load(&sound_desk);
    bool check = argc == 2 && !strcmp(argv[1], "--check");
    if (argc > 1 && !check) {
        fprintf(stderr, "Usage: sound-desk [--check]\n");
        return EXIT_FAILURE;
    }
    if (check && !SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE)) {
        return EXIT_FAILURE;
    }
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    if (!SDL_Init(SDL_INIT_VIDEO) || (check && strcmp(SDL_GetCurrentVideoDriver(), "dummy"))) {
        fprintf(stderr, "Sound desk video: %s\n", SDL_GetError());
        SDL_Quit();
        return EXIT_FAILURE;
    }
    app a = {
        .window = SDL_CreateWindow("Sound desk", 940, DESK_MIN_HEIGHT,
                                   SDL_WINDOW_RESIZABLE | (check ? SDL_WINDOW_HIDDEN : 0)),
        .state = desk_defaults(),
        .paint = desk_paint_open(),
        .s = usp_surface_open(DESK_CAPACITY),
    };
    bool ok = a.window && a.paint && a.s && SDL_SetWindowMinimumSize(a.window, DESK_MIN_WIDTH, DESK_MIN_HEIGHT) &&
              SDL_SetWindowMaximumSize(a.window, DESK_MAX_EXTENT, DESK_MAX_EXTENT) && run(&a, check);
    if (!ok) {
        fprintf(stderr, "Sound desk: %s\n", SDL_GetError());
    }
    desk_paint_close(a.paint);
    usp_surface_close(a.s);
    SDL_DestroyWindow(a.window);
    SDL_Quit();
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
