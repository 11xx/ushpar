# Preview a player design

Run `make player` from the repository root. The two desktop programs use
a synthetic queue, generated artwork and a simulated playback clock.
They never open a music library or play audio.

```sh
player/build/glasswave --style aurora
player/build/ushpar-player --source examples/loupe.ush
```

**glasswave** uses four built-in designs and links without the source
compiler, editor, package reader or replay code. **ushpar-player** also
opens editable [source](language.md), [packages](packages.md) and
[captured frames](replay.md). Run either program with `--help` for its
options.

## Work with a design

Choose a built-in with `--style glasswave|sleeve|groove|aurora` or load
one file with `--source`. The player derives the style from the source's
scene. A package must declare the same manifest as its embedded source.
The player checks the signal schema, required capabilities, components,
properties and bindings before activation. Use a regular file with the
extension `.ush` or `.ushpack`. A source can contain up to 1 MiB.

The [Loupe example](../examples/loupe.ush) uses the Groove scene. Drag
**Focus** up or right to move the large lens across the record. With the
knob focused, arrows change it by 5%, Shift gives finer steps and Home
and End select the endpoints. A touch drag works like a mouse drag.

| Key | Effect |
| --- | --- |
| 1, 2, 3, 4 | Select Glasswave, Sleeve, Groove or Aurora |
| V | Cycle built-in designs |
| R | Reload the file supplied with `--source` |
| Tab, Shift+Tab | Move focus |
| Space | Toggle simulated playback when a knob does not have focus |
| P, N | Select the previous or next track |
| M | Toggle reduced motion |
| Esc | Cancel a held control or leave the demo |

Edit the source in a text editor and press **R**. File, compile,
validation and preview errors go to standard error and leave the current
design active. Reload checks expressions against the available frame.
Later changes to playback or layout can expose a different evaluation
error. A live frame can fall back to its built-in style on that error.
Headless exports report the error and stop.

`--set focus=0.75` supplies a live knob value at startup. Use the site
name, with a value from zero to one. Repeat the option once per different
knob. A reload of the same design retains an adjusted value when the
knob name and authored angle still match. Changing the authored angle
selects the new value. The player writes no adjustments back to the file.

## Render offscreen

```sh
player/build/ushpar-player --source examples/loupe.ush --set focus=0.1 \
    --time 2.5 --size 960x540 --shot left.png
player/build/ushpar-player --source examples/loupe.ush --set focus=0.9 \
    --time 2.5 --size 960x540 --shot right.png
player/build/glasswave --style sleeve --cpu --size 640x360 --fps 30 --film 90 > clip.rgba
player/build/glasswave --style glasswave --size 1280x720 --bench 120
```

Choose one output mode. Each uses SDL's offscreen video driver.

- `--shot FILE` writes a PNG at the chosen size and time.
- `--film N` writes exactly N frames of tightly packed RGBA8 to standard
  output, top row first, without a header. Diagnostics use standard error.
- `--bench N` warms up for 16 frames and prints draw times in milliseconds.
  Frame generation uses the requested FPS without a real-time sleep.

Both dimensions must be 120–8192 pixels. The defaults are 1672×941 and
60 FPS. Film and benchmark runs accept 1–500000 frames and 1–1000 FPS.
`--time` sets the starting time in seconds. `--position` sets the initial
track fraction from zero to one. Select a track with `--track 1` through
`--track 6`, or use `--empty` for an empty queue. `--paused` stops the
track clock. `--reduced` suppresses ambient motion.

The demo tries Vulkan and can fall back to software. Select software
explicitly with `--cpu`. `--scale auto|1|0.75|0.5` controls the Vulkan
optical backdrop while labels and controls retain native resolution.
Use the same renderer, fonts, driver and dimensions for pixel comparisons.
The live window follows the display refresh rate, capped at 60 Hz on
software. Hidden windows suspend the demo clock and wait for an event.
In reduced motion a paused scene waits for input once pending work ends.

## Replay a saved frame

```sh
player/build/ushpar-player --replay mark.replay --shot original.png
player/build/ushpar-player --replay mark.replay --source patch.ush --shot revised.png
```

A replay requires `--shot`. Its own dimensions, signals, pose, labels and
cover tiles replace the demo inputs. The optional same-style design
changes optical settings. Use a regular preview to inspect layout and
knob edits. Replay requires Vulkan by default and fails if unavailable.
Pass `--cpu` to request software, including for a software capture.
See [replay](replay.md) for capture details and privacy considerations.

The process exits with status 0 on success, 2 for option errors and 1
for loading, rendering or output failures.

## Inspect recent motion in a host

Use `gw_motion_history(view, true)` to retain up to ten scene seconds of
wave and spectrum history while the editor is available. Call it with
false on hide. Views of one scene share a fixed ring of 5,120 samples plus
solver checkpoints. It takes about 1.4 MiB until the last view opts out. No samples of the original audio
are stored. The ring can fill before ten seconds at high frame rates or
a slow scene clock.

