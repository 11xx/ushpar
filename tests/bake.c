#include <ushpar/bake.h>
#ifndef USP_TEST_GENERATED
#include <ushpar/compiler.h>
#endif

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "bake:%d: %s\n", __LINE__, #condition);                                                    \
            exit(EXIT_FAILURE);                                                                                        \
        }                                                                                                              \
    } while (0)
#define TITLE "\303\2517 \"\\9\" \?\?/ %s \360\237\214\224"

static void replay(const usp_program *p) {
    CHECK(p->manifest.version == UINT32_MAX && !strcmp(p->manifest.title, TITLE));
    CHECK(!strcmp(p->manifest.id, "test") && !strcmp(p->manifest.surface, "player"));
    CHECK(!strcmp(p->manifest.required[0], "transport") && !strcmp(p->manifest.preferred[0], "covers"));
    CHECK(p->signal_count == 3 && p->site_count == 2 && p->param_count == 5 && p->binding_count == 5);
    CHECK(!strcmp(p->signal_specs[1].name, "live") && p->signal_specs[1].type == USP_EXPR_BOOL);
    CHECK(usp_find_site(p, "orb") == 1 && !strcmp(p->sites[0].kind, "pool"));
    CHECK(usp_find_binding(p, 1, "tone") == 2 && usp_find_param(p, 0, "negative") == 1);
    CHECK(!signbit(p->params[0].value) && signbit(p->params[1].value));
    CHECK(p->params[3].value == DBL_TRUE_MIN && p->params[4].value == DBL_MAX);
    const usp_expr *expr = &p->bindings[0].expr;
    CHECK(expr->count == 1 && expr->dep_count == 0 && expr->code[0].op == USP_EXPR_LITERAL);
    CHECK(expr->code[0].scalar == 42);
    expr = &p->bindings[1].expr;
    CHECK(expr->dep_count == 3 && expr->deps[0] == 5 && expr->deps[1] == 0 && expr->deps[2] == 3);
    CHECK(expr->code[0].offset == 0 && expr->code[0].length == 4 && expr->code[0].index == 5);

    usp_expr_value signals[] = {
        {.type = USP_EXPR_SCALAR, .scalar = 0.25},
        {.type = USP_EXPR_BOOL, .boolean = false},
        {.type = USP_EXPR_RGB, .rgb = {.r = 0.5, .g = 0.75, .b = 1}},
    };
    usp_values values;
    CHECK(usp_evaluate(p, NULL, signals, &values, NULL));
    CHECK(values.outputs[1].scalar == 0 && values.outputs[2].rgb.g == 0.75);
    CHECK(!values.outputs[3].boolean && signbit(values.outputs[4].scalar));
    signals[1].boolean = true;
    double params[] = {0.25, 0, 0.5, 0, 0};
    CHECK(usp_evaluate(p, params, signals, &values, NULL));
    CHECK(values.outputs[1].scalar == 0.375 && values.outputs[2].rgb.b == 51.0 / 255);
    CHECK(values.outputs[3].boolean && values.outputs[4].scalar == 4);
    signals[0].scalar = 0;
    usp_error error;
    CHECK(!usp_evaluate(p, params, signals, &values, &error));
    CHECK(error.where.offset == 9 && error.where.length == 1);
    params[0] = 2;
    CHECK(!usp_evaluate(p, params, signals, &values, &error) && strstr(error.message, "positive"));
}

static void full(const usp_program *p) {
    CHECK(p->site_count == USP_SITES && p->param_count == USP_PARAMS && p->binding_count == USP_BINDINGS);
    CHECK(p->signal_count == USP_SIGNALS && p->manifest.required_count == USP_PACKAGE_CAP_MAX &&
          p->manifest.preferred_count == USP_PACKAGE_CAP_MAX);
    CHECK(strlen(p->manifest.title) == USP_PACKAGE_TITLE_MAX);
    CHECK(strlen(p->params[USP_PARAMS - 1].name) == USP_NAME - 1);
    usp_expr_value signals[USP_SIGNALS] = {0};
    usp_values values;
    CHECK(usp_evaluate(p, NULL, signals, &values, NULL));
    for (size_t i = 0; i < USP_BINDINGS; ++i) {
        const usp_expr *expr = &p->bindings[i].expr;
        CHECK(expr->count == USP_EXPR_MAX_OPS && expr->dep_count == USP_EXPR_MAX_OPS / 2);
        CHECK(expr->deps[0] == USP_SIGNALS + USP_PARAMS - 1 && values.outputs[i].scalar == 1 - USP_PARAMS);
    }
}

#ifdef USP_TEST_GENERATED
void baked_sample(usp_program *out);
void baked_full(usp_program *out);
void baked_minimal(usp_program *out);

