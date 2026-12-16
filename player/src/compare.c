#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

#include <SDL3/SDL.h>
#include <png.h>

#include "../scenarios/scene_data.h"
#include "glasswave.h"

/* Default scene geometry and reference asset paths. */
#define DEFAULT_LISTEN_W 1672
#define DEFAULT_LISTEN_H 941
#define DEFAULT_DOCK_W 900
#define DEFAULT_DOCK_H 120
#define DOCK_REF_CROP_X 630
#define DOCK_REF_CROP_Y 820
#define DOCK_REF_CROP_W 900
#define DOCK_REF_CROP_H 120
#define PIN_CROP_SIZE 256
#define MAX_IMAGE_DIM 16384

static const char *const REF_FILE_LISTEN = "01-Listen.png";
static const char *const REF_FILE_FOCUS = "09-Focus.png";
static const char *const REF_FILE_DOCK = "03-Library.png";

typedef enum scene_mode {
    MODE_LISTEN = 0,
    MODE_FOCUS = 1,
    MODE_DOCK = 2,
} scene_mode;

typedef enum compare_mode {
    CMP_LIVE = 0,
    CMP_REF = 1,
    CMP_WIPE = 2,
    CMP_ONION = 3,
    CMP_SIDE_BY_SIDE = 4,
    CMP_COUNT = 5,
} compare_mode;

typedef struct rgba_image {
    uint8_t *rgba;
    int w;
    int h;
} rgba_image;

typedef struct rgba_color {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
} rgba_color;

typedef struct rect_i {
    int x;
    int y;
    int w;
    int h;
} rect_i;

typedef struct display_layout {
    int canvas_w;
    int canvas_h;
    compare_mode cmp;
    rect_i rect_live;
    rect_i rect_ref;
    int wipe_px;
} display_layout;

typedef struct cover_preset {
    const char *name;
    const char *filename;
    const char *title;
    const char *artist;
    const char *album;
    int family;
} cover_preset;

enum { COVER_PRESET_COUNT = 7, CORE_QUEUE_COUNT = 6, OPT_PARAM_COUNT = 6 };

static const cover_preset COVER_PRESETS[COVER_PRESET_COUNT] = {
    {"undertow", "undertow.png", "Undertow", "Sora Imai", "Still Water", 1},
    {"new-radicals", "new-radicals.png", "You Get What You Give", "New Radicals", "Maybe You've Been Brainwashed Too",
     1},
    {"slow-burn", "slow-burn.png", "Slow Burn", "Alma Ellis", "Quiet Signs", 2},
    {"blue-current", "blue-current.png", "Blue Current", "Isola", "Obsidian", 3},
    {"phase-shift", "phase-shift.png", "Phase Shift", "Forma", "Offset", 4},
    {"first-light", "first-light.png", "First Light", "Elin Moss", "Through the Pass", 5},
    {"wild-iris", "wild-iris.png", "Wild Iris", "Lena Vale", "Inflorescence", 6},
};

/* Standard 6-track demo queue order matching scene_data.h. */
static const int CORE_QUEUE_INDICES[CORE_QUEUE_COUNT] = {0, 2, 3, 4, 5, 6};

typedef struct options {
    scene_mode mode;
    const char *cover_arg;
    const char *ref_override;
    bool has_size;
    int w;
    int h;
    double time_sec;
    double position;
    bool paused;
    bool cpu;
    bool reduced;
    const char *shot_out;
    const char *compare_out;
    bool has_pin;
    int pin_x;
    int pin_y;
    bool pin_is_ref;
    const char *pin_note;
} options;

typedef struct optical_param_spec {
    const char *label;
    float min_val;
    float max_val;
    float def_val;
    bool has_auto;
} optical_param_spec;

static const optical_param_spec OPT_SPECS[OPT_PARAM_COUNT] = {
    {"Caustic Gain", 0.00f, 2.00f, 1.00f, false}, {"Caustic Sharp", 0.50f, 2.00f, 1.00f, false},
    {"Water Amp", 0.00f, 2.00f, 1.00f, false},    {"Obsidian", 0.50f, 2.00f, 1.00f, false},
    {"Exposure", 0.25f, 2.00f, 1.00f, false},     {"Taper", 0.00f, 1.00f, -1.00f, true},
};

typedef struct workbench {
    options opt;
    char cache_root[512];

    SDL_GPUDevice *gpu_dev;
    gw_scene *scene;
    gw_view *view;

    scene_mode mode;
    compare_mode cmp;
    float wipe_t;
    bool paused;
    bool hud_visible;
    int opt_selected;
    gw_optical_tuning tuning;
    gw_focus_hints focus_hints;

    int render_w;
    int render_h;
    uint8_t *live_rgba;
    uint8_t *ref_scaled_rgba;
    size_t render_buf_cap;

    rgba_image ref_raw;
    bool ref_loaded;
    char ref_label[256];

    rgba_image preset_covers[COVER_PRESET_COUNT];
    bool has_custom_cover;
    rgba_image custom_cover_img;
    char custom_cover_name[256];
    char custom_cover_title[256];
    int active_cover_idx; /* 0..COVER_PRESET_COUNT-1 or COVER_PRESET_COUNT for custom */

    gw_frame frame;
    double position;
    double sim_time;
    uint64_t tick_seq;
    uint64_t seek_gen;
    uint64_t image_rev_counter;

    gw_frame_timings timings;
    double host_draw_ms;
    double fps_ema;

    /* Transient visual indicator after interactive F9 pin. */
    bool pin_flash_active;
    double pin_flash_nx;
    double pin_flash_ny;
    bool pin_flash_is_ref;
    Uint64 pin_flash_until_ns;
    char pin_flash_msg[256];
} workbench;

/* ------------------------------------------------------------------------- */
/* Self-contained 5x7 ASCII pixel font (printable ASCII 32..126)             */
/* Each row uses bits 4..0 (MSB = leftmost column).                          */
/* ------------------------------------------------------------------------- */
static const uint8_t FONT5X7[95][7] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, /* 32 ' ' */
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}, /* 33 '!' */
    {0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00}, /* 34 '"' */
    {0x0A, 0x1F, 0x0A, 0x0A, 0x1F, 0x0A, 0x00}, /* 35 '#' */
    {0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04}, /* 36 '$' */
    {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}, /* 37 '%' */
    {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D}, /* 38 '&' */
    {0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00}, /* 39 ''' */
    {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}, /* 40 '(' */
    {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}, /* 41 ')' */
    {0x00, 0x0A, 0x04, 0x1F, 0x04, 0x0A, 0x00}, /* 42 '*' */
    {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}, /* 43 '+' */
    {0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08}, /* 44 ',' */
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}, /* 45 '-' */
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}, /* 46 '.' */
    {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10}, /* 47 '/' */
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, /* 48 '0' */
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}, /* 49 '1' */
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, /* 50 '2' */
    {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E}, /* 51 '3' */
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, /* 52 '4' */
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}, /* 53 '5' */
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, /* 54 '6' */
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, /* 55 '7' */
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, /* 56 '8' */
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}, /* 57 '9' */
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}, /* 58 ':' */
    {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x08}, /* 59 ';' */
    {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}, /* 60 '<' */
    {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}, /* 61 '=' */
    {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}, /* 62 '>' */
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}, /* 63 '?' */
    {0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E}, /* 64 '@' */
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, /* 65 'A' */
    {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}, /* 66 'B' */
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}, /* 67 'C' */
    {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}, /* 68 'D' */
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, /* 69 'E' */
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}, /* 70 'F' */
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, /* 71 'G' */
    {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, /* 72 'H' */
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, /* 73 'I' */
    {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C}, /* 74 'J' */
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, /* 75 'K' */
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}, /* 76 'L' */
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, /* 77 'M' */
    {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}, /* 78 'N' */
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, /* 79 'O' */
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}, /* 80 'P' */
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, /* 81 'Q' */
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}, /* 82 'R' */
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, /* 83 'S' */
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, /* 84 'T' */
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, /* 85 'U' */
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}, /* 86 'V' */
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}, /* 87 'W' */
    {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}, /* 88 'X' */
    {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}, /* 89 'Y' */
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}, /* 90 'Z' */
    {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}, /* 91 '[' */
    {0x10, 0x10, 0x08, 0x04, 0x02, 0x01, 0x01}, /* 92 '\' */
    {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}, /* 93 ']' */
    {0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00}, /* 94 '^' */
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}, /* 95 '_' */
    {0x08, 0x04, 0x02, 0x00, 0x00, 0x00, 0x00}, /* 96 '`' */
    {0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F}, /* 97 'a' */
    {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x1E}, /* 98 'b' */
    {0x00, 0x00, 0x0E, 0x10, 0x10, 0x11, 0x0E}, /* 99 'c' */
    {0x01, 0x01, 0x0F, 0x11, 0x11, 0x11, 0x0F}, /* 100 'd' */
    {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E}, /* 101 'e' */
    {0x06, 0x09, 0x08, 0x1E, 0x08, 0x08, 0x08}, /* 102 'f' */
    {0x00, 0x00, 0x0F, 0x11, 0x0F, 0x01, 0x0E}, /* 103 'g' */
    {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x11}, /* 104 'h' */
    {0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E}, /* 105 'i' */
    {0x02, 0x00, 0x06, 0x02, 0x02, 0x12, 0x0C}, /* 106 'j' */
    {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12}, /* 107 'k' */
    {0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, /* 108 'l' */
    {0x00, 0x00, 0x1A, 0x15, 0x15, 0x11, 0x11}, /* 109 'm' */
    {0x00, 0x00, 0x1E, 0x11, 0x11, 0x11, 0x11}, /* 110 'n' */
    {0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E}, /* 111 'o' */
    {0x00, 0x00, 0x1E, 0x11, 0x1E, 0x10, 0x10}, /* 112 'p' */
    {0x00, 0x00, 0x0F, 0x11, 0x0F, 0x01, 0x01}, /* 113 'q' */
    {0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10}, /* 114 'r' */
    {0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E}, /* 115 's' */
    {0x08, 0x08, 0x1E, 0x08, 0x08, 0x09, 0x06}, /* 116 't' */
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D}, /* 117 'u' */
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04}, /* 118 'v' */
    {0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A}, /* 119 'w' */
    {0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11}, /* 120 'x' */
    {0x00, 0x00, 0x11, 0x11, 0x0F, 0x01, 0x0E}, /* 121 'y' */
    {0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F}, /* 122 'z' */
    {0x02, 0x04, 0x04, 0x08, 0x04, 0x04, 0x02}, /* 123 '{' */
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, /* 124 '|' */
    {0x08, 0x04, 0x04, 0x02, 0x04, 0x04, 0x08}, /* 125 '}' */
    {0x00, 0x08, 0x15, 0x02, 0x00, 0x00, 0x00}, /* 126 '~' */
};

