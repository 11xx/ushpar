#include <ushpar/surface.h>

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ushpar/compiler.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "surface:%d: %s\n", __LINE__, #condition);                                                 \
            exit(EXIT_FAILURE);                                                                                        \
        }                                                                                                              \
    } while (0)

#define BOX "bind x = 0\nbind y = 0\nbind width = 100\nbind height = 40\n"

static const char source[] =
    "ushpar 1 preferences fixture\n"
    "title Layout test\nversion 1\n"
    "site title label\n" BOX "site row switch\n"
    "bind x = wide ? 120 : 0\n"
    "bind y = 0\nbind width = 100\nbind height = 40\n"
    "bind step_x = 12\nbind step_y = 4\nbind tint = mix(#001122, #ffeedd, intensity)\n"
    "bind enabled = allowed\n"
    "site button button\n" BOX "site progress slider\n" BOX "site pick option\n" BOX "site missing button\n"
    "site bad button\n" BOX "bind extra = 1\n"
    "site wrong button\n" BOX "bind enabled = 0\n";

static const usp_signal schema[] = {
    {.name = "wide", .type = USP_EXPR_BOOL},
    {.name = "allowed", .type = USP_EXPR_BOOL},
    {.name = "intensity", .type = USP_EXPR_SCALAR},
};

typedef struct fixture {
    usp_surface *s;
    usp_program *p;
    usp_values v;
    bool wide, blocked;
    double intensity;
} fixture;

static void begin(fixture *f) {
    usp_expr_value signals[] = {
        {.type = USP_EXPR_BOOL, .boolean = f->wide},
        {.type = USP_EXPR_BOOL, .boolean = !f->blocked},
        {.type = USP_EXPR_SCALAR, .scalar = f->intensity},
    };
    CHECK(usp_evaluate(f->p, NULL, signals, &f->v, NULL));
    CHECK(usp_surface_begin(f->s, f->p, &f->v, 240, 160));
}

static void show(fixture *f, usp_control c) {
    begin(f);
    CHECK(usp_surface_add(f->s, c));
    CHECK(usp_surface_commit(f->s));
}

static const usp_control row = {
    .site = "row",
    .occurrence = UINT64_MAX,
    .owner = 14,
    .action = 3,
    .role = USP_SWITCH,
    .label = "Café",
    .length = sizeof "Café" - 1,
};

static const usp_control button = {
    .site = "button",
    .action = 4,
    .role = USP_BUTTON,
    .label = "Reset",
    .length = 5,
};

static void layout(fixture *f) {
    usp_surface *s = f->s;
    CHECK(!usp_surface_count(s) && !usp_surface_focused(s) && !usp_surface_tab(s, false));
    CHECK(!usp_surface_pick(s, 0, 0) && !usp_surface_at(s, 0));
    show(f, row);
    usp_rect dirty = usp_surface_dirty(s);
    CHECK(dirty.width == 240 && dirty.height == 160);
    uint64_t token = usp_surface_at(s, 0)->token;
    CHECK(usp_surface_pick(s, 0, 0)->token == token);
    CHECK(!usp_surface_pick(s, 100, 20) && !usp_surface_pick(s, 20, 40));
    CHECK(!usp_surface_pick(s, NAN, 0) && !usp_surface_pick(s, -1, 0));
    usp_surface_presented(s);
    show(f, row);
    CHECK(usp_surface_dirty(s).width == 0);
    f->intensity = 1;
    show(f, row);
    CHECK(usp_surface_at(s, 0)->tint.r == 1 && usp_surface_dirty(s).width == 100);
    f->wide = true;
    show(f, row);
    CHECK(!usp_surface_pick(s, 10, 10) && usp_surface_pick(s, 140, 10)->token == token);
    dirty = usp_surface_dirty(s);
    CHECK(dirty.x == 0 && dirty.y == 0 && dirty.width == 220 && dirty.height == 40);
    f->wide = false;
    begin(f);
    usp_rect outer = {.x = 20, .y = 30, .width = 100, .height = 80};
    usp_rect inner = {.x = -5, .y = 10, .width = 50, .height = 20};
    CHECK(usp_surface_push(s, outer, 2));
    CHECK(usp_surface_push(s, inner, .75));
    CHECK(usp_surface_add(s, row) && usp_surface_pop(s) && usp_surface_pop(s));
    CHECK(usp_surface_commit(s));
    const usp_node *n = usp_surface_pick(s, 20, 50);
    CHECK(n && n->rect.x == 10 && n->rect.width == 150 && n->rect.height == 60);
    CHECK(n->clip.x == 20 && n->clip.width == 90 && n->clip.height == 40);
    CHECK(!usp_surface_pick(s, 19, 50) && !usp_surface_pick(s, 110, 50) && !usp_surface_pick(s, 20, 90));
    CHECK(usp_surface_tab(s, true)->token == token);
    begin(f);
    outer.x = -200;
    CHECK(usp_surface_push(s, outer, 1) && usp_surface_add(s, row) && usp_surface_pop(s) && usp_surface_commit(s));
    CHECK(!usp_surface_focused(s) && !usp_surface_tab(s, true));
    CHECK(!usp_surface_invoke(s, token, USP_ACTIVATE).effect);
    CHECK(!usp_surface_invoke(s, usp_surface_at(s, 0)->token, USP_ACTIVATE).effect);
}

