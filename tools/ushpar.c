#define _POSIX_C_SOURCE 200809L
#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#ifdef __FAST_MATH__
#error "ushpar requires deterministic IEEE floating-point semantics"
#endif

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <float.h>
#include <inttypes.h>
#include <locale.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <json-c/json.h>
#include <ushpar/compiler.h>
#include <ushpar/bake.h>
#include <ushpar/edit.h>
#include <ushpar/package.h>
#include <ushpar/player_contract.h>

enum {
    EXIT_OK = 0,
    EXIT_FAILURE_CODE = 1,
    EXIT_USAGE = 2,
};

typedef struct cli_document {
    bool is_package;
    bool is_player;
    usp_package *package;
    char *owned_source;
    const char *source;
    size_t source_size;
    usp_program *program;
    usp_map map;
} cli_document;

typedef struct package_check_ctx {
    bool require_supported_surface;
    bool failed;
    usp_error error;
} package_check_ctx;

typedef struct edit_args {
    const char *path;
    const char *target;
    const char *value;
    const char *expect;
    const char *revision;
} edit_args;

static bool has_ushpack_suffix(const char *path) {
    static const char suffix[] = ".ushpack";
    size_t len = strlen(path);
    size_t slen = sizeof suffix - 1;
    return len >= slen && memcmp(path + len - slen, suffix, slen) == 0;
}

static bool is_help_flag(const char *arg) {
    return strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0;
}

static bool is_space(char c) {
    return c == ' ' || c == '\t';
}

static const char *expr_type_name(usp_expr_type type) {
    static const char *const names[] = {
        [USP_EXPR_SCALAR] = "scalar",
        [USP_EXPR_BOOL] = "bool",
        [USP_EXPR_RGB] = "rgb",
    };
    static_assert(sizeof names / sizeof *names == USP_EXPR_RGB + 1, "expr_type_name table");
    return (unsigned)type <= USP_EXPR_RGB ? names[type] : "unknown";
}

static const char *package_status_code(usp_package_status status) {
    static const char *const names[] = {
        [USP_PACKAGE_OK] = "ok",
        [USP_PACKAGE_INVALID] = "invalid",
        [USP_PACKAGE_LIMIT] = "limit",
        [USP_PACKAGE_SCHEMA_ERROR] = "schema_error",
        [USP_PACKAGE_CORRUPT] = "corrupt",
        [USP_PACKAGE_MEMORY] = "memory",
        [USP_PACKAGE_IO] = "io",
        [USP_PACKAGE_MISSING] = "missing",
        [USP_PACKAGE_CONFLICT] = "conflict",
        [USP_PACKAGE_REJECTED] = "rejected",
        [USP_PACKAGE_DUPLICATE] = "duplicate",
        [USP_PACKAGE_MISNAMED] = "misnamed",
    };
    static_assert(sizeof names / sizeof *names == USP_PACKAGE_MISNAMED + 1, "package_status_code table");
    return (unsigned)status <= USP_PACKAGE_MISNAMED ? names[status] : "unknown";
}

static void print_error(const char *path, const usp_error *error) {
    const char *message = error->message[0] ? error->message : "operation failed";
    if (error->where.line > 0) {
        fprintf(stderr, "ushpar: %s:%" PRIu32 ":%" PRIu32 ": %s\n", path, error->where.line, error->where.column,
                message);
    } else if (path && path[0]) {
        fprintf(stderr, "ushpar: %s: %s\n", path, message);
    } else {
        fprintf(stderr, "ushpar: %s\n", message);
    }
}

static void set_error_text(usp_error *error, const char *message) {
    *error = (usp_error){0};
    int n = snprintf(error->message, sizeof error->message, "%s", message);
    if (n < 0) {
        error->message[0] = '\0';
    }
}

static void print_usage(FILE *out) {
    static const char text[] =
        "Usage: ushpar <command> [args]\n"
        "\n"
        "Commands:\n"
        "  check FILE                                Validate a .ush or .ushpack document\n"
        "  inspect FILE                              Emit machine-readable JSON metadata and spans\n"
        "  compile FILE --symbol NAME [--compact]    Emit a C initializer or compact loader to stdout\n"
        "  set FILE site.param VALUE --expect NUM --revision HASH\n"
        "                                            Atomically update a parameter literal\n"
        "  bind FILE site.prop EXPR --expect OLD --revision HASH\n"
        "                                            Atomically update a binding expression\n"
        "  pack FILE OUT.ushpack                     Validate and create a .ushpack package\n"
        "  unpack FILE.ushpack                       Write package source to stdout\n"
        "  install FILE.ushpack DIR                  Validate player surface and install (create-only)\n"
        "  list DIR [--json]                         Scan installed packages in DIR\n"
        "\n"
        "Options:\n"
        "  -h, --help                                Show this summary\n";
    fputs(text, out);
}

static bool scan_token(const char *line, size_t len, size_t *pos, const char **start, size_t *tok_len) {
    while (*pos < len && is_space(line[*pos])) {
        ++(*pos);
    }
    size_t begin = *pos;
    while (*pos < len && !is_space(line[*pos])) {
        ++(*pos);
    }
    *start = line + begin;
    *tok_len = *pos - begin;
    return *tok_len > 0;
}

static bool token_eq(const char *start, size_t len, const char *literal) {
    return len == strlen(literal) && memcmp(start, literal, len) == 0;
}

static bool source_is_player(const char *source, size_t length) {
    size_t i = 0;
    while (i < length) {
        size_t line_start = i;
        while (i < length && source[i] != '\n') {
            ++i;
        }
        size_t line_end = i;
        if (i < length) {
            ++i;
        }
        if (line_end > line_start && source[line_end - 1] == '\r') {
            --line_end;
        }
        for (size_t j = line_start; j + 1 < line_end; ++j) {
            if (source[j] == '/' && source[j + 1] == '/') {
                line_end = j;
                break;
            }
        }
        size_t pos = 0;
        const char *line = source + line_start;
        size_t line_len = line_end - line_start;
        const char *t0 = NULL;
        const char *t1 = NULL;
        const char *t2 = NULL;
        size_t l0 = 0;
        size_t l1 = 0;
        size_t l2 = 0;
        if (!scan_token(line, line_len, &pos, &t0, &l0)) {
            continue;
        }
        return token_eq(t0, l0, "ushpar") && scan_token(line, line_len, &pos, &t1, &l1) && token_eq(t1, l1, "1") &&
               scan_token(line, line_len, &pos, &t2, &l2) && token_eq(t2, l2, "player");
    }
    return false;
}

