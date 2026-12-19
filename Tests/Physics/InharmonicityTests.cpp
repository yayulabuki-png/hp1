#include "../../Source/Physics/String/InharmonicityModel.h"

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

void expectNear(double actual, double expected, double tolerance, const char* message) {
    expect(std::isfinite(actual) && std::abs(actual - expected) <= tolerance, message);
}

void testFlexuralFundamental() {
    const auto result = physical_piano::physics::string::InharmonicityModel::
        calculateFlexuralFundamentalHz(1.0, 100.0, 0.01);
    expect(static_cast<bool>(result), "ideal flexible-string fundamental calculation succeeds");
    expectNear(result.value, 50.0, 1.0e-12, "ideal flexible-string fundamental has expected value");
}

void testCircularWireRigidityAndB() {
    using Model = physical_piano::physics::string::InharmonicityModel;
    constexpr double youngModulusPa = 2.0e11;
    constexpr double diameterM = 1.0e-3;
    constexpr double tensionN = 1000.0;
    constexpr double lengthM = 1.0;

    const auto rigidity = Model::calculateSolidCircularBendingRigidityNm2(
        youngModulusPa, diameterM);
    expect(static_cast<bool>(rigidity), "solid circular wire rigidity calculation succeeds");
    expectNear(rigidity.value, youngModulusPa * 3.14159265358979323846 *
        std::pow(diameterM, 4.0) / 64.0, 1.0e-14,
        "solid circular wire rigidity matches E*pi*d^4/64");

    const auto b = Model::calculateInharmonicityB(rigidity.value, tensionN, lengthM);
    expect(static_cast<bool>(b), "inharmonicity coefficient calculation succeeds");
    expect(b.value > 0.0, "positive bending rigidity produces positive B");
}

void testHarmonicAndStiffPartialFrequencies() {
    using Model = physical_piano::physics::string::InharmonicityModel;
    const auto harmonic = Model::calculatePartialFrequencyFromFlexuralFundamentalHz(100.0, 0.0, 4U);
    expect(static_cast<bool>(harmonic), "harmonic partial calculation succeeds");
    expectNear(harmonic.value, 400.0, 1.0e-12, "B=0 produces exact integer partials");

    const auto stiff = Model::calculatePartialFrequencyFromFlexuralFundamentalHz(100.0, 0.001, 4U);
    expect(static_cast<bool>(stiff), "stiff-string partial calculation succeeds");
    expect(stiff.value > 400.0, "positive stiffness raises upper partial frequencies");

    const auto normalized = Model::calculatePartialFrequencyFromMeasuredFundamentalHz(100.0, 0.001, 4U);
    expect(static_cast<bool>(normalized), "measured-fundamental partial calculation succeeds");
    expect(normalized.value > 400.0, "normalized stiff-string partial exceeds harmonic frequency");
}

void testEstimateBFromMeasuredPartials() {
    using Model = physical_piano::physics::string::InharmonicityModel;
    constexpr double fundamentalHz = 110.0;
    constexpr double knownB = 0.0025;
    constexpr unsigned int partial = 6U;

    const auto partialFrequency = Model::calculatePartialFrequencyFromMeasuredFundamentalHz(
        fundamentalHz, knownB, partial);
    expect(static_cast<bool>(partialFrequency), "reference partial frequency is calculated");
    const auto estimatedB = Model::estimateInharmonicityBFromMeasuredPartials(
        fundamentalHz, partialFrequency.value, partial);
    expect(static_cast<bool>(estimatedB), "B can be estimated from two measured partials");
    expectNear(estimatedB.value, knownB, 1.0e-12,
               "partial-frequency inversion recovers original B");

    const auto harmonicB = Model::estimateInharmonicityBFromMeasuredPartials(100.0, 200.0, 2U);
    expect(static_cast<bool>(harmonicB), "perfectly harmonic measured partial is accepted");
    if (harmonicB) {
        expectNear(harmonicB.value, 0.0, 1.0e-12,
                   "perfectly harmonic measured partial gives B=0");
    }
}

void testInvalidAndNonFiniteInputs() {
    using Model = physical_piano::physics::string::InharmonicityModel;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();

    expect(!Model::calculateFlexuralFundamentalHz(0.0, 100.0, 0.01),
           "zero string length is rejected");
    expect(!Model::calculateInharmonicityB(1.0, -1.0, 1.0),
           "negative tension is rejected");
    expect(!Model::calculatePartialFrequencyFromFlexuralFundamentalHz(100.0, 0.001, 0U),
           "zero partial number is rejected");
    expect(!Model::calculateSolidCircularBendingRigidityNm2(nan, 0.001),
           "NaN Young modulus is rejected");
    expect(!Model::calculateFlexuralFundamentalHz(1.0, infinity, 0.01),
           "infinite tension is rejected");
    expect(!Model::estimateInharmonicityBFromMeasuredPartials(100.0, 600.0, 2U),
           "impossible measured partial ratio is rejected");
}

} // namespace

int main() {
    testFlexuralFundamental();
    testCircularWireRigidityAndB();
    testHarmonicAndStiffPartialFrequencies();
    testEstimateBFromMeasuredPartials();
    testInvalidAndNonFiniteInputs();

    if (failures != 0) {
        std::cerr << failures << " inharmonicity test(s) failed.\n";
        return 1;
    }

    std::cout << "All inharmonicity tests passed.\n";
    return 0;
}
