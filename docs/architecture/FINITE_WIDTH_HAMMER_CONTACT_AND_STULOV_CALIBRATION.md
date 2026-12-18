# Finite-Width Hammer Contact and Stulov Felt Calibration

## Spatially distributed string excitation

The hammer force reported by the felt model remains the total force for one
string. The string modal model receives that total force through a normalized
uniform spatial window rather than applying it at a mathematical point.

For a speaking string of length \(L\), strike coordinate \(x_0\), and
contact half-width \(a\), the nominal window is

\[
g(x)=
\begin{cases}
1/(2a), & x_0-a \le x \le x_0+a,\\
0, & \text{otherwise}.
\end{cases}
\]

The window is clipped to the speaking interval \([0,L]\) and renormalized over
the remaining interval. Its spatial integral therefore remains one, and the
total applied force is unchanged by the finite-width distribution.

For an untruncated symmetric window, the generalized force projection of
simply-supported mode \(n\), with shape \(\phi_n(x)=\sin(k_nx)\), is

\[
\bar{\phi}_n(x_0,a)
=\phi_n(x_0)\frac{\sin(k_na)}{k_na}.
\]

For a window clipped to \([x_L,x_R]\), the projection is

\[
\bar{\phi}_n
=\frac{\cos(k_nx_L)-\cos(k_nx_R)}
       {k_n(x_R-x_L)}.
\]

The implementation evaluates these expressions from a precomputed sine/cosine
lookup table. The audio sample path performs no allocation, lock acquisition,
trigonometric function, or exponential evaluation. A zero half-width selects
the legacy point-force path.

This follows the finite-width excitation approach in Chaigne and Askenfelt,
“Numerical simulations of piano strings. I. A physical model for a struck
string using finite difference methods,” JASA 95(2), 1112–1118 (1994),
DOI: 10.1121/1.408459, Eqs. (4)–(5), pp. 1113–1114.

## Hammer crown geometry

The crown is approximated by a circular arc of radius \(R\). For physical felt
indentation \(u\), the geometric contact half-width is

\[
a=\sqrt{2Ru-u^2},\qquad 0\le u\le R.
\]

Indentation is clamped to \([0,R]\) for this geometric approximation. The
radius anchors used by the HammerCrownModel are A0 = 17 mm, A3 = 11 mm, and
A6 = 5 mm, from A. Stulov, “A Simple Grand Piano Hammer Felt Model,”
Proceedings of the Estonian Academy of Sciences: Engineering 1(2), 172–182
(1995), DOI: 10.3176/eng.1995.2.05, Table 1. Intermediate notes use logarithmic
interpolation; notes outside the measured anchor range clamp to the nearest
endpoint.

The circular crown and uniform pressure window are first approximations. They
are not measurements of the target instrument's true pressure distribution,
felt indentation field, crown profile, or voicing.

## Stulov felt prior and dimensional normalization

The normalized felt compression is \(y=U/d\), where \(U\) is physical
indentation and \(d\) is the source string diameter. The medium-hammer anchors
used by StulovFeltCalibration come from Stulov, “Hysteretic model of the grand
piano hammer felt,” JASA 97(4), 2577–2585 (1995), DOI: 10.1121/1.411912,
Tables I–II:

| Pitch anchor | MIDI note | \(F_0\) | \(p\) | \(\tau_0\) | \(\epsilon\) | \(d\) |
|---|---:|---:|---:|---:|---:|---:|
| A0 | 21 | 200.6 kN | 2.95 | 11.5 µs | 0.947 | 4.9 mm |
| A3 | 57 | 9.43 kN | 3.40 | 5.5 µs | 0.968 | 1.075 mm |
| A6 | 93 | 10.66 kN | 3.15 | 2.1 µs | 0.985 | 0.875 mm |

\(F_0\), \(\tau_0\), \(d\), and crown radius are log-interpolated; \(p\)
and \(\epsilon\) are linearly interpolated. Outside A0–A6, the profile clamps
to the nearest anchor rather than extrapolating. The source table labels the
three rows by hammer/key indices A1, A37 and A73; the MIDI pitch mapping above
is A0/A3/A6.

These are transferred medium-hammer literature priors, not measurements of
the target piano, and must not be represented as a production instrument
calibration. The current Estonia Parlour scale and the Stulov grand-piano
hammer/felt measurements are separate profiles. Their cross-use is only a
documented simulation scenario. Production calibration requires the target
hammer's string diameter, force-compression loading/unloading curves,
contact-duration data, hammer-velocity dependence, and voicing.

The felt constitutive model remains

\[
F=F_0\max(0,y^p-\epsilon z),\qquad
\tau_0\dot z=y^p-z.
\]

Each string in a unison course owns an independent felt memory and physical
compression scale. One shared hammer mass receives the sum of per-string
forces. The current integration remains staggered/explicit; its energy
residual is diagnostic, not a passivity proof.

## Regression checks

The Windows CI tests include:
- exact A0/A3/A6 crown and felt anchor checks;
- logarithmic radius and parameter interpolation checks;
- circular-crown half-width at zero, interior, and saturated indentation;
- interior modal sinc projection compared with the analytic value;
- clipped-window normalization at the C8 near termination;
- invalid contact width, crown, diameter, MIDI, and felt configuration tests;
- one shared crowned hammer driving three independent strings with
  nonzero contact widths and summed hammer reaction.

Passing these numerical tests does not validate measured acoustic timbre,
contact-pressure shape, a moving bridge, soundboard radiation, or a playable
end-to-end piano instrument.