static int clamp_i(int v, int lo, int hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static float clamp_f(float v, float lo, float hi) {
    if (!isfinite(v) || v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static double clamp_d(double v, double lo, double hi) {
    if (!isfinite(v) || v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static const char *mode_name(scene_mode m) {
    switch (m) {
    case MODE_LISTEN:
        return "listen";
    case MODE_FOCUS:
        return "focus";
    case MODE_DOCK:
        return "dock";
    }
    return "listen";
}

static const char *compare_mode_name(compare_mode c) {
    switch (c) {
    case CMP_LIVE:
        return "LIVE";
    case CMP_REF:
        return "REF";
    case CMP_WIPE:
        return "WIPE";
    case CMP_ONION:
        return "ONION";
    case CMP_SIDE_BY_SIDE:
        return "SIDE-BY-SIDE";
    case CMP_COUNT:
        break;
    }
    return "LIVE";
}

static gw_placement mode_placement(scene_mode m) {
    switch (m) {
    case MODE_LISTEN:
        return GW_FULL;
    case MODE_FOCUS:
        return GW_FOCUS_VIEW;
    case MODE_DOCK:
        return GW_DOCK;
    }
    return GW_FULL;
}

static const char *mode_default_ref_filename(scene_mode m) {
    switch (m) {
    case MODE_LISTEN:
        return REF_FILE_LISTEN;
    case MODE_FOCUS:
        return REF_FILE_FOCUS;
    case MODE_DOCK:
        return REF_FILE_DOCK;
    }
    return REF_FILE_LISTEN;
}

static bool mode_default_ref(scene_mode m, char *out, size_t cap) {
    const char *dir = getenv("USHPAR_REF_DIR");
    if (!dir || !*dir) {
        return false;
    }
    size_t dlen = strlen(dir);
    while (dlen > 1 && dir[dlen - 1] == '/') {
        --dlen;
    }
    int n = snprintf(out, cap, "%.*s/%s", (int)dlen, dir, mode_default_ref_filename(m));
    return n > 0 && (size_t)n < cap;
}

static void mode_default_size(scene_mode m, int *w, int *h) {
    if (m == MODE_DOCK) {
        *w = DEFAULT_DOCK_W;
        *h = DEFAULT_DOCK_H;
    } else {
        *w = DEFAULT_LISTEN_W;
        *h = DEFAULT_LISTEN_H;
    }
}

static const char *path_basename(const char *path) {
    if (!path) {
        return "";
    }
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static bool mkdir_p(const char *dir) {
    if (!dir || !*dir) {
        return false;
    }
    char tmp[1024];
    size_t len = strlen(dir);
    if (len >= sizeof tmp) {
        return false;
    }
    memcpy(tmp, dir, len + 1);
    while (len > 1 && tmp[len - 1] == '/') {
        tmp[--len] = '\0';
    }
    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
                return false;
            }
            *p = '/';
        }
    }
    return mkdir(tmp, 0755) == 0 || errno == EEXIST;
}

static bool ensure_parent_dir(const char *filepath) {
    const char *slash = strrchr(filepath, '/');
    if (!slash || slash == filepath) {
        return true;
    }
    size_t n = (size_t)(slash - filepath);
    if (n >= 1024) {
        return false;
    }
    char dir[1024];
    memcpy(dir, filepath, n);
    dir[n] = '\0';
    return mkdir_p(dir);
}

static uint64_t epoch_millis(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        return (uint64_t)SDL_GetTicks();
    }
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
}

static void resolve_cache_root(char *out, size_t cap) {
    const char *xdg = getenv("XDG_CACHE_HOME");
    if (xdg && *xdg) {
        snprintf(out, cap, "%s", xdg);
        return;
    }
    const char *home = getenv("HOME");
    if (home && *home) {
        snprintf(out, cap, "%s/.cache", home);
        return;
    }
    snprintf(out, cap, ".cache");
}

/* ------------------------------------------------------------------------- */
/* PNG I/O, cropping, bilinear scaling, and RMS metric                       */
/* ------------------------------------------------------------------------- */
static void free_image(rgba_image *img) {
    free(img->rgba);
    img->rgba = NULL;
    img->w = 0;
    img->h = 0;
}

static bool load_png_rgba(const char *path, rgba_image *out) {
    memset(out, 0, sizeof *out);
    if (!path || !*path) {
        return false;
    }
    png_image img;
    memset(&img, 0, sizeof img);
    img.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&img, path)) {
        return false;
    }
    if (img.width == 0 || img.height == 0 || img.width > MAX_IMAGE_DIM || img.height > MAX_IMAGE_DIM) {
        png_image_free(&img);
        return false;
    }
    img.format = PNG_FORMAT_RGBA;
    size_t bytes = (size_t)img.width * (size_t)img.height * 4u;
    uint8_t *buf = malloc(bytes);
    if (!buf) {
        png_image_free(&img);
        return false;
    }
    if (!png_image_finish_read(&img, NULL, buf, 0, NULL)) {
        free(buf);
        png_image_free(&img);
        return false;
    }
    out->rgba = buf;
    out->w = (int)img.width;
    out->h = (int)img.height;
    return true;
}

static bool save_png_rgba(const char *path, int w, int h, const uint8_t *rgba) {
    if (!path || !*path || !rgba || w <= 0 || h <= 0) {
        return false;
    }
    if (!ensure_parent_dir(path)) {
        fprintf(stderr, "Cannot create output directory for %s: %s\n", path, strerror(errno));
        return false;
    }
    png_image img;
    memset(&img, 0, sizeof img);
    img.version = PNG_IMAGE_VERSION;
    img.format = PNG_FORMAT_RGBA;
    img.width = (png_uint_32)w;
    img.height = (png_uint_32)h;
    if (!png_image_write_to_file(&img, path, 0, rgba, 0, NULL)) {
        fprintf(stderr, "PNG write failed (%s): %s\n", path, img.message);
        return false;
    }
    return true;
}

static bool crop_rgba(const rgba_image *src, int rx, int ry, int rw, int rh, rgba_image *dst) {
    memset(dst, 0, sizeof *dst);
    if (!src || !src->rgba || rx < 0 || ry < 0 || rw <= 0 || rh <= 0 || rx + rw > src->w || ry + rh > src->h) {
        return false;
    }
    uint8_t *buf = malloc((size_t)rw * (size_t)rh * 4u);
    if (!buf) {
        return false;
    }
    for (int y = 0; y < rh; ++y) {
        const uint8_t *src_row = src->rgba + ((size_t)(ry + y) * (size_t)src->w + (size_t)rx) * 4u;
        uint8_t *dst_row = buf + (size_t)y * (size_t)rw * 4u;
        memcpy(dst_row, src_row, (size_t)rw * 4u);
    }
    dst->rgba = buf;
    dst->w = rw;
    dst->h = rh;
    return true;
}

static void scale_rgba_bilinear(const uint8_t *src, int sw, int sh, uint8_t *dst, int dw, int dh) {
    if (!src || !dst || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) {
        return;
    }
    if (sw == dw && sh == dh) {
        memcpy(dst, src, (size_t)dw * (size_t)dh * 4u);
        return;
    }
    double scale_x = (double)sw / (double)dw;
    double scale_y = (double)sh / (double)dh;
    for (int dy = 0; dy < dh; ++dy) {
        double sy = ((double)dy + 0.5) * scale_y - 0.5;
        if (sy < 0.0) {
            sy = 0.0;
        }
        int y0 = (int)floor(sy);
        int y1 = y0 + 1;
        double fy = sy - (double)y0;
        if (y0 >= sh - 1) {
            y0 = sh - 1;
            y1 = sh - 1;
            fy = 0.0;
        }
        const uint8_t *row0 = src + (size_t)y0 * (size_t)sw * 4u;
        const uint8_t *row1 = src + (size_t)y1 * (size_t)sw * 4u;
        uint8_t *out_row = dst + (size_t)dy * (size_t)dw * 4u;
        for (int dx = 0; dx < dw; ++dx) {
            double sx = ((double)dx + 0.5) * scale_x - 0.5;
            if (sx < 0.0) {
                sx = 0.0;
            }
            int x0 = (int)floor(sx);
            int x1 = x0 + 1;
            double fx = sx - (double)x0;
            if (x0 >= sw - 1) {
                x0 = sw - 1;
                x1 = sw - 1;
                fx = 0.0;
            }
            const uint8_t *p00 = row0 + (size_t)x0 * 4u;
            const uint8_t *p10 = row0 + (size_t)x1 * 4u;
            const uint8_t *p01 = row1 + (size_t)x0 * 4u;
            const uint8_t *p11 = row1 + (size_t)x1 * 4u;
            double w00 = (1.0 - fx) * (1.0 - fy);
            double w10 = fx * (1.0 - fy);
            double w01 = (1.0 - fx) * fy;
            double w11 = fx * fy;
            for (int c = 0; c < 4; ++c) {
                double val = w00 * p00[c] + w10 * p10[c] + w01 * p01[c] + w11 * p11[c];
                int iv = (int)(val + 0.5);
                out_row[(size_t)dx * 4u + (size_t)c] = (uint8_t)clamp_i(iv, 0, 255);
            }
        }
    }
}

static void extract_pin_crop_256(const uint8_t *src, int sw, int sh, int cx, int cy,
                                 uint8_t out[PIN_CROP_SIZE * PIN_CROP_SIZE * 4]) {
    for (int i = 0; i < PIN_CROP_SIZE * PIN_CROP_SIZE; ++i) {
        out[(size_t)i * 4u + 0u] = 11;
        out[(size_t)i * 4u + 1u] = 14;
        out[(size_t)i * 4u + 2u] = 20;
        out[(size_t)i * 4u + 3u] = 255;
    }
    if (!src || sw <= 0 || sh <= 0) {
        return;
    }
    int src_x0, dst_x0, copy_w;
    if (sw >= PIN_CROP_SIZE) {
        src_x0 = clamp_i(cx - PIN_CROP_SIZE / 2, 0, sw - PIN_CROP_SIZE);
        dst_x0 = 0;
        copy_w = PIN_CROP_SIZE;
    } else {
        src_x0 = 0;
        dst_x0 = (PIN_CROP_SIZE - sw) / 2;
        copy_w = sw;
    }
    int src_y0, dst_y0, copy_h;
    if (sh >= PIN_CROP_SIZE) {
        src_y0 = clamp_i(cy - PIN_CROP_SIZE / 2, 0, sh - PIN_CROP_SIZE);
        dst_y0 = 0;
        copy_h = PIN_CROP_SIZE;
    } else {
        src_y0 = 0;
        dst_y0 = (PIN_CROP_SIZE - sh) / 2;
        copy_h = sh;
    }
    for (int row = 0; row < copy_h; ++row) {
        const uint8_t *srow = src + ((size_t)(src_y0 + row) * (size_t)sw + (size_t)src_x0) * 4u;
        uint8_t *drow = out + ((size_t)(dst_y0 + row) * (size_t)PIN_CROP_SIZE + (size_t)dst_x0) * 4u;
        memcpy(drow, srow, (size_t)copy_w * 4u);
    }
}

static double compute_rgb_rms(const uint8_t *a, const uint8_t *b, int w, int h) {
    if (!a || !b || w <= 0 || h <= 0) {
        return 0.0;
    }
    double sum2 = 0.0;
    size_t px_count = (size_t)w * (size_t)h;
    for (size_t i = 0; i < px_count; ++i) {
        size_t off = i * 4u;
        for (int c = 0; c < 3; ++c) {
            double d = (double)a[off + (size_t)c] - (double)b[off + (size_t)c];
            sum2 += d * d;
        }
    }
    return sqrt(sum2 / (double)(px_count * 3u));
}

/* ------------------------------------------------------------------------- */
/* 2D software drawing primitives and 5x7 bitmap text                        */
/* ------------------------------------------------------------------------- */
static void blend_pixel(uint8_t *buf, int w, int h, int x, int y, rgba_color c) {
    if (x < 0 || y < 0 || x >= w || y >= h || c.a == 0) {
        return;
    }
    uint8_t *p = buf + ((size_t)y * (size_t)w + (size_t)x) * 4u;
    if (c.a == 255) {
        p[0] = c.r;
        p[1] = c.g;
        p[2] = c.b;
        p[3] = 255;
        return;
    }
    unsigned a = c.a;
    unsigned inv = 255u - a;
    p[0] = (uint8_t)((c.r * a + p[0] * inv + 127u) / 255u);
    p[1] = (uint8_t)((c.g * a + p[1] * inv + 127u) / 255u);
    p[2] = (uint8_t)((c.b * a + p[2] * inv + 127u) / 255u);
    p[3] = 255;
}

static void fill_rect(uint8_t *buf, int w, int h, int x, int y, int rw, int rh, rgba_color c) {
    int x0 = clamp_i(x, 0, w);
    int y0 = clamp_i(y, 0, h);
    int x1 = clamp_i(x + rw, 0, w);
    int y1 = clamp_i(y + rh, 0, h);
    if (x0 >= x1 || y0 >= y1 || c.a == 0) {
        return;
    }
    for (int py = y0; py < y1; ++py) {
        for (int px = x0; px < x1; ++px) {
            blend_pixel(buf, w, h, px, py, c);
        }
    }
}

static void stroke_rect(uint8_t *buf, int w, int h, int x, int y, int rw, int rh, int thick, rgba_color c) {
    if (rw <= 0 || rh <= 0 || thick <= 0) {
        return;
    }
    fill_rect(buf, w, h, x, y, rw, thick, c);
    fill_rect(buf, w, h, x, y + rh - thick, rw, thick, c);
    fill_rect(buf, w, h, x, y + thick, thick, rh - 2 * thick, c);
    fill_rect(buf, w, h, x + rw - thick, y + thick, thick, rh - 2 * thick, c);
}

static void draw_glyph(uint8_t *buf, int w, int h, int x, int y, int scale, rgba_color fg, char ch) {
    int idx = (unsigned char)ch - 32;
    if (idx < 0 || idx >= 95) {
        idx = '?' - 32;
    }
    const uint8_t *rows = FONT5X7[idx];
    for (int gy = 0; gy < 7; ++gy) {
        uint8_t bits = rows[gy];
        for (int gx = 0; gx < 5; ++gx) {
            if (bits & (0x10u >> gx)) {
                fill_rect(buf, w, h, x + gx * scale, y + gy * scale, scale, scale, fg);
            }
        }
    }
}

static void draw_text(uint8_t *buf, int w, int h, int x, int y, int scale, rgba_color fg, const char *text) {
    if (!text || scale < 1) {
        return;
    }
    rgba_color shadow = {0, 0, 0, (uint8_t)((fg.a * 190u) / 255u)};
    int cx = x;
    int cy = y;
    for (const char *p = text; *p; ++p) {
        if (*p == '\n') {
            cx = x;
            cy += 9 * scale;
            continue;
        }
        draw_glyph(buf, w, h, cx + 1, cy + 1, scale, shadow, *p);
        draw_glyph(buf, w, h, cx, cy, scale, fg, *p);
        cx += 6 * scale;
    }
}

static int text_width_px(const char *text, int scale) {
    if (!text || !*text) {
        return 0;
    }
    return (int)strlen(text) * 6 * scale - scale;
}

