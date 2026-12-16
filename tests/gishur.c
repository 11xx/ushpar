#include <ushpar/gishur.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ushpar/compiler.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "gishur:%d: %s\n", __LINE__, #condition);                                                  \
            exit(EXIT_FAILURE);                                                                                        \
        }                                                                                                              \
    } while (0)

static const char source[] = "ushpar 1 preferences alerts\n"
                             "title Alerts\nversion 1\n"
                             "site heading label\n"
                             "site rule switch\n"
                             "bind enabled = allowed\n"
                             "bind tint = allowed ? #ff0000 : #0000ff\n";

enum { ROWS = 4, ITEMS = ROWS + 1, NODES = ITEMS + 2 };

typedef struct fixture {
    gishur_ctx *ctx;
    usp_program *program;
    usp_values values;
    usp_surface *surface;
    usp_gishur_item items[ITEMS];
    size_t measurements;
} fixture;

static gishur_status measure(void *data, gishur_id id, const gishur_text_spec *text,
                             const gishur_text_constraint *constraint, gishur_paragraph_result *out) {
    fixture *f = data;
    ++f->measurements;
    CHECK(text->style_id == 9 && constraint->env_rev.value == 1);
    size_t index = 0;
    while (index < ITEMS && !gishur_id_equal(f->items[index].id, id)) {
        ++index;
    }
    CHECK(index < ITEMS);
    const usp_control *c = &f->items[index].control;
    CHECK(c->length == text->len && !memcmp(text->utf8, c->label, c->length));
    float width = 8 * (float)text->len;
    *out = (gishur_paragraph_result){
        .width = width,
        .height = 20,
        .min_content_width = width,
        .max_content_width = width,
        .line_count = 1,
    };
    return GISHUR_OK;
}

static void solve(fixture *f, float width) {
    gishur_decl tree[NODES];
    tree[0] = gishur_decl_default(gishur_id_make(1), gishur_node_idx_invalid());
    tree[0].axis = width >= 300 ? GISHUR_AXIS_HORIZONTAL : GISHUR_AXIS_VERTICAL;
    tree[0].width = gishur_size_fixed(width);
    tree[0].height = gishur_size_fixed(160);
    tree[0].padding = gishur_edges_all(8);
    tree[0].gap = 12;
    CHECK(usp_gishur_text(&f->items[0], gishur_node_idx_make(0), gishur_rev_make(1), 9, &tree[1]));
    tree[2] = gishur_decl_default(gishur_id_make(2), gishur_node_idx_make(0));
    tree[2].axis = GISHUR_AXIS_VERTICAL;
    tree[2].width = gishur_size_grow(0, 0);
    tree[2].height = gishur_size_fixed(100);
    tree[2].attach = gishur_attach_idx_make(0);
    for (size_t i = 0; i < ROWS; ++i) {
        gishur_decl *row = &tree[i + 3];
        CHECK(usp_gishur_text(&f->items[i + 1], gishur_node_idx_make(2), gishur_rev_make(1), 9, row));
        row->padding = gishur_edges_all(12);
        row->width = gishur_size_grow(0, 0);
    }
    gishur_attach scroll = {
        .kind = GISHUR_ATTACH_CLIP_SCROLL,
        .topology = gishur_topology_empty(),
    };
    gishur_solve_config config = {
        .viewport_width = width,
        .viewport_height = 160,
        .mode_flags = GISHUR_MODE_CORE,
        .env_rev = gishur_rev_make(1),
        .text_host = {.measure = measure, .user_data = f},
    };
    CHECK(gishur_solve_decls(f->ctx, &config, tree, NODES, &scroll, 1, NULL) == GISHUR_OK);
    CHECK(f->measurements > 0);
}

static void evaluate(fixture *f, bool allowed) {
    usp_expr_value input = {.type = USP_EXPR_BOOL, .boolean = allowed};
    CHECK(usp_evaluate(f->program, NULL, &input, &f->values, NULL));
}

