# Hammer Felt and Shared Unison-Hammer Coupling

## Stulov felt model

Each string contact has an independent normalized compression input (u \geq 0) and an independent history state (z\). The shared hammer itself has one translational mass and one position/velocity state.

The implemented felt law follows the Stulov form recorded in the research specification:

```text
g(u) = u^p
tau_0 * dz/dt = g(u) - z
F_raw = F_0 * (g(u) - epsilon * z)
F_contact = max(0, F_raw)
```

The unilateral clamp prevents the felt from exerting tensile force after contact separation. The model requires (F_0>0), (p>1), (	au_0>0), and (0\leq\epsilon<1).

For a linearly interpolated (g(u)) over one sample, the memory state is updated with the exact first-order-hold relation:

```text
a = exp(-h / tau_0)
z_1 = a*z_0 + (1-a)*g_0
      + [1 - (tau_0/h)*(1-a)]*(g_1-g_0)
```

The small-(h/\tau_0) ramp coefficient uses an FP32 series expansion to avoid cancellation after configuration parameters are converted from their source precision during `prepare()`. Felt memory, contact force, and the per-sample update use FP32. The sample update itself is allocation-free.

The implementation evaluates the candidate free energy and nonnegative Stulov dissipation rate:

```text
Psi = F_0 * [
    u^(p+1)/(p+1) - epsilon*u*z
    + epsilon*p*z^((p+1)/p)/(p+1)
]

D = F_0*epsilon/tau_0
    * (u - z^(1/p)) * (u^p - z)
```

The returned felt free-energy and dissipation values are expressed per normalized-compression unit. The hammer coupler multiplies them by the physical compression scale when reporting joules.

## Shared hammer and unison strings

For one, two, or three strings in a course, `SharedHammerUnisonCoupler` stores:
- one hammer mass, position, and velocity;
- one independent `StulovFeltModel` state per string;
- one independent `StringModalModel` pointer per string.

At the beginning of each sample, each felt evaluates compression

```text
u_j = max(0, (x_h - y_j(x_h)) / compressionScale)
```

The individual contact forces are summed onto the single hammer:

```text
F_total = sum_j F_j
a_h = -F_total / M_h
```

Each string receives only its own contact force. The hammer state is advanced with constant acceleration over the sample, and each felt memory state is advanced using the start/end compression with the exact FOH equation.

The strings must be prepared with both their force and observation position set to the hammer strike coordinate. The coupler does not allocate memory or acquire locks in its sample path.

### Exact-equivalent unison fast path

The real-time path may advance one representative modal string when every string in a course has exactly matching prepared modal coefficients and initial state, the same compression scale, and identical felt parameters (including the immutable compression-table pointer). The equivalence check compares the full prepared coefficient arrays once during coupler preparation. The per-sample path advances the representative once. The general coupler API copies its active displacement/velocity state and observation cache to the other prevalidated models by default; the private piano voice engine opts into representative-only state ownership and skips those redundant copies. The shared hammer still receives the sum of every string's individual contact force, and the output retains the normal per-string averaging semantics.

After contact ends, the voice engine continues this representative-state approach for free ringing and the scalar damper decay. In representative-only mode, one felt-memory state is also evaluated and advanced per sample, while its equal per-string contact force is repeated into the result array and summed into the shared hammer reaction. If any modal state, prepared coefficient, compression scale, felt parameter, or table identity differs, the fast path is disabled and every string is advanced independently. Energy-diagnostic runs also retain the independent reference path. This optimization therefore does not merge detuned or independently calibrated strings, and its correctness is covered by paired diagnostic/runtime trajectory tests plus explicit mismatch-fallback tests.

## Integration method and energy accounting

The current contact coupling is a staggered, beginning-of-sample force evaluation: contact forces are evaluated from the start-of-step states and held over one sample. The hammer and string modal subsystems then advance, followed by the felt FOH memory update.

This is a practical first real-time coupling layer, not a fully implicit reciprocal contact solve. It therefore reports a discrete energy-balance residual:

```text
residual = initial hammer kinetic energy + initial string modal energy
           - current stored mechanical/felt energy
           - accumulated estimated felt dissipation
```

The dissipation accumulator uses a trapezoidal average of the beginning/end Stulov dissipation rates. The baseline includes string modal energy and candidate felt potential already present at strike time, so repeated notes and nonzero initial string displacement are not incorrectly treated as an energy-free initial state. The residual is diagnostic and is not expected to be identically zero under the current staggered coupling. It must be characterized against time-step refinement before any research-audit passivity claim is made.

## Calibration status

The unit-test contact values are numerical fixtures, not measured values for a particular piano. The physical hammer mass, strike velocity mapping, compression scale, force scale, exponent, relaxation time, and hysteresis ratio must come from a cited measurement or an explicitly approved calibration procedure.

The model includes a finite hammer-crown contact-width approximation. It does not yet include hammer-shank compliance, hammer rotation, strike-point variation, bridge motion, or a simultaneous implicit solution of string and hammer states. Those require separate verification.

## Automated tests

The headless test executable checks:
- constant-compression memory relaxation;
- the exact FOH ramp update;
- nonnegative unilateral contact force;
- nonnegative Stulov dissipation;
- memory-only reset between strikes;
- one shared hammer driving three independent C4 strings;
- total hammer reaction equals the sum of per-string forces;
- each unison string receives vibrational energy;
- finite mechanical-energy and dissipation diagnostics;
- rejection of invalid masses, compression scales, velocities, duplicate string-state pointers, and felt parameters.

Passing these tests is not the research audit's final acoustic listening acceptance.


## Representative-only private voice path

The piano voice engine may disable equivalent-string state mirroring once the
coupler has proven exact prepared-state and felt equivalence. In that mode one
representative modal model and felt memory are advanced per sample, while
per-string contact force and observation outputs remain populated. The general
coupler API retains mirroring by default; callers must explicitly opt in only
when duplicate model state is private and the representative is authoritative.
Energy diagnostics and non-equivalent courses continue through independent
string processing.