static void draw_crosshair(uint8_t *buf, int w, int h, int cx, int cy, rgba_color fg) {
    rgba_color halo = {0, 0, 0, 225};
    bool bold = (w >= 1200 && h >= 400);
    int arm_t = bold ? 2 : 1;
    int halo_t = arm_t + 2;
    int r_in = bold ? 10 : 7;
    int r_out = bold ? 32 : 22;
    int half_a = arm_t / 2;
    int half_h = halo_t / 2;

    /* Dark backing halo for high contrast on both bright and dark regions. */
    fill_rect(buf, w, h, cx - r_out - 1, cy - half_h, r_out - r_in + 2, halo_t, halo);
    fill_rect(buf, w, h, cx + r_in, cy - half_h, r_out - r_in + 2, halo_t, halo);
    fill_rect(buf, w, h, cx - half_h, cy - r_out - 1, halo_t, r_out - r_in + 2, halo);
    fill_rect(buf, w, h, cx - half_h, cy + r_in, halo_t, r_out - r_in + 2, halo);

    /* Bright reticle arms. */
    fill_rect(buf, w, h, cx - r_out, cy - half_a, r_out - r_in, arm_t, fg);
    fill_rect(buf, w, h, cx + r_in + 1, cy - half_a, r_out - r_in, arm_t, fg);
    fill_rect(buf, w, h, cx - half_a, cy - r_out, arm_t, r_out - r_in, fg);
    fill_rect(buf, w, h, cx - half_a, cy + r_in + 1, arm_t, r_out - r_in, fg);

    /* Crisp open target ring so the exact pinned pixel stays unobstructed. */
    int ring = bold ? 18 : 13;
    for (int dy = -ring - 2; dy <= ring + 2; ++dy) {
        for (int dx = -ring - 2; dx <= ring + 2; ++dx) {
            int adx = abs(dx);
            int ady = abs(dy);
            if (adx <= 4 || ady <= 4) {
                continue;
            }
            double dist = hypot((double)dx, (double)dy);
            double diff = fabs(dist - (double)ring);
            if (diff <= (bold ? 1.0 : 0.65)) {
                blend_pixel(buf, w, h, cx + dx, cy + dy, fg);
            } else if (diff <= (bold ? 2.1 : 1.5)) {
                blend_pixel(buf, w, h, cx + dx, cy + dy, halo);
            }
        }
    }
}

static void fill_missing_ref_placeholder(uint8_t *buf, int w, int h, const char *path) {
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            bool checker = (((x / 24) + (y / 24)) & 1) != 0;
            uint8_t v = checker ? 22 : 16;
            size_t off = ((size_t)y * (size_t)w + (size_t)x) * 4u;
            buf[off + 0] = v;
            buf[off + 1] = (uint8_t)(v + 3);
            buf[off + 2] = (uint8_t)(v + 7);
            buf[off + 3] = 255;
        }
    }
    int scale = (w >= 1000 && h >= 300) ? 2 : 1;
    char msg[320];
    snprintf(msg, sizeof msg, "NO REFERENCE PNG: %s", path ? path_basename(path) : "(none)");
    int tw = text_width_px(msg, scale);
    draw_text(buf, w, h, (w - tw) / 2, h / 2 - 4 * scale, scale, (rgba_color){210, 140, 120, 255}, msg);
}

/* ------------------------------------------------------------------------- */
/* Cover fixtures, focus hints, and scene frame setup                        */
/* ------------------------------------------------------------------------- */
static gw_optical_tuning default_optical_tuning(void) {
    return (gw_optical_tuning){
        .caustic_gain = 1.0f,
        .caustic_sharpness = 1.0f,
        .water_amp = 1.0f,
        .obsidian_contrast = 1.0f,
        .env_exposure = 1.0f,
        .taper_override = -1.0f,
    };
}

static float *tuning_slot_ptr(gw_optical_tuning *t, int idx) {
    switch (idx) {
    case 0:
        return &t->caustic_gain;
    case 1:
        return &t->caustic_sharpness;
    case 2:
        return &t->water_amp;
    case 3:
        return &t->obsidian_contrast;
    case 4:
        return &t->env_exposure;
    case 5:
        return &t->taper_override;
    default:
        return &t->caustic_gain;
    }
}

static const char *active_cover_name(const workbench *wb) {
    if (wb->active_cover_idx >= 0 && wb->active_cover_idx < COVER_PRESET_COUNT) {
        return COVER_PRESETS[wb->active_cover_idx].name;
    }
    return wb->has_custom_cover ? wb->custom_cover_name : "undertow";
}

static const rgba_image *active_cover_image(const workbench *wb) {
    if (wb->active_cover_idx >= 0 && wb->active_cover_idx < COVER_PRESET_COUNT) {
        return &wb->preset_covers[wb->active_cover_idx];
    }
    return wb->has_custom_cover ? &wb->custom_cover_img : NULL;
}

static gw_focus_hints compute_cover_focus_hints(const rgba_image *cover, float focus_t) {
    gw_focus_hints h = {
        .focus_t = focus_t,
        .focal_u = 0.50f,
        .focal_v = 0.42f,
        .horizon_y = 0.50f,
        .chroma_sat = 0.85f,
        .abstract_fallback = false,
    };
    if (!cover || !cover->rgba || cover->w <= 0 || cover->h <= 0) {
        return h;
    }
    double sum_w = 0.0;
    double wx = 0.0;
    double wy = 0.0;
    int step_x = cover->w / 32;
    int step_y = cover->h / 32;
    if (step_x < 1) {
        step_x = 1;
    }
    if (step_y < 1) {
        step_y = 1;
    }
    for (int y = step_y / 2; y < cover->h; y += step_y) {
        float v = ((float)y + 0.5f) / (float)cover->h;
        for (int x = step_x / 2; x < cover->w; x += step_x) {
            float u = ((float)x + 0.5f) / (float)cover->w;
            const uint8_t *px = cover->rgba + ((size_t)y * (size_t)cover->w + (size_t)x) * 4u;
            float r = (float)px[0] / 255.0f;
            float g = (float)px[1] / 255.0f;
            float b = (float)px[2] / 255.0f;
            float lum = 0.2126f * r * r + 0.7152f * g * g + 0.0722f * b * b;
            float mx = fmaxf(r, fmaxf(g, b));
            float mn = fminf(r, fminf(g, b));
            float sat = mx > 1e-4f ? (mx - mn) / mx : 0.0f;
            float weight = (0.04f + lum * (0.65f + 1.35f * sat)) * (1.15f - 0.35f * fabsf(v - 0.38f));
            wx += (double)u * (double)weight;
            wy += (double)v * (double)weight;
            sum_w += (double)weight;
        }
    }
    if (sum_w > 1e-6) {
        h.focal_u = clamp_f((float)(wx / sum_w), 0.15f, 0.85f);
        h.focal_v = clamp_f((float)(wy / sum_w), 0.15f, 0.78f);
    }
    return h;
}

static void load_all_preset_covers(workbench *wb) {
    char path[1024];
    for (int i = 0; i < COVER_PRESET_COUNT; ++i) {
        snprintf(path, sizeof path, "%s/ushpar/workbench-covers/%s", wb->cache_root, COVER_PRESETS[i].filename);
        if (!load_png_rgba(path, &wb->preset_covers[i])) {
            fprintf(stderr, "Note: cover fixture '%s' not found at %s; using procedural fallback.\n",
                    COVER_PRESETS[i].name, path);
        }
    }
}

static void make_title_from_path(const char *path, char *out, size_t cap) {
    const char *base = path_basename(path);
    size_t len = strlen(base);
    if (len > 4 && strcmp(base + len - 4, ".png") == 0) {
        len -= 4;
    }
    if (len >= cap) {
        len = cap - 1;
    }
    for (size_t i = 0; i < len; ++i) {
        char c = base[i];
        out[i] = (c == '-' || c == '_') ? ' ' : c;
    }
    out[len] = '\0';
    if (!out[0]) {
        snprintf(out, cap, "Custom Cover");
    }
}

static int find_cover_preset_by_name(const char *name) {
    if (!name || !*name) {
        return -1;
    }
    for (int i = 0; i < COVER_PRESET_COUNT; ++i) {
        if (strcmp(name, COVER_PRESETS[i].name) == 0) {
            return i;
        }
    }
    return -1;
}

static void configure_track_from_preset(gw_track *t, int preset_idx, const rgba_image *img, uint64_t rev) {
    const cover_preset *cp = &COVER_PRESETS[preset_idx];
    memset(t, 0, sizeof *t);
    snprintf(t->id, sizeof t->id, "track-%s", cp->name);
    snprintf(t->title, sizeof t->title, "%s", cp->title);
    snprintf(t->artist, sizeof t->artist, "%s", cp->artist);
    snprintf(t->album, sizeof t->album, "%s", cp->album);
    t->family = cp->family;
    t->seed = (uint64_t)(preset_idx + 1) * 0x9e3779b97f4a7c15ULL;
    if (img && img->rgba && img->w > 0 && img->h > 0) {
        t->rgba = img->rgba;
        t->width = img->w;
        t->height = img->h;
        t->image_revision = rev;
    } else {
        t->rgba = NULL;
        t->width = 0;
        t->height = 0;
        t->image_revision = 0;
    }
}

static void rebuild_frame_for_cover(workbench *wb, bool bump_revision) {
    if (bump_revision || wb->image_rev_counter == 0) {
        wb->image_rev_counter++;
    }
    uint64_t rev = wb->image_rev_counter;

    gw_frame f = gw_demo_sample(wb->position, 0, wb->paused, false);
    f.connected = true;
    f.playing = !wb->paused;
    f.can_like = true;
    f.can_seek = true;
    f.can_move = true;
    f.can_volume = true;
    f.duration = 272.0;
    f.elapsed = wb->position * f.duration;
    f.epoch = rev;
    f.revision = rev;

    /* Slot 0: active cover fixture or custom PNG. */
    if (wb->active_cover_idx >= 0 && wb->active_cover_idx < COVER_PRESET_COUNT) {
        configure_track_from_preset(&f.tracks[0], wb->active_cover_idx, &wb->preset_covers[wb->active_cover_idx], rev);
    } else {
        gw_track *t = &f.tracks[0];
        memset(t, 0, sizeof *t);
        snprintf(t->id, sizeof t->id, "track-custom");
        snprintf(t->title, sizeof t->title, "%s", wb->custom_cover_title);
        snprintf(t->artist, sizeof t->artist, "Custom Cover");
        snprintf(t->album, sizeof t->album, "Workbench");
        t->family = 1;
        t->seed = 0x517cc1b727220a95ULL;
        if (wb->custom_cover_img.rgba && wb->custom_cover_img.w > 0 && wb->custom_cover_img.h > 0) {
            t->rgba = wb->custom_cover_img.rgba;
            t->width = wb->custom_cover_img.w;
            t->height = wb->custom_cover_img.h;
            t->image_revision = rev;
        }
    }

    /* Slots 1..5: remaining standard queue fixtures with unique IDs. */
    int q_start = 0;
    for (int i = 0; i < CORE_QUEUE_COUNT; ++i) {
        if (CORE_QUEUE_INDICES[i] == wb->active_cover_idx) {
            q_start = (i + 1) % CORE_QUEUE_COUNT;
            break;
        }
    }
    int filled = 1;
    for (int step = 0; step < CORE_QUEUE_COUNT && filled < GW_TRACKS; ++step) {
        int idx = CORE_QUEUE_INDICES[(q_start + step) % CORE_QUEUE_COUNT];
        if (idx == wb->active_cover_idx) {
            continue;
        }
        configure_track_from_preset(&f.tracks[filled], idx, &wb->preset_covers[idx], rev + (uint64_t)filled);
        filled++;
    }
    f.count = filled;

    wb->frame = f;
    wb->focus_hints = compute_cover_focus_hints(active_cover_image(wb), wb->mode == MODE_FOCUS ? 1.0f : 0.0f);
    if (wb->view) {
        gw_set_focus(wb->view, &wb->focus_hints);
    }
}

/* ------------------------------------------------------------------------- */
/* Reference loading and render buffer management                            */
/* ------------------------------------------------------------------------- */
static bool ensure_render_buffers(workbench *wb, int w, int h) {
    size_t bytes = (size_t)w * (size_t)h * 4u;
    if (bytes > wb->render_buf_cap) {
        uint8_t *new_live = realloc(wb->live_rgba, bytes);
        if (!new_live) {
            return false;
        }
        wb->live_rgba = new_live;
        uint8_t *new_ref = realloc(wb->ref_scaled_rgba, bytes);
        if (!new_ref) {
            return false;
        }
        wb->ref_scaled_rgba = new_ref;
        wb->render_buf_cap = bytes;
    }
    wb->render_w = w;
    wb->render_h = h;
    return true;
}

static void refresh_scaled_reference(workbench *wb) {
    if (!wb->ref_scaled_rgba || wb->render_w <= 0 || wb->render_h <= 0) {
        return;
    }
    if (wb->ref_loaded && wb->ref_raw.rgba) {
        scale_rgba_bilinear(wb->ref_raw.rgba, wb->ref_raw.w, wb->ref_raw.h, wb->ref_scaled_rgba, wb->render_w,
                            wb->render_h);
    } else {
        fill_missing_ref_placeholder(wb->ref_scaled_rgba, wb->render_w, wb->render_h, wb->ref_label);
    }
}

