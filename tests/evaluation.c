#include <ushpar/evaluation.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <ushpar/compiler.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "evaluation:%d: %s\n", __LINE__, #condition);                                              \
            exit(EXIT_FAILURE);                                                                                        \
        }                                                                                                              \
    } while (0)

static bool equal_number(double x, double y) {
    return x == y && (x != 0 || !!signbit(x) == !!signbit(y));
}

static bool equal(usp_expr_value x, usp_expr_value y) {
    if (x.type != y.type) {
        return false;
    }
    switch (x.type) {
    case USP_EXPR_BOOL:
        return x.boolean == y.boolean;
    case USP_EXPR_SCALAR:
        return equal_number(x.scalar, y.scalar);
    case USP_EXPR_RGB:
        return equal_number(x.rgb.r, y.rgb.r) && equal_number(x.rgb.g, y.rgb.g) && equal_number(x.rgb.b, y.rgb.b);
    }
    return false;
}

static void compare(const usp_values *a, const usp_values *b) {
    for (size_t i = 0; i < USP_SIGNALS + USP_PARAMS; ++i) {
        CHECK(equal(a->inputs[i], b->inputs[i]));
    }
    for (size_t i = 0; i < USP_BINDINGS; ++i) {
        CHECK(equal(a->outputs[i], b->outputs[i]));
    }
}

static void replay(usp_evaluation *s, const usp_program *p, const double *params, const usp_expr_value *signals) {
    usp_values v;
    usp_error error = {.message = "sentinel"};
    CHECK(usp_evaluate(p, params, signals, &v, NULL));
    size_t count = 0;
    for (size_t i = 0; i < p->binding_count; ++i) {
        bool dirty = !s->ready || s->program != p;
        const usp_expr *e = &p->bindings[i].expr;
        for (size_t j = 0; j < e->dep_count; ++j) {
            size_t k = e->deps[j];
            if (!equal(v.inputs[k], s->values.inputs[k])) {
                dirty = true;
            }
        }
        count += dirty;
    }
    CHECK(usp_evaluation_update(s, p, params, signals, &error));
    CHECK(!error.message[0] && s->ready && s->program == p);
    CHECK(s->evaluated == count && s->reused == p->binding_count - count);
    compare(&v, &s->values);
}

static void reject(usp_evaluation *s, const usp_program *p, const double *params, const usp_expr_value *signals,
                   const char *reason) {
    usp_evaluation before = *s;
    usp_values v;
    usp_error error, reference;
    CHECK(!usp_evaluate(p, params, signals, &v, &reference));
    CHECK(!usp_evaluation_update(s, p, params, signals, &error));
    CHECK(strstr(error.message, reason) && !strcmp(error.message, reference.message));
    CHECK(error.where.offset == reference.where.offset && error.where.length == reference.where.length);
    CHECK(s->ready == before.ready && s->program == before.program);
    CHECK(s->evaluated == before.evaluated && s->reused == before.reused);
    CHECK(s->bindings[0].groups == before.bindings[0].groups);
    compare(&before.values, &s->values);
}

static void compile(usp_program *p) {
    usp_signal schema[USP_SIGNALS] = {0};
    for (size_t i = 0; i < USP_SIGNALS; ++i) {
        int size = snprintf(schema[i].name, USP_NAME, "q%zu", i);
        CHECK(size > 0 && size < USP_NAME);
    }
    schema[62].type = USP_EXPR_BOOL;
    schema[63].type = USP_EXPR_RGB;
    char text[16384] = "ushpar 1 test scale\ntitle Scale\nversion 1\nsite main box\n";
    size_t used = strlen(text);
    for (size_t i = 0; i < USP_PARAMS; ++i) {
        int n = snprintf(text + used, sizeof text - used, "param p%zu 0 -1 1\n", i);
        CHECK(n > 0 && (size_t)n < sizeof text - used);
        used += (size_t)n;
    }
    const char *initial[] = {
        "q62 ? p255 : q32", "q63", "p63 + p64 + p127 + p128 + p191 + p192 + p255", "q32", "p255", "42", "q62",
    };
    for (size_t i = 0; i < USP_BINDINGS; ++i) {
        int n;
        if (i < sizeof initial / sizeof *initial) {
            n = snprintf(text + used, sizeof text - used, "bind b%zu = %s\n", i, initial[i]);
        } else if (i == USP_BINDINGS - 1) {
            n = snprintf(text + used, sizeof text - used, "bind ratio = q62 ? 1 / q2 : 1\n");
        } else {
            n = snprintf(text + used, sizeof text - used, "bind b%zu = sin(q%zu + p%zu) * cos(q%zu)\n", i, i % 62,
                         3 * i, (i + 5) % 62);
        }
        CHECK(n > 0 && (size_t)n < sizeof text - used);
        used += (size_t)n;
    }
    usp_error error;
    if (!usp_compile(text, used, schema, USP_SIGNALS, p, NULL, &error)) {
        fprintf(stderr, "%u: %s\n", (unsigned)error.where.line, error.message);
        exit(EXIT_FAILURE);
    }
}

