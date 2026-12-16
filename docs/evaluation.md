# Incremental evaluation

Use `usp_evaluate` for a single result. For successive frames of one compiled
program, `<ushpar/evaluation.h>` offers a caller-owned state that reuses
expression results. It requires neither the parser nor a heap allocator.
A host that uses only `usp_evaluate` can omit `evaluation.c`.

## Lifetime and errors

Keep one zero-initialized `usp_evaluation` per stream. The first successful
update evaluates every binding. Subsequent updates compare inputs with the
last successful frame. Inputs and parameter overrides follow declaration
order. A null override array selects all authored defaults. Signals may be
null for a program with zero signals.

```c
#include <ushpar/evaluation.h>

const usp_values *sample(usp_evaluation *stream, const usp_program *program,
                         const usp_expr_value *signals, usp_error *error) {
    if (!usp_evaluation_update(stream, program, NULL, signals, error)) {
        return NULL;
    }
    return &stream->values;
}
```

Treat the fields as read-only. The returned values belong to the stream and
can change on its next successful update or initialization. Failure preserves
the previous values, program pointer, masks and counts. Check the return
value before presenting a frame. `ready` indicates that the state contains a
successful evaluation, even if a later evaluation failed. A renderer must
track its own successful presentation separately. A binding error identifies
the site and property, with byte offsets relative to the expression.

Keep the borrowed program alive and immutable. Changing to a different live
program pointer automatically builds an untagged plan. To replace a program
in place, reuse its address, change group tags or change the floating-point
environment, explicitly call `usp_evaluation_init` before evaluating again.
After an in-place edit, discard the old state if initialization fails. Reset
a stream with `*stream = (usp_evaluation){0}` before releasing its program.
Separate streams may share an immutable program.

## Inspecting dependencies

Initialization accepts a 64-bit group mask per signal plus one mask for all
parameters. The host chooses the group meanings. A signal can belong to
several groups. For a schema beginning with width, height, accent and time,
the host could supply the following tags.

```c
enum { GEOMETRY = 1, ART = 2, CLOCK = 4, PARAMETERS = 8 };
uint64_t tags[USP_SIGNALS] = {GEOMETRY, GEOMETRY, ART, CLOCK};
bool planned = usp_evaluation_init(stream, program, tags, PARAMETERS, error);
```

On success, `stream->bindings[i]` describes binding `i`, even before the
first update. Each mask covers every load instruction, including loads in
conditional branches. Constant expressions have empty masks.

| Field | Meaning |
| --- | --- |
| `groups` | Union of the tags for all loaded inputs |
| `signal_mask` | Bit `j` for signal `j` |
| `params[j / 64]` | Bit `j % 64` for parameter `j` |

Tags are copied into the aggregate masks during initialization. The signal
and parameter masks drive reuse independently of tags. A change to one
signal leaves other bindings in the same group eligible for reuse. Finite
scalars and each RGB channel compare exactly, including the sign of zero.
Every input is validated on every update, including unused inputs.

## Measuring work

After a successful update, `evaluated` and `reused` count bindings and sum to
the program's binding count. A change to an inactive branch can trigger
reevaluation. The expression still executes only the selected branch.

Run `build/test-evaluation --measure` after `make check-sdk` to compare CPU
time per update on a 64-signal, 256-parameter, 80-binding program. The test
checks parity with full evaluation before timing steady inputs and changes
to one, eight and 62 signals. The comparison includes input validation and
bookkeeping. When most expressions run every frame, full evaluation can cost
less. These measurements exclude drawing and presentation.
