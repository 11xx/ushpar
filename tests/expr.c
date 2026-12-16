#include <ushpar/expr.h>

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "expr:%d: %s\n", __LINE__, #condition);                                                    \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static const usp_expr_value inputs[] = {
    {.type = USP_EXPR_BOOL, .boolean = true},
    {.type = USP_EXPR_SCALAR, .scalar = 0.25},
    {.type = USP_EXPR_SCALAR, .scalar = 2},
    {.type = USP_EXPR_RGB, .rgb = {.r = 1, .g = 0.5, .b = 0}},
};

static usp_expr_value run(const usp_expr *program, const usp_expr_value *values, size_t count) {
    usp_expr_value result = {0};
    usp_expr_error error = {0};
    if (!usp_expr_eval(program, values, count, &result, &error)) {
        fprintf(stderr, "eval failed at %zu: %s\n", error.offset, error.message);
        exit(1);
    }
    CHECK(result.type == program->type);
    return result;
}

static void replay(const usp_expr *program) {
    CHECK(program->type == USP_EXPR_RGB && program->dep_count == 3);
    CHECK(program->deps[0] == 0 && program->deps[1] == 1 && program->deps[2] == 3);
    usp_expr_rgb rgb = run(program, inputs, 4).rgb;
    CHECK(rgb.r == 0.25 && rgb.g == 0.125 && rgb.b == 0.75);
    const usp_expr_value off = {.type = USP_EXPR_BOOL, .boolean = false};
    rgb = run(program, &off, 1).rgb;
    CHECK(rgb.r == 0 && rgb.g == 1 && rgb.b == 128.0 / 255);
}

#ifdef USP_EXPR_GENERATED
static const usp_expr generated =
#include USP_EXPR_GENERATED
    ;

int main(void) {
    replay(&generated);
    puts("expression replay passed");
    return 0;
}
#else

static bool resolve(void *context, const char *name, size_t length, uint16_t *index, usp_expr_type *type) {
    static const char *const names[] = {"on", "x", "dial.scale", "shade"};
    CHECK(context == NULL);
    for (uint16_t i = 0; i < sizeof names / sizeof *names; ++i) {
        if (strlen(names[i]) == length && !memcmp(name, names[i], length)) {
            *index = i;
            *type = inputs[i].type;
            return true;
        }
    }
    return false;
}

static usp_expr compile(const char *text) {
    usp_expr result = {0};
    usp_expr_error error = {0};
    if (!usp_expr_compile(text, strlen(text), resolve, NULL, &result, &error)) {
        fprintf(stderr, "'%s' failed at %zu: %s\n", text, error.offset, error.message);
        exit(1);
    }
    return result;
}

static usp_expr_value constant(const char *text) {
    usp_expr program = compile(text);
    CHECK(program.count == 1 && program.dep_count == 0);
    return run(&program, NULL, 0);
}

