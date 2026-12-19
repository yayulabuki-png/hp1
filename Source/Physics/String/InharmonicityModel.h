#pragma once

namespace physical_piano::physics::string {

enum class InharmonicityError {
    None = 0,
    InvalidLength,
    InvalidTension,
    InvalidLinearDensity,
    InvalidBendingRigidity,
    InvalidYoungModulus,
    InvalidDiameter,
    InvalidFrequency,
    InvalidPartialNumber,
    InvalidMeasuredRatio,
    NonFiniteInput
};

struct ScalarCalculation final {
    double value{};
    InharmonicityError error{InharmonicityError::None};

    [[nodiscard]] explicit operator bool() const noexcept {
        return error == InharmonicityError::None;
    }
};

class InharmonicityModel final {
public:
    // Ideal flexible-string fundamental: f = (1 / 2L) * sqrt(T / mu).
    [[nodiscard]] static ScalarCalculation
    calculateFlexuralFundamentalHz(double speakingLengthM,
                                   double tensionN,
                                   double linearDensityKgPerM) noexcept;

    // Euler-Bernoulli rigidity for a homogeneous, solid, circular section only.
    // Do not apply this formula to a composite wound piano string.
    [[nodiscard]] static ScalarCalculation
    calculateSolidCircularBendingRigidityNm2(double youngModulusPa,
                                               double diameterM) noexcept;

    // B = pi^2 * EI / (T * L^2), for the simply-supported stiff-string model.
    [[nodiscard]] static ScalarCalculation
    calculateInharmonicityB(double effectiveBendingRigidityNm2,
                            double tensionN,
                            double speakingLengthM) noexcept;

    // f_n = n * f_flex * sqrt(1 + B*n^2).
    [[nodiscard]] static ScalarCalculation
    calculatePartialFrequencyFromFlexuralFundamentalHz(double flexuralFundamentalHz,
                                                       double inharmonicityB,
                                                       unsigned int partialNumber) noexcept;

    // f_n = n*f_1*sqrt((1 + B*n^2)/(1 + B)); f_1 is the actual first-mode frequency.
    [[nodiscard]] static ScalarCalculation
    calculatePartialFrequencyFromMeasuredFundamentalHz(double measuredFundamentalHz,
                                                       double inharmonicityB,
                                                       unsigned int partialNumber) noexcept;

    // Inverts the measured-partial relation for n > 1.
    [[nodiscard]] static ScalarCalculation
    estimateInharmonicityBFromMeasuredPartials(double measuredFundamentalHz,
                                               double measuredPartialHz,
                                               unsigned int partialNumber) noexcept;
};

} // namespace physical_piano::physics::string
