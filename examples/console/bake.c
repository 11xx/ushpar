#include "desk.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ushpar/bake.h>
#include <ushpar/compiler.h>
#include <ushpar/registry.h>

enum { DESK_SIG_WIDTH_PX, DESK_SIG_NARROW, DESK_SIG_INPUT_MUTED, DESK_SIG_OUTPUT_MUTED, DESK_SIG_COUNT };

#define DESK_LAYOUT_SIGNALS ((UINT64_C(1) << DESK_SIG_WIDTH_PX) | (UINT64_C(1) << DESK_SIG_NARROW))
#define DESK_MUTE_SIGNALS ((UINT64_C(1) << DESK_SIG_INPUT_MUTED) | (UINT64_C(1) << DESK_SIG_OUTPUT_MUTED))
#define DESK_PX_FIELD(key, lo)                                                                                         \
    {                                                                                                                  \
        .name = (key),                                                                                                 \
        .unit = "px",                                                                                                  \
        .initial = {.type = USP_EXPR_SCALAR},                                                                          \
        .minimum = (lo),                                                                                               \
        .maximum = DESK_MAX_EXTENT,                                                                                    \
        .permitted_signals = DESK_LAYOUT_SIGNALS,                                                                      \
        .presence = USP_REQUIRED,                                                                                      \
        .form = USP_EXPRESSION_ONLY,                                                                                   \
    }

static const usp_signal desk_schema[] = {
    [DESK_SIG_WIDTH_PX] = {.name = "width_px", .type = USP_EXPR_SCALAR},
    [DESK_SIG_NARROW] = {.name = "narrow", .type = USP_EXPR_BOOL},
    [DESK_SIG_INPUT_MUTED] = {.name = "input_muted", .type = USP_EXPR_BOOL},
    [DESK_SIG_OUTPUT_MUTED] = {.name = "output_muted", .type = USP_EXPR_BOOL},
};
static_assert(sizeof desk_schema / sizeof *desk_schema == DESK_SIG_COUNT, "desk_schema length");

static const usp_field slider_fields[] = {
    DESK_PX_FIELD("x", 0),
    DESK_PX_FIELD("y", 0),
    DESK_PX_FIELD("width", 1),
    DESK_PX_FIELD("height", 1),
    {
        .name = "tint",
        .initial = {.type = USP_EXPR_RGB, .rgb = {1, 1, 1}},
        .presence = USP_DEFAULT,
        .form = USP_EXPRESSION_ONLY,
    },
    {
        .name = "enabled",
        .initial = {.type = USP_EXPR_BOOL, .boolean = true},
        .permitted_signals = DESK_MUTE_SIGNALS,
        .presence = USP_REQUIRED,
        .form = USP_EXPRESSION_ONLY,
    },
};

static const usp_action_spec slider_actions[] = {
    {.name = "set_level", .has_argument = true, .argument = USP_EXPR_SCALAR},
};

static const usp_contract slider_contract = {
    .kind = "slider",
    .version = 1,
    .role = "slider",
    .fields = slider_fields,
    .field_count = sizeof slider_fields / sizeof *slider_fields,
    .signal_specs = desk_schema,
    .signal_count = DESK_SIG_COUNT,
    .actions = slider_actions,
    .action_count = sizeof slider_actions / sizeof *slider_actions,
};

static const usp_provider desk_provider = {.owner = "desk", .contract = &slider_contract};

static bool validate_sliders(const usp_program *p, const usp_map *map, usp_error *error) {
    static const char *const sites[] = {"gain", "volume"};
    usp_registry registry = {0};
    if (!usp_registry_freeze(&registry, &desk_provider, 1, NULL, 0, error)) {
        return false;
    }
    for (size_t i = 0; i < sizeof sites / sizeof *sites; ++i) {
        int site = usp_find_site(p, sites[i]);
        if (site < 0) {
            error->where = (usp_span){0};
            snprintf(error->message, sizeof error->message, "Missing slider site %s", sites[i]);
            return false;
        }
        usp_instance instance = {0};
        if (!usp_registry_bind(&registry, "desk", 1, p, map, (size_t)site, &instance, error)) {
            return false;
        }
    }
    return true;
}

static bool validate(const usp_program *p, const usp_map *map, usp_error *error) {
    if (p->manifest.required_count) {
        fprintf(stderr, "Sound desk does not supply %s\n", p->manifest.required[0]);
        return false;
    }
    if (strcmp(p->manifest.surface, "console") || p->site_count != 11) {
        fputs("Sound desk requires a console document with 11 sites\n", stderr);
        return false;
    }
    if (!validate_sliders(p, map, error)) {
        if (error->where.line) {
            fprintf(stderr, "Sound desk: %u:%u %s\n", error->where.line, error->where.column, error->message);
        } else {
            fprintf(stderr, "Sound desk: %s\n", error->message);
        }
        return false;
    }
    usp_surface *s = usp_surface_open(DESK_CAPACITY);
    desk_state state = desk_defaults();
    bool ok = s && desk_layout(s, p, &state, DESK_BREAKPOINT, DESK_MIN_HEIGHT) &&
              desk_layout(s, p, &state, DESK_MIN_WIDTH, DESK_MIN_HEIGHT);
    state.channel = 1;
    ok = ok && desk_layout(s, p, &state, DESK_MIN_WIDTH, DESK_MIN_HEIGHT);
    usp_surface_close(s);
    if (!ok) {
        fputs("Sound desk layout failed. Check site names, kinds and binding types and bounds.\n", stderr);
    }
    return ok;
}

int main(void) {
    usp_program *p = malloc(sizeof *p);
    usp_map *map = malloc(sizeof *map);
    char *text = malloc(USP_PACKAGE_SOURCE_MAX + 1);
    usp_error error = {0};
    size_t size = text ? fread(text, 1, USP_PACKAGE_SOURCE_MAX + 1, stdin) : 0;
    bool ok = false;
    if (!p || !map || !size || ferror(stdin)) {
        fputs("Cannot read the Sound desk design\n", stderr);
    } else if (!usp_compile(text, size, desk_schema, DESK_SIG_COUNT, p, map, &error)) {
        fprintf(stderr, "Sound desk: %u:%u %s\n", error.where.line, error.where.column, error.message);
    } else if (validate(p, map, &error)) {
        ok = usp_bake_c(stdout, p, "desk_load") && !fflush(stdout);
        if (!ok) {
            fputs("Cannot emit the Sound desk program\n", stderr);
        }
    }
    free(p);
    free(map);
    free(text);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
