#include <ushpar/collection.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ushpar/compiler.h>
#include <ushpar/registry.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "collection:%d: %s\n", __LINE__, #condition);                                              \
            exit(EXIT_FAILURE);                                                                                        \
        }                                                                                                              \
    } while (0)

static const char doc_source[] = "ushpar 1 workspace collection_test\n"
                                 "title Collection fixture\n"
                                 "version 1\n"
                                 "site row button\n"
                                 "  bind enabled = allowed\n"
                                 "  bind tint = allowed ? #d0e8ff : #556677\n"
                                 "site toggle switch\n"
                                 "  bind enabled = allowed\n"
                                 "site album option\n"
                                 "  bind enabled = allowed\n"
                                 "site gain slider\n"
                                 "  bind enabled = allowed\n"
                                 "site header label\n";

static const usp_signal doc_schema[] = {
    {.name = "allowed", .type = USP_EXPR_BOOL},
};

enum {
    MODEL_INITIAL = 10000,
    MODEL_MAX = 10100,
    VIEW_CAPACITY = 32,
    ACT_PLAY = 10,
    ACT_SELECT = 11,
    ACT_TOGGLE = 12,
    ACT_GAIN = 13,
};

typedef struct track_record {
    uint64_t owner;
    uint64_t occurrence;
    uint64_t picture_handle;
    uint64_t picture_generation;
    double height;
    bool disabled;
    char label[USP_SURFACE_LABEL];
} track_record;

typedef struct fake_model {
    track_record *rows;
    size_t count;
    size_t capacity;
} fake_model;

static bool measure_track(void *user_data, size_t model_index, double *extent_out) {
    const fake_model *m = user_data;
    if (model_index >= m->count) {
        return false;
    }
    *extent_out = m->rows[model_index].height;
    return true;
}

static double row_offset(const fake_model *m, size_t index, double gap) {
    double y = 0;
    for (size_t i = 0; i < index && i < m->count; ++i) {
        y += m->rows[i].height + gap;
    }
    return y;
}

static size_t find_record(const fake_model *m, uint64_t owner, uint64_t occurrence) {
    for (size_t i = 0; i < m->count; ++i) {
        if (m->rows[i].owner == owner && m->rows[i].occurrence == occurrence) {
            return i;
        }
    }
    return SIZE_MAX;
}

static void init_model(fake_model *m) {
    m->capacity = MODEL_MAX;
    m->count = MODEL_INITIAL;
    m->rows = calloc(m->capacity, sizeof *m->rows);
    CHECK(m->rows);
    for (size_t i = 0; i < m->count; ++i) {
        track_record *r = &m->rows[i];
        r->owner = 42;
        r->occurrence = 100000 + (uint64_t)i;
        r->picture_handle = 1 + (uint64_t)(i % 64);
        r->picture_generation = 1;
        r->height = 36.0 + (double)(i % 5) * 10.0; /* 36, 46, 56, 66, 76 */
        snprintf(r->label, sizeof r->label, "Track %zu", i);
    }
}

static void insert_rows_at(fake_model *m, size_t pos, size_t n, uint64_t base_occ) {
    CHECK(pos <= m->count && m->count + n <= m->capacity);
    memmove(&m->rows[pos + n], &m->rows[pos], (m->count - pos) * sizeof *m->rows);
    for (size_t i = 0; i < n; ++i) {
        track_record *r = &m->rows[pos + i];
        *r = (track_record){
            .owner = 42,
            .occurrence = base_occ + (uint64_t)i,
            .picture_handle = 500 + (uint64_t)i,
            .picture_generation = 2,
            .height = 40.0,
        };
        snprintf(r->label, sizeof r->label, "Inserted %zu", i);
    }
    m->count += n;
}

static void remove_row_at(fake_model *m, size_t pos) {
    CHECK(pos < m->count);
    memmove(&m->rows[pos], &m->rows[pos + 1], (m->count - pos - 1) * sizeof *m->rows);
    --m->count;
}

static bool stage_window(usp_collection *col, const usp_program *prog, const usp_values *vals, const fake_model *m,
                         double scroll_offset, double scale, double view_h, double overscan, double gap,
                         size_t anchor_index, double anchor_offset, const char *semantic_role,
                         uint32_t contract_version, const usp_collection_handoff *handoff, bool retain_pinned,
                         usp_collection_window *win_out) {
    usp_collection_window_spec wspec = {
        .total_count = m->count,
        .scroll_offset = scroll_offset,
        .viewport_extent = view_h,
        .overscan_before = overscan,
        .overscan_after = overscan,
        .gap = gap,
        .anchor_index = anchor_index,
        .anchor_offset = anchor_offset,
    };
    usp_collection_window win = {0};
    if (!usp_collection_plan_window(col, &wspec, measure_track, (void *)m, &win)) {
        return false;
    }
    if (win_out) {
        *win_out = win;
    }
    usp_collection_frame_spec fspec = {
        .viewport = {0, 0, 360, view_h},
        .scale = scale,
        .axis = USP_COLLECTION_VERTICAL,
        .scroll_offset = scroll_offset,
    };
    if (!usp_collection_begin(col, prog, vals, &fspec)) {
        return false;
    }
    if (handoff && !usp_collection_set_handoff(col, handoff)) {
        return false;
    }
    double y = win.start_offset - scroll_offset;
    for (size_t i = 0; i < win.count; ++i) {
        size_t idx = win.start + i;
        const track_record *r = &m->rows[idx];
        usp_collection_entry e = {
            .control =
                {
                    .site = "row",
                    .ordinal = (uint32_t)idx,
                    .occurrence = r->occurrence,
                    .owner = r->owner,
                    .action = ACT_PLAY,
                    .role = USP_BUTTON,
                    .label = r->label,
                    .length = strlen(r->label),
                    .disabled = r->disabled,
                },
            .model_index = idx,
            .rect = {0, y, 360, r->height},
            .semantic_role = semantic_role,
            .contract_version = contract_version,
            .picture_handle = r->picture_handle,
            .picture_generation = r->picture_generation,
        };
        if (!usp_collection_add(col, &e)) {
            return false;
        }
        y += r->height + gap;
    }
    if (retain_pinned && win.has_pinned_focus) {
        size_t pidx = find_record(m, win.pinned_focus_owner, win.pinned_focus_occurrence);
        if (pidx != SIZE_MAX && (win.count == 0 || pidx < win.start || pidx >= win.start + win.count)) {
            const track_record *r = &m->rows[pidx];
            double py = row_offset(m, pidx, gap) - scroll_offset;
            usp_collection_entry pe = {
                .control =
                    {
                        .site = "row",
                        .ordinal = (uint32_t)pidx,
                        .occurrence = r->occurrence,
                        .owner = r->owner,
                        .action = ACT_PLAY,
                        .role = USP_BUTTON,
                        .label = r->label,
                        .length = strlen(r->label),
                        .disabled = r->disabled,
                    },
                .model_index = pidx,
                .rect = {0, py, 360, r->height},
                .has_clip = true,
                .clip = {0},
                .pinned = true,
                .semantic_role = semantic_role,
                .contract_version = contract_version,
                .picture_handle = r->picture_handle,
                .picture_generation = r->picture_generation,
            };
            if (!usp_collection_add(col, &pe)) {
                return false;
            }
        }
    }
    return usp_collection_stage(col);
}