static void folding(void) {
    static const struct {
        const char *expression;
        const char *folded;
    } pairs[] = {
        {"-x + 4 * x / .5 % 3", "-.25 + 4 * .25 / .5 % 3"},
        {"sin(x) + cos(x) - exp(x)", "sin(.25) + cos(.25) - exp(.25)"},
        {"log(x) + sqrt(x) + abs(-x)", "log(.25) + sqrt(.25) + abs(-.25)"},
        {"noise(-x) + noise(x)", "noise(-.25) + noise(.25)"},
        {"atan2(x, 2) + pow(x, 3)", "atan2(.25, 2) + pow(.25, 3)"},
        {"floor(x) + ceil(x) - round(x)", "floor(.25) + ceil(.25) - round(.25)"},
        {"min(1, x) + max(x, 0)", "min(1, .25) + max(.25, 0)"},
        {"smoothstep(0, 1, x) + fract(-x)", "smoothstep(0, 1, .25) + fract(-.25)"},
        {"mix(1, 3, x) * clamp(x, 0, 1)", "mix(1, 3, .25) * clamp(.25, 0, 1)"},
        {"pulse(x, 1) + curve(x, 2)", "pulse(.25, 1) + curve(.25, 2)"},
        {"spring(x, 5, tau)", "spring(.25, 5, tau)"},
    };
    for (size_t i = 0; i < sizeof pairs / sizeof *pairs; ++i) {
        usp_expr dynamic = compile(pairs[i].expression);
        CHECK(dynamic.type == USP_EXPR_SCALAR && dynamic.dep_count == 1 && dynamic.deps[0] == 1);
        CHECK(run(&dynamic, inputs, 4).scalar == constant(pairs[i].folded).scalar);
    }
    CHECK(constant("2 + 12 / 3 / 2 - 1").scalar == 3);
    CHECK(constant("1.0e+2 + +.25 - 75E-1").scalar == 92.75);
    CHECK(constant("(-7) % 4").scalar == -3);
    CHECK(constant("tau == 2*pi").boolean);
    CHECK(constant("false || !false && true ? true : false").boolean);
    CHECK(constant("false ? 1 : true ? 2 : 3").scalar == 2);
    CHECK(constant("fract(-.25) + round(-.5)").scalar == -0.25);
    CHECK(constant("smoothstep(-1e308, 1e308, 0)").scalar == 0.5);
    CHECK(constant("pulse(-0.5, 1)").scalar == 0.5);
    CHECK(constant("spring(0, 4, 5)").scalar == 0);
    CHECK(constant("spring(-1e308, 4, 5)").scalar == 0);
    CHECK(constant("pulse(1e308, 1e-10)").scalar == 0);
    CHECK(constant("curve(.5, 3)").scalar == 0.125);
    CHECK(constant("noise(-.25) == noise(4294967295.75)").boolean);
    CHECK(constant("noise(-1e308) >= 0 && noise(1e308) <= 1").boolean);
    CHECK(constant("1.7976931348623157e308").scalar == DBL_MAX);
    CHECK(constant("5e-324").scalar == DBL_TRUE_MIN);
    CHECK(signbit(constant("mix(-0, 1, 0)").scalar));
    CHECK(signbit(constant("mix(-0, 1, -2)").scalar));
    CHECK(signbit(constant("mix(1, -0, 2)").scalar));
    CHECK(signbit(constant("-0").scalar));
    CHECK(constant("rgb(-.1,0,2) == #0000ff").boolean);
    CHECK(constant("2 * #FF0000 + #00ff00 - #ff0000 == #00ff00").boolean);
    CHECK(constant("#ffffff * #ff0000 / 2 == rgb(.5,0,0)").boolean);
}

static void branches(void) {
    CHECK(constant("false && (1 / 0 == 2)").boolean == false);
    CHECK(constant("true || x < 2").boolean);
    CHECK(constant("true ? 1 : log(-1)").scalar == 1);
    CHECK(constant("false ? x : 5").scalar == 5);
    usp_expr program = compile("on ? dial.scale-x : x > 0 ? x : 0");
    CHECK(program.dep_count == 3 && program.deps[0] == 0 && program.deps[1] == 2 && program.deps[2] == 1);
    CHECK(run(&program, inputs, 4).scalar == 1.75);
    usp_expr_value values[4];
    memcpy(values, inputs, sizeof values);
    values[0].boolean = false;
    CHECK(run(&program, values, 2).scalar == 0.25);
    values[1].scalar = -1;
    CHECK(run(&program, values, 2).scalar == 0);

    program = compile("on || (1/x > 3 && x < 1)");
    CHECK(run(&program, inputs, 1).boolean);
    CHECK(!run(&program, values, 2).boolean);
    program = compile("!on && (x >= 0 || x <= -1) && x != 1");
    CHECK(!run(&program, inputs, 1).boolean);
    CHECK(run(&program, values, 2).boolean);

    program = compile("on ? 1 : 2 / 0");
    CHECK(run(&program, inputs, 1).scalar == 1);
    usp_expr_error error = {0};
    usp_expr_value out = {.type = USP_EXPR_SCALAR, .scalar = 41};
    CHECK(!usp_expr_eval(&program, values, 1, &out, &error));
    CHECK(error.offset == 11 && error.length == 1 && out.scalar == 41);
}