static void groups(fixture *f) {
    usp_surface *s = f->s;
    usp_control group = {.site = "title", .role = USP_LABEL, .label = "Group", .length = 5};
    usp_control target = row;
    target.ordinal = 2;
    begin(f);
    CHECK(usp_surface_push(s, (usp_rect){.x = 4, .y = 20, .width = 220, .height = 120}, 2));
    CHECK(usp_surface_group(s, group) && usp_surface_add(s, target));
    CHECK(usp_surface_pop(s) && usp_surface_pop(s) && usp_surface_commit(s));
    const usp_node *n = usp_surface_pick(s, 52, 36);
    CHECK(n && n->rect.x == 52 && n->rect.y == 36 && n->clip.width == 152 && n->clip.height == 64);
    CHECK(!usp_surface_pick(s, 204, 36));
    begin(f);
    CHECK(!usp_surface_group(s, row) && !usp_surface_commit(s));
    begin(f);
    target.ordinal = UINT32_MAX;
    CHECK(!usp_surface_add(s, target) && !usp_surface_commit(s));
}

static void routes(fixture *f) {
    usp_surface *s = f->s;
    begin(f);
    usp_control repeat = row;
    repeat.occurrence = 2;
    usp_control disabled = button;
    disabled.disabled = true;
    CHECK(usp_surface_add(s, row) && usp_surface_add(s, disabled));
    CHECK(usp_surface_push(s, (usp_rect){.y = 60, .width = 100, .height = 40}, 1));
    CHECK(usp_surface_add(s, repeat) && usp_surface_pop(s));
    usp_control label = {.site = "title", .role = USP_LABEL, .label = "Header", .length = 6};
    CHECK(usp_surface_add(s, label) && usp_surface_commit(s));
    CHECK(usp_surface_count(s) == 4 && !usp_surface_at(s, 4));
    CHECK(usp_surface_pick(s, 0, 0)->disabled);
    CHECK(!usp_surface_pointer(s, USP_DOWN, 7, 20, 20).effect);
    CHECK(!usp_surface_pointer(s, USP_UP, 7, 20, 20).effect);
    CHECK(!usp_surface_invoke(s, usp_surface_at(s, 1)->token, USP_ACTIVATE).effect);
    CHECK(!usp_surface_invoke(s, usp_surface_at(s, 3)->token, USP_ACTIVATE).effect);
    CHECK(usp_surface_tab(s, true)->occurrence == 2);
    CHECK(usp_surface_tab(s, false)->occurrence == UINT64_MAX);
    CHECK(usp_surface_tab(s, false)->occurrence == 2);
    uint64_t token = usp_surface_focused(s)->token;
    CHECK(!usp_surface_invoke(s, token, USP_INCREASE).effect);
    usp_command c = usp_surface_invoke(s, token, USP_ACTIVATE);
    CHECK(c.effect == USP_TOGGLED && c.selected && c.owner == 14 && c.occurrence == 2 && c.action == 3);
    CHECK(!usp_surface_pointer(s, USP_DOWN, 0, 30, 70).effect);
    CHECK(usp_surface_focused(s)->pressed && !usp_surface_pointer(s, USP_UP, 1, 30, 70).effect);
    CHECK(!usp_surface_pointer(s, USP_CANCEL, 1, NAN, NAN).effect);
    CHECK(!usp_surface_pointer(s, USP_MOVE, 0, 40, 30).effect && !usp_surface_focused(s)->pressed);
    CHECK(!usp_surface_pointer(s, USP_MOVE, 0, 40, 80).effect && usp_surface_focused(s)->pressed);
    c = usp_surface_pointer(s, USP_UP, 0, 40, 80);
    CHECK(c.effect == USP_TOGGLED && c.occurrence == 2 && !usp_surface_focused(s)->pressed);
    CHECK(!usp_surface_pointer(s, USP_UP, 0, 40, 80).effect);
    show(f, (usp_control){.site = "pick", .role = USP_OPTION, .label = "USB", .length = 3, .action = 7});
    CHECK(usp_surface_invoke(s, usp_surface_at(s, 0)->token, USP_ACTIVATE).effect == USP_SELECTED);
    show(f, button);
    CHECK(usp_surface_invoke(s, usp_surface_at(s, 0)->token, USP_ACTIVATE).effect == USP_ACTIVATED);
}

