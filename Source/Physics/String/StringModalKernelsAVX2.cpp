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
    float appliedForceN,
    float* displacementM,
    float* velocityMPerSecond,
    const float* angularFrequencySquared,
    const float* inverseModalMassOmegaSquared,
    const float* dampingPerSecond,
    const float* transitionCosine,
    const float* transitionSineOverFrequency,
    const float* forceProjection) noexcept {
#if PHYSICAL_PIANO_X86
    if ((modeCount % 8U) != 0U ||
        displacementM == nullptr || velocityMPerSecond == nullptr ||
        angularFrequencySquared == nullptr ||
        dampingPerSecond == nullptr ||
        transitionCosine == nullptr ||
        transitionSineOverFrequency == nullptr ||
        (appliedForceN != 0.0F &&
         (inverseModalMassOmegaSquared == nullptr || forceProjection == nullptr))) {
        return false;
    }

    if (appliedForceN == 0.0F) {
        const __m256 absoluteMask = _mm256_castsi256_ps(
            _mm256_set1_epi32(0x7fffffff));
        const __m256 maximumFinite =
            _mm256_set1_ps(std::numeric_limits<float>::max());

        for (std::size_t index = 0U; index < modeCount; index += 8U) {
            const __m256 oldDisplacement =
                _mm256_load_ps(displacementM + index);
            const __m256 oldVelocity =
                _mm256_load_ps(velocityMPerSecond + index);
            const __m256 omegaSquared =
                _mm256_load_ps(angularFrequencySquared + index);
            const __m256 damping =
                _mm256_load_ps(dampingPerSecond + index);
            const __m256 cosine =
                _mm256_load_ps(transitionCosine + index);
            const __m256 sineOverFrequency =
                _mm256_load_ps(transitionSineOverFrequency + index);

            const __m256 slope =
                _mm256_add_ps(
                    oldVelocity,
                    _mm256_mul_ps(damping, oldDisplacement));
            const __m256 newDisplacement =
                _mm256_add_ps(
                    _mm256_mul_ps(cosine, oldDisplacement),
                    _mm256_mul_ps(sineOverFrequency, slope));

            const __m256 dampedVelocity =
                _mm256_mul_ps(damping, oldVelocity);
            const __m256 elasticAcceleration =
                _mm256_mul_ps(omegaSquared, oldDisplacement);
            const __m256 velocitySlope =
                _mm256_add_ps(dampedVelocity, elasticAcceleration);
            const __m256 newVelocity =
                _mm256_sub_ps(
                    _mm256_mul_ps(cosine, oldVelocity),
                    _mm256_mul_ps(sineOverFrequency, velocitySlope));

            const __m256 absDisplacement =
                _mm256_and_ps(newDisplacement, absoluteMask);
            const __m256 absVelocity =
                _mm256_and_ps(newVelocity, absoluteMask);
            const int finiteDisplacement = _mm256_movemask_ps(
                _mm256_cmp_ps(absDisplacement, maximumFinite, _CMP_LE_OQ));
            const int finiteVelocity = _mm256_movemask_ps(
                _mm256_cmp_ps(absVelocity, maximumFinite, _CMP_LE_OQ));
            if (finiteDisplacement != 0xFF || finiteVelocity != 0xFF) {
                return false;
            }

            _mm256_store_ps(displacementM + index, newDisplacement);
            _mm256_store_ps(velocityMPerSecond + index, newVelocity);
        }
        return true;
    }

    const __m256 force = _mm256_set1_ps(appliedForceN);
    const __m256 absoluteMask = _mm256_castsi256_ps(
        _mm256_set1_epi32(0x7fffffff));
    const __m256 maximumFinite =
        _mm256_set1_ps(std::numeric_limits<float>::max());

    for (std::size_t index = 0U; index < modeCount; index += 8U) {
        const __m256 oldDisplacement =
            _mm256_load_ps(displacementM + index);
        const __m256 oldVelocity =
            _mm256_load_ps(velocityMPerSecond + index);
        const __m256 omegaSquared =
            _mm256_load_ps(angularFrequencySquared + index);
        const __m256 damping =
            _mm256_load_ps(dampingPerSecond + index);
        const __m256 cosine =
            _mm256_load_ps(transitionCosine + index);
        const __m256 sineOverFrequency =
            _mm256_load_ps(transitionSineOverFrequency + index);
        const __m256 projection =
            _mm256_load_ps(forceProjection + index);

        // Match the scalar recurrence's operation order and avoid FMA so the
        // vector kernel preserves the same one-sample transition numerically.
        const __m256 modalForce = _mm256_mul_ps(force, projection);
        const __m256 inverseEquilibriumDenominator =
            _mm256_load_ps(inverseModalMassOmegaSquared + index);
        const __m256 equilibriumDisplacement =
            _mm256_mul_ps(modalForce, inverseEquilibriumDenominator);
        const __m256 initialDisplacement =
            _mm256_sub_ps(oldDisplacement, equilibriumDisplacement);
        const __m256 slope =
            _mm256_add_ps(oldVelocity, _mm256_mul_ps(damping, initialDisplacement));

        const __m256 cosineDisplacement =
            _mm256_mul_ps(cosine, initialDisplacement);
        const __m256 sineSlope =
            _mm256_mul_ps(sineOverFrequency, slope);
        const __m256 newDisplacement =
            _mm256_add_ps(
                _mm256_add_ps(equilibriumDisplacement, cosineDisplacement),
                sineSlope);

        const __m256 dampedVelocity =
            _mm256_mul_ps(damping, oldVelocity);
        const __m256 elasticAcceleration =
            _mm256_mul_ps(omegaSquared, initialDisplacement);
        const __m256 velocitySlope =
            _mm256_add_ps(dampedVelocity, elasticAcceleration);
        const __m256 cosineVelocity =
            _mm256_mul_ps(cosine, oldVelocity);
        const __m256 sineVelocity =
            _mm256_mul_ps(sineOverFrequency, velocitySlope);
        const __m256 newVelocity =
            _mm256_sub_ps(cosineVelocity, sineVelocity);

        const __m256 absDisplacement =
            _mm256_and_ps(newDisplacement, absoluteMask);
        const __m256 absVelocity =
            _mm256_and_ps(newVelocity, absoluteMask);
        const int finiteDisplacement = _mm256_movemask_ps(
            _mm256_cmp_ps(absDisplacement, maximumFinite, _CMP_LE_OQ));
        const int finiteVelocity = _mm256_movemask_ps(
            _mm256_cmp_ps(absVelocity, maximumFinite, _CMP_LE_OQ));
        if (finiteDisplacement != 0xFF || finiteVelocity != 0xFF) {
            return false;
        }

        _mm256_store_ps(displacementM + index, newDisplacement);
        _mm256_store_ps(velocityMPerSecond + index, newVelocity);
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


bool advanceModesAVX2FMA(
    std::size_t modeCount,
    float appliedForceN,
    float* displacementM,
    float* velocityMPerSecond,
    const float* angularFrequencySquared,
    const float* inverseModalMassOmegaSquared,
    const float* dampingPerSecond,
    const float* transitionCosine,
    const float* transitionSineOverFrequency,
    const float* forceProjection) noexcept {
#if PHYSICAL_PIANO_X86
    if ((modeCount % 8U) != 0U ||
        displacementM == nullptr || velocityMPerSecond == nullptr ||
        angularFrequencySquared == nullptr ||
        dampingPerSecond == nullptr ||
        transitionCosine == nullptr ||
        transitionSineOverFrequency == nullptr ||
        (appliedForceN != 0.0F &&
         (inverseModalMassOmegaSquared == nullptr || forceProjection == nullptr))) {
        return false;
    }

    const __m256 absoluteMask = _mm256_castsi256_ps(
        _mm256_set1_epi32(0x7fffffff));
    const __m256 maximumFinite =
        _mm256_set1_ps(std::numeric_limits<float>::max());

    if (appliedForceN == 0.0F) {
        for (std::size_t index = 0U; index < modeCount; index += 8U) {
            const __m256 oldDisplacement =
                _mm256_load_ps(displacementM + index);
            const __m256 oldVelocity =
                _mm256_load_ps(velocityMPerSecond + index);
            const __m256 omegaSquared =
                _mm256_load_ps(angularFrequencySquared + index);
            const __m256 damping =
                _mm256_load_ps(dampingPerSecond + index);
            const __m256 cosine =
                _mm256_load_ps(transitionCosine + index);
            const __m256 sineOverFrequency =
                _mm256_load_ps(transitionSineOverFrequency + index);

            const __m256 slope =
                _mm256_fmadd_ps(damping, oldDisplacement, oldVelocity);
            const __m256 newDisplacement =
                _mm256_fmadd_ps(
                    sineOverFrequency, slope,
                    _mm256_mul_ps(cosine, oldDisplacement));

            const __m256 dampedVelocity =
                _mm256_mul_ps(damping, oldVelocity);
            const __m256 velocitySlope =
                _mm256_fmadd_ps(omegaSquared, oldDisplacement, dampedVelocity);
            const __m256 newVelocity =
                _mm256_fnmadd_ps(
                    sineOverFrequency, velocitySlope,
                    _mm256_mul_ps(cosine, oldVelocity));

            const __m256 absDisplacement =
                _mm256_and_ps(newDisplacement, absoluteMask);
            const __m256 absVelocity =
                _mm256_and_ps(newVelocity, absoluteMask);
            const int finiteDisplacement = _mm256_movemask_ps(
                _mm256_cmp_ps(absDisplacement, maximumFinite, _CMP_LE_OQ));
            const int finiteVelocity = _mm256_movemask_ps(
                _mm256_cmp_ps(absVelocity, maximumFinite, _CMP_LE_OQ));
            if (finiteDisplacement != 0xFF || finiteVelocity != 0xFF) {
                return false;
            }

            _mm256_store_ps(displacementM + index, newDisplacement);
            _mm256_store_ps(velocityMPerSecond + index, newVelocity);
        }
        return true;
    }

    const __m256 force = _mm256_set1_ps(appliedForceN);
    for (std::size_t index = 0U; index < modeCount; index += 8U) {
        const __m256 oldDisplacement =
            _mm256_load_ps(displacementM + index);
        const __m256 oldVelocity =
            _mm256_load_ps(velocityMPerSecond + index);
        const __m256 omegaSquared =
            _mm256_load_ps(angularFrequencySquared + index);
        const __m256 inverseEquilibriumDenominator =
            _mm256_load_ps(inverseModalMassOmegaSquared + index);
        const __m256 damping =
            _mm256_load_ps(dampingPerSecond + index);
        const __m256 cosine =
            _mm256_load_ps(transitionCosine + index);
        const __m256 sineOverFrequency =
            _mm256_load_ps(transitionSineOverFrequency + index);
        const __m256 projection =
            _mm256_load_ps(forceProjection + index);

        const __m256 modalForce = _mm256_mul_ps(force, projection);
        const __m256 equilibriumDisplacement =
            _mm256_mul_ps(modalForce, inverseEquilibriumDenominator);
        const __m256 initialDisplacement =
            _mm256_sub_ps(oldDisplacement, equilibriumDisplacement);
        const __m256 slope =
            _mm256_fmadd_ps(damping, initialDisplacement, oldVelocity);

        const __m256 cosineDisplacement =
            _mm256_mul_ps(cosine, initialDisplacement);
        const __m256 displacedBase =
            _mm256_add_ps(equilibriumDisplacement, cosineDisplacement);
        const __m256 newDisplacement =
            _mm256_fmadd_ps(sineOverFrequency, slope, displacedBase);

        const __m256 dampedVelocity =
            _mm256_mul_ps(damping, oldVelocity);
        const __m256 velocitySlope =
            _mm256_fmadd_ps(omegaSquared, initialDisplacement, dampedVelocity);
        const __m256 cosineVelocity =
            _mm256_mul_ps(cosine, oldVelocity);
        const __m256 newVelocity =
            _mm256_fnmadd_ps(sineOverFrequency, velocitySlope, cosineVelocity);

        const __m256 absDisplacement =
            _mm256_and_ps(newDisplacement, absoluteMask);
        const __m256 absVelocity =
            _mm256_and_ps(newVelocity, absoluteMask);
        const int finiteDisplacement = _mm256_movemask_ps(
            _mm256_cmp_ps(absDisplacement, maximumFinite, _CMP_LE_OQ));
        const int finiteVelocity = _mm256_movemask_ps(
            _mm256_cmp_ps(absVelocity, maximumFinite, _CMP_LE_OQ));
        if (finiteDisplacement != 0xFF || finiteVelocity != 0xFF) {
            return false;
        }

        _mm256_store_ps(displacementM + index, newDisplacement);
        _mm256_store_ps(velocityMPerSecond + index, newVelocity);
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