static void bad_sources(void) {
    static const char *const invalid[] = {
        "",
        " ",
        ".",
        "1..0",
        "1e",
        "1e+",
        ".e3",
        "1e999",
        "1e-999",
        "0x1p0",
        "NaN",
        "inf",
        "unknown",
        "dial..scale",
        "dial.",
        "dial.0",
        ".x",
        "x[0]",
        "$x",
        "x=1",
        "x;2",
        "x y",
        "1 +",
        "(x",
        "x)",
        "unknown(x)",
        "min()",
        "min(1)",
        "min(1,2,3)",
        "sin(1,)",
        "clamp(0,1,2,3)",
        "#fff",
        "#ffg000",
        "#ffffffff",
        "1 + #ffaa00",
        "shade / shade",
        "shade < shade",
        "rgb(1,2,on)",
        "on || x",
        "x && true",
        "!1",
        "x == on",
        "true < false",
        "on ? 1",
        "on ? 1 : false",
        "x ? 1 : 2",
        "true ? 1 : missing",
        "false && 1",
        "sin(true)",
        "+on",
        "-shade",
        "mix(1,shade,0)",
        "1/0",
        "1%0",
        "sqrt(-1)",
        "log(0)",
        "pow(-1,.5)",
        "exp(10000)",
        "1e308*1e308",
        "pulse(1,0)",
        "curve(1,0)",
        "spring(1,-1,2)",
        "clamp(0,1,0)",
        "smoothstep(1,1,0)",
    };
    usp_expr program = compile("7");
    usp_expr_error error = {0};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        size_t length = strlen(invalid[i]);
        error = (usp_expr_error){0};
        if (usp_expr_compile(invalid[i], length, resolve, NULL, &program, &error)) {
            fprintf(stderr, "unexpected acceptance: %s\n", invalid[i]);
            exit(1);
        }
        CHECK(error.message && error.offset + error.length <= length);
        CHECK(run(&program, NULL, 0).scalar == 7);
    }
    CHECK(!usp_expr_compile("1\0+2", 4, NULL, NULL, &program, &error) && error.offset == 1);
    CHECK(!usp_expr_compile("  bad.x", 7, NULL, NULL, &program, &error));
    CHECK(error.offset == 2 && error.length == 5);
    CHECK(!usp_expr_compile(NULL, 0, NULL, NULL, &program, NULL));
    CHECK(!usp_expr_compile("1", 1, NULL, NULL, NULL, NULL));
    char exponent[1007];
    exponent[0] = '.';
    memset(exponent + 1, '0', 999);
    memcpy(exponent + 1000, "1e10000", 7);
    CHECK(!usp_expr_compile(exponent, sizeof exponent, NULL, NULL, &program, NULL));
}

static void limits(void) {
    char source[USP_EXPR_MAX_SOURCE + 1];
    memset(source, ' ', sizeof source);
    source[0] = '1';
    usp_expr program = {0};
    CHECK(usp_expr_compile(source, USP_EXPR_MAX_SOURCE, NULL, NULL, &program, NULL));
    CHECK(!usp_expr_compile(source, sizeof source, NULL, NULL, &program, NULL));
    memset(source, '-', USP_EXPR_MAX_DEPTH + 1);
    source[USP_EXPR_MAX_DEPTH + 1] = '1';
    CHECK(usp_expr_compile(source + 1, USP_EXPR_MAX_DEPTH + 1, NULL, NULL, &program, NULL));
    CHECK(!usp_expr_compile(source, USP_EXPR_MAX_DEPTH + 2, NULL, NULL, &program, NULL));

    for (size_t i = 0; i < USP_EXPR_MAX_OPS; i += 2) {
        source[i] = '+';
        source[i + 1] = 'x';
    }
    source[0] = '-';
    CHECK(usp_expr_compile(source, USP_EXPR_MAX_OPS, resolve, NULL, &program, NULL));
    CHECK(program.count == USP_EXPR_MAX_OPS && run(&program, inputs, 4).scalar == 11.5);
    memcpy(source + USP_EXPR_MAX_OPS, "+x", 2);
    CHECK(!usp_expr_compile(source, USP_EXPR_MAX_OPS + 2, resolve, NULL, &program, NULL));

    for (size_t i = USP_EXPR_MAX_STACK - 1; i <= USP_EXPR_MAX_STACK; ++i) {
        for (size_t j = 0; j < i; ++j) {
            memcpy(source + 3 * j, "x+(", 3);
        }
        source[3 * i] = 'x';
        memset(source + 3 * i + 1, ')', i);
        bool ok = usp_expr_compile(source, 4 * i + 1, resolve, NULL, &program, NULL);
        CHECK(ok == (i < USP_EXPR_MAX_STACK));
        CHECK(run(&program, inputs, 4).scalar == 8);
    }
    for (size_t i = 0; i < 24; ++i) {
        memcpy(source + 5 * i, "on?x:", 5);
    }
    source[120] = 'x';
    CHECK(!usp_expr_compile(source, 121, resolve, NULL, &program, NULL));
}