static void cli_document_close(cli_document *doc) {
    if (!doc) {
        return;
    }
    free(doc->program);
    free(doc->owned_source);
    usp_package_close(doc->package);
    *doc = (cli_document){0};
}

static bool read_fd_bounded(int fd, size_t initial_cap, char **out_bytes, size_t *out_size, bool *is_ushpack,
                            usp_error *error) {
    static const unsigned char magic[8] = {'U', 'S', 'H', 'P', 'A', 'C', 'K', '\n'};
    size_t cap = initial_cap;
    char *buf = malloc(cap);
    if (!buf) {
        set_error_text(error, "out of memory");
        return false;
    }
    size_t used = 0;
    for (;;) {
        if (used == cap - 1) {
            size_t next = cap <= (USP_PACKAGE_SOURCE_MAX + 2) / 2 ? cap * 2 : USP_PACKAGE_SOURCE_MAX + 2;
            char *grown = realloc(buf, next);
            if (!grown) {
                free(buf);
                set_error_text(error, "out of memory");
                return false;
            }
            buf = grown;
            cap = next;
        }
        ssize_t n = read(fd, buf + used, cap - 1 - used);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            set_error_text(error, strerror(errno));
            free(buf);
            return false;
        }
        if (n == 0) {
            break;
        }
        used += (size_t)n;
        if (used >= sizeof magic && memcmp(buf, magic, sizeof magic) == 0) {
            *is_ushpack = true;
            free(buf);
            return true;
        }
        if (used > USP_PACKAGE_SOURCE_MAX) {
            free(buf);
            set_error_text(error, "source exceeds 1 MiB limit");
            return false;
        }
    }
    buf[used] = '\0';
    *out_bytes = buf;
    *out_size = used;
    *is_ushpack = false;
    return true;
}

static bool read_plain_file(const char *path, char **out_bytes, size_t *out_size, bool *is_ushpack, usp_error *error) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        set_error_text(error, strerror(errno));
        return false;
    }
    struct stat st;
    if (fstat(fd, &st) != 0) {
        set_error_text(error, strerror(errno));
        close(fd);
        return false;
    }
    if (S_ISDIR(st.st_mode)) {
        set_error_text(error, "expected a file, got a directory");
        close(fd);
        return false;
    }
    size_t cap = 4096;
    if (S_ISREG(st.st_mode) && st.st_size > 0 && (uintmax_t)st.st_size <= USP_PACKAGE_SOURCE_MAX) {
        cap = (size_t)st.st_size + 1;
    }
    bool ok = read_fd_bounded(fd, cap, out_bytes, out_size, is_ushpack, error);
    close(fd);
    return ok;
}

static bool cli_load_source(const char *path, cli_document *doc, usp_error *error) {
    *doc = (cli_document){0};
    bool open_as_pkg = has_ushpack_suffix(path);
    if (!open_as_pkg) {
        if (!read_plain_file(path, &doc->owned_source, &doc->source_size, &open_as_pkg, error)) {
            return false;
        }
    }
    if (open_as_pkg) {
        usp_package_status status = usp_package_open(path, &doc->package);
        if (status != USP_PACKAGE_OK) {
            set_error_text(error, usp_package_message(status));
            return false;
        }
        const usp_package_view *view = usp_package_content(doc->package);
        doc->is_package = true;
        doc->source = view->source;
        doc->source_size = view->source_size;
        doc->is_player = strcmp(view->manifest.surface, "player") == 0;
        return true;
    }
    doc->source = doc->owned_source;
    doc->is_player = source_is_player(doc->source, doc->source_size);
    return true;
}

static bool check_player(const usp_program *program, const usp_map *map, usp_error *error) {
    const usp_provider *provider = gw_crystal_provider();
    const char *capabilities[] = {"crystal"};
    usp_registry registry = {0};
    if (!usp_registry_freeze(&registry, provider, 1, capabilities, 1, error)) {
        return false;
    }
    for (size_t i = 0; i < program->site_count; ++i) {
        usp_instance resolved;
        if (gw_is_crystal(program, i) && !usp_registry_bind(&registry, provider->owner, provider->contract->version,
                                                            program, map, i, &resolved, error)) {
            return false;
        }
    }
    return gw_validate(program, NULL, error);
}

static bool cli_load_validated(const char *path, cli_document *doc, usp_error *error) {
    if (!cli_load_source(path, doc, error)) {
        return false;
    }
    doc->program = calloc(1, sizeof *doc->program);
    if (!doc->program) {
        set_error_text(error, "out of memory");
        cli_document_close(doc);
        return false;
    }
    size_t sig_count = 0;
    const usp_signal *signals = doc->is_player ? gw_signals(&sig_count) : NULL;
    if (!usp_compile(doc->source, doc->source_size, signals, sig_count, doc->program, &doc->map, error)) {
        cli_document_close(doc);
        return false;
    }
    if (doc->is_package) {
        const usp_package_view *view = usp_package_content(doc->package);
        if (!usp_manifest_equal(&doc->program->manifest, &view->manifest)) {
            set_error_text(error, "package manifest does not match embedded source");
            cli_document_close(doc);
            return false;
        }
    }
    if (doc->is_player && !check_player(doc->program, &doc->map, error)) {
        if (!error->message[0]) {
            set_error_text(error, "player surface validation failed");
        }
        cli_document_close(doc);
        return false;
    }
    return true;
}

static bool validate_package_cb(const usp_package_view *view, void *raw_ctx) {
    package_check_ctx *ctx = raw_ctx;
    ctx->failed = false;
    ctx->error = (usp_error){0};

    bool is_player = strcmp(view->manifest.surface, "player") == 0;
    if (ctx->require_supported_surface && !is_player) {
        set_error_text(&ctx->error, "unsupported surface for install (only 'player' is supported)");
        ctx->failed = true;
        return false;
    }
    usp_program *program = calloc(1, sizeof *program);
    if (!program) {
        set_error_text(&ctx->error, "out of memory");
        ctx->failed = true;
        return false;
    }
    size_t sig_count = 0;
    const usp_signal *signals = is_player ? gw_signals(&sig_count) : NULL;
    bool ok = usp_compile(view->source, view->source_size, signals, sig_count, program, NULL, &ctx->error);
    if (ok && !usp_manifest_equal(&program->manifest, &view->manifest)) {
        set_error_text(&ctx->error, "package manifest does not match embedded source");
        ok = false;
    }
    if (ok && is_player && !check_player(program, NULL, &ctx->error)) {
        if (!ctx->error.message[0]) {
            set_error_text(&ctx->error, "player surface validation failed");
        }
        ok = false;
    }
    free(program);
    ctx->failed = !ok;
    return ok;
}