static uint64_t hold(fixture *f) {
    show(f, row);
    CHECK(!usp_surface_pointer(f->s, USP_DOWN, 4, 25, 25).effect);
    const usp_node *target = usp_surface_focused(f->s);
    CHECK(target && target->pressed);
    return target->token;
}

static void transactions(fixture *f) {
    usp_surface *s = f->s;
    uint64_t token = hold(f);
    f->intensity = .25;
    begin(f);
    CHECK(usp_surface_add(s, button) && usp_surface_add(s, row) && usp_surface_commit(s));
    CHECK(usp_surface_focused(s)->pressed && usp_surface_focused(s)->token == token);
    CHECK(usp_surface_pointer(s, USP_UP, 4, 25, 25).effect == USP_TOGGLED);
    usp_control variants[] = {row, row, row, row, row, row, button};
    variants[0].owner++;
    variants[1].action++;
    variants[2].occurrence--;
    variants[3].disabled = true;
    variants[4].selected = true;
    variants[5].label = "Other";
    for (size_t i = 0; i < sizeof variants / sizeof *variants; ++i) {
        token = hold(f);
        show(f, variants[i]);
        show(f, row);
        CHECK(!usp_surface_pointer(s, USP_UP, 4, 25, 25).effect);
        CHECK(!usp_surface_invoke(s, token, USP_ACTIVATE).effect);
    }
    token = hold(f);
    f->blocked = true;
    show(f, row);
    f->blocked = false;
    show(f, row);
    CHECK(!usp_surface_invoke(s, token, USP_ACTIVATE).effect);
    CHECK(!usp_surface_pointer(s, USP_UP, 4, 25, 25).effect);
    hold(f);
    begin(f);
    CHECK(usp_surface_add(s, row) && usp_surface_add(s, button) && usp_surface_commit(s));
    show(f, row);
    CHECK(!usp_surface_pointer(s, USP_UP, 4, 25, 25).effect);
    hold(f);
    f->wide = true;
    show(f, row);
    CHECK(!usp_surface_pointer(s, USP_UP, 4, 145, 25).effect);
    f->wide = false;
    hold(f);
    CHECK(!usp_surface_pointer(s, USP_CANCEL, 4, 0, 0).effect);
    CHECK(!usp_surface_pointer(s, USP_UP, 4, 25, 25).effect);
    hold(f);
    CHECK(!usp_surface_pointer(s, USP_MOVE, 4, NAN, 0).effect);
    CHECK(!usp_surface_pointer(s, USP_UP, 4, 25, 25).effect);
    hold(f);
    CHECK(!usp_surface_pointer(s, USP_UP, 4, 25, -1).effect);
    hold(f);
    CHECK(usp_surface_tab(s, true));
    CHECK(!usp_surface_pointer(s, USP_UP, 4, 25, 25).effect);
}

