# Replaying a player pin

A pin records the last completed player frame. It keeps the scene at the
marked instant, even when playback continues. The player and its music
library can be closed during inspection.

## Capture and find a pin

In a development build of Muzaiten, press **F9** in Now Playing. Click a
control or an area of the scene, type a note and press **Enter**. Use
**Shift+Enter** for a line break. **Esc** closes the card. **F9** leaves pin
mode. The note follows the selected control across layout changes. A queue
pin follows its occurrence while that occurrence is visible. **Retake**
captures a fresh frame under a new name and preserves the note.

The local Umber pin collection is scoped by style and design ID. Built-ins
use `pins-<style>.json` and installed designs use `pins-<style>-<id>.json`.
Find the note by its number or text. The `shot_umbf` field points to the
frame. Replace its final extension to find the related files.

| Extension | Contents |
| --- | --- |
| `.umbf` | Exact clean RGBA pixels in an Umber image frame |
| `.jxl` | Lossless screenshot when JPEG XL encoding is available |
| `.ush` | Exact editable UTF-8 design, including comments and line endings |
| `.replay.json` | Selected site, source spans, evaluated properties, inputs and renderer settings |
| `.replay` | Self-contained source, scene, signals and pixels needed for rendering |

Treat the files as private screenshots and source code. The replay includes
the visible cover tiles and rendered label pixels. Its signals can reveal
playback position, duration, volume and instantaneous spectrum levels.
The host excludes media paths, queue records, hidden cover tiles, editor
overlays, note text and audio from the replay. Review any personal
information in the authored source before sharing it.

## Locate the property

The metadata uses `ushpar-replay/1`. The stable site name selects the
component in the source. `node_id` distinguishes occurrences. `box` gives
the captured rectangle in output pixels, and `u` and `v` give the relative
point inside it. The original x coordinate is `box[0] + u * box[2]`.

Read `properties` for the selected site and `scene_properties` for global
lighting when another site is selected. A parameter gives the literal
spelling, range and evaluated value. A binding gives the expression, its
result and the inputs used by the expression. Read offsets and lengths as
zero-based byte ranges in the original UTF-8 bytes. Line and byte column
numbers start at one.

The [command-line editor](cli.md) can inspect a copy of the source. For a
capture named `mark`, compare the hash printed by `ushpar check mark.ush`
with `source_hash` before applying the saved spans. The 16-digit hexadecimal
hash identifies the exact bytes and carries no proof of authorship.

```sh
ushpar check mark.ush
ushpar inspect mark.ush
```

In a Glasswave capture with a `play.amber` literal of `1`, the following
creates a separate candidate and changes only the amber gain.

```sh
mkdir -m 700 trial &&
cp mark.ush trial/candidate.ush &&
ushpar set trial/candidate.ush play.amber 1.3 --expect 1 --revision "$(jq -r .source_hash mark.replay.json)"
```

## Render the captured instant

Render the original and the candidate into separate PNGs. The player defaults
to Vulkan. For a capture marked `"renderer": "cpu"`, add `--cpu` to both
commands. This option also selects software rendering on a machine without
Vulkan.

```sh
ushpar-player --replay mark.replay --shot trial/original.png
ushpar-player --replay mark.replay --source trial/candidate.ush --shot trial/candidate.png
```

The [replay API](../player/src/replay.h) accepts the `.replay` file alone.
It can render the captured scene without reopening the sibling source or
reacquiring artwork, fonts, audio or playback state. A candidate program of
the same style reevaluates optical settings against the captured inputs.
The main layout, label pixels and animation pose stay fixed. Evaluate layout
edits in the player.

The `overrides` array records controls whose live values differ from their
authored defaults. A candidate keeps each live value when the site,
parameter and authored number still match. An explicitly changed literal
wins. The new parameter bounds must allow any retained live value.

For pixel comparisons, use the same renderer, shader build, graphics
adapter and driver. Two Vulkan devices can select different adapters,
including a software implementation. The metadata records the optical
scale and includes the adapter and driver strings when available. Use
the `.umbf` or `.jxl` as the pixel reference across devices.

## Native integration

Call `gw_replay_save` with a fresh filename stem, the completed view, the
matching source editor and a resolved target. A pending design activation
needs a completed draw before capture. The writer creates private files and
refuses an existing destination. Keep the previous capture references until
the new set succeeds.

Open a replay with `gw_replay_open`. Allocate four bytes per output pixel
using `gw_replay_width` and `gw_replay_height`. Pass a dedicated offscreen
GPU to `gw_replay_render` for Vulkan, or a null GPU for software. A null
candidate uses the original shader inputs. The optional candidate leaves
the replay unchanged. Release the replay with `gw_replay_close`.

The compressed file uses gzip and the native player uniform layout.
A matching byte order, art tile size and signal schema are required.
The file limit is 160 MiB, with at most 16,384 pixels along either side and
33,554,432 pixels in total. Edited designs remain portable as UTF-8 source.

A projection can pin only a successfully submitted frame. Check
`gw_submitted` and resolve the target in that same view. Pending GPU
pipelines use the submitted software image. A staged composite needs a
successful `gw_finish` before capture. A skipped submission, invalidated
subject or changed atlas blocks capture until the projection submits
again. This prevents combining old labels and uniforms with new art.

The pointers in `gw_last_snapshot` borrow the view and its shared scene.
Consume them before another draw attempt, edit, scene tick or close.
A clean capture, comparison or replay does not advance the shared clock.
Save a pin before the next tick when the exact sample must persist.
