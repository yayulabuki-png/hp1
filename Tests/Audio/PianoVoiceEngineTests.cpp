#include "../../Source/Audio/PianoVoiceEngine.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
static_assert(sizeof(physical_piano::audio::PianoVoiceEngine) <= 256U,
              "large fixed banks must be stored in prepare-time heap storage");
namespace {
int failures = 0;
void expect(bool ok, const char* message) {
    if (!ok) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
void testAll88TemplatesPrepareAndRemainFinite() {
    using namespace physical_piano::audio;
    PianoVoiceEngine engine;
    expect(engine.prepare(48000.0, 24U) == PianoVoiceEngineError::None,
           "all 88 physical note templates prepare at 48 kHz");
    expect(engine.isPrepared(), "voice engine reports prepared");
    expect(engine.getPreparedNoteCount() == 88U, "every piano key has a template");
    expect(engine.getSampleRateHz() == 48000.0, "prepared sample rate is retained");
    expect(engine.isFinite(), "prepared note bank is finite");
}
void testMidiNoteOnRendersAndNoteOffDamps() {
    using namespace physical_piano::audio;
    PianoVoiceEngine engine;
    expect(engine.prepare(48000.0, 24U) == PianoVoiceEngineError::None,
           "voice engine prepares for C4 rendering");
    expect(engine.noteOn(60, 100) == PianoVoiceEngineError::None,
           "C4 note-on starts a hammer voice");
    expect(engine.getActiveVoiceCount() == 1U, "one note-on allocates one voice");
    float peak = 0.0F;
    for (int i = 0; i < 12000; ++i) {
        const float sample = engine.processSample();
        expect(std::isfinite(sample), "rendered C4 samples remain finite");
        peak = std::max(peak, std::abs(sample));
    }
    expect(peak > 1.0e-14, "hammer/string interaction produces nonzero output");
    expect(engine.isFinite(), "C4 voice remains finite while ringing");
    engine.noteOff(60);
    for (int i = 0; i < 48000; ++i)
        expect(std::isfinite(engine.processSample()), "damper release remains finite");
    expect(engine.getActiveVoiceCount() == 0U, "damper release retires the voice");
    expect(engine.isFinite(), "engine remains finite after voice release");
}
void testSustainPedalAndRepeatedNotes() {
    using namespace physical_piano::audio;
    PianoVoiceEngine engine;
    expect(engine.prepare(44100.0, 20U) == PianoVoiceEngineError::None,
           "voice engine prepares at 44.1 kHz");
    expect(engine.noteOn(64, 80) == PianoVoiceEngineError::None, "first E4 strike starts");
    expect(engine.noteOn(64, 110) == PianoVoiceEngineError::None, "repeated E4 strike starts");
    expect(engine.getActiveVoiceCount() == 2U, "repeated notes retain independent states");
    engine.setSustainPedal(true);
    engine.noteOff(64);
    engine.noteOff(64);
    expect(engine.getActiveVoiceCount() == 2U, "sustain holds both released notes");
    engine.setSustainPedal(false);
    for (int i = 0; i < 40000; ++i) static_cast<void>(engine.processSample());
    expect(engine.getActiveVoiceCount() == 0U, "pedal-up damps all released notes");
}
void testFixed64PolyphonyAndVoiceStealing() {
    using namespace physical_piano::audio;
    static_assert(PianoVoiceEngine::maximumPolyphony == 64U);
    static_assert(PianoVoiceEngine::defaultPolyphony == 64U);
    static_assert(PianoVoiceEngine::polyphonyOptions.size() == 1U);
    static_assert(PianoVoiceEngine::polyphonyOptions[0] == 64U);

    PianoVoiceEngine engine;
    expect(engine.prepare(96000.0, 8U, 64U) == PianoVoiceEngineError::None,
           "voice engine prepares at fixed 64-voice polyphony");
    expect(engine.getPolyphony() == 64U,
           "engine retains the fixed 64-voice capacity");
    for (std::size_t voice = 0U; voice < 64U; ++voice)
        expect(engine.noteOn(60, 90) == PianoVoiceEngineError::None,
               "repeated MIDI notes fill the fixed 64-slot pool");
    expect(engine.getActiveVoiceCount() == 64U,
           "active voice count reaches the fixed capacity");
    expect(engine.noteOn(61, 100) == PianoVoiceEngineError::None,
           "additional note steals the oldest voice");
    expect(engine.getActiveVoiceCount() == 64U,
           "voice stealing never exceeds 64 voices");
    for (int sample = 0; sample < 128; ++sample)
        expect(std::isfinite(engine.processSample()),
               "fixed polyphony produces finite samples under load");
    expect(engine.isFinite(), "all active voices remain finite under load");
    expect(engine.setPolyphony(64U), "fixed 64-voice setting remains accepted");
    expect(engine.getPolyphony() == 64U, "capacity remains fixed at 64");
    expect(!engine.setPolyphony(128U),
           "attempt to raise capacity to 128 voices is rejected");
    expect(!engine.setPolyphony(32U),
           "attempt to lower capacity below 64 voices is rejected");

    PianoVoiceEngine invalidPolyphonyEngine;
    expect(invalidPolyphonyEngine.prepare(48000.0, 16U, 128U) ==
               PianoVoiceEngineError::InvalidPolyphony,
           "128-voice preparation is rejected");
}

void testPerKeyHammerTemplatesRebindAcrossAllVoices() {
    using namespace physical_piano::audio;

    PianoVoiceEngine engine;
    expect(engine.prepare(48000.0, 8U, 64U) == PianoVoiceEngineError::None,
           "per-key hammer prototypes prepare for all 88 note templates");

    // Exercise a different key template in every slot. This covers varying
    // string counts and ensures each copied hammer rebinds to its own strings.
    for (int midiNote = 21; midiNote < 85; ++midiNote) {
        expect(engine.noteOn(midiNote, 88) == PianoVoiceEngineError::None,
               "prebuilt hammer prototype binds to its independent voice strings");
    }
    expect(engine.getActiveVoiceCount() == 64U,
           "64 different piano keys can start simultaneously from note templates");

    for (int sample = 0; sample < 512; ++sample) {
        const float output = engine.processSample();
        expect(std::isfinite(output),
               "64 voices started from copied hammer prototypes render finite output");
    }
    expect(engine.isFinite(),
           "all per-key hammer prototype voices remain numerically finite");

    engine.reset();
    expect(engine.getActiveVoiceCount() == 0U,
           "voice reset clears all rebound hammer/string state");

    expect(engine.noteOn(60, 104) == PianoVoiceEngineError::None,
           "a released voice slot can reuse a prebuilt C4 hammer prototype");
    for (int sample = 0; sample < 256; ++sample) {
        expect(std::isfinite(engine.processSample()),
               "reused hammer prototype renders finite output");
    }
    expect(engine.isFinite(),
           "reused hammer prototype leaves the engine in a finite state");
}

void testInvalidMidiInputsAreRejected() {
    using namespace physical_piano::audio;
    PianoVoiceEngine engine;
    expect(engine.noteOn(60, 100) == PianoVoiceEngineError::EngineNotPrepared,
           "note-on before preparation is rejected");
    expect(engine.prepare(96000.0, 64U, 64U) == PianoVoiceEngineError::None,
           "voice engine prepares at 96 kHz");
    PianoVoiceEngine invalidPolyphonyEngine;
    expect(invalidPolyphonyEngine.prepare(48000.0, 16U, 96U) ==
               PianoVoiceEngineError::InvalidPolyphony,
           "unsupported polyphony is rejected during preparation");
    expect(engine.noteOn(20, 100) == PianoVoiceEngineError::InvalidMidiNote,
           "notes below piano range are rejected");
    expect(engine.noteOn(109, 100) == PianoVoiceEngineError::InvalidMidiNote,
           "notes above piano range are rejected");
    expect(engine.noteOn(60, 0) == PianoVoiceEngineError::InvalidVelocity,
           "zero-velocity note-on is rejected");
    expect(engine.noteOn(60, 128) == PianoVoiceEngineError::InvalidVelocity,
           "velocity above MIDI range is rejected");
    expect(engine.noteOn(60, 100) == PianoVoiceEngineError::None,
           "valid note-on still works after invalid events");
    PianoVoiceEngine unsupportedRate;
    expect(unsupportedRate.prepare(192000.0, 24U, 64U) ==
               PianoVoiceEngineError::InvalidSampleRate,
           "sample rates outside 44.1/48/96 kHz are rejected");
}
}
int main() {
    testAll88TemplatesPrepareAndRemainFinite();
    testMidiNoteOnRendersAndNoteOffDamps();
    testSustainPedalAndRepeatedNotes();
    testFixed64PolyphonyAndVoiceStealing();
    testPerKeyHammerTemplatesRebindAcrossAllVoices();
    testInvalidMidiInputsAreRejected();
    if (failures != 0) {
        std::cerr << failures << " voice-engine test(s) failed.\n";
        return 1;
    }
    std::cout << "All MIDI voice-engine tests passed.\n";
    return 0;
}