static void slider(fixture *f) {
    usp_surface *s = f->s;
    usp_control bar = {
        .site = "progress", .role = USP_SLIDER, .label = "Gain", .length = 4, .action = 7, .value = 9, .maximum = 10};
    show(f, bar);
    uint64_t token = usp_surface_at(s, 0)->token;
    CHECK(!usp_surface_invoke(s, token, USP_ACTIVATE).effect);
    CHECK(usp_surface_invoke(s, token, USP_DECREASE).value == 8);
    CHECK(usp_surface_invoke(s, token, USP_INCREASE).value == 10);
    CHECK(usp_surface_invoke(s, token, USP_MINIMUM).value == 0);
    CHECK(usp_surface_invoke(s, token, USP_MAXIMUM).value == 10);
    CHECK(!usp_surface_pointer(s, USP_DOWN, 5, 0, 10).effect);
    CHECK(usp_surface_focused(s)->preview == 0 && usp_surface_focused(s)->value == 9);
    CHECK(!usp_surface_pointer(s, USP_MOVE, 5, 45, 10).effect && usp_surface_focused(s)->preview == 5);
    show(f, bar);
    CHECK(usp_surface_focused(s)->preview == 5 && usp_surface_focused(s)->pressed);
    usp_command c = usp_surface_pointer(s, USP_UP, 5, 60, 10);
    CHECK(c.effect == USP_VALUE_SET && c.value == 6 && c.action == bar.action);
    CHECK(usp_surface_focused(s)->preview == 9);
    CHECK(!usp_surface_pointer(s, USP_DOWN, 5, 0, 10).effect);
    bar.maximum = INT_MAX;
    bar.value = INT_MAX;
    show(f, bar);
    CHECK(!usp_surface_pointer(s, USP_UP, 5, 45, 10).effect);
    CHECK(usp_surface_invoke(s, usp_surface_focused(s)->token, USP_INCREASE).value == INT_MAX);
}

static void placement(fixture *f) {
    usp_surface *s = f->s;
    usp_control item = row;
    item.ordinal = UINT32_MAX;
    usp_rect area = {.x = 30, .y = 10, .width = 100, .height = 70};
    usp_rect rect = {.x = -5, .y = 2, .width = 80, .height = 20};
    usp_rect clip = {.x = 10, .width = 70, .height = 12};
    begin(f);
    CHECK(usp_surface_push(s, area, 2) && usp_surface_place(s, item, rect, clip));
    CHECK(usp_surface_pop(s) && usp_surface_commit(s));
    const usp_node *n = usp_surface_pick(s, 50, 14);
    CHECK(n && n->rect.x == 20 && n->rect.y == 14 && n->rect.width == 160 && n->rect.height == 40);
    CHECK(n->clip.x == 50 && n->clip.y == 14 && n->clip.width == 80 && n->clip.height == 20);
    CHECK(!usp_surface_pick(s, 49, 14) && !usp_surface_pick(s, 130, 14) && !usp_surface_pick(s, 50, 34));

    usp_control bar = {
        .site = "progress", .role = USP_SLIDER, .label = "Gain", .length = 4, .action = 7, .maximum = 100};
    begin(f);
    CHECK(usp_surface_place(s, item, rect, (usp_rect){0}) && usp_surface_place(s, bar, area, clip));
    CHECK(usp_surface_commit(s) && usp_surface_at(s, 0)->clip.width == 0);
    CHECK(usp_surface_tab(s, false)->role == USP_SLIDER);
    CHECK(!usp_surface_pointer(s, USP_DOWN, 3, 55, 11).effect);
    CHECK(usp_surface_focused(s)->preview == 25);
    usp_surface_presented(s);
    usp_rect bad[] = {{.width = -1}, {.height = NAN}, {.x = INFINITY}, {.y = 1000001}};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        begin(f);
        CHECK(!usp_surface_place(s, row, rect, bad[i]) && !usp_surface_commit(s));
    }
    begin(f);
    CHECK(!usp_surface_place(s, row, (usp_rect){0}, rect) && !usp_surface_commit(s));
    begin(f);
    CHECK(usp_surface_push(s, area, 2));
    CHECK(!usp_surface_place(s, row, rect, (usp_rect){.width = 600000, .height = 1}));
    CHECK(!usp_surface_commit(s) && usp_surface_dirty(s).width == 0);
    CHECK(usp_surface_pointer(s, USP_UP, 3, 55, 11).value == 25);
}