static void load_reference_for_mode(workbench *wb) {
    free_image(&wb->ref_raw);
    wb->ref_loaded = false;

    char default_path[1024];
    const char *path = wb->opt.ref_override;
    if (!path && mode_default_ref(wb->mode, default_path, sizeof default_path)) {
        path = default_path;
    }
    if (!path) {
        snprintf(wb->ref_label, sizeof wb->ref_label, "(none)");
        fprintf(stderr, "Note: no reference PNG configured (pass --ref PATH.png or set USHPAR_REF_DIR).\n");
        refresh_scaled_reference(wb);
        return;
    }
    snprintf(wb->ref_label, sizeof wb->ref_label, "%.*s", (int)(sizeof wb->ref_label - 1), path_basename(path));

    rgba_image full;
    if (!load_png_rgba(path, &full)) {
        fprintf(stderr, "Warning: could not load reference PNG '%s'.\n", path);
        refresh_scaled_reference(wb);
        return;
    }

    if (wb->mode == MODE_DOCK && !wb->opt.ref_override && full.w >= DOCK_REF_CROP_X + DOCK_REF_CROP_W &&
        full.h >= DOCK_REF_CROP_Y + DOCK_REF_CROP_H) {
        rgba_image cropped;
        if (crop_rgba(&full, DOCK_REF_CROP_X, DOCK_REF_CROP_Y, DOCK_REF_CROP_W, DOCK_REF_CROP_H, &cropped)) {
            free_image(&full);
            wb->ref_raw = cropped;
            wb->ref_loaded = true;
            snprintf(wb->ref_label, sizeof wb->ref_label, "03-Library.png[630,820,900x120]");
            refresh_scaled_reference(wb);
            return;
        }
    }

    wb->ref_raw = full;
    wb->ref_loaded = true;
    refresh_scaled_reference(wb);
}

static bool apply_mode_preset(workbench *wb, scene_mode next_mode) {
    wb->mode = next_mode;
    int target_w = wb->opt.w;
    int target_h = wb->opt.h;
    if (!wb->opt.has_size) {
        mode_default_size(next_mode, &target_w, &target_h);
    }
    if (!ensure_render_buffers(wb, target_w, target_h)) {
        return false;
    }
    load_reference_for_mode(wb);

    gw_viewport vp = {
        .placement = mode_placement(next_mode),
        .route = (uint64_t)(next_mode + 1),
        .width = wb->render_w,
        .height = wb->render_h,
        .scale = 1.0f,
        .visible = true,
        .suppress_analysis = false,
    };
    if (!gw_place(wb->view, vp)) {
        fprintf(stderr, "gw_place failed: %s\n", SDL_GetError());
        return false;
    }
    wb->focus_hints = compute_cover_focus_hints(active_cover_image(wb), next_mode == MODE_FOCUS ? 1.0f : 0.0f);
    gw_set_focus(wb->view, &wb->focus_hints);
    gw_set_optical_tuning(wb->view, &wb->tuning);
    return true;
}

static bool render_live_frame(workbench *wb, bool warmup_wave) {
    gw_viewport vp = {
        .placement = mode_placement(wb->mode),
        .route = (uint64_t)(wb->mode + 1),
        .width = wb->render_w,
        .height = wb->render_h,
        .scale = 1.0f,
        .visible = true,
        .suppress_analysis = false,
    };
    if (!gw_place(wb->view, vp)) {
        fprintf(stderr, "gw_place failed: %s\n", SDL_GetError());
        return false;
    }
    gw_set_focus(wb->view, &wb->focus_hints);
    gw_set_optical_tuning(wb->view, &wb->tuning);

    wb->frame.playing = !wb->paused;
    double target_elapsed = wb->position * wb->frame.duration;

    if (warmup_wave && !wb->paused && wb->sim_time >= 0.20) {
        const int steps = 12;
        const double dt = 0.20 / (double)steps;
        for (int k = 0; k < steps; ++k) {
            double rem = (double)(steps - 1 - k) * dt;
            double t = wb->sim_time - rem;
            wb->frame.elapsed = fmax(0.0, target_elapsed - rem);
            gw_demo_pulse(&wb->frame, t);
            gw_tick tk = {
                .sequence = ++wb->tick_seq,
                .owner = 1,
                .seek_generation = wb->seek_gen,
                .now_sec = t,
            };
            if (!gw_scene_tick(wb->scene, tk, &wb->frame)) {
                fprintf(stderr, "gw_scene_tick failed: %s\n", SDL_GetError());
                return false;
            }
        }
    } else {
        wb->frame.elapsed = target_elapsed;
        if (!wb->paused) {
            gw_demo_pulse(&wb->frame, wb->sim_time);
        }
        gw_tick tk = {
            .sequence = ++wb->tick_seq,
            .owner = 1,
            .seek_generation = wb->seek_gen,
            .now_sec = wb->sim_time,
        };
        if (!gw_scene_tick(wb->scene, tk, &wb->frame)) {
            fprintf(stderr, "gw_scene_tick failed: %s\n", SDL_GetError());
            return false;
        }
    }

    Uint64 t0 = SDL_GetTicksNS();
    if (!gw_present(wb->view, wb->live_rgba)) {
        fprintf(stderr, "gw_present failed: %s\n", SDL_GetError());
        return false;
    }
    Uint64 t1 = SDL_GetTicksNS();
    wb->host_draw_ms = (double)(t1 - t0) * 1.0e-6;
    (void)gw_read_timings(wb->view, &wb->timings);
    return true;
}

/* ------------------------------------------------------------------------- */
/* Display layout, compositing, unprojection, and HUD                        */
/* ------------------------------------------------------------------------- */
static display_layout compute_display_layout(int canvas_w, int canvas_h, int render_w, int render_h, scene_mode mode,
                                             compare_mode cmp, float wipe_t) {
    display_layout dl;
    memset(&dl, 0, sizeof dl);
    dl.canvas_w = canvas_w;
    dl.canvas_h = canvas_h;
    dl.cmp = cmp;

    if (cmp == CMP_SIDE_BY_SIDE) {
        const int pad = 12;
        const int gap = 8;
        const int top_pad = 32;
        int slot_w = (canvas_w - 2 * pad - gap) / 2;
        int slot_h = canvas_h - top_pad - pad;
        if (slot_w < 16) {
            slot_w = 16;
        }
        if (slot_h < 16) {
            slot_h = 16;
        }
        double s = fmin((double)slot_w / (double)render_w, (double)slot_h / (double)render_h);
        if (mode == MODE_DOCK && s > 1.6) {
            s = 1.6;
        }
        int dw = clamp_i((int)lround((double)render_w * s), 1, slot_w);
        int dh = clamp_i((int)lround((double)render_h * s), 1, slot_h);
        int ry = top_pad + (slot_h - dh) / 2;
        int lx = pad + (slot_w - dw) / 2;
        int rx = pad + slot_w + gap + (slot_w - dw) / 2;
        dl.rect_ref = (rect_i){lx, ry, dw, dh};
        dl.rect_live = (rect_i){rx, ry, dw, dh};
        dl.wipe_px = pad + slot_w + gap / 2;
        return dl;
    }

    int dw, dh;
    if (mode == MODE_DOCK) {
        int margin_x = canvas_w > 120 ? 48 : 8;
        int margin_y = canvas_h > 120 ? 48 : 8;
        double fit =
            fmin((double)(canvas_w - margin_x) / (double)render_w, (double)(canvas_h - margin_y) / (double)render_h);
        double s = fmin(1.6, fit);
        if (s <= 0.1) {
            s = fmin((double)canvas_w / (double)render_w, (double)canvas_h / (double)render_h);
        }
        dw = clamp_i((int)lround((double)render_w * s), 1, canvas_w);
        dh = clamp_i((int)lround((double)render_h * s), 1, canvas_h);
    } else if (canvas_w == render_w && canvas_h == render_h) {
        dw = render_w;
        dh = render_h;
    } else {
        double s = fmin((double)canvas_w / (double)render_w, (double)canvas_h / (double)render_h);
        dw = clamp_i((int)lround((double)render_w * s), 1, canvas_w);
        dh = clamp_i((int)lround((double)render_h * s), 1, canvas_h);
    }

    rect_i r = {(canvas_w - dw) / 2, (canvas_h - dh) / 2, dw, dh};
    dl.rect_live = r;
    dl.rect_ref = r;
    dl.wipe_px = r.x + (int)lround((double)wipe_t * (double)r.w);
    return dl;
}

static void unproject_canvas_to_scene(const display_layout *dl, float wipe_t, int render_w, int render_h, double cx,
                                      double cy, double *out_nx, double *out_ny, int *out_px, int *out_py,
                                      bool *out_is_ref) {
    rect_i r = dl->rect_live;
    bool is_ref = false;

    if (dl->cmp == CMP_SIDE_BY_SIDE) {
        double mid = 0.5 * (double)(dl->rect_ref.x + dl->rect_ref.w + dl->rect_live.x);
        if (cx < mid) {
            r = dl->rect_ref;
            is_ref = true;
        } else {
            r = dl->rect_live;
            is_ref = false;
        }
    } else if (dl->cmp == CMP_REF) {
        is_ref = true;
    } else if (dl->cmp == CMP_WIPE) {
        double nx_raw = r.w > 0 ? (cx - (double)r.x) / (double)r.w : 0.5;
        is_ref = nx_raw < (double)wipe_t;
    }

    double nx = r.w > 0 ? clamp_d((cx - (double)r.x) / (double)r.w, 0.0, 1.0) : 0.5;
    double ny = r.h > 0 ? clamp_d((cy - (double)r.y) / (double)r.h, 0.0, 1.0) : 0.5;
    int px = clamp_i((int)lround(nx * (double)(render_w - 1)), 0, render_w - 1);
    int py = clamp_i((int)lround(ny * (double)(render_h - 1)), 0, render_h - 1);

    *out_nx = nx;
    *out_ny = ny;
    *out_px = px;
    *out_py = py;
    *out_is_ref = is_ref;
}

static void blit_scaled_rect(uint8_t *dst, int dst_w, int dst_h, rect_i r, const uint8_t *src, int sw, int sh) {
    if (!dst || !src || r.w <= 0 || r.h <= 0 || sw <= 0 || sh <= 0) {
        return;
    }
    if (r.w == sw && r.h == sh && r.x >= 0 && r.y >= 0 && r.x + r.w <= dst_w && r.y + r.h <= dst_h) {
        for (int y = 0; y < r.h; ++y) {
            memcpy(dst + ((size_t)(r.y + y) * (size_t)dst_w + (size_t)r.x) * 4u, src + (size_t)y * (size_t)sw * 4u,
                   (size_t)sw * 4u);
        }
        return;
    }
    double scale_x = (double)sw / (double)r.w;
    double scale_y = (double)sh / (double)r.h;
    int y0 = clamp_i(r.y, 0, dst_h);
    int y1 = clamp_i(r.y + r.h, 0, dst_h);
    int x0 = clamp_i(r.x, 0, dst_w);
    int x1 = clamp_i(r.x + r.w, 0, dst_w);
    for (int py = y0; py < y1; ++py) {
        double sy = ((double)(py - r.y) + 0.5) * scale_y - 0.5;
        if (sy < 0.0) {
            sy = 0.0;
        }
        int sy0 = (int)floor(sy);
        int sy1 = sy0 + 1;
        double fy = sy - (double)sy0;
        if (sy0 >= sh - 1) {
            sy0 = sh - 1;
            sy1 = sh - 1;
            fy = 0.0;
        }
        const uint8_t *row0 = src + (size_t)sy0 * (size_t)sw * 4u;
        const uint8_t *row1 = src + (size_t)sy1 * (size_t)sw * 4u;
        uint8_t *out_row = dst + (size_t)py * (size_t)dst_w * 4u;
        for (int px = x0; px < x1; ++px) {
            double sx = ((double)(px - r.x) + 0.5) * scale_x - 0.5;
            if (sx < 0.0) {
                sx = 0.0;
            }
            int sx0 = (int)floor(sx);
            int sx1 = sx0 + 1;
            double fx = sx - (double)sx0;
            if (sx0 >= sw - 1) {
                sx0 = sw - 1;
                sx1 = sw - 1;
                fx = 0.0;
            }
            const uint8_t *p00 = row0 + (size_t)sx0 * 4u;
            const uint8_t *p10 = row0 + (size_t)sx1 * 4u;
            const uint8_t *p01 = row1 + (size_t)sx0 * 4u;
            const uint8_t *p11 = row1 + (size_t)sx1 * 4u;
            double w00 = (1.0 - fx) * (1.0 - fy);
            double w10 = fx * (1.0 - fy);
            double w01 = (1.0 - fx) * fy;
            double w11 = fx * fy;
            uint8_t *dp = out_row + (size_t)px * 4u;
            dp[0] = (uint8_t)clamp_i((int)(w00 * p00[0] + w10 * p10[0] + w01 * p01[0] + w11 * p11[0] + 0.5), 0, 255);
            dp[1] = (uint8_t)clamp_i((int)(w00 * p00[1] + w10 * p10[1] + w01 * p01[1] + w11 * p11[1] + 0.5), 0, 255);
            dp[2] = (uint8_t)clamp_i((int)(w00 * p00[2] + w10 * p10[2] + w01 * p01[2] + w11 * p11[2] + 0.5), 0, 255);
            dp[3] = 255;
        }
    }
}

