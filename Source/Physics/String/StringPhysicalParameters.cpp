#include "StringPhysicalParameters.h"

#include "../../Calibration/PianoScale.h"

#include <cmath>

namespace physical_piano::physics::string {
namespace {

[[nodiscard]] bool isPositiveFinite(double value) noexcept {
    return std::isfinite(value) && value > 0.0;
}

[[nodiscard]] bool isOptionalPositiveFinite(const std::optional<double>& value) noexcept {
    return !value.has_value() || isPositiveFinite(*value);
}

[[nodiscard]] bool isOptionalNonNegativeFinite(const std::optional<double>& value) noexcept {
    return !value.has_value() || (std::isfinite(*value) && *value >= 0.0);
}

} // namespace

std::optional<StringPhysicalParameters>
StringPhysicalParameters::fromNominalCourseRecord(
    const calibration::PianoScaleRecord& record,
    std::uint8_t stringIndexZeroBased) noexcept {
    if (record.stringsPerNote == 0U || stringIndexZeroBased >= record.stringsPerNote) {
        return std::nullopt;
    }

    StringPhysicalParameters result;
    result.midiNote = static_cast<int>(record.midiNote);
    result.stringIndexZeroBased = stringIndexZeroBased;
    result.stringsPerCourse = record.stringsPerNote;
    result.speakingLengthM = record.speakingLengthM;
    result.tensionN = record.tensionPerStringN;
    result.linearDensityKgPerM = record.linearDensityKgPerM;
    result.steelCoreDiameterM = record.steelCoreDiameterM;
    result.firstWindingWireDiameterM = record.firstWindingWireDiameterM;
    result.secondWindingWireDiameterM = record.secondWindingWireDiameterM;
    result.construction = record.firstWindingWireDiameterM.has_value()
        ? StringConstruction::Wound
        : StringConstruction::PlainSteel;

    if (!result.isValid()) {
        return std::nullopt;
    }
    return result;
}

bool StringPhysicalParameters::isValid() const noexcept {
    if (midiNote < 0 || midiNote > 127 || stringsPerCourse == 0U ||
        stringIndexZeroBased >= stringsPerCourse) {
        return false;
    }

    if (!isPositiveFinite(speakingLengthM) || !isPositiveFinite(tensionN) ||
        !isPositiveFinite(linearDensityKgPerM)) {
        return false;
    }

    if (!isOptionalPositiveFinite(steelCoreDiameterM) ||
        !isOptionalPositiveFinite(firstWindingWireDiameterM) ||
        !isOptionalPositiveFinite(secondWindingWireDiameterM) ||
        !isOptionalPositiveFinite(youngModulusPa) ||
        !isOptionalPositiveFinite(effectiveBendingRigidityNm2) ||
        !isOptionalNonNegativeFinite(measuredInharmonicityB)) {
        return false;
    }

    if (construction == StringConstruction::Wound && !firstWindingWireDiameterM.has_value()) {
        return false;
    }

    if (construction == StringConstruction::PlainSteel && firstWindingWireDiameterM.has_value()) {
        return false;
    }

    return true;
}

bool StringPhysicalParameters::hasEffectiveBendingRigidity() const noexcept {
    return effectiveBendingRigidityNm2.has_value() &&
           isPositiveFinite(*effectiveBendingRigidityNm2);
}

} // namespace physical_piano::physics::string