static void publish(fixture *f) {
    size_t calls = f->measurements;
    CHECK(usp_gishur_publish(f->surface, f->program, &f->values, f->ctx, f->items, ITEMS));
    CHECK(f->measurements == calls);
    CHECK(usp_surface_count(f->surface) == ITEMS);
    gishur_frame frame = gishur_committed_frame(f->ctx);
    for (size_t i = 0; i < ITEMS; ++i) {
        const usp_node *n = usp_surface_at(f->surface, i);
        gishur_box b;
        gishur_node_idx index;
        CHECK(gishur_frame_find_box(&frame, f->items[i].id, &index, &b));
        CHECK(n->rect.x == b.x && n->rect.y == b.y && n->rect.width == b.width && n->rect.height == b.height);
        gishur_rect r;
        if (gishur_ctx_node_visible_rect(f->ctx, index, NULL, &r)) {
            CHECK(n->clip.x == r.x && n->clip.y == r.y && n->clip.width == r.width && n->clip.height == r.height);
        } else {
            CHECK(n->clip.width == 0 && n->clip.height == 0);
        }
    }
}

static void routes(fixture *f) {
    usp_surface *s = f->surface;
    solve(f, 320);
    publish(f);
    CHECK(usp_surface_at(s, 0)->rect.width == 48);
    const usp_node *first = usp_surface_at(s, 1);
    CHECK(first->rect.x == 68 && first->rect.y == 8 && first->rect.width == 244 && first->rect.height == 44);
    CHECK(first->tint.r == 1 && !first->disabled);
    CHECK(usp_surface_at(s, 3)->clip.height == 12 && usp_surface_at(s, 4)->clip.height == 0);
    CHECK(!usp_surface_pick(s, 68, 108) && !usp_surface_pick(s, 312, 50));
    CHECK(usp_surface_pick(s, 68, 52)->disabled);
    CHECK(!usp_surface_pointer(s, USP_DOWN, 0, 68, 52).effect && !usp_surface_pointer(s, USP_UP, 0, 68, 52).effect);
    CHECK(!usp_surface_invoke(s, usp_surface_at(s, 2)->token, USP_ACTIVATE).effect);
    CHECK(!usp_surface_invoke(s, usp_surface_at(s, 4)->token, USP_ACTIVATE).effect);
    CHECK(usp_surface_tab(s, false)->occurrence == 41);
    uint64_t token = usp_surface_tab(s, false)->token;
    CHECK(usp_surface_pick(s, 68, 107)->token == token);
    usp_command key = usp_surface_invoke(s, token, USP_ACTIVATE);
    CHECK(!usp_surface_pointer(s, USP_DOWN, 0, 68, 107).effect);
    usp_command click = usp_surface_pointer(s, USP_UP, 0, 68, 107);
    CHECK(key.effect == USP_TOGGLED && key.selected && key.occurrence == 57);
    CHECK(click.effect == key.effect && click.occurrence == key.occurrence && click.selected == key.selected &&
          click.owner == key.owner && click.action == key.action);

    CHECK(!usp_surface_pointer(s, USP_DOWN, 0, 68, 107).effect);
    size_t calls = f->measurements;
    gishur_scroll_update update = {.id = gishur_id_make(2), .offset_y = 55};
    CHECK(gishur_reposition_scrolls(f->ctx, &update, 1, NULL) == GISHUR_OK);
    publish(f);
    CHECK(f->measurements == calls);
    CHECK(usp_surface_at(s, 1)->clip.width == 0 && usp_surface_at(s, 2)->rect.y == -3);
    CHECK(usp_surface_at(s, 2)->clip.y == 8 && usp_surface_at(s, 2)->clip.height == 33);
    CHECK(!usp_surface_pick(s, 68, 7) && usp_surface_pick(s, 68, 107)->occurrence == 63);
    CHECK(usp_surface_focused(s)->token == token && !usp_surface_pointer(s, USP_UP, 0, 68, 41).effect);

    usp_gishur_item swap = f->items[1];
    f->items[1] = f->items[3];
    f->items[3] = swap;
    publish(f);
    CHECK(usp_surface_at(s, 1)->token == token && usp_surface_at(s, 1)->rect.y == 41);
    CHECK(usp_surface_at(s, 3)->clip.height == 0);
    solve(f, 180);
    publish(f);
    CHECK(usp_surface_focused(s)->token == token && usp_surface_at(s, 1)->token == token);
    CHECK(usp_surface_at(s, 1)->rect.x == 8 && usp_surface_at(s, 1)->rect.y == 40);
    CHECK(usp_surface_at(s, 1)->rect.width == 164 && usp_surface_pick(s, 8, 40)->occurrence == 57);
    CHECK(usp_surface_tab(s, false)->occurrence == 41);
    calls = f->measurements;
    evaluate(f, false);
    /* Publication consumes evaluated outputs even if scratch inputs are reused. */
    f->values.inputs[0].boolean = true;
    publish(f);
    CHECK(f->measurements == calls && !usp_surface_focused(s) && !usp_surface_tab(s, true));
    CHECK(usp_surface_pick(s, 8, 40)->disabled && usp_surface_at(s, 1)->tint.b == 1);
    CHECK(!usp_surface_invoke(s, token, USP_ACTIVATE).effect);
}

