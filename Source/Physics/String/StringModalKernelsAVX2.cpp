#include "StringModalKernels.h"

#include <limits>

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
    #include <immintrin.h>
    #define PHYSICAL_PIANO_X86 1
#else
    #define PHYSICAL_PIANO_X86 0
#endif

namespace physical_piano::physics::string::detail {

bool advanceModesAVX2(
    std::size_t modeCount,
    double appliedForceN,
    double* displacementM,
    double* velocityMPerSecond,
    const double* angularFrequencySquared,
    const double* inverseModalMassOmegaSquared,
    const double* dampingPerSecond,
    const double* transitionCosine,
    const double* transitionSineOverFrequency,
    const double* forceProjection) noexcept {
#if PHYSICAL_PIANO_X86
    if ((modeCount % 4U) != 0U ||
        displacementM == nullptr || velocityMPerSecond == nullptr ||
        angularFrequencySquared == nullptr ||
        inverseModalMassOmegaSquared == nullptr ||
        dampingPerSecond == nullptr ||
        transitionCosine == nullptr ||
        transitionSineOverFrequency == nullptr || forceProjection == nullptr) {
        return false;
    }

    const __m256d force = _mm256_set1_pd(appliedForceN);
    const __m256d absoluteMask = _mm256_castsi256_pd(
        _mm256_set1_epi64x(static_cast<long long>(0x7fffffffffffffffULL)));
    const __m256d maximumFinite =
        _mm256_set1_pd(std::numeric_limits<double>::max());

    for (std::size_t index = 0U; index < modeCount; index += 4U) {
        const __m256d oldDisplacement =
            _mm256_load_pd(displacementM + index);
        const __m256d oldVelocity =
            _mm256_load_pd(velocityMPerSecond + index);
        const __m256d omegaSquared =
            _mm256_load_pd(angularFrequencySquared + index);
        const __m256d damping =
            _mm256_load_pd(dampingPerSecond + index);
        const __m256d cosine =
            _mm256_load_pd(transitionCosine + index);
        const __m256d sineOverFrequency =
            _mm256_load_pd(transitionSineOverFrequency + index);
        const __m256d projection =
            _mm256_load_pd(forceProjection + index);

        // Match the scalar recurrence's operation order and avoid FMA so the
        // vector kernel preserves the same one-sample transition numerically.
        const __m256d modalForce = _mm256_mul_pd(force, projection);
        const __m256d inverseEquilibriumDenominator =
            _mm256_load_pd(inverseModalMassOmegaSquared + index);
        const __m256d equilibriumDisplacement =
            _mm256_mul_pd(modalForce, inverseEquilibriumDenominator);
        const __m256d initialDisplacement =
            _mm256_sub_pd(oldDisplacement, equilibriumDisplacement);
        const __m256d slope =
            _mm256_add_pd(oldVelocity, _mm256_mul_pd(damping, initialDisplacement));

        const __m256d cosineDisplacement =
            _mm256_mul_pd(cosine, initialDisplacement);
        const __m256d sineSlope =
            _mm256_mul_pd(sineOverFrequency, slope);
        const __m256d newDisplacement =
            _mm256_add_pd(
                _mm256_add_pd(equilibriumDisplacement, cosineDisplacement),
                sineSlope);

        const __m256d dampedVelocity =
            _mm256_mul_pd(damping, oldVelocity);
        const __m256d elasticAcceleration =
            _mm256_mul_pd(omegaSquared, initialDisplacement);
        const __m256d velocitySlope =
            _mm256_add_pd(dampedVelocity, elasticAcceleration);
        const __m256d cosineVelocity =
            _mm256_mul_pd(cosine, oldVelocity);
        const __m256d sineVelocity =
            _mm256_mul_pd(sineOverFrequency, velocitySlope);
        const __m256d newVelocity =
            _mm256_sub_pd(cosineVelocity, sineVelocity);

        const __m256d absDisplacement =
            _mm256_and_pd(newDisplacement, absoluteMask);
        const __m256d absVelocity =
            _mm256_and_pd(newVelocity, absoluteMask);
        const int finiteDisplacement = _mm256_movemask_pd(
            _mm256_cmp_pd(absDisplacement, maximumFinite, _CMP_LE_OQ));
        const int finiteVelocity = _mm256_movemask_pd(
            _mm256_cmp_pd(absVelocity, maximumFinite, _CMP_LE_OQ));
        if (finiteDisplacement != 0xF || finiteVelocity != 0xF) {
            return false;
        }

        _mm256_store_pd(displacementM + index, newDisplacement);
        _mm256_store_pd(velocityMPerSecond + index, newVelocity);
    }
    return true;
#else
    (void)modeCount;
    (void)appliedForceN;
    (void)displacementM;
    (void)velocityMPerSecond;
    (void)angularFrequencySquared;
    (void)inverseModalMassOmegaSquared;
    (void)dampingPerSecond;
    (void)transitionCosine;
    (void)transitionSineOverFrequency;
    (void)forceProjection;
    return false;
#endif
}

} // namespace physical_piano::physics::string::detail