static bool format_double(double value, char *buf, size_t size) {
    if (value == 0 && signbit(value)) {
        if (size < sizeof "-0.0") {
            return false;
        }
        memcpy(buf, "-0.0", sizeof "-0.0");
        return true;
    }
    locale_t numeric = newlocale(LC_NUMERIC_MASK, "C", (locale_t)0);
    if (!numeric) {
        return false;
    }
    locale_t old = uselocale(numeric);
    bool ok = false;
    if (old) {
        for (int precision = 6; precision <= DBL_DECIMAL_DIG; ++precision) {
            int n = snprintf(buf, size, "%.*g", precision, value);
            if (n <= 0 || (size_t)n >= size) {
                break;
            }
            if (strtod(buf, NULL) == value) {
                ok = true;
                break;
            }
        }
        uselocale(old);
    }
    freelocale(numeric);
    return ok;
}

static bool parse_finite_double(const char *text, double *out) {
    if (!text || !text[0] || text[0] == ' ' || text[0] == '\t' || text[0] == '\n' || text[0] == '\r') {
        return false;
    }
    for (const char *p = text; *p; ++p) {
        if (*p == 'x' || *p == 'X') {
            return false;
        }
    }
    locale_t numeric = newlocale(LC_NUMERIC_MASK, "C", (locale_t)0);
    if (!numeric) {
        return false;
    }
    locale_t old = uselocale(numeric);
    bool ok = false;
    if (old) {
        errno = 0;
        char *end = NULL;
        double val = strtod(text, &end);
        if ((errno == 0 || (errno == ERANGE && val != 0)) && end && end != text && *end == '\0' && isfinite(val)) {
            *out = val;
            ok = true;
        }
        uselocale(old);
    }
    freelocale(numeric);
    return ok;
}

static bool parse_revision_hash(const char *text, uint64_t *out) {
    if (!text) {
        return false;
    }
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text += 2;
    }
    if (strlen(text) != 16) {
        return false;
    }
    uint64_t value = 0;
    for (size_t i = 0; i < 16; ++i) {
        char c = text[i];
        uint64_t digit = 0;
        if (c >= '0' && c <= '9') {
            digit = (uint64_t)(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = (uint64_t)(10 + (c - 'a'));
        } else if (c >= 'A' && c <= 'F') {
            digit = (uint64_t)(10 + (c - 'A'));
        } else {
            return false;
        }
        value = (value << 4) | digit;
    }
    *out = value;
    return true;
}

static bool split_target(const char *target, char site[USP_NAME], char prop[USP_NAME]) {
    if (!target) {
        return false;
    }
    const char *dot = strchr(target, '.');
    if (!dot || strchr(dot + 1, '.')) {
        return false;
    }
    size_t site_len = (size_t)(dot - target);
    size_t prop_len = strlen(dot + 1);
    if (!site_len || site_len >= USP_NAME || !prop_len || prop_len >= USP_NAME) {
        return false;
    }
    memcpy(site, target, site_len);
    site[site_len] = '\0';
    memcpy(prop, dot + 1, prop_len + 1);
    return true;
}

/* Always consumes ownership of val on both success and failure. */
static bool json_put(struct json_object *obj, const char *key, struct json_object *val) {
    if (!val) {
        return false;
    }
    if (json_object_object_add(obj, key, val) != 0) {
        json_object_put(val);
        return false;
    }
    return true;
}

/* Always consumes ownership of val on both success and failure. */
static bool json_push(struct json_object *arr, struct json_object *val) {
    if (!val) {
        return false;
    }
    if (json_object_array_add(arr, val) != 0) {
        json_object_put(val);
        return false;
    }
    return true;
}

static struct json_object *json_number(double value) {
    char text[DBL_DECIMAL_DIG + 16];
    if (format_double(value, text, sizeof text)) {
        return json_object_new_double_s(value, text);
    }
    return json_object_new_double(value);
}

static struct json_object *json_span(usp_span span) {
    struct json_object *obj = json_object_new_object();
    if (!obj) {
        return NULL;
    }
    if (!json_put(obj, "offset", json_object_new_uint64(span.offset)) ||
        !json_put(obj, "length", json_object_new_uint64(span.length)) ||
        !json_put(obj, "line", json_object_new_uint64(span.line)) ||
        !json_put(obj, "column", json_object_new_uint64(span.column))) {
        json_object_put(obj);
        return NULL;
    }
    return obj;
}

static struct json_object *json_string_list(const char items[][USP_NAME], size_t count) {
    struct json_object *arr = json_object_new_array_ext((int)count);
    if (!arr) {
        return NULL;
    }
    for (size_t i = 0; i < count; ++i) {
        if (!json_push(arr, json_object_new_string(items[i]))) {
            json_object_put(arr);
            return NULL;
        }
    }
    return arr;
}

static struct json_object *json_header_spans(const usp_map *map) {
    struct json_object *obj = json_object_new_object();
    if (!obj) {
        return NULL;
    }
    if (!json_put(obj, "id", json_span(map->id)) || !json_put(obj, "title", json_span(map->title))) {
        json_object_put(obj);
        return NULL;
    }
    return obj;
}

static struct json_object *json_capabilities(const usp_manifest *m) {
    struct json_object *obj = json_object_new_object();
    if (!obj) {
        return NULL;
    }
    if (!json_put(obj, "required", json_string_list(m->required, m->required_count)) ||
        !json_put(obj, "preferred", json_string_list(m->preferred, m->preferred_count))) {
        json_object_put(obj);
        return NULL;
    }
    return obj;
}

static struct json_object *json_binding_deps(const usp_program *program, const usp_expr *expr) {
    struct json_object *deps = json_object_new_array_ext(expr->dep_count);
    if (!deps) {
        return NULL;
    }
    for (uint16_t i = 0; i < expr->dep_count; ++i) {
        uint16_t input = expr->deps[i];
        struct json_object *dep = json_object_new_object();
        bool ok = dep != NULL;
        if (ok && input < program->signal_count) {
            const usp_signal *sig = &program->signal_specs[input];
            ok = json_put(dep, "kind", json_object_new_string("signal")) &&
                 json_put(dep, "name", json_object_new_string(sig->name)) &&
                 json_put(dep, "type", json_object_new_string(expr_type_name(sig->type)));
        } else if (ok) {
            uint16_t pidx = (uint16_t)(input - program->signal_count);
            const usp_param *param = &program->params[pidx];
            const usp_site *site = &program->sites[param->site];
            char full[USP_NAME * 2];
            int n = snprintf(full, sizeof full, "%s.%s", site->name, param->name);
            ok = n > 0 && (size_t)n < sizeof full && json_put(dep, "kind", json_object_new_string("param")) &&
                 json_put(dep, "name", json_object_new_string(full)) &&
                 json_put(dep, "site", json_object_new_string(site->name)) &&
                 json_put(dep, "param", json_object_new_string(param->name)) &&
                 json_put(dep, "type", json_object_new_string("scalar"));
        }
        if (!ok) {
            json_object_put(dep);
            json_object_put(deps);
            return NULL;
        }
        if (!json_push(deps, dep)) {
            json_object_put(deps);
            return NULL;
        }
    }
    return deps;
}

