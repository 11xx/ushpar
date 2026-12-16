# Ushpar

Ushpar is a C11 toolkit for building editable native interfaces. A host supplies
typed values, draws the components it supports and decides whether to carry
out an action. A design can bind the direction of a light to a dial, for
example. It cannot open files, load code or issue playback commands.

Start with the [small control surface](examples/console) or the
[interactive player](docs/player.md). The player has four built-in designs.

| Design | What to try |
| --- | --- |
| [Glasswave](designs/glasswave.ush) | Drag the seek lens across the glass fins. Compare the reflected wave in the pool. |
| [Groove](designs/groove.ush) | Turn the record, catch it while it coasts, then move the light with the lower-left knob. |
| [Aurora](designs/aurora.ush) | Change tracks with **N** and watch the palette of the woven sheets follow the print. |
| [Sleeve](designs/sleeve.ush) | Inspect artwork and transport with minimal background motion. |

## Try it on Linux

A C11 toolchain, Make and the math library suffice for the runtime.
The SDK also builds a POSIX editor and package manager. The CLI uses
json-c. The desktop player needs Python 3, pkg-config, SDL3, Umber with
its CPU renderer, the Umber Shell platform library, Gishur, FreeType,
HarfBuzz, Fontconfig, libpng, libsystemd, zlib and glslangValidator with
SPIR-V validation. Set PKG_CONFIG_PATH to find local installations.

First build a headless tool and check the source of a design.

```sh
make -j3 sdk cli
build/ushpar check examples/loupe.ush
build/ushpar inspect examples/loupe.ush
```

Then run the desktop preview. Use the Focus knob or the keyboard to sweep
one magnifier across the turntable. Edit the file and press **R** to reload.
A failed reload preserves the active design. The preview uses synthetic
metadata, artwork and playback. The music application owns real playback.

```sh
make -j3
player/build/ushpar-player --source examples/loupe.ush
player/build/ushpar-player --style aurora --size 1280x720 --shot build/aurora.png
build/ushpar pack examples/loupe.ush build/loupe.ushpack
```

The package contains editable source. The [standalone builder](docs/standalone.md)
can instead ship one design as a native executable with specialized shaders.
It also needs spirv-opt and spirv-val.

```sh
make standalone DESIGN=build/loupe.ushpack BINARY=build/loupe
build/loupe
```

Try [Orrery](examples/orrery.ush) for a different composition. Its
Convergence dial moves two magnifiers across Aurora, turns the lighting
and changes the twist of the sheets. The bass and treble bands control
the two magnifications independently.

For reusable assemblies, try [Twin Suns and Riptide](docs/composition.md).
Each places two instances of the same dial and glass lenses around a different
player scene. Both share one playback component.

```sh
build/ushpar-compose build examples/workshop/riptide.ushx -L examples/workshop/instruments.ushc -o build/pool
player/build/ushpar-player --source build/pool/riptide.ushpack
```

[Prism](docs/projection.md) displays six procedural album prints with
perspective picking and shared glass lighting. Run `make prism` and
`examples/prism/build/prism`. Click a sleeve to bring it forward, click
again to zoom, or drag the light across the shelf.

## Select dependencies

Use `make install PREFIX="$HOME/.local"` for the complete desktop toolkit.
Use `install-sdk`, `install-cli`, `install-gishur`, `install-player` or `install-prism`
for a subset. DESTDIR stages an installation. The command names are
`ushpar`, `ushpar-compose` (Python 3.9+), `ushpar-listen` (compiled sample player),
`ushpar-player`
(authoring preview) and `ushpar-prism` (album selector). Programs can discover the static libraries with
`pkg-config --cflags --libs` and one or more module names.

| Module | Responsibility |
| --- | --- |
| `ushpar` | Evaluate typed programs, retain unchanged results, handle input and motion, choose resolution and extract colors |
| [`ushpar-registry`](docs/registry.md) | Validate and inspect host-defined components, slots and typed actions |
| `ushpar-author` | Compile source, edit exact spans and emit C for deployment |
| `ushpar-package` | Verify containers, publish variants and discover installed designs |
| `ushpar-player-contract` | Check player sites, properties and signal types without SDL |
| `ushpar-gishur` | Transfer measured Gishur geometry into hit targets and semantic nodes |
| `ushpar-player` | Render the built-in player scenes, animate controls and return playback intents |
| `ushpar-player-tools` | Supply editable sources and capture or replay a player frame |

Umber supplies painting and text. Gishur supplies layout and uses Suhush
for checked arithmetic, temporary storage and UTF-8 validation. Components can use their own geometry where the
projection is specialized, as in the player. The Gishur adapter demonstrates
how a measured layout and a surface can share rectangles. The runtime itself
links independently of these libraries and of any window system.

## Read the contracts

- [Document grammar](docs/language.md), [expressions](docs/expressions.md),
  [player components](docs/components.md) and [CLI](docs/cli.md)
- [Source editing](docs/editing.md), [packages](docs/packages.md),
  [frame replay](docs/replay.md) and [baking](docs/baking.md)
- [Evaluation](docs/evaluation.md), [control surfaces](docs/surfaces.md),
  [Gishur](docs/gishur.md) and [gestures](docs/gesture.md)
- [GPU lifetime](docs/gpu.md), [adaptive quality](docs/quality.md)
  and [Android demo](android/README.md)

## Verify

`make check-sdk` runs the headless core tests. `make check` includes the
CLI, player, Gishur and console. `make check-install` checks a relocated
installation and C and C++26 consumers. Vulkan checks use `make check-gpu`.
`make check-window` uses private Xvfb and D-Bus sessions.
`make check-standalone ARGS=--gpu` compares compiled releases with source
and package previews. Omit ARGS for software-only comparisons. Android has
separate host, JNI and Vulkan checks.
