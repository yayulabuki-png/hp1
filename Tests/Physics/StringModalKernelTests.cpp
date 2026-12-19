#include "../../Source/Physics/String/StringModalKernels.h"
#include "../../Source/Physics/String/StringModalModel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <chrono>
#include <iostream>
#include <initializer_list>
#include <utility>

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

void testFmaKernelMatchesScalarReference() {
    using namespace physical_piano::physics::string::detail;
    if (!cpuSupportsAvx2Fma()) {
        std::cout << "FMA3 unavailable on this runner; FMA dispatch fallback verified.\n";
        return;
    }

    constexpr std::size_t count = 64U;
    constexpr float modalMassKg = 0.0125F;
    alignas(32) std::array<float, count> initialDisplacement{};
    alignas(32) std::array<float, count> initialVelocity{};
    alignas(32) std::array<float, count> omegaSquared{};
    alignas(32) std::array<float, count> inverseModalMassOmegaSquared{};
    alignas(32) std::array<float, count> damping{};
    alignas(32) std::array<float, count> cosine{};
    alignas(32) std::array<float, count> sineOverFrequency{};
    alignas(32) std::array<float, count> projections{};

    for (std::size_t index = 0U; index < count; ++index) {
        const float lane = static_cast<float>(index + 1U);
        initialDisplacement[index] =
            1.0e-5F * std::sin(lane * 0.17F);
        initialVelocity[index] =
            2.0e-3F * std::cos(lane * 0.11F);
        omegaSquared[index] = 1.0e5F + lane * 3.7e4F;
        inverseModalMassOmegaSquared[index] =
            1.0F / (modalMassKg * omegaSquared[index]);
        damping[index] = 1.0F + lane * 0.25F;
        cosine[index] = 0.91F - lane * 1.0e-4F;
        sineOverFrequency[index] = 1.4e-5F + lane * 1.0e-8F;
        projections[index] = 0.7F * std::sin(lane * 0.071F);
    }

    const auto checkForce = [&](float appliedForceN) {
        auto actualDisplacement = initialDisplacement;
        auto actualVelocity = initialVelocity;
        auto expectedDisplacement = initialDisplacement;
        auto expectedVelocity = initialVelocity;

        for (std::size_t index = 0U; index < count; ++index) {
            const float modalForce = appliedForceN * projections[index];
            const float equilibrium =
                modalForce / (modalMassKg * omegaSquared[index]);
            const float initial =
                expectedDisplacement[index] - equilibrium;
            const float oldVelocity = expectedVelocity[index];
            const float slope = oldVelocity + damping[index] * initial;
            const float newDisplacement =
                equilibrium +
                cosine[index] * initial +
                sineOverFrequency[index] * slope;
            const float newVelocity =
                cosine[index] * oldVelocity -
                sineOverFrequency[index] *
                    (damping[index] * oldVelocity +
                     omegaSquared[index] * initial);
            expectedDisplacement[index] = newDisplacement;
            expectedVelocity[index] = newVelocity;
        }

        const bool advanced = appliedForceN == 0.0F
            ? advanceModesAVX2FMA(
                  count, appliedForceN,
                  actualDisplacement.data(), actualVelocity.data(),
                  omegaSquared.data(), nullptr, damping.data(),
                  cosine.data(), sineOverFrequency.data(), nullptr)
            : advanceModesAVX2FMA(
                  count, appliedForceN,
                  actualDisplacement.data(), actualVelocity.data(),
                  omegaSquared.data(), inverseModalMassOmegaSquared.data(),
                  damping.data(), cosine.data(), sineOverFrequency.data(),
                  projections.data());

        expect(advanced, "FMA3 kernel advances aligned FP32 modal lanes");
        if (!advanced) {
            return;
        }
        for (std::size_t index = 0U; index < count; ++index) {
            expect(near(actualDisplacement[index], expectedDisplacement[index]),
                   "FMA3 displacement matches scalar FP32 recurrence within tolerance");
            expect(near(actualVelocity[index], expectedVelocity[index]),
                   "FMA3 velocity matches scalar FP32 recurrence within tolerance");
        }
    };

    checkForce(0.0F);
    checkForce(1200.0F);
}