static void failures(fixture *f) {
    evaluate(f, true);
    publish(f);
    usp_surface *s = f->surface;
    uint64_t token = usp_surface_tab(s, false)->token;
    usp_surface_presented(s);
    usp_gishur_item bad[] = {f->items[1], f->items[2]};
    bad[1].id = bad[0].id;
    CHECK(!usp_gishur_publish(s, f->program, &f->values, f->ctx, bad, 2));
    bad[1].id = gishur_id_make(999);
    CHECK(!usp_gishur_publish(s, f->program, &f->values, f->ctx, bad, 2));
    bad[1] = f->items[2];
    bad[1].control.occurrence = bad[0].control.occurrence;
    CHECK(!usp_gishur_publish(s, f->program, &f->values, f->ctx, bad, 2));
    CHECK(!usp_gishur_publish(s, f->program, &f->values, f->ctx, NULL, 1));
    CHECK(!usp_gishur_publish(s, f->program, &f->values, f->ctx, bad, USP_SURFACE_CAPACITY + 1));
    CHECK(usp_surface_count(s) == ITEMS && usp_surface_focused(s)->token == token && usp_surface_dirty(s).width == 0);
    gishur_decl out = {.id = gishur_id_make(111)};
    bad[1].control.length = SIZE_MAX;
    CHECK(!usp_gishur_text(&bad[1], gishur_node_idx_invalid(), gishur_rev_make(1), 9, &out));
    bad[1].control.label = "\x80";
    bad[1].control.length = 1;
    CHECK(!usp_gishur_text(&bad[1], gishur_node_idx_invalid(), gishur_rev_make(1), 9, &out));
    CHECK(out.id.value == 111);
    usp_surface *small = usp_surface_open(1);
    CHECK(small && usp_gishur_publish(small, f->program, &f->values, f->ctx, f->items, 1));
    CHECK(!usp_gishur_publish(small, f->program, &f->values, f->ctx, f->items, ITEMS));
    CHECK(usp_surface_count(small) == 1 && !usp_surface_commit(small));
    usp_surface_close(small);
    CHECK(usp_gishur_publish(s, f->program, &f->values, f->ctx, NULL, 0));
    CHECK(!usp_surface_count(s));
}

