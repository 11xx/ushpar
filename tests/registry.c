#include <ushpar/registry.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ushpar/compiler.h>

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "registry:%d: %s\n", __LINE__, #cond);                                                     \
            exit(EXIT_FAILURE);                                                                                        \
        }                                                                                                              \
    } while (0)

#define SIG_BIT(i) (UINT64_C(1) << (i))

static const usp_signal toggle_signals[] = {
    {"armed", USP_EXPR_BOOL}, {"accent", USP_EXPR_RGB}, {"quiet", USP_EXPR_BOOL}};
static const usp_signal host_signals[] = {
    {"extra", USP_EXPR_SCALAR},
    {"quiet", USP_EXPR_BOOL},
    {"accent", USP_EXPR_RGB},
    {"armed", USP_EXPR_BOOL},
};

static const usp_field toggle_fields[] = {
    {"enabled", NULL, {.type = USP_EXPR_BOOL}, 0, 0, SIG_BIT(0), USP_REQUIRED, USP_EXPRESSION_ONLY, false},
    {"delay", "ms", {.type = USP_EXPR_SCALAR, .scalar = 150}, 0, 500, 0, USP_DEFAULT, USP_LITERAL_ONLY, false},
    {"tint", NULL, {.type = USP_EXPR_RGB}, 0, 0, SIG_BIT(0) | SIG_BIT(1), USP_HOST_DEFAULT, USP_EITHER, false},
    {"weight", NULL, {.type = USP_EXPR_SCALAR, .scalar = 1}, 0, 2, SIG_BIT(0), USP_DEFAULT, USP_EITHER, false},
};
static const usp_action_spec toggle_actions[] = {
    {"reset", false, USP_EXPR_SCALAR},
    {"set_enabled", true, USP_EXPR_BOOL},
};
static const usp_contract toggle_v1 = {
    "toggle", 1, "control", toggle_fields, 4, toggle_signals, 3, toggle_actions, 2, NULL, 0,
};
static const usp_contract toggle_v2 = {.kind = "toggle", .version = 2, .role = "control"};

static const usp_field group_fields[] = {
    {"gap", "px", {.type = USP_EXPR_SCALAR, .scalar = 8}, 0, 32, 0, USP_DEFAULT, USP_LITERAL_ONLY, false},
};
static const usp_child_slot group_slots[] = {{"rows", "control", 1, 2}, {"footer", "note", 0, 1}};
static const usp_contract group_v1 = {"group", 1, "section", group_fields, 1, NULL, 0, NULL, 0, group_slots, 2};
static const usp_contract caption_v1 = {.kind = "caption", .version = 1, .role = "note"};

static const char *const cap_shader[] = {"shader"};
static const char *const cap_motor[] = {"motor"};
static const usp_provider providers[] = {
    {"core", &toggle_v1, NULL, 0, NULL},        {"compact", &toggle_v1, NULL, 0, NULL},
    {"gpu", &toggle_v1, cap_shader, 1, "core"}, {"haptic", &toggle_v1, cap_motor, 1, NULL},
    {"core", &toggle_v2, NULL, 0, NULL},        {"core", &group_v1, NULL, 0, NULL},
    {"core", &caption_v1, NULL, 0, NULL},
};

enum { PROVIDER_COUNT = (int)(sizeof providers / sizeof *providers) };

static void compile_src(const char *src, const usp_signal *sigs, size_t n, usp_program *p, usp_map *m) {
    usp_error err = {0};
    CHECK(usp_compile(src, strlen(src), sigs, n, p, m, &err));
}

static bool span_eq(usp_span a, usp_span b) {
    return a.offset == b.offset && a.length == b.length && a.line == b.line && a.column == b.column;
}

