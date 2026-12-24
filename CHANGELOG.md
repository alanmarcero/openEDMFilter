# Changelog

## v1.14.7

- Adds an app icon to the Windows and macOS builds.
- Rewrites the README with the current controls, formats, and build steps.

## v1.14.6

- Unifies parameter locking across all parameters under a single Right/Alt-click `Lock Param` menu item (checked when enabled) and removes separate lock icons and section locks.
- Adds a Value submenu alongside MIDI CC in knob/control right-click menus.

## v1.14.5

- Adds right-click MIDI CC parameter assignments saved with the session.

## v1.14.4

- Guards parameter undo gesture tracking to the message thread.
- Sanitizes non-finite step modulator phases, clamps LFO rate indices, and bounds sample rates to `[8000, 384000]` Hz.

## v1.14.3

- Improves lock controls, preset sync, tooltips, and editor layout.
- Aligns the JUCE 8 license and hardens CI.

## v1.14.2

- **Parameter Locking:** Add per-parameter locking across every plugin parameter, persisted in session state and preserved across preset loads and randomization.

## v1.14.1

- **UI & Suite Fixes:** UI polish, full-size dial rings, 96 px effects strip, unit formatting and typed-value entry, per-slot A/B undo, inline preset confirms, uniform scaling, and screen-reader titles.

## v1.14.0

Core DSP engine upgrades across filters, nonlinearities, routing, and dynamics:

- **4-pole ZDF ladder filter:** Musical self-oscillation at full resonance across LP, BP, and HP modes.
- **Per-sample log-frequency SVF smoothing:** Prevents high-Q modulation spikes while preserving zero-delay audio-rate cutoff FM.
- **Pole-staggered Butterworth Q distribution:** Preserves exact -3 dB cutoff and bandwidth across all filter slopes (12–96 dB/oct).
- **ADAA saturator:** First-order antiderivative antialiasing saturation to suppress folded upper harmonics.
- **Pre-filtered bit crusher:** Anti-aliased bit/sample-rate crushing to suppress above-Nyquist foldover.
- **Hilbert single-sideband ring modulator:** Quadrature Hilbert SSB frequency shifting with ultrasonic foldover suppression.
- **Oversampled limiter with true-peak guard:** Peak limiting in the oversampled domain with inter-sample true-peak protection under the ceiling.
- **LR4 sub preserve crossover:** Linkwitz-Riley 4th-order crossover for phase-coherent sub-bass preservation without cancellation notches.
- **Equal-power routing & topology morphs:** State-warmed equal-power crossfades for filter topology changes and phase-safe serial/parallel routing morphs.
- **Matched sidechain envelope timing:** Sidechain envelope follower attack and release timing aligned with the main input envelope.
