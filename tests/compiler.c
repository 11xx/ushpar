#ifdef USP_TEST_GENERATED
#include <ushpar/program.h>
#else
#include <ushpar/compiler.h>
#endif

#include <float.h>
#include <locale.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "compiler:%d: %s\n", __LINE__, #condition);                                                \
            exit(EXIT_FAILURE);                                                                                        \
        }                                                                                                              \
    } while (0)

#define TITLE "Caf\303\2517 \"\\9\" \?\?/ %s \360\237\214\224"

static void replay(const usp_program *p) {
    const usp_manifest *m = &p->manifest;
    CHECK(m->schema == 1 && m->version == UINT32_MAX && !strcmp(m->id, "glass_1"));
    CHECK(!strcmp(m->surface, "player") && !strcmp(m->title, TITLE));
    CHECK(m->required_count == 1 && !strcmp(m->required[0], "transport"));
    CHECK(m->preferred_count == 1 && !strcmp(m->preferred[0], "spectrum"));
    CHECK(p->signal_count == 3 && p->site_count == 2 && p->param_count == 5 && p->binding_count == 3);
    CHECK(!strcmp(p->signal_specs[0].name, "hover") && p->signal_specs[0].type == USP_EXPR_SCALAR);
    CHECK(!strcmp(p->signal_specs[1].name, "quiet") && p->signal_specs[1].type == USP_EXPR_BOOL);
    CHECK(!strcmp(p->signal_specs[2].name, "accent") && p->signal_specs[2].type == USP_EXPR_RGB);
    CHECK(usp_find_site(p, "orb") == 0 && usp_find_site(p, "mist") == 1);
    CHECK(!strcmp(p->sites[0].kind, "sphere") && !strcmp(p->sites[1].kind, "fabric"));
    CHECK(usp_find_param(p, 0, "amber") == 0 && usp_find_param(p, 1, "amber") == 1);
    CHECK(p->params[0].value == 1.25 && p->params[0].minimum == -2 && p->params[0].maximum == 2);
    CHECK(p->params[2].value == 0 && signbit(p->params[2].value));
    CHECK(p->params[3].value == DBL_TRUE_MIN && p->params[4].value == DBL_MAX);
    CHECK(usp_find_binding(p, 0, "light") == 0 && usp_find_binding(p, 1, "enabled") == 2);
    const usp_expr *expr = &p->bindings[0].expr;
    CHECK(expr->type == USP_EXPR_SCALAR && expr->dep_count == 3);
    CHECK(expr->deps[0] == 3 && expr->deps[1] == 0 && expr->deps[2] == 4);
    CHECK(expr->code[0].offset == 0 && expr->code[0].length == 5);

    usp_expr_value signals[] = {
        {.type = USP_EXPR_SCALAR, .scalar = 0.5},
        {.type = USP_EXPR_BOOL, .boolean = false},
        {.type = USP_EXPR_RGB, .rgb = {.r = 1, .g = 0.5, .b = 0}},
    };
    usp_values values;
    CHECK(usp_evaluate(p, NULL, signals, &values, NULL));
    CHECK(values.outputs[0].type == USP_EXPR_SCALAR && values.outputs[0].scalar == 1.90625);
    usp_expr_rgb color = values.outputs[1].rgb;
    CHECK(values.outputs[1].type == USP_EXPR_RGB && color.r == 0.5 && color.g == 0.25 && color.b == 0);
    CHECK(values.outputs[2].type == USP_EXPR_BOOL && values.outputs[2].boolean);

    signals[1].boolean = true;
    double params[] = {1, 0, 0, 0, 2};
    CHECK(usp_evaluate(p, params, signals, &values, NULL));
    CHECK(values.outputs[0].scalar == 1.125 && !values.outputs[2].boolean);
    color = values.outputs[1].rgb;
    CHECK(color.r == 17.0 / 255 && color.g == 34.0 / 255 && color.b == 51.0 / 255);
}

#ifdef USP_TEST_GENERATED
extern const usp_program example_plan;

int main(void) {
    replay(&example_plan);
    puts("compiler C replay passed");
    return 0;
}
#else

static const char source[] = "// \303\251\r\n"
                             "\tushpar 1 player glass_1 // id\r\n"
                             "title \t" TITLE "  // keep this\r\n"
                             "\r\n"
                             "version 4294967295\n"
                             "prefer spectrum\n"
                             "require transport\n"
                             "  site orb sphere\n"
                             "\tbind light = amber * (1 + .25 * hover) + mist.amber   // forward\n"
                             "  param amber +1.25e+0 -2 2\n"
                             "  bind tone = quiet ? #112233 : mix(#000000, accent, hover)\n"
                             "site mist fabric\n"
                             " param amber .5 0 +1.\n"
                             " param invert -0 -1e-10 0\n"
                             " param tiny 5e-324 0 1e-308\n"
                             " param edge 1.7976931348623157e308 0 1.7976931348623157e308\n"
                             " bind enabled = !quiet && orb.amber > amber//end";