static struct json_object *json_site_params(const cli_document *doc, uint16_t site_index) {
    const usp_program *program = doc->program;
    const usp_site *site = &program->sites[site_index];
    struct json_object *arr = json_object_new_array();
    if (!arr) {
        return NULL;
    }
    for (uint16_t i = 0; i < program->param_count; ++i) {
        const usp_param *param = &program->params[i];
        if (param->site != site_index) {
            continue;
        }
        char target[USP_NAME * 2];
        int n = snprintf(target, sizeof target, "%s.%s", site->name, param->name);
        struct json_object *item = json_object_new_object();
        bool ok =
            item && n > 0 && (size_t)n < sizeof target && json_put(item, "name", json_object_new_string(param->name)) &&
            json_put(item, "target", json_object_new_string(target)) &&
            json_put(item, "type", json_object_new_string("scalar")) &&
            json_put(item, "value", json_number(param->value)) && json_put(item, "min", json_number(param->minimum)) &&
            json_put(item, "max", json_number(param->maximum)) && json_put(item, "span", json_span(doc->map.params[i]));
        if (!ok) {
            json_object_put(item);
            json_object_put(arr);
            return NULL;
        }
        if (!json_push(arr, item)) {
            json_object_put(arr);
            return NULL;
        }
    }
    return arr;
}

static struct json_object *json_site_bindings(const cli_document *doc, uint16_t site_index) {
    const usp_program *program = doc->program;
    const usp_site *site = &program->sites[site_index];
    struct json_object *arr = json_object_new_array();
    if (!arr) {
        return NULL;
    }
    for (uint16_t i = 0; i < program->binding_count; ++i) {
        const usp_binding *binding = &program->bindings[i];
        if (binding->site != site_index) {
            continue;
        }
        usp_span span = doc->map.bindings[i];
        char target[USP_NAME * 2];
        int n = snprintf(target, sizeof target, "%s.%s", site->name, binding->name);
        struct json_object *item = json_object_new_object();
        bool ok =
            item && n > 0 && (size_t)n < sizeof target &&
            json_put(item, "name", json_object_new_string(binding->name)) &&
            json_put(item, "target", json_object_new_string(target)) &&
            json_put(item, "type", json_object_new_string(expr_type_name(binding->expr.type))) &&
            json_put(item, "expression", json_object_new_string_len(doc->source + span.offset, (int)span.length)) &&
            json_put(item, "span", json_span(span)) &&
            json_put(item, "deps", json_binding_deps(program, &binding->expr));
        if (!ok) {
            json_object_put(item);
            json_object_put(arr);
            return NULL;
        }
        if (!json_push(arr, item)) {
            json_object_put(arr);
            return NULL;
        }
    }
    return arr;
}

static struct json_object *json_crystal(void) {
    const usp_provider *provider = gw_crystal_provider();
    const usp_contract *c = provider->contract;
    struct json_object *object = json_object_new_object();
    struct json_object *props = json_object_new_object();
    if (!object || !props || !json_put(object, "owner", json_object_new_string(provider->owner)) ||
        !json_put(object, "version", json_object_new_uint64(c->version)) ||
        !json_put(object, "role", json_object_new_string(c->role))) {
        json_object_put(props);
        json_object_put(object);
        return NULL;
    }
    if (!json_put(object, "fields", props)) {
        json_object_put(object);
        return NULL;
    }
    for (size_t i = 0; i < c->field_count; ++i) {
        const usp_field *field = &c->fields[i];
        struct json_object *prop = json_object_new_object();
        if (!prop || !json_put(props, field->name, prop)) {
            json_object_put(object);
            return NULL;
        }
        if (!json_put(prop, "unit", json_object_new_string(field->unit)) ||
            !json_put(prop, "type", json_object_new_string(expr_type_name(field->initial.type))) ||
            !json_put(prop, "minimum", json_number(field->minimum)) ||
            !json_put(prop, "maximum", json_number(field->maximum)) ||
            !json_put(prop, "default",
                      field->presence == USP_HOST_DEFAULT ? json_object_new_string("host")
                                                          : json_number(field->initial.scalar)) ||
            !json_put(prop, "host_clamps_expression", json_object_new_boolean(field->host_clamps_expression)) ||
            !json_put(prop, "signal_mask", json_object_new_uint64(field->permitted_signals))) {
            json_object_put(object);
            return NULL;
        }
    }
    return object;
}

static struct json_object *json_sites(const cli_document *doc) {
    const usp_program *program = doc->program;
    struct json_object *arr = json_object_new_array_ext(program->site_count);
    if (!arr) {
        return NULL;
    }
    for (uint16_t i = 0; i < program->site_count; ++i) {
        const usp_site *site = &program->sites[i];
        struct json_object *item = json_object_new_object();
        bool ok = item && json_put(item, "name", json_object_new_string(site->name)) &&
                  json_put(item, "kind", json_object_new_string(site->kind)) &&
                  json_put(item, "span", json_span(doc->map.sites[i])) &&
                  json_put(item, "params", json_site_params(doc, i)) &&
                  json_put(item, "bindings", json_site_bindings(doc, i)) &&
                  (!doc->is_player || !gw_is_crystal(program, i) || json_put(item, "contract", json_crystal()));
        if (!ok) {
            json_object_put(item);
            json_object_put(arr);
            return NULL;
        }
        if (!json_push(arr, item)) {
            json_object_put(arr);
            return NULL;
        }
    }
    return arr;
}

static struct json_object *json_signals(const usp_program *program) {
    struct json_object *arr = json_object_new_array_ext(program->signal_count);
    if (!arr) {
        return NULL;
    }
    for (uint16_t i = 0; i < program->signal_count; ++i) {
        struct json_object *item = json_object_new_object();
        bool ok = item && json_put(item, "name", json_object_new_string(program->signal_specs[i].name)) &&
                  json_put(item, "type", json_object_new_string(expr_type_name(program->signal_specs[i].type)));
        if (!ok) {
            json_object_put(item);
            json_object_put(arr);
            return NULL;
        }
        if (!json_push(arr, item)) {
            json_object_put(arr);
            return NULL;
        }
    }
    return arr;
}

