#define _POSIX_C_SOURCE 200809L
#include <ushpar/edit.h>

#include <fcntl.h>
#include <float.h>
#include <locale.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "edit:%d: %s\n", __LINE__, #condition);                                                    \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static const char original[] = "// café ☕\r\n"
                               "ushpar 1 player demo\r\n"
                               "title São Paulo 🌧\r\n"
                               "version 2\r\n"
                               "require transport\r\n"
                               "prefer spectrum\r\n"
                               "site orb sphere\r\n"
                               "\tparam x   +1.00e0  -400 400 // 点\r\n"
                               "  param y\t-2.0  -400 400\r\n"
                               "  bind light  =  x + y * hover\t // Δ\r\n"
                               "site mist fabric\r\n"
                               "  param x  0.1  0 1\r\n"
                               "  bind air = 2 * x//終";

static const usp_signal hover = {.name = "hover", .type = USP_EXPR_SCALAR};

static usp_editor *load(const char *text) {
    usp_editor *editor = usp_editor_open(text, strlen(text), &hover, 1, NULL, NULL, NULL);
    CHECK(editor);
    return editor;
}

static usp_edit param(const char *name, double old, double value) {
    return (usp_edit){.site = "orb", .name = name, .param = {.expected = old, .value = value}};
}

static usp_edit binding(const char *site, const char *name, const char *old, const char *value) {
    return (usp_edit){
        .site = site,
        .name = name,
        .kind = USP_EDIT_BINDING,
        .binding =
            {
                .expected = old,
                .value = value,
                .expected_length = strlen(old),
                .length = strlen(value),
            },
    };
}

static bool apply(usp_editor *editor, usp_edit edit) {
    return usp_editor_apply(editor, usp_editor_revision(editor), &edit, 1, NULL, NULL);
}

static void expect_source(const usp_editor *editor, const char *expected) {
    size_t length;
    const char *actual = usp_editor_source(editor, &length);
    CHECK(length == strlen(expected) && !memcmp(actual, expected, length + 1));
    CHECK(usp_editor_map(editor)->hash == usp_hash(actual, length));
}

static bool validate(const usp_program *program, void *context, usp_error *error) {
    if (*(const bool *)context || program->params[0].value > 100 || program->bindings[0].expr.type != USP_EXPR_SCALAR) {
        *error = (usp_error){.message = "Unavailable visual"};
        return false;
    }
    return true;
}