static void large_model_10000(const usp_program *prog, const usp_values *vals, const usp_instance *row_inst) {
    fake_model m = {0};
    init_model(&m);
    usp_collection *col = usp_collection_open(VIEW_CAPACITY);
    CHECK(col);

    const double view_h = 400.0;
    const double overscan = 120.0;
    const double gap = 4.0;
    double total_h = row_offset(&m, m.count, gap);
    size_t anchor_idx = 0;
    double anchor_off = 0.0;

    /* Sweep across the full 10,000-row model using bounded windows and variable row heights. */
    const double positions[] = {
        0.0, 240.0, 1200.0, 25000.0, 150000.0, 300000.0, total_h - view_h, 300000.0, 4800.0, 0.0,
    };
    for (size_t s = 0; s < sizeof positions / sizeof *positions; ++s) {
        double scroll = positions[s];
        usp_collection_window win = {0};
        CHECK(stage_window(col, prog, vals, &m, scroll, 1.0, view_h, overscan, gap, anchor_idx, anchor_off,
                           row_inst->provider->contract->role, row_inst->provider->contract->version, NULL, false,
                           &win));
        CHECK(usp_collection_has_staged(col));
        CHECK(usp_collection_staged_count(col) == win.count);
        CHECK(usp_collection_staged_count(col) <= VIEW_CAPACITY);
        CHECK(usp_collection_present(col));
        CHECK(usp_collection_presented_generation(col) == s + 1);
        CHECK(usp_collection_count(col) == win.count);
        CHECK(usp_collection_visible_count(col) == win.visible_count);
        CHECK(win.visible_count > 0 && win.count >= win.visible_count);

        for (size_t i = 0; i < usp_collection_count(col); ++i) {
            const usp_collection_item *it = usp_collection_at(col, i);
            CHECK(it && it->presented_generation == s + 1);
            CHECK(it->storage_slot < VIEW_CAPACITY);
            CHECK(!strcmp(it->semantic_role, "queue_row") && it->contract_version == 1);
            CHECK(it->picture_handle == m.rows[it->model_index].picture_handle);
            CHECK(it->picture_generation == m.rows[it->model_index].picture_generation);
            CHECK(it->rect.height == m.rows[it->model_index].height);
            if (it->visible) {
                CHECK(it->clip.height > 0 && it->clip.y >= 0 && it->clip.y + it->clip.height <= view_h + 1e-9);
            } else {
                CHECK(it->clip.width == 0 && it->clip.height == 0);
            }
        }
        anchor_idx = win.start;
        anchor_off = win.start_offset;
    }

    /* Fast O(1) uniform window planner check on 10,000 rows without measure callback. */
    usp_collection_window_spec uniform = {
        .total_count = 10000,
        .scroll_offset = 450000.0,
        .viewport_extent = 400.0,
        .overscan_before = 100.0,
        .overscan_after = 100.0,
        .estimated_extent = 46.0,
        .gap = 4.0,
    };
    usp_collection_window uwin = {0};
    CHECK(usp_collection_plan_window(col, &uniform, NULL, NULL, &uwin));
    CHECK(uwin.start == 8998 && uwin.visible_start == 9000 && uwin.visible_count == 8 && uwin.count == 12);

    /* Backward anchor walk landing strictly inside a gap must align start/start_offset with first included item. */
    double off10 = row_offset(&m, 10, gap);
    usp_collection_window_spec gap_spec = {
        .total_count = m.count,
        .scroll_offset = off10 - 2.0, /* 2px inside the 4px gap after row 9 */
        .viewport_extent = 200.0,
        .overscan_before = 0.0,
        .overscan_after = 0.0,
        .gap = gap,
        .anchor_index = 10,
        .anchor_offset = off10,
    };
    usp_collection_window gwin = {0};
    CHECK(usp_collection_plan_window(col, &gap_spec, measure_track, &m, &gwin));
    CHECK(gwin.start == 10 && fabs(gwin.start_offset - off10) < 1e-9 && gwin.count > 0);

    /* Scrolling completely past end returns count == 0 cleanly. */
    usp_collection_window_spec past_end = gap_spec;
    past_end.scroll_offset = total_h + 500.0;
    CHECK(usp_collection_plan_window(col, &past_end, measure_track, &m, &gwin));
    CHECK(gwin.start == m.count && gwin.count == 0 && gwin.visible_count == 0);

    usp_collection_stats st = usp_collection_stats_snapshot(col);
    CHECK(st.max_retained > 0 && st.max_retained <= VIEW_CAPACITY);
    CHECK(st.peak_slots_used <= VIEW_CAPACITY);
    CHECK(st.slot_recycles > 50);
    CHECK(st.presented_frames == sizeof positions / sizeof *positions);
    printf("collection 10000-row benchmark: capacity=%zu max_retained=%zu peak_slots=%zu slot_recycles=%llu\n",
           st.capacity, st.max_retained, st.peak_slots_used, (unsigned long long)st.slot_recycles);

    usp_collection_close(col);
    free(m.rows);
}