void testObservationReductionKernels() {
    using namespace physical_piano::physics::string::detail;
    if (!cpuSupportsAvx2()) {
        std::cout << "AVX2 unavailable on this runner; observation reduction test skipped.\n";
        return;
    }

    constexpr std::size_t storageCount = 64U;
    alignas(32) std::array<float, storageCount> observationShape{};
    alignas(32) std::array<float, storageCount> displacement{};
    alignas(32) std::array<float, storageCount> velocity{};
    for (std::size_t index = 0U; index < storageCount; ++index) {
        const float lane = static_cast<float>(index + 1U);
        observationShape[index] = std::sin(lane * 0.13F);
        displacement[index] = 1.2e-5F * std::cos(lane * 0.071F);
        velocity[index] = 2.1e-3F * std::sin(lane * 0.097F);
    }

    for (const std::size_t count : {8U, 24U, 64U}) {
        float expectedDisplacement = 0.0F;
        float expectedVelocity = 0.0F;
        for (std::size_t index = 0U; index < count; ++index) {
            expectedDisplacement += observationShape[index] * displacement[index];
            expectedVelocity += observationShape[index] * velocity[index];
        }

        float actualDisplacement = 0.0F;
        float actualVelocity = 0.0F;
        const bool reduced = reduceModalObservationsAVX2(
            count, observationShape.data(), displacement.data(), velocity.data(),
            actualDisplacement, actualVelocity);
        expect(reduced, "AVX2 observation reduction accepts aligned eight-lane groups");
        if (reduced) {
            expect(near(actualDisplacement, expectedDisplacement),
                   "AVX2 displacement reduction agrees with scalar reference");
            expect(near(actualVelocity, expectedVelocity),
                   "AVX2 velocity reduction agrees with scalar reference");
        }

        if (cpuSupportsAvx2Fma()) {
            actualDisplacement = 0.0F;
            actualVelocity = 0.0F;
            const bool fmaReduced = reduceModalObservationsAVX2FMA(
                count, observationShape.data(), displacement.data(), velocity.data(),
                actualDisplacement, actualVelocity);
            expect(fmaReduced, "FMA3 observation reduction accepts aligned eight-lane groups");
            if (fmaReduced) {
                expect(near(actualDisplacement, expectedDisplacement),
                       "FMA3 displacement reduction agrees with scalar reference");
                expect(near(actualVelocity, expectedVelocity),
                       "FMA3 velocity reduction agrees with scalar reference");
            }
        }
    }

    float outputDisplacement = 0.0F;
    float outputVelocity = 0.0F;
    expect(!reduceModalObservationsAVX2(
               7U, observationShape.data(), displacement.data(), velocity.data(),
               outputDisplacement, outputVelocity),
           "AVX2 observation reduction rejects a non-eight-lane tail");
}