int main(void) {
    usp_program program;
    memset(&program, 0xa5, sizeof program);
    baked_full(&program);
    full(&program);
    baked_minimal(&program);
    CHECK(!program.param_count && !program.binding_count && !program.signal_count && program.site_count == 1);
    CHECK(!strcmp(program.sites[0].name, "x") && !program.params[0].name[0]);
    baked_sample(&program);
    replay(&program);
    puts("baked runtime replay passed");
    return 0;
}
#else
static const char sample[] = "ushpar 1 player test\ntitle " TITLE "\nversion 4294967295\n"
                             "require transport\nprefer covers\nsite water pool\n"
                             "param positive 0 -1 1\nparam negative -0 -1 1\n"
                             "site orb disc\nparam gain 0 -1 1\nparam tiny 5e-324 0 1\n"
                             "param huge 1.7976931348623157e308 0 1.7976931348623157e308\n"
                             "bind folded = (2 + 5) * 6\nbind factor = gain * x + water.positive\n"
                             "bind tone = live ? #112233 : color\nbind lit = live && gain > 0\n"
                             "bind fault = live ? 1 / x : -0\n";

static void compile_full(usp_program *p) {
    usp_signal signals[USP_SIGNALS] = {0};
    for (size_t i = 0; i < USP_SIGNALS; ++i) {
        CHECK(snprintf(signals[i].name, USP_NAME, "s%zu", i) > 0);
    }
    FILE *f = tmpfile();
    CHECK(f);
    fprintf(f, "ushpar 1 demo test\ntitle %0*d\nversion 1\n", USP_PACKAGE_TITLE_MAX, 1);
    for (size_t i = 0; i < USP_PACKAGE_CAP_MAX; ++i) {
        fprintf(f, "require r%zu\nprefer p%zu\n", i, i);
    }
    for (size_t i = 0; i < USP_SITES; ++i) {
        fprintf(f, "site site%zu disc\n", i);
    }
    for (size_t i = 0; i < USP_PARAMS; ++i) {
        fprintf(f, "param p%0*zu %zu 0 %d\n", USP_NAME - 2, i, i, USP_PARAMS);
    }
    for (size_t i = 0; i < USP_BINDINGS; ++i) {
        fprintf(f, "bind b%zu = -p%0*d", i, USP_NAME - 2, USP_PARAMS - 1);
        for (size_t j = 0; j < USP_EXPR_MAX_OPS / 2 - 1; ++j) {
            fprintf(f, " + s%zu", j);
        }
        fputc('\n', f);
    }
    CHECK(!ferror(f) && !fseek(f, 0, SEEK_SET));
    char source[65536];
    size_t n = fread(source, 1, sizeof source, f);
    CHECK(feof(f) && !ferror(f) && !fclose(f));
    CHECK(usp_compile(source, n, signals, USP_SIGNALS, p, NULL, NULL));
    full(p);
}

static void reject(usp_program *p) {
    FILE *f = tmpfile();
    CHECK(f);
    CHECK(!usp_bake_c(NULL, p, "test") && !usp_bake_c(f, NULL, "test") && !usp_bake_c(f, p, NULL));
    CHECK(!usp_bake_c(f, p, "static") && !usp_bake_c(f, p, "9x") && !usp_bake_c(f, p, "x);\n#error"));
    p->bindings[0].expr.count = USP_EXPR_MAX_OPS + 1;
    CHECK(!usp_bake_c(f, p, "test"));
    p->bindings[0].expr.count = 1;
    p->params[2].value = NAN;
    CHECK(!usp_bake_c(f, p, "test"));
    p->params[2].value = 0;
    memset(p->manifest.title, 'x', sizeof p->manifest.title);
    CHECK(!usp_bake_c(f, p, "test"));
    p->manifest.title[1] = 0;
    p->binding_count = USP_BINDINGS + 1;
    CHECK(!usp_bake_c(f, p, "test"));
    CHECK(!fclose(f));
}

int main(int argc, char **argv) {
    CHECK(argc <= 2);
    FILE *target = argc == 2 ? fopen(argv[1], "wb") : NULL;
    CHECK(argc < 2 || target);
    usp_program p;
    const usp_signal signals[] = {
        {.name = "x", .type = USP_EXPR_SCALAR},
        {.name = "live", .type = USP_EXPR_BOOL},
        {.name = "color", .type = USP_EXPR_RGB},
    };
    CHECK(usp_compile(sample, sizeof sample - 1, signals, 3, &p, NULL, NULL));
    replay(&p);
    CHECK(!target || usp_bake_c(target, &p, "baked_sample"));
    reject(&p);
    compile_full(&p);
    CHECK(!target || usp_bake_c(target, &p, "baked_full"));
    const char minimal[] = "ushpar 1 demo a\ntitle A\nversion 1\nsite x y\n";
    CHECK(usp_compile(minimal, sizeof minimal - 1, NULL, 0, &p, NULL, NULL));
    CHECK(!target || (usp_bake_c(target, &p, "baked_minimal") && !fclose(target)));
    puts("bake writer passed");
    return 0;
}
#endif