static const usp_signal schema[] = {
    {.name = "hover", .type = USP_EXPR_SCALAR},
    {.name = "quiet", .type = USP_EXPR_BOOL},
    {.name = "accent", .type = USP_EXPR_RGB},
};

static void check_span(usp_span span, uint32_t line, uint32_t column, const char *text) {
    CHECK(span.line == line && span.column == column && span.length == strlen(text));
    const char *expected = strstr(source, text);
    CHECK(expected && span.offset == (size_t)(expected - source));
    CHECK(!memcmp(source + span.offset, text, span.length));
}

static void compile_example(usp_program *program) {
    usp_map map;
    usp_error error;
    size_t size = sizeof source - 1;
    char *exact = malloc(size);
    CHECK(exact);
    memcpy(exact, source, size);
    if (!usp_compile(exact, size, schema, 3, program, &map, &error)) {
        fprintf(stderr, "%u:%u: %s\n", (unsigned)error.where.line, (unsigned)error.where.column, error.message);
        exit(EXIT_FAILURE);
    }
    free(exact);
    CHECK(map.hash == usp_hash(source, size));
    check_span(map.id, 2, 18, "glass_1");
    check_span(map.title, 3, 8, TITLE);
    check_span(map.sites[0], 8, 8, "orb");
    check_span(map.params[0], 10, 15, "+1.25e+0");
    check_span(map.bindings[0], 9, 15, "amber * (1 + .25 * hover) + mist.amber");
    check_span(map.bindings[2], 17, 17, "!quiet && orb.amber > amber");
    replay(program);
}

#define HEADER "ushpar 1 player test\n"
#define NAME HEADER "title Test\n"
#define META NAME "version 1\n"
#define SCENE META "site orb sphere\n"

static usp_span reject(usp_program *program, const char *text, size_t size) {
    usp_map map = {.id = {.length = 19}, .hash = 713};
    usp_error error = {0};
    program->manifest.version = 999;
    program->site_count = 31;
    if (usp_compile(text, size, schema, 3, program, &map, &error)) {
        fprintf(stderr, "unexpected acceptance of %.*s\n", (int)size, text);
        exit(EXIT_FAILURE);
    }
    CHECK(map.hash == 713 && map.id.length == 19);
    CHECK(program->manifest.version == 999 && program->site_count == 31);
    CHECK(error.message[0] && error.where.line && error.where.column);
    CHECK(error.where.offset <= size && error.where.length <= size - error.where.offset);
    return error.where;
}

