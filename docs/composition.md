# Composing a design from reusable components

An author can group native sites into a component and place it several
times. Each placement owns its own controls. Changing a shared definition
updates every placement except those with a local override for that property.

The [instruments library](../examples/workshop/instruments.ushc) groups a
knob and two pieces of glass into an orbit. [Twin Suns](../examples/workshop/twin_suns.ushx)
uses two orbits to twist the fabric and change the light. In
[Riptide](../examples/workshop/riptide.ushx), one sets ambient speed and
the other sets music response. Both use the same playback controls.

## Build and listen

Run these commands in the repository with Python 3.9 or later.

```sh
make -j3 cli player
lib=examples/workshop/instruments.ushc
entry=examples/workshop/riptide.ushx
build/ushpar-compose build "$entry" -L "$lib" -o build/riptide
player/build/ushpar-player --source build/riptide/riptide.ushpack
```

Set Music depth to zero while Drift speed is above zero. The fins still
turn. Raise Music depth again to add the effect of the spectrum. The
preview supplies synthetic tracks. An application can supply its own audio.

Each build needs a fresh output directory. Keep three files together.

| Artifact | Purpose |
| --- | --- |
| `riptide.ush` | Canonical expanded source, checked by the native compiler and player schema |
| `riptide.ushpack` | Installable [package](packages.md) containing that exact source |
| `origins.json` | Local map from expanded properties to source spans, used for pins and Studio edits |

Distribute the package alone, or pass it to the [standalone builder](standalone.md).
The authoring project, origin map and Python interpreter stay on the build
machine. A host sees ordinary [v1 sites](language.md). The host defines the
available signals, paint, gestures and commands. New native behavior needs
a host implementation. The player still enforces its [site limits](components.md).

## Define and place

An entry file (`.ushx`) starts with the three v1 header lines. It can declare
sites, components and uses. A library (`.ushc`) contains only definitions.
Pass each library explicitly with `-L`. The entry has input index 0 and the
libraries have indices 1 through 32 in argument order. Documents cannot
request file access.

```text
ushpar 1 desk mixer
title Mixing desk
version 1

component channel
  site gain knob
    param amount .25 0 1
  site indicator lamp
    bind light = gain.amount * .8
end

use left channel
use right channel
override right.gain.amount = .72
expose left.gain as master
```

The first lamp reads `master.amount` and the second reads
`right_gain.amount`. Each knob gets its own native parameter. The `desk`
example uses the generic compiler, which has no host signals in the CLI.
Rendering the two kinds requires a matching consumer.

- `component NAME` through `end` defines a group. Names are unique across
  inputs. A component can use another component, including one defined
  later. A site and a placement cannot share a local name.
- `use INSTANCE NAME` places the group in declaration order. Expansion is
  depth first. Separate path segments with dots. Local expressions read
  parameters in the same scope. A bare parameter belongs to its own site.
- `override PATH.PROPERTY = VALUE` replaces a numeric default or a complete
  expression. The original bounds and property kind stay fixed. An override
  resolves names in the scope containing the override. Outer overrides take
  precedence. Each scope can override a given path once.
- `expose PATH as NAME` assigns an expanded site name at the entry level.
  It connects a nested component to a required host role such as `play`.
  Write expressions against the structured path, even when exposed. Other
  names join their path segments with underscores. Name collisions and
  expanded names longer than 40 characters are errors.
- Used components contribute `require` and `prefer` capabilities. A requirement
  wins over a preference. Only the instantiated design and its effective
  values are passed through the native schema checks. Build a fixture for
  each library component to exercise every default.

Inputs total at most 1 MiB with at most 8192 bytes per line. A build permits
eight nested levels and 128 placements. The expanded document must fit
the [native limits](language.md). Generated source has normalized whitespace
around declarations and omits comments. Keep the original authoring inputs.

## Trace a pin and bring back a Studio edit

Save an F9 pin on the Drift speed dial in the original design. In Studio,
change its angle and save the edited flat source separately from the build.
Use the pin's JSON metadata and the saved working source for the same design.

```sh
build/ushpar-compose trace "$entry" -L "$lib" --base build/riptide --pin drift.replay.json
build/ushpar-compose adopt "$entry" -L "$lib" --base build/riptide --edited edited.ush -o candidate.ushx
build/ushpar-compose build candidate.ushx -L "$lib" -o build/candidate
cmp edited.ush build/candidate/riptide.ush
```

Trace checks the package ID, source revision, site kind and every property
span and source token. It reports both the recorded value and authored
source. The origin list runs from the definition to the winning override.
`affected_by_edit` lists the paths using the same winning token. For example,
the brush finish on Drift speed is shared with Music depth. The angle has
an instance override. This list describes direct source sharing. A formula
can also depend on the changed value.

Adopt takes a flat document explicitly selected by the author. Only edits
inside existing parameter values and binding expressions can be imported.
An entry-level token is replaced in place. A change to an inherited token
creates an override in the candidate entry. The libraries stay untouched.
The candidate must rebuild to the exact bytes of the edited source before
it can be written. Review the candidate before replacing an entry. To
change a whole family, edit its shared definition deliberately and rebuild
each affected design.

Both commands regenerate the map and source from the supplied inputs
and require an exact match with the original build. Even a comment-only
change requires a fresh baseline. Maps use input hashes, indices and
zero-based byte offsets. No absolute paths are embedded. Keep recordings
private, as a pin may include artwork and listening information.
