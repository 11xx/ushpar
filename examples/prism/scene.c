#include "prism.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SLEEVE_V2_IMPLEMENTATION
#include "sleeve_v2.h"

const sleeve prism_titles[PRISM_COUNT] = {
    {"Still Water", "Sora Imai", SLEEVE_V2_SUNSET},
    {"Quiet Signs", "Alma Ellis", SLEEVE_V2_NOCTURNE},
    {"Offset", "Forma", SLEEVE_V2_PRINT},
    {"Inflorescence", "Lena Vale", SLEEVE_V2_BLOOM},
    {"Through the Pass", "Elin Moss", SLEEVE_V2_ALPINE},
    {"Obsidian", "Isola", SLEEVE_V2_SURF},
};

static bool contract(prism *a) {
    static const usp_field fields[] = {
        {.name = "angle", .unit = "radians", .maximum = .8, .presence = USP_REQUIRED, .form = USP_LITERAL_ONLY},
        {.name = "depth",
         .unit = "ratio",
         .minimum = .35,
         .maximum = .7,
         .presence = USP_REQUIRED,
         .form = USP_LITERAL_ONLY},
        {.name = "spread",
         .unit = "ratio",
         .minimum = .38,
         .maximum = .56,
         .presence = USP_REQUIRED,
         .form = USP_LITERAL_ONLY},
    };
    static const usp_action_spec select[] = {{.name = "select"}};
    static const usp_action_spec adjust[] = {{.name = "light", .has_argument = true, .argument = USP_EXPR_SCALAR}};
    static const usp_contract cover = {.kind = "option",
                                       .role = "album",
                                       .version = 1,
                                       .fields = fields,
                                       .field_count = 3,
                                       .actions = select,
                                       .action_count = 1};
    static const usp_contract lamp = {
        .kind = "slider", .role = "light", .version = 1, .actions = adjust, .action_count = 1};
    static const usp_provider providers[] = {{.owner = "gallery", .contract = &cover},
                                             {.owner = "gallery", .contract = &lamp}};
    usp_registry r = {0};
    usp_program *p = &a->program;
    prism_load(p);
    usp_expr_value yaw, depth, spread;
    if (!usp_registry_freeze(&r, providers, 2, NULL, 0, NULL) ||
        !usp_registry_bind(&r, "gallery", 1, p, NULL, (size_t)usp_find_site(p, "album"), &a->album, NULL) ||
        !usp_registry_bind(&r, "gallery", 1, p, NULL, (size_t)usp_find_site(p, "lamp"), &a->lamp, NULL) ||
        !usp_evaluation_update(&a->eval, p, NULL, NULL, NULL) || !usp_instance_read(&a->album, 0, &a->eval, &yaw) ||
        !usp_instance_read(&a->album, 1, &a->eval, &depth) || !usp_instance_read(&a->album, 2, &a->eval, &spread)) {
        return false;
    }
    a->yaw = yaw.scalar;
    a->depth = depth.scalar;
    a->spread = spread.scalar;
    return true;
}

bool prism_open(prism *a) {
    static const umber_face fonts[] = {
        {.path = NOTO_DIR "/NotoSans-Regular.ttf", .weight = 400, .family = 0},
        {.path = NOTO_DIR "/NotoSans-SemiBold.ttf", .weight = 600, .family = 0},
        {.path = NOTO_DIR "/NotoSerifDisplay-Regular.ttf", .weight = 400, .family = 14},
    };
    char why[192] = {0};
    if (!contract(a)) {
        return false;
    }
    a->type = umber_cpu_open(fonts, 3, why, sizeof why);
    a->surface = usp_surface_open(2 * PRISM_COUNT + 3);
    if (!a->type || !a->surface) {
        fprintf(stderr, "Prism setup failed. %s\n", why);
        return false;
    }
    umber_cpu_set_text_quarter(a->type, true);
    for (int i = 0; i < PRISM_COUNT; i++) {
        sleeve_v2_cover cover;
        if (sleeve_v2_generate(0, prism_titles[i].family, &cover) ||
            sleeve_v2_render(&cover, PRISM_SIZE, PRISM_SIZE, a->art[i], PRISM_SIZE * 4)) {
            return false;
        }
    }
    a->level = .27;
    usp_spring_reset(&a->cursor, 0);
    usp_spring_reset(&a->zoom, 0);
    return true;
}