static void invalid_source(usp_program *program) {
    static const char *const cases[] = {
        "",
        "// empty\n",
        "ushpar 2 player test\ntitle Test\nversion 1\nsite orb sphere",
        "ushpar 1 player test extra\ntitle Test\nversion 1\nsite orb sphere",
        "ushpar 1 player Test\ntitle Test\nversion 1\nsite orb sphere",
        HEADER "version 1\nsite orb sphere",
        HEADER "title \t // empty\nversion 1\nsite orb sphere",
        HEADER "title A\tB\nversion 1\nsite orb sphere",
        HEADER "title \xed\xa0\x80\nversion 1\nsite orb sphere",
        NAME "version 0\nsite orb sphere",
        NAME "version -1\nsite orb sphere",
        NAME "version 4294967296\nsite orb sphere",
        NAME "version 1.0\nsite orb sphere",
        META,
        META "prefer art\nrequire art\nsite orb sphere",
        META "require art\nrequire art\nsite orb sphere",
        META "prefer\nsite orb sphere",
        META "param x 1 0 1\nsite orb sphere",
        SCENE "require art",
        SCENE "version 2",
        SCENE "site orb fabric",
        SCENE "site _s fabric",
        SCENE "site abcdefghijklmnopqrstuvwxyz0123456789abcde fabric",
        SCENE "site fabric",
        SCENE "param x 1 0",
        SCENE "param x 1 0 1 2",
        SCENE "param x nan 0 1",
        SCENE "param x 0 0 inf",
        SCENE "param x 0x1p0 0 1",
        SCENE "param x 1,0 0 1",
        SCENE "param x 1e-500 0 1",
        SCENE "param x 1e500 0 1",
        SCENE "param x 1e- 0 1",
        SCENE "param x 0 1 -1",
        SCENE "param x 2 0 1",
        SCENE "param x 0 0 1\nparam x 1 0 1",
        SCENE "param x 0 0 1\nbind x = 1",
        SCENE "bind x = 1\nparam x 0 0 1",
        SCENE "bind x = 1\nbind x = 1",
        SCENE "param hover 1 0 1",
        SCENE "param pi 1 0 1",
        SCENE "bind x =",
        SCENE "bind x 1",
        SCENE "bind x = 1 + quiet",
        SCENE "bind x = missing",
        SCENE "bind x = orb.hover",
        SCENE "bind x = x",
        SCENE "bind x = 2\nbind y = orb.x",
        SCENE "bind x = a\nsite other rect\nparam a 1 0 1",
        SCENE "bind x = missing.a\nparam a 1 0 1",
        SCENE "bind x = orb.a.b\nparam a 1 0 1",
        SCENE "run external",
        SCENE "// \xc0\x80",
        SCENE "// \xf4\x90\x80\x80",
        SCENE "// \xe2\x82",
        SCENE "// \xc2\x80",
        SCENE "// \r",
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
        reject(program, cases[i], strlen(cases[i]));
    }
    char number[4300];
    int length = snprintf(number, sizeof number, NAME "version %04096d\nsite orb sphere", 1);
    CHECK(length > 0 && usp_compile(number, (size_t)length, schema, 3, program, NULL, NULL));
    length = snprintf(number, sizeof number, NAME "version %04097d\nsite orb sphere", 1);
    CHECK(length > 0 && reject(program, number, (size_t)length).line == 3);
    static const char qualified[] = SCENE "param gain 1 0 2\nbind glow = 1 / hover\n";
    CHECK(usp_compile(qualified, sizeof qualified - 1, schema, 3, program, NULL, NULL));
    usp_expr_value inputs[] = {{.type = USP_EXPR_SCALAR}, {.type = USP_EXPR_BOOL}, {.type = USP_EXPR_RGB}};
    usp_error error;
    usp_values values;
    CHECK(!usp_evaluate(program, NULL, inputs, &values, &error));
    CHECK(strstr(error.message, "orb.glow"));
    CHECK(!usp_evaluate(program, (double[]){-1}, inputs, &values, &error));
    CHECK(strstr(error.message, "orb.gain"));
    static const char embedded[] = SCENE "//\0x";
    usp_span where = reject(program, embedded, sizeof embedded - 1);
    CHECK(where.offset == sizeof SCENE + 1 && where.line == 5 && where.column == 3);
    static const char unknown[] = SCENE "\tbind x = 1 + bad  // ?\r\n";
    where = reject(program, unknown, sizeof unknown - 1);
    CHECK(where.line == 5 && where.column == 15 && where.length == 3);
    CHECK(!memcmp(unknown + where.offset, "bad", where.length));
    where = reject(program, META, sizeof META - 1);
    CHECK(where.line == 4 && where.column == 1 && where.offset == sizeof META - 1 && !where.length);
}

static void arguments(usp_program *program) {
    size_t size = sizeof SCENE - 1;
    CHECK(!usp_compile(NULL, 0, NULL, 0, program, NULL, NULL));
    CHECK(!usp_compile(SCENE, size, NULL, 0, NULL, NULL, NULL));
    CHECK(!usp_compile(SCENE, SIZE_MAX, NULL, 0, program, NULL, NULL));
    CHECK(!usp_compile(SCENE, size, NULL, 1, program, NULL, NULL));
    CHECK(!usp_compile(SCENE, size, schema, SIZE_MAX, program, NULL, NULL));
    usp_signal signals[USP_SIGNALS + 1] = {0};
    for (size_t i = 0; i <= USP_SIGNALS; ++i) {
        int n = snprintf(signals[i].name, sizeof signals[i].name, "n%zu", i);
        CHECK(n > 0 && n < USP_NAME);
    }
    CHECK(usp_compile(SCENE, size, signals, USP_SIGNALS, program, NULL, NULL));
    CHECK(!usp_compile(SCENE, size, signals, USP_SIGNALS + 1, program, NULL, NULL));
    signals[0] = signals[1];
    CHECK(!usp_compile(SCENE, size, signals, 2, program, NULL, NULL));
    signals[0].type = (usp_expr_type)99;
    CHECK(!usp_compile(SCENE, size, signals, 1, program, NULL, NULL));
    signals[0] = (usp_signal){.name = "false"};
    CHECK(!usp_compile(SCENE, size, signals, 1, program, NULL, NULL));
    memset(signals[0].name, 'x', sizeof signals[0].name);
    CHECK(!usp_compile(SCENE, size, signals, 1, program, NULL, NULL));
}