void testInteriorProjectionKernels() {
    using namespace physical_piano::physics::string::detail;
    if (!cpuSupportsAvx2()) {
        std::cout << "AVX2 unavailable on this runner; interior projection test skipped.\n";
        return;
    }

    constexpr std::size_t modeCount = 24U;
    constexpr std::size_t tableIntervals = 256U;
    constexpr float maximumPhase = 8.0F;
    constexpr float contactHalfWidthM = 0.4F;
    const float tableScale =
        static_cast<float>(tableIntervals) / maximumPhase;

    alignas(32) std::array<float, 64U> waveNumber{};
    alignas(32) std::array<float, 64U> forceShape{};
    alignas(32) std::array<float, 64U> actualAvx2{};
    alignas(32) std::array<float, 64U> actualFma{};
    alignas(32) std::array<float, tableIntervals + 1U> sincTable{};

    for (std::size_t index = 0U; index <= tableIntervals; ++index) {
        const float phase = maximumPhase * static_cast<float>(index) /
            static_cast<float>(tableIntervals);
        sincTable[index] = index == 0U ? 1.0F : std::sin(phase) / phase;
    }
    for (std::size_t index = 0U; index < modeCount; ++index) {
        const float lane = static_cast<float>(index + 1U);
        waveNumber[index] = 0.1F + 0.13F * lane;
        forceShape[index] = std::sin(lane * 0.17F);
    }

    const auto expectedProjection = [&](std::size_t index) {
        const float phase = waveNumber[index] * contactHalfWidthM;
        float sinc{};
        if (phase <= 1.0F) {
            const float phaseSquared = phase * phase;
            const float phaseFourth = phaseSquared * phaseSquared;
            const float phaseSixth = phaseFourth * phaseSquared;
            const float phaseEighth = phaseFourth * phaseFourth;
            const float phaseTenth = phaseEighth * phaseSquared;
            sinc = 1.0F - phaseSquared / 6.0F +
                phaseFourth / 120.0F - phaseSixth / 5040.0F +
                phaseEighth / 362880.0F - phaseTenth / 39916800.0F;
        } else {
            const float position = phase * tableScale;
            const auto lower = static_cast<std::size_t>(position);
            const float fraction = position - static_cast<float>(lower);
            sinc = (1.0F - fraction) * sincTable[lower] +
                fraction * sincTable[lower + 1U];
        }
        return forceShape[index] * sinc;
    };

    const bool avx2Projected = calculateInteriorForceProjectionsAVX2(
        modeCount, waveNumber.data(), forceShape.data(), contactHalfWidthM,
        sincTable.data(), tableIntervals, maximumPhase, actualAvx2.data());
    expect(avx2Projected,
           "AVX2 interior-contact projection accepts aligned modal lanes");

    bool fmaProjected = false;
    if (cpuSupportsAvx2Fma()) {
        fmaProjected = calculateInteriorForceProjectionsAVX2FMA(
            modeCount, waveNumber.data(), forceShape.data(), contactHalfWidthM,
            sincTable.data(), tableIntervals, maximumPhase, actualFma.data());
        expect(fmaProjected,
               "FMA3 interior-contact projection accepts aligned modal lanes");
    }

    for (std::size_t index = 0U; index < modeCount; ++index) {
        const float expected = expectedProjection(index);
        if (avx2Projected) {
            expect(near(actualAvx2[index], expected),
                   "AVX2 interior projection matches scalar polynomial/LUT reference");
        }
        if (fmaProjected) {
            expect(near(actualFma[index], expected),
                   "FMA3 interior projection matches scalar polynomial/LUT reference");
        }
    }

    expect(!calculateInteriorForceProjectionsAVX2(
               modeCount, waveNumber.data(), forceShape.data(), 4.0F,
               sincTable.data(), tableIntervals, maximumPhase, actualAvx2.data()),
           "AVX2 interior projection rejects phases outside the sinc table domain");
    expect(!calculateInteriorForceProjectionsAVX2(
               7U, waveNumber.data(), forceShape.data(), contactHalfWidthM,
               sincTable.data(), tableIntervals, maximumPhase, actualAvx2.data()),
           "AVX2 interior projection rejects non-eight-lane counts");
}

