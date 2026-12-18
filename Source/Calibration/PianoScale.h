#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace physical_piano::calibration {

struct PianoScaleRecord final {
    std::uint8_t keyIndex1Based{};
    std::uint8_t midiNote{};
    std::string_view noteName{};
    double speakingLengthM{};
    double hammerStrikeDistanceFromNearEndM{};
    double lengthToStrikeDistanceRatio{};
    std::uint8_t stringsPerNote{};
    double tensionPerStringN{};
    double relativeStringStressSigma{};
    double linearDensityKgPerM{};
    double steelCoreDiameterM{};
    std::optional<double> firstWindingWireDiameterM{};
    std::optional<double> secondWindingWireDiameterM{};
};

struct InharmonicityReferenceRecord final {
    std::uint8_t keyIndex1Based{};
    std::uint8_t midiNote{};
    std::string_view noteName{};
    double averageB{};
};

class PianoScale final {
public:
    static constexpr std::size_t keyCount = 88;
    static constexpr std::uint8_t firstMidiNote = 21;
    static constexpr std::uint8_t lastMidiNote = 108;

    [[nodiscard]] static std::span<const PianoScaleRecord, keyCount>
    estoniaParlour() noexcept;

    [[nodiscard]] static std::span<const InharmonicityReferenceRecord, keyCount>
    willeyAverageInharmonicity() noexcept;

    [[nodiscard]] static const PianoScaleRecord*
    findEstoniaByMidiNote(int midiNote) noexcept;

    [[nodiscard]] static const InharmonicityReferenceRecord*
    findWilleyByMidiNote(int midiNote) noexcept;
};

} // namespace physical_piano::calibration
