#pragma once
#include "../Calibration/PianoScale.h"
#include "../Physics/Hammer/SharedHammerUnisonCoupler.h"
#include "../Physics/String/StringModalModel.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
namespace physical_piano::audio {
enum class PianoVoiceEngineError {
    None = 0, InvalidSampleRate, InvalidModeCount, ReferenceDataUnavailable,
    UnsupportedStringCount, StringModelPreparationFailed, HammerPreparationFailed,
    InvalidMidiNote, InvalidVelocity, InvalidPolyphony, EngineNotPrepared,
    StorageAllocationFailed
};
class PianoVoiceEngine final {
public:
    static constexpr std::size_t maximumPolyphony = 384U;
    static constexpr std::size_t defaultPolyphony = 64U;
    static constexpr std::array<std::size_t, 4U> polyphonyOptions{
        64U, 128U, 256U, 384U
    };
    static constexpr std::size_t maximumStringsPerCourse = 3U;
    static constexpr std::size_t defaultModeCount = 24U;
    // Prototype-only values; not measured target-instrument calibration.
    static constexpr double prototypeHammerMassKg = 0.010;
    static constexpr double prototypeMaximumHammerVelocityMPerSecond = 0.15;
    static constexpr double damperTimeConstantSeconds = 0.080;
    static constexpr double stringVelocityToAudioGain = 0.02;
    PianoVoiceEngine() = default;
    [[nodiscard]] PianoVoiceEngineError prepare(double sampleRateHz,
        std::size_t requestedModeCount = defaultModeCount,
        std::size_t requestedPolyphony = defaultPolyphony) noexcept;
    void reset() noexcept;
    // Call at an audio-block boundary. The full 384-slot bank is already
    // allocated by prepare(); this only changes the bounded active range.
    [[nodiscard]] bool setPolyphony(std::size_t requestedPolyphony) noexcept;
    [[nodiscard]] std::size_t getPolyphony() const noexcept;
    [[nodiscard]] PianoVoiceEngineError noteOn(int midiNote, int velocity) noexcept;
    void noteOff(int midiNote) noexcept;
    void setSustainPedal(bool down) noexcept;
    // Mono output from string observation velocity; not yet bridge/soundboard radiation.
    [[nodiscard]] double processSample() noexcept;
    [[nodiscard]] bool isPrepared() const noexcept;
    [[nodiscard]] bool isFinite() const noexcept;
    [[nodiscard]] double getSampleRateHz() const noexcept;
    [[nodiscard]] std::size_t getPreparedNoteCount() const noexcept;
    [[nodiscard]] std::size_t getActiveVoiceCount() const noexcept;
private:
    struct NoteTemplate final {
        std::array<physics::string::StringModalModel, maximumStringsPerCourse> strings{};
        std::array<physics::hammer::StulovFeltConfiguration, maximumStringsPerCourse> feltConfigurations{};
        std::array<double, maximumStringsPerCourse> compressionScalesM{};
        double crownRadiusM{};
        std::size_t stringCount{};
        bool prepared{};
    };
    struct Voice final {
        std::array<physics::string::StringModalModel, maximumStringsPerCourse> strings{};
        std::array<physics::string::StringModalModel*, maximumStringsPerCourse> stringPointers{};
        std::array<physics::hammer::StulovFeltConfiguration, maximumStringsPerCourse> feltConfigurations{};
        std::array<double, maximumStringsPerCourse> compressionScalesM{};
        physics::hammer::SharedHammerUnisonCoupler hammer{};
        std::uint64_t startOrder{};
        std::size_t stringCount{};
        std::size_t releaseSamples{};
        int midiNote{-1};
        bool active{};
        bool keyDown{};
        bool damperEngaged{};
    };
    struct Storage final {
        std::array<NoteTemplate, calibration::PianoScale::keyCount> noteTemplates{};
        std::array<Voice, maximumPolyphony> voices{};
    };
    [[nodiscard]] Voice* acquireVoice() noexcept;
    void clearVoice(Voice& voice) noexcept;
    void beginDamperRelease(Voice& voice) noexcept;
    // Multi-megabyte fixed banks are allocated once in prepare(), never in the
    // audio callback. noteOn/processSample only access this preallocated block.
    std::unique_ptr<Storage> storage_{};
    double sampleRateHz_{};
    double damperAmplitudePerSample_{};
    std::size_t requestedModeCount_{};
    std::size_t preparedNoteCount_{};
    std::size_t maximumReleaseSamples_{};
    std::size_t activePolyphony_{defaultPolyphony};
    std::uint64_t startOrderCounter_{};
    bool sustainPedalDown_{};
    bool prepared_{};
};
} // namespace physical_piano::audio