static void draw_hud(const workbench *wb, uint8_t *canvas, int cw, int ch) {
    int scale = (cw >= 1150 && ch >= 520) ? 2 : 1;
    int pad = 8 * scale;
    int line_h = 10 * scale;
    int panel_w = 340 * scale;
    if (panel_w > cw - 2 * pad) {
        scale = 1;
        pad = 8;
        line_h = 10;
        panel_w = cw - 16;
    }
    int panel_h = pad * 2 + line_h * 13 + 8 * scale;
    if (panel_h > ch - 16) {
        panel_h = ch - 16;
    }
    int px = 12;
    int py = 12;

    fill_rect(canvas, cw, ch, px, py, panel_w, panel_h, (rgba_color){8, 12, 20, 212});
    stroke_rect(canvas, cw, ch, px, py, panel_w, panel_h, 1, (rgba_color){92, 134, 184, 180});

    rgba_color c_title = {120, 215, 255, 255};
    rgba_color c_text = {228, 234, 242, 255};
    rgba_color c_dim = {152, 168, 190, 255};
    rgba_color c_sel = {255, 210, 96, 255};
    rgba_color c_bar_bg = {32, 44, 62, 220};
    rgba_color c_bar_fg = {82, 184, 240, 255};
    rgba_color c_bar_sel = {255, 192, 72, 255};

    int tx = px + pad;
    int ty = py + pad;
    char line[256];

    if (wb->cmp == CMP_WIPE) {
        snprintf(line, sizeof line, "USHPAR COMPARE | %s | WIPE %d%%", mode_name(wb->mode),
                 (int)lround((double)wb->wipe_t * 100.0));
    } else {
        snprintf(line, sizeof line, "USHPAR COMPARE | %s | %s", mode_name(wb->mode), compare_mode_name(wb->cmp));
    }
    draw_text(canvas, cw, ch, tx, ty, scale, c_title, line);
    ty += line_h;

    snprintf(line, sizeof line, "Cover: %.20s | %s %dx%d | %s", active_cover_name(wb), gw_driver(wb->view),
             wb->render_w, wb->render_h, wb->paused ? "PAUSED" : "PLAY");
    draw_text(canvas, cw, ch, tx, ty, scale, c_text, line);
    ty += line_h;

    int cur_s = (int)floor(wb->position * wb->frame.duration + 0.5);
    int dur_s = (int)floor(wb->frame.duration + 0.5);
    snprintf(line, sizeof line, "Pos %d:%02d/%d:%02d  t=%.2fs  FPS %.1f", cur_s / 60, cur_s % 60, dur_s / 60,
             dur_s % 60, wb->sim_time, wb->fps_ema);
    draw_text(canvas, cw, ch, tx, ty, scale, c_dim, line);
    ty += line_h;

    double draw_ms = wb->timings.last_draw_ms > 0.0 ? wb->timings.last_draw_ms : wb->host_draw_ms;
    snprintf(line, sizeof line, "ms draw=%.2f caust=%.2f art=%.2f aot=%.2f", draw_ms, wb->timings.last_caustic_ms,
             wb->timings.last_art_bake_ms, wb->timings.last_aot_bake_ms);
    draw_text(canvas, cw, ch, tx, ty, scale, c_text, line);
    ty += line_h;

    snprintf(line, sizeof line, "cnt d=%" PRIu64 " c=%" PRIu64 " art=%" PRIu64 " aot=%" PRIu64, wb->timings.draws,
             wb->timings.caustic_passes, wb->timings.art_bakes, wb->timings.aot_bakes);
    draw_text(canvas, cw, ch, tx, ty, scale, c_dim, line);
    ty += line_h;

    fill_rect(canvas, cw, ch, tx, ty + 2 * scale, panel_w - 2 * pad, 1, (rgba_color){64, 90, 124, 180});
    ty += 5 * scale;

    gw_optical_tuning t = wb->tuning;
    for (int i = 0; i < OPT_PARAM_COUNT; ++i) {
        bool sel = (i == wb->opt_selected);
        if (sel) {
            fill_rect(canvas, cw, ch, px + 3, ty - scale, panel_w - 6, line_h, (rgba_color){36, 54, 82, 180});
        }
        float val = *tuning_slot_ptr(&t, i);
        char val_str[16];
        float norm = 0.0f;
        if (OPT_SPECS[i].has_auto && val < 0.0f) {
            snprintf(val_str, sizeof val_str, "AUTO");
            norm = (wb->mode == MODE_DOCK) ? 1.0f : 0.0f;
        } else {
            snprintf(val_str, sizeof val_str, "%4.2f", (double)val);
            norm = clamp_f((val - OPT_SPECS[i].min_val) / (OPT_SPECS[i].max_val - OPT_SPECS[i].min_val), 0.0f, 1.0f);
        }
        snprintf(line, sizeof line, "%c %-13s %4s", sel ? '>' : ' ', OPT_SPECS[i].label, val_str);
        draw_text(canvas, cw, ch, tx, ty, scale, sel ? c_sel : c_text, line);

        int bar_x = tx + 130 * scale;
        int bar_w = panel_w - 2 * pad - 134 * scale;
        if (bar_w >= 20) {
            int bar_y = ty + 2 * scale;
            int bar_h = 4 * scale;
            fill_rect(canvas, cw, ch, bar_x, bar_y, bar_w, bar_h, c_bar_bg);
            int fill_w = (int)lround((double)norm * (double)bar_w);
            fill_rect(canvas, cw, ch, bar_x, bar_y, fill_w, bar_h, sel ? c_bar_sel : c_bar_fg);
        }
        ty += line_h;
    }

    ty += 2 * scale;
    draw_text(canvas, cw, ch, tx, ty, scale, c_dim, "1-3:Mode C:Cover Tab:Flip W:Cmp A/D:Wipe");
    ty += line_h;
    draw_text(canvas, cw, ch, tx, ty, scale, c_dim, "Up/Dn:Opt [/]:Adj 0:Rst F9:Pin F12/H:HUD");
}

static void composite_interactive(const workbench *wb, uint8_t *canvas, int cw, int ch, const display_layout *dl) {
    /* Dark framing background. */
    for (int i = 0; i < cw * ch; ++i) {
        canvas[(size_t)i * 4u + 0u] = 9;
        canvas[(size_t)i * 4u + 1u] = 12;
        canvas[(size_t)i * 4u + 2u] = 18;
        canvas[(size_t)i * 4u + 3u] = 255;
    }

    if (dl->cmp == CMP_LIVE) {
        blit_scaled_rect(canvas, cw, ch, dl->rect_live, wb->live_rgba, wb->render_w, wb->render_h);
    } else if (dl->cmp == CMP_REF) {
        blit_scaled_rect(canvas, cw, ch, dl->rect_ref, wb->ref_scaled_rgba, wb->render_w, wb->render_h);
    } else if (dl->cmp == CMP_SIDE_BY_SIDE) {
        blit_scaled_rect(canvas, cw, ch, dl->rect_ref, wb->ref_scaled_rgba, wb->render_w, wb->render_h);
        blit_scaled_rect(canvas, cw, ch, dl->rect_live, wb->live_rgba, wb->render_w, wb->render_h);
        fill_rect(canvas, cw, ch, dl->wipe_px - 1, 0, 2, ch, (rgba_color){58, 76, 104, 255});
        int badge_s = cw >= 1100 ? 2 : 1;
        draw_text(canvas, cw, ch, dl->rect_ref.x + 6, 8, badge_s, (rgba_color){255, 200, 96, 255}, "REFERENCE");
        draw_text(canvas, cw, ch, dl->rect_live.x + 6, 8, badge_s, (rgba_color){96, 224, 255, 255}, "LIVE RENDER");
    } else {
        /* Wipe or 50% Onion-Skin: build blended scene-space buffer, then blit cleanly. */
        size_t px_count = (size_t)wb->render_w * (size_t)wb->render_h;
        uint8_t *scratch = malloc(px_count * 4u);
        if (scratch) {
            if (dl->cmp == CMP_ONION) {
                for (size_t i = 0; i < px_count; ++i) {
                    size_t o = i * 4u;
                    scratch[o + 0] = (uint8_t)(((unsigned)wb->ref_scaled_rgba[o + 0] + wb->live_rgba[o + 0] + 1u) / 2u);
                    scratch[o + 1] = (uint8_t)(((unsigned)wb->ref_scaled_rgba[o + 1] + wb->live_rgba[o + 1] + 1u) / 2u);
                    scratch[o + 2] = (uint8_t)(((unsigned)wb->ref_scaled_rgba[o + 2] + wb->live_rgba[o + 2] + 1u) / 2u);
                    scratch[o + 3] = 255;
                }
            } else {
                int split_x = clamp_i((int)lround((double)wb->wipe_t * (double)wb->render_w), 0, wb->render_w);
                for (int y = 0; y < wb->render_h; ++y) {
                    size_t row_off = (size_t)y * (size_t)wb->render_w * 4u;
                    if (split_x > 0) {
                        memcpy(scratch + row_off, wb->ref_scaled_rgba + row_off, (size_t)split_x * 4u);
                    }
                    if (split_x < wb->render_w) {
                        memcpy(scratch + row_off + (size_t)split_x * 4u, wb->live_rgba + row_off + (size_t)split_x * 4u,
                               (size_t)(wb->render_w - split_x) * 4u);
                    }
                }
            }
            blit_scaled_rect(canvas, cw, ch, dl->rect_live, scratch, wb->render_w, wb->render_h);
            free(scratch);
        } else {
            blit_scaled_rect(canvas, cw, ch, dl->rect_live, wb->live_rgba, wb->render_w, wb->render_h);
        }

        if (dl->cmp == CMP_WIPE) {
            int dx = dl->wipe_px;
            fill_rect(canvas, cw, ch, dx - 2, dl->rect_live.y, 4, dl->rect_live.h, (rgba_color){0, 0, 0, 170});
            fill_rect(canvas, cw, ch, dx - 1, dl->rect_live.y, 2, dl->rect_live.h, (rgba_color){255, 210, 96, 255});
            int mid_y = dl->rect_live.y + dl->rect_live.h / 2;
            fill_rect(canvas, cw, ch, dx - 6, mid_y - 16, 12, 32, (rgba_color){16, 22, 34, 230});
            stroke_rect(canvas, cw, ch, dx - 6, mid_y - 16, 12, 32, 1, (rgba_color){255, 210, 96, 255});
        }
    }

    if (wb->mode == MODE_DOCK) {
        if (dl->cmp == CMP_SIDE_BY_SIDE) {
            stroke_rect(canvas, cw, ch, dl->rect_ref.x - 1, dl->rect_ref.y - 1, dl->rect_ref.w + 2, dl->rect_ref.h + 2,
                        1, (rgba_color){62, 82, 112, 200});
            stroke_rect(canvas, cw, ch, dl->rect_live.x - 1, dl->rect_live.y - 1, dl->rect_live.w + 2,
                        dl->rect_live.h + 2, 1, (rgba_color){62, 82, 112, 200});
        } else {
            stroke_rect(canvas, cw, ch, dl->rect_live.x - 1, dl->rect_live.y - 1, dl->rect_live.w + 2,
                        dl->rect_live.h + 2, 1, (rgba_color){62, 82, 112, 200});
        }
    }

    /* Corner mode badge when comparing (even if HUD is toggled off). */
    if (!wb->hud_visible && dl->cmp != CMP_LIVE && dl->cmp != CMP_SIDE_BY_SIDE) {
        int s = cw >= 1100 ? 2 : 1;
        const char *tag = compare_mode_name(dl->cmp);
        int bw = text_width_px(tag, s) + 16;
        int bh = 7 * s + 10;
        fill_rect(canvas, cw, ch, cw - bw - 12, 12, bw, bh, (rgba_color){10, 14, 22, 205});
        stroke_rect(canvas, cw, ch, cw - bw - 12, 12, bw, bh, 1, (rgba_color){255, 200, 96, 190});
        draw_text(canvas, cw, ch, cw - bw - 4, 17, s, (rgba_color){255, 208, 108, 255}, tag);
    }

    /* Brief crosshair & toast banner after an interactive F9 pin. */
    if (wb->pin_flash_active && SDL_GetTicksNS() < wb->pin_flash_until_ns) {
        rgba_color gold = {255, 196, 68, 255};
        rgba_color cyan = {76, 226, 255, 255};
        if (dl->cmp == CMP_SIDE_BY_SIDE) {
            int rx = dl->rect_ref.x + (int)lround(wb->pin_flash_nx * (double)(dl->rect_ref.w - 1));
            int ry = dl->rect_ref.y + (int)lround(wb->pin_flash_ny * (double)(dl->rect_ref.h - 1));
            int lx = dl->rect_live.x + (int)lround(wb->pin_flash_nx * (double)(dl->rect_live.w - 1));
            int ly = dl->rect_live.y + (int)lround(wb->pin_flash_ny * (double)(dl->rect_live.h - 1));
            draw_crosshair(canvas, cw, ch, rx, ry, wb->pin_flash_is_ref ? gold : cyan);
            draw_crosshair(canvas, cw, ch, lx, ly, wb->pin_flash_is_ref ? cyan : gold);
        } else {
            int cx = dl->rect_live.x + (int)lround(wb->pin_flash_nx * (double)(dl->rect_live.w - 1));
            int cy = dl->rect_live.y + (int)lround(wb->pin_flash_ny * (double)(dl->rect_live.h - 1));
            draw_crosshair(canvas, cw, ch, cx, cy, gold);
        }
        int ts = cw >= 1100 ? 2 : 1;
        int tw = text_width_px(wb->pin_flash_msg, ts) + 20;
        int th = 7 * ts + 14;
        int bx = clamp_i((cw - tw) / 2, 8, cw - 8);
        int by = ch - th - 16;
        fill_rect(canvas, cw, ch, bx, by, tw, th, (rgba_color){10, 16, 26, 225});
        stroke_rect(canvas, cw, ch, bx, by, tw, th, 1, gold);
        draw_text(canvas, cw, ch, bx + 10, by + 7, ts, gold, wb->pin_flash_msg);
    }

    if (wb->hud_visible) {
        draw_hud(wb, canvas, cw, ch);
    }
}

