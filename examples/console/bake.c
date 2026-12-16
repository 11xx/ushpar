#include "desk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ushpar/compiler.h>
#include <ushpar/bake.h>

static bool validate(const usp_program *p) {
    if (p->manifest.required_count) {
        fprintf(stderr, "Sound desk does not supply %s\n", p->manifest.required[0]);
        return false;
    }
    if (strcmp(p->manifest.surface, "console") || p->site_count != 11) {
        fputs("Sound desk requires a console document with 11 sites\n", stderr);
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
    static const usp_signal schema[] = {
        {.name = "width_px", .type = USP_EXPR_SCALAR},
        {.name = "narrow", .type = USP_EXPR_BOOL},
        {.name = "input_muted", .type = USP_EXPR_BOOL},
        {.name = "output_muted", .type = USP_EXPR_BOOL},
    };
    usp_program *p = malloc(sizeof *p);
    char *text = malloc(USP_PACKAGE_SOURCE_MAX + 1);
    usp_error error = {0};
    size_t size = text ? fread(text, 1, USP_PACKAGE_SOURCE_MAX + 1, stdin) : 0;
    bool ok = false;
    if (!p || !size || ferror(stdin)) {
        fputs("Cannot read the Sound desk design\n", stderr);
    } else if (!usp_compile(text, size, schema, sizeof schema / sizeof *schema, p, NULL, &error)) {
        fprintf(stderr, "Sound desk: %u:%u %s\n", error.where.line, error.where.column, error.message);
    } else if (validate(p)) {
        ok = usp_bake_c(stdout, p, "desk_load") && !fflush(stdout);
        if (!ok) {
            fputs("Cannot emit the Sound desk program\n", stderr);
        }
    }
    free(p);
    free(text);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