static void collisions(fixture *f) {
    usp_surface *s = f->s;
    usp_control a = row;
    usp_control b = row;
    a.occurrence = 0;
    b.occurrence = 8;
    /* With four slots, these occurrence hashes have the same bucket. */
    CHECK(usp_hash(&a.occurrence, sizeof a.occurrence) % 8 == usp_hash(&b.occurrence, sizeof b.occurrence) % 8);
    begin(f);
    CHECK(usp_surface_add(s, a) && usp_surface_add(s, b) && usp_surface_add(s, button));
    CHECK(usp_surface_commit(s));
    uint64_t first = usp_surface_tab(s, false)->token;
    uint64_t second = usp_surface_tab(s, false)->token;
    CHECK(first != second && usp_surface_focused(s)->occurrence == 8);
    begin(f);
    CHECK(usp_surface_add(s, a) && usp_surface_add(s, b) && !usp_surface_add(s, b));
    CHECK(!usp_surface_commit(s) && usp_surface_focused(s)->token == second);
    begin(f);
    CHECK(usp_surface_add(s, button) && usp_surface_add(s, b) && usp_surface_add(s, a));
    CHECK(usp_surface_commit(s) && usp_surface_focused(s)->token == second && usp_surface_at(s, 2)->token == first);
}

static void capacity(fixture *f) {
    usp_surface *s = usp_surface_open(USP_SURFACE_CAPACITY);
    CHECK(s);
    usp_control item = button;
    char text[USP_SURFACE_LABEL - 1];
    memset(text, 'x', sizeof text);
    item.label = text;
    item.length = sizeof text;
    for (size_t pass = 0; pass < 2; ++pass) {
        CHECK(usp_surface_begin(s, f->p, &f->v, 150, 50));
        for (size_t i = 0; i < USP_SURFACE_CAPACITY; ++i) {
            item.occurrence = pass ? USP_SURFACE_CAPACITY - 1 - i : i;
            CHECK(usp_surface_add(s, item));
        }
        CHECK(usp_surface_commit(s));
        if (!pass) {
            CHECK(!usp_surface_pointer(s, USP_DOWN, 9, 5, 5).effect);
        }
    }
    CHECK(usp_surface_count(s) == USP_SURFACE_CAPACITY);
    CHECK(!usp_surface_pointer(s, USP_UP, 9, 5, 5).effect);
    CHECK(usp_surface_focused(s)->occurrence == USP_SURFACE_CAPACITY - 1);
    memset(text, 'y', sizeof text);
    CHECK(usp_surface_at(s, 0)->label[0] == 'x' && strlen(usp_surface_at(s, 0)->label) == sizeof text);
    usp_surface_presented(s);
    CHECK(usp_surface_begin(s, f->p, &f->v, 150, 50) && usp_surface_commit(s));
    CHECK(!usp_surface_count(s) && !usp_surface_focused(s));
    CHECK(usp_surface_dirty(s).width == 100 && usp_surface_dirty(s).height == 40);
    usp_surface_close(s);
}

static void failures(fixture *f) {
    usp_surface *s = f->s;
    uint64_t token = hold(f);
    usp_surface_presented(s);
    usp_control invalid[] = {row, row, row, row, row, row, row, button, button, button, row};
    invalid[0].site = NULL;
    invalid[1].label = "\x80";
    invalid[1].length = 1;
    invalid[2].length = USP_SURFACE_LABEL;
    invalid[3].role = USP_BUTTON;
    invalid[4].action = 0;
    invalid[5].value = 1;
    invalid[6].site = "other";
    invalid[7].site = "missing";
    invalid[8].site = "bad";
    invalid[9].site = "wrong";
    invalid[10].role = (usp_role)-1;
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        begin(f);
        CHECK(!usp_surface_add(s, invalid[i]) && !usp_surface_commit(s));
    }
    begin(f);
    CHECK(usp_surface_add(s, row) && !usp_surface_add(s, row) && !usp_surface_commit(s));
    begin(f);
    for (size_t i = 0; i < 4; ++i) {
        usp_control item = button;
        item.occurrence = i;
        CHECK(usp_surface_add(s, item));
    }
    CHECK(!usp_surface_add(s, row) && !usp_surface_commit(s));
    begin(f);
    usp_rect box = {.width = 50, .height = 50};
    for (size_t i = 0; i < USP_SURFACE_DEPTH; ++i) {
        CHECK(usp_surface_push(s, box, 1));
    }
    CHECK(!usp_surface_push(s, box, 1) && !usp_surface_commit(s));
    begin(f);
    CHECK(!usp_surface_pop(s) && !usp_surface_commit(s));
    begin(f);
    CHECK(usp_surface_push(s, box, 1) && !usp_surface_commit(s));
    begin(f);
    CHECK(!usp_surface_push(s, box, INFINITY) && !usp_surface_commit(s));
    begin(f);
    f->v.outputs[usp_find_binding(f->p, usp_find_site(f->p, "row"), "width")].scalar = NAN;
    CHECK(!usp_surface_add(s, row) && !usp_surface_commit(s));
    CHECK(!usp_surface_begin(s, f->p, &f->v, NAN, 100));
    CHECK(!usp_surface_add(s, row) && !usp_surface_commit(s));
    CHECK(usp_surface_count(s) == 1 && usp_surface_focused(s)->token == token && usp_surface_dirty(s).width == 0);
    CHECK(usp_surface_pointer(s, USP_UP, 4, 25, 25).effect == USP_TOGGLED);
}