/* ------------------------------------------------------------------------- */
/* Comparison PNG & Dual-Side Pin Bundle Writers                             */
/* ------------------------------------------------------------------------- */
static bool write_compare_png(const workbench *wb, const char *out_path, double *out_rms) {
    double rms = compute_rgb_rms(wb->ref_scaled_rgba, wb->live_rgba, wb->render_w, wb->render_h);
    if (out_rms) {
        *out_rms = rms;
    }

    int scale = wb->render_w >= 1100 ? 2 : 1;
    int bar_h = scale == 2 ? 34 : 22;
    int divider_h = 4;
    int out_w = wb->render_w;
    int out_h = bar_h + wb->render_h + divider_h + bar_h + wb->render_h;

    uint8_t *buf = malloc((size_t)out_w * (size_t)out_h * 4u);
    if (!buf) {
        fprintf(stderr, "Out of memory allocating comparison PNG (%dx%d).\n", out_w, out_h);
        return false;
    }

    /* Top header + Reference image. */
    fill_rect(buf, out_w, out_h, 0, 0, out_w, bar_h, (rgba_color){14, 20, 32, 255});
    fill_rect(buf, out_w, out_h, 0, bar_h - 1, out_w, 1, (rgba_color){54, 74, 106, 255});
    char header[320];
    snprintf(header, sizeof header, "REFERENCE | mode:%s | %s | %dx%d", mode_name(wb->mode), wb->ref_label,
             wb->render_w, wb->render_h);
    draw_text(buf, out_w, out_h, 12, (bar_h - 7 * scale) / 2, scale, (rgba_color){255, 206, 104, 255}, header);
    for (int y = 0; y < wb->render_h; ++y) {
        memcpy(buf + (size_t)(bar_h + y) * (size_t)out_w * 4u,
               wb->ref_scaled_rgba + (size_t)y * (size_t)wb->render_w * 4u, (size_t)wb->render_w * 4u);
    }

    /* Divider + Bottom header + Live render. */
    int div_y = bar_h + wb->render_h;
    fill_rect(buf, out_w, out_h, 0, div_y, out_w, divider_h, (rgba_color){46, 62, 88, 255});

    int bar2_y = div_y + divider_h;
    fill_rect(buf, out_w, out_h, 0, bar2_y, out_w, bar_h, (rgba_color){14, 20, 32, 255});
    fill_rect(buf, out_w, out_h, 0, bar2_y + bar_h - 1, out_w, 1, (rgba_color){54, 74, 106, 255});
    double draw_ms = wb->timings.last_draw_ms > 0.0 ? wb->timings.last_draw_ms : wb->host_draw_ms;
    snprintf(header, sizeof header, "LIVE | %s | cover:%s | RMS:%.2f | draw:%.2fms caust:%.2fms", gw_driver(wb->view),
             active_cover_name(wb), rms, draw_ms, wb->timings.last_caustic_ms);
    draw_text(buf, out_w, out_h, 12, bar2_y + (bar_h - 7 * scale) / 2, scale, (rgba_color){104, 224, 255, 255}, header);

    int live_y = bar2_y + bar_h;
    for (int y = 0; y < wb->render_h; ++y) {
        memcpy(buf + (size_t)(live_y + y) * (size_t)out_w * 4u, wb->live_rgba + (size_t)y * (size_t)wb->render_w * 4u,
               (size_t)wb->render_w * 4u);
    }

    bool ok = save_png_rgba(out_path, out_w, out_h, buf);
    free(buf);
    return ok;
}

static void json_write_escaped(FILE *fp, const char *s) {
    fputc('"', fp);
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
            switch (*p) {
            case '"':
                fputs("\\\"", fp);
                break;
            case '\\':
                fputs("\\\\", fp);
                break;
            case '\b':
                fputs("\\b", fp);
                break;
            case '\f':
                fputs("\\f", fp);
                break;
            case '\n':
                fputs("\\n", fp);
                break;
            case '\r':
                fputs("\\r", fp);
                break;
            case '\t':
                fputs("\\t", fp);
                break;
            default:
                if (*p < 0x20u) {
                    fprintf(fp, "\\u%04x", (unsigned)*p);
                } else {
                    fputc((int)*p, fp);
                }
                break;
            }
        }
    }
    fputc('"', fp);
}

static bool save_pin_bundle(const workbench *wb, int px, int py, double nx, double ny, bool is_ref, const char *note,
                            char *out_dir, size_t out_dir_cap) {
    char base_dir[768];
    snprintf(base_dir, sizeof base_dir, "%s/ushpar/compare-pins", wb->cache_root);
    if (!mkdir_p(base_dir)) {
        fprintf(stderr, "Cannot create pin base directory %s: %s\n", base_dir, strerror(errno));
        return false;
    }

    uint64_t ts = epoch_millis();
    char pin_dir[896];
    bool created = false;
    for (int attempt = 0; attempt < 64; ++attempt) {
        snprintf(pin_dir, sizeof pin_dir, "%s/pin-%" PRIu64, base_dir, ts + (uint64_t)attempt);
        if (mkdir(pin_dir, 0755) == 0) {
            created = true;
            break;
        }
        if (errno != EEXIST) {
            fprintf(stderr, "Cannot create pin directory %s: %s\n", pin_dir, strerror(errno));
            return false;
        }
    }
    if (!created) {
        fprintf(stderr, "Failed to allocate unique pin directory under %s.\n", base_dir);
        return false;
    }

    px = clamp_i(px, 0, wb->render_w - 1);
    py = clamp_i(py, 0, wb->render_h - 1);

    /* 1. crop-live.png (256x256 1:1) */
    uint8_t crop_buf[PIN_CROP_SIZE * PIN_CROP_SIZE * 4];
    char path[1024];
    extract_pin_crop_256(wb->live_rgba, wb->render_w, wb->render_h, px, py, crop_buf);
    snprintf(path, sizeof path, "%s/crop-live.png", pin_dir);
    if (!save_png_rgba(path, PIN_CROP_SIZE, PIN_CROP_SIZE, crop_buf)) {
        return false;
    }

    /* 2. crop-ref.png (256x256 1:1) */
    extract_pin_crop_256(wb->ref_scaled_rgba, wb->render_w, wb->render_h, px, py, crop_buf);
    snprintf(path, sizeof path, "%s/crop-ref.png", pin_dir);
    if (!save_png_rgba(path, PIN_CROP_SIZE, PIN_CROP_SIZE, crop_buf)) {
        return false;
    }

    /* 3. side-by-side.png with crosshair reticles on both halves */
    int scale = wb->render_w >= 1100 ? 2 : 1;
    int bar_h = scale == 2 ? 34 : 22;
    int div_w = 4;
    int sbs_w = wb->render_w * 2 + div_w;
    int sbs_h = bar_h + wb->render_h;
    uint8_t *sbs = malloc((size_t)sbs_w * (size_t)sbs_h * 4u);
    if (!sbs) {
        fprintf(stderr, "Out of memory allocating side-by-side pin image.\n");
        return false;
    }
    fill_rect(sbs, sbs_w, sbs_h, 0, 0, sbs_w, bar_h, (rgba_color){14, 20, 32, 255});
    fill_rect(sbs, sbs_w, sbs_h, 0, bar_h - 1, sbs_w, 1, (rgba_color){54, 74, 106, 255});
    fill_rect(sbs, sbs_w, sbs_h, wb->render_w, 0, div_w, sbs_h, (rgba_color){46, 62, 88, 255});

    for (int y = 0; y < wb->render_h; ++y) {
        uint8_t *dst_row = sbs + (size_t)(bar_h + y) * (size_t)sbs_w * 4u;
        memcpy(dst_row, wb->ref_scaled_rgba + (size_t)y * (size_t)wb->render_w * 4u, (size_t)wb->render_w * 4u);
        memcpy(dst_row + (size_t)(wb->render_w + div_w) * 4u, wb->live_rgba + (size_t)y * (size_t)wb->render_w * 4u,
               (size_t)wb->render_w * 4u);
    }

    rgba_color gold = {255, 196, 68, 255};
    rgba_color cyan = {76, 226, 255, 255};
    draw_crosshair(sbs, sbs_w, sbs_h, px, bar_h + py, is_ref ? gold : cyan);
    draw_crosshair(sbs, sbs_w, sbs_h, wb->render_w + div_w + px, bar_h + py, is_ref ? cyan : gold);

    char lbl_left[256];
    char lbl_right[512];
    snprintf(lbl_left, sizeof lbl_left, "REFERENCE%s | (%d,%d) | %s", is_ref ? " [PINNED]" : "", px, py,
             mode_name(wb->mode));
    snprintf(lbl_right, sizeof lbl_right, "LIVE RENDER%s | %s | cover:%.64s", is_ref ? "" : " [PINNED]",
             gw_driver(wb->view), active_cover_name(wb));
    draw_text(sbs, sbs_w, sbs_h, 12, (bar_h - 7 * scale) / 2, scale, is_ref ? gold : cyan, lbl_left);
    draw_text(sbs, sbs_w, sbs_h, wb->render_w + div_w + 12, (bar_h - 7 * scale) / 2, scale, is_ref ? cyan : gold,
              lbl_right);

    snprintf(path, sizeof path, "%s/side-by-side.png", pin_dir);
    bool ok_sbs = save_png_rgba(path, sbs_w, sbs_h, sbs);
    free(sbs);
    if (!ok_sbs) {
        return false;
    }

    /* 4. pin.json */
    snprintf(path, sizeof path, "%s/pin.json", pin_dir);
    FILE *fp = fopen(path, "w");
    if (!fp) {
        fprintf(stderr, "Cannot open %s for writing: %s\n", path, strerror(errno));
        return false;
    }
    fprintf(fp, "{\n");
    fprintf(fp, "  \"mode\": ");
    json_write_escaped(fp, mode_name(wb->mode));
    fprintf(fp, ",\n  \"cover\": ");
    json_write_escaped(fp, active_cover_name(wb));
    fprintf(fp, ",\n  \"pinned_side\": \"%s\",\n", is_ref ? "ref" : "live");
    fprintf(fp, "  \"pixel\": { \"x\": %d, \"y\": %d },\n", px, py);
    fprintf(fp, "  \"normalized\": { \"nx\": %.6f, \"ny\": %.6f },\n", nx, ny);
    fprintf(fp, "  \"size\": { \"w\": %d, \"h\": %d },\n", wb->render_w, wb->render_h);
    fprintf(fp, "  \"driver\": ");
    json_write_escaped(fp, gw_driver(wb->view));
    fprintf(fp, ",\n  \"optical_tuning\": {\n");
    fprintf(fp, "    \"caustic_gain\": %.3f,\n", (double)wb->tuning.caustic_gain);
    fprintf(fp, "    \"caustic_sharpness\": %.3f,\n", (double)wb->tuning.caustic_sharpness);
    fprintf(fp, "    \"water_amp\": %.3f,\n", (double)wb->tuning.water_amp);
    fprintf(fp, "    \"obsidian_contrast\": %.3f,\n", (double)wb->tuning.obsidian_contrast);
    fprintf(fp, "    \"env_exposure\": %.3f,\n", (double)wb->tuning.env_exposure);
    fprintf(fp, "    \"taper_override\": %.3f\n", (double)wb->tuning.taper_override);
    fprintf(fp, "  },\n");
    fprintf(fp, "  \"timings\": {\n");
    fprintf(fp, "    \"draws\": %" PRIu64 ",\n", wb->timings.draws);
    fprintf(fp, "    \"aot_bakes\": %" PRIu64 ",\n", wb->timings.aot_bakes);
    fprintf(fp, "    \"art_bakes\": %" PRIu64 ",\n", wb->timings.art_bakes);
    fprintf(fp, "    \"caustic_passes\": %" PRIu64 ",\n", wb->timings.caustic_passes);
    fprintf(fp, "    \"last_aot_bake_ms\": %.3f,\n", wb->timings.last_aot_bake_ms);
    fprintf(fp, "    \"last_art_bake_ms\": %.3f,\n", wb->timings.last_art_bake_ms);
    fprintf(fp, "    \"last_caustic_ms\": %.3f,\n", wb->timings.last_caustic_ms);
    fprintf(fp, "    \"last_draw_ms\": %.3f\n", wb->timings.last_draw_ms);
    fprintf(fp, "  },\n");
    fprintf(fp, "  \"note\": ");
    json_write_escaped(fp, note ? note : "");
    fprintf(fp, "\n}\n");
    bool ok_json = ferror(fp) == 0;
    if (fclose(fp) != 0) {
        ok_json = false;
    }
    if (!ok_json) {
        fprintf(stderr, "Failed writing %s.\n", path);
        return false;
    }

    fprintf(stderr, "Saved pin: %s\n", pin_dir);
    if (out_dir && out_dir_cap > 0) {
        snprintf(out_dir, out_dir_cap, "%s", pin_dir);
    }
    return true;
}

