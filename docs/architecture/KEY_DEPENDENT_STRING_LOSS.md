# Key-Dependent Frequency-Dependent String Loss

## Empirical profile

Bensa, Bilbao, Kronland-Martinet and Smith (2003), “The simulation of piano
string vibration: from physical models to finite difference schemes and
digital waveguides,” *Journal of the Acoustical Society of America* 114(2),
1095–1107, DOI: 10.1121/1.1587146, report whole-keyboard empirical fits in
Eqs. 37a–37b:

\[
b_1=4.4\times10^{-3}f_0-4.0\times10^{-2}\quad[\mathrm{s}^{-1}],
\]

\[
b_2=1.0\times10^{-6}f_0+1.0\times10^{-5}
\quad[\mathrm{m}^2/\mathrm{s}],
\]

where \(f_0\) is the note fundamental in hertz. The current simply-supported
stiff-string modal implementation uses

\[
\sigma_n=\sigma_0+\sigma_1 k_n^2,\qquad
c_n=2M_n\sigma_n.
\]

PianoStringLoss::fromFundamentalHz maps the empirical fit to
\(\sigma_0=b_1\), \(\sigma_1=b_2\), preserving the units. It rejects invalid
fundamental frequencies and any result that would create negative damping.

## Independent table checks

Bensa et al. provide Table I anchors:
- C2 (65.4 Hz): \(b_1=0.25\), \(b_2=7.5\times10^{-5}\);
- C4 (261.6 Hz): \(b_1=1.10\), \(b_2=2.7\times10^{-4}\);
- C7 (2093 Hz): \(b_1=9.17\), \(b_2=2.1\times10^{-3}\).

The regression suite checks both the exact fitted equations and their
agreement with the rounded Table I anchors. An additional test computes
nominal flexible-string fundamentals from all 88 Estonia Parlour scale
records and checks that the transferred coefficients remain finite and
monotone across the key range. This 88-key coverage check does not claim that
Bensa's loss coefficients were measured on the Estonia instrument.

## Scope and limitations

The fit is an empirical profile from the grand piano studied by Bensa et al.,
not a universal piano loss law. The paper notes that wrapped bass strings
follow a different trend. This profile therefore remains a transferred prior;
it does not distinguish plain and wound strings, model position-dependent
bridge impedance, or replace target-instrument decay measurement.

The helper is also exposed through
`StringModalModel::prepareWithBensaLossPrior()`. That preparation method
derives the actual first stiff-string partial from the supplied inharmonicity
(B), installs the resulting (sigma_0,sigma_1) values, and prepares the
modal transitions with those coefficients. It accepts only
`StringConstruction::PlainSteel`. Wound strings return
`UnsupportedLossProfileForConstruction` and must retain manually supplied
or target-instrument-measured loss parameters.

The 88-key integration regression uses the Estonia Parlour scale records to
determine plain/wound construction and the separate Willey-average B table to
derive first-mode frequencies. The two source profiles are not merged into a
single-instrument calibration. The Bensa loss curve remains a transferable
prior for plain strings, not a measurement of the Estonia piano.

This method does not yet wire MIDI voices into the JUCE processor; the plugin
callback remains a silent shell until the production voice lifecycle is
implemented.

Reference PDF: https://www.research.ed.ac.uk/files/11222473/1.1587146.pdf
