# Ship a single player design

Build a native Linux demo from a saved player design. The window uses the
player's sample tracks and simulated transport. It does not connect to a
music library or play audio. For an offscreen frame, specify an output.

```sh
make sdk cli
python3 -IB tools/standalone.py examples/loupe.ush -o build/loupe
build/loupe --cpu --size 720x1280 --shot build/loupe.png
build/loupe --scale 0.75 --film 24 --fps 24 > build/loupe.rgba
build/loupe
```

A validated `.ushpack` can replace the `.ush` input. Use a regular file
with the matching extension. The output directory must exist. Successful
builds atomically replace an existing executable. Standard output reports
the style, optional lens and knob support, executable size and byte counts
for each embedded SPIR-V shader as JSON.

## Build and deployment

Use a trusted checkout and matching SDK. Pass `--sdk DIR` for a custom
`make OUT=DIR sdk cli` build. Packaging uses Python 3, a C11 compiler
(`cc`), a GNU-compatible linker, the development libraries in
`player/Makefile`, pkg-config, glslangValidator, spirv-opt and spirv-val.
Set `PREFIX` or `PKG_CONFIG_PATH` for local dependencies. Intermediate files
live under the XDG cache directory and are removed after each build.

Copy the executable to a compatible host with the required system libraries
and fonts. Use `ldd` on the locally built executable to check its dynamic
dependencies. Vulkan supports native and scaled backdrops. Use `--cpu`
to force software rendering. The design, compiled shaders and expression
tables travel inside the executable. The runtime needs no design file,
Python, document parser, shader compiler or SDK. Keep the editable source
separately and rebuild to publish edits.

The builder validates and compiles a private copy with `ushpar inspect`
and `ushpar compile --compact`. The scene kind fixes the style. A knob or
extra crystal site retains the loupe layer regardless of its name. Glasswave's
seek lens is part of that style. The renderer evaluates bindings at runtime,
including material changes, viewport geometry and cover-derived colors.
Only the renderer's own shader sources enter the shader compiler. Package
resource images are unused by the demo, which supplies its own covers.
The single-design window omits the chooser and design switching shortcuts.

## Verify

```sh
make player cli
python3 -IB tests/standalone.py
python3 -IB tests/standalone.py --gpu
```

The checks use `nm` and `strip` to compare linked code and sizes against the
four-design demo. They compare offscreen frames to the authoring player
outside the chooser's bounds. CPU channels must match exactly. Vulkan
permits a one-level difference in at most 0.1% of channels. The GPU check
requires a working Vulkan driver and rejects a CPU fallback.

The standalone loop uses a private scene per `gw_open` or `gw_open_on`.
Each `gw_draw` supplies one sample and one presentation attempt. The
single design supplies its own ambient rate and record speed. An embedded
host sharing a transport across several placements uses the
[projection API](player.md#show-one-song-in-several-places) to schedule
ticks and presentations separately.
