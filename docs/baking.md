# Baking a design into a release

The authoring library can turn a validated [scene document](language.md)
into a C11 function. A native host calls this function once when loading
the design. The program then runs with the ordinary evaluator. A host
with several designs can reuse one program buffer when switching designs.

## Generate the C source

Compile the document with `usp_compile` and the host signal schema. Check
the surface contract before publishing the design. Include
`<ushpar/bake.h>` in the build tool and call
`usp_bake_c(stream, program, "demo_load_tide")`. The stream belongs to the
caller. Check both the return value and the result of closing the stream.
Discard partial output on failure.

Choose an unused external C name of at most 63 ASCII letters, digits and
underscores, starting with a letter. Avoid keywords, macros and names
reserved by the platform. Use distinct names for each design.

## Load and evaluate

Compile the generated file as C11 with the matching SDK headers and link
the application with `libushpar.a` and the math library. The release needs
no source text, compiler or allocator to initialize a program. Use the
same binary double precision on the build and target systems. Preserve
signed zeros and subnormals and compile with `-ffp-contract=off`.

```c
#include <ushpar/program.h>

void demo_load_tide(usp_program *out);

bool demo_preview(usp_program *storage, const usp_expr_value *signals,
                  usp_values *values, usp_error *error) {
    demo_load_tide(storage);
    return usp_evaluate(storage, NULL, signals, values, error);
}
```

Supply writable storage for one full `usp_program`. Its fixed capacity
makes it a large object, so a host can reserve it in a long-lived context
or static storage. Initialization overwrites the entire object. Share it
as read-only after initialization and wait for readers before reusing it.
For repeated frames, call only `usp_evaluate`. Pass parameter overrides in
declaration order or `NULL` for the defaults. Signals retain schema order.

## What the release keeps

- The generated function reads three constant tables containing UTF-8
  bytes, integer fields and hexadecimal floating-point literals. It only
  stores active entries. Parameters can share identical defaults and
  limits in the tables while remaining independently adjustable.
- The [expression compiler](expressions.md) folds constant expressions.
  The tables preserve the resulting instructions, conditional jumps,
  dependency order, value types and expression-relative byte spans.
  Keep the original document and the `usp_map` returned by `usp_compile`
  for source editing and document-relative diagnostics.
- The tables are private to the generator and its runtime. Regenerate
  the C file when changing SDK versions. Only compile trusted build
  outputs. Use the [package reader](packages.md) and document compiler
  for external designs.

For direct access to a read-only program, `usp_emit_c` emits a complete
`const usp_program` with all capacity reserved in the object file.