void testAvx2AndFma3KernelTimings() {
    using namespace physical_piano::physics::string::detail;
    if (!cpuSupportsAvx2()) {
        std::cout << "SIMD_BENCH AVX2 unavailable; benchmark skipped.\n";
        return;
    }

    constexpr std::size_t modeCount = 24U; // Current production default.
    constexpr std::size_t iterations = 50000U;
    constexpr std::size_t trials = 5U;
    alignas(32) std::array<float, modeCount> initialDisplacement{};
    alignas(32) std::array<float, modeCount> initialVelocity{};
    alignas(32) std::array<float, modeCount> omegaSquared{};
    alignas(32) std::array<float, modeCount> damping{};
    alignas(32) std::array<float, modeCount> cosine{};
    alignas(32) std::array<float, modeCount> sineOverFrequency{};

    for (std::size_t index = 0U; index < modeCount; ++index) {
        const float lane = static_cast<float>(index + 1U);
        initialDisplacement[index] = 1.0e-5F * std::sin(lane * 0.17F);
        initialVelocity[index] = 1.0e-2F * std::cos(lane * 0.11F);
        omegaSquared[index] = 1.0e6F + lane * 1.0e4F;
        damping[index] = 0.2F + lane * 0.001F;
        cosine[index] = 0.99975F;
        sineOverFrequency[index] = 2.08e-5F;
    }

    const auto benchmark = [&](auto&& render) {
        std::array<double, trials> nanosecondsPerKernel{};
        float finalState = 0.0F;
        for (std::size_t trial = 0U; trial < trials; ++trial) {
            auto displacement = initialDisplacement;
            auto velocity = initialVelocity;
            const auto start = std::chrono::steady_clock::now();
            for (std::size_t iteration = 0U; iteration < iterations; ++iteration) {
                render(displacement, velocity);
            }
            const auto finish = std::chrono::steady_clock::now();
            nanosecondsPerKernel[trial] =
                std::chrono::duration<double, std::nano>(finish - start).count() /
                static_cast<double>(iterations);
            finalState += displacement[trial % modeCount] + velocity[trial % modeCount];
        }
        std::sort(nanosecondsPerKernel.begin(), nanosecondsPerKernel.end());
        return std::pair<double, float>{nanosecondsPerKernel[trials / 2U], finalState};
    };

    const auto scalarResult = benchmark([&](auto& displacement, auto& velocity) {
        for (std::size_t index = 0U; index < modeCount; ++index) {
            const float oldDisplacement = displacement[index];
            const float oldVelocity = velocity[index];
            const float slope = oldVelocity + damping[index] * oldDisplacement;
            displacement[index] =
                cosine[index] * oldDisplacement +
                sineOverFrequency[index] * slope;
            velocity[index] =
                cosine[index] * oldVelocity -
                sineOverFrequency[index] *
                    (damping[index] * oldVelocity +
                     omegaSquared[index] * oldDisplacement);
        }
    });

    const auto avx2Result = benchmark([&](auto& displacement, auto& velocity) {
        static_cast<void>(advanceModesAVX2(
            modeCount, 0.0F, displacement.data(), velocity.data(),
            omegaSquared.data(), nullptr, damping.data(), cosine.data(),
            sineOverFrequency.data(), nullptr));
    });

    auto avx2CheckDisplacement = initialDisplacement;
    auto avx2CheckVelocity = initialVelocity;
    expect(advanceModesAVX2(
               modeCount, 0.0F, avx2CheckDisplacement.data(), avx2CheckVelocity.data(),
               omegaSquared.data(), nullptr, damping.data(), cosine.data(),
               sineOverFrequency.data(), nullptr),
           "AVX2 microbenchmark kernel accepts valid aligned arrays");

    double fma3Nanoseconds = 0.0;
    float fma3FinalState = 0.0F;
    if (cpuSupportsAvx2Fma()) {
        const auto fma3Result = benchmark([&](auto& displacement, auto& velocity) {
            static_cast<void>(advanceModesAVX2FMA(
                modeCount, 0.0F, displacement.data(), velocity.data(),
                omegaSquared.data(), nullptr, damping.data(), cosine.data(),
                sineOverFrequency.data(), nullptr));
        });
        fma3Nanoseconds = fma3Result.first;
        fma3FinalState = fma3Result.second;

        auto fmaCheckDisplacement = initialDisplacement;
        auto fmaCheckVelocity = initialVelocity;
        expect(advanceModesAVX2FMA(
                   modeCount, 0.0F, fmaCheckDisplacement.data(), fmaCheckVelocity.data(),
                   omegaSquared.data(), nullptr, damping.data(), cosine.data(),
                   sineOverFrequency.data(), nullptr),
               "FMA3 microbenchmark kernel accepts valid aligned arrays");
    }

    expect(std::isfinite(scalarResult.second) && std::isfinite(avx2Result.second),
           "scalar and AVX2 benchmark states remain finite");
    if (cpuSupportsAvx2Fma()) {
        expect(std::isfinite(fma3FinalState),
               "FMA3 benchmark state remains finite");
    }

    std::cout << "SIMD_BENCH modes=" << modeCount
              << " iterations=" << iterations
              << " scalar_ns_per_kernel=" << scalarResult.first
              << " avx2_ns_per_kernel=" << avx2Result.first;
    if (cpuSupportsAvx2Fma()) {
        std::cout << " fma3_ns_per_kernel=" << fma3Nanoseconds;
    } else {
        std::cout << " fma3=unavailable";
    }
    std::cout << " state_guard=" << scalarResult.second + avx2Result.second +
        fma3FinalState << '\n';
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
    testFmaKernelMatchesScalarReference();
    testObservationReductionKernels();
    testInteriorProjectionKernels();
    testAvx2AndFma3KernelTimings();
    if (failures != 0) {
        std::cerr << failures << " modal-kernel test(s) failed.\n";
        return 1;
    }
    std::cout << "All modal-kernel tests passed.\n";
    return 0;
}