static void gestures(void) {
    usp_error error = {0};
    bool unavailable = true;
    CHECK(!usp_editor_open(original, sizeof original - 1, &hover, 1, validate, &unavailable, &error));
    CHECK(!strcmp(error.message, "Unavailable visual"));
    unavailable = false;
    char *input = strdup(original);
    CHECK(input);
    usp_signal schema = hover;
    usp_editor *e = usp_editor_open(input, strlen(input), &schema, 1, validate, &unavailable, NULL);
    free(input);
    schema.name[0] = 'z';
    CHECK(e && !usp_editor_pending(e) && !usp_editor_dirty(e));
    expect_source(e, original);

    uint64_t revision = usp_editor_revision(e);
    usp_edit edits[] = {param("y", -2, -32.25), param("x", 1, 2)};
    CHECK(usp_editor_preview(e, revision, edits, 2, NULL, NULL));
    CHECK(usp_editor_pending(e) && !usp_editor_dirty(e));
    CHECK(usp_editor_program(e)->params[0].value == 2 && usp_editor_program(e)->params[1].value == -32.25);
    CHECK(usp_editor_revision(e) == revision && usp_editor_map(e)->hash != revision);
    CHECK(!usp_editor_apply(e, revision, edits, 2, NULL, NULL));
    CHECK(!usp_editor_save(e, ".", true, NULL));
    CHECK(!usp_editor_undo(e, NULL) && !usp_editor_redo(e, NULL));
    edits[1].param.value = 7.5;
    CHECK(usp_editor_preview(e, revision, edits, 2, NULL, NULL));
    CHECK(usp_editor_program(e)->params[0].value == 7.5);

    edits[1].param.value = 101;
    CHECK(!usp_editor_preview(e, revision, edits, 2, NULL, &error));
    CHECK(!strcmp(error.message, "Unavailable visual") && usp_editor_program(e)->params[0].value == 7.5);
    unavailable = true;
    CHECK(!usp_editor_commit(e, NULL) && usp_editor_pending(e));
    usp_editor_cancel(e);
    unavailable = false;
    expect_source(e, original);
    CHECK(!usp_editor_commit(e, NULL) && !usp_editor_undo(e, NULL));

    edits[1].param.value = 7.5;
    CHECK(usp_editor_preview(e, revision, edits, 2, NULL, NULL));
    CHECK(usp_editor_commit(e, NULL));
    CHECK(usp_editor_dirty(e) && !usp_editor_pending(e));
    CHECK(usp_editor_revision(e) != revision);
    const char *changed = "// café ☕\r\n"
                          "ushpar 1 player demo\r\n"
                          "title São Paulo 🌧\r\n"
                          "version 2\r\n"
                          "require transport\r\n"
                          "prefer spectrum\r\n"
                          "site orb sphere\r\n"
                          "\tparam x   7.5  -400 400 // 点\r\n"
                          "  param y\t-32.25  -400 400\r\n"
                          "  bind light  =  x + y * hover\t // Δ\r\n"
                          "site mist fabric\r\n"
                          "  param x  0.1  0 1\r\n"
                          "  bind air = 2 * x//終";
    expect_source(e, changed);
    usp_expr_value input_value = {.type = USP_EXPR_SCALAR, .scalar = 0.5};
    usp_values values = {0};
    CHECK(usp_evaluate(usp_editor_program(e), NULL, &input_value, &values, NULL));
    CHECK(values.outputs[0].scalar == -8.625 && values.outputs[1].scalar == 0.2);

    unavailable = true;
    CHECK(!usp_editor_undo(e, NULL));
    expect_source(e, changed);
    unavailable = false;
    bool blocked = true;
    CHECK(!usp_editor_restore(e, (usp_history_direction)42, NULL, NULL, NULL));
    CHECK(!usp_editor_restore(e, USP_HISTORY_UNDO, validate, &blocked, &error));
    CHECK(!strcmp(error.message, "Unavailable visual"));
    expect_source(e, changed);
    CHECK(usp_editor_undo(e, NULL) && !usp_editor_undo(e, NULL));
    expect_source(e, original);
    CHECK(!usp_editor_dirty(e) && usp_editor_revision(e) == revision);
    CHECK(apply(e, param("x", 1, 1)));
    expect_source(e, original);
    CHECK(!usp_editor_restore(e, USP_HISTORY_REDO, validate, &blocked, &error));
    CHECK(usp_editor_revision(e) == revision && !usp_editor_dirty(e));
    expect_source(e, original);
    blocked = false;
    CHECK(usp_editor_restore(e, USP_HISTORY_REDO, validate, &blocked, &error));
    expect_source(e, changed);
    CHECK(usp_editor_undo(e, NULL));
    CHECK(apply(e, param("x", 1, 4)) && !usp_editor_redo(e, NULL));
    usp_editor_close(e);
}