void prism_close(prism *a) {
    if (a->type) {
        umber_cpu_close(a->type);
    }
    usp_surface_close(a->surface);
    free(a->screen);
}

int prism_index(double cursor) {
    int index = (int)fmod(round(cursor), PRISM_COUNT);
    return index < 0 ? index + PRISM_COUNT : index;
}

static bool place(prism *a, const char *site, usp_role role, int id, const char *name, usp_rect rect) {
    usp_control control = {
        .site = site,
        .role = role,
        .action = (uint32_t)id,
        .occurrence = (uint64_t)id,
        .label = name,
        .length = strlen(name),
        .selected = role == USP_OPTION && (id >= PRISM_DOT ? id - PRISM_DOT : id - 1) == prism_index(a->cursor.target),
    };
    if (role == USP_SLIDER) {
        control.value = (int)round(a->level * 100);
        control.maximum = 100;
    }
    return usp_surface_place(a->surface, control, rect, rect);
}

static bool card(prism *a, prism_frame *f, int index, double d) {
    double side = f->size, amount = fabs(d), yaw = a->yaw * tanh(1.45 * d);
    double roll = -.028 * cos(2 * d) + .061 * tanh(d);
    double pitch = -.035;
    double zoom = a->zoom.value;
    roll *= 1 - zoom;
    double height = side * .5 * cos(pitch) * (fabs(sin(roll)) + fabs(cos(roll)));
    double z = -side * amount * a->depth;
    double edge = fmax(0, amount - 1.9);
    double dx = (a->spread * d + .35 * tanh(1.6 * d)) * side + copysign(edge * edge * f->width * .42, d);
    double gap = .013 * side;
    usp_pose pose = {
        .center = {dx * (1 - z / f->scene.eye.z), -height - gap, z},
        .yaw = yaw,
        .pitch = pitch,
        .roll = roll,
        .scale = 1,
    };
    size_t slot = f->scene.count;
    if (!usp_projection_push(&f->scene, pose, NULL) ||
        !usp_projection_add(&f->scene, (uint64_t)index + 1, side, side) || !usp_projection_pop(&f->scene)) {
        return false;
    }
    const usp_face *face = &f->scene.faces[slot];
    const prism_light *rig = &f->light;
    usp_illumination *l = &f->lamps[slot];
    if (!usp_face_light(face, (usp_vec3){rig->x, rig->y, rig->z}, f->floor_y, l)) {
        return false;
    }
    f->cards[index] = (prism_card){
        .print = a->art[index],
        .side = PRISM_SIZE,
        .pixel = (float)((1 - z / f->scene.eye.z) / side),
        .light = {(float)l->key.x, (float)l->key.y, (float)l->key.z},
        .eye = {(float)l->eye.x, (float)l->eye.y, (float)l->eye.z},
        .hover = a->held == index + 1 ? 1 : (a->hover == index + 1 ? .58f : 0),
    };
    return !face->focus.count || place(a, "album", USP_OPTION, index + 1, prism_titles[index].album, face->bounds);
}

