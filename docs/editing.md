# Editing a design

The editor in `<ushpar/edit.h>` owns a UTF-8 source snapshot, a compiled
program and a map from declarations to source spans. Open it with the exact
file bytes, their length excluding the terminator, the host's signal schema
and an optional validator. Source and signals are copied. Keep the validator
and its context alive until `usp_editor_close`. Serialize calls per editor.
The source view has a trailing NUL, excluded from its byte count. Reacquire
views after any mutation.

A host validator checks the proposed program against the host's capabilities,
supported components and property types. It may supply a diagnostic on
rejection. Keep it free of side effects and calls into the editor. Validation
runs when opening, previewing, applying, committing, undoing, redoing and
saving. A rejected operation leaves the previous state intact.

## One transaction

Capture the revision and stored values when reading the document. Each
operation addresses a site and property by name. For example, a move from
`(4, 8)` to `(10, 20)` can be applied as a unit.

```c
usp_edit move[] = {
    {.site = "cover", .name = "x", .param = {.expected = 4, .value = 10}},
    {.site = "cover", .name = "y", .param = {.expected = 8, .value = 20}},
};
bool applied = usp_editor_apply(editor, revision, move, 2, NULL, &error);
```

A batch accepts one to `USP_EDIT_MAX` distinct targets. A parameter requires
the exact stored double, including the sign of zero, and a finite replacement
within its declared range. A numeric edit can only address a `param`. The
editor writes a round-trippable decimal with a period. An unchanged value
retains its original spelling.

To edit a `bind`, use `USP_EDIT_BINDING`. Copy the exact expression span from
`usp_editor_map(editor)->bindings[index]` at inspection time. Set
`binding.expected` and `binding.expected_length` to that byte sequence and
`binding.value` and `binding.length` to the proposed expression. Both exclude
surrounding whitespace and comments. The replacement must be a single
expression. Every byte outside the targeted spans survives, including UTF-8
comments, indentation and line endings. The complete candidate must compile
before it can become visible.

## Dragging and history

At pointer down, retain the committed revision, site and property names and
stored values. On each move, call `usp_editor_preview` with those original
expectations and the latest absolute values. Read `usp_editor_program` for
rendering. Its source and map describe the same preview. A failed move leaves
the last valid preview visible. The revision and dirty flag always describe
the committed document.

Call `usp_editor_commit` on release to accept a preview as one history entry.
A rejected commit keeps the preview pending. Cancel with `usp_editor_cancel`
on escape, loss of capture or abandonment. Neither preview nor commit writes
a file. Apply, undo, redo and save require a settled gesture.

History holds at most 32 transactions and evicts the oldest first. Undo
and redo recompile the stored bytes. A new change clears redo. A byte-identical
commit preserves both stacks. The dirty flag compares committed bytes with
the last successful save or the opening snapshot.

## Resolving stale edits

The revision is a 64-bit hash of exact source bytes. It identifies content,
so undo can restore an earlier revision. It provides no proof of origin.
Passing NULL for the base rejects a mismatched revision.

For an explicit rebase, keep the original document open and open the latest
bytes in a separate editor. Submit the original revision and expectations to
the latest editor, with the original editor as the base. Both must have the
same design ID, version, surface, capability declarations and ordered signal,
site, parameter and binding declarations, including site kinds and parameter
bounds. The base must have no pending preview.

Edited values must still match. Each targeted binding and every binding
reading a targeted parameter in either snapshot must retain its exact
expression. Their compiled parameter inputs must have unchanged values,
including inputs used by a proposed expression. Unrelated changes, such as
another site's independent value or a title correction, survive the edit.
A conflict requires fresh inspection.

## Saving source

The host selects the path in a trusted directory. Use `usp_editor_save` with
`create_only` true for a new file. An update requires a regular file matching
the editor's opening or last saved bytes exactly. A failed save keeps the
committed edits available. Keep the original snapshot and inspect the latest
file before retrying a conflict.

Writers take a nonblocking exclusive directory lock with `flock`, sync a
private temporary file in that directory, then publish by hard link for
creation or rename for replacement. Both publish a fresh file with mode 0600
subject to the process mask. File metadata is not copied. Directory sync
after publication is best effort. A writer that ignores the lock can race
the comparison and rename. An interrupted write can leave a hidden temporary
file. Package export and installation use the [package API](packages.md).

## Undo and redo against a live surface

Use `usp_editor_restore` with `USP_HISTORY_UNDO` or `USP_HISTORY_REDO` when
a historical document must pass a check against current inputs. The editor
recompiles and validates the candidate, then calls the supplied check once
before moving either history stack. A false result preserves the current
source, revision, dirty flag and both stacks. Retrying the same action after a
viewport change is safe. The check receives a borrowed program. Its context
lives for the duration of this call. Keep the check free of side effects
and do not reenter the editor. The ordinary undo and redo calls still use
the editor's original validator.
