# Player rendering and capture

## Lifetime

Use `gw_gpu_open_live` on the window thread for interactive rendering. Pass
`gw_software` or another deterministic painter with the same tightly packed RGBA8
output contract. Keep the painter and window alive until `gw_gpu_close`. All
public calls that share a pool or a view must be serialized on this thread.

A host that keeps a Vulkan device across windows can also hold a
`gw_gpu_pool`. Create the pool once with `gw_gpu_pool_open(device)` and pass
the same device and pool to each live view. It holds one native pipeline and
one optional pair for adaptive resolution. Views keep their own textures,
revisions, fences and counters. The first window fixes the pool's SDR target
format to RGBA8 or BGRA8 UNORM. Use another pool for a different format.

Close replay children before their parent, then all views before
`gw_gpu_pool_close`, then destroy the device. The pool joins its worker
before releasing pipelines. Closing a view with an external pool leaves its
compiler available to subsequent windows. A null pool creates a private pool
whose join runs at view close. An active driver compilation can delay a join.
Passing a null device and a null pool gives the view ownership of both.

## Frame scheduling

A cold live view runs the painter directly into a cycled upload buffer. The
texture is blitted to the SDR swapchain at native resolution with nearest
sampling. Supply both images on each call through the first native GPU draw.
The handoff uploads both in full, even with a matching revision or dirty
rectangle. Hidden, minimized, occluded and size-mismatched windows skip
software painting and cannot start compilation.

The first submitted software frame starts one compiler thread per pool.
The thread creates the native pipeline, waits on a semaphore for an adaptive
request, then creates the backdrop and resolve pipelines together. It never
accesses windows, frame data, swapchains or submission queues. A compilation
failure leaves the last working renderer in use and emits a warning.
A pool makes at most one attempt at each stage.

Call `gw_gpu_set_scale` before drawing whenever the desired scale differs from
the active one. A pending live request returns false and preserves the
active scale. The next presentation triggers any required compilation.
Retry the desired scale on subsequent frames. Both reduced tiers use the
same pipelines. Native presentation retains swapchain pacing and the fence
checks for partial texture updates. Drivers can still defer compilation
until the first draw, particularly software Vulkan implementations.

For a paused visible view, check `gw_gpu_redraw` on the host's normal ticks.
A newly available pipeline can require a draw even with no input or animation.
The worker posts no events and installs no timers. A host that sleeps
indefinitely while hidden can check again on exposure.

## Captures

`gw_gpu_ready` identifies the backend selected for capture. Completion of
background work alone cannot change it. Until the first native presentation,
`gw_gpu_capture` invokes the software painter with the supplied clean labels
and art. Record a software backend, full scale and no adapter in this case.
`gw_gpu_device` still returns the actual device for resource management.

Native captures and `gw_gpu_open_replay` borrow the parent's compiled
pipelines. Their offscreen targets use the same color format, with BGRA
downloads converted to RGBA. Each replay owns its uploads and waits for
completion before readback. A replay of a live view can only select tiers
already available in the shared pool. Independent offscreen views opened
with `gw_gpu_open(NULL)` or `gw_gpu_open_on(NULL, device)` compile
synchronously and support blocking readback.

The optional `test-warm --window` witness needs an isolated visible display
and Vulkan presentation support. It checks cold and warm opens, capture
across promotion, resize, hidden draws, adaptive requests, retained backdrop
invalidation and retirement while the compiler is active.

## Submission and visibility

Check `gw_submitted` after each successful `gw_draw`. A hidden or
mismatched swapchain may accept texture uploads without a drawable target.
If submission was skipped, retry while visible and withhold the candidate
hit geometry, accessibility tree and capture from publication. The lower
level equivalent is `gw_gpu_submitted`.

Submission means the renderer handed a frame off to the presentation
system. Its timestamp excludes any later compositor queue, scanout and
pixel response. Report input-to-submission and draw-to-submission time
separately from synchronous offscreen draw costs. A slow presentation
system can dominate the former even with a trivial clear pass.