static bool inst_eq(const usp_instance *a, const usp_instance *b) {
    if (a->program != b->program || a->requested != b->requested || a->provider != b->provider || a->site != b->site) {
        return false;
    }
    for (size_t i = 0; i < USP_FIELDS; ++i) {
        if (a->fields[i].origin != b->fields[i].origin || a->fields[i].index != b->fields[i].index ||
            a->fields[i].signal_mask != b->fields[i].signal_mask) {
            return false;
        }
    }
    return true;
}

static void check_freeze_fail(const usp_provider *list, size_t count, const char *const *caps, size_t cap_count) {
    usp_registry reg = {0};
    usp_error err = {0};
    CHECK(!usp_registry_freeze(&reg, list, count, caps, cap_count, &err));
    CHECK(!reg.frozen && reg.count == 0 && reg.entries[0] == NULL && err.message[0] != '\0');
}

static void test_freeze_and_lookup(void) {
    usp_contract clone = toggle_v1;
    usp_provider dup[] = {{"core", &toggle_v1, NULL, 0, NULL}, {"core", &toggle_v1, NULL, 0, NULL}};
    usp_provider bad_fb[] = {{"core", &toggle_v1, NULL, 0, NULL}, {"gpu", &clone, NULL, 0, "core"}};
    usp_provider nested[] = {
        {"core", &toggle_v1, NULL, 0, NULL},
        {"gpu", &toggle_v1, NULL, 0, "core"},
        {"hi", &toggle_v1, NULL, 0, "gpu"},
    };
    usp_provider bad_id[] = {{"Core", &toggle_v1, NULL, 0, NULL}};
    check_freeze_fail(dup, 2, NULL, 0);
    check_freeze_fail(bad_fb, 2, NULL, 0);
    check_freeze_fail(nested, 3, NULL, 0);
    check_freeze_fail(bad_id, 1, NULL, 0);

    usp_contract bad_c = toggle_v1;
    usp_provider bad_p[] = {{"core", &bad_c, NULL, 0, NULL}};
    bad_c.version = 0;
    check_freeze_fail(bad_p, 1, NULL, 0);

    usp_action_spec dup_act[] = {{"reset", false, USP_EXPR_SCALAR}, {"reset", true, USP_EXPR_BOOL}};
    bad_c = toggle_v1;
    bad_c.actions = dup_act;
    check_freeze_fail(bad_p, 1, NULL, 0);

    usp_field bad_f = toggle_fields[1];
    bad_f.initial.scalar = 600;
    bad_c = toggle_v1;
    bad_c.fields = &bad_f;
    bad_c.field_count = 1;
    check_freeze_fail(bad_p, 1, NULL, 0);

    bad_f.initial.scalar = 1;
    bad_f.name = "tau";
    check_freeze_fail(bad_p, 1, NULL, 0);
    bad_f.name = "armed";
    check_freeze_fail(bad_p, 1, NULL, 0);
    bad_f.name = "clean";
    usp_signal bad_sig = {.name = "pi"};
    bad_c.signal_count = 1;
    bad_c.signal_specs = &bad_sig;
    check_freeze_fail(bad_p, 1, NULL, 0);
    const char *const dup_caps[] = {"shader", "shader"};
    check_freeze_fail(providers, PROVIDER_COUNT, dup_caps, 2);

    usp_registry reg = {0};
    usp_error err = {0};
    CHECK(usp_registry_find(&reg, "core", "toggle", 1) == NULL);
    CHECK(usp_registry_freeze(&reg, providers, PROVIDER_COUNT, NULL, 0, &err));
    CHECK(reg.frozen && reg.count == PROVIDER_COUNT);
    CHECK(!usp_registry_freeze(&reg, providers, 1, NULL, 0, &err));
    CHECK(reg.frozen && reg.count == PROVIDER_COUNT && reg.entries[0] == &providers[0]);

    const usp_provider *def = usp_registry_find(&reg, "core", "toggle", 1);
    const usp_provider *ovr = usp_registry_find(&reg, "compact", "toggle", 1);
    CHECK(def == &providers[0] && ovr == &providers[1] && def->contract->action_count == 2);
    CHECK(!def->contract->actions[0].has_argument && def->contract->actions[1].has_argument);
    CHECK(def->contract->actions[1].argument == USP_EXPR_BOOL);
    CHECK(usp_registry_find(&reg, "core", "toggle", 2) == &providers[4]);
    CHECK(!usp_registry_find(&reg, "missing", "toggle", 1) && !usp_registry_find(&reg, "core", "knob", 1));
    CHECK(!usp_registry_find(&reg, "core", "toggle", 99) && !usp_registry_find(&reg, "Bad", "toggle", 1));
}

