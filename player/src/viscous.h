#ifndef GW_VISCOUS_H
#define GW_VISCOUS_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Dual-channel viscous 1D wave solver over normalized material coordinate u in [0, 1].
 *
 * Each mount at u maps to log frequency f(u) = 40 * 400^u Hz across 32 log bands
 * (40 Hz to 16 kHz). The solver separates:
 * - A direct localized per-band channel with compact spatial support and zero cross-band bleed.
 * - A weaker, delayed coupled 1D viscous wave across 256 nodes with adjustable spread.
 *
 * Standing rules:
 * - Zero-initializing a gw_viscous struct (`= {0}`) yields the exact resting state
 *   produced by gw_viscous_reset. No heap allocation or teardown is required.
 * - All borrowed pointers are valid only for the duration of the call.
 * - Passing NULL for `s` is a safe no-op (samplers return 0.0f; gw_viscous_rest returns true).
 * - Coordinates `x`/`u` and impulse `strength` are clamped to [0, 1]; `spread` is clamped to
 *   [0, 2]; non-finite inputs are ignored or treated as zero.
 * - Displacements returned by samplers are signed values in [-1, 1], decaying to exact 0.0f
 *   after silence.
 * - Instances carry no shared mutable state; distinct instances are thread-safe.
 */

#define GW_WAVE_MIN_HZ 40.0f
#define GW_WAVE_MAX_HZ 16000.0f

enum {
    GW_VISCOUS_NODES = 256,
    GW_VISCOUS_BANDS = 32,
};

typedef struct gw_viscous {
    float disp[GW_VISCOUS_NODES];
    float vel[GW_VISCOUS_NODES];
    float direct_disp[GW_VISCOUS_BANDS];
    float direct_vel[GW_VISCOUS_BANDS];
    float env_fast[GW_VISCOUS_BANDS];
    float env_slow[GW_VISCOUS_BANDS];
    double accum;
    double phase;
    bool active;
} gw_viscous;

/* Maps material coordinate u in [0, 1] to log frequency 40 * 400^u Hz, and back. */
float gw_wave_freq_hz(float u);
float gw_wave_freq_u(float hz);
float gw_wave_band_u(size_t band);

/* Flushes all wave, direct, envelope, and time state to exact zero rest (e.g. on seek). */
void gw_viscous_reset(gw_viscous *s);

/* Advances the solver by `dt` seconds with default coupling spread (1.0). NULL `bands` denotes silence. */
void gw_viscous_step(gw_viscous *s, double dt, const float bands[GW_VISCOUS_BANDS]);

/* Advances the solver with explicit coupled wave spread in [0, 2] (0 disables neighbor propagation). */
void gw_viscous_step_spread(gw_viscous *s, double dt, const float bands[GW_VISCOUS_BANDS], float spread);

/* Injects a smooth traveling impulse into the coupled wave centered at `x` in [0, 1]. */
void gw_viscous_impulse(gw_viscous *s, float x, float strength);

/* Samples combined default displacement (direct + coupled) in [-1, 1] at `x` in [0, 1]. */
float gw_viscous_sample(const gw_viscous *s, float x);

/* Samples the uncoupled localized log-frequency direct drive in [-1, 1] at `u` in [0, 1]. */
float gw_viscous_sample_direct(const gw_viscous *s, float u);

/* Samples the delayed coupled neighbor wave in [-1, 1] at `u` in [0, 1]. */
float gw_viscous_sample_coupled(const gw_viscous *s, float u);

/* Combines direct and coupled channels with independent gains in [0, 2] into [-1, 1]. */
float gw_viscous_sample_channels(const gw_viscous *s, float u, float direct_gain, float coupling_gain);

/* Returns true when direct, coupled, and envelope states have settled to exact zero. */
bool gw_viscous_rest(const gw_viscous *s);

#ifdef __cplusplus
}
#endif

#endif
