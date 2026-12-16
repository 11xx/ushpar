# Gesture Reducer and Damped Spring

`<ushpar/gesture.h>` provides a portable C11, bounded, deterministic rotary gesture reducer (`usp_gesture`) and a standalone closed-form damped spring solver (`usp_spring`). Both modules require zero dynamic allocation, hold zero mutable global state, and have no platform or window-system dependencies.

## Coordinate and Unit Conventions

- Pointer coordinates use display pixels with `+x` right and `+y` down.
- Angles are in radians with clockwise rotation positive (`atan2(y - center_y, x - center_x)`).
- Timestamps and durations are monotonic seconds (`double`).
- Domain values (such as media playback time in seconds or an arbitrary rotary parameter) are bounded to `[min_value, max_value]` on the active `usp_gesture_target`.

## Lifecycle and State Machine

A reducer instance is caller-owned and starts in `USP_GESTURE_IDLE`. Initialize with `usp_gesture_init(&g, &cfg)` (or `NULL` for defaults); zero-initialized storage (`= {0}`) also initializes cleanly on first use.

```
IDLE ──(pointer down inside circle)──► ARMED
  ▲                                      │
  │ (release inside circle, tap)         │ (distance >= slop OR |angle| >= drag_angle_rad)
  ├─────── emits ACTIVATE ◄──────────────┤
  │                                      ▼
  │                                  DRAGGING
  │                                      │
  │ (no coast / reduced motion / dwell)  │ (pointer up with velocity >= min)
  ├─────── emits COMMIT ◄────────────────┤
  │                                      ▼
  │                                  COASTING ──(pointer down inside circle)──► ARMED (caught)
  │                                      │
  └─────── emits COMMIT ◄────────────────┘ (advance reaches bounded coast duration)

Any active phase ──(cancel / ownership / epoch / seek / resize / bounds loss)──► IDLE (emits CANCEL)
```

### Click/Tap vs. Drag

- A pointer press captures only when the target is valid, enabled, owned, and the pointer lies within `[inner_radius, outer_radius]`.
- While `ARMED`, movement below both linear slop (`drag_distance_px`, scaled by `touch_slop_scale` for touch pointers) and angular slop (`drag_angle_rad`) keeps the interaction as a pending click or tap.
- Releasing inside the circular capture region (and within `tap_max_duration_sec` when non-zero) emits `USP_GESTURE_INTENT_ACTIVATE`. Releasing outside the region or past the tap duration returns to `IDLE` with `USP_GESTURE_INTENT_NONE`.
- Once promoted to `DRAGGING`, the interaction never reverts to `ACTIVATE`; finishing emits `USP_GESTURE_INTENT_COMMIT`.
- Targets with `can_scrub == false` still capture for `ACTIVATE` and never enter `DRAGGING` or `COASTING`.

### Angle Accumulation, Deadzone, and Gearing

- Pointer angles unwrap incrementally across the `+/-pi` seam via shortest-arc reduction, allowing arbitrarily many full clockwise or counter-clockwise rotations.
- Positions closer than `center_deadzone_px` to the center hold the previous angle so dragging across the center cannot inject angular spikes.
- Fine radial gearing applies when dragging outside `outer_radius`: the radial scale is `clamp(outer_radius / radius, fine_min_scale, 1.0)`.
- Holding `USP_GESTURE_MOD_SHIFT` multiplies the gear scale by `shift_gear_scale`. Because gearing applies incrementally per delta, toggling Shift or sliding radially never causes value jumps.

### Optional Sticky Detents

When `detent_step > 0` and `detent_strength > 0` (in `[0, 1]`), raw preview values pass through a continuous, monotonic detent warp centered on `detent_offset + k * detent_step`. Values within the sticky plateau around a detent snap cleanly to that detent and report `detent_active = true` in `usp_gesture_sample`. Exact `min_value` and `max_value` endpoints always remain reachable.

### Local Preview and Bounded Geometric Coast

- While `DRAGGING` or `COASTING`, changes stay local to preview state (`sample.previewing == true`) and do not emit host intents. Background playback progression (`host_rate`) does not disturb the anchored preview.
- On release from `DRAGGING`, angular velocity is estimated from a bounded 8-entry timestamped window (`velocity_window_sec`). Pausing longer than `coast_stop_dwell_sec` before release zeroes velocity so intentional stops never fling.
- When `kinetic_enabled` is true, `reduced_motion` is false, and release speed meets `coast_min_velocity_rad_s`, the reducer enters `COASTING` with exact geometric velocity decay:
  - `omega(t) = omega_0 * exp(-lambda * t)`
  - `delta_angle(t) = (omega_0 / lambda) * (1 - exp(-lambda * t))`
