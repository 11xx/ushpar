#ifndef GW_ANDROID_SDL_H
#define GW_ANDROID_SDL_H

#include <stdbool.h>
#include <stdint.h>

/* Private event vocabulary for the portable player sources. These values never
 * cross the Android ABI or an SDL library boundary. */
#define SDL_PI_D 3.141592653589793238462643383279502884

typedef uint32_t SDL_MouseID;
typedef uint64_t SDL_TouchID;
#define SDL_MOUSE_TOUCHID UINT64_MAX
#define SDL_TOUCH_MOUSEID UINT32_MAX

static inline int SDL_GetModState(void) {
    return 0;
}
typedef struct SDL_Window SDL_Window;
typedef struct SDL_GPUDevice SDL_GPUDevice;
typedef struct SDL_Rect SDL_Rect;
typedef int SDL_Keycode;

enum {
    SDL_EVENT_MOUSE_MOTION = 1,
    SDL_EVENT_MOUSE_BUTTON_DOWN,
    SDL_EVENT_MOUSE_BUTTON_UP,
    SDL_EVENT_MOUSE_WHEEL,
    SDL_EVENT_KEY_DOWN,
    SDL_EVENT_MOUSE_REMOVED,
    SDL_EVENT_WINDOW_MOUSE_LEAVE,
    SDL_EVENT_WINDOW_RESIZED,
    SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED,
    SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED,
    SDL_EVENT_WINDOW_CLOSE_REQUESTED,
    SDL_EVENT_WINDOW_FOCUS_LOST,
    SDL_EVENT_WINDOW_HIDDEN,
    SDL_EVENT_WINDOW_MINIMIZED,
    SDL_EVENT_FINGER_DOWN,
    SDL_EVENT_FINGER_MOTION,
    SDL_EVENT_FINGER_UP,
    SDL_EVENT_FINGER_CANCELED,
    SDL_EVENT_WILL_ENTER_BACKGROUND,
    SDL_EVENT_QUIT
};
enum {
    SDLK_RETURN,
    SDLK_KP_ENTER,
    SDLK_LEFT,
    SDLK_RIGHT,
    SDLK_HOME,
    SDLK_END,
    SDLK_UP,
    SDLK_DOWN,
    SDLK_ESCAPE,
    SDLK_F11,
    SDLK_1,
    SDLK_2,
    SDLK_3,
    SDLK_4,
    SDLK_V,
    SDLK_SPACE,
    SDLK_P,
    SDLK_N,
    SDLK_Q,
    SDLK_M,
    SDLK_TAB,
    SDLK_LSHIFT,
    SDLK_RSHIFT
};
enum {
    SDL_BUTTON_LEFT = 1,
    SDL_MOUSEWHEEL_FLIPPED = 1,
    SDL_KMOD_SHIFT = 1,
    SDL_KMOD_CTRL = 2,
    SDL_KMOD_ALT = 4,
    SDL_KMOD_GUI = 8
};

typedef struct SDL_KeyboardEvent {
    SDL_Keycode key;
    int mod;
    bool repeat;
} SDL_KeyboardEvent;

typedef struct SDL_Event {
    int type;
    union {
        struct {
            SDL_TouchID touchID;
            uint64_t fingerID;
            float x, y;
        } tfinger;
        struct {
            SDL_MouseID which;
            float x, y;
            int button;
        } button;
        struct {
            SDL_MouseID which;
            float x, y;
        } motion;
        struct {
            SDL_MouseID which;
        } mdevice;
        struct {
            int direction;
            float mouse_x, mouse_y;
            float y;
        } wheel;
        SDL_KeyboardEvent key;
    };
} SDL_Event;

/* The rendering worker owns a synchronous art cache. Asynchronous creation
 * fails before any synchronization primitives can be used. */
typedef struct SDL_Mutex SDL_Mutex;
typedef struct SDL_Condition SDL_Condition;
typedef struct SDL_Thread SDL_Thread;
typedef int (*SDL_ThreadFunction)(void *);

static inline SDL_Mutex *SDL_CreateMutex(void) {
    return (SDL_Mutex *)0;
}
static inline void SDL_DestroyMutex(SDL_Mutex *m) {
    (void)m;
}
static inline void SDL_LockMutex(SDL_Mutex *m) {
    (void)m;
}
static inline void SDL_UnlockMutex(SDL_Mutex *m) {
    (void)m;
}
static inline SDL_Condition *SDL_CreateCondition(void) {
    return (SDL_Condition *)0;
}
static inline void SDL_DestroyCondition(SDL_Condition *c) {
    (void)c;
}
static inline void SDL_WaitCondition(SDL_Condition *c, SDL_Mutex *m) {
    (void)c;
    (void)m;
}
static inline void SDL_SignalCondition(SDL_Condition *c) {
    (void)c;
}
static inline SDL_Thread *SDL_CreateThread(SDL_ThreadFunction fn, const char *name, void *data) {
    (void)fn;
    (void)name;
    (void)data;
    return (SDL_Thread *)0;
}
static inline void SDL_WaitThread(SDL_Thread *t, int *status) {
    (void)t;
    (void)status;
}
#endif
