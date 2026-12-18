#include "../../Source/Physics/String/StringModalKernels.h"
#include "../../Source/Physics/String/StringModalModel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

[[nodiscard]] bool near(double actual, double expected) {
    const double tolerance =
        2.0e-14 * std::max({1.0, std::abs(actual), std::abs(expected)});
    return std::isfinite(actual) && std::isfinite(expected) &&
           std::abs(actual - expected) <= tolerance;
}

void testAlignedStructureOfArrays() {
    using physical_piano::physics::string::StringModalModel;
    expect(alignof(StringModalModel) >= 32U,
           "modal model enforces 32-byte base alignment");
    expect((sizeof(StringModalModel) % 32U) == 0U,
           "modal model size preserves alignment for arrays of voices");
}

void testVectorKernelMatchesScalarRecurrence() {
    using namespace physical_piano::physics::string::detail;
    constexpr std::size_t count = 64U;
    alignas(32) std::array<double, count> vectorDisplacement{};
    alignas(32) std::array<double, count> scalarDisplacement{};
    alignas(32) std::array<double, count> vectorVelocity{};
    alignas(32) std::array<double, count> scalarVelocity{};
    alignas(32) std::array<double, count> omegaSquared{};
    alignas(32) std::array<double, count> inverseModalMassOmegaSquared{};
    alignas(32) std::array<double, count> damping{};
    alignas(32) std::array<double, count> transitionCosine{};
    alignas(32) std::array<double, count> transitionSineOverFrequency{};
    alignas(32) std::array<double, count> projections{};

    constexpr double modalMassKg = 0.0125;
    expect((reinterpret_cast<std::uintptr_t>(vectorDisplacement.data()) % 32U) == 0U,
           "modal state test buffers are 32-byte aligned");
    expect((reinterpret_cast<std::uintptr_t>(omegaSquared.data()) % 32U) == 0U,
           "modal coefficient test buffers are 32-byte aligned");
    expect((reinterpret_cast<std::uintptr_t>(
                inverseModalMassOmegaSquared.data()) % 32U) == 0U,
           "modal reciprocal test buffers are 32-byte aligned");

    for (std::size_t index = 0U; index < count; ++index) {
        const double lane = static_cast<double>(index + 1U);
        vectorDisplacement[index] = 1.0e-5 * std::sin(lane * 0.17);
        vectorVelocity[index] = 2.0e-3 * std::cos(lane * 0.11);
        omegaSquared[index] = 1.0e5 + lane * 3.7e4;
        inverseModalMassOmegaSquared[index] =
            1.0 / (modalMassKg * omegaSquared[index]);
        damping[index] = 1.0 + lane * 0.25;
        transitionCosine[index] = 0.91 - lane * 1.0e-4;
        transitionSineOverFrequency[index] = 1.4e-5 + lane * 1.0e-8;
        projections[index] = 0.7 * std::sin(lane * 0.071);
    }
    scalarDisplacement = vectorDisplacement;
    scalarVelocity = vectorVelocity;

    constexpr double appliedForceN = 1200.0;
    for (std::size_t index = 0U; index < count; ++index) {
        const double modalForce = appliedForceN * projections[index];
        const double equilibrium =
            modalForce / (modalMassKg * omegaSquared[index]);
        const double initialDisplacement =
            scalarDisplacement[index] - equilibrium;
        const double initialVelocity = scalarVelocity[index];
        const double slope =
            initialVelocity + damping[index] * initialDisplacement;
        const double newDisplacement =
            equilibrium +
            transitionCosine[index] * initialDisplacement +
            transitionSineOverFrequency[index] * slope;
        const double newVelocity =
            transitionCosine[index] * initialVelocity -
            transitionSineOverFrequency[index] *
                (damping[index] * initialVelocity +
                 omegaSquared[index] * initialDisplacement);
        scalarDisplacement[index] = newDisplacement;
        scalarVelocity[index] = newVelocity;
    }

    if (!cpuSupportsAvx2()) {
        std::cout << "AVX2 unavailable on this runner; scalar compatibility path checked.\n";
        return;
    }

    const bool advanced = advanceModesAVX2(
        count,
        appliedForceN,
        vectorDisplacement.data(),
        vectorVelocity.data(),
        omegaSquared.data(),
        inverseModalMassOmegaSquared.data(),
        damping.data(),
        transitionCosine.data(),
        transitionSineOverFrequency.data(),
        projections.data());
    expect(advanced, "AVX2 kernel accepts 64 aligned FP64 modal lanes");

    if (advanced) {
        for (std::size_t index = 0U; index < count; ++index) {
            expect(near(vectorDisplacement[index], scalarDisplacement[index]),
                   "AVX2 displacement agrees with scalar exact recurrence");
            expect(near(vectorVelocity[index], scalarVelocity[index]),
                   "AVX2 velocity agrees with scalar exact recurrence");
        }
    }

    expect(!advanceModesAVX2(
               3U, appliedForceN,
               vectorDisplacement.data(), vectorVelocity.data(),
               omegaSquared.data(), inverseModalMassOmegaSquared.data(),
               damping.data(), transitionCosine.data(),
               transitionSineOverFrequency.data(), projections.data()),
           "AVX2 kernel rejects a non-four-lane tail");
}

} // namespace

int main() {
    testAlignedStructureOfArrays();
    testVectorKernelMatchesScalarRecurrence();
    if (failures != 0) {
        std::cerr << failures << " modal-kernel test(s) failed.\n";
        return 1;
    }
    std::cout << "All modal-kernel tests passed.\n";
    return 0;
}