static void check_slots(const usp_instance *panel, const usp_instance *a, const usp_instance *b,
                        const usp_instance *note) {
    usp_error err = {0};
    usp_child ok_full[] = {{"rows", a}, {"rows", b}, {"footer", note}};
    usp_child ok_min[] = {{"rows", a}};
    usp_child no_req[] = {{"footer", note}};
    usp_instance copy = *a;
    usp_child duplicated[] = {{"rows", a}, {"rows", &copy}};
    CHECK(!usp_instance_children(panel, duplicated, 2, &err));
    usp_child full[] = {{"rows", a}, {"rows", b}, {"rows", a}};
    usp_child bad_role[] = {{"rows", note}};
    usp_child bad_slot[] = {{"extra", a}};
    usp_child self_ref[] = {{"rows", panel}};
    CHECK(usp_instance_children(panel, ok_full, 3, &err) && usp_instance_children(panel, ok_min, 1, &err));
    CHECK(!usp_instance_children(panel, no_req, 1, &err) && !usp_instance_children(panel, full, 3, &err));
    CHECK(!usp_instance_children(panel, bad_role, 1, &err) && !usp_instance_children(panel, bad_slot, 1, &err));
    CHECK(!usp_instance_children(panel, self_ref, 1, &err) && !usp_instance_children(panel, NULL, 1, &err));
}