static void conflicts(void) {
    bool unavailable = false;
    usp_editor *e = usp_editor_open(original, sizeof original - 1, &hover, 1, validate, &unavailable, NULL);
    CHECK(e);
    uint64_t revision = usp_editor_revision(e);
    usp_edit pair[] = {param("x", 1, 3), param("y", 2, 3)};
    usp_error error = {0};
    CHECK(!usp_editor_apply(e, revision, pair, 2, NULL, &error) && error.where.line == 9);
    pair[1] = pair[0];
    CHECK(!usp_editor_apply(e, revision, pair, 2, NULL, NULL));
    CHECK(!usp_editor_apply(e, revision + 1, pair, 1, NULL, NULL));
    CHECK(!usp_editor_apply(e, revision, pair, 0, NULL, NULL));
    CHECK(!usp_editor_apply(e, revision, pair, USP_EDIT_MAX + 1, NULL, NULL));
    usp_edit bad = param("x", 1, 2);
    bad.kind = (usp_edit_kind)99;
    CHECK(!usp_editor_apply(e, revision, &bad, 1, NULL, &error) && !strcmp(error.message, "Unknown edit kind"));
    CHECK(!apply(e, param("light", 1, 2)));
    CHECK(!apply(e, param("x", 1, NAN)));
    CHECK(!apply(e, param("x", 1, INFINITY)));
    CHECK(!apply(e, param("x", 1, -401)));
    CHECK(!apply(e, param("x", 1, 101)));
    CHECK(!apply(e, binding("orb", "x", "+1.00e0", "1")));
    CHECK(!apply(e, binding("orb", "light", "x + y", "x")));
    const char *invalid[] = {"", "x+unknown", "x // lost", " x", "x\t", "x\nparam z 1 0 2", "true"};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        CHECK(!apply(e, binding("orb", "light", "x + y * hover", invalid[i])));
    }
    expect_source(e, original);
    CHECK(!usp_editor_pending(e) && !usp_editor_undo(e, NULL));
    usp_span old = usp_editor_map(e)->bindings[0];
    pair[1] = binding("orb", "light", "x + y * hover", "mist.x / 2 + hover");
    pair[1].binding.expected = usp_editor_source(e, NULL) + old.offset;
    CHECK(usp_editor_apply(e, revision, pair, 2, NULL, NULL));
    CHECK(strstr(usp_editor_source(e, NULL), "bind light  =  mist.x / 2 + hover\t // Δ\r\n"));
    CHECK(usp_editor_program(e)->params[0].value == 3);
    CHECK(usp_editor_undo(e, NULL));
    expect_source(e, original);
    usp_editor_close(e);
}

static bool rebase(usp_editor *current, const usp_editor *base, usp_edit edit) {
    return usp_editor_apply(current, usp_editor_revision(base), &edit, 1, base, NULL);
}

static void rebases(void) {
    usp_editor *base = load(original);
    usp_editor *current = load(original);
    usp_edit change = param("x", 1, 9);
    usp_edit other = param("x", 0.1, 0.75);
    other.site = "mist";
    CHECK(apply(current, other));
    CHECK(!usp_editor_apply(current, usp_editor_revision(base), &change, 1, NULL, NULL));
    CHECK(!usp_editor_apply(current, usp_editor_revision(current), &change, 1, base, NULL));
    CHECK(!rebase(current, base, binding("orb", "light", "x + y * hover", "mist.x")));
    CHECK(rebase(current, base, change));
    CHECK(usp_editor_program(current)->params[2].value == 0.75);
    CHECK(!rebase(current, base, param("x", 9, 5)));
    CHECK(usp_editor_undo(current, NULL) && usp_editor_undo(current, NULL));

    CHECK(apply(current, param("y", -2, -3)));
    CHECK(!rebase(current, base, change));
    CHECK(usp_editor_undo(current, NULL));
    CHECK(apply(current, binding("orb", "light", "x + y * hover", "y * hover")));
    CHECK(!rebase(current, base, change));
    CHECK(usp_editor_undo(current, NULL));
    CHECK(apply(current, binding("mist", "air", "2 * x", "orb.x + x")));
    CHECK(!rebase(current, base, change));
    CHECK(usp_editor_undo(current, NULL));
    CHECK(apply(current, binding("mist", "air", "2 * x", "3 * x")));
    CHECK(rebase(current, base, change));
    CHECK(strstr(usp_editor_source(current, NULL), "3 * x//終"));
    CHECK(usp_editor_undo(current, NULL));
    CHECK(usp_editor_preview(base, usp_editor_revision(base), &change, 1, NULL, NULL));
    CHECK(!rebase(current, base, change));
    usp_editor_cancel(base);
    usp_editor_close(current);

    const char *fields[] = {"sphere", "400", "spectrum", "version 2", "player", "demo"};
    for (size_t i = 0; i < sizeof fields / sizeof *fields; ++i) {
        char *text = strdup(original);
        CHECK(text);
        char *token = strstr(text, fields[i]);
        CHECK(token);
        token[strlen(fields[i]) - 1] = '3';
        current = load(text);
        CHECK(!rebase(current, base, change));
        expect_source(current, text);
        free(text);
        usp_editor_close(current);
    }
    expect_source(base, original);
    usp_editor_close(base);
}