static void bad_runtime(void) {
    usp_expr_value out = {.type = USP_EXPR_BOOL, .boolean = true};
    usp_expr_value values[4];
    memcpy(values, inputs, sizeof values);
    usp_expr program = compile("1 / x");
    usp_expr_error error = {0};
    CHECK(!usp_expr_eval(&program, NULL, 0, &out, &error) && error.offset == 4);
    CHECK(!usp_expr_eval(&program, NULL, 1, &out, NULL));
    CHECK(!usp_expr_eval(&program, values, 1, &out, NULL));
    values[1].scalar = -0.0;
    CHECK(!usp_expr_eval(&program, values, 4, &out, &error) && error.offset == 2);
    values[1].scalar = NAN;
    CHECK(!usp_expr_eval(&program, values, 4, &out, &error) && error.offset == 4);
    values[1].scalar = INFINITY;
    CHECK(!usp_expr_eval(&program, values, 4, &out, NULL));
    values[1] = inputs[0];
    CHECK(!usp_expr_eval(&program, values, 4, &out, NULL));
    values[3].rgb.r = 1.01;
    program = compile("shade * 2");
    CHECK(!usp_expr_eval(&program, values, 4, &out, NULL));
    program = compile("1e308 * dial.scale");
    CHECK(!usp_expr_eval(&program, values, 4, &out, NULL));

    program = (usp_expr){0};
    CHECK(!usp_expr_eval(&program, NULL, 0, &out, NULL));
    program.count = USP_EXPR_MAX_OPS + 1;
    CHECK(!usp_expr_eval(&program, NULL, 0, &out, NULL));
    program.count = USP_EXPR_MAX_STACK + 1;
    CHECK(!usp_expr_eval(&program, NULL, 0, &out, NULL));
    program.count = 1;
    program.code[0].op = USP_EXPR_JUMP;
    CHECK(!usp_expr_eval(&program, NULL, 0, &out, NULL));
    program.code[0].index = 2;
    CHECK(!usp_expr_eval(&program, NULL, 0, &out, NULL));
    program.code[0].op = USP_EXPR_MUL;
    CHECK(!usp_expr_eval(&program, NULL, 0, &out, NULL));
    program = compile("x+1");
    program.code[2].op = UINT8_MAX;
    CHECK(!usp_expr_eval(&program, inputs, 4, &out, NULL));
    program.code[2].op = USP_EXPR_NOT;
    program.code[2].index = 1;
    CHECK(!usp_expr_eval(&program, inputs, 4, &out, NULL));
    CHECK(out.type == USP_EXPR_BOOL && out.boolean);
}

int main(int argc, char **argv) {
    usp_expr sample = compile("on && x > -.75 ? mix(#0000ff, shade, x) : #00ff80");
    if (argc == 2 && !strcmp(argv[1], "--emit")) {
        return usp_expr_emit_c(stdout, &sample) && !fflush(stdout) ? 0 : 1;
    }
    CHECK(argc == 1);
    replay(&sample);
    folding();
    branches();
    bad_sources();
    limits();
    bad_runtime();
    puts("expression tests passed");
    return 0;
}
#endif
