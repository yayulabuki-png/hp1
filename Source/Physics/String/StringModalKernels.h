#pragma once

#include <cstddef>

namespace physical_piano::physics::string::detail {

// CPU detection is performed from prepare(), never from the audio callback.
[[nodiscard]] bool cpuSupportsAvx2() noexcept;

// Processes a multiple of four aligned FP64 modal lanes. The caller must
// verify runtime AVX2 support before entering this function.
[[nodiscard]] bool advanceModesAVX2(
    std::size_t modeCount,
    double appliedForceN,
    double* displacementM,
    double* velocityMPerSecond,
    const double* angularFrequencySquared,
    const double* inverseModalMassOmegaSquared,
    const double* dampingPerSecond,
    const double* transitionCosine,
    const double* transitionSineOverFrequency,
    const double* forceProjection) noexcept;

} // namespace physical_piano::physics::string::detail