/* ------------------------------------------------------------------------- */
/* Optical parameter adjustment helper                                       */
/* ------------------------------------------------------------------------- */
static void adjust_optical_param(workbench *wb, int delta_steps) {
    int idx = wb->opt_selected;
    if (idx < 0 || idx >= OPT_PARAM_COUNT) {
        return;
    }
    const optical_param_spec *spec = &OPT_SPECS[idx];
    float *slot = tuning_slot_ptr(&wb->tuning, idx);
    const float step = 0.05f;

    if (spec->has_auto) {
        if (*slot < 0.0f) {
            if (delta_steps > 0) {
                *slot = 0.0f;
            }
        } else {
            float next = *slot + (float)delta_steps * step;
            if (next < -0.001f) {
                *slot = -1.0f;
            } else {
                *slot = clamp_f(roundf(next * 20.0f) / 20.0f, spec->min_val, spec->max_val);
            }
        }
    } else {
        float next = *slot + (float)delta_steps * step;
        *slot = clamp_f(roundf(next * 20.0f) / 20.0f, spec->min_val, spec->max_val);
    }
    gw_set_optical_tuning(wb->view, &wb->tuning);
}

/* ------------------------------------------------------------------------- */
/* Interactive window loop                                                   */
/* ------------------------------------------------------------------------- */
static bool try_scrub_waveform(workbench *wb, const display_layout *dl, double mx, double my, bool start_only) {
    if (dl->cmp != CMP_LIVE) {
        return false;
    }
    if (start_only) {
        if (mx < (double)dl->rect_live.x || mx > (double)(dl->rect_live.x + dl->rect_live.w) ||
            my < (double)dl->rect_live.y || my > (double)(dl->rect_live.y + dl->rect_live.h)) {
            return false;
        }
    }
    double nx, ny;
    int px, py;
    bool is_ref;
    unproject_canvas_to_scene(dl, wb->wipe_t, wb->render_w, wb->render_h, mx, my, &nx, &ny, &px, &py, &is_ref);
    (void)is_ref;

    const gw_layout *l = gw_controls(wb->view);
    float band_x0 = (l && l->track.w > 4.0f) ? l->track.x : (l && l->wave.w > 4.0f ? l->wave.x : 0.0f);
    float band_x1 = (l && l->track.w > 4.0f) ? (l->track.x + l->track.w)
                                             : (l && l->wave.w > 4.0f ? (l->wave.x + l->wave.w) : (float)wb->render_w);
    float band_y0 = l ? fminf(l->wave.y, l->track.y) - 20.0f : 0.0f;
    float band_y1 = l ? fmaxf(l->wave.y + l->wave.h, l->track.y + l->track.h) + 20.0f : (float)wb->render_h;

    if (start_only) {
        if ((float)px < band_x0 - 16.0f || (float)px > band_x1 + 16.0f || (float)py < band_y0 || (float)py > band_y1) {
            return false;
        }
    }
    double span = (double)(band_x1 - band_x0);
    double pos = span > 1.0 ? clamp_d(((double)px - (double)band_x0) / span, 0.0, 1.0) : nx;
    wb->position = pos;
    wb->frame.elapsed = pos * wb->frame.duration;
    wb->seek_gen++;
    return true;
}

static bool run_interactive(workbench *wb) {
    int init_w = wb->mode == MODE_DOCK ? 1520 : wb->render_w;
    int init_h = wb->mode == MODE_DOCK ? 520 : wb->render_h;
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    SDL_Window *win = SDL_CreateWindow("Ushpar · Reference Compare Workbench", init_w, init_h, flags);
    if (!win) {
        fprintf(stderr, "Window creation failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_Renderer *renderer = SDL_CreateRenderer(win, NULL);
    if (!renderer) {
        fprintf(stderr, "Renderer creation failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(win);
        return false;
    }
    (void)SDL_SetRenderVSync(renderer, 1);

    SDL_Texture *tex = NULL;
    uint8_t *canvas = NULL;
    int tex_w = 0;
    int tex_h = 0;

    bool running = true;
    bool ok = true;
    bool dragging_wipe = false;
    bool scrubbing = false;
    double mouse_x = (double)init_w * 0.5;
    double mouse_y = (double)init_h * 0.5;

    Uint64 prev_ns = SDL_GetTicksNS();
    wb->fps_ema = 60.0;

    /* Initial frame so layout controls are valid before first mouse click. */
    if (!render_live_frame(wb, true)) {
        ok = false;
        running = false;
    }

    while (running) {
        int cw = 0, ch = 0;
        if (!SDL_GetCurrentRenderOutputSize(renderer, &cw, &ch) || cw <= 0 || ch <= 0) {
            cw = init_w;
            ch = init_h;
        }
        int log_w = 0, log_h = 0;
        SDL_GetWindowSize(win, &log_w, &log_h);
        double sx = log_w > 0 ? (double)cw / (double)log_w : 1.0;
        double sy = log_h > 0 ? (double)ch / (double)log_h : 1.0;

        display_layout dl = compute_display_layout(cw, ch, wb->render_w, wb->render_h, wb->mode, wb->cmp, wb->wipe_t);

        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                running = false;
                break;
            }
            if (e.type == SDL_EVENT_MOUSE_MOTION) {
                mouse_x = (double)e.motion.x * sx;
                mouse_y = (double)e.motion.y * sy;
                if (dragging_wipe && wb->cmp == CMP_WIPE && dl.rect_live.w > 0) {
                    wb->wipe_t = (float)clamp_d((mouse_x - (double)dl.rect_live.x) / (double)dl.rect_live.w, 0.0, 1.0);
                    dl.wipe_px = dl.rect_live.x + (int)lround((double)wb->wipe_t * (double)dl.rect_live.w);
                } else if (scrubbing) {
                    (void)try_scrub_waveform(wb, &dl, mouse_x, mouse_y, false);
                }
            } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                mouse_x = (double)e.button.x * sx;
                mouse_y = (double)e.button.y * sy;
                if (wb->cmp == CMP_WIPE && e.button.button == SDL_BUTTON_LEFT && dl.rect_live.w > 0) {
                    dragging_wipe = true;
                    wb->wipe_t = (float)clamp_d((mouse_x - (double)dl.rect_live.x) / (double)dl.rect_live.w, 0.0, 1.0);
                    dl.wipe_px = dl.rect_live.x + (int)lround((double)wb->wipe_t * (double)dl.rect_live.w);
                } else if ((e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT) &&
                           wb->cmp == CMP_LIVE) {
                    if (try_scrub_waveform(wb, &dl, mouse_x, mouse_y, true)) {
                        scrubbing = true;
                    }
                }
            } else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
                dragging_wipe = false;
                scrubbing = false;
            } else if (e.type == SDL_EVENT_KEY_DOWN) {
                SDL_Keycode key = e.key.key;
                bool shift = (e.key.mod & SDL_KMOD_SHIFT) != 0;
                if (key == SDLK_ESCAPE || key == SDLK_Q) {
                    running = false;
                } else if (key == SDLK_1 && !e.key.repeat) {
                    if (!apply_mode_preset(wb, MODE_LISTEN)) {
                        ok = false;
                        running = false;
                    }
                } else if (key == SDLK_2 && !e.key.repeat) {
                    if (!apply_mode_preset(wb, MODE_FOCUS)) {
                        ok = false;
                        running = false;
                    }
                } else if (key == SDLK_3 && !e.key.repeat) {
                    if (!apply_mode_preset(wb, MODE_DOCK)) {
                        ok = false;
                        running = false;
                    }
                } else if (key == SDLK_C && !e.key.repeat) {
                    int total = COVER_PRESET_COUNT + (wb->has_custom_cover ? 1 : 0);
                    wb->active_cover_idx = (wb->active_cover_idx + 1) % total;
                    rebuild_frame_for_cover(wb, true);
                } else if (key == SDLK_TAB && !e.key.repeat) {
                    wb->cmp = (wb->cmp == CMP_REF) ? CMP_LIVE : CMP_REF;
                } else if (key == SDLK_W && !e.key.repeat) {
                    wb->cmp = (compare_mode)((wb->cmp + 1) % CMP_COUNT);
                } else if (key == SDLK_A) {
                    if (wb->cmp == CMP_WIPE) {
                        wb->wipe_t = clamp_f(wb->wipe_t - (shift ? 0.005f : 0.025f), 0.0f, 1.0f);
                    }
                } else if (key == SDLK_D) {
                    if (wb->cmp == CMP_WIPE) {
                        wb->wipe_t = clamp_f(wb->wipe_t + (shift ? 0.005f : 0.025f), 0.0f, 1.0f);
                    }
                } else if (key == SDLK_SPACE && !e.key.repeat) {
                    wb->paused = !wb->paused;
                } else if ((key == SDLK_F12 || key == SDLK_H) && !e.key.repeat) {
                    wb->hud_visible = !wb->hud_visible;
                } else if (key == SDLK_UP) {
                    wb->opt_selected = (wb->opt_selected + OPT_PARAM_COUNT - 1) % OPT_PARAM_COUNT;
                } else if (key == SDLK_DOWN) {
                    wb->opt_selected = (wb->opt_selected + 1) % OPT_PARAM_COUNT;
                } else if (key == SDLK_LEFT || key == SDLK_LEFTBRACKET) {
                    adjust_optical_param(wb, -1);
                } else if (key == SDLK_RIGHT || key == SDLK_RIGHTBRACKET) {
                    adjust_optical_param(wb, 1);
                } else if (key == SDLK_0 && !e.key.repeat) {
                    wb->tuning = default_optical_tuning();
                    gw_set_optical_tuning(wb->view, &wb->tuning);
                } else if (key == SDLK_F9 && !e.key.repeat) {
                    float raw_mx = 0.0f, raw_my = 0.0f;
                    SDL_GetMouseState(&raw_mx, &raw_my);
                    mouse_x = (double)raw_mx * sx;
                    mouse_y = (double)raw_my * sy;
                    double nx, ny;
                    int px, py;
                    bool is_ref;
                    unproject_canvas_to_scene(&dl, wb->wipe_t, wb->render_w, wb->render_h, mouse_x, mouse_y, &nx, &ny,
                                              &px, &py, &is_ref);
                    char saved_dir[1024];
                    if (save_pin_bundle(wb, px, py, nx, ny, is_ref, "", saved_dir, sizeof saved_dir)) {
                        wb->pin_flash_active = true;
                        wb->pin_flash_nx = nx;
                        wb->pin_flash_ny = ny;
                        wb->pin_flash_is_ref = is_ref;
                        wb->pin_flash_until_ns = SDL_GetTicksNS() + 1600000000ULL;
                        snprintf(wb->pin_flash_msg, sizeof wb->pin_flash_msg, "PIN SAVED (%s %d,%d): %.64s",
                                 is_ref ? "REF" : "LIVE", px, py, path_basename(saved_dir));
                    }
                }
            }
        }
        if (!running) {
            break;
        }

        Uint64 now_ns = SDL_GetTicksNS();
        double dt = (double)(now_ns - prev_ns) * 1.0e-9;
        prev_ns = now_ns;
        if (dt > 0.0005 && dt < 1.0) {
            wb->fps_ema = wb->fps_ema * 0.90 + (1.0 / dt) * 0.10;
        }
        if (dt > 0.1) {
            dt = 0.1;
        }
        if (!wb->paused) {
            wb->sim_time += dt;
            if (!scrubbing && wb->frame.duration > 0.0) {
                wb->position = fmod(wb->position + dt / wb->frame.duration, 1.0);
            }
        }

        if (!render_live_frame(wb, false)) {
            ok = false;
            break;
        }

        if (cw != tex_w || ch != tex_h || !tex || !canvas) {
            if (tex) {
                SDL_DestroyTexture(tex);
            }
            tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, cw, ch);
            uint8_t *new_canvas = realloc(canvas, (size_t)cw * (size_t)ch * 4u);
            if (!tex || !new_canvas) {
                fprintf(stderr, "Display texture allocation failed: %s\n", SDL_GetError());
                free(new_canvas);
                canvas = NULL;
                ok = false;
                break;
            }
            canvas = new_canvas;
            tex_w = cw;
            tex_h = ch;
        }

        dl = compute_display_layout(cw, ch, wb->render_w, wb->render_h, wb->mode, wb->cmp, wb->wipe_t);
        composite_interactive(wb, canvas, cw, ch, &dl);

        if (!SDL_UpdateTexture(tex, NULL, canvas, cw * 4) || !SDL_RenderTexture(renderer, tex, NULL, NULL) ||
            !SDL_RenderPresent(renderer)) {
            fprintf(stderr, "Window presentation failed: %s\n", SDL_GetError());
            ok = false;
            break;
        }
    }

    free(canvas);
    if (tex) {
        SDL_DestroyTexture(tex);
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(win);
    return ok;
}

