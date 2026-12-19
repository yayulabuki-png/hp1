# MIDI Voice Lifecycle and Prototype Audio Output

## Current render path

The JUCE processor consumes MIDI note-on, note-off, and sustain-pedal
(CC64) events at their sample offsets. A fixed 64-slot voice pool manages
repeated notes, sustain, release, and oldest-voice stealing. The 88-key
template bank and 64-slot voice pool are allocated once by prepare().
Polyphony is not exposed as a host automation parameter or UI selector, and
the engine rejects attempts to prepare or switch to any capacity other than
64. The callback performs no dynamic allocation and does not build modal
lookup tables.

All 88 note templates use the bundled reference profiles. The real-time
modal, felt/hammer, and voice state is FP32; source reference and calibration
records are converted during preparation. Per-course strings remain
independent, and each key's shared hammer drives its one-, two-, or three-string
course through the existing felt and finite-width contact models.

The engine supports 44.1 kHz, 48 kHz, and 96 kHz. For VST3 the host selects
the sample rate; for Standalone the audio device selects it. Unsupported rates
are rejected during engine preparation.

The output-resolution parameter applies 16-bit or 24-bit PCM-step quantization
to the samples sent to the host/device buffer. This is signal quantization,
not a file writer: the DAW or recorder still chooses the actual PCM file/container
format.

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
sustain-pedal behavior, repeated notes at the fixed 64-voice capacity,
rejection of 128-voice requests, voice stealing, finite state, and nonzero
rendered samples. The full JUCE processBlock callback also has allocation and
deadline instrumentation. Numerical tests do not replace listening tests or
target-piano measurements.