static void duplicate_recording_press_hazards(const usp_program *prog, const usp_values *vals,
                                              const usp_instance *row_inst) {
    fake_model m = {0};
    init_model(&m);
    /* Two duplicate recordings at indices 500 and 501: same title, art handle/gen, owner, action; distinct occurrence. */
    const uint64_t occ_a = 90001;
    const uint64_t occ_b = 90002;
    for (size_t k = 0; k < 2; ++k) {
        track_record *r = &m.rows[500 + k];
        r->owner = 42;
        r->occurrence = k == 0 ? occ_a : occ_b;
        r->picture_handle = 777;
        r->picture_generation = 4;
        r->height = 48.0;
        snprintf(r->label, sizeof r->label, "Still Water - Sora Imai");
    }

    usp_collection *col = usp_collection_open(VIEW_CAPACITY);
    CHECK(col);
    const double view_h = 360.0;
    const double overscan = 100.0;
    const double gap = 4.0;
    double scroll = row_offset(&m, 498, gap);
    CHECK(stage_window(col, prog, vals, &m, scroll, 1.0, view_h, overscan, gap, 0, 0,
                       row_inst->provider->contract->role, 1, NULL, false, NULL));
    CHECK(usp_collection_present(col));

    const usp_collection_item *dup_a = usp_collection_find(col, "row", 42, occ_a);
    const usp_collection_item *dup_b = usp_collection_find(col, "row", 42, occ_b);
    CHECK(dup_a && dup_b && dup_a != dup_b);
    CHECK(!strcmp(dup_a->label, dup_b->label));
    CHECK(dup_a->picture_handle == dup_b->picture_handle && dup_a->picture_generation == dup_b->picture_generation);
    CHECK(dup_a->token != dup_b->token && dup_a->storage_slot != dup_b->storage_slot);

    double ax = dup_a->clip.x + 20.0;
    double ay = dup_a->clip.y + 20.0;
    uint32_t slot_a = dup_a->storage_slot;
    uint64_t tok_a = dup_a->token;

    /* 1. Press duplicate A, insert 15 rows ahead WITH scroll compensation -> capture survives & emits ONE command. */
    CHECK(!usp_collection_pointer(col, USP_DOWN, 1, ax, ay).effect);
    CHECK(usp_collection_captured(col) && usp_collection_captured(col)->occurrence == occ_a);
    insert_rows_at(&m, 490, 15, 700000);
    scroll += 15.0 * (40.0 + gap);
    CHECK(stage_window(col, prog, vals, &m, scroll, 1.0, view_h, overscan, gap, 0, 0,
                       row_inst->provider->contract->role, 1, NULL, false, NULL));
    CHECK(usp_collection_present(col));
    dup_a = usp_collection_find(col, "row", 42, occ_a);
    CHECK(dup_a && dup_a->model_index == 515 && dup_a->storage_slot == slot_a && dup_a->token == tok_a);
    CHECK(usp_collection_captured(col) == dup_a && dup_a->pressed);
    usp_command cmd = usp_collection_pointer(col, USP_UP, 1, ax, ay);
    CHECK(cmd.effect == USP_ACTIVATED && cmd.owner == 42 && cmd.occurrence == occ_a && cmd.action == ACT_PLAY &&
          cmd.presented_generation == usp_collection_presented_generation(col));
    CHECK(usp_instance_accepts(row_inst, "play", NULL));
    /* Second release must be inert: at most ONE command. */
    CHECK(!usp_collection_pointer(col, USP_UP, 1, ax, ay).effect);

    /* 2. Insert ahead WITHOUT scroll compensation mid-press -> target shifts -> capture cancels cleanly. */
    CHECK(!usp_collection_pointer(col, USP_DOWN, 2, ax, ay).effect);
    CHECK(usp_collection_captured(col)->occurrence == occ_a);
    insert_rows_at(&m, 495, 1, 710000);
    CHECK(stage_window(col, prog, vals, &m, scroll, 1.0, view_h, overscan, gap, 0, 0,
                       row_inst->provider->contract->role, 1, NULL, false, NULL));
    CHECK(usp_collection_present(col));
    CHECK(!usp_collection_captured(col));
    CHECK(!usp_collection_pointer(col, USP_UP, 2, ax, ay).effect);

    /* 3. Reorder duplicates (swap A and B) mid-press -> B takes A's screen rect -> capture cancels, zero cmd for B! */
    dup_a = usp_collection_find(col, "row", 42, occ_a);
    CHECK(dup_a && dup_a->visible);
    ax = dup_a->clip.x + 20.0;
    ay = dup_a->clip.y + 20.0;
    CHECK(!usp_collection_pointer(col, USP_DOWN, 3, ax, ay).effect);
    CHECK(usp_collection_captured(col)->occurrence == occ_a);
    size_t idx_a = find_record(&m, 42, occ_a);
    size_t idx_b = find_record(&m, 42, occ_b);
    CHECK(idx_a != SIZE_MAX && idx_b == idx_a + 1);
    track_record tmp = m.rows[idx_a];
    m.rows[idx_a] = m.rows[idx_b];
    m.rows[idx_b] = tmp;
    CHECK(stage_window(col, prog, vals, &m, scroll, 1.0, view_h, overscan, gap, 0, 0,
                       row_inst->provider->contract->role, 1, NULL, false, NULL));
    CHECK(usp_collection_present(col));
    CHECK(usp_collection_pick(col, ax, ay, NULL)->occurrence == occ_b);
    CHECK(!usp_collection_captured(col));
    CHECK(usp_collection_focused(col) && usp_collection_focused(col)->occurrence == occ_a);
    /* Releasing at (ax, ay) — now directly over duplicate B — emits ZERO commands! */
    CHECK(!usp_collection_pointer(col, USP_UP, 3, ax, ay).effect);

    /* 4. Recycle storage slots by scrolling far away: recycled slot gets a new token and never inherits capture/focus. */
    dup_a = usp_collection_find(col, "row", 42, occ_a);
    uint32_t old_slot = dup_a->storage_slot;
    uint64_t old_token = dup_a->token;
    CHECK(!usp_collection_pointer(col, USP_DOWN, 4, dup_a->clip.x + 15.0, dup_a->clip.y + 15.0).effect);
    uint64_t recycles_before = usp_collection_stats_snapshot(col).slot_recycles;
    double far_scroll = row_offset(&m, 4000, gap);
    CHECK(stage_window(col, prog, vals, &m, far_scroll, 1.0, view_h, overscan, gap, 0, 0,
                       row_inst->provider->contract->role, 1, NULL, false, NULL));
    CHECK(usp_collection_present(col));
    CHECK(!usp_collection_captured(col) && !usp_collection_focused(col));
    CHECK(usp_collection_stats_snapshot(col).slot_recycles > recycles_before);
    CHECK(!usp_collection_invoke(col, old_token, USP_ACTIVATE).effect);
    CHECK(!usp_collection_pointer(col, USP_UP, 4, 20.0, 20.0).effect);
    bool reused_slot = false;
    for (size_t i = 0; i < usp_collection_count(col); ++i) {
        const usp_collection_item *it = usp_collection_at(col, i);
        if (it->storage_slot == old_slot) {
            reused_slot = true;
            CHECK(it->occurrence != occ_a && it->token != old_token && !it->focused && !it->pressed);
        }
    }
    CHECK(reused_slot);

    /* Scroll back to duplicates A and B. */
    CHECK(stage_window(col, prog, vals, &m, scroll, 1.0, view_h, overscan, gap, 0, 0,
                       row_inst->provider->contract->role, 1, NULL, false, NULL));
    CHECK(usp_collection_present(col));
    dup_a = usp_collection_find(col, "row", 42, occ_a);
    CHECK(dup_a && dup_a->visible);
    ax = dup_a->clip.x + 20.0;
    ay = dup_a->clip.y + 20.0;

    /* 5. Drop/remove pressed row A mid-press with USP_HANDOFF_NEAREST -> cancel capture + explicit handoff to B. */
    CHECK(!usp_collection_pointer(col, USP_DOWN, 5, ax, ay).effect);
    CHECK(usp_collection_captured(col)->occurrence == occ_a);
    idx_a = find_record(&m, 42, occ_a);
    remove_row_at(&m, idx_a);
    usp_collection_handoff nearest = {.policy = USP_HANDOFF_NEAREST};
    CHECK(stage_window(col, prog, vals, &m, scroll, 1.0, view_h, overscan, gap, 0, 0,
                       row_inst->provider->contract->role, 1, &nearest, false, NULL));
    CHECK(usp_collection_present(col));
    CHECK(!usp_collection_captured(col));
    CHECK(!usp_collection_pointer(col, USP_UP, 5, ax, ay).effect);
    usp_collection_handoff_event hev = usp_collection_last_handoff(col);
    CHECK(hev.reason == USP_HANDOFF_REMOVED && hev.had_previous && hev.from_occurrence == occ_a &&
          hev.from_owner == 42 && hev.has_target &&
          hev.presented_generation == usp_collection_presented_generation(col));
    CHECK(usp_collection_focused(col) && usp_collection_focused(col)->occurrence == hev.to_occurrence);

    /* 6. Owner change mid-press on duplicate B -> cancels capture and reports USP_HANDOFF_OWNER_CHANGED. */
    dup_b = usp_collection_find(col, "row", 42, occ_b);
    CHECK(dup_b && dup_b->visible);
    double bx = dup_b->clip.x + 20.0;
    double by = dup_b->clip.y + 20.0;
    CHECK(!usp_collection_pointer(col, USP_DOWN, 6, bx, by).effect);
    CHECK(usp_collection_captured(col)->occurrence == occ_b && usp_collection_captured(col)->owner == 42);
    idx_b = find_record(&m, 42, occ_b);
    m.rows[idx_b].owner = 99;
    CHECK(stage_window(col, prog, vals, &m, scroll, 1.0, view_h, overscan, gap, 0, 0,
                       row_inst->provider->contract->role, 1, NULL, false, NULL));
    CHECK(usp_collection_present(col));
    CHECK(!usp_collection_captured(col) && !usp_collection_focused(col));
    CHECK(!usp_collection_pointer(col, USP_UP, 6, bx, by).effect);
    hev = usp_collection_last_handoff(col);
    CHECK(hev.reason == USP_HANDOFF_OWNER_CHANGED && hev.from_owner == 42 && hev.from_occurrence == occ_b &&
          !hev.has_target);

    /* 7. Scale / DPI change (1.0 -> 2.0) during active capture -> cancels capture, keeps focus! */
    dup_b = usp_collection_find(col, "row", 99, occ_b);
    CHECK(dup_b && dup_b->visible);
    CHECK(!usp_collection_pointer(col, USP_DOWN, 7, bx, by).effect);
    CHECK(usp_collection_captured(col)->occurrence == occ_b);
    CHECK(stage_window(col, prog, vals, &m, scroll, 2.0, view_h, overscan, gap, 0, 0,
                       row_inst->provider->contract->role, 1, NULL, false, NULL));
    CHECK(usp_collection_present(col));
    CHECK(!usp_collection_captured(col));
    CHECK(usp_collection_focused(col) && usp_collection_focused(col)->owner == 99 &&
          usp_collection_focused(col)->occurrence == occ_b);
    CHECK(!usp_collection_pointer(col, USP_UP, 7, bx, by).effect);

    /* 8. Skipped presentation negative control: staged candidate NEVER authorizes invisible controls or mutates gen! */
    uint64_t gen_before = usp_collection_presented_generation(col);
    CHECK(!usp_collection_pointer(col, USP_DOWN, 8, bx, by).effect);
    CHECK(usp_collection_captured(col)->occurrence == occ_b);
    usp_collection_frame_spec skipped_spec = {
        .viewport = {0, 0, 360, view_h},
        .scale = 2.0,
        .axis = USP_COLLECTION_VERTICAL,
        .scroll_offset = 0,
    };
    usp_collection_entry ghost = {
        .control =
            {
                .site = "row",
                .occurrence = 555555,
                .owner = 99,
                .action = ACT_PLAY,
                .role = USP_BUTTON,
                .label = "Invisible Ghost",
                .length = strlen("Invisible Ghost"),
            },
        .model_index = 0,
        .rect = {0, 0, 360, 360},
        .semantic_role = "queue_row",
        .contract_version = 1,
    };
    CHECK(usp_collection_begin(col, prog, vals, &skipped_spec));
    CHECK(usp_collection_add(col, &ghost));
    CHECK(usp_collection_stage(col));
    CHECK(usp_collection_has_staged(col) && usp_collection_staged_count(col) == 1);
    /* Before presenting, ghost MUST NOT be pickable, findable, tabbable, or invocable; generation MUST NOT advance! */
    CHECK(usp_collection_presented_generation(col) == gen_before);
    CHECK(!usp_collection_find(col, "row", 99, 555555));
    CHECK(usp_collection_pick(col, bx, by, NULL)->occurrence == occ_b);
    CHECK(usp_collection_captured(col)->occurrence == occ_b);
    /* Discard skipped candidate -> presented state & generation intact, original release emits ONE valid command! */
    usp_collection_discard(col);
    CHECK(!usp_collection_has_staged(col) && usp_collection_presented_generation(col) == gen_before);
    CHECK(usp_collection_stats_snapshot(col).discarded_candidates == 1);
    cmd = usp_collection_pointer(col, USP_UP, 8, bx, by);
    CHECK(cmd.effect == USP_ACTIVATED && cmd.owner == 99 && cmd.occurrence == occ_b &&
          cmd.presented_generation == gen_before);
    CHECK(!usp_collection_pointer(col, USP_UP, 8, bx, by).effect);

    usp_collection_close(col);
    free(m.rows);
}