static struct json_object *json_resources(const cli_document *doc) {
    struct json_object *arr = json_object_new_array();
    if (!arr || !doc->is_package) {
        return arr;
    }
    const usp_package_view *view = usp_package_content(doc->package);
    for (size_t i = 0; i < view->resource_count; ++i) {
        const usp_package_resource *res = &view->resources[i];
        struct json_object *item = json_object_new_object();
        bool ok = item && json_put(item, "name", json_object_new_string(res->name)) &&
                  json_put(item, "width", json_object_new_uint64(res->width)) &&
                  json_put(item, "height", json_object_new_uint64(res->height)) &&
                  json_put(item, "bytes", json_object_new_uint64(res->size));
        if (!ok) {
            json_object_put(item);
            json_object_put(arr);
            return NULL;
        }
        if (!json_push(arr, item)) {
            json_object_put(arr);
            return NULL;
        }
    }
    return arr;
}

static struct json_object *build_inspect_json(const cli_document *doc) {
    const usp_manifest *m = &doc->program->manifest;
    char hash_hex[17];
    snprintf(hash_hex, sizeof hash_hex, "%016" PRIx64, doc->map.hash);

    struct json_object *root = json_object_new_object();
    if (!root) {
        return NULL;
    }
    bool ok = json_put(root, "format", json_object_new_string(doc->is_package ? "ushpack" : "ush")) &&
              json_put(root, "hash", json_object_new_string(hash_hex)) &&
              json_put(root, "schema", json_object_new_uint64(m->schema)) &&
              json_put(root, "surface", json_object_new_string(m->surface)) &&
              json_put(root, "id", json_object_new_string(m->id)) &&
              json_put(root, "title", json_object_new_string(m->title)) &&
              json_put(root, "version", json_object_new_uint64(m->version)) &&
              json_put(root, "spans", json_header_spans(&doc->map)) &&
              json_put(root, "capabilities", json_capabilities(m)) &&
              json_put(root, "signals", json_signals(doc->program)) && json_put(root, "sites", json_sites(doc)) &&
              json_put(root, "resources", json_resources(doc));
    if (!ok) {
        json_object_put(root);
        return NULL;
    }
    return root;
}

static int write_json_stdout(struct json_object *obj) {
    const char *text = json_object_to_json_string_ext(obj, JSON_C_TO_STRING_PRETTY | JSON_C_TO_STRING_NOSLASHESCAPE);
    if (!text || fputs(text, stdout) == EOF || fputc('\n', stdout) == EOF || fflush(stdout) != 0 || ferror(stdout)) {
        fprintf(stderr, "ushpar: failed writing JSON output\n");
        return EXIT_FAILURE_CODE;
    }
    return EXIT_OK;
}

static bool take_long_opt(const char *arg, const char *name, int *index, int argc, char **argv, const char **slot,
                          bool *matched, bool *bad_usage) {
    size_t nlen = strlen(name);
    if (strcmp(arg, name) == 0) {
        *matched = true;
        if (*slot || *index + 1 >= argc) {
            *bad_usage = true;
            return false;
        }
        *slot = argv[++(*index)];
        return true;
    }
    if (strncmp(arg, name, nlen) == 0 && arg[nlen] == '=') {
        *matched = true;
        if (*slot) {
            *bad_usage = true;
            return false;
        }
        *slot = arg + nlen + 1;
        return true;
    }
    return false;
}

static int cmd_check(int argc, char **argv) {
    if (argc == 1 && is_help_flag(argv[0])) {
        fprintf(stdout, "Usage: ushpar check FILE\n");
        return EXIT_OK;
    }
    if (argc != 1 || argv[0][0] == '\0') {
        fprintf(stderr, "ushpar: usage: ushpar check FILE\n");
        return EXIT_USAGE;
    }
    cli_document doc = {0};
    usp_error err = {0};
    if (!cli_load_validated(argv[0], &doc, &err)) {
        print_error(argv[0], &err);
        return EXIT_FAILURE_CODE;
    }
    const usp_manifest *m = &doc.program->manifest;
    int rc = EXIT_OK;
    if (printf("ok %s/%s v%" PRIu32 " %016" PRIx64 "\n", m->surface, m->id, m->version, doc.map.hash) < 0 ||
        fflush(stdout) != 0 || ferror(stdout)) {
        fprintf(stderr, "ushpar: failed writing output\n");
        rc = EXIT_FAILURE_CODE;
    }
    cli_document_close(&doc);
    return rc;
}

static int cmd_inspect(int argc, char **argv) {
    if (argc == 1 && is_help_flag(argv[0])) {
        fprintf(stdout, "Usage: ushpar inspect FILE\n");
        return EXIT_OK;
    }
    if (argc != 1 || argv[0][0] == '\0') {
        fprintf(stderr, "ushpar: usage: ushpar inspect FILE\n");
        return EXIT_USAGE;
    }
    cli_document doc = {0};
    usp_error err = {0};
    if (!cli_load_validated(argv[0], &doc, &err)) {
        print_error(argv[0], &err);
        return EXIT_FAILURE_CODE;
    }
    struct json_object *root = build_inspect_json(&doc);
    cli_document_close(&doc);
    if (!root) {
        fprintf(stderr, "ushpar: out of memory building JSON\n");
        return EXIT_FAILURE_CODE;
    }
    int rc = write_json_stdout(root);
    json_object_put(root);
    return rc;
}

static int cmd_compile(int argc, char **argv) {
    const char *path = NULL;
    const char *symbol = NULL;
    bool positional_only = false, compact = false;
    for (int i = 0; i < argc; ++i) {
        const char *arg = argv[i];
        if (!positional_only && is_help_flag(arg)) {
            fprintf(stdout, "Usage: ushpar compile FILE --symbol NAME [--compact]\n");
            return EXIT_OK;
        }
        bool matched = false;
        bool bad = false;
        if (!positional_only && !compact && !strcmp(arg, "--compact")) {
            compact = true;
        } else if (!positional_only && strcmp(arg, "--") == 0) {
            positional_only = true;
        } else if (!positional_only &&
                   (take_long_opt(arg, "--symbol", &i, argc, argv, &symbol, &matched, &bad) || matched)) {
            if (bad) {
                fprintf(stderr, "ushpar: usage: ushpar compile FILE --symbol NAME [--compact]\n");
                return EXIT_USAGE;
            }
        } else if (!positional_only && strncmp(arg, "--", 2) == 0) {
            fprintf(stderr, "ushpar: unknown option '%s'\n", arg);
            return EXIT_USAGE;
        } else if (!path) {
            path = arg;
        } else {
            fprintf(stderr, "ushpar: unexpected argument '%s'\n", arg);
            return EXIT_USAGE;
        }
    }
    if (!path || !path[0] || !symbol || !symbol[0]) {
        fprintf(stderr, "ushpar: usage: ushpar compile FILE --symbol NAME [--compact]\n");
        return EXIT_USAGE;
    }

    cli_document doc = {0};
    usp_error err = {0};
    if (!cli_load_validated(path, &doc, &err)) {
        print_error(path, &err);
        return EXIT_FAILURE_CODE;
    }
    bool ok = compact ? usp_bake_c(stdout, doc.program, symbol) : usp_emit_c(stdout, doc.program, symbol);
    if (ok && (fflush(stdout) != 0 || ferror(stdout))) {
        ok = false;
    }
    if (!ok) {
        fprintf(stderr, "ushpar: %s: %s\n", path, ferror(stdout) ? "failed writing C output" : "invalid C symbol name");
    }
    cli_document_close(&doc);
    return ok ? EXIT_OK : EXIT_FAILURE_CODE;
}

