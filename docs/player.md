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
false on hide. The fixed ring holds 5,120 samples plus solver checkpoints
and takes about 1.4 MiB per enabled view. No samples of the original audio
are stored. The ring can fill before ten seconds at high frame rates or
a slow scene clock.

`gw_set_time` freezes the scene at the requested second. The simulation
restores the preceding recorded sample or the nearest endpoint. Ambient
animation uses the requested time. The host continues to supply live
transport, metadata and input. `gw_freeze(view, false)` resumes the
simulation using fresh input. A track change, seek, style change or
motion-policy change invalidates stale poses. Advance the host frame epoch
on small seeks as well as track changes. Use a [pin](replay.md) when an
exact frame must survive closing the player.
