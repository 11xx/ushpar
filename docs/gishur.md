# Measuring controls with Gishur

The optional [Gishur adapter](../include/ushpar/gishur.h) connects a
Gishur layout to a [control surface](surfaces.md). Gishur measures text,
distributes space and positions scrolled children. The surface keeps the
resulting rectangles, labels, focus and actions together. A host can use
the same nodes for paint, pointer events, keyboard navigation and native
accessibility bounds.

Include `<ushpar/gishur.h>` and link `-lushpar-gishur -lgishur -lushpar -lm`.
The runtime accepts a compiled program. A host that compiles source text
also needs the author library. Neither layout nor input requires a renderer.

## A responsive settings list

Run `make check-gishur` with Gishur available through `pkg-config`. The
[example and tests](../tests/gishur.c) use this document with a boolean
signal named `allowed`.

```text
ushpar 1 preferences alerts
title Alerts
version 1
site heading label
site rule switch
bind enabled = allowed
bind tint = allowed ? #ff0000 : #0000ff
```

Create one `usp_gishur_item` for the heading and one per rule, in paint
and tab order. Keep each Gishur ID unique across the layout. Keep each
surface occurrence stable within its site. A model key can serve both
purposes when it is globally unique. Pure containers need only Gishur
declarations.

The following helper makes a text row under an existing column. Supply
a Gishur text host using the same font metrics as the renderer. The text
host in the tests uses a fixed advance for its ASCII fixture.

```c
#include <ushpar/gishur.h>

bool rule_row(const usp_gishur_item *item, gishur_node_idx column,
              gishur_rev revision, gishur_decl *out) {
    if (!usp_gishur_text(item, column, revision, 9, out)) {
        return false;
    }
    out->padding = gishur_edges_all(12);
    out->width = gishur_size_grow(0, 0);
    return true;
}
```

The declaration borrows the control label. Keep those bytes alive through
the solve, including any future retained solves. Advance the declaration
revision when changing a label or its measurement inputs and the environment
revision when changing shared font metrics.

1. Allocate the Gishur context with `gishur_required_memory` and `gishur_init`.
   Open a surface sized for the controls, including hidden rows.
2. Evaluate the document once per input change. In the example a root row
   places the heading beside a scrolling column at widths of 300 units or
   more. A vertical root stacks them on narrower screens.
3. Solve the layout with `gishur_solve_decls`. After success, call
   `usp_gishur_publish(surface, program, values, ctx, items, count)` to
   replace the entire surface. The adapter reads the committed frame and
   resolves items by ID, so declaration indices may change on reorder.
4. For scroll changes use `gishur_reposition_scrolls` and publish again.
   This path reuses text measurements and evaluated values. A change to
   `enabled` or `tint` alone needs only evaluation and publication.
5. For presentation-fenced surfaces use `usp_gishur_stage` with an explicit
   display scale, paint from the staged nodes and call `usp_surface_present`
   only after presentation succeeds (or `usp_surface_discard` if skipped).

## Virtualized collections

Large models should declare only the bounded visible and overscan window in
Gishur. Plan the slice with `usp_collection_plan_window`, build fit-sized text
declarations for those items with `usp_gishur_collection_text`, solve Gishur,
and stage the result into a [collection](collections.md) with
`usp_gishur_collection_stage`. Off-screen pinned subjects omitted from the
Gishur tree may set `bypass_layout = true` when `entry.pinned` is true; their
clip is forced empty so they remain unpickable while keeping focus ownership.
Call `usp_collection_present` only after presentation succeeds.

## Bounds and failure

Each surface node keeps its full box and the visible rectangle from
`gishur_ctx_node_visible_rect`, further clipped to the surface viewport.
Use logical coordinates for pointer events. The surface's paint order
determines overlap priority, so put overlays last. Fully clipped controls
stay in the list with an empty clip and cannot receive focus or actions.
Changing the clip or position during a press cancels that capture.

The adapter allocates no heap storage. Two bounded stack arrays use 8 KiB
for the item index and up to 1024 resolved node indices. The adapter scans
the layout once to reject missing or ambiguous IDs. Publish a bounded
window for large lists to limit layout and input work. Repeated mappings,
invalid controls, exhausted surface capacity or boxes outside the surface
limits fail publication. Mapped controls require positive dimensions even
when clipped. Omit collapsed controls or give them a positive minimum.

A failed layout solve preserves the previous Gishur frame. A failed surface
publication preserves the previous surface independently. Check both
results and paint the last successful surface until the replacement is ready.