static bool parse_edit_args(int argc, char **argv, const char *usage, edit_args *out, int *exit_code) {
    *out = (edit_args){0};
    bool positional_only = false;
    int pos = 0;
    for (int i = 0; i < argc; ++i) {
        const char *arg = argv[i];
        if (!positional_only && is_help_flag(arg)) {
            fprintf(stdout, "%s\n", usage);
            *exit_code = EXIT_OK;
            return false;
        }
        bool matched = false;
        bool bad = false;
        if (!positional_only && strcmp(arg, "--") == 0) {
            positional_only = true;
        } else if (!positional_only &&
                   (take_long_opt(arg, "--expect", &i, argc, argv, &out->expect, &matched, &bad) || matched ||
                    take_long_opt(arg, "--revision", &i, argc, argv, &out->revision, &matched, &bad) || matched)) {
            if (bad) {
                fprintf(stderr, "ushpar: %s\n", usage);
                *exit_code = EXIT_USAGE;
                return false;
            }
        } else if (!positional_only && strncmp(arg, "--", 2) == 0) {
            fprintf(stderr, "ushpar: unknown option '%s'\n", arg);
            *exit_code = EXIT_USAGE;
            return false;
        } else if (pos == 0) {
            out->path = arg;
            ++pos;
        } else if (pos == 1) {
            out->target = arg;
            ++pos;
        } else if (pos == 2) {
            out->value = arg;
            ++pos;
        } else {
            fprintf(stderr, "ushpar: unexpected argument '%s'\n", arg);
            *exit_code = EXIT_USAGE;
            return false;
        }
    }
    if (pos != 3 || !out->expect || !out->revision) {
        fprintf(stderr, "ushpar: %s\n", usage);
        *exit_code = EXIT_USAGE;
        return false;
    }
    return true;
}

static bool save_edited_package(const char *path, const cli_document *doc, const usp_editor *editor, usp_error *error) {
    const usp_package_view *orig = usp_package_content(doc->package);
    size_t new_len = 0;
    const char *new_src = usp_editor_source(editor, &new_len);
    usp_package_view next = {
        .manifest = usp_editor_program(editor)->manifest,
        .source = new_src,
        .source_size = new_len,
        .resource_count = orig->resource_count,
    };
    for (size_t i = 0; i < orig->resource_count; ++i) {
        next.resources[i] = orig->resources[i];
    }
    usp_package *updated = NULL;
    usp_package_status status = usp_package_pack(&next, &updated);
    if (status != USP_PACKAGE_OK) {
        set_error_text(error, usp_package_message(status));
        return false;
    }
    package_check_ctx ctx = {.require_supported_surface = false};
    status = usp_package_export(path, updated, doc->package, validate_package_cb, &ctx);
    usp_package_close(updated);
    if (status == USP_PACKAGE_REJECTED && ctx.failed) {
        *error = ctx.error;
        return false;
    }
    if (status != USP_PACKAGE_OK) {
        set_error_text(error, usp_package_message(status));
        return false;
    }
    return true;
}

static int apply_single_edit(const edit_args *args, const usp_edit *edit, uint64_t revision) {
    cli_document doc = {0};
    usp_error err = {0};
    if (!cli_load_source(args->path, &doc, &err)) {
        print_error(args->path, &err);
        return EXIT_FAILURE_CODE;
    }
    if (doc.is_package && !has_ushpack_suffix(args->path)) {
        set_error_text(&err, "package path must end with .ushpack");
        print_error(args->path, &err);
        cli_document_close(&doc);
        return EXIT_FAILURE_CODE;
    }

    size_t sig_count = 0;
    const usp_signal *signals = doc.is_player ? gw_signals(&sig_count) : NULL;
    usp_edit_validate validate = doc.is_player ? gw_validate : NULL;
    usp_editor *editor = usp_editor_open(doc.source, doc.source_size, signals, sig_count, validate, NULL, &err);
    if (!editor) {
        print_error(args->path, &err);
        cli_document_close(&doc);
        return EXIT_FAILURE_CODE;
    }

    bool ok = true;
    if (doc.is_package) {
        const usp_package_view *view = usp_package_content(doc.package);
        if (!usp_manifest_equal(&usp_editor_program(editor)->manifest, &view->manifest)) {
            set_error_text(&err, "package manifest does not match embedded source");
            ok = false;
        }
    }
    if (ok) {
        ok = usp_editor_apply(editor, revision, edit, 1, NULL, &err);
    }
    if (ok) {
        ok = doc.is_package ? save_edited_package(args->path, &doc, editor, &err)
                            : usp_editor_save(editor, args->path, false, &err);
    }
    if (!ok) {
        print_error(args->path, &err);
        usp_editor_close(editor);
        cli_document_close(&doc);
        return EXIT_FAILURE_CODE;
    }

    uint64_t next_rev = usp_editor_revision(editor);
    usp_editor_close(editor);
    cli_document_close(&doc);
    if (printf("%016" PRIx64 "\n", next_rev) < 0 || fflush(stdout) != 0 || ferror(stdout)) {
        fprintf(stderr, "ushpar: failed writing revision output\n");
        return EXIT_FAILURE_CODE;
    }
    return EXIT_OK;
}