static void pinned_focus_and_explicit_handoff(const usp_program *prog, const usp_values *vals) {
    fake_model m = {0};
    init_model(&m);
    usp_collection *col = usp_collection_open(16);
    CHECK(col);
    const double view_h = 300.0;
    const double overscan = 60.0;
    const double gap = 4.0;

    /* Present around index 500 and focus row 500. */
    double scroll_500 = row_offset(&m, 498, gap);
    CHECK(stage_window(col, prog, vals, &m, scroll_500, 1.0, view_h, overscan, gap, 0, 0, "queue_row", 1, NULL, true,
                       NULL));
    CHECK(usp_collection_present(col));
    uint64_t occ_500 = m.rows[500].occurrence;
    const usp_collection_item *foc = usp_collection_focus_subject(col, "row", 42, occ_500);
    CHECK(foc && foc->occurrence == occ_500 && foc->visible);

    /* Scroll far away to row 5000 while retaining pinned focus on row 500. */
    double scroll_5000 = row_offset(&m, 5000, gap);
    usp_collection_window win = {0};
    CHECK(stage_window(col, prog, vals, &m, scroll_5000, 1.0, view_h, overscan, gap, 0, 0, "queue_row", 1, NULL, true,
                       &win));
    CHECK(win.has_pinned_focus && win.pinned_focus_index == 500 && win.pinned_focus_occurrence == occ_500);
    CHECK(usp_collection_staged_count(col) <= 16);
    CHECK(usp_collection_present(col));

    /* Row 500 remains focused as pinned off-screen, NOT visible, NOT pickable, and NOT invocable while invisible! */
    foc = usp_collection_focused(col);
    CHECK(foc && foc->occurrence == occ_500 && foc->pinned && !foc->visible && foc->clip.width == 0);
    CHECK(!usp_collection_invoke(col, foc->token, USP_ACTIVATE).effect);
    for (size_t i = 0; i < usp_collection_visible_count(col); ++i) {
        CHECK(usp_collection_visible_at(col, i)->occurrence != occ_500);
    }

    /* Tab forward from off-screen pinned focus (model_index 500) jumps cleanly into the visible window (>= 5000). */
    const usp_collection_item *tabbed = usp_collection_tab(col, false);
    CHECK(tabbed && tabbed->visible && tabbed->model_index >= 4998);

    /* Re-focus pinned row 500, then explicitly virtualize it with USP_HANDOFF_TARGET! */
    CHECK(usp_collection_focus_subject(col, "row", 42, occ_500));
    uint64_t target_occ = m.rows[5001].occurrence;
    usp_collection_handoff virt = {
        .policy = USP_HANDOFF_TARGET,
        .virtualize_offscreen = true,
        .target_site = "row",
        .target_owner = 42,
        .target_occurrence = target_occ,
    };
    CHECK(stage_window(col, prog, vals, &m, scroll_5000, 1.0, view_h, overscan, gap, 0, 0, "queue_row", 1, &virt, true,
                       NULL));
    /* Staged preview already highlights the handoff target before presentation! */
    bool staged_target_focused = false;
    for (size_t i = 0; i < usp_collection_staged_count(col); ++i) {
        const usp_collection_item *st = usp_collection_staged_at(col, i);
        if (st->occurrence == target_occ) {
            staged_target_focused = st->focused;
        }
    }
    CHECK(staged_target_focused);
    /* Live focus is still row 500 until present() succeeds! */
    CHECK(usp_collection_focused(col)->occurrence == occ_500);
    CHECK(usp_collection_present(col));

    CHECK(usp_collection_focused(col) && usp_collection_focused(col)->occurrence == target_occ);
    usp_collection_handoff_event hev = usp_collection_last_handoff(col);
    CHECK(hev.reason == USP_HANDOFF_VIRTUALIZED && hev.from_occurrence == occ_500 && hev.has_target &&
          hev.to_occurrence == target_occ && hev.presented_generation == usp_collection_presented_generation(col));

    usp_collection_close(col);
    free(m.rows);
}

