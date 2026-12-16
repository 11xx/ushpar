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

static gishur_status measure_virtual(void *data, gishur_id id, const gishur_text_spec *text,
                                     const gishur_text_constraint *constraint, gishur_paragraph_result *out) {
    (void)data;
    (void)constraint;
    /* Deterministic variable height by item ID (1..3 lines -> 20, 38, 56 logical units). */
    float lines = (float)(1 + (id.value % 3));
    float width = 7.0f * (float)text->len;
    *out = (gishur_paragraph_result){
        .width = width,
        .height = 18.0f * lines + 2.0f,
        .min_content_width = width,
        .max_content_width = width,
        .line_count = (uint32_t)lines,
    };
    return GISHUR_OK;
}

static bool virtual_extent(void *data, size_t model_index, double *extent_out) {
    (void)data;
    uint64_t id = 1000 + (uint64_t)model_index;
    double lines = (double)(1 + (id % 3));
    /* Matches text height + 16px vertical padding (8 top + 8 bottom). */
    *extent_out = (18.0 * lines + 2.0) + 16.0;
    return true;
}

static void staged_and_virtual_collection(fixture *f) {
    /* 1. usp_gishur_stage fences unpresented layout candidates and cancels capture on scale change. */
    evaluate(f, true);
    solve(f, 320);
    usp_surface *staged = usp_surface_open(ITEMS);
    CHECK(staged && usp_gishur_stage(staged, f->program, &f->values, f->ctx, f->items, ITEMS, 1.0));
    CHECK(usp_surface_has_staged(staged) && usp_surface_count(staged) == 0 &&
          usp_surface_presented_generation(staged) == 0);
    CHECK(!usp_surface_pick(staged, 68, 20));
    usp_surface_discard(staged);
    CHECK(!usp_surface_has_staged(staged) && usp_surface_presented_generation(staged) == 0);

    CHECK(usp_gishur_stage(staged, f->program, &f->values, f->ctx, f->items, ITEMS, 1.0));
    CHECK(usp_surface_present(staged) && usp_surface_presented_generation(staged) == 1);
    const usp_node *hit = usp_surface_pick(staged, 80, 20);
    CHECK(hit && !hit->disabled);
    CHECK(!usp_surface_pointer(staged, USP_DOWN, 1, 80, 20).effect);
    CHECK(usp_surface_captured(staged) == hit);
    /* Scale change (1.0 -> 2.0) cancels capture cleanly on present. */
    CHECK(usp_gishur_stage(staged, f->program, &f->values, f->ctx, f->items, ITEMS, 2.0));
    CHECK(usp_surface_present(staged) && usp_surface_presented_generation(staged) == 2);
    CHECK(!usp_surface_captured(staged) && !usp_surface_pointer(staged, USP_UP, 1, 80, 20).effect);
    usp_surface_close(staged);

    /* 2. Bounded Gishur + usp_collection over a 10,000-row variable-height model. */
    enum { MODEL_ROWS = 10000, WIN_CAP = 32 };
    gishur_limits limits = gishur_limits_default();
    limits.max_nodes = WIN_CAP + 2;
    limits.max_evals = 64 * limits.max_nodes;
    size_t bytes = gishur_required_memory(&limits);
    gishur_mem_desc mem = {
        .data = malloc(bytes),
        .size = bytes,
        .alignment = _Alignof(max_align_t),
        .kind = GISHUR_STORAGE_ALLOCATED,
    };
    gishur_ctx *vctx = NULL;
    usp_collection *col = usp_collection_open(WIN_CAP);
    CHECK(mem.data && col && gishur_init(mem, &limits, &vctx) == GISHUR_OK);

    const double view_h = 260.0;
    const double overscan = 80.0;
    const double gap = 4.0;
    char labels[WIN_CAP][32];
    usp_gishur_collection_item gitems[WIN_CAP];
    gishur_decl decls[WIN_CAP + 2];

    const double scrolls[] = {0.0, 42000.0, 240000.0};
    for (size_t step = 0; step < sizeof scrolls / sizeof *scrolls; ++step) {
        double scroll = scrolls[step];
        usp_collection_window_spec wspec = {
            .total_count = MODEL_ROWS,
            .scroll_offset = scroll,
            .viewport_extent = view_h,
            .overscan_before = overscan,
            .overscan_after = overscan,
            .gap = gap,
        };
        usp_collection_window win = {0};
        CHECK(usp_collection_plan_window(col, &wspec, virtual_extent, NULL, &win));
        CHECK(win.count > 0 && win.count <= WIN_CAP - 1);

        /* Build bounded Gishur scroll tree for ONLY the win.count items in the window! */
        decls[0] = gishur_decl_default(gishur_id_make(1), gishur_node_idx_invalid());
        decls[0].axis = GISHUR_AXIS_VERTICAL;
        decls[0].width = gishur_size_fixed(300.0f);
        decls[0].height = gishur_size_fixed((float)view_h);
        decls[0].attach = gishur_attach_idx_make(0);
        decls[0].gap = (float)gap;

        size_t item_count = 0;
        for (size_t i = 0; i < win.count; ++i) {
            size_t midx = win.start + i;
            uint64_t occ = 1000 + (uint64_t)midx;
            snprintf(labels[i], sizeof labels[i], "Item %zu", midx);
            gitems[item_count] = (usp_gishur_collection_item){
                .id = gishur_id_make(occ),
                .entry =
                    {
                        .control =
                            {
                                .site = "rule",
                                .ordinal = (uint32_t)midx,
                                .occurrence = occ,
                                .owner = 7,
                                .action = 1,
                                .role = USP_SWITCH,
                                .label = labels[i],
                                .length = strlen(labels[i]),
                            },
                        .model_index = midx,
                        .semantic_role = "queue_row",
                        .contract_version = 1,
                        .picture_handle = 10 + (occ % 16),
                        .picture_generation = 1,
                    },
            };
            CHECK(usp_gishur_collection_text(&gitems[item_count], gishur_node_idx_make(0), gishur_rev_make(step + 1), 1,
                                             &decls[i + 1]));
            decls[i + 1].padding = gishur_edges_all(8.0f);
            decls[i + 1].width = gishur_size_grow(0, 0);
            ++item_count;
        }
        /* Retain focused item off-screen via bypass_layout when scrolled away! */
        if (win.has_pinned_focus) {
            size_t midx = win.pinned_focus_index;
            uint64_t occ = win.pinned_focus_occurrence;
            snprintf(labels[item_count], sizeof labels[item_count], "Item %zu", midx);
            gitems[item_count] = (usp_gishur_collection_item){
                .bypass_layout = true,
                .entry =
                    {
                        .control =
                            {
                                .site = "rule",
                                .ordinal = (uint32_t)midx,
                                .occurrence = occ,
                                .owner = win.pinned_focus_owner,
                                .action = 1,
                                .role = USP_SWITCH,
                                .label = labels[item_count],
                                .length = strlen(labels[item_count]),
                            },
                        .model_index = midx,
                        .rect = {0, -500, 300, 40},
                        .pinned = true,
                        .semantic_role = "queue_row",
                        .contract_version = 1,
                    },
            };
            ++item_count;
        }

        gishur_attach scroll_attach = {
            .kind = GISHUR_ATTACH_CLIP_SCROLL,
            .flags = GISHUR_SCROLL_CLIP_X | GISHUR_SCROLL_CLIP_Y,
            .topology = gishur_topology_empty(),
            .data.scroll.scroll_y = (float)(scroll - win.start_offset),
        };
        gishur_solve_config cfg = {
            .viewport_width = 300.0f,
            .viewport_height = (float)view_h,
            .mode_flags = GISHUR_MODE_CORE,
            .env_rev = gishur_rev_make(1),
            .text_host = {.measure = measure_virtual, .user_data = NULL},
        };
        CHECK(gishur_solve_decls(vctx, &cfg, decls, (uint32_t)(win.count + 1), &scroll_attach, 1, NULL) == GISHUR_OK);
        usp_collection_frame_spec fspec = {
            .viewport = {0, 0, 300.0, view_h},
            .scale = 1.0,
            .axis = USP_COLLECTION_VERTICAL,
            .scroll_offset = scroll,
        };
        CHECK(usp_gishur_collection_stage(col, f->program, &f->values, &fspec, NULL, vctx, gitems, item_count));
        /* Skipped presentation check on step 1: live generation stays 1 until present() runs. */
        if (step == 1) {
            CHECK(usp_collection_presented_generation(col) == 1);
            CHECK(usp_collection_focused(col)->occurrence == 1000);
        }
        CHECK(usp_collection_present(col));
        CHECK(usp_collection_presented_generation(col) == step + 1);
        CHECK(usp_collection_count(col) == item_count);

        /* Verify measured Gishur variable heights landed in collection nodes accurately! */
        for (size_t i = 0; i < win.count; ++i) {
            const usp_collection_item *it = usp_collection_at(col, i);
            double expected_h;
            CHECK(virtual_extent(NULL, it->model_index, &expected_h));
            CHECK(it->rect.height == expected_h);
        }
        if (step == 0) {
            /* Focus first row (model_index=0, occ=1000) before scrolling to 42,000px! */
            CHECK(usp_collection_focus_subject(col, "rule", 7, 1000));
        } else {
            /* Pinned off-screen focus survived across Gishur window recycling! */
            const usp_collection_item *foc = usp_collection_focused(col);
            CHECK(foc && foc->occurrence == 1000 && foc->pinned && !foc->visible);
        }
    }

    usp_collection_stats st = usp_collection_stats_snapshot(col);
    CHECK(st.max_retained <= WIN_CAP && st.slot_recycles > 0);
    /* bypass_layout without pinned=true must be rejected cleanly. */
    usp_gishur_collection_item bad_bypass = gitems[0];
    bad_bypass.bypass_layout = true;
    bad_bypass.entry.pinned = false;
    usp_collection_frame_spec fspec = {.viewport = {0, 0, 300.0, view_h}, .scale = 1.0};
    CHECK(!usp_gishur_collection_stage(col, f->program, &f->values, &fspec, NULL, vctx, &bad_bypass, 1));
    CHECK(usp_collection_presented_generation(col) == 3);

    usp_collection_close(col);
    free(mem.data);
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
    staged_and_virtual_collection(&f);
    usp_surface_close(f.surface);
    free(f.program);
    free(memory.data);
    puts("Gishur layout and surface tests passed");
    return 0;
}