static void decimals(void) {
    const char text[] = "ushpar 1 player demo\ntitle Demo\nversion 1\nsite orb sphere\n"
                        "param x -0 -1.7976931348623157e308 1.7976931348623157e308";
    usp_editor *e = load(text);
    CHECK(!apply(e, param("x", 0, 1)));
    double numbers[] = {-0.0, 0.0, DBL_TRUE_MIN, -DBL_TRUE_MIN, DBL_MAX, -DBL_MAX, 0.1, nextafter(0.1, 1)};
    for (size_t i = 1; i < sizeof numbers / sizeof *numbers; ++i) {
        CHECK(apply(e, param("x", numbers[i - 1], numbers[i])));
        double value = usp_editor_program(e)->params[0].value;
        CHECK(value == numbers[i] && signbit(value) == signbit(numbers[i]));
    }
    usp_editor_close(e);
}

static void history_limit(void) {
    usp_editor *e = load(original);
    for (int i = 1; i <= USP_EDIT_HISTORY + 1; ++i) {
        CHECK(apply(e, param("x", i, i + 1)));
    }
    for (int i = 0; i < USP_EDIT_HISTORY; ++i) {
        CHECK(usp_editor_undo(e, NULL));
    }
    CHECK(!usp_editor_undo(e, NULL) && usp_editor_program(e)->params[0].value == 2);
    for (int i = 0; i < USP_EDIT_HISTORY; ++i) {
        CHECK(usp_editor_redo(e, NULL));
    }
    CHECK(!usp_editor_redo(e, NULL));
    CHECK(usp_editor_program(e)->params[0].value == USP_EDIT_HISTORY + 2);
    usp_editor_close(e);
}

static void edit_limits(void) {
    char *text = malloc(USP_PACKAGE_SOURCE_MAX + 1);
    CHECK(text);
    const char header[] = "ushpar 1 player demo\ntitle Demo\nversion 1\nsite orb sphere\n";
    memcpy(text, header, sizeof header);
    size_t length = sizeof header - 1;
    char names[USP_EDIT_MAX][USP_NAME];
    usp_edit edits[USP_EDIT_MAX];
    for (int i = 0; i < USP_EDIT_MAX; ++i) {
        int n = snprintf(names[i], sizeof names[i], "item%d", i);
        CHECK(n > 0 && n < USP_NAME);
        if (i < USP_PARAMS) {
            n = snprintf(text + length, USP_PACKAGE_SOURCE_MAX - length, "param %s 1 -400 400\n", names[i]);
            edits[USP_EDIT_MAX - 1 - i] = param(names[i], 1, -0.12345678901234567);
        } else {
            n = snprintf(text + length, USP_PACKAGE_SOURCE_MAX - length, "bind %s = 1\n", names[i]);
            edits[USP_EDIT_MAX - 1 - i] = binding("orb", names[i], "1", "item0 * 2");
        }
        CHECK(n > 0 && (size_t)n < USP_PACKAGE_SOURCE_MAX - length);
        length += (size_t)n;
    }
    usp_editor *e = load(text);
    CHECK(usp_editor_apply(e, usp_editor_revision(e), edits, USP_EDIT_MAX, NULL, NULL));
    const usp_program *p = usp_editor_program(e);
    CHECK(p->params[USP_PARAMS - 1].value == -0.12345678901234567);
    CHECK(p->bindings[USP_BINDINGS - 1].expr.dep_count == 1);
    CHECK(usp_editor_undo(e, NULL));
    expect_source(e, text);
    usp_editor_close(e);

    while (length < USP_PACKAGE_SOURCE_MAX) {
        size_t n = USP_PACKAGE_SOURCE_MAX - length;
        if (n > 8000) {
            n = 8000;
        }
        memset(text + length, ' ', n);
        text[length + n - 1] = '\n';
        length += n;
    }
    text[length] = '\0';
    e = load(text);
    CHECK(!apply(e, edits[0]));
    expect_source(e, text);
    usp_editor_close(e);
    free(text);
}