`gw_set_time` freezes one view at the requested second. The simulation
restores the preceding recorded sample or the nearest endpoint. Ambient
animation uses the requested time. The host continues to supply live
transport, metadata and input. `gw_freeze(view, false)` resumes the
simulation using fresh input. Other live projections keep advancing.
A track change or seek invalidates scene history. Style and motion-policy
changes reset local inspection. In a single-view host advance the frame
epoch on small seeks as well as track changes. Use a [pin](replay.md) when an
exact frame must survive closing the player.

## Show one song in several places

The [two-view host](../player/scenarios/projections.c) keeps a portrait record
visible while the second target changes from dock to inset, full and Focus.
It writes four seconds of synthetic RGBA8 frames to standard output.

```sh
make player
make -C player build/projections build/test-projections
player/build/test-projections
player/build/projections | ffmpeg -f rawvideo -pix_fmt rgba -s 896x432 -r 15 -i - \
    -c:v libx264 -pix_fmt yuv420p transition.mp4
```

### Own the scene on one host thread

Create one `gw_scene_open(false)` for live artwork or pass true to generate
seeded prints synchronously. Attach each view with `gw_project`. A null
window selects an offscreen target. A null host or device selects software.
The host owns windows, devices and pipeline pools. Close projections in any
order with `gw_close`, release the host reference once with `gw_scene_close`
and retire pools before destroying their device. Each attached view keeps
the scene alive. Serialize calls and finish each staged submission before
mutating its view. A decoration callback can inspect candidate geometry
and set an overlay. Publish nothing from that callback.

1. Call `gw_place` before sampling. A visible projection needs a placement,
   route generation, physical width and height, and positive scale. A zero
   viewport hides it. The target bounds are its rectangular clip. The host
   chooses the origin and extent of each placement and owns composition.
   The design evaluates geometry separately at each size. A placement
   identifies an input boundary and does not select a different design.
2. Call `gw_scene_tick` once with one transport frame, including all 32
   bands. Increase the sequence on every update, including a seek at an
   unchanged timestamp. Duplicate or older sequences fail. Supply a stable
   owner for the playback source, a frame epoch for its incarnation, unique
   nonempty occurrence IDs, the queue revision and a seek generation.
   Repeated tracks need distinct occurrence IDs. Use monotonic seconds.
   Set shared ambient speed and record RPM with `gw_scene_rates` before a
   tick when the defaults are unsuitable. Viewport bindings cannot drive
   these shared rates.
3. Query `gw_scene_demand` once for the host's analysis subscription. It
   requires connected playback with a track and at least one visible,
   unfrozen, unreduced projection other than Sleeve. Set
   `suppress_analysis` for a covered view such as a design picker. Recheck
   after hiding or closing a view, even when no draw is due. Stop renewing
   the subscription when demand ends.
4. Call `gw_present` in any order and at each view's own cadence. A slow
   view takes the newest sample on its next draw. Retry a skipped window
   submission without another tick. For a composite, call `gw_stage` on
   each offscreen view with a private tightly packed RGBA8 buffer, then
   `gw_finish(view, submitted)` on every successful stage, including false
   on abandonment. The scene refuses another tick while a stage is open.
5. Require `gw_submitted` before publishing controls, focus or accessibility
   targets. Pair `gw_presented_generation` with the view identity. It
   increases once per successful handoff. Copy `gw_shown_tick` and
   `gw_shown` for delayed commands. Use their owner, seek generation,
   epoch, revision and occurrence IDs to revalidate against live playback.

### Input and lifetime

Route each event to one view. For an embedded target subtract its origin
in logical coordinates before calling `gw_event(view, NULL, event, &intent)`.
Mouse coordinates are multiplied by the viewport scale. Normalize finger
coordinates to the target. Keep routing a held drag to its original view
outside the clip. Window targets derive mouse scale from SDL. Use
`gw_transfer_focus` between submitted views before hiding the source.
A transfer resolves the same action or queue subject and can fail if the
destination lacks it. Route, scale, size, visibility and authority changes
cancel gestures. Call `gw_cancel_input` when a modal tool takes ownership.

Render a local preview while dragging. Poll `gw_advance(view, NULL, &intent)`
after sampling to collect a completed record coast. Dispatch each intent
once through the host. Neither the scene nor a projection connects to audio.
Use the change result from input, host damage, `gw_animating` and
`gw_art_waiting` to schedule work. A settled paused reduced view can sleep
through motion within a static control. A pending seeded print needs another
tick to adopt its completion.

The host may discard source RGBA immediately after ingestion. A real image
revision identifies immutable pixels within one owner, epoch and occurrence.
Resupply the pixels on a new identity or cache miss. The scene owns one
six-tile atlas, a 16-entry cache and at most seven asynchronous work tiles.
`gw_scene_sample` borrows the current frame, solver and palette through the
next accepted tick, history change or teardown. Frame copies have null
image pointers. A completion between draws waits for another tick. See
[pin lifetimes](replay.md#native-integration) for slower views.