static void test_settings_host(void) {
    static const char src[] = "ushpar 1 settings prefs\ntitle Preferences\nversion 1\n"
                              "site panel group\nparam gap 12 0 24\n"
                              "site alerts toggle\nbind enabled = armed\nparam delay 200 0 400\n"
                              "bind tint = armed ? accent : #112233\nbind weight = armed ? 1.5 : 3.0\n"
                              "site rowsync toggle\nbind enabled = !armed\nparam weight 0.75 0 2\n"
                              "site note caption\n";
    usp_program prog = {0};
    usp_map map = {0};
    compile_src(src, host_signals, 4, &prog, &map);

    usp_registry reg_fb = {0}, reg_gpu = {0};
    CHECK(usp_registry_freeze(&reg_fb, providers, PROVIDER_COUNT, NULL, 0, NULL));
    CHECK(usp_registry_freeze(&reg_gpu, providers, PROVIDER_COUNT, cap_shader, 1, NULL));

    usp_instance panel = {0}, alerts = {0}, alerts_gpu = {0}, rowsync = {0}, note = {0};
    CHECK(usp_registry_bind(&reg_fb, "core", 1, &prog, &map, 0, &panel, NULL));
    CHECK(usp_registry_bind(&reg_fb, "gpu", 1, &prog, &map, 1, &alerts, NULL));
    CHECK(alerts.requested == &providers[2] && alerts.provider == &providers[0]);
    CHECK(usp_registry_bind(&reg_gpu, "gpu", 1, &prog, &map, 1, &alerts_gpu, NULL));
    CHECK(alerts_gpu.requested == &providers[2] && alerts_gpu.provider == &providers[2]);
    CHECK(usp_registry_bind(&reg_fb, "compact", 1, &prog, NULL, 2, &rowsync, NULL));
    CHECK(rowsync.provider == &providers[1]);
    CHECK(usp_registry_bind(&reg_fb, "core", 1, &prog, &map, 3, &note, NULL));

    CHECK(alerts.fields[0].origin == USP_BINDING && alerts.fields[0].signal_mask == SIG_BIT(3));
    CHECK(alerts.fields[1].origin == USP_PARAMETER && alerts.fields[1].signal_mask == 0);
    CHECK(alerts.fields[2].origin == USP_BINDING && alerts.fields[2].signal_mask == (SIG_BIT(3) | SIG_BIT(2)));
    CHECK(rowsync.fields[1].origin == USP_ABSENT && rowsync.fields[2].origin == USP_ABSENT);

    usp_expr_value sigs[] = {
        {.type = USP_EXPR_SCALAR, .scalar = 0},
        {.type = USP_EXPR_BOOL, .boolean = false},
        {.type = USP_EXPR_RGB, .rgb = {.r = 0.25, .g = 0.5, .b = 0.75}},
        {.type = USP_EXPR_BOOL, .boolean = true},
    };
    CHECK(usp_instance_accepts(&alerts, "reset", NULL));
    CHECK(!usp_instance_accepts(&alerts, "reset", &sigs[0]));
    CHECK(usp_instance_accepts(&alerts, "set_enabled", &sigs[1]));
    CHECK(!usp_instance_accepts(&alerts, "set_enabled", &sigs[0]));
    CHECK(!usp_instance_accepts(&alerts, "unknown", NULL));
    usp_evaluation vals = {0};
    CHECK(usp_evaluation_update(&vals, &prog, NULL, sigs, NULL));

    usp_expr_value out = {.type = USP_EXPR_SCALAR, .scalar = 42};
    CHECK(usp_instance_read(&alerts, 0, &vals, &out) && out.type == USP_EXPR_BOOL && out.boolean);
    CHECK(usp_instance_read(&alerts, 1, &vals, &out) && out.scalar == 200);
    CHECK(usp_instance_read(&alerts, 2, &vals, &out) && out.rgb.r == 0.25 && out.rgb.g == 0.5 && out.rgb.b == 0.75);
    CHECK(usp_instance_read(&alerts, 3, &vals, &out) && out.scalar == 1.5);
    CHECK(usp_instance_read(&rowsync, 1, NULL, &out) && out.scalar == 150);
    CHECK(usp_instance_read(&rowsync, 3, &vals, &out) && out.scalar == 0.75);

    out = (usp_expr_value){.type = USP_EXPR_SCALAR, .scalar = 99};
    static const usp_program unrelated;
    usp_evaluation other = vals;
    other.program = &unrelated;
    CHECK(!usp_instance_read(&alerts, 0, &other, &out) && out.scalar == 99);
    CHECK(!usp_instance_read(&rowsync, 2, &vals, &out) && out.type == USP_EXPR_SCALAR && out.scalar == 99);
    CHECK(!usp_instance_read(&alerts, 0, NULL, &out) && out.scalar == 99);
    CHECK(!usp_instance_read(&alerts, 99, &vals, &out) && out.scalar == 99);
    sigs[3].boolean = false;
    CHECK(usp_evaluation_update(&vals, &prog, NULL, sigs, NULL));
    CHECK(!usp_instance_read(&alerts, 3, &vals, &out) && out.scalar == 99);
    check_slots(&panel, &alerts, &rowsync, &note);
}

static void check_bind_fail(const usp_registry *reg, const char *owner, uint32_t ver, const usp_program *p,
                            const usp_map *map, size_t site, const usp_instance *sentinel, usp_span expected) {
    usp_instance inst = *sentinel;
    usp_error err = {0};
    CHECK(!usp_registry_bind(reg, owner, ver, p, map, site, &inst, &err));
    CHECK(inst_eq(&inst, sentinel) && err.message[0] != '\0' && span_eq(err.where, expected));
}

