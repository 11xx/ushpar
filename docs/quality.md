# Adaptive Optical Quality and Frame Pacing (`<ushpar/quality.h>`)

The Ushpar quality controller adapts optical surface resolution and frame pacing to display refresh budgets, hardware timing feedback, thermal state, power policy, visibility, and reduced-motion preferences.

## Scope and Invariants

- **Optical surface only:** Quality tiers scale only the optical surface pass using three exact IEEE-754 ratios:
  - `USP_QUALITY_FULL`: `1.0f` (native)
  - `USP_QUALITY_THREE_QUARTER`: `0.75f` (56.25% optical pixel count)
  - `USP_QUALITY_HALF`: `0.5f` (25% optical pixel count)
- **Native clarity:** Typography, interactive controls, and artwork always remain at native resolution (`1.0f`).
- **Zero allocation and portability:** `usp_quality` is a fixed-size caller-owned value in portable ISO C11 with no heap allocations, no mutable globals, no platform clock calls, and no SDL or graphics API dependency. All timestamps and durations are supplied by the caller in monotonic milliseconds (`double`).
- **Determinism:** Given identical configuration, scene inputs, and frame timing traces, the controller produces identical decisions across platforms.

## Policy Precedence

Each call to `usp_quality_plan()` evaluates policy in this order:

1. **Visibility (`scene.hidden`):** Hidden, minimized, or occluded surfaces always yield `render = false`, `ambient = false`, and `wait_for_event = true`. Returning from a hidden period automatically ignores the elapsed wall-time gap and enters a short wake grace window.
2. **Reduced motion (`scene.reduced_motion`):** Always yields `ambient = false` so reduced scenes skip continuous ambient optical motion.
   - `dirty` frames render immediately.
   - When `playing` and not `dirty`, renders are paced at `config.reduced_playing_hz` (default `15.0 Hz`), reporting remaining sleep duration in `wait_ms`.
   - When neither `dirty` nor `playing`, returns `render = false` and `wait_for_event = true`.
   - Intentional low-cadence intervals are compared against the reduced pacing interval rather than the display refresh budget.
3. **Forced tier (`usp_quality_set_forced`):** When enabled, selects the forced tier (`USP_QUALITY_REASON_FORCED`) regardless of adaptive bounds, thermal hints, low-power ceilings, or overload feedback. Visibility and reduced-motion pacing still apply.
4. **Adaptive bounds (`floor`, `ceiling`, thermal, low-power):**
   - `effective_ceiling = min(config.ceiling, thermal_cap, low_power_cap)`, clamped so `effective_ceiling >= config.floor`.
   - Default thermal policy:
     - `USP_QUALITY_THERMAL_NOMINAL`: no ceiling, normal restoration.
     - `USP_QUALITY_THERMAL_FAIR`: suppresses upward tier promotion while allowing overload drops.
     - `USP_QUALITY_THERMAL_SERIOUS`: immediately caps ceiling to `config.thermal_serious_ceiling` (default `USP_QUALITY_THREE_QUARTER`).
     - `USP_QUALITY_THERMAL_CRITICAL`: immediately caps ceiling to `config.thermal_critical_ceiling` (default `USP_QUALITY_HALF`).
   - Default low-power policy (`scene.low_power`): immediately caps ceiling to `config.low_power_ceiling` (default `USP_QUALITY_THREE_QUARTER`), and optionally caps target refresh rate when `config.low_power_max_hz > 0`.
   - Relaxing thermal or low-power caps restores slowly through the normal recovery hold rather than snapping upward on a single frame.

## Timing Feedback Modes

Hosts differ in what timing instrumentation is available. Each `usp_quality_sample` declares its measurement class via `usp_quality_timing`:

| Mode | Meaning | Overload Detection | Restoration Criteria |
| --- | --- | --- | --- |
| `USP_QUALITY_TIMING_UNKNOWN` | Timing unavailable or invalid | Hold current tier; no drops | Hold current tier; no promotions |
| `USP_QUALITY_TIMING_CADENCE` | Monotonic frame gaps only (e.g. VSync swapchain) | Sustained missed budget via actual frame gaps | Sustained clean cadence over backoff-scaled hold |
| `USP_QUALITY_TIMING_SUBMIT` | CPU draw/submit wall time plus frame gaps | Sustained missed gaps, or submit time exceeding `max(budget * 1.18, budget + jitter_margin)` | Sustained clean cadence (small async submit time alone never proves GPU headroom) |
| `USP_QUALITY_TIMING_GPU` | Reliable render work cost (GPU timestamps or non-blocking CPU renderer) plus frame gaps | Smoothed `work_ms > budget * gpu_drop_ratio` (`0.90`) or sustained missed gaps | Clean cadence and `work_ms` below tier headroom (`0.55` for `0.75 -> 1.0`, `0.495` for `0.50 -> 0.75`) |

