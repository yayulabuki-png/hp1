#pragma once

#include <cstddef>

namespace physical_piano::physics::string::detail {

// CPU detection is performed from prepare(), never from the audio callback.
[[nodiscard]] bool cpuSupportsAvx2() noexcept;
[[nodiscard]] bool cpuSupportsAvx2Fma() noexcept;

// Processes a multiple of eight aligned FP32 modal lanes. The caller must
// verify runtime AVX2 support before entering this function.
[[nodiscard]] bool advanceModesAVX2(
    std::size_t modeCount,
    float appliedForceN,
    float* displacementM,
    float* velocityMPerSecond,
    const float* angularFrequencySquared,
    const float* inverseModalMassOmegaSquared,
    const float* dampingPerSecond,
    const float* transitionCosine,
    const float* transitionSineOverFrequency,
    const float* forceProjection) noexcept;

// FMA3 variant; call only after cpuSupportsAvx2Fma() succeeds.
[[nodiscard]] bool advanceModesAVX2FMA(
    std::size_t modeCount,
    float appliedForceN,
    float* displacementM,
    float* velocityMPerSecond,
    const float* angularFrequencySquared,
    const float* inverseModalMassOmegaSquared,
    const float* dampingPerSecond,
    const float* transitionCosine,
    const float* transitionSineOverFrequency,
    const float* forceProjection) noexcept;


// Reduces observation-shape dot products over aligned FP32 modal arrays.
// modeCount must be a multiple of eight; scalar tails are handled by the caller.
[[nodiscard]] bool reduceModalObservationsAVX2(
    std::size_t modeCount,
    const float* observationShape,
    const float* displacementM,
    const float* velocityMPerSecond,
    float& observedDisplacementM,
    float& observedVelocityMPerSecond) noexcept;

// FMA3 reduction variant; call only after cpuSupportsAvx2Fma() succeeds.
[[nodiscard]] bool reduceModalObservationsAVX2FMA(
    std::size_t modeCount,
    const float* observationShape,
    const float* displacementM,
    const float* velocityMPerSecond,
    float& observedDisplacementM,
    float& observedVelocityMPerSecond) noexcept;

} // namespace physical_piano::physics::string::detail