/* ------------------------------------------------------------------------- */
/* CLI parsing and usage                                                     */
/* ------------------------------------------------------------------------- */
static void usage(FILE *out, const char *prog) {
    fprintf(out,
            "Usage: %s [options]\n"
            "  --mode listen|focus|dock      Scene preset (default: listen)\n"
            "  --cover NAME|PATH.png         Cover fixture (undertow, new-radicals, slow-burn,\n"
            "                                blue-current, phase-shift, first-light, wild-iris,\n"
            "                                or path to a custom PNG)\n"
            "  --ref PATH.png                Reference PNG for comparison (or set USHPAR_REF_DIR)\n"
            "  --size WxH                    Override render size (default: 1672x941, dock: 900x120)\n"
            "  --time SEC                    Simulation time in seconds (default: 2.4)\n"
            "  --position 0..1               Playback position (default: 98/272 = 0.3603)\n"
            "  --paused                      Start paused/frozen\n"
            "  --cpu                         Force CPU software renderer\n"
            "  --reduced                     Enable reduced motion\n"
            "  --shot OUT.png                Headless live render output PNG\n"
            "  --compare-out OUT.png         Headless labeled Reference vs Live comparison PNG\n"
            "  --pin-at X,Y                  Headless spatial pin at scene pixel X,Y\n"
            "  --pin-side live|ref           Pinned side for --pin-at (default: live)\n"
            "  --note TEXT                   Optional annotation note for --pin-at\n"
            "  --help                        Show this help message\n"
            "\n"
            "Interactive keys:\n"
            "  1/2/3         Switch scene preset (listen / focus / dock)\n"
            "  C             Cycle cover fixtures\n"
            "  Tab           Instant flip between Live and Reference\n"
            "  W             Cycle Live -> Ref -> Wipe -> Onion-Skin -> Side-by-Side\n"
            "  A/D or drag   Move Wipe divider (click-drag waveform in Live mode scrubs)\n"
            "  Space         Toggle pause/freeze\n"
            "  F9            Save dual-side spatial pin bundle at cursor\n"
            "  F12 / H       Toggle optical controls + timing HUD\n"
            "  Up/Down       Select optical tuning parameter\n"
            "  [/] or L/R    Adjust selected optical parameter by 0.05 (0 resets all)\n"
            "  Esc / Q       Quit\n",
            prog);
}

static bool parse_int_sep(const char *s, int min, int max, char sep, int *out) {
    if (!s || (*s != '-' && (*s < '0' || *s > '9'))) {
        return false;
    }
    errno = 0;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != sep || v < min || v > max) {
        return false;
    }
    *out = (int)v;
    return true;
}

static bool parse_double_range(const char *s, double min, double max, double *out) {
    if (!s || !*s) {
        return false;
    }
    errno = 0;
    char *end = NULL;
    double v = strtod(s, &end);
    if (errno != 0 || end == s || *end != '\0' || !isfinite(v) || v < min || v > max) {
        return false;
    }
    *out = v;
    return true;
}

static bool parse_args(int argc, char **argv, options *o) {
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "--mode") == 0 && i + 1 < argc) {
            const char *v = argv[++i];
            if (strcmp(v, "listen") == 0) {
                o->mode = MODE_LISTEN;
            } else if (strcmp(v, "focus") == 0) {
                o->mode = MODE_FOCUS;
            } else if (strcmp(v, "dock") == 0) {
                o->mode = MODE_DOCK;
            } else {
                fprintf(stderr, "Unknown --mode '%s' (expected listen|focus|dock).\n", v);
                return false;
            }
        } else if (strcmp(arg, "--cover") == 0 && i + 1 < argc) {
            o->cover_arg = argv[++i];
        } else if (strcmp(arg, "--ref") == 0 && i + 1 < argc) {
            o->ref_override = argv[++i];
        } else if (strcmp(arg, "--size") == 0 && i + 1 < argc) {
            const char *v = argv[++i];
            const char *sep = strchr(v, 'x');
            if (!sep || !parse_int_sep(v, 64, 8192, 'x', &o->w) || !parse_int_sep(sep + 1, 64, 8192, '\0', &o->h)) {
                fprintf(stderr, "Invalid --size '%s' (expected WxH).\n", v);
                return false;
            }
            o->has_size = true;
        } else if (strcmp(arg, "--time") == 0 && i + 1 < argc) {
            if (!parse_double_range(argv[++i], -1e9, 1e9, &o->time_sec)) {
                fprintf(stderr, "Invalid --time value.\n");
                return false;
            }
        } else if (strcmp(arg, "--position") == 0 && i + 1 < argc) {
            if (!parse_double_range(argv[++i], 0.0, 1.0, &o->position)) {
                fprintf(stderr, "Invalid --position value (expected 0..1).\n");
                return false;
            }
        } else if (strcmp(arg, "--paused") == 0) {
            o->paused = true;
        } else if (strcmp(arg, "--cpu") == 0) {
            o->cpu = true;
        } else if (strcmp(arg, "--reduced") == 0) {
            o->reduced = true;
        } else if (strcmp(arg, "--shot") == 0 && i + 1 < argc) {
            o->shot_out = argv[++i];
        } else if (strcmp(arg, "--compare-out") == 0 && i + 1 < argc) {
            o->compare_out = argv[++i];
        } else if (strcmp(arg, "--pin-at") == 0 && i + 1 < argc) {
            const char *v = argv[++i];
            const char *sep = strchr(v, ',');
            if (!sep || !parse_int_sep(v, 0, 16384, ',', &o->pin_x) ||
                !parse_int_sep(sep + 1, 0, 16384, '\0', &o->pin_y)) {
                fprintf(stderr, "Invalid --pin-at '%s' (expected X,Y).\n", v);
                return false;
            }
            o->has_pin = true;
        } else if (strcmp(arg, "--pin-side") == 0 && i + 1 < argc) {
            const char *v = argv[++i];
            if (strcmp(v, "live") == 0) {
                o->pin_is_ref = false;
            } else if (strcmp(v, "ref") == 0) {
                o->pin_is_ref = true;
            } else {
                fprintf(stderr, "Invalid --pin-side '%s' (expected live|ref).\n", v);
                return false;
            }
        } else if (strcmp(arg, "--note") == 0 && i + 1 < argc) {
            o->pin_note = argv[++i];
        } else {
            fprintf(stderr, "Unknown or incomplete argument: %s\n", arg);
            return false;
        }
    }
    return true;
}

static void cleanup_workbench(workbench *wb) {
    if (wb->view) {
        gw_close(wb->view);
        wb->view = NULL;
    }
    if (wb->scene) {
        gw_scene_close(wb->scene);
        wb->scene = NULL;
    }
    if (wb->gpu_dev) {
        SDL_DestroyGPUDevice(wb->gpu_dev);
        wb->gpu_dev = NULL;
    }
    free(wb->live_rgba);
    free(wb->ref_scaled_rgba);
    free_image(&wb->ref_raw);
    for (int i = 0; i < COVER_PRESET_COUNT; ++i) {
        free_image(&wb->preset_covers[i]);
    }
    free_image(&wb->custom_cover_img);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(stdout, argv[0]);
            return 0;
        }
    }

    workbench wb;
    memset(&wb, 0, sizeof wb);
    wb.opt = (options){
        .mode = MODE_LISTEN,
        .cover_arg = "undertow",
        .time_sec = 2.4,
        .position = 98.0 / 272.0,
    };
    if (!parse_args(argc, argv, &wb.opt)) {
        usage(stderr, argv[0]);
        return 2;
    }

    wb.mode = wb.opt.mode;
    wb.cmp = CMP_LIVE;
    wb.wipe_t = 0.5f;
    wb.paused = wb.opt.paused;
    wb.hud_visible = true;
    wb.tuning = default_optical_tuning();
    wb.position = wb.opt.position;
    wb.sim_time = wb.opt.time_sec;
    resolve_cache_root(wb.cache_root, sizeof wb.cache_root);

    bool headless = (wb.opt.shot_out != NULL || wb.opt.compare_out != NULL || wb.opt.has_pin);
    if (headless) {
        if (!SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE)) {
            fprintf(stderr, "Failed to set offscreen video driver hint: %s\n", SDL_GetError());
            return 1;
        }
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "SDL_Init(SDL_INIT_VIDEO) failed: %s\n", SDL_GetError());
        return 1;
    }

    bool ok = false;
    if (!wb.opt.cpu) {
        wb.gpu_dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
        if (!wb.gpu_dev) {
            fprintf(stderr, "Vulkan GPU device unavailable (%s); falling back to CPU.\n", SDL_GetError());
        }
    }

    wb.scene = gw_scene_open(true);
    if (!wb.scene) {
        fprintf(stderr, "gw_scene_open failed: %s\n", SDL_GetError());
        goto done;
    }
    gw_host host = {.device = wb.gpu_dev};
    wb.view = gw_project(wb.scene, NULL, GW_GLASS, wb.opt.reduced, wb.gpu_dev ? &host : NULL);
    if (!wb.view) {
        fprintf(stderr, "gw_project failed: %s\n", SDL_GetError());
        goto done;
    }

    load_all_preset_covers(&wb);
    int preset_idx = find_cover_preset_by_name(wb.opt.cover_arg);
    if (preset_idx >= 0) {
        wb.active_cover_idx = preset_idx;
    } else {
        wb.has_custom_cover = true;
        wb.active_cover_idx = COVER_PRESET_COUNT;
        snprintf(wb.custom_cover_name, sizeof wb.custom_cover_name, "%s", path_basename(wb.opt.cover_arg));
        make_title_from_path(wb.opt.cover_arg, wb.custom_cover_title, sizeof wb.custom_cover_title);
        if (!load_png_rgba(wb.opt.cover_arg, &wb.custom_cover_img)) {
            fprintf(stderr, "Warning: could not load custom cover '%s'; using procedural fallback.\n",
                    wb.opt.cover_arg);
        }
    }

    rebuild_frame_for_cover(&wb, true);
    if (!apply_mode_preset(&wb, wb.mode)) {
        goto done;
    }

    if (headless) {
        if (!render_live_frame(&wb, true)) {
            goto done;
        }
        double draw_ms = wb.timings.last_draw_ms > 0.0 ? wb.timings.last_draw_ms : wb.host_draw_ms;
        if (wb.opt.shot_out) {
            if (!save_png_rgba(wb.opt.shot_out, wb.render_w, wb.render_h, wb.live_rgba)) {
                goto done;
            }
            printf("shot mode=%s cover=%s driver=%s size=%dx%d draw_ms=%.3f caustic_ms=%.3f art_bake_ms=%.3f "
                   "aot_bake_ms=%.3f draws=%" PRIu64 " caustics=%" PRIu64 " art_bakes=%" PRIu64 " aot_bakes=%" PRIu64
                   " out=%s\n",
                   mode_name(wb.mode), active_cover_name(&wb), gw_driver(wb.view), wb.render_w, wb.render_h, draw_ms,
                   wb.timings.last_caustic_ms, wb.timings.last_art_bake_ms, wb.timings.last_aot_bake_ms,
                   wb.timings.draws, wb.timings.caustic_passes, wb.timings.art_bakes, wb.timings.aot_bakes,
                   wb.opt.shot_out);
        }
        if (wb.opt.compare_out) {
            if (!wb.ref_loaded) {
                fprintf(stderr,
                        "Error: --compare-out requires a reference PNG (pass --ref PATH.png or set USHPAR_REF_DIR).\n");
                goto done;
            }
            double rms = 0.0;
            if (!write_compare_png(&wb, wb.opt.compare_out, &rms)) {
                goto done;
            }
            printf("compare mode=%s cover=%s driver=%s size=%dx%d rms=%.3f draw_ms=%.3f caustic_ms=%.3f "
                   "art_bake_ms=%.3f aot_bake_ms=%.3f draws=%" PRIu64 " caustics=%" PRIu64 " art_bakes=%" PRIu64
                   " aot_bakes=%" PRIu64 " out=%s\n",
                   mode_name(wb.mode), active_cover_name(&wb), gw_driver(wb.view), wb.render_w, wb.render_h, rms,
                   draw_ms, wb.timings.last_caustic_ms, wb.timings.last_art_bake_ms, wb.timings.last_aot_bake_ms,
                   wb.timings.draws, wb.timings.caustic_passes, wb.timings.art_bakes, wb.timings.aot_bakes,
                   wb.opt.compare_out);
        }
        if (wb.opt.has_pin) {
            int px = clamp_i(wb.opt.pin_x, 0, wb.render_w - 1);
            int py = clamp_i(wb.opt.pin_y, 0, wb.render_h - 1);
            double nx = wb.render_w > 0 ? (double)px / (double)wb.render_w : 0.0;
            double ny = wb.render_h > 0 ? (double)py / (double)wb.render_h : 0.0;
            char pin_dir[1024];
            if (!save_pin_bundle(&wb, px, py, nx, ny, wb.opt.pin_is_ref, wb.opt.pin_note, pin_dir, sizeof pin_dir)) {
                goto done;
            }
            printf("pin mode=%s cover=%s driver=%s side=%s pixel=%d,%d norm=%.6f,%.6f dir=%s\n", mode_name(wb.mode),
                   active_cover_name(&wb), gw_driver(wb.view), wb.opt.pin_is_ref ? "ref" : "live", px, py, nx, ny,
                   pin_dir);
        }
        ok = true;
    } else {
        fprintf(stderr, "Ushpar Compare · mode=%s · cover=%s · driver=%s · %dx%d\n", mode_name(wb.mode),
                active_cover_name(&wb), gw_driver(wb.view), wb.render_w, wb.render_h);
        ok = run_interactive(&wb);
    }

done:
    cleanup_workbench(&wb);
    SDL_Quit();
    return ok ? 0 : 1;
}
