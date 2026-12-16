# Ushpar CLI

`ushpar` is the command-line tool for validating, inspecting, editing, compiling, packaging, and installing Ushpar design documents. It operates directly on plain `.ush` source files and `.ushpack` package files without requiring a renderer or display server.

## Input formats and surface validation

Commands that accept `FILE` (`check`, `inspect`, `compile`, `set`, `bind`, `pack`) accept either a plain UTF-8 `.ush` source file or a `.ushpack` container. Files with the `.ushpack` suffix or the `USHPACK\n` container header are opened through the package reader and verified to match their embedded source manifest.

The surface determines validation.

- The `player` surface uses the player signal schema (`gw_signals`) and the player surface validator (`gw_validate`).
- Other surfaces use the generic Ushpar v1 document grammar and an empty signal schema.
- `install` accepts only supported surfaces (`player`) and rejects all other surfaces.

## Commands

### `ushpar check FILE`
Validates `FILE` against the grammar, package manifest parity (when `.ushpack`), and applicable surface contract. Prints a single summary line (`ok <surface>/<id> v<version> <hash>`) on success.

### `ushpar inspect FILE`
Validates `FILE` and writes a machine-readable JSON object to `stdout` describing the document metadata, revision hash, active signal schema, typed and bounded parameters, typed binding expressions with dependency lists, exact source byte/line/column spans, and package resources.

### `ushpar compile FILE --symbol NAME [--compact]`
Validates `FILE` and writes a standalone C11 translation unit to `stdout` containing `#include <ushpar/program.h>` and `const usp_program <NAME> = { ... };`. The emitted C compiles against the parser-free runtime (`program.c` and `expr.c`) without linking the document or expression compilers. `NAME` must be a valid non-keyword ASCII C identifier starting with a letter.

With `--compact`, the output defines `void NAME(usp_program *out)`.
The generated loader unpacks the used entries into caller-owned storage.
Compile against the matching [baking library](baking.md) headers and link
the runtime with `-lushpar -lm`. Both forms preserve signed zero. Disable
fast math and use `-ffp-contract=off` for reproducible expression results.

### `ushpar set FILE site.param VALUE --expect NUMBER --revision HASH`
Atomically replaces the numeric literal of `site.param` with `VALUE` through `usp_editor`, preserving comments, blank lines, indentation, and all untouched source bytes. Both `--expect` (the current stored scalar value) and `--revision` (the 16-hex-digit source hash from `inspect`) are required. Bounds, finite C-locale decimal syntax, surface validation, and on-disk snapshot equality are verified before publishing. Prints the new 16-hex-digit revision hash to `stdout`.

For `.ushpack` files, `set` repacks the edited source while preserving embedded resources and performs an atomic compare-and-swap export against the original package snapshot.

### `ushpar bind FILE site.prop EXPRESSION --expect OLD --revision HASH`
Atomically replaces the trimmed expression text of `site.prop` with `EXPRESSION` through `usp_editor`, preserving surrounding source text and comments. Both `--expect` (exact trimmed current expression bytes) and `--revision` (16-hex-digit source hash) are required. Expression syntax, types, signal/parameter references, and surface rules are verified before publishing. Prints the new 16-hex-digit revision hash to `stdout`.

Supports both `.ush` and `.ushpack` files with the same atomic snapshot checks as `set`.

### `ushpar pack FILE OUT.ushpack`
Validates `FILE` and writes a new `.ushpack` package to `OUT.ushpack`. It refuses to overwrite an existing destination file. The destination path must end with `.ushpack` and live in an existing directory.

### `ushpar unpack FILE.ushpack`
Verifies container integrity of `FILE.ushpack` and writes its embedded UTF-8 source bytes verbatim to `stdout`.

### `ushpar install FILE.ushpack DIR`
Validates `FILE.ushpack` against container integrity, manifest-to-source parity, and the `player` surface contract, then installs it atomically into `DIR` as `<DIR>/<id>.ushpack`. It refuses to overwrite existing packages, duplicate package IDs, or unsupported surfaces. Prints the installed package path to `stdout`.

### `ushpar list DIR [--json]`
Scans `DIR` for `.ushpack` files using `usp_catalog_scan` and reports every discovered package together with its identity and status (`ok`, `corrupt`, `duplicate`, `misnamed`, etc.). Default output is one tab-separated row per entry (`id`, `surface`, `version`, `status`, `filename`, `title-or-message`). The `--json` option writes structured JSON with `directory` and `entries`.

### `ushpar --help`
Prints a concise command summary. Individual subcommands also accept `-h` or `--help`.

## `inspect` JSON schema

```json
{
  "format": "ush | ushpack",
  "hash": "16 lowercase hex digits (FNV-1a 64-bit hash of exact source bytes)",
  "schema": 1,
  "surface": "player",
  "id": "glasswave",
  "title": "Glasswave",
  "version": 1,
  "spans": {
    "id": {"offset": 16, "length": 9, "line": 1, "column": 17},
    "title": {"offset": 32, "length": 9, "line": 2, "column": 7}
  },
  "capabilities": {
    "required": ["transport", "covers"],
    "preferred": ["spectrum", "vulkan"]
  },
  "signals": [
    {"name": "width", "type": "scalar"}
  ],
  "sites": [
    {
      "name": "scene",
      "kind": "glasswave",
      "span": {"offset": 270, "length": 5, "line": 23, "column": 6},
      "params": [
        {
          "name": "elevation",
          "target": "scene.elevation",
          "type": "scalar",
          "value": 38,
          "min": 2,
          "max": 88,
          "span": {"offset": 391, "length": 2, "line": 27, "column": 19}
        }
      ],
      "bindings": [
        {
          "name": "key",
          "target": "scene.key",
          "type": "rgb",
          "expression": "mix(#ff7e36, warm, 0.22)",
          "span": {"offset": 511, "length": 24, "line": 32, "column": 14},
          "deps": [
            {"kind": "signal", "name": "warm", "type": "rgb"}
          ]
        }
      ]
    }
  ],
  "resources": [
    {"name": "grain", "width": 16, "height": 16, "bytes": 1024}
  ]
}
```

Span invariants:
- `offset` is a 0-based byte offset into the UTF-8 source; `length` is the byte length.
- `line` and `column` are 1-based (`column` counts bytes from the start of the line).
- `param.span` covers the exact numeric literal token.
- `binding.span` covers the exact trimmed expression slice matching `binding.expression`.
- `deps` entries have `kind: "signal"` (`name`, `type`) or `kind: "param"` (`name` as `site.param`, `site`, `param`, `type: "scalar"`).

For extra player crystals, each site includes a [native contract](registry.md)
with owner, version, role and fields. Each field reports its unit, type,
accepted literal range, default (or `"host"` for a layout-dependent default)
and permitted input mask. Bit zero is the first program signal. The seek
lens has a different role and retains its own schema.

## Revision hashes and concurrency

`hash` is computed over the exact source bytes (`usp_hash`). `--revision` accepts 16 hex digits with an optional `0x` prefix. Both `set` and `bind` check three conditions.

1. `--revision` matches the opened source hash.
2. `--expect` matches the target's current scalar value or trimmed expression bytes.
3. The destination file on disk still matches the exact bytes read at open time before atomically replacing it.

Failed edits leave the destination file untouched.

## Exit codes

| Code | Meaning |
| --- | --- |
| `0` | Success (or `--help` requested) |
| `1` | Validation, conflict, package, compiler, or I/O failure |
| `2` | Invalid command-line usage, unknown command/option, or malformed argument |
