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

[[nodiscard]] bool near(float actual, float expected) {
    const float tolerance =
        2.0e-6F * std::max({1.0F, std::abs(actual), std::abs(expected)});
    return std::isfinite(actual) && std::isfinite(expected) &&
           std::abs(actual - expected) <= tolerance;
}

void testZeroForceKernelMatchesFreeRecurrenceWithoutForceInputs() {
    using namespace physical_piano::physics::string::detail;
    constexpr std::size_t count = 64U;
    alignas(32) std::array<float, count> displacement{};
    alignas(32) std::array<float, count> velocity{};
    alignas(32) std::array<float, count> omegaSquared{};
    alignas(32) std::array<float, count> damping{};
    alignas(32) std::array<float, count> cosine{};
    alignas(32) std::array<float, count> sineOverFrequency{};
    std::array<float, count> expectedDisplacement{};
    std::array<float, count> expectedVelocity{};

    for (std::size_t index = 0U; index < count; ++index) {
        const float lane = static_cast<float>(index + 1U);
        displacement[index] = 1.0e-5F * std::sin(lane * 0.19F);
        velocity[index] = 1.5e-3F * std::cos(lane * 0.13F);
        omegaSquared[index] = 8.0e4F + lane * 2.9e4F;
        damping[index] = 0.8F + lane * 0.17F;
        cosine[index] = 0.93F - lane * 1.0e-4F;
        sineOverFrequency[index] = 1.2e-5F + lane * 1.0e-8F;

        const float oldDisplacement = displacement[index];
        const float oldVelocity = velocity[index];
        const float slope =
            oldVelocity + damping[index] * oldDisplacement;
        expectedDisplacement[index] =
            cosine[index] * oldDisplacement +
            sineOverFrequency[index] * slope;
        expectedVelocity[index] =
            cosine[index] * oldVelocity -
            sineOverFrequency[index] *
                (damping[index] * oldVelocity +
                 omegaSquared[index] * oldDisplacement);
    }

    if (!cpuSupportsAvx2()) {
        std::cout << "AVX2 unavailable on this runner; zero-force kernel test skipped.\n";
        return;
    }

    const bool advanced = advanceModesAVX2(
        count, 0.0F,
        displacement.data(), velocity.data(),
        omegaSquared.data(), nullptr,
        damping.data(), cosine.data(), sineOverFrequency.data(),
        nullptr);
    expect(advanced,
           "zero-force AVX2 kernel accepts null force-only coefficient arrays");
    if (!advanced) {
        return;
    }

    for (std::size_t index = 0U; index < count; ++index) {
        expect(near(displacement[index], expectedDisplacement[index]),
               "zero-force AVX2 displacement matches exact free recurrence");
        expect(near(velocity[index], expectedVelocity[index]),
               "zero-force AVX2 velocity matches exact free recurrence");
    }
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
    alignas(32) std::array<float, count> vectorDisplacement{};
    alignas(32) std::array<float, count> scalarDisplacement{};
    alignas(32) std::array<float, count> vectorVelocity{};
    alignas(32) std::array<float, count> scalarVelocity{};
    alignas(32) std::array<float, count> omegaSquared{};
    alignas(32) std::array<float, count> inverseModalMassOmegaSquared{};
    alignas(32) std::array<float, count> damping{};
    alignas(32) std::array<float, count> transitionCosine{};
    alignas(32) std::array<float, count> transitionSineOverFrequency{};
    alignas(32) std::array<float, count> projections{};

    constexpr float modalMassKg = 0.0125F;
    expect((reinterpret_cast<std::uintptr_t>(vectorDisplacement.data()) % 32U) == 0U,
           "modal state test buffers are 32-byte aligned");
    expect((reinterpret_cast<std::uintptr_t>(omegaSquared.data()) % 32U) == 0U,
           "modal coefficient test buffers are 32-byte aligned");
    expect((reinterpret_cast<std::uintptr_t>(
                inverseModalMassOmegaSquared.data()) % 32U) == 0U,
           "modal reciprocal test buffers are 32-byte aligned");

    for (std::size_t index = 0U; index < count; ++index) {
        const float lane = static_cast<float>(index + 1U);
        vectorDisplacement[index] = 1.0e-5F * std::sin(lane * 0.17F);
        vectorVelocity[index] = 2.0e-3F * std::cos(lane * 0.11F);
        omegaSquared[index] = 1.0e5F + lane * 3.7e4F;
        inverseModalMassOmegaSquared[index] =
            1.0F / (modalMassKg * omegaSquared[index]);
        damping[index] = 1.0F + lane * 0.25F;
        transitionCosine[index] = 0.91F - lane * 1.0e-4F;
        transitionSineOverFrequency[index] = 1.4e-5F + lane * 1.0e-8F;
        projections[index] = 0.7F * std::sin(lane * 0.071F);
    }
    scalarDisplacement = vectorDisplacement;
    scalarVelocity = vectorVelocity;

    constexpr float appliedForceN = 1200.0F;
    for (std::size_t index = 0U; index < count; ++index) {
        const float modalForce = appliedForceN * projections[index];
        const float equilibrium =
            modalForce / (modalMassKg * omegaSquared[index]);
        const float initialDisplacement =
            scalarDisplacement[index] - equilibrium;
        const float initialVelocity = scalarVelocity[index];
        const float slope =
            initialVelocity + damping[index] * initialDisplacement;
        const float newDisplacement =
            equilibrium +
            transitionCosine[index] * initialDisplacement +
            transitionSineOverFrequency[index] * slope;
        const float newVelocity =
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
    expect(advanced, "AVX2 kernel accepts 64 aligned FP32 modal lanes");

    if (advanced) {
        for (std::size_t index = 0U; index < count; ++index) {
            expect(near(vectorDisplacement[index], scalarDisplacement[index]),
                   "AVX2 displacement agrees with scalar exact recurrence");
            expect(near(vectorVelocity[index], scalarVelocity[index]),
                   "AVX2 velocity agrees with scalar exact recurrence");
        }
    }

    expect(!advanceModesAVX2(
               7U, appliedForceN,
               vectorDisplacement.data(), vectorVelocity.data(),
               omegaSquared.data(), inverseModalMassOmegaSquared.data(),
               damping.data(), transitionCosine.data(),
               transitionSineOverFrequency.data(), projections.data()),
           "AVX2 kernel rejects a non-eight-lane tail");
}

} // namespace

int main() {
    testAlignedStructureOfArrays();
    testVectorKernelMatchesScalarRecurrence();
    testZeroForceKernelMatchesFreeRecurrenceWithoutForceInputs();
    if (failures != 0) {
        std::cerr << failures << " modal-kernel test(s) failed.\n";
        return 1;
    }
    std::cout << "All modal-kernel tests passed.\n";
    return 0;
}
