#pragma once

#include <cstdint>
#include <optional>

namespace physical_piano::calibration {
struct PianoScaleRecord;
}

namespace physical_piano::physics::string {

enum class StringConstruction : std::uint8_t {
    Unknown = 0,
    PlainSteel = 1,
    Wound = 2
};

struct StringPhysicalParameters final {
    int midiNote{};
    std::uint8_t stringIndexZeroBased{};
    std::uint8_t stringsPerCourse{};
    StringConstruction construction{StringConstruction::Unknown};

    double speakingLengthM{};
    double tensionN{};
    double linearDensityKgPerM{};
    std::optional<double> steelCoreDiameterM{};
    std::optional<double> firstWindingWireDiameterM{};
    std::optional<double> secondWindingWireDiameterM{};

    // These remain unset unless supplied by a source specific to this string.
    std::optional<double> youngModulusPa{};
    std::optional<double> effectiveBendingRigidityNm2{};
    std::optional<double> measuredInharmonicityB{};

    [[nodiscard]] static std::optional<StringPhysicalParameters>
    fromNominalCourseRecord(const calibration::PianoScaleRecord& record,
                            std::uint8_t stringIndexZeroBased) noexcept;

    [[nodiscard]] bool isValid() const noexcept;
    [[nodiscard]] bool hasEffectiveBendingRigidity() const noexcept;
};

} // namespace physical_piano::physics::string
