#include "InharmonicityModel.h"

#include <cmath>

namespace physical_piano::physics::string {
namespace {

constexpr double pi = 3.141592653589793238462643383279502884;

[[nodiscard]] ScalarCalculation failure(InharmonicityError error) noexcept {
    return {0.0, error};
}

[[nodiscard]] ScalarCalculation success(double value) noexcept {
    if (!std::isfinite(value)) {
        return failure(InharmonicityError::NonFiniteInput);
    }
    return {value, InharmonicityError::None};
}

[[nodiscard]] bool positiveFinite(double value) noexcept {
    return std::isfinite(value) && value > 0.0;
}

[[nodiscard]] bool nonNegativeFinite(double value) noexcept {
    return std::isfinite(value) && value >= 0.0;
}

} // namespace

ScalarCalculation InharmonicityModel::calculateFlexuralFundamentalHz(
    double speakingLengthM,
    double tensionN,
    double linearDensityKgPerM) noexcept {
    if (!positiveFinite(speakingLengthM)) {
        return failure(std::isfinite(speakingLengthM)
            ? InharmonicityError::InvalidLength : InharmonicityError::NonFiniteInput);
    }
    if (!positiveFinite(tensionN)) {
        return failure(std::isfinite(tensionN)
            ? InharmonicityError::InvalidTension : InharmonicityError::NonFiniteInput);
    }
    if (!positiveFinite(linearDensityKgPerM)) {
        return failure(std::isfinite(linearDensityKgPerM)
            ? InharmonicityError::InvalidLinearDensity : InharmonicityError::NonFiniteInput);
    }

    const double frequency = (1.0 / (2.0 * speakingLengthM)) *
                             std::sqrt(tensionN / linearDensityKgPerM);
    return success(frequency);
}

ScalarCalculation InharmonicityModel::calculateSolidCircularBendingRigidityNm2(
    double youngModulusPa,
    double diameterM) noexcept {
    if (!positiveFinite(youngModulusPa)) {
        return failure(std::isfinite(youngModulusPa)
            ? InharmonicityError::InvalidYoungModulus : InharmonicityError::NonFiniteInput);
    }
    if (!positiveFinite(diameterM)) {
        return failure(std::isfinite(diameterM)
            ? InharmonicityError::InvalidDiameter : InharmonicityError::NonFiniteInput);
    }

    const double secondMomentOfArea = pi * diameterM * diameterM * diameterM * diameterM / 64.0;
    return success(youngModulusPa * secondMomentOfArea);
}

ScalarCalculation InharmonicityModel::calculateInharmonicityB(
    double effectiveBendingRigidityNm2,
    double tensionN,
    double speakingLengthM) noexcept {
    if (!positiveFinite(effectiveBendingRigidityNm2)) {
        return failure(std::isfinite(effectiveBendingRigidityNm2)
            ? InharmonicityError::InvalidBendingRigidity : InharmonicityError::NonFiniteInput);
    }
    if (!positiveFinite(tensionN)) {
        return failure(std::isfinite(tensionN)
            ? InharmonicityError::InvalidTension : InharmonicityError::NonFiniteInput);
    }
    if (!positiveFinite(speakingLengthM)) {
        return failure(std::isfinite(speakingLengthM)
            ? InharmonicityError::InvalidLength : InharmonicityError::NonFiniteInput);
    }

    const double b = (pi * pi * effectiveBendingRigidityNm2) /
                     (tensionN * speakingLengthM * speakingLengthM);
    return success(b);
}

ScalarCalculation InharmonicityModel::calculatePartialFrequencyFromFlexuralFundamentalHz(
    double flexuralFundamentalHz,
    double inharmonicityB,
    unsigned int partialNumber) noexcept {
    if (!positiveFinite(flexuralFundamentalHz)) {
        return failure(std::isfinite(flexuralFundamentalHz)
            ? InharmonicityError::InvalidFrequency : InharmonicityError::NonFiniteInput);
    }
    if (!nonNegativeFinite(inharmonicityB)) {
        return failure(std::isfinite(inharmonicityB)
            ? InharmonicityError::InvalidMeasuredRatio : InharmonicityError::NonFiniteInput);
    }
    if (partialNumber == 0U) {
        return failure(InharmonicityError::InvalidPartialNumber);
    }

    const double n = static_cast<double>(partialNumber);
    const double frequency = n * flexuralFundamentalHz * std::sqrt(1.0 + inharmonicityB * n * n);
    return success(frequency);
}

ScalarCalculation InharmonicityModel::calculatePartialFrequencyFromMeasuredFundamentalHz(
    double measuredFundamentalHz,
    double inharmonicityB,
    unsigned int partialNumber) noexcept {
    if (!positiveFinite(measuredFundamentalHz)) {
        return failure(std::isfinite(measuredFundamentalHz)
            ? InharmonicityError::InvalidFrequency : InharmonicityError::NonFiniteInput);
    }
    if (!nonNegativeFinite(inharmonicityB)) {
        return failure(std::isfinite(inharmonicityB)
            ? InharmonicityError::InvalidMeasuredRatio : InharmonicityError::NonFiniteInput);
    }
    if (partialNumber == 0U) {
        return failure(InharmonicityError::InvalidPartialNumber);
    }

    const double n = static_cast<double>(partialNumber);
    const double ratioSquared = (1.0 + inharmonicityB * n * n) / (1.0 + inharmonicityB);
    return success(n * measuredFundamentalHz * std::sqrt(ratioSquared));
}

ScalarCalculation InharmonicityModel::estimateInharmonicityBFromMeasuredPartials(
    double measuredFundamentalHz,
    double measuredPartialHz,
    unsigned int partialNumber) noexcept {
    if (!positiveFinite(measuredFundamentalHz) || !positiveFinite(measuredPartialHz)) {
        return failure((std::isfinite(measuredFundamentalHz) && std::isfinite(measuredPartialHz))
            ? InharmonicityError::InvalidFrequency : InharmonicityError::NonFiniteInput);
    }
    if (partialNumber <= 1U) {
        return failure(InharmonicityError::InvalidPartialNumber);
    }

    const double n = static_cast<double>(partialNumber);
    const double ratio = measuredPartialHz / (n * measuredFundamentalHz);
    const double ratioSquared = ratio * ratio;
    const double denominator = n * n - ratioSquared;

    if (!std::isfinite(ratioSquared) || ratio < 1.0 || ratio >= n || denominator <= 0.0) {
        return failure(InharmonicityError::InvalidMeasuredRatio);
    }

    const double b = (ratioSquared - 1.0) / denominator;
    if (!nonNegativeFinite(b)) {
        return failure(InharmonicityError::InvalidMeasuredRatio);
    }
    return success(b);
}

} // namespace physical_piano::physics::string
