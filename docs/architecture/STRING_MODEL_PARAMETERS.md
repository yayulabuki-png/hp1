# String Parameterization and Inharmonicity

## Numerical policy

The string-parameter and inharmonicity layer stores and calculates physical quantities with C++ `double` (IEEE-754 binary64). Invalid, non-positive, or non-finite physical inputs are rejected. The functions return an explicit error code rather than propagating invalid values.

## Ideal flexible-string reference

For speaking length `L`, per-string tension `T`, and linear density `mu`:

```text
f_flex = (1 / (2 L)) * sqrt(T / mu)
```

This is the ideal flexible-string fundamental. It is not automatically the measured fundamental frequency of a stiff piano string.

## Simply-supported stiff-string model

For a uniform string with effective bending rigidity `EI`:

```text
B = pi^2 * EI / (T * L^2)
f_n = n * f_flex * sqrt(1 + B * n^2)
```

When the actual first-mode frequency `f_1` is the reference:

```text
f_n = n * f_1 * sqrt((1 + B * n^2) / (1 + B))
```

These equations belong to the simply-supported stiff-string approximation. The real piano string boundary is coupled to a bridge with frequency-dependent mobility; that coupling is a later model layer and must not be hidden inside an undocumented tuning correction.

## Solid circular wire restriction

For a homogeneous solid circular wire with Young's modulus `E` and diameter `d`:

```text
I = pi * d^4 / 64
EI = E * I
```

The C++ API deliberately names this operation `calculateSolidCircularBendingRigidityNm2`. It must not be used for a composite wound string by substituting the outer winding diameter. Wound-string bending rigidity needs a defensible composite-section model or a per-string measured inharmonicity value.

## Reference profile separation

- Estonia Parlour supplies the scale-design values for one specific piano.
- Willey supplies average/idealized B values from multiple pianos.
- These profiles are kept in different data structures, different accessors, and different source files.
- The average Willey B value is not assigned to an Estonia string as if it were measured on that instrument.

The per-string factory copies the nominal course data to one independently addressable string state. This does not imply that the source table measured unison-string detuning differences. Individual unison offsets must be separately measured or calibrated.

## Missing physical parameters

The source scale does not provide a complete Young's-modulus or effective-bending-rigidity table. Such values remain absent in `StringPhysicalParameters`. The implementation must not synthesize an EI value from incomplete wound-string geometry.

## Validation requirements

The headless test target must verify:

- all 88 key indices and MIDI note mappings;
- source-profile row counts and representative source values;
- nominal string creation respects each course's string count;
- the two independent reference profiles remain separate;
- `B = 0` produces harmonic partials;
- positive stiffness raises upper partial frequencies;
- measured-partial inversion recovers the originating B value;
- invalid, NaN, and infinite values are rejected.

The source compiles without JUCE dependencies so the numerical layer can be tested independently. The Windows GitHub Actions workflow will own the compiler and test execution; local builds are not part of this development process.