static void order_clip_and_projected_picking(const usp_program *prog, const usp_values *vals,
                                             const usp_instance *album_inst) {
    /* Part A: Flat items with distinct logical/tab order, z_order paint order, clipping, label pass-through & disabled block. */
    usp_collection *col = usp_collection_open(16);
    CHECK(col);
    usp_collection_frame_spec fspec = {
        .viewport = {0, 0, 400, 300},
        .has_clip = true,
        .clip = {20, 20, 300, 200}, /* Active clip: [20, 320) x [20, 220) */
        .scale = 1.0,
        .axis = USP_COLLECTION_VERTICAL,
        .scroll_offset = 0,
    };
    CHECK(usp_collection_begin(col, prog, vals, &fspec));

    /* Logical 0: normal row at y=[10, 90), z_order=0 (clipped at top to y=[20, 90)). */
    usp_collection_entry e0 = {
        .control = {.site = "row",
                    .occurrence = 1,
                    .owner = 1,
                    .action = ACT_PLAY,
                    .role = USP_BUTTON,
                    .label = "Zero",
                    .length = 4},
        .model_index = 0,
        .rect = {10, 10, 200, 80},
        .z_order = 0,
    };
    /* Logical 1: lifted dragged row overlapping 0 and 2, z_order=10. */
    usp_collection_entry e1 = {
        .control = {.site = "row",
                    .occurrence = 2,
                    .owner = 1,
                    .action = ACT_PLAY,
                    .role = USP_BUTTON,
                    .label = "Lifted",
                    .length = 6},
        .model_index = 1,
        .rect = {40, 60, 200, 80},
        .z_order = 10,
    };
    /* Logical 2: normal row at y=[100, 180), z_order=0. */
    usp_collection_entry e2 = {
        .control = {.site = "row",
                    .occurrence = 3,
                    .owner = 1,
                    .action = ACT_PLAY,
                    .role = USP_BUTTON,
                    .label = "Two",
                    .length = 3},
        .model_index = 2,
        .rect = {10, 100, 200, 80},
        .z_order = 0,
    };
    /* Logical 3: disabled control at z_order=5 covering part of row 2 (blocks clicks to row 2, skipped by Tab). */
    usp_collection_entry e3 = {
        .control = {.site = "row",
                    .occurrence = 4,
                    .owner = 1,
                    .action = ACT_PLAY,
                    .role = USP_BUTTON,
                    .label = "Blocked",
                    .length = 7,
                    .disabled = true},
        .model_index = 3,
        .rect = {100, 145, 100, 35},
        .z_order = 5,
    };
    /* Logical 4: overlay label at z_order=20 covering lifted row 1 (must let pointer pass through!). */
    usp_collection_entry e4 = {
        .control = {.site = "header",
                    .occurrence = 5,
                    .owner = 1,
                    .action = 0,
                    .role = USP_LABEL,
                    .label = "Overlay",
                    .length = 7},
        .model_index = 4,
        .rect = {40, 60, 200, 80},
        .z_order = 20,
    };
    CHECK(usp_collection_add(col, &e0) && usp_collection_add(col, &e1) && usp_collection_add(col, &e2) &&
          usp_collection_add(col, &e3) && usp_collection_add(col, &e4));
    CHECK(usp_collection_stage(col) && usp_collection_present(col));

    /* Check visible paint order: z=0 (occ 1, 3) -> z=5 (occ 4) -> z=10 (occ 2) -> z=20 (occ 5). */
    CHECK(usp_collection_visible_count(col) == 5);
    const uint64_t expected_paint[] = {1, 3, 4, 2, 5};
    for (size_t i = 0; i < 5; ++i) {
        CHECK(usp_collection_visible_at(col, i)->occurrence == expected_paint[i]);
    }

    /* Check logical tab order: 1 -> 2 -> 3 -> 1 (skips disabled occ 4 and label occ 5). */
    CHECK(usp_collection_tab(col, false)->occurrence == 1);
    CHECK(usp_collection_tab(col, false)->occurrence == 2);
    CHECK(usp_collection_tab(col, false)->occurrence == 3);
    CHECK(usp_collection_tab(col, false)->occurrence == 1);
    CHECK(usp_collection_tab(col, true)->occurrence == 3);

    /* Check clip intersection and reverse hit picking. */
    CHECK(!usp_collection_pick(col, 15, 30, NULL)); /* Left of clip x=20 */
    CHECK(!usp_collection_pick(col, 50, 19, NULL)); /* Above clip y=20 */
    CHECK(usp_collection_pick(col, 25, 30, NULL)->occurrence == 1);
    /* In overlap of e0 (z=0), e1 (z=10), and label e4 (z=20): label passes through, lifted e1 wins! */
    CHECK(usp_collection_pick(col, 80, 75, NULL)->occurrence == 2);
    /* In overlap of e2 (z=0) and disabled e3 (z=5): disabled e3 blocks e2! */
    const usp_collection_item *blocked = usp_collection_pick(col, 120, 160, NULL);
    CHECK(blocked && blocked->occurrence == 4 && blocked->disabled);
    CHECK(!usp_collection_pointer(col, USP_DOWN, 1, 120, 160).effect);
    CHECK(!usp_collection_pointer(col, USP_UP, 1, 120, 160).effect);

    /* Part B: Overlapping 3D projected sleeves (i4 usp_projection) + flat overlay + collection clip! */
    usp_rect vp = {0, 0, 640, 480};
    usp_rect col_clip = {60, 40, 520, 400};
    usp_projection scene;
    CHECK(usp_projection_begin(&scene, vp, 900.0));
    /* Three sleeves in logical order 0, 1, 2: sleeve 0 & 1 intersect in depth (tilted opposite yaws), sleeve 2 is in front on the right. */
    const usp_pose poses[3] = {
        {.center = {230, 240, -20}, .yaw = 0.62, .pitch = -0.05, .roll = 0.0, .scale = 1.0},
        {.center = {320, 240, -20}, .yaw = -0.62, .pitch = -0.05, .roll = 0.0, .scale = 1.0},
        {.center = {440, 240, 20}, .yaw = -0.25, .pitch = 0.04, .roll = 0.0, .scale = 1.0},
    };
    for (int i = 0; i < 3; ++i) {
        CHECK(usp_projection_push(&scene, poses[i], NULL) &&
              usp_projection_add(&scene, (uint64_t)(i + 1), 220.0, 220.0) && usp_projection_pop(&scene));
    }

    usp_collection_frame_spec pspec = {
        .viewport = vp,
        .has_clip = true,
        .clip = col_clip,
        .scale = 1.0,
        .axis = USP_COLLECTION_HORIZONTAL,
        .scroll_offset = 0,
    };
    CHECK(usp_collection_begin(col, prog, vals, &pspec));
    for (int i = 0; i < 3; ++i) {
        char name[32];
        snprintf(name, sizeof name, "Sleeve %d", i + 1);
        usp_collection_entry pe = {
            .control =
                {
                    .site = "album",
                    .occurrence = (uint64_t)(i + 1),
                    .owner = 7,
                    .action = ACT_SELECT,
                    .role = USP_OPTION,
                    .label = name,
                    .length = strlen(name),
                },
            .model_index = (size_t)i,
            .z_order = 0,
            .semantic_role = album_inst->provider->contract->role,
            .contract_version = album_inst->provider->contract->version,
            .picture_handle = (uint64_t)(100 + i),
            .picture_generation = 3,
            .has_projection = true,
            .face = scene.faces[i],
        };
        CHECK(usp_collection_add(col, &pe));
    }
    /* Flat overlay button at top-right (z_order = 1) inside collection clip. */
    usp_rect overlay_box = {460, 60, 100, 40};
    usp_collection_entry ov = {
        .control = {.site = "row",
                    .occurrence = 99,
                    .owner = 7,
                    .action = ACT_PLAY,
                    .role = USP_BUTTON,
                    .label = "Action",
                    .length = 6},
        .model_index = 3,
        .rect = overlay_box,
        .z_order = 1,
    };
    CHECK(usp_collection_add(col, &ov));
    CHECK(usp_collection_stage(col) && usp_collection_present(col));

    /* Tab order stays logical: 1 -> 2 -> 3 -> 99. */
    CHECK(usp_collection_tab(col, false)->occurrence == 1);
    CHECK(usp_collection_tab(col, false)->occurrence == 2);
    CHECK(usp_collection_tab(col, false)->occurrence == 3);
    CHECK(usp_collection_tab(col, false)->occurrence == 99);

    /* Visible order: back sleeves (center.z=-40: 1, 2) -> front sleeve (center.z=+20: 3) -> flat overlay (99). */
    CHECK(usp_collection_visible_count(col) == 4);
    CHECK(usp_collection_visible_at(col, 0)->occurrence == 1);
    CHECK(usp_collection_visible_at(col, 1)->occurrence == 2);
    CHECK(usp_collection_visible_at(col, 2)->occurrence == 3);
    CHECK(usp_collection_visible_at(col, 3)->occurrence == 99);

    /* Dense grid sweep comparing usp_collection_pick against usp_projection_pick! */
    size_t hits_1 = 0, hits_2 = 0, hits_3 = 0, hits_overlay = 0;
    for (int y = 0; y < 480; y += 6) {
        for (int x = 0; x < 640; x += 6) {
            double px = (double)x + 0.5;
            double py = (double)y + 0.5;
            usp_collection_hit chit = {0};
            const usp_collection_item *got = usp_collection_pick(col, px, py, &chit);
            bool in_col_clip = px >= col_clip.x && px < col_clip.x + col_clip.width && py >= col_clip.y &&
                               py < col_clip.y + col_clip.height;
            if (!in_col_clip) {
                CHECK(!got);
                continue;
            }
            bool in_overlay = px >= overlay_box.x && px < overlay_box.x + overlay_box.width && py >= overlay_box.y &&
                              py < overlay_box.y + overlay_box.height;
            if (in_overlay) {
                CHECK(got && got->occurrence == 99 && !chit.projected);
                ++hits_overlay;
                continue;
            }
            usp_hit3 phit = {0};
            bool p_found = usp_projection_pick(&scene, px, py, &phit);
            CHECK((got != NULL) == p_found);
            if (p_found) {
                CHECK(chit.projected && got->occurrence == phit.id && fabs(chit.hit3.z - phit.z) < 1e-12);
                if (phit.id == 1) {
                    ++hits_1;
                } else if (phit.id == 2) {
                    ++hits_2;
                } else if (phit.id == 3) {
                    ++hits_3;
                }
            }
        }
    }
    CHECK(hits_1 > 50 && hits_2 > 50 && hits_3 > 50 && hits_overlay > 10);

    /* Click on sleeve 2 (verifying projected hit emits ONE valid registry-checked command). */
    double sx = scene.faces[1].bounds.x + scene.faces[1].bounds.width * 0.5;
    double sy = scene.faces[1].bounds.y + scene.faces[1].bounds.height * 0.5;
    usp_hit3 check_h;
    CHECK(usp_projection_pick(&scene, sx, sy, &check_h));
    uint64_t expected_occ = check_h.id;
    CHECK(!usp_collection_pointer(col, USP_DOWN, 10, sx, sy).effect);
    usp_command cmd = usp_collection_pointer(col, USP_UP, 10, sx, sy);
    CHECK(cmd.effect == USP_SELECTED && cmd.selected && cmd.owner == 7 && cmd.occurrence == expected_occ &&
          cmd.presented_generation == usp_collection_presented_generation(col));
    CHECK(usp_instance_accepts(album_inst, "select", NULL));

    /* Projected slider uses perspective-correct hit3.u for preview and value commit. */
    usp_projection slider_scene;
    CHECK(usp_projection_begin(&slider_scene, vp, 900.0));
    usp_pose spose = {.center = {320, 240, 0}, .yaw = 0.5, .scale = 1.0};
    CHECK(usp_projection_push(&slider_scene, spose, NULL) && usp_projection_add(&slider_scene, 1, 200.0, 40.0) &&
          usp_projection_pop(&slider_scene));
    CHECK(usp_collection_begin(col, prog, vals, &pspec));
    usp_collection_entry sl = {
        .control = {.site = "gain",
                    .occurrence = 77,
                    .owner = 7,
                    .action = ACT_GAIN,
                    .role = USP_SLIDER,
                    .label = "Tilt gain",
                    .length = 9,
                    .value = 20,
                    .maximum = 100},
        .model_index = 0,
        .has_projection = true,
        .face = slider_scene.faces[0],
    };
    CHECK(usp_collection_add(col, &sl) && usp_collection_stage(col) && usp_collection_present(col));
    usp_collection_hit sh = {0};
    const usp_collection_item *sitem = usp_collection_pick(col, 320.0, 240.0, &sh);
    CHECK(sitem && sh.projected && fabs(sh.hit3.u - 0.5) < 1e-6);
    CHECK(!usp_collection_pointer(col, USP_DOWN, 11, 320.0, 240.0).effect);
    CHECK(usp_collection_captured(col)->preview == 50);
    cmd = usp_collection_pointer(col, USP_UP, 11, 320.0, 240.0);
    CHECK(cmd.effect == USP_VALUE_SET && cmd.value == 50 && cmd.occurrence == 77);

    usp_collection_close(col);
}