static int cmd_set(int argc, char **argv) {
    static const char usage[] = "Usage: ushpar set FILE site.param VALUE --expect NUMBER --revision HASH";
    edit_args args = {0};
    int code = EXIT_OK;
    if (!parse_edit_args(argc, argv, usage, &args, &code)) {
        return code;
    }
    char site[USP_NAME];
    char param[USP_NAME];
    double value = 0.0;
    double expected = 0.0;
    uint64_t revision = 0;
    if (!split_target(args.target, site, param)) {
        fprintf(stderr, "ushpar: invalid target '%s' (expected site.param)\n", args.target);
        return EXIT_USAGE;
    }
    if (!parse_finite_double(args.value, &value)) {
        fprintf(stderr, "ushpar: invalid numeric value '%s'\n", args.value);
        return EXIT_USAGE;
    }
    if (!parse_finite_double(args.expect, &expected)) {
        fprintf(stderr, "ushpar: invalid --expect number '%s'\n", args.expect);
        return EXIT_USAGE;
    }
    if (!parse_revision_hash(args.revision, &revision)) {
        fprintf(stderr, "ushpar: invalid --revision hash '%s' (expected 16 hex digits)\n", args.revision);
        return EXIT_USAGE;
    }
    usp_edit edit = {
        .site = site,
        .name = param,
        .kind = USP_EDIT_PARAM,
        .param = {.expected = expected, .value = value},
    };
    return apply_single_edit(&args, &edit, revision);
}

static int cmd_bind(int argc, char **argv) {
    static const char usage[] = "Usage: ushpar bind FILE site.prop EXPRESSION --expect OLD --revision HASH";
    edit_args args = {0};
    int code = EXIT_OK;
    if (!parse_edit_args(argc, argv, usage, &args, &code)) {
        return code;
    }
    char site[USP_NAME];
    char prop[USP_NAME];
    uint64_t revision = 0;
    if (!split_target(args.target, site, prop)) {
        fprintf(stderr, "ushpar: invalid target '%s' (expected site.prop)\n", args.target);
        return EXIT_USAGE;
    }
    if (!parse_revision_hash(args.revision, &revision)) {
        fprintf(stderr, "ushpar: invalid --revision hash '%s' (expected 16 hex digits)\n", args.revision);
        return EXIT_USAGE;
    }
    usp_edit edit = {
        .site = site,
        .name = prop,
        .kind = USP_EDIT_BINDING,
        .binding =
            {
                .expected = args.expect,
                .value = args.value,
                .expected_length = strlen(args.expect),
                .length = strlen(args.value),
            },
    };
    return apply_single_edit(&args, &edit, revision);
}

static int cmd_pack(int argc, char **argv) {
    if (argc == 1 && is_help_flag(argv[0])) {
        fprintf(stdout, "Usage: ushpar pack FILE OUT.ushpack\n");
        return EXIT_OK;
    }
    if (argc != 2 || !argv[0][0] || !argv[1][0]) {
        fprintf(stderr, "ushpar: usage: ushpar pack FILE OUT.ushpack\n");
        return EXIT_USAGE;
    }
    cli_document doc = {0};
    usp_error err = {0};
    if (!cli_load_validated(argv[0], &doc, &err)) {
        print_error(argv[0], &err);
        return EXIT_FAILURE_CODE;
    }
    usp_package_view view = {
        .manifest = doc.program->manifest,
        .source = doc.source,
        .source_size = doc.source_size,
    };
    if (doc.is_package) {
        const usp_package_view *orig = usp_package_content(doc.package);
        view.resource_count = orig->resource_count;
        for (size_t i = 0; i < orig->resource_count; ++i) {
            view.resources[i] = orig->resources[i];
        }
    }
    usp_package *pkg = NULL;
    usp_package_status status = usp_package_pack(&view, &pkg);
    if (status != USP_PACKAGE_OK) {
        fprintf(stderr, "ushpar: %s: %s\n", argv[0], usp_package_message(status));
        cli_document_close(&doc);
        return EXIT_FAILURE_CODE;
    }
    package_check_ctx ctx = {.require_supported_surface = false};
    status = usp_package_export(argv[1], pkg, NULL, validate_package_cb, &ctx);
    usp_package_close(pkg);
    if (status == USP_PACKAGE_REJECTED && ctx.failed) {
        print_error(argv[0], &ctx.error);
        cli_document_close(&doc);
        return EXIT_FAILURE_CODE;
    }
    if (status != USP_PACKAGE_OK) {
        fprintf(stderr, "ushpar: %s: %s\n", argv[1], usp_package_message(status));
        cli_document_close(&doc);
        return EXIT_FAILURE_CODE;
    }
    int rc = EXIT_OK;
    if (printf("packed %s (%s/%s v%" PRIu32 ")\n", argv[1], doc.program->manifest.surface, doc.program->manifest.id,
               doc.program->manifest.version) < 0 ||
        fflush(stdout) != 0 || ferror(stdout)) {
        fprintf(stderr, "ushpar: failed writing output\n");
        rc = EXIT_FAILURE_CODE;
    }
    cli_document_close(&doc);
    return rc;
}

static int cmd_unpack(int argc, char **argv) {
    if (argc == 1 && is_help_flag(argv[0])) {
        fprintf(stdout, "Usage: ushpar unpack FILE.ushpack\n");
        return EXIT_OK;
    }
    if (argc != 1 || !argv[0][0]) {
        fprintf(stderr, "ushpar: usage: ushpar unpack FILE.ushpack\n");
        return EXIT_USAGE;
    }
    usp_package *pkg = NULL;
    usp_package_status status = usp_package_open(argv[0], &pkg);
    if (status != USP_PACKAGE_OK) {
        fprintf(stderr, "ushpar: %s: %s\n", argv[0], usp_package_message(status));
        return EXIT_FAILURE_CODE;
    }
    const usp_package_view *view = usp_package_content(pkg);
    int rc = EXIT_OK;
    if ((view->source_size > 0 && fwrite(view->source, 1, view->source_size, stdout) != view->source_size) ||
        fflush(stdout) != 0 || ferror(stdout)) {
        fprintf(stderr, "ushpar: failed writing unpacked source\n");
        rc = EXIT_FAILURE_CODE;
    }
    usp_package_close(pkg);
    return rc;
}

