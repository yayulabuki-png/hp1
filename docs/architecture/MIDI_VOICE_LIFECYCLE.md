# MIDI Voice Lifecycle and Prototype Audio Output

## Current render path

The JUCE processor consumes MIDI note-on, note-off, and sustain-pedal
(CC64) events at their sample offsets. A fixed 32-slot voice pool manages
repeated notes, sustain, release, and oldest-voice stealing. Each key's
reference model is prepared outside the audio callback; note-on copies the
prepared modal states into a voice slot. The large 88-key template bank and
fixed 32-slot voice pool are allocated together once by prepare(), so their
storage does not live on the caller's stack. The callback performs no dynamic
allocation and does not build modal lookup tables.

All 88 note templates use the bundled reference profiles. Per-course strings
remain independent, and each key's shared hammer drives its one-, two-, or
three-string course through the existing felt and finite-width contact models.

## Loss and damper boundaries

Bensa's empirical loss prior is used only for plain-steel strings. Wound
strings retain zero modal damping in this prototype because the source set
does not provide a suitable wrapped-bass loss profile. This is a neutral
placeholder, not an assertion that wound strings are lossless.

MIDI note-off and sustain-pedal release use exponential state attenuation
with an 80 ms amplitude time constant and a bounded release interval. This
is a temporary damper surrogate, not a measured piano-damper model.

## Mechanical and acoustic calibration limits

The prototype hammer mass (10 g), maximum initial hammer speed (0.15 m/s),
and string-velocity-to-audio gain are provisional engineering constants,
not target-instrument measurements. Stulov felt and hammer-crown values remain
transferred literature priors. Estonia scale and Willey average-inharmonicity
data remain separate source profiles.

The output transducer averages modal string observation velocity over each
unison course and applies a fixed gain. It verifies MIDI-to-physical-model
rendering, but is not bridge mobility, soundboard, radiation, or room acoustics.
No target-piano timbre calibration is claimed.

## Regression coverage

Windows CI checks 88-key template preparation, MIDI attack and release,
sustain-pedal behavior, repeated notes, fixed-polyphony voice stealing,
finite state, and nonzero rendered samples. Numerical tests do not replace
listening tests or target-piano measurements.
