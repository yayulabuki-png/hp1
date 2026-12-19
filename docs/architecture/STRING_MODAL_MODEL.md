# String Modal Model

## Scope

`StringModalModel` is the first time-domain string-resonator implementation in the physical piano engine. It is a finite FP32 runtime realization of the simply supported stiff-string reference model. Source/reference data and public preparation parameters retain their source precision and are converted to float during `prepare()`. It is not yet the final bridge-terminated piano string, and its output must not be described as a completed bridge/soundboard coupling model.

The real-time sample path uses fixed-size storage for at most 64 modes. Modal state and coefficients use 32-byte-aligned structure-of-arrays storage. Configuration, modal frequency calculation, mode-shape evaluation, damping-regime selection, CPU feature detection, and exact one-sample transition coefficient calculation happen in `prepare()`, outside the audio callback. `processSample()` performs no dynamic allocation, mutex operation, trigonometric function, or exponential function. The configured AVX2/scalar dispatch is fixed during preparation; there is no CPU feature probe or dispatch initialization in the sample loop.

## Governing equations

For a string of speaking length `L`, tension `T`, and linear density `mu`, the ideal flexible-string fundamental is

```text
f_flex = (1 / (2 L)) sqrt(T / mu)
```

The simply supported stiff-string modal frequencies use the configured inharmonicity coefficient `B`:

```text
f_n = n f_flex sqrt(1 + B n^2)
omega_n = 2 pi f_n
k_n = n pi / L
```

The continuous transverse displacement is represented as

```text
y(x,t) = sum_n q_n(t) sin(n pi x / L)
```

For this sine basis, each generalized modal mass is

```text
M_n = mu L / 2
```

The point-force modal equation is

```text
M_n [q_ddot_n + 2 sigma_n q_dot_n + omega_n^2 q_n]
    = F(t) sin(n pi x_force / L)
```

Frequency-dependent modal damping is

```text
sigma_n = sigma_0 + sigma_1 k_n^2
```

The caller supplies `B`, `sigma_0`, and `sigma_1`; they are not silently inferred from an unrelated piano profile. `sigma_0` is in s^-1 and `sigma_1` is in m^2/s.

## Sample update

The input force is treated as constant during one sample. Each damped modal oscillator is advanced with its exact state transition for that piecewise-constant force. Underdamped, critically damped, and overdamped transition coefficients are calculated once in `prepare()`. Spatial force projections are calculated once per active mode per sample and reused for the force-point velocity observation. When the host CPU and operating system expose AVX2 state, groups of eight FP32 modal states are advanced by an isolated AVX2 translation unit; remaining 1–7 modes use the scalar FP32 recurrence. CPUs without AVX2 use the scalar recurrence for every mode. The AVX2 kernel preserves the scalar operation order and deliberately does not use FMA.

The force location and observation location are interior normalized string coordinates. The returned observation is displacement and velocity at the configured interior observation point; force-point velocity is also returned for later power and interaction accounting.

A mode is omitted when its frequency reaches 0.45 times the configured sample rate. This is an alias guard for the discrete-time realization, not a change to the continuous physical equation.

## SIMD and compatibility

The `StringModalModel` hot fields are stored as independent contiguous 32-byte-aligned arrays. Runtime AVX2 detection checks CPU support plus OS-enabled YMM state during `prepare()`. AVX2 instructions are isolated to `StringModalKernelsAVX2.cpp`, so the rest of the core remains baseline x64 code and can dispatch to the scalar path on older CPUs. A dedicated test compares the AVX2 recurrence against the scalar FP32 recurrence and checks the aligned-buffer contract. The SIMD test validates numerical equivalence; it is not a substitute for measuring worst-case full-engine CPU load at each polyphony setting.

## Real-time load and allocation verification

The headless real-time test exercises the core voice engine at 64 and 128 active slots. It measures blocks of 32, 64, 128, 256, 512, and 1024 samples at 48 kHz, reports average and maximum block execution time against the corresponding audio deadline, and tracks global scalar and aligned allocations while starting notes and rendering. The test fails on any observed dynamic allocation or non-finite output. Timing values are diagnostic measurements from the GitHub-hosted Windows runner and are not hard real-time guarantees for another CPU; in particular, 128 selectable slots are not a promise that every system can render that many simultaneous voices within deadline.

## Calibration provenance

The 88-key Estonia Parlour scale supplies nominal speaking length, per-string tension, and linear density. Anthony Willey's 88-note average inharmonicity data is a separate reference profile. Tests intentionally exercise a cross-source reference scenario to prove that every key can be configured; this does not assert that the two data sources describe the same physical piano.

Wound-string effective bending rigidity is not inferred from the outer winding diameter. The modal model accepts an explicit `B` coefficient and does not claim that this coefficient has been measured from the Estonia strings.

Damping test values in unit tests are numerical fixtures only. They are not approved measured piano calibration values.

## Current limitations

- The current basis is the simply supported sine basis.
- The observation point is not a moving bridge boundary.
- Reciprocal string/bridge mobility and soundboard coupling are not implemented here.
- Hammer felt hysteresis, finite hammer crown contact, longitudinal string motion, dampers, and unison-course shared hammer interaction remain separate modules.
- The linear modal state transition is suitable for the current linear string resonator; nonlinear hammer/string contact must be coupled in a later energy-accounted interaction layer.
- Passing the modal unit tests is not the research audit's final acoustic listening acceptance.