static bool layout(prism *a, prism_frame *f, int w, int h) {
    double z = a->zoom.value, unit = fmin(w / 980., h / 800.);
    double label = fmin(h / 660., w / 480.);
    unit = fmax(unit, fmin(.84, label));
    double side = fmin(w * (.69 + .19 * z), h * (.485 + .13 * z));
    double y = h * .425 + .5 * side;
    f->size = side;
    f->floor_y = y;
    f->unit = unit;
    f->width = w;
    f->height = h;
    f->light = (prism_light){(float)(a->level * 1.8 - .9), -.72f, .56f, {1, .55f, .25f}, {.22f, .80f, 1}};
    double dx = fmin(.365 * w, 300 * unit), mid = fmin(.82 * h + .024 * h * z, y + .216 * side + 62 * unit);
    f->prev = (usp_rect){.5 * w - dx - 28 * unit, mid - 28 * unit, 56 * unit, 56 * unit};
    f->next = (usp_rect){.5 * w + dx - 28 * unit, mid - 28 * unit, 56 * unit, 56 * unit};
    f->slider =
        (usp_rect){w - (w < 570 * unit ? 174 : 222) * unit, 26 * unit, (w < 570 * unit ? 128 : 176) * unit, 48 * unit};
    usp_pose shelf = {.center = {.5 * w, y, 0}, .scale = 1};
    if (!usp_surface_begin(a->surface, &a->program, &a->eval.values, w, h) ||
        !usp_projection_begin(&f->scene, (usp_rect){0, 0, w, h}, fmax(w * 1.3, h * 1.7)) ||
        !usp_projection_push(&f->scene, shelf, NULL)) {
        return false;
    }
    int middle = prism_index(a->cursor.value);
    int first = a->cursor.value > round(a->cursor.value) ? -2 : -3;
    for (int i = first; i < first + PRISM_COUNT; i++) {
        double d = i + round(a->cursor.value) - a->cursor.value;
        if (!card(a, f, (middle + i + PRISM_COUNT) % PRISM_COUNT, d)) {
            return false;
        }
    }
    for (int i = 0; i < PRISM_COUNT; i++) {
        f->points[i] = (usp_rect){w * .5 + (i - 3) * 20 * unit, h - 39 * unit, 20 * unit, 20 * unit};
        if (!place(a, "point", USP_OPTION, PRISM_DOT + i, prism_titles[i].album, f->points[i])) {
            return false;
        }
    }
    return usp_projection_pop(&f->scene) && place(a, "lamp", USP_SLIDER, PRISM_LIGHT, "Light angle", f->slider) &&
           place(a, "previous", USP_BUTTON, PRISM_PREV, "Previous album", f->prev) &&
           place(a, "next", USP_BUTTON, PRISM_NEXT, "Next album", f->next);
}

static bool inside(usp_rect b, double x, double y) {
    return x >= b.x && x < b.x + b.width && y >= b.y && y < b.y + b.height;
}

int prism_pick(const prism_frame *f, double x, double y) {
    if (inside(f->slider, x, y)) {
        return PRISM_LIGHT;
    }
    if (inside(f->prev, x, y)) {
        return PRISM_PREV;
    }
    if (inside(f->next, x, y)) {
        return PRISM_NEXT;
    }
    for (int i = 0; i < PRISM_COUNT; i++) {
        if (inside(f->points[i], x, y)) {
            return PRISM_DOT + i;
        }
    }
    usp_hit3 hit;
    return usp_projection_pick(&f->scene, x, y, &hit) ? (int)hit.id : 0;
}

bool prism_draw(prism *a, prism_frame *f, int w, int h) {
    if (w < 1 || h < 1 || w > 8192 || h > 8192 || (size_t)w * (size_t)h > 20000000) {
        return false;
    }
    size_t bytes = (size_t)w * (size_t)h * 4;
    if (bytes > a->capacity) {
        uint8_t *p = realloc(a->screen, bytes * 2);
        if (!p) {
            return false;
        }
        a->screen = p;
        a->capacity = bytes;
    }
    a->ink = a->screen + bytes;
    if (!layout(a, f, w, h)) {
        return false;
    }
    memset(f->cached, 0, sizeof f->cached);
    prism_paint(a, f);
    return prism_caption(a, f) && usp_surface_commit(a->surface);
}
