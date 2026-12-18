#include "PianoStringLoss.h"

#include <cmath>

namespace physical_piano::physics::string {

bool PianoStringLossCoefficients::isFinite() const noexcept {
    return std::isfinite(sigma0PerSecond) &&
           sigma0PerSecond >= 0.0 &&
           std::isfinite(sigma1M2PerSecond) &&
           sigma1M2PerSecond > 0.0;
}

PianoStringLossResult PianoStringLoss::fromFundamentalHz(
    double fundamentalFrequencyHz) noexcept {
    if (!std::isfinite(fundamentalFrequencyHz) ||
        fundamentalFrequencyHz <= 0.0) {
        return {{}, PianoStringLossError::InvalidFundamentalFrequency};
    }

    const double sigma0 =
        4.4e-3 * fundamentalFrequencyHz - 4.0e-2;
    const double sigma1 =
        1.0e-6 * fundamentalFrequencyHz + 1.0e-5;

    if (!std::isfinite(sigma0) ||
        !std::isfinite(sigma1) ||
        sigma0 < 0.0 ||
        sigma1 <= 0.0) {
        return {{}, PianoStringLossError::InvalidCoefficient};
    }

    const PianoStringLossCoefficients coefficients{sigma0, sigma1};
    if (!coefficients.isFinite()) {
        return {{}, PianoStringLossError::InvalidCoefficient};
    }

    return {coefficients, PianoStringLossError::None};
}

} // namespace physical_piano::physics::string