static void test_bind_failures_and_spans(void) {
    static const char src[] = "ushpar 1 settings faults\ntitle Faults\nversion 1\n"
                              "site s_ok caption\nsite s_unknown knob\nsite s_noreq toggle\n"
                              "site s_badprop toggle\nbind enabled = armed\nparam ghost 1 0 2\n"
                              "site s_formp toggle\nparam enabled 1 0 1\n"
                              "site s_formb toggle\nbind enabled = armed\nbind delay = 100\n"
                              "site s_oob toggle\nbind enabled = armed\nparam delay 200 0 600\n"
                              "site s_unk_sig toggle\nbind enabled = armed\nbind weight = extra\n"
                              "site s_denied toggle\nbind enabled = quiet\n"
                              "site s_type toggle\nbind enabled = 1\n"
                              "site constant toggle\nbind enabled = true\nbind weight = 2 + 2\n";
    usp_program prog = {0};
    usp_map map = {0};
    compile_src(src, host_signals, 4, &prog, &map);

    usp_registry reg = {0}, unfrozen = {0};
    CHECK(usp_registry_freeze(&reg, providers, PROVIDER_COUNT, NULL, 0, NULL));
    usp_instance sentinel = {0};
    CHECK(usp_registry_bind(&reg, "core", 1, &prog, &map, 0, &sentinel, NULL));

    usp_span zero = {0};
    check_bind_fail(&unfrozen, "core", 1, &prog, &map, 0, &sentinel, zero);
    check_bind_fail(&reg, "core", 1, &prog, &map, prog.site_count, &sentinel, zero);
    check_bind_fail(&reg, "core", 1, &prog, &map, 1, &sentinel, map.sites[1]);
    check_bind_fail(&reg, "core", 99, &prog, &map, 2, &sentinel, map.sites[2]);
    check_bind_fail(&reg, "haptic", 1, &prog, &map, 2, &sentinel, map.sites[2]);
    check_bind_fail(&reg, "core", 1, &prog, &map, 2, &sentinel, map.sites[2]);
    check_bind_fail(&reg, "core", 1, &prog, &map, 3, &sentinel, map.params[0]);
    check_bind_fail(&reg, "core", 1, &prog, &map, 4, &sentinel, map.params[1]);
    check_bind_fail(&reg, "core", 1, &prog, &map, 5, &sentinel, map.bindings[2]);
    check_bind_fail(&reg, "core", 1, &prog, &map, 6, &sentinel, map.params[2]);
    check_bind_fail(&reg, "core", 1, &prog, &map, 7, &sentinel, map.bindings[5]);
    check_bind_fail(&reg, "core", 1, &prog, &map, 8, &sentinel, map.bindings[6]);
    check_bind_fail(&reg, "core", 1, &prog, &map, 9, &sentinel, map.bindings[7]);
    CHECK(prog.site_count == 11 && map.bindings[9].line == 27);
    check_bind_fail(&reg, "core", 1, &prog, &map, 10, &sentinel, map.bindings[9]);
    CHECK(map.sites[2].line == 6 && map.params[2].line == 17 && map.bindings[6].line == 22);

    usp_program dup_prop = prog;
    memcpy(dup_prop.bindings[2].name, "enabled", 8);
    check_bind_fail(&reg, "core", 1, &dup_prop, &map, 5, &sentinel, map.bindings[2]);

    static const usp_signal wrong_sig[] = {{"armed", USP_EXPR_SCALAR}};
    static const char sig_src[] =
        "ushpar 1 settings stype\ntitle S\nversion 1\nsite s toggle\nbind enabled = armed > 0\n";
    compile_src(sig_src, wrong_sig, 1, &prog, &map);
    check_bind_fail(&reg, "core", 1, &prog, &map, 0, &sentinel, map.bindings[0]);
}

int main(void) {
    test_freeze_and_lookup();
    test_settings_host();
    test_bind_failures_and_spans();
    puts("registry tests passed");
    return 0;
}
