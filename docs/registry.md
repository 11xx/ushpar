# Native components

A host registers the component kinds it implements. A design can reuse those
kinds and [group them](composition.md). The host selects the provider and
contract version. The file cannot load code or dispatch an action.

Link with `pkg-config --cflags --libs ushpar-registry`. This library needs
neither a graphics device nor the source parser. A build tool can validate sites
before baking and leave the registry out of the delivered executable. The
[Sound Desk](../examples/console/bake.c) does this for both Gain and Volume.
A runtime can keep a registry for inspectors and newly opened documents.

## Resolve once

A key consists of owner, kind and positive version. Use lowercase identifiers
as in the [document language](language.md). Multiple exact versions can coexist.
Provide immutable definitions and arrays for the lifetime of all readers.
An empty, zero-initialized registry can be frozen once. A failed freeze leaves
it untouched. To change the available capabilities, build a separate registry
and rebind the instances before replacing the current scene.

```c
#include <ushpar/registry.h>

static const usp_field fields[] = {
    {.name = "level", .unit = "ratio", .minimum = 0, .maximum = 1,
     .initial = {.type = USP_EXPR_SCALAR, .scalar = .5}},
};
static const usp_action_spec actions[] = {
    {.name = "set", .has_argument = true, .argument = USP_EXPR_SCALAR},
};
static const usp_contract slider = {
    .kind = "slider", .version = 1, .role = "slider",
    .fields = fields, .field_count = 1,
    .actions = actions, .action_count = 1,
};
static const usp_provider providers[] = {
    {.owner = "settings", .contract = &slider},
};

bool prepare(const usp_program *program, const usp_map *map, size_t site,
             usp_instance *instance, usp_error *error) {
    usp_registry r = {0};
    return usp_registry_freeze(&r, providers, 1, NULL, 0, error) &&
           usp_registry_bind(&r, "settings", 1, program, map, site, instance, error);
}
```

The call binds one site in a compiler-produced program. Normally the host
freezes once at startup, binds each participating site into a candidate and
publishes only after every check passes. Use the map for that exact compilation
to get a source span with each binding error. A missing required property,
version or capability points to the site. A rejected value or expression points
to its token. Rebind after an edit or a change in signal order.

The declared provider is discoverable even if unavailable. Binding checks its
required capabilities. A fallback is allowed only for a missing capability,
only to an explicit owner sharing the exact same contract object, and only one
hop. The alternate provider must itself be available. Both identities remain
visible in the resolved instance. Invalid properties cannot trigger fallback.

## Keep controller state with the host

- A field admits a literal, an expression or either. The initial value supplies
  its type. Required fields must be present. Missing constant defaults can
  be read directly. A missing host default leaves the output unchanged and
  returns false so the host can supply a value such as a measured center.
- Contract masks use the declared signal list. Only signals that an expression
  actually loads must resolve by name and type. Validation checks every load remaining after constant folding,
  including both arms of dynamic conditionals. An empty mask allows local parameters and constants.
  Resolved masks index the program's signal list. Reads require a ready evaluation of the same
  immutable program for explicitly supplied values. Reads check finite values, scalar bounds
  and RGB channels. Parameters must also declare compatible slider bounds.
  A scalar with `host_clamps_expression` reserves those bounds for parameters.
  The host accepts finite expression results and applies its own limits,
  for example when positioning a lens on an unusually wide viewport.
- Actions declare a name and either no payload or one typed payload.
  `usp_instance_accepts` checks the signature. Apply range, authority,
  availability and generation checks before running a command.
- `usp_instance_children` checks the immediate slot names, child roles and
  cardinalities. Each child must be a distinct site in the same program.
  The host owns the instance tree, including cycle prevention,
  ownership, repeated data identity, layout, input and focus.

The [player](../player/src/schema.c) publishes a provider for auxiliary crystal
lenses. The CLI validates their authored properties and reports their contracts
in [inspect](cli.md). The shared field table also defines the property names
accepted by the player. Native optics clamp visual gains separately. The
seek lens has its own transport behavior.
