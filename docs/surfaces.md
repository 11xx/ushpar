# Native control surfaces

A [surface](../include/ushpar/surface.h) retains one ordered list of labels,
buttons, switches, options and horizontal sliders. Painting, picking, keyboard
focus and semantic actions all read that list. The host supplies the model and
applies commands. The [document](language.md) places and styles controls.

## Try Sound desk

[Sound desk](../examples/console/) simulates three microphones and three
outputs. Each device keeps its own level and switches for the lifetime of the
process. Muting blocks level changes. Enabling the volume limit clamps the
selected output to 80%. Reset restores the defaults for all six devices and
keeps the open tab. The waveforms are static decoration. The example opens
no audio device and saves no settings.

Run the following targets from the repository root. The example uses GNU
Make 4.3 or later and a C11 toolchain. Each target builds its dependencies
in the example's output directory.

| Command | Result |
| --- | --- |
| `make -C examples/console events` | Compiles the design to C and tests the parser-free host without graphics |
| `make -C examples/console check` | Adds CPU rendering, three PNGs, section sizes, symbols and direct shared library checks |
| `make -C examples/console check-window` | Exercises the SDL adapter on a hidden window with the dummy video driver |
| `make -C examples/console window` | Builds the optional desktop executable |
| `examples/console/build/sound-desk` | Opens the desktop window |

CPU rendering uses Umber's CPU and core archives, FreeType and HarfBuzz.
Supply the Umber installation prefix with `PREFIX` if necessary. Set
`NOTO_DIR` to the directory containing `NotoSans-Regular.ttf`,
`NotoSans-SemiBold.ttf` and `NotoSansMono-Medium.ttf` when building.
The default is `/usr/share/fonts/noto`. PNG replay requires libpng and
the link checks use GNU binutils on ELF. The window targets require SDL3.
Use a fresh `OUT` directory when changing build or font settings.

Open `wide.png`, `changed.png` and `narrow.png` in the output directory
(default `examples/console/build`). The first shows 15 controls, the second
a muted input and adjusted output, the third a 360-pixel-wide single group.
At widths below 780 the tabs choose the visible group. The logical canvas
requires at least 360 by 712 units. The adapter scales it to the window.
Use Tab and Shift+Tab to move, Enter or Space to activate, arrows for one
slider step, Home and End for the endpoints and Escape to cancel a press.
Mouse and touch commit on release inside the target.

Edit [sound.ush](../examples/console/sound.ush) and rebuild. For example,
change the `pitch` parameter on `source` to adjust row spacing on both sides.
The build-time [compiler host](../examples/console/bake.c) checks the
application schema and layouts before emitting a constant program. Only
that program, [native controls](../examples/console/desk.c) and runtime
objects are needed for the event replay. The PNG replay adds a
[renderer](../examples/console/paint.c). Neither replay links the document
parser, player, Studio editor, SDL or a Vulkan backend.

Read `size -A` for executable code and read-only data separately. The
constant program reserves the entire bounded program structure, including
unused expression slots. The event replay prints its size. The size target
also writes `symbols.txt` and `dynamic.txt`. Umber's core may include
`umber_default_studio`, the default lighting description.

## Build a frame

Include `<ushpar/surface.h>` and link `libushpar.a` and the math library.
Call `usp_surface_open` with a capacity from 1 to 1024. Both the current
and candidate frames fit in that allocation. Evaluate a validated program
with the host's signals, then present controls in paint and tab order.

For example, each row of a settings list can use the same site.

```text
ushpar 1 preferences alerts
title Alerts
version 1
site rule switch
  bind x = 12
  bind y = 12
  bind step_y = 52
  bind width = width_px - 24
  bind height = 48
  bind enabled = allowed
  bind tint = #8ee8cc
```

With scalar `width_px` and boolean `allowed` in that order, a two-row
host can publish the following frame.

```c
#include <ushpar/surface.h>

static bool alerts(usp_surface *s, const usp_program *p, double width,
                   bool allowed, uint64_t account, bool messages, bool mentions) {
    usp_expr_value inputs[] = {
        {.type = USP_EXPR_SCALAR, .scalar = width},
        {.type = USP_EXPR_BOOL, .boolean = allowed},
    };
    usp_values values;
    usp_control row = {
        .site = "rule", .owner = account, .action = 1, .role = USP_SWITCH,
        .occurrence = 73, .label = "Messages", .length = 8,
        .selected = messages, .disabled = !allowed,
    };
    if (p->signal_count != 2 || !usp_evaluate(p, NULL, inputs, &values, NULL) ||
        !usp_surface_begin(s, p, &values, width, 124) ||
        !usp_surface_add(s, row)) {
        return false;
    }
    row.ordinal = 1;
    row.occurrence = 29;
    row.label = "Mentions";
    row.selected = mentions;
    return usp_surface_add(s, row) && usp_surface_commit(s);
}
```

Use a validated compiled program with its matching evaluation. The host
checks surface, capabilities, required sites and any application-specific
constraints. Each added site must match its native role. Names are
NUL-terminated identifiers. Labels are copied from nonempty single-line UTF-8
slices up to 95 bytes. A label has action zero. Interactive controls require
a nonzero action. Only switches and options use `selected`. Only sliders
use `value` and `maximum`, with a positive maximum and integer values from
zero through that maximum.