static void repeated(const fixture *f) {
    enum { COUNT = USP_SURFACE_CAPACITY };
    gishur_limits limits = gishur_limits_default();
    limits.max_nodes = COUNT + 1;
    limits.max_evals = 64 * COUNT;
    gishur_mem_desc memory = {
        .size = gishur_required_memory(&limits),
        .alignment = _Alignof(max_align_t),
        .kind = GISHUR_STORAGE_ALLOCATED,
    };
    memory.data = malloc(memory.size);
    gishur_ctx *ctx;
    CHECK(memory.data && gishur_init(memory, &limits, &ctx) == GISHUR_OK);
    usp_surface *s = usp_surface_open(COUNT);
    usp_gishur_item *items = calloc(COUNT, sizeof *items);
    gishur_decl *tree = calloc(COUNT + 1, sizeof *tree);
    CHECK(s && items && tree);
    tree[0] = gishur_decl_default(gishur_id_make(1), gishur_node_idx_invalid());
    tree[0].axis = GISHUR_AXIS_VERTICAL;
    tree[0].width = gishur_size_fixed(320);
    tree[0].height = gishur_size_fixed(44 * COUNT);
    for (size_t i = 0; i < COUNT; ++i) {
        gishur_id id = gishur_id_make(i + 1 == COUNT ? UINT64_MAX : (uint64_t)i << 32);
        tree[i + 1] = gishur_decl_default(id, gishur_node_idx_make(0));
        tree[i + 1].width = gishur_size_fixed(320);
        tree[i + 1].height = gishur_size_fixed(44);
        usp_gishur_item *item = &items[COUNT - 1 - i];
        item->id = id;
        item->control = f->items[1].control;
        item->control.occurrence = i;
    }
    gishur_solve_config config = {
        .viewport_width = 320,
        .viewport_height = 44 * COUNT,
        .mode_flags = GISHUR_MODE_CORE,
    };
    CHECK(gishur_solve_decls(ctx, &config, tree, COUNT + 1, NULL, 0, NULL) == GISHUR_OK);
    CHECK(usp_gishur_publish(s, f->program, &f->values, ctx, items, COUNT));
    CHECK(usp_surface_count(s) == COUNT);
    for (size_t i = 0; i < COUNT; ++i) {
        const usp_node *n = usp_surface_at(s, i);
        CHECK(n->occurrence == COUNT - 1 - i && n->rect.y == 44 * (double)n->occurrence);
    }
    tree[0].id = tree[COUNT].id;
    CHECK(gishur_solve_decls(ctx, &config, tree, COUNT + 1, NULL, 0, NULL) == GISHUR_OK);
    CHECK(!usp_gishur_publish(s, f->program, &f->values, ctx, items, COUNT));
    CHECK(usp_surface_pick(s, 0, 0)->occurrence == 0);
    free(tree);
    free(items);
    usp_surface_close(s);
    free(memory.data);
}

int main(void) {
    gishur_limits limits = gishur_limits_default();
    limits.max_nodes = NODES;
    size_t bytes = gishur_required_memory(&limits);
    gishur_mem_desc memory = {
        .data = malloc(bytes),
        .size = bytes,
        .alignment = _Alignof(max_align_t),
        .kind = GISHUR_STORAGE_ALLOCATED,
    };
    fixture f = {.surface = usp_surface_open(ITEMS), .program = malloc(sizeof *f.program)};
    CHECK(f.program && f.surface && memory.data && gishur_init(memory, &limits, &f.ctx) == GISHUR_OK);
    usp_signal allowed = {.name = "allowed", .type = USP_EXPR_BOOL};
    CHECK(usp_compile(source, sizeof source - 1, &allowed, 1, f.program, NULL, NULL));
    f.items[0] = (usp_gishur_item){
        .id = gishur_id_make(3),
        .control = {.site = "heading", .role = USP_LABEL, .label = "Alerts", .length = 6},
    };
    const char *labels[] = {"Messages", "Mentions", "Tasks", "News"};
    uint64_t ids[] = {41, 34, 57, 63};
    for (size_t i = 0; i < ROWS; ++i) {
        f.items[i + 1] = (usp_gishur_item){
            .id = gishur_id_make(ids[i]),
            .control =
                {
                    .site = "rule",
                    .role = USP_SWITCH,
                    .label = labels[i],
                    .length = strlen(labels[i]),
                    .occurrence = ids[i],
                    .action = 1,
                    .owner = 7,
                    .disabled = i == 1,
                },
        };
    }
    evaluate(&f, true);
    routes(&f);
    failures(&f);
    repeated(&f);
    usp_surface_close(f.surface);
    free(f.program);
    free(memory.data);
    puts("Gishur layout and surface tests passed");
    return 0;
}