static int cmd_install(int argc, char **argv) {
    if (argc == 1 && is_help_flag(argv[0])) {
        fprintf(stdout, "Usage: ushpar install FILE.ushpack DIR\n");
        return EXIT_OK;
    }
    if (argc != 2 || !argv[0][0] || !argv[1][0]) {
        fprintf(stderr, "ushpar: usage: ushpar install FILE.ushpack DIR\n");
        return EXIT_USAGE;
    }
    usp_package *pkg = NULL;
    usp_package_status status = usp_package_open(argv[0], &pkg);
    if (status != USP_PACKAGE_OK) {
        fprintf(stderr, "ushpar: %s: %s\n", argv[0], usp_package_message(status));
        return EXIT_FAILURE_CODE;
    }
    package_check_ctx ctx = {.require_supported_surface = true};
    status = usp_package_install(argv[1], pkg, NULL, validate_package_cb, &ctx);
    if (status == USP_PACKAGE_REJECTED && ctx.failed) {
        print_error(argv[0], &ctx.error);
        usp_package_close(pkg);
        return EXIT_FAILURE_CODE;
    }
    if (status != USP_PACKAGE_OK) {
        fprintf(stderr, "ushpar: %s: %s\n", argv[1], usp_package_message(status));
        usp_package_close(pkg);
        return EXIT_FAILURE_CODE;
    }
    const usp_manifest *m = &usp_package_content(pkg)->manifest;
    size_t dlen = strlen(argv[1]);
    const char *sep = (dlen > 0 && argv[1][dlen - 1] == '/') ? "" : "/";
    int rc = EXIT_OK;
    if (printf("%s%s%s.ushpack\n", argv[1], sep, m->id) < 0 || fflush(stdout) != 0 || ferror(stdout)) {
        fprintf(stderr, "ushpar: failed writing output\n");
        rc = EXIT_FAILURE_CODE;
    }
    usp_package_close(pkg);
    return rc;
}

static struct json_object *json_catalog_entries(const usp_catalog *catalog) {
    struct json_object *entries = json_object_new_array_ext((int)catalog->count);
    if (!entries) {
        return NULL;
    }
    for (size_t i = 0; i < catalog->count; ++i) {
        const usp_catalog_entry *e = &catalog->entries[i];
        struct json_object *item = json_object_new_object();
        bool ok = item && json_put(item, "filename", json_object_new_string(e->filename)) &&
                  json_put(item, "status", json_object_new_string(package_status_code(e->status))) &&
                  json_put(item, "message", json_object_new_string(usp_package_message(e->status)));
        if (ok && e->manifest.id[0]) {
            ok = json_put(item, "id", json_object_new_string(e->manifest.id)) &&
                 json_put(item, "surface", json_object_new_string(e->manifest.surface)) &&
                 json_put(item, "version", json_object_new_uint64(e->manifest.version)) &&
                 json_put(item, "title", json_object_new_string(e->manifest.title));
        }
        if (!ok) {
            json_object_put(item);
            json_object_put(entries);
            return NULL;
        }
        if (!json_push(entries, item)) {
            json_object_put(entries);
            return NULL;
        }
    }
    return entries;
}

static int print_catalog_json(const char *dir, const usp_catalog *catalog) {
    struct json_object *root = json_object_new_object();
    if (!root || !json_put(root, "directory", json_object_new_string(dir)) ||
        !json_put(root, "entries", json_catalog_entries(catalog))) {
        json_object_put(root);
        fprintf(stderr, "ushpar: out of memory building JSON\n");
        return EXIT_FAILURE_CODE;
    }
    int rc = write_json_stdout(root);
    json_object_put(root);
    return rc;
}

static int print_catalog_plain(const usp_catalog *catalog) {
    for (size_t i = 0; i < catalog->count; ++i) {
        const usp_catalog_entry *e = &catalog->entries[i];
        const char *id = e->manifest.id[0] ? e->manifest.id : "-";
        const char *surface = e->manifest.surface[0] ? e->manifest.surface : "-";
        const char *detail = e->status == USP_PACKAGE_OK ? e->manifest.title : usp_package_message(e->status);
        char ver[24];
        if (e->manifest.version > 0) {
            snprintf(ver, sizeof ver, "v%" PRIu32, e->manifest.version);
        } else {
            snprintf(ver, sizeof ver, "-");
        }
        if (printf("%s\t%s\t%s\t%s\t%s\t%s\n", id, surface, ver, package_status_code(e->status), e->filename, detail) <
            0) {
            fprintf(stderr, "ushpar: failed writing list output\n");
            return EXIT_FAILURE_CODE;
        }
    }
    if (fflush(stdout) != 0 || ferror(stdout)) {
        fprintf(stderr, "ushpar: failed writing list output\n");
        return EXIT_FAILURE_CODE;
    }
    return EXIT_OK;
}

static int cmd_list(int argc, char **argv) {
    const char *dir = NULL;
    bool as_json = false;
    bool positional_only = false;
    for (int i = 0; i < argc; ++i) {
        const char *arg = argv[i];
        if (!positional_only && is_help_flag(arg)) {
            fprintf(stdout, "Usage: ushpar list DIR [--json]\n");
            return EXIT_OK;
        }
        if (!positional_only && strcmp(arg, "--") == 0) {
            positional_only = true;
        } else if (!positional_only && strcmp(arg, "--json") == 0) {
            as_json = true;
        } else if (!positional_only && strncmp(arg, "--", 2) == 0) {
            fprintf(stderr, "ushpar: unknown option '%s'\n", arg);
            return EXIT_USAGE;
        } else if (!dir) {
            dir = arg;
        } else {
            fprintf(stderr, "ushpar: unexpected argument '%s'\n", arg);
            return EXIT_USAGE;
        }
    }
    if (!dir || !dir[0]) {
        fprintf(stderr, "ushpar: usage: ushpar list DIR [--json]\n");
        return EXIT_USAGE;
    }
    usp_catalog *catalog = calloc(1, sizeof *catalog);
    if (!catalog) {
        fprintf(stderr, "ushpar: out of memory\n");
        return EXIT_FAILURE_CODE;
    }
    usp_package_status status = usp_catalog_scan(dir, catalog);
    if (status != USP_PACKAGE_OK) {
        fprintf(stderr, "ushpar: %s: %s\n", dir, usp_package_message(status));
        free(catalog);
        return EXIT_FAILURE_CODE;
    }
    int rc = as_json ? print_catalog_json(dir, catalog) : print_catalog_plain(catalog);
    free(catalog);
    return rc;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage(stderr);
        return EXIT_USAGE;
    }
    const char *cmd = argv[1];
    if (is_help_flag(cmd) || strcmp(cmd, "help") == 0) {
        print_usage(stdout);
        return EXIT_OK;
    }
    if (strcmp(cmd, "check") == 0) {
        return cmd_check(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "inspect") == 0) {
        return cmd_inspect(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "compile") == 0) {
        return cmd_compile(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "set") == 0) {
        return cmd_set(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "bind") == 0) {
        return cmd_bind(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "pack") == 0) {
        return cmd_pack(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "unpack") == 0) {
        return cmd_unpack(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "install") == 0) {
        return cmd_install(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "list") == 0) {
        return cmd_list(argc - 2, argv + 2);
    }
    fprintf(stderr, "ushpar: unknown command '%s' (run 'ushpar --help')\n", cmd);
    return EXIT_USAGE;
}