static void staging_and_scale(fixture *f) {
    usp_surface *s = usp_surface_open(8);
    CHECK(s);
    CHECK(usp_surface_presented_generation(s) == 0 && !usp_surface_has_staged(s) && !usp_surface_staged_count(s));
    CHECK(!usp_surface_present(s) && !usp_surface_captured(s));

    /* Stage candidate 1 without presenting: live surface stays empty and generation stays 0. */
    usp_expr_value signals[] = {
        {.type = USP_EXPR_BOOL, .boolean = false},
        {.type = USP_EXPR_BOOL, .boolean = true},
        {.type = USP_EXPR_SCALAR, .scalar = 0},
    };
    CHECK(usp_evaluate(f->p, NULL, signals, &f->v, NULL));
    CHECK(usp_surface_begin(s, f->p, &f->v, 240, 160) && usp_surface_set_scale(s, 1.0));
    CHECK(usp_surface_place(s, row, (usp_rect){0, 0, 100, 40}, (usp_rect){0, 0, 100, 40}));
    CHECK(usp_surface_stage(s));
    CHECK(usp_surface_has_staged(s) && usp_surface_staged_count(s) == 1 && usp_surface_staged_at(s, 0)->owner == 14);
    CHECK(usp_surface_count(s) == 0 && usp_surface_presented_generation(s) == 0);
    CHECK(!usp_surface_pick(s, 10, 10) && !usp_surface_tab(s, false));
    CHECK(!usp_surface_pointer(s, USP_DOWN, 1, 10, 10).effect);

    /* Discarding the staged candidate keeps generation at 0 and live empty. */
    usp_surface_discard(s);
    CHECK(!usp_surface_has_staged(s) && !usp_surface_staged_count(s) && !usp_surface_present(s));
    CHECK(usp_surface_presented_generation(s) == 0 && usp_surface_count(s) == 0);

    /* Stage and present frame 1. */
    CHECK(usp_surface_begin(s, f->p, &f->v, 240, 160) && usp_surface_set_scale(s, 1.0));
    CHECK(usp_surface_place(s, row, (usp_rect){0, 0, 100, 40}, (usp_rect){0, 0, 100, 40}));
    CHECK(usp_surface_stage(s) && usp_surface_present(s));
    CHECK(usp_surface_presented_generation(s) == 1 && !usp_surface_has_staged(s) && usp_surface_count(s) == 1);
    CHECK(usp_surface_dirty(s).width == 0);

    /* Hold press on row, then stage a candidate adding a new button at (0,60) and removing row, then discard. */
    CHECK(!usp_surface_pointer(s, USP_DOWN, 2, 10, 10).effect);
    CHECK(usp_surface_captured(s) && usp_surface_captured(s)->occurrence == row.occurrence);
    CHECK(usp_surface_begin(s, f->p, &f->v, 240, 160) && usp_surface_set_scale(s, 1.0));
    CHECK(usp_surface_place(s, button, (usp_rect){0, 60, 100, 40}, (usp_rect){0, 60, 100, 40}));
    CHECK(usp_surface_stage(s));
    /* Skipped candidate never authorizes invisible button or drops active press on row. */
    CHECK(!usp_surface_pick(s, 10, 70));
    CHECK(usp_surface_captured(s) && usp_surface_captured(s)->occurrence == row.occurrence);
    usp_surface_discard(s);
    CHECK(usp_surface_presented_generation(s) == 1);
    usp_command cmd = usp_surface_pointer(s, USP_UP, 2, 10, 10);
    CHECK(cmd.effect == USP_TOGGLED && cmd.occurrence == row.occurrence && cmd.owner == row.owner &&
          cmd.presented_generation == 1);
    CHECK(!usp_surface_captured(s));

    /* Scale change during active capture cancels capture cleanly even with identical logical boxes. */
    CHECK(!usp_surface_pointer(s, USP_DOWN, 3, 10, 10).effect);
    CHECK(usp_surface_captured(s) && usp_surface_focused(s)->occurrence == row.occurrence);
    CHECK(usp_surface_begin(s, f->p, &f->v, 240, 160) && usp_surface_set_scale(s, 2.0));
    CHECK(usp_surface_place(s, row, (usp_rect){0, 0, 100, 40}, (usp_rect){0, 0, 100, 40}));
    CHECK(usp_surface_place(s, button, (usp_rect){0, 60, 100, 40}, (usp_rect){0, 60, 100, 40}));
    CHECK(usp_surface_stage(s) && usp_surface_present(s));
    CHECK(usp_surface_presented_generation(s) == 2);
    CHECK(!usp_surface_captured(s) && usp_surface_focused(s) && usp_surface_focused(s)->occurrence == row.occurrence);
    CHECK(!usp_surface_pointer(s, USP_UP, 3, 10, 10).effect);

    /* Explicit focus and blur helpers, plus command presented_generation stamping. */
    const usp_node *focused = usp_surface_focus(s, "button", 0);
    CHECK(focused && focused->action == button.action && usp_surface_focused(s) == focused);
    cmd = usp_surface_invoke(s, focused->token, USP_ACTIVATE);
    CHECK(cmd.effect == USP_ACTIVATED && cmd.action == button.action && cmd.presented_generation == 2);
    CHECK(!usp_surface_focus(s, "missing", 0) && usp_surface_focused(s) == focused);
    usp_surface_blur(s);
    CHECK(!usp_surface_focused(s));

    /* Invalid scales reject without mutating presented state or generation. */
    double bad_scales[] = {0, -1, NAN, INFINITY, 1e7};
    for (size_t i = 0; i < sizeof bad_scales / sizeof *bad_scales; ++i) {
        CHECK(usp_surface_begin(s, f->p, &f->v, 240, 160));
        CHECK(!usp_surface_set_scale(s, bad_scales[i]) && !usp_surface_stage(s));
    }
    CHECK(usp_surface_presented_generation(s) == 2 && usp_surface_count(s) == 2);

    /* Legacy commit advances presented_generation only once presented() acknowledges it. */
    CHECK(usp_surface_begin(s, f->p, &f->v, 240, 160));
    CHECK(usp_surface_place(s, row, (usp_rect){0, 0, 100, 40}, (usp_rect){0, 0, 100, 40}));
    CHECK(usp_surface_commit(s));
    CHECK(usp_surface_presented_generation(s) == 2);
    usp_surface_presented(s);
    CHECK(usp_surface_presented_generation(s) == 3);
    usp_surface_presented(s);
    CHECK(usp_surface_presented_generation(s) == 3);

    usp_surface_close(s);
}

int main(void) {
    CHECK(!usp_surface_open(0) && !usp_surface_open(USP_SURFACE_CAPACITY + 1));
    usp_surface_close(NULL);
    fixture f = {.s = usp_surface_open(4), .p = malloc(sizeof *f.p)};
    CHECK(f.s && f.p);
    CHECK(usp_compile(source, sizeof source - 1, schema, sizeof schema / sizeof *schema, f.p, NULL, NULL));
    layout(&f);
    groups(&f);
    routes(&f);
    transactions(&f);
    slider(&f);
    placement(&f);
    collisions(&f);
    capacity(&f);
    failures(&f);
    staging_and_scale(&f);
    free(f.p);
    usp_surface_close(f.s);
    puts("surface tests passed");
    return 0;
}