static void trace(usp_program *p) {
    usp_evaluation s = {0};
    double params[USP_PARAMS] = {0};
    usp_expr_value inputs[USP_SIGNALS] = {[62] = {.type = USP_EXPR_BOOL}, [63] = {.type = USP_EXPR_RGB}};
    uint64_t tags[USP_SIGNALS] = {[32] = 3, [33] = 3, [62] = 4, [63] = UINT64_C(1) << 63};
    CHECK(usp_evaluation_init(&s, p, tags, 8, NULL));
    CHECK(!s.ready && s.bindings[0].groups == 15 && s.bindings[1].groups == tags[63]);
    CHECK(s.bindings[0].signal_mask == ((UINT64_C(1) << 32) | (UINT64_C(1) << 62)));
    CHECK(s.bindings[1].signal_mask == (UINT64_C(1) << 63));
    CHECK(s.bindings[2].params[0] == (UINT64_C(1) << 63));
    for (size_t i = 1; i < USP_PARAM_WORDS; ++i) {
        CHECK(s.bindings[2].params[i] == ((UINT64_C(1) << 63) | 1));
    }
    CHECK(s.bindings[5].groups == 0);
    replay(&s, p, NULL, inputs);
    replay(&s, p, params, inputs);
    CHECK(s.reused == USP_BINDINGS);
    inputs[32].scalar = -0.;
    inputs[63].rgb.g = -0.;
    params[255] = -0.;
    replay(&s, p, params, inputs);
    CHECK(signbit(s.values.outputs[0].scalar) && signbit(s.values.outputs[1].rgb.g));
    CHECK(signbit(s.values.outputs[4].scalar));

    inputs[62].boolean = true;
    inputs[32].scalar = 2;
    reject(&s, p, params, inputs, "main.ratio");
    inputs[2].scalar = 1;
    replay(&s, p, params, inputs);
    inputs[63].rgb.b = 1.1;
    reject(&s, p, params, inputs, "q63");
    inputs[63].rgb.b = 1;
    inputs[62].type = USP_EXPR_SCALAR;
    reject(&s, p, params, inputs, "q62");
    inputs[62] = (usp_expr_value){.type = USP_EXPR_BOOL};
    inputs[8].scalar = NAN;
    reject(&s, p, params, inputs, "q8");
    inputs[8].scalar = 0;
    params[1] = INFINITY;
    reject(&s, p, params, inputs, "main.p1");
    params[1] = 2;
    reject(&s, p, params, inputs, "main.p1");
    params[1] = 0;
    reject(&s, p, params, NULL, "Invalid evaluation inputs");
    for (size_t i = 0; i < USP_PARAMS; ++i) {
        params[i] = .5;
        replay(&s, p, params, inputs);
    }
    replay(&s, p, NULL, inputs);
    for (size_t i = 0; i < 62; ++i) {
        inputs[i].scalar = .25;
        replay(&s, p, NULL, inputs);
    }
    for (size_t i = 0; i < 512; ++i) {
        inputs[62].boolean = i % 2;
        inputs[63].rgb.r = (double)i / 512;
        inputs[63].rgb.b = 1 - inputs[63].rgb.r;
        params[(i * 37) % USP_PARAMS] -= .25;
        inputs[i % 62].scalar += .01;
        replay(&s, p, params, inputs);
    }
}

