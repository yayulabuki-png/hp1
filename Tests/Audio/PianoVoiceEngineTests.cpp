#include "../../Source/Audio/PianoVoiceEngine.h"
#include <algorithm>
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
    double peak = 0.0;
    for (int i = 0; i < 12000; ++i) {
        const double sample = engine.processSample();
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
void testPolyphonyAndVoiceStealing() {
    using namespace physical_piano::audio;
    PianoVoiceEngine engine;
    expect(engine.prepare(96000.0, 16U) == PianoVoiceEngineError::None,
           "voice engine prepares at 96 kHz");
    for (int note = 48; note < 48 + static_cast<int>(PianoVoiceEngine::maximumPolyphony); ++note)
        expect(engine.noteOn(note, 90) == PianoVoiceEngineError::None,
               "note can start in the fixed voice pool");
    expect(engine.getActiveVoiceCount() == PianoVoiceEngine::maximumPolyphony,
           "voice pool reaches advertised polyphony");
    expect(engine.noteOn(80, 100) == PianoVoiceEngineError::None,
           "additional note reuses the oldest slot");
    expect(engine.getActiveVoiceCount() == PianoVoiceEngine::maximumPolyphony,
           "voice stealing does not exceed fixed polyphony");
    engine.noteOff(80);
    for (int i = 0; i < 80000; ++i) static_cast<void>(engine.processSample());
    expect(engine.getActiveVoiceCount() == PianoVoiceEngine::maximumPolyphony - 1U,
           "replacement voice retires after note-off");
}
void testInvalidMidiInputsAreRejected() {
    using namespace physical_piano::audio;
    PianoVoiceEngine engine;
    expect(engine.noteOn(60, 100) == PianoVoiceEngineError::EngineNotPrepared,
           "note-on before preparation is rejected");
    expect(engine.prepare(192000.0, 64U) == PianoVoiceEngineError::None,
           "voice engine prepares at 192 kHz");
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
}
}
int main() {
    testAll88TemplatesPrepareAndRemainFinite();
    testMidiNoteOnRendersAndNoteOffDamps();
    testSustainPedalAndRepeatedNotes();
    testPolyphonyAndVoiceStealing();
    testInvalidMidiInputsAreRejected();
    if (failures != 0) {
        std::cerr << failures << " voice-engine test(s) failed.\n";
        return 1;
    }
    std::cout << "All MIDI voice-engine tests passed.\n";
    return 0;
}
