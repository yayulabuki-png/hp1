#include "../../Source/Calibration/PianoScale.h"
#include "../../Source/Physics/String/InharmonicityModel.h"
#include "../../Source/Physics/String/PianoStringLoss.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void expectNear(double actual, double expected, double tolerance,
                const char* message) {
    expect(std::isfinite(actual) &&
               std::abs(actual - expected) <= tolerance,
           message);
}

void testBensaEmpiricalFormulaAndTableAnchors() {
    using physical_piano::physics::string::PianoStringLoss;

    struct Anchor final {
        double frequencyHz;
        double tableSigma0;
        double tableSigma1;
        double sigma0Tolerance;
        double sigma1Tolerance;
    };

    constexpr std::array<Anchor, 3U> anchors{{
        {65.4, 0.25, 7.5e-5, 0.0023, 5.0e-7},
        {261.6, 1.10, 2.7e-4, 0.012, 2.0e-6},
        {2093.0, 9.17, 2.1e-3, 0.005, 4.0e-6}
    }};

    for (const auto& anchor : anchors) {
        const auto result =
            PianoStringLoss::fromFundamentalHz(anchor.frequencyHz);
        expect(static_cast<bool>(result),
               "Bensa loss profile accepts a valid piano fundamental");
        if (!result) {
            continue;
        }

        const double expectedSigma0 =
            4.4e-3 * anchor.frequencyHz - 4.0e-2;
        const double expectedSigma1 =
            1.0e-6 * anchor.frequencyHz + 1.0e-5;
        expectNear(result.coefficients.sigma0PerSecond,
                   expectedSigma0, 1.0e-14,
                   "sigma0 follows the exact Bensa linear fit");
        expectNear(result.coefficients.sigma1M2PerSecond,
                   expectedSigma1, 1.0e-16,
                   "sigma1 follows the exact Bensa linear fit");
        expectNear(result.coefficients.sigma0PerSecond,
                   anchor.tableSigma0, anchor.sigma0Tolerance,
                   "Bensa sigma0 fit agrees with the rounded Table I anchor");
        expectNear(result.coefficients.sigma1M2PerSecond,
                   anchor.tableSigma1, anchor.sigma1Tolerance,
                   "Bensa sigma1 fit agrees with the rounded Table I anchor");
    }
}

void testInvalidFrequenciesAreRejected() {
    using physical_piano::physics::string::PianoStringLoss;
    using physical_piano::physics::string::PianoStringLossError;

    expect(PianoStringLoss::fromFundamentalHz(0.0).error ==
               PianoStringLossError::InvalidFundamentalFrequency,
           "zero fundamental frequency is rejected");
    expect(PianoStringLoss::fromFundamentalHz(-1.0).error ==
               PianoStringLossError::InvalidFundamentalFrequency,
           "negative fundamental frequency is rejected");
    expect(PianoStringLoss::fromFundamentalHz(
               std::numeric_limits<double>::quiet_NaN()).error ==
               PianoStringLossError::InvalidFundamentalFrequency,
           "NaN fundamental frequency is rejected");
    expect(PianoStringLoss::fromFundamentalHz(
               std::numeric_limits<double>::infinity()).error ==
               PianoStringLossError::InvalidFundamentalFrequency,
           "infinite fundamental frequency is rejected");
    expect(PianoStringLoss::fromFundamentalHz(1.0).error ==
               PianoStringLossError::InvalidCoefficient,
           "frequency outside the positive sigma0 fit domain is rejected");
}

void testAllEightyEightNominalKeysHaveMonotoneLossCoefficients() {
    using physical_piano::calibration::PianoScale;
    using physical_piano::physics::string::InharmonicityModel;
    using physical_piano::physics::string::PianoStringLoss;

    const auto scale = PianoScale::estoniaParlour();
    const auto inharmonicity = PianoScale::willeyAverageInharmonicity();
    expect(scale.size() == PianoScale::keyCount &&
               inharmonicity.size() == PianoScale::keyCount,
           "both independent 88-key reference profiles contain every key");

    double previousFrequencyHz = 0.0;
    double previousSigma0 = 0.0;
    double previousSigma1 = 0.0;

    for (const auto& key : scale) {
        const auto* measuredB = PianoScale::findWilleyByMidiNote(key.midiNote);
        expect(measuredB != nullptr,
               "separate Willey average-B value exists for each scale key");
        if (measuredB == nullptr) {
            continue;
        }

        const auto flexuralFundamental =
            InharmonicityModel::calculateFlexuralFundamentalHz(
                key.speakingLengthM,
                key.tensionPerStringN,
                key.linearDensityKgPerM);
        expect(static_cast<bool>(flexuralFundamental),
               "each scale row yields an ideal flexible-string fundamental");
        if (!flexuralFundamental) {
            continue;
        }

        const auto fundamental =
            InharmonicityModel::calculatePartialFrequencyFromFlexuralFundamentalHz(
                flexuralFundamental.value, measuredB->averageB, 1U);
        expect(static_cast<bool>(fundamental),
               "the separate average-B value yields a stiff-string first partial");
        if (!fundamental) {
            continue;
        }

        const auto loss = PianoStringLoss::fromFundamentalHz(fundamental.value);
        expect(static_cast<bool>(loss),
               "all 88 nominal notes receive valid Bensa loss coefficients");
        if (!loss) {
            continue;
        }

        expect(fundamental.value > previousFrequencyHz,
               "stiff-string first-mode frequency increases across the 88-key scale");
        expect(loss.coefficients.sigma0PerSecond > previousSigma0,
               "sigma0 increases across the 88-key scale");
        expect(loss.coefficients.sigma1M2PerSecond > previousSigma1,
               "sigma1 increases across the 88-key scale");
        expect(loss.coefficients.isFinite(),
               "every key loss-coefficient pair is finite and nonnegative");

        previousFrequencyHz = fundamental.value;
        previousSigma0 = loss.coefficients.sigma0PerSecond;
        previousSigma1 = loss.coefficients.sigma1M2PerSecond;
    }
}

void testModalLossIncreasesWithPartialWaveNumber() {
    using physical_piano::physics::string::PianoStringLoss;

    const auto loss = PianoStringLoss::fromFundamentalHz(440.0);
    expect(static_cast<bool>(loss),
           "A4 loss coefficients are available");
    if (!loss) {
        return;
    }

    const auto sigma = [&loss](double waveNumber) {
        return loss.coefficients.sigma0PerSecond +
               loss.coefficients.sigma1M2PerSecond *
                   waveNumber * waveNumber;
    };

    constexpr double twoPi = 6.28318530717958647692;
    const double sigma1 = sigma(twoPi);
    const double sigma2 = sigma(2.0 * twoPi);
    const double sigma3 = sigma(3.0 * twoPi);
    expect(sigma1 > loss.coefficients.sigma0PerSecond,
           "nonzero wave number adds frequency-dependent loss");
    expect(sigma2 > sigma1 && sigma3 > sigma2,
           "higher partial wave numbers receive stronger modal damping");
}

} // namespace

int main() {
    testBensaEmpiricalFormulaAndTableAnchors();
    testInvalidFrequenciesAreRejected();
    testAllEightyEightNominalKeysHaveMonotoneLossCoefficients();
    testModalLossIncreasesWithPartialWaveNumber();

    if (failures != 0) {
        std::cerr << failures << " piano string loss test(s) failed.\n";
        return 1;
    }

    std::cout << "All piano string loss tests passed.\n";
    return 0;
}
