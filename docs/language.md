# Ushpar scene documents

A `.ush` file names native components and describes their properties. Each
`site` names one component instance. A `param` gives the editor a numeric
value and a range. A `bind` computes a property from parameters and
host-supplied signals.

This example assumes a host with a `demo` surface, a scalar `hover` signal
and boolean `reduced` and `has_spectrum` signals. The dial reads a parameter
from a second site declared later in the file.

```text
ushpar 1 demo tide
title Tide at dusk
version 2
require transport
prefer spectrum

site dial sphere
  param scale 1 0.5 2
  bind light = scale * (1 + mist.lift * hover)
  bind tone = mix(#003366, #ffe18a, hover)

site mist fabric
  param lift .25 0 1  // fraction of full lift
  bind enabled = !reduced && has_spectrum
```

## File structure

Use UTF-8 without a byte order mark. Each statement occupies one physical
line. LF and CRLF are valid, and the final line ending is optional. Spaces
and tabs separate fields, including the `=` in a binding. Indentation,
blank lines and trailing spaces have no effect. The first `//` starts a
comment anywhere on the line, including in a title. Only tab and line
endings are allowed among C0, DEL and C1 control characters. The whole
source, including comments, must pass these checks.

| Statement | Meaning and order |
| --- | --- |
| `ushpar 1 <surface> <id>` | First statement. The schema is 1. Both names are identifiers. |
| `title <text>` | Second statement. The trimmed remainder is display text with no tabs. Quotes and backslashes are ordinary characters. |
| `version <integer>` | Third statement. The design version ranges from 1 through 4294967295 in decimal. |
| `require <capability>` | A capability necessary for the design to work. |
| `prefer <capability>` | A capability for which the host can supply a fallback. |
| `site <name> <kind>` | Opens a site until the next site or end of file. The name is unique in the document. |
| `param <name> <value> <minimum> <maximum>` | Defines a scalar with inclusive bounds. |
| `bind <name> = <expression>` | Defines a scalar, boolean or RGB output. |

Any number of capability statements up to the limits below can appear
between `version` and the first `site`. Each capability occurs once across
both lists. A document must declare at least one site. Sites may contain
any mix of parameters and bindings, with unique property names per site.

All identifiers match `[a-z][a-z0-9_]{0,39}`. Numbers use decimal digits,
an optional sign, an optional decimal point and an optional exponent such
as `e-2`. At least one mantissa digit is required. Overflow and nonzero
literals rounding to zero are errors. The decimal point is always `.`.

## Binding inputs

A bare name resolves to a parameter on the current site or a signal in
the host schema. Qualify a parameter with its site, as in `mist.lift`, to
refer to another site. Parameter and signal names cannot overlap or use
the constants `true`, `false`, `pi` and `tau`. A binding produces an output
only. Other expressions cannot read that output.

The compiler collects all declarations before resolving expressions.
Every input must resolve and type-check even in a branch that never runs.
Use a host signal such as `has_spectrum` to select a fallback. The host must
declare and supply all signals in its schema even when the associated
capability is unavailable. See [expressions](expressions.md) for operators,
functions, evaluation rules and instruction limits.

| Limit | Maximum |
| --- | ---: |
| Document including line endings | 1 MiB |
| Physical line excluding its ending | 8192 bytes |
| Display title | 120 bytes |
| Required and preferred capabilities | 16 each |
| Sites | 48 |
| Parameters across the document | 256 |
| Bindings across the document | 80 |
| Expression or unsigned numeric token | 4096 bytes |
| Host signals | 64 |

## Compiling and activating a design

Include `<ushpar/compiler.h>` for authoring. Supply the source byte count
excluding any terminating NUL. In the example above the host can compile
into caller-owned storage with this schema.

```c
#include <ushpar/compiler.h>

static bool compile_demo(const char *source, size_t size, usp_program *candidate,
                         usp_map *map, usp_error *error) {
    static const usp_signal signals[] = {
        {.name = "hover", .type = USP_EXPR_SCALAR},
        {.name = "reduced", .type = USP_EXPR_BOOL},
        {.name = "has_spectrum", .type = USP_EXPR_BOOL},
    };
    return usp_compile(source, size, signals, sizeof signals / sizeof *signals,
                       candidate, map, error);
}
```

Allocate large `usp_program` values on the heap or in long-lived storage.
The compiler borrows the inputs for the call and copies the schema and
compiled data into the program. A count of zero permits a null signal
array. The map and error are optional. On failure the prior program and
map remain intact. The error identifies a byte span in the source. An
end-of-input span may be empty.

Keep the original source with the map. Offsets start at zero. Lines and
byte columns start at one, so a tab counts as one byte and a multibyte
character spans several columns. The `id` and `title` spans cover the
identifier and trimmed display text. Each array uses program order.
`sites` covers site names, `params` covers exact value tokens including
signs and exponents, and `bindings` covers trimmed expressions. Replacing
only these spans preserves comments, indentation, line endings and
surrounding declarations. The map hash is `usp_hash(source, size)` over
the exact input bytes. Check the source snapshot before applying edits
and recompile to refresh all offsets.

The host owns the supported surfaces, component kinds, properties, types,
ranges, capabilities and actions. Validate these against the candidate.
For [packages](packages.md), also compare the compiled and packaged
manifests with `usp_manifest_equal` and validate any resources. A document
cannot invoke host actions or load files. Keep the active program until
all host checks and the initial evaluation succeed.

Call `usp_evaluate` with the program, a parameter array in declaration order
or `NULL` for defaults, and one typed value per signal in schema order.
Expression input indices enumerate signals first and then parameters.
Read `usp_values.outputs` in binding order. The `usp_find_site`,
`usp_find_param` and `usp_find_binding` helpers return an index or `-1`.
Check the host's output constraints before displaying each frame.

## Compiling a fixed design into C

Use `usp_emit_c` with a compiled program and a unique host-selected
external symbol. Use an ASCII letter followed by up to 62 ASCII letters,
digits or underscores. Avoid C keywords, macros and names already declared
by included headers. The caller owns the stream. Open it in binary write
mode, check emission and final close, and discard partial output on any
failure.

The result is a C11 translation unit defining a constant `usp_program`.
Declare it to the host with `extern const usp_program example_plan;` using
the selected name. Link the generated C with the matching program and
expression runtimes. Regenerate when the signal schema, compiler or
runtime changes. Keep the editable document for future authoring.

These commands exercise compilation, then run the same checks against a
generated plan with only the runtime linked.

```sh
cc -std=c11 -O2 -ffp-contract=off -Iinclude tests/compiler.c \
  src/compiler.c src/emit.c src/program.c src/expr.c src/expr_compile.c \
  -lm -o compiler-test
./compiler-test example_plan.c
cc -std=c11 -O2 -ffp-contract=off -Iinclude -DUSP_TEST_GENERATED \
  tests/compiler.c example_plan.c src/program.c src/expr.c -lm -o replay
./replay
```