- Coast duration is strictly bounded by `coast_max_duration_sec`, the stop-velocity time `ln(|omega_0| / coast_stop_velocity_rad_s) / lambda`, and the exact time to reach `min_value` or `max_value`.
- Exactly one `USP_GESTURE_INTENT_COMMIT` is emitted across a completed drag-and-coast interaction: immediately on release when coasting does not start, or once in `usp_gesture_advance` when the coast finishes.
- Catching a coasting platter with a new pointer press inside the circle stops the pending coast without emitting a premature commit and continues seamlessly from the caught preview value.

### Cancellation Invariants

`usp_gesture_reduce` and `usp_gesture_advance` validate target invariants whenever a gesture is active. Violating any invariant transitions immediately to `USP_GESTURE_IDLE` and emits `USP_GESTURE_INTENT_CANCEL` with a specific `usp_gesture_cancel_reason` (never a stale `COMMIT`):

- `USP_GESTURE_CANCEL_OWNERSHIP`: `target.has_ownership == false`
- `USP_GESTURE_CANCEL_TARGET_LOST`: `target == NULL`, invalid geometry, `enabled == false`, `id` changed, or `can_scrub` became false during drag/coast
- `USP_GESTURE_CANCEL_EPOCH`: `target.epoch` changed (track, queue, or surface change)
- `USP_GESTURE_CANCEL_SEEK`: `target.seek_epoch` changed, or `host_value` jumped by more than `external_seek_tolerance` relative to `host_rate * dt`
- `USP_GESTURE_CANCEL_RESIZE`: capture circle or viewport dimensions changed
- `USP_GESTURE_CANCEL_BOUNDS`: `min_value` or `max_value` changed
- `USP_GESTURE_CANCEL_POINTER` / `USP_GESTURE_CANCEL_EXPLICIT` / `USP_GESTURE_CANCEL_INVALID_INPUT`: pointer cancel, explicit cancel, or non-finite event inputs

Non-owning pointers (`pointer_id` mismatch) are ignored while an active pointer owns the gesture.

## Touch, Keyboard Parity, and Reduced Motion

- **Touch parity**: `USP_GESTURE_POINTER_TOUCH` uses the same reducer with `drag_distance_px * touch_slop_scale` for tap forgiveness and honors `USP_GESTURE_EVENT_POINTER_CANCEL`.
- **Keyboard parity**: `usp_gesture_nudge` applies discrete deltas in `USP_GESTURE_NUDGE_STEP` (`key_step_units`), `USP_GESTURE_NUDGE_COARSE` (`key_coarse_step_units`), or `USP_GESTURE_NUDGE_UNITS` (raw units), scaled by `shift_gear_scale` when `USP_GESTURE_MOD_SHIFT` is set. It emits `USP_GESTURE_INTENT_COMMIT` and animates the visual angle offset spring. `usp_gesture_activate` provides keyboard click/tap parity.
- **Reduced motion**: when `reduced_motion` is true, `usp_spring` snaps instantaneously to its target, kinetic coasting is bypassed (committing immediately on release), and an active coast finalizes immediately on the next `usp_gesture_advance`.

## Sample-Time Separated Interpolation

`usp_gesture_sample_at(const usp_gesture *gesture, double sample_time_sec, bool reduced_motion)` is a pure read-only query. Hosts may call it at arbitrary presentation timestamps decoupled from input or simulation cadence without mutating reducer state.

- During `COASTING`, sampling evaluates the exact closed-form exponential coast curve clamped to `[0, coast_duration_sec]`.
- Visual springs (`angle_offset_spring`, `lift_spring`, `press_spring`) evaluate via `usp_spring_eval`, which solves the second-order linear ODE analytically for underdamped (`damping_ratio < 1`), critically damped (`damping_ratio == 1`), and overdamped (`damping_ratio > 1`) regimes. Stepping at 30 Hz, 60 Hz, 120 Hz, 240 Hz, or variable frame rates produces the same mathematical trajectory.
- `usp_gesture_needs_frame` returns `true` only while dragging, coasting, or settling an active spring so event-driven hosts can idle cleanly at rest.

## Document Configuration

`usp_gesture_config` holds all per-document parameters:

- Thresholds: `drag_distance_px`, `drag_angle_rad`, `touch_slop_scale`, `tap_max_duration_sec`, `center_deadzone_px`
- Scaling and gearing: `seconds_per_turn`, `fine_min_scale`, `shift_gear_scale`
- Detents: `detent_step`, `detent_offset`, `detent_strength`
- Coasting: `kinetic_enabled`, `coast_friction`, `coast_max_duration_sec`, `coast_min_velocity_rad_s`, `coast_max_velocity_rad_s`, `coast_stop_velocity_rad_s`, `velocity_window_sec`, `coast_stop_dwell_sec`
- Keyboard and host sync: `key_step_units`, `key_coarse_step_units`, `external_seek_tolerance`
- Springs: `angle_spring`, `lift_spring`

`usp_gesture_config_valid` validates all bounds and finiteness; `usp_gesture_init` and `usp_gesture_set_config` reject invalid configurations without modifying existing state.
