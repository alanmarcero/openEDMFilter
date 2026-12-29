# Changelog

## v1.15.0

- Reduced real-time DSP CPU load by over 4x through O(1) sliding-window lookahead limiter minimum tracking, rational `[9/8]` Pade ZDF ladder saturation with early Newton-Raphson convergence, linked-stereo filter coefficient and envelope sharing, lazy ADAA antiderivative priming on bypassed drive placements, and SSE2 48-tap halfband FIR convolution.

## v1.14.10

- Moved the plugin version label out of the `OUTPUT` card header into a dedicated 20 px bottom-right editor footer clear of controls and the resize grip.

## v1.14.9

- Enabled double-click default reset across all 45+ rotary knobs and switched filter response marker picking to 2D Euclidean distance so vertically stacked A/B markers are both draggable.
- Shortened redundant `Drive Pos` and `Crush Pos` captions inside the `DRIVE` and `CRUSH` cards so minimum-width `1100x664` layouts never crowd `AMOUNT`, and guarded `LevelMeter` popup clicks.

## v1.14.8

- Analog Drift moves the cutoff without jumps and stays within the 0.14 octave the tooltip gives. One drift component jumped 0.067 octave every 2.7 s, and the total reached 0.171 octave.
- Drive and Ring Mix changes ramp over 10 ms, like Mix and Output. They stepped at the block boundary.
- The plugin reports a tail while the ladder rings (unlimited while it self-oscillates) and a 3/4 beat tail while Auto Sweep runs, so hosts and offline bounces keep the ring. It reported no tail.
- The Sub Preserve split sums flat within 0.05 dB from 60 to 240 Hz (it rose 0.50 dB at 60 Hz).
- Switch parameters restore as fully on or off when a session loads.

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
