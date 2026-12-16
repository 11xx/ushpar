# Virtualized collections

A [collection](../include/ushpar/collection.h) retains a bounded visible window
over an arbitrarily large host model without allocating one document site per
record or fetching data inside the SDK. It separates data paging, measured
geometry, visible paint order, clipping and input routing while binding all of
them to a single monotonic presented generation.

Include `<ushpar/collection.h>` and link `libushpar.a` and the math library.
Open a collection with `usp_collection_open` and a fixed capacity between 1 and
`USP_COLLECTION_CAPACITY` (1024). All storage for both the presented frame and
the candidate frame lives in that single allocation.

## Plan a bounded window

The host owns the backing data model and all asynchronous fetches. Use
`usp_collection_plan_window` to compute the contiguous model range `[start,
start + count)` covering the viewport plus overscan:

- Supply a synchronous `usp_collection_extent_fn` callback for variable-extent
  rows (including text measured with [Gishur](gishur.md)), or pass `NULL` to
  compute the window in O(1) from `estimated_extent` and `gap`.
- Supply `anchor_index` and `anchor_offset` from the previous frame's window
  to avoid rescanning from zero during scroll updates.
- When a focused or captured subject lies outside the planned window,
  `usp_collection_window` reports its identity and reserves capacity inside
  `max_items` so the host can retain it pinned or hand focus off explicitly.

## Identity, storage recycling and borrowed artwork

Logical subject identity is the triple `(site, owner, occurrence)` within a
frame. Keep `occurrence` pinned to the logical item across insertions,
reorderings and scrolls. Put account, connection, queue or binding authority in
`owner` so replacing an underlying target invalidates stale captures and focus.
Duplicate `(site, owner, occurrence)` keys in the same candidate fail the frame.

Storage slot indices (`storage_slot` in `0 .. capacity - 1`) are recycled
across frames as items enter and leave the retained window. Surviving subjects
keep their storage slot and live token; newly entered subjects reuse vacated
slots with fresh monotonic tokens and never inherit focus, capture or press
state from prior occupants.

Borrowed artwork references (`picture_handle`) must bind to an explicit
nonzero `picture_generation`. Passing a nonzero handle with generation zero, or
a zero handle with a nonzero generation, rejects the candidate. Advancing
`picture_generation` invalidates the item's clip in `usp_collection_staged_dirty`
while preserving subject identity.

Optional `semantic_role` and `contract_version` fields carry host or
[component registry](registry.md) metadata (for example `contract->role` from a
bound `usp_instance`) without requiring `libushpar-registry.a` at link time.

## Staged presentation and generation fencing

Candidate frames follow an explicit stage-then-present lifecycle:

1. Call `usp_collection_begin` with `usp_collection_frame_spec` (viewport,
   optional clip, display `scale`, axis and `scroll_offset`) and optional
   compiled `program` + `values` for site `enabled` and `tint` bindings.
2. Optionally call `usp_collection_set_handoff` to declare focus handoff
   behavior for this frame.
3. Add each bounded window item (and any pinned off-screen focused subject) via
   `usp_collection_add` in logical/tab order.
4. Call `usp_collection_stage` to freeze the candidate, build its sorted
   visible paint order and preview visual focus/pressed state without mutating
   the live presented frame.
5. Paint from `usp_collection_staged_visible_count` and
   `usp_collection_staged_visible_at` (or inspect damage via
   `usp_collection_staged_dirty`).
6. Call `usp_collection_present` only after presentation succeeds. This
   atomically promotes the candidate, reconciles storage slots, focus, capture
   and tokens, clears dirty damage and advances
   `usp_collection_presented_generation` by one.

If presentation is skipped or fails, call `usp_collection_discard` (or begin a
later candidate). A discarded or unpresented candidate never advances
`presented_generation`, never mutates focus or capture, and never authorizes
picking, tabbing or invoking controls from the unpresented frame.

Use `usp_collection_append_surface` to place a collection's staged or presented
items into an active [control surface](surfaces.md) candidate alongside chrome
controls.

## Order, projection, focus and input

The collection keeps logical order, paint order and hit picking distinct:

- **Logical / tab order** follows item insertion order (`usp_collection_at`).
  `usp_collection_tab` cycles through enabled visible items;
  `usp_collection_navigate` moves with `USP_NAV_PREV`, `USP_NAV_NEXT`,
  `USP_NAV_FIRST` and `USP_NAV_LAST` without wrapping.
- **Visible / paint order** (`usp_collection_visible_at`) includes only items
  with a non-empty clipped region, sorted back-to-front by `z_order`, then
  projected items ordered by world center depth before flat items in the same
  `z_order`, breaking ties stably by logical order.
- **Reverse hit picking** (`usp_collection_pick`) searches from the highest
  `z_order` band downward. Within each band, flat controls check clipped
  rectangles in reverse paint order, and [projected](projection.md) items
  (`has_projection = true`) resolve mutual 3D overlap with perspective-exact
  `usp_face_hit` while enforcing the collection clip. Labels pass pointer and
  touch hits through; disabled interactive controls block controls beneath.

Both `usp_collection_pointer` and `usp_collection_touch` track capture by input
kind and contact ID so simultaneous contacts cannot interfere. A capture
survives presentation only if `(site, owner, occurrence)`, action, role,
enabled state, label, value, selection, display `scale`, geometry/projection
and hit order at the press origin all remain unchanged. Any removal, owner
change, reorder, move, occlusion or scale change cancels capture cleanly. A
valid release emits at most one `usp_command` stamped with the authorizing
`presented_generation`; stale or canceled releases emit `USP_NO_EFFECT`.

A focused item retained with `pinned = true` outside the visible clip keeps
focus while invisible, cannot be picked or invoked until visible again, and
hands off only when removed, disabled, owner-changed or explicitly virtualized
with `virtualize_offscreen = true`. Inspect `usp_collection_last_handoff` after
presentation for the recorded transition and reason.