static void check_file(const char *name, const char *expected) {
    FILE *file = fopen(name, "rb");
    CHECK(file);
    size_t n = strlen(expected);
    char *text = malloc(n + 1);
    CHECK(text && fread(text, 1, n + 1, file) == n && !ferror(file));
    CHECK(!memcmp(text, expected, n));
    free(text);
    CHECK(!fclose(file));
}

static void external_write(const char *path, const char *text) {
    FILE *file = fopen(path, "wb");
    CHECK(file && fputs(text, file) >= 0 && !fclose(file));
}

static void short_write(usp_editor *editor, const char *path) {
    pid_t child = fork();
    CHECK(child >= 0);
    if (!child) {
        struct rlimit limit = {.rlim_cur = 10, .rlim_max = 10};
        CHECK(!setrlimit(RLIMIT_FSIZE, &limit));
        CHECK(signal(SIGXFSZ, SIG_IGN) != SIG_ERR);
        usp_error error = {0};
        bool ok = usp_editor_save(editor, path, false, &error);
        _exit(!ok && !strcmp(error.message, "Cannot write temporary source file") && usp_editor_dirty(editor) ? 0 : 1);
    }
    int status;
    CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    check_file(path, original);
}

static void saves(void) {
    char dir[] = "./edit-XXXXXX";
    CHECK(mkdtemp(dir));
    char path[64];
    int n = snprintf(path, sizeof path, "%s/main.ush", dir);
    CHECK(n > 0 && (size_t)n < sizeof path);
    usp_editor *a = load(original);
    usp_editor *b = load(original);
    CHECK(!usp_editor_save(a, path, false, NULL));
    CHECK(usp_editor_save(a, path, true, NULL));
    CHECK(!usp_editor_save(a, path, true, NULL));
    check_file(path, original);
    CHECK(apply(a, param("x", 1, 3)) && usp_editor_dirty(a));
    short_write(a, path);
    int fd = open(dir, O_RDONLY | O_DIRECTORY);
    CHECK(fd >= 0 && !flock(fd, LOCK_EX | LOCK_NB));
    CHECK(!usp_editor_save(a, path, false, NULL));
    CHECK(!close(fd));
    check_file(path, original);

    char *changed = strdup(original);
    CHECK(changed);
    changed[3] = 'C';
    external_write(path, changed);
    CHECK(!usp_editor_save(a, path, false, NULL) && usp_editor_dirty(a));
    check_file(path, changed);
    free(changed);
    external_write(path, original);

    CHECK(usp_editor_save(a, path, false, NULL) && !usp_editor_dirty(a));
    CHECK(apply(b, param("x", 1, 7)));
    CHECK(!usp_editor_save(b, path, false, NULL) && usp_editor_dirty(b));
    check_file(path, usp_editor_source(a, NULL));
    CHECK(usp_editor_undo(a, NULL) && usp_editor_dirty(a));
    CHECK(usp_editor_save(a, path, false, NULL) && !usp_editor_dirty(a));
    check_file(path, original);
    CHECK(usp_editor_save(b, path, false, NULL) && !usp_editor_dirty(b));
    check_file(path, usp_editor_source(b, NULL));
    char alias[64];
    n = snprintf(alias, sizeof alias, "%s/link.ush", dir);
    CHECK(n > 0 && (size_t)n < sizeof alias);
    CHECK(!symlink("main.ush", alias));
    CHECK(!usp_editor_save(b, alias, false, NULL) && !usp_editor_save(b, alias, true, NULL));
    CHECK(!unlink(alias));
    CHECK(!unlink(path));
    CHECK(!mkfifo(path, 0600));
    CHECK(!usp_editor_save(b, path, false, NULL));
    CHECK(!unlink(path) && !rmdir(dir));
    usp_editor_close(a);
    usp_editor_close(b);
}

int main(void) {
    locale_t numbers = newlocale(LC_NUMERIC_MASK, "", (locale_t)0);
    locale_t previous = numbers ? uselocale(numbers) : (locale_t)0;
    gestures();
    conflicts();
    rebases();
    decimals();
    history_limit();
    edit_limits();
    saves();
    usp_editor_close(NULL);
    if (numbers) {
        CHECK(previous && uselocale(previous) == numbers);
        freelocale(numbers);
    }
    puts("editing passed");
    return 0;
}