static void touch_keyboard_artwork_and_surface_bridge(const usp_program *prog, const usp_values *vals) {
    usp_collection *col = usp_collection_open(8);
    CHECK(col);
    usp_collection_frame_spec spec = {
        .viewport = {0, 0, 320, 240},
        .scale = 1.0,
        .axis = USP_COLLECTION_VERTICAL,
        .scroll_offset = 0,
    };

    /* Borrowed artwork generation checks: unbound handle or stray generation rejected! */
    usp_collection_entry bad_art1 = {
        .control = {.site = "row",
                    .occurrence = 1,
                    .owner = 1,
                    .action = ACT_PLAY,
                    .role = USP_BUTTON,
                    .label = "A",
                    .length = 1},
        .rect = {0, 0, 320, 40},
        .picture_handle = 123,
        .picture_generation = 0,
    };
    CHECK(usp_collection_begin(col, prog, vals, &spec) && !usp_collection_add(col, &bad_art1) &&
          !usp_collection_stage(col));
    usp_collection_entry bad_art2 = bad_art1;
    bad_art2.picture_handle = 0;
    bad_art2.picture_generation = 5;
    CHECK(usp_collection_begin(col, prog, vals, &spec) && !usp_collection_add(col, &bad_art2) &&
          !usp_collection_stage(col));

    /* Build 3 controls: toggle (0), slider (1), button (2). */
    usp_collection_entry e0 = {
        .control = {.site = "toggle",
                    .occurrence = 10,
                    .owner = 3,
                    .action = ACT_TOGGLE,
                    .role = USP_SWITCH,
                    .label = "Loop",
                    .length = 4},
        .model_index = 0,
        .rect = {0, 0, 320, 40},
        .picture_handle = 123,
        .picture_generation = 1,
    };
    usp_collection_entry e1 = {
        .control = {.site = "gain",
                    .occurrence = 20,
                    .owner = 3,
                    .action = ACT_GAIN,
                    .role = USP_SLIDER,
                    .label = "Volume",
                    .length = 6,
                    .value = 5,
                    .maximum = 10},
        .model_index = 1,
        .rect = {0, 50, 320, 40},
    };
    usp_collection_entry e2 = {
        .control = {.site = "row",
                    .occurrence = 30,
                    .owner = 3,
                    .action = ACT_PLAY,
                    .role = USP_BUTTON,
                    .label = "Play",
                    .length = 4},
        .model_index = 2,
        .rect = {0, 100, 320, 40},
    };
    CHECK(usp_collection_begin(col, prog, vals, &spec));
    CHECK(usp_collection_add(col, &e0) && usp_collection_add(col, &e1) && usp_collection_add(col, &e2));
    CHECK(usp_collection_stage(col) && usp_collection_present(col));

    /* Identical restage reports zero staged dirty (idle-motion clean!). */
    CHECK(usp_collection_begin(col, prog, vals, &spec));
    CHECK(usp_collection_add(col, &e0) && usp_collection_add(col, &e1) && usp_collection_add(col, &e2));
    CHECK(usp_collection_stage(col));
    CHECK(usp_collection_staged_dirty(col).width == 0);
    usp_collection_discard(col);

    /* Advancing picture_generation marks only that item's clip dirty while preserving slot & token! */
    uint64_t tok0 = usp_collection_at(col, 0)->token;
    uint32_t slot0 = usp_collection_at(col, 0)->storage_slot;
    e0.picture_generation = 2;
    CHECK(usp_collection_begin(col, prog, vals, &spec));
    CHECK(usp_collection_add(col, &e0) && usp_collection_add(col, &e1) && usp_collection_add(col, &e2));
    CHECK(usp_collection_stage(col));
    usp_rect sdirty = usp_collection_staged_dirty(col);
    CHECK(sdirty.x == 0 && sdirty.y == 0 && sdirty.width == 320 && sdirty.height == 40);
    /* Synchronize staged collection into a usp_surface! */
    usp_surface *surf = usp_surface_open(8);
    CHECK(surf && usp_surface_begin(surf, prog, vals, 320, 240) && usp_surface_set_scale(surf, 1.0));
    CHECK(usp_collection_append_surface(col, surf, true) && usp_surface_stage(surf));
    CHECK(usp_surface_staged_count(surf) == 3 && usp_surface_count(surf) == 0);
    CHECK(usp_collection_present(col) && usp_surface_present(surf));
    CHECK(usp_surface_count(surf) == 3 && usp_surface_presented_generation(surf) == 1);
    CHECK(usp_collection_at(col, 0)->token == tok0 && usp_collection_at(col, 0)->storage_slot == slot0 &&
          usp_collection_at(col, 0)->picture_generation == 2);
    usp_surface_close(surf);

    /* Multi-touch isolation & cancellation. */
    CHECK(!usp_collection_touch(col, USP_DOWN, 1, 40, 20).effect);
    CHECK(usp_collection_captured(col)->occurrence == 10 && usp_collection_captured(col)->pressed);
    /* Second touch finger (id=2) and mouse pointer (id=1) cannot steal or cancel finger 1! */
    CHECK(!usp_collection_touch(col, USP_DOWN, 2, 40, 120).effect);
    CHECK(!usp_collection_touch(col, USP_CANCEL, 2, 40, 120).effect);
    CHECK(!usp_collection_pointer(col, USP_DOWN, 1, 40, 120).effect);
    CHECK(!usp_collection_pointer(col, USP_UP, 1, 40, 120).effect);
    CHECK(usp_collection_captured(col)->occurrence == 10 && usp_collection_captured(col)->pressed);
    /* Finger 1 moves outside (pressed=false), then back inside (pressed=true), then releases -> ONE command! */
    CHECK(!usp_collection_touch(col, USP_MOVE, 1, 40, 120).effect && !usp_collection_captured(col)->pressed);
    CHECK(!usp_collection_touch(col, USP_MOVE, 1, 40, 20).effect && usp_collection_captured(col)->pressed);
    usp_command cmd = usp_collection_touch(col, USP_UP, 1, 40, 20);
    CHECK(cmd.effect == USP_TOGGLED && cmd.selected && cmd.owner == 3 && cmd.occurrence == 10);
    CHECK(!usp_collection_captured(col));

    /* Touch cancel clears capture cleanly with zero command. */
    CHECK(!usp_collection_touch(col, USP_DOWN, 9, 40, 120).effect);
    CHECK(!usp_collection_touch(col, USP_CANCEL, 9, 40, 120).effect);
    CHECK(!usp_collection_captured(col));
    CHECK(!usp_collection_touch(col, USP_UP, 9, 40, 120).effect);

    /* Keyboard arrow / Home / End navigation and slider invocation. */
    CHECK(usp_collection_navigate(col, USP_NAV_FIRST)->occurrence == 10);
    CHECK(usp_collection_navigate(col, USP_NAV_PREV)->occurrence == 10); /* clamps at first */
    CHECK(usp_collection_navigate(col, USP_NAV_NEXT)->occurrence == 20);
    uint64_t slider_tok = usp_collection_focused(col)->token;
    CHECK(usp_collection_invoke(col, slider_tok, USP_INCREASE).value == 6);
    CHECK(usp_collection_invoke(col, slider_tok, USP_DECREASE).value == 4);
    CHECK(usp_collection_invoke(col, slider_tok, USP_MINIMUM).value == 0);
    CHECK(usp_collection_invoke(col, slider_tok, USP_MAXIMUM).value == 10);
    CHECK(!usp_collection_invoke(col, slider_tok, USP_ACTIVATE).effect);
    CHECK(usp_collection_navigate(col, USP_NAV_LAST)->occurrence == 30);
    CHECK(usp_collection_navigate(col, USP_NAV_NEXT)->occurrence == 30); /* clamps at last */
    usp_collection_blur(col);
    CHECK(!usp_collection_focused(col));

    /* Standalone mode without program/values + distinct owners with same occurrence allowed! */
    CHECK(usp_collection_begin(col, NULL, NULL, &spec));
    usp_collection_entry acc_a = e2;
    acc_a.control.owner = 100;
    acc_a.control.occurrence = 1;
    acc_a.rect = (usp_rect){0, 0, 320, 40};
    usp_collection_entry acc_b = e2;
    acc_b.control.owner = 200;
    acc_b.control.occurrence = 1;
    acc_b.rect = (usp_rect){0, 50, 320, 40};
    CHECK(usp_collection_add(col, &acc_a) && usp_collection_add(col, &acc_b));
    /* Duplicate (site, owner, occurrence) in same frame is rejected. */
    CHECK(!usp_collection_add(col, &acc_a) && !usp_collection_stage(col));
    /* Re-add cleanly and verify both distinct owners work independently. */
    CHECK(usp_collection_begin(col, NULL, NULL, &spec));
    CHECK(usp_collection_add(col, &acc_a) && usp_collection_add(col, &acc_b));
    CHECK(usp_collection_stage(col) && usp_collection_present(col));
    CHECK(usp_collection_find(col, "row", 100, 1) && usp_collection_find(col, "row", 200, 1));

    usp_collection_close(col);
}