static void counts(usp_program *program, size_t limit, const char *start, const char *prefix, const char *suffix,
                   const char *tail) {
    char text[16384];
    size_t n = strlen(start);
    CHECK(n < sizeof text);
    memcpy(text, start, n);
    for (size_t i = 0; i <= limit; ++i) {
        int written = snprintf(text + n, sizeof text - n, "%sx%zu%s\n", prefix, i, suffix);
        CHECK(written > 0 && (size_t)written < sizeof text - n);
        n += (size_t)written;
        if (i + 1 >= limit) {
            CHECK(n + strlen(tail) < sizeof text);
            memcpy(text + n, tail, strlen(tail));
            CHECK(usp_compile(text, n + strlen(tail), schema, 3, program, NULL, NULL) == (i < limit));
        }
    }
}

static void capacities(usp_program *program) {
    counts(program, USP_PACKAGE_CAP_MAX, META, "require ", "", "site orb sphere");
    counts(program, USP_PACKAGE_CAP_MAX, META, "prefer ", "", "site orb sphere");
    counts(program, USP_SITES, META, "site ", " kind", "");
    counts(program, USP_PARAMS, SCENE, "param ", " 1 1 1", "bind last = x255");
    CHECK(program->binding_count == 1 && program->bindings[0].expr.dep_count == 1);
    CHECK(program->bindings[0].expr.deps[0] == program->signal_count + USP_PARAMS - 1);
    counts(program, USP_BINDINGS, SCENE, "bind ", " = true", "");

    char titled[256];
    for (int i = USP_PACKAGE_TITLE_MAX; i <= USP_PACKAGE_TITLE_MAX + 1; ++i) {
        int size = snprintf(titled, sizeof titled,
                            HEADER "title %0*d\nversion 1\nsite abcdefghijklmnopqrstuvwxyz0123456789abcd kind", i, 0);
        CHECK(size > 0 && (size_t)size < sizeof titled);
        CHECK(usp_compile(titled, (size_t)size, NULL, 0, program, NULL, NULL) == (i == USP_PACKAGE_TITLE_MAX));
    }

    char *text = malloc(USP_PACKAGE_SOURCE_MAX + 1);
    CHECK(text);
    size_t n = sizeof SCENE - 1;
    memcpy(text, SCENE, n);
    memset(text + n, '\n', USP_PACKAGE_SOURCE_MAX + 1 - n);
    CHECK(usp_compile(text, USP_PACKAGE_SOURCE_MAX, NULL, 0, program, NULL, NULL));
    reject(program, text, USP_PACKAGE_SOURCE_MAX + 1);
    memset(text + n, '/', 8193);
    CHECK(usp_compile(text, n + 8192, NULL, 0, program, NULL, NULL));
    reject(program, text, n + 8193);
    static const char binding[] = "bind x = ";
    memcpy(text + n, binding, sizeof binding - 1);
    n += sizeof binding - 1;
    memset(text + n, '0', USP_EXPR_MAX_SOURCE + 1);
    CHECK(usp_compile(text, n + USP_EXPR_MAX_SOURCE, NULL, 0, program, NULL, NULL));
    reject(program, text, n + USP_EXPR_MAX_SOURCE + 1);
    free(text);
}

static void emit(usp_program *program, const char *path) {
    CHECK(!usp_emit_c(NULL, program, "plan"));
    CHECK(!usp_emit_c(stdout, NULL, "plan"));
    CHECK(!usp_emit_c(stdout, program, NULL));
    CHECK(!usp_emit_c(stdout, program, "0plan"));
    CHECK(!usp_emit_c(stdout, program, "static"));
    CHECK(!usp_emit_c(stdout, program, "x;\n#include <bad>"));
    if (path) {
        FILE *target = fopen(path, "wb");
        CHECK(target);
        CHECK(usp_emit_c(target, program, "example_plan"));
        CHECK(fclose(target) == 0);
    }
    program->site_count = USP_SITES + 1;
    CHECK(!usp_emit_c(stdout, program, "plan"));
}

int main(int argc, char **argv) {
    CHECK(argc <= 2);
    CHECK(setlocale(LC_NUMERIC, ""));
    usp_program *program = malloc(sizeof *program);
    CHECK(program);
    arguments(program);
    invalid_source(program);
    capacities(program);
    compile_example(program);
    emit(program, argc == 2 ? argv[1] : NULL);
    free(program);
    puts("compiler tests passed");
    return 0;
}
#endif