static void replacement(usp_program *p) {
    usp_evaluation s = {0};
    usp_expr_value inputs[USP_SIGNALS] = {[62] = {.type = USP_EXPR_BOOL}, [63] = {.type = USP_EXPR_RGB}};
    usp_program *other = malloc(sizeof *other);
    CHECK(other);
    *other = *p;
    other->bindings[5].expr.code[0].scalar = 100;
    replay(&s, p, NULL, inputs);
    CHECK(s.values.outputs[5].scalar == 42);
    inputs[62].boolean = true;
    reject(&s, other, NULL, inputs, "main.ratio");
    inputs[62].boolean = false;
    replay(&s, p, NULL, inputs);
    CHECK(!s.evaluated);
    replay(&s, other, NULL, inputs);
    CHECK(s.values.outputs[5].scalar == 100);
    other->bindings[5].expr = other->bindings[3].expr;
    CHECK(usp_evaluation_init(&s, other, NULL, 0, NULL) && !s.ready);
    replay(&s, other, NULL, inputs);
    CHECK(s.evaluated == USP_BINDINGS && s.values.outputs[5].scalar == 0);
    replay(&s, p, NULL, inputs);

    other->bindings[5].expr.dep_count = 0;
    CHECK(usp_evaluation_update(&s, other, NULL, inputs, NULL));
    inputs[32].scalar = 1;
    CHECK(usp_evaluation_update(&s, other, NULL, inputs, NULL));
    CHECK(s.values.outputs[5].scalar == 1);
    replay(&s, p, NULL, inputs);
    usp_error error;
    other->bindings[5].expr.code[0].index = USP_SIGNALS + USP_PARAMS;
    CHECK(!usp_evaluation_init(&s, other, NULL, 0, &error) && strstr(error.message, "main.b5"));
    CHECK(!usp_evaluation_update(&s, other, NULL, inputs, NULL));
    other->bindings[5].expr.count = USP_EXPR_MAX_OPS + 1;
    CHECK(!usp_evaluation_init(&s, other, NULL, 0, NULL));
    other->binding_count = USP_BINDINGS + 1;
    CHECK(!usp_evaluation_init(&s, other, NULL, 0, NULL));
    CHECK(!usp_evaluation_update(NULL, p, NULL, inputs, &error) && error.message[0]);
    CHECK(!usp_evaluation_update(&s, NULL, NULL, inputs, NULL));
    CHECK(s.program == p && s.ready);
    *other = (usp_program){0};
    replay(&s, other, NULL, NULL);
    replay(&s, other, NULL, NULL);
    free(other);
}

static double timed(const usp_program *p, unsigned changes, bool incremental) {
    usp_evaluation state = {0};
    usp_values values;
    usp_expr_value inputs[USP_SIGNALS] = {[62] = {.type = USP_EXPR_BOOL}, [63] = {.type = USP_EXPR_RGB}};
    enum { FRAMES = 40000 };
    clock_t start = clock();
    for (unsigned i = 0; i < FRAMES; ++i) {
        for (unsigned j = 0; j < changes; ++j) {
            inputs[j].scalar += .001;
        }
        if (incremental) {
            CHECK(usp_evaluation_update(&state, p, NULL, inputs, NULL));
        } else {
            CHECK(usp_evaluate(p, NULL, inputs, &values, NULL));
        }
    }
    return 1e9 * (double)(clock() - start) / CLOCKS_PER_SEC / (double)FRAMES;
}

int main(int argc, char **argv) {
    usp_program *p = malloc(sizeof *p);
    CHECK(p);
    compile(p);
    trace(p);
    replacement(p);
    if (argc == 2 && !strcmp(argv[1], "--measure")) {
        unsigned counts[] = {0, 1, 8, 62};
        for (size_t i = 0; i < sizeof counts / sizeof *counts; ++i) {
            double full = timed(p, counts[i], false);
            double incremental = timed(p, counts[i], true);
            printf("%u changed, %.0f ns full, %.0f ns incremental\n", counts[i], full, incremental);
        }
    }
    free(p);
    puts("evaluation tests passed");
    return 0;
}