| Binding | Type | Rule |
| --- | --- | --- |
| `x`, `y`, `width`, `height` | scalar | Required local rectangle for `usp_surface_add` and `usp_surface_group` |
| `step_x`, `step_y` | scalar | Multiply by the host's ordinal and add to the origin. Default zero |
| `tint` | RGB | Defaults to white |
| `enabled` | boolean | Defaults to true. False disables the control. A host-disabled control stays disabled |

Other bindings on an added site reject the frame. The pair of site name
and occurrence must be unique across the frame. Keep the occurrence tied
to a logical item across reorderings. Change its ordinal to move it. Put
the account, device or binding generation in `owner` and change it when
the underlying target changes. Use distinct action, owner or occurrence
values where the host must distinguish two commands.

Use `usp_surface_place` for controls measured by a host layout engine such
as [Gishur](gishur.md). Pass the full rectangle and its clip in the current
parent's units. This replaces the rectangle and step bindings, which may
be omitted. The surface still applies `enabled` and `tint`, intersects the
clip with the control and all ancestors, and uses the full rectangle for
slider values. Pass the rectangle twice for no extra clipping, or a zero
clip to keep a hidden item in the list.

`usp_surface_push` clips to a parent-local rectangle, translates the origin
to its top left and scales the child coordinates. `usp_surface_group` adds
a label and enters its rectangle at the current scale. Pair each with
`usp_surface_pop`. The depth limit is 16. Local and transformed origins
and step magnitudes are bounded by one million units. Dimensions and
accumulated scales must be between 0.000001 and 1000000 inclusive.
Clip dimensions may range from zero through 1000000.

Publication is atomic. A failed add, stack operation, capacity check or
unbalanced commit leaves the old frame, focus and press intact. Start a
fresh candidate with `usp_surface_begin`. Call `usp_surface_set_scale` inside a
candidate to record the display scale factor; a scale change between frames
cancels any active pointer capture and invalidates the viewport while
preserving compatible keyboard focus. If authority changes before a
replacement can be published, call `usp_surface_cancel` immediately and
reject unauthorized commands in the host. Each frame has a bounded index
of site and occurrence pairs. Hash collisions require exact key checks.
Present only the visible window of a large list, or use a
[virtualized collection](collections.md) for bounded paging, slot recycling and
explicit focus handoff.

For presentation-fenced rendering, finish a candidate with `usp_surface_stage`
instead of `usp_surface_commit`. Staging validates the candidate and previews
visual focus/pressed state in `usp_surface_staged_count` and
`usp_surface_staged_at` without replacing the presented live frame, focus,
capture or `usp_surface_presented_generation`. Call `usp_surface_present` only
after presentation succeeds to promote the candidate and advance
`usp_surface_presented_generation`, or call `usp_surface_discard` if
presentation is skipped or fails. Legacy callers using `usp_surface_commit`
advance `usp_surface_presented_generation` when `usp_surface_presented`
acknowledges presentation. Every returned `usp_command` carries the
authorizing `presented_generation`.

## Present and route events

Walk `usp_surface_count` and `usp_surface_at` in order. Paint each node at
`rect`, restricting all ink to the intersection in `clip`. Empty clips
are invisible. Rectangles exclude their right and bottom edges. The picker
searches front to back. Labels let events through. Disabled controls cover
controls beneath. For modal views also disable or omit underlying tab stops.

`usp_surface_dirty` accumulates a bounding rectangle for changed old and
new clips, including input feedback. A zero width means there is no pending
surface damage. Redraw every intersecting layer in paint order and call
`usp_surface_presented` after successful presentation. The host owns damage
for resources outside the retained nodes and for window expose events.

Feed pointer phases to `usp_surface_pointer` with a distinct ID for each
contact and coordinates in the surface's units. The first press captures
one pointer. Motion updates `pressed` and slider `preview` without changing
the model. Release must hit the captured control. Removal, disabling,
rebinding, a changed label or value, a changed hit rectangle or clip, and
another control covering the press origin all cancel capture at publication.
Use `USP_CANCEL` for a single contact or `usp_surface_cancel` for focus loss.

Expose each visible node's label, role, bounds, selected or range state,
focus, disabled state and token to a native accessibility adapter. The
surface provides data and actions. Platform announcements and registration
belong to the host. `usp_surface_tab` cycles through enabled visible controls,
`usp_surface_focus` moves focus to a specific eligible `(site, occurrence)`,
`usp_surface_blur` clears focus and `usp_surface_captured` inspects any active
capture. Invoke the focused node's token for keyboard input or a specific
node's token for a semantic action. Tokens are local to one live surface. Stale
tokens return `USP_NO_EFFECT`. Obtain fresh node pointers after mutations.

| Kind | Request | Result |
| --- | --- | --- |
| `label` | None | No effect |
| `button` | `USP_ACTIVATE` | `USP_ACTIVATED` |
| `switch` | `USP_ACTIVATE` | `USP_TOGGLED` with proposed selection |
| `option` | `USP_ACTIVATE` | `USP_SELECTED` with selection true |
| `slider` | `USP_DECREASE`, `USP_INCREASE`, `USP_MINIMUM`, `USP_MAXIMUM` | `USP_VALUE_SET` with proposed value |

Validate each returned command against current host authority. Apply the
typed payload once and publish the resulting state. The document supplies
no callbacks or application effects. Close the surface with
`usp_surface_close` when its host ends.
