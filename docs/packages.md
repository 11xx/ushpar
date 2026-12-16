# Ushpar design packages

One `.ushpack` carries a manifest, the exact UTF-8 bytes of one editable
`.ush` document and an ordered collection of small images. The source retains
comments, expressions, line endings and whitespace. Images belong to the
package and are addressed by local identifiers. The format has no directory
entries, external references, compressed streams or executable members.

## Host contract

`usp_package_pack` copies a view into an immutable package. Inputs need only
survive that call. `usp_package_open` and `usp_package_unpack` read a file and
a memory span respectively. All three check the structure, text and limits.
`usp_package_content` and `usp_package_bytes` borrow from that package until
`usp_package_close`. The returned source has an extra NUL byte excluded from
`source_size`. Copy a view before editing it and keep its package alive while
the copy borrows its source or images.

The host owns document semantics. For import, installation, export and
activation, compile the source against the host's signal schema. Compare the
compiled manifest to the package manifest with `usp_manifest_equal`. Require
the intended surface and all required capabilities. Resolve preferred
capabilities to a supported implementation or a defined fallback. Validate
the resulting sites, bindings and resources before switching the active
design. A failed check leaves the active design in place. Documents cannot
request file access, process execution or network access through the package
API. CRC-32 detects accidental damage. It provides no proof of origin.

The required validation callback runs before filesystem access during install
and export. It receives the candidate view and the caller's context, which can
hold diagnostics. A false result gives `USP_PACKAGE_REJECTED`. Readers and
catalog scans do structural checks only. A successful scan alone cannot
authorize activation.

## Saving and discovery

Supply an existing private profile directory to `usp_package_install` and
`usp_catalog_scan`. Installation uses `<id>.ushpack`. Export writes to an
explicit host-selected `.ushpack` path and performs no profile discovery.
Keep exported copies outside the profile so they cannot shadow an installation.

Pass NULL for the expected package to create a new file. To update, retain
the original package when editing starts and pass it as the expected value.
A replacement requires the same ID and surface and a byte-for-byte match
between that original and the current file. The version is descriptive.
Only the snapshot authorizes replacement. Keep unsaved work on
`USP_PACKAGE_CONFLICT`, reopen the destination and resolve the difference
before trying again. After saving, retain the successfully written package
as the next expected value.

The directory adapter uses POSIX file operations and `flock`. Cooperating
writers hold an exclusive directory lock through publication. A writer syncs
a private temporary file in the target directory, then creates the destination
with a hard link or replaces it with a rename. A failed write leaves the
destination intact. An interrupted writer can leave a hidden `.tmp` file,
which discovery ignores. Publication commits at link or rename. Directory
sync afterward is best effort, so power-loss durability depends on the
filesystem. External writers that ignore the lock can race a replacement.
Use a trusted host-selected directory with local locking and hard-link support.

Discovery considers direct children ending in `.ushpack`. It rejects symlinks
and non-regular entries and reports per-entry errors. Valid manifests are
sorted by ID, then by raw filename bytes. Unreadable or damaged entries have
empty IDs and sort first. Every copy of a duplicate ID receives
`USP_PACKAGE_DUPLICATE`, including a correctly named copy. A unique package
with an unexpected filename receives `USP_PACKAGE_MISNAMED`. Only entries
with `USP_PACKAGE_OK` are candidates. Reopen the selected entry, confirm its
identity and perform host validation. Escape arbitrary OS filenames before
displaying diagnostics. More than 256 candidate files or a filename over 255
bytes fails the entire scan and preserves the caller's previous catalog.
Allocate the catalog on the heap.

For an ISO C11 build using only memory buffers, define
`USP_PACKAGE_MEMORY_ONLY` when compiling the library and its callers.
The codec needs 8-bit bytes and the C standard library.

## Schema 1

Every number is an unsigned 32-bit integer in little-endian order. Each string
is UTF-8 followed by one zero byte. No alignment padding occurs. Ordered
fields are encoded as follows.

| Field | Representation |
| --- | --- |
| Signature | Eight bytes, ASCII `USHPACK` then LF |
| Schema, design version | Two numbers, 1 and a positive version |
| ID, title, surface | Three strings |
| Required count, preferred count | Two numbers, each at most 16 |
| Capabilities | Required strings followed by preferred strings in declaration order |
| Source | Byte count excluding the terminator, then a string of that length plus terminator |
| Image count | One number, at most 8 |
| Each image | Name string, width and height as numbers, then exactly width × height × 4 bytes |
| Checksum | CRC-32/ISO-HDLC of all preceding bytes, stored as a number |

ID, surface, capability and image names match `[a-z][a-z0-9_]{0,39}`.
A capability can occur once
across both lists. Image names are unique within the package. Each image
has 1 to 65,536 pixels in row-major RGBA8 order, starting at the upper left.
The nonempty title occupies at most 120 bytes and the nonempty source at most
1 MiB. Text excludes C0, DEL and C1 controls except for CR, LF and TAB in
source. Byte limits exclude terminators. The complete package fits in 4 MiB.
Trailing bytes are invalid. Equal ordered inputs yield identical bytes.