## Filtering Non-Overload Gaps

To prevent false downgrades from normal desktop and mobile behavior:

- **Startup warmup:** The first `config.warmup_frames` (default `8`) frames are exempt from adaptive drops so pipeline compilation and resource upload spikes do not lower quality.
- **Discontinuities:** `usp_quality_note_discontinuity()` and `USP_QUALITY_SAMPLE_DISCONTINUITY` clear transient overload accumulators and apply `config.discontinuity_grace_frames` (default `4`) grace frames across resizes, style switches, or swapchain rebuilds.
- **Intentional idles and event waits:** Gaps following `hidden`, idle event waits, `USP_QUALITY_SAMPLE_IDLE`, or reduced-motion exit are excluded from cadence overload checks.
- **Editor and OS stalls:** Explicit `USP_QUALITY_SAMPLE_STALL` frames are ignored. Unflagged 1–2 frame stalls above `max(stall_cutoff_ms, 4.5 * budget)` are ignored as isolated pauses, while 3 or more consecutive huge gaps are treated as sustained severe overload. Per-frame EWMA and overload-accumulator clamping prevents short unflagged spikes from triggering drops.
- **Compositor and VRR jitter:** Cadence miss thresholds use `max(budget * gap_overload_ratio, budget + jitter_margin_ms)` (defaults `1.18` and `1.25 ms`) with a clamped exponential moving average, absorbing ±1–2 ms jitter across 60, 120, and 240 Hz displays.

## Asymmetric Drop, Slow Restore, and Anti-Oscillation

- **Drop:** Sustained overload meeting both `config.drop_hold_ms` (default `600 ms`) and `config.min_overload_frames` (default `8`) drops by one tier (`1.0 -> 0.75` or `0.75 -> 0.5`).
- **Restore:** Sustained clean/headroom operation meeting both `restore_hold_ms * 2^backoff` (default base `5000 ms`, cap `60000 ms`) and `config.min_restore_frames` (default `30`) steps up by one tier and starts a settling probe (`config.probe_window_ms`, default `4000 ms`).
- **Backoff and healing:** Dropping from a recently promoted tier increments that tier's backoff exponent (up to `32x`, bounded by `max_restore_hold_ms`), damping prolonged boundary crossovers. Remaining stable at a tier for `2 * restore_hold_ms` resets its backoff to `0`.
- **Variable refresh regimes:** Refresh changes greater than 5% (for example 60, 120, and 240 Hz display switches) immediately recalculate the frame budget, reset overload debt and tier backoff, and arm a brief settling grace period.

## Host Integration Example

```c
#include <ushpar/quality.h>

usp_quality_config cfg = usp_quality_config_default();
cfg.refresh_hz = 120.0;
cfg.floor = USP_QUALITY_HALF;
cfg.ceiling = USP_QUALITY_FULL;

usp_quality quality;
usp_quality_init(&quality, &cfg);

for (;;) {
    usp_quality_scene scene = {
        .hidden = window_hidden,
        .reduced_motion = reduced_motion,
        .playing = transport_playing,
        .ambient = scene_has_ambient,
        .dirty = surface_dirty,
        .low_power = battery_saver,
        .thermal = thermal_state,
        .refresh_hz = current_display_hz,
    };

    usp_quality_decision dec = usp_quality_plan(&quality, now_ms, &scene);
    if (!dec.render) {
        wait_for_event(dec.wait_for_event, dec.wait_ms);
        continue;
    }

    set_optical_surface_scale(dec.optical_scale);

    double start_ms = monotonic_ms();
    render_frame(dec.ambient);
    double end_ms = monotonic_ms();

    usp_quality_sample sample = {
        .timestamp_ms = end_ms,
        .frame_gap_ms = 0.0,
        .work_ms = has_gpu_timestamps ? gpu_ms : (end_ms - start_ms),
        .timing = has_gpu_timestamps ? USP_QUALITY_TIMING_GPU : USP_QUALITY_TIMING_SUBMIT,
        .flags = did_editor_compile ? USP_QUALITY_SAMPLE_STALL : USP_QUALITY_SAMPLE_NONE,
    };
    usp_quality_record(&quality, &sample);
}
```
