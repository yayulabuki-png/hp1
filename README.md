# Physical Piano

Windows x64 physically modelled piano instrument built with C++20 and JUCE.

The real-time synthesis path uses FP32 modal, felt/hammer, and voice state with an aligned AVX2 eight-lane kernel and a scalar fallback. Physical reference records and calibration-source values retain their source precision and are converted when models are prepared.

Supported engine sample rates are 44.1 kHz, 48 kHz, and 96 kHz. The host or audio device selects the active rate. Polyphony is fixed at 64 voices; 128-voice requests are rejected.

The output-resolution control applies 16-bit or 24-bit PCM-step quantization to the signal delivered to the host/device audio buffer. The plugin does not write WAV files; the DAW or recording application still controls its actual file/container format.

Development and verification are performed through GitHub Actions on Windows hosted runners.

Target-PC full-callback validation and reproducible Windows test instructions are documented in [`docs/TARGET_PC_BENCHMARK.md`](docs/TARGET_PC_BENCHMARK.md).
