#pragma once

namespace physical_piano::physics::string {

enum class PianoStringLossError {
    None = 0,
    InvalidFundamentalFrequency,
    InvalidCoefficient
};

struct PianoStringLossCoefficients final {
    double sigma0PerSecond{};
    double sigma1M2PerSecond{};

    [[nodiscard]] bool isFinite() const noexcept;
};

struct PianoStringLossResult final {
    PianoStringLossCoefficients coefficients{};
    PianoStringLossError error{PianoStringLossError::None};

    [[nodiscard]] explicit operator bool() const noexcept {
        return error == PianoStringLossError::None;
    }
};

class PianoStringLoss final {
public:
    PianoStringLoss() = delete;

    // Bensa et al. (2003), JASA 114(2), Eqs. 37a-37b:
    // b1 = 4.4e-3 * f0 - 4.0e-2 [s^-1]
    // b2 = 1.0e-6 * f0 + 1.0e-5 [m^2/s]
    // These map to sigma(k) = sigma0 + sigma1*k^2.
    // This is a transferred grand-piano prior; wrapped bass strings differ.
    [[nodiscard]] static PianoStringLossResult fromFundamentalHz(
        double fundamentalFrequencyHz) noexcept;
};

} // namespace physical_piano::physics::string