static void null_and_error_checks(void) {
    CHECK(!usp_collection_open(0) && !usp_collection_open(USP_COLLECTION_CAPACITY + 1));
    usp_collection_close(NULL);
    CHECK(!usp_collection_presented_generation(NULL) && !usp_collection_count(NULL));
    CHECK(!usp_collection_visible_count(NULL) && !usp_collection_at(NULL, 0));
    CHECK(!usp_collection_visible_at(NULL, 0) && !usp_collection_find(NULL, "row", 1, 1));
    CHECK(!usp_collection_pick(NULL, 0, 0, NULL) && !usp_collection_focused(NULL));
    CHECK(!usp_collection_captured(NULL) && !usp_collection_tab(NULL, false));
    CHECK(!usp_collection_navigate(NULL, USP_NAV_NEXT) && !usp_collection_invoke(NULL, 1, USP_ACTIVATE).effect);
    CHECK(!usp_collection_pointer(NULL, USP_DOWN, 1, 0, 0).effect);
    CHECK(!usp_collection_touch(NULL, USP_DOWN, 1, 0, 0).effect);
    usp_collection_cancel(NULL);
    usp_collection_discard(NULL);
    usp_collection_blur(NULL);
    usp_collection_clear_dirty(NULL);
}

int main(void) {
    null_and_error_checks();
    usp_program *prog = malloc(sizeof *prog);
    CHECK(prog);
    CHECK(usp_compile(doc_source, sizeof doc_source - 1, doc_schema, 1, prog, NULL, NULL));

    /* Register i2 contracts for queue_row and album_sleeve. */
    static const usp_field row_fields[] = {
        {.name = "enabled",
         .initial = {.type = USP_EXPR_BOOL, .boolean = true},
         .permitted_signals = UINT64_C(1),
         .presence = USP_REQUIRED,
         .form = USP_EXPRESSION_ONLY},
        {.name = "tint",
         .initial = {.type = USP_EXPR_RGB, .rgb = {1, 1, 1}},
         .permitted_signals = UINT64_C(1),
         .presence = USP_DEFAULT,
         .form = USP_EITHER},
    };
    static const usp_field album_fields[] = {
        {.name = "enabled",
         .initial = {.type = USP_EXPR_BOOL, .boolean = true},
         .permitted_signals = UINT64_C(1),
         .presence = USP_REQUIRED,
         .form = USP_EXPRESSION_ONLY},
    };
    static const usp_action_spec play_actions[] = {{.name = "play"}};
    static const usp_action_spec select_actions[] = {{.name = "select"}};
    static const usp_contract row_contract = {
        .kind = "button",
        .version = 1,
        .role = "queue_row",
        .fields = row_fields,
        .field_count = 2,
        .signal_specs = doc_schema,
        .signal_count = 1,
        .actions = play_actions,
        .action_count = 1,
    };
    static const usp_contract album_contract = {
        .kind = "option",
        .version = 1,
        .role = "album_sleeve",
        .fields = album_fields,
        .field_count = 1,
        .signal_specs = doc_schema,
        .signal_count = 1,
        .actions = select_actions,
        .action_count = 1,
    };
    static const usp_provider providers[] = {
        {.owner = "workspace", .contract = &row_contract},
        {.owner = "workspace", .contract = &album_contract},
    };
    usp_registry reg = {0};
    CHECK(usp_registry_freeze(&reg, providers, 2, NULL, 0, NULL));
    usp_instance row_inst, album_inst;
    CHECK(usp_registry_bind(&reg, "workspace", 1, prog, NULL, (size_t)usp_find_site(prog, "row"), &row_inst, NULL));
    CHECK(usp_registry_bind(&reg, "workspace", 1, prog, NULL, (size_t)usp_find_site(prog, "album"), &album_inst, NULL));

    usp_expr_value inputs[] = {{.type = USP_EXPR_BOOL, .boolean = true}};
    usp_values vals;
    CHECK(usp_evaluate(prog, NULL, inputs, &vals, NULL));

    large_model_10000(prog, &vals, &row_inst);
    duplicate_recording_press_hazards(prog, &vals, &row_inst);
    pinned_focus_and_explicit_handoff(prog, &vals);
    order_clip_and_projected_picking(prog, &vals, &album_inst);
    touch_keyboard_artwork_and_surface_bridge(prog, &vals);

    free(prog);
    puts("collection tests passed");
    return 0;
}
