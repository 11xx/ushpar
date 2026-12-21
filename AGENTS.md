# ushpar

Modular C11 native UI engine, editable design runtime (`.ush` / `.ushpack`), compiler, and Studio authoring SDK built over `umber` (rendering and text), `gishur` (layout and hit-testing), and `umber-shell` (platform host, surfaces, and desktop services).

## Capability map

Public headers install under `include/ushpar/`:

| Capability | Headers |
| --- | --- |
| Program, expressions, compiler, evaluator, palette, paths | `program.h`, `expr.h`, `compiler.h`, `evaluation.h`, `palette.h`, `path.h` |
| Component registry, surfaces, collections, projections, gestures | `registry.h`, `surface.h`, `collection.h`, `projection.h`, `gesture.h` |
| Layout integration with `gishur` | `gishur.h` |
| Live editing, baking, packaging, quality/player contracts | `edit.h`, `bake.h`, `package.h`, `quality.h`, `player_contract.h` |

## Non-obvious invariants

- **Strict host authority boundary:** A design can bind state, expressions, and visual parameters, but it must never perform ambient I/O, load code, or execute application side effects directly; the host owns data, actions, and permissions.
- **Headless core independence:** The runtime evaluator, compiler, and package tooling must build and run headlessly without a windowing system or graphics driver; desktop/Android players sit above the core SDK.
- **Modular adoption:** Applications must remain free to use `umber`, `gishur`, and `umber-shell` directly without pulling in the full `ushpar` runtime or mandatory 3D scene machinery.
- **Safe reload:** A failed design reload preserves the active running design cleanly.
- Check sibling `umber`, `gishur`, and `umber-shell` `AGENTS.md` files for lower-level rendering, layout, and host contracts before duplicating primitives in `ushpar`.
