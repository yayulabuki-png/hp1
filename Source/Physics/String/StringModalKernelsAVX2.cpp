#include "StringModalKernels.h"

#include <cmath>
#include <cstdint>
#include <limits>

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
    #include <immintrin.h>
    #define PHYSICAL_PIANO_X86 1
#else
    #define PHYSICAL_PIANO_X86 0
#endif

namespace physical_piano::physics::string::detail {

#if PHYSICAL_PIANO_X86
namespace {
[[nodiscard]] float horizontalSum(__m256 values) noexcept {
    __m128 sum = _mm_add_ps(
        _mm256_castps256_ps128(values),
        _mm256_extractf128_ps(values, 1));
    sum = _mm_hadd_ps(sum, sum);
    sum = _mm_hadd_ps(sum, sum);
    return _mm_cvtss_f32(sum);
}
} // namespace
#endif

namespace {
template <bool useFma>
[[nodiscard]] bool calculateInteriorForceProjections(
    std::size_t modeCount,
    const float* waveNumberRadPerM,
    const float* forceShape,
    float contactHalfWidthM,
    const float* sincLookup,
    std::size_t sincLookupIntervals,
    float maximumSincPhase,
    float* forceProjection) noexcept {
#if PHYSICAL_PIANO_X86
    if (modeCount == 0U || (modeCount % 8U) != 0U ||
        waveNumberRadPerM == nullptr || forceShape == nullptr ||
        sincLookup == nullptr || forceProjection == nullptr ||
        !std::isfinite(contactHalfWidthM) || contactHalfWidthM < 0.0F ||
        sincLookupIntervals == 0U ||
        sincLookupIntervals >= static_cast<std::size_t>(
            std::numeric_limits<int>::max()) ||
        !std::isfinite(maximumSincPhase) || maximumSincPhase <= 0.0F ||
        (reinterpret_cast<std::uintptr_t>(waveNumberRadPerM) & 31U) != 0U ||
        (reinterpret_cast<std::uintptr_t>(forceShape) & 31U) != 0U ||
        (reinterpret_cast<std::uintptr_t>(forceProjection) & 31U) != 0U) {
        return false;
    }

    const float tableScale =
        static_cast<float>(sincLookupIntervals) / maximumSincPhase;
    if (!std::isfinite(tableScale) || tableScale <= 0.0F) {
        return false;
    }

    const __m256 halfWidth = _mm256_set1_ps(contactHalfWidthM);
    const __m256 scale = _mm256_set1_ps(tableScale);
    const __m256 maxPhase = _mm256_set1_ps(maximumSincPhase);
    const __m256 maxAcceptedPhase =
        _mm256_set1_ps(maximumSincPhase + 1.0e-6F);
    const __m256 zero = _mm256_setzero_ps();
    const __m256 one = _mm256_set1_ps(1.0F);
    const __m256 invSix = _mm256_set1_ps(1.0F / 6.0F);
    const __m256 inv120 = _mm256_set1_ps(1.0F / 120.0F);
    const __m256 inv5040 = _mm256_set1_ps(1.0F / 5040.0F);
    const __m256 inv362880 = _mm256_set1_ps(1.0F / 362880.0F);
    const __m256 inv39916800 = _mm256_set1_ps(1.0F / 39916800.0F);
    const __m256 absoluteMask = _mm256_castsi256_ps(
        _mm256_set1_epi32(0x7fffffff));
    const __m256 maximumFinite =
        _mm256_set1_ps(std::numeric_limits<float>::max());
    const __m256i lastInterval =
        _mm256_set1_epi32(static_cast<int>(sincLookupIntervals - 1U));
    const __m256i oneInteger = _mm256_set1_epi32(1);

    for (std::size_t index = 0U; index < modeCount; index += 8U) {
        const __m256 waveNumber =
            _mm256_load_ps(waveNumberRadPerM + index);
        const __m256 shape = _mm256_load_ps(forceShape + index);
        const __m256 phase = _mm256_mul_ps(waveNumber, halfWidth);
        const __m256 absPhase = _mm256_and_ps(phase, absoluteMask);
        const int finitePhase = _mm256_movemask_ps(
            _mm256_cmp_ps(absPhase, maximumFinite, _CMP_LE_OQ));
        const int nonNegativePhase = _mm256_movemask_ps(
            _mm256_cmp_ps(phase, zero, _CMP_GE_OQ));
        const int withinLookupDomain = _mm256_movemask_ps(
            _mm256_cmp_ps(phase, maxAcceptedPhase, _CMP_LE_OQ));
        if (finitePhase != 0xFF || nonNegativePhase != 0xFF ||
            withinLookupDomain != 0xFF) {
            return false;
        }

        const __m256 boundedPhase = _mm256_min_ps(phase, maxPhase);
        const __m256 phaseSquared = _mm256_mul_ps(phase, phase);
        __m256 polynomial{};
        if constexpr (useFma) {
            // Horner form uses FMA3 while retaining the tenth-order
            // small-phase approximation used by the scalar reference path.
            polynomial = _mm256_fnmadd_ps(
                phaseSquared, inv39916800, inv362880);
            polynomial = _mm256_fmadd_ps(
                polynomial, phaseSquared, _mm256_sub_ps(zero, inv5040));
            polynomial = _mm256_fmadd_ps(
                polynomial, phaseSquared, inv120);
            polynomial = _mm256_fmadd_ps(
                polynomial, phaseSquared, _mm256_sub_ps(zero, invSix));
            polynomial = _mm256_fmadd_ps(polynomial, phaseSquared, one);
        } else {
            const __m256 phaseFourth =
                _mm256_mul_ps(phaseSquared, phaseSquared);
            const __m256 phaseSixth =
                _mm256_mul_ps(phaseFourth, phaseSquared);
            const __m256 phaseEighth =
                _mm256_mul_ps(phaseFourth, phaseFourth);
            const __m256 phaseTenth =
                _mm256_mul_ps(phaseEighth, phaseSquared);
            polynomial = _mm256_sub_ps(
                one, _mm256_mul_ps(phaseSquared, invSix));
            polynomial = _mm256_add_ps(
                polynomial, _mm256_mul_ps(phaseFourth, inv120));
            polynomial = _mm256_sub_ps(
                polynomial, _mm256_mul_ps(phaseSixth, inv5040));
            polynomial = _mm256_add_ps(
                polynomial, _mm256_mul_ps(phaseEighth, inv362880));
            polynomial = _mm256_sub_ps(
                polynomial, _mm256_mul_ps(phaseTenth, inv39916800));
        }

        const __m256 tablePosition =
            _mm256_mul_ps(boundedPhase, scale);
        const __m256i rawLowerIndex =
            _mm256_cvttps_epi32(tablePosition);
        const __m256i lowerIndex =
            _mm256_min_epi32(rawLowerIndex, lastInterval);
        const __m256i upperIndex =
            _mm256_add_epi32(lowerIndex, oneInteger);
        const __m256 fraction = _mm256_sub_ps(
            tablePosition, _mm256_cvtepi32_ps(lowerIndex));

        const __m256 lowerValue =
            _mm256_i32gather_ps(sincLookup, lowerIndex, 4);
        const __m256 upperValue =
            _mm256_i32gather_ps(sincLookup, upperIndex, 4);

        __m256 interpolated{};
        if constexpr (useFma) {
            interpolated = _mm256_fmadd_ps(
                fraction, _mm256_sub_ps(upperValue, lowerValue), lowerValue);
        } else {
            const __m256 inverseFraction =
                _mm256_sub_ps(one, fraction);
            interpolated = _mm256_add_ps(
                _mm256_mul_ps(inverseFraction, lowerValue),
                _mm256_mul_ps(fraction, upperValue));
        }

        const __m256 smallPhaseMask = _mm256_cmp_ps(
            phase, one, _CMP_LE_OQ);
        const __m256 sinc = _mm256_blendv_ps(
            interpolated, polynomial, smallPhaseMask);
        const __m256 projection = _mm256_mul_ps(shape, sinc);
        const __m256 absProjection =
            _mm256_and_ps(projection, absoluteMask);
        const int finiteProjection = _mm256_movemask_ps(
            _mm256_cmp_ps(absProjection, maximumFinite, _CMP_LE_OQ));
        if (finiteProjection != 0xFF) {
            return false;
        }
        _mm256_store_ps(forceProjection + index, projection);
    }
    return true;
#else
    (void)modeCount;
    (void)waveNumberRadPerM;
    (void)forceShape;
    (void)contactHalfWidthM;
    (void)sincLookup;
    (void)sincLookupIntervals;
    (void)maximumSincPhase;
    (void)forceProjection;
    return false;
#endif
}
} // namespace

bool calculateInteriorForceProjectionsAVX2(
    std::size_t modeCount,
    const float* waveNumberRadPerM,
    const float* forceShape,
    float contactHalfWidthM,
    const float* sincLookup,
    std::size_t sincLookupIntervals,
    float maximumSincPhase,
    float* forceProjection) noexcept {
    return calculateInteriorForceProjections<false>(
        modeCount, waveNumberRadPerM, forceShape, contactHalfWidthM,
        sincLookup, sincLookupIntervals, maximumSincPhase, forceProjection);
}

bool calculateInteriorForceProjectionsAVX2FMA(
    std::size_t modeCount,
    const float* waveNumberRadPerM,
    const float* forceShape,
    float contactHalfWidthM,
    const float* sincLookup,
    std::size_t sincLookupIntervals,
    float maximumSincPhase,
    float* forceProjection) noexcept {
    return calculateInteriorForceProjections<true>(
        modeCount, waveNumberRadPerM, forceShape, contactHalfWidthM,
        sincLookup, sincLookupIntervals, maximumSincPhase, forceProjection);
}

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



bool reduceModalObservationsAVX2(
    std::size_t modeCount,
    const float* observationShape,
    const float* displacementM,
    const float* velocityMPerSecond,
    float& observedDisplacementM,
    float& observedVelocityMPerSecond) noexcept {
#if PHYSICAL_PIANO_X86
    observedDisplacementM = 0.0F;
    observedVelocityMPerSecond = 0.0F;
    if (modeCount == 0U || (modeCount % 8U) != 0U ||
        observationShape == nullptr || displacementM == nullptr ||
        velocityMPerSecond == nullptr) {
        return false;
    }

    __m256 displacementSum = _mm256_setzero_ps();
    __m256 velocitySum = _mm256_setzero_ps();
    for (std::size_t index = 0U; index < modeCount; index += 8U) {
        const __m256 shape = _mm256_load_ps(observationShape + index);
        const __m256 displacement = _mm256_load_ps(displacementM + index);
        const __m256 velocity = _mm256_load_ps(velocityMPerSecond + index);
        displacementSum = _mm256_add_ps(
            displacementSum, _mm256_mul_ps(shape, displacement));
        velocitySum = _mm256_add_ps(
            velocitySum, _mm256_mul_ps(shape, velocity));
    }
    observedDisplacementM = horizontalSum(displacementSum);
    observedVelocityMPerSecond = horizontalSum(velocitySum);
    return std::isfinite(observedDisplacementM) &&
           std::isfinite(observedVelocityMPerSecond);
#else
    (void)modeCount;
    (void)observationShape;
    (void)displacementM;
    (void)velocityMPerSecond;
    observedDisplacementM = 0.0F;
    observedVelocityMPerSecond = 0.0F;
    return false;
#endif
}

bool reduceModalObservationsAVX2FMA(
    std::size_t modeCount,
    const float* observationShape,
    const float* displacementM,
    const float* velocityMPerSecond,
    float& observedDisplacementM,
    float& observedVelocityMPerSecond) noexcept {
#if PHYSICAL_PIANO_X86
    observedDisplacementM = 0.0F;
    observedVelocityMPerSecond = 0.0F;
    if (modeCount == 0U || (modeCount % 8U) != 0U ||
        observationShape == nullptr || displacementM == nullptr ||
        velocityMPerSecond == nullptr) {
        return false;
    }

    __m256 displacementSum = _mm256_setzero_ps();
    __m256 velocitySum = _mm256_setzero_ps();
    for (std::size_t index = 0U; index < modeCount; index += 8U) {
        const __m256 shape = _mm256_load_ps(observationShape + index);
        const __m256 displacement = _mm256_load_ps(displacementM + index);
        const __m256 velocity = _mm256_load_ps(velocityMPerSecond + index);
        displacementSum = _mm256_fmadd_ps(shape, displacement, displacementSum);
        velocitySum = _mm256_fmadd_ps(shape, velocity, velocitySum);
    }
    observedDisplacementM = horizontalSum(displacementSum);
    observedVelocityMPerSecond = horizontalSum(velocitySum);
    return std::isfinite(observedDisplacementM) &&
           std::isfinite(observedVelocityMPerSecond);
#else
    (void)modeCount;
    (void)observationShape;
    (void)displacementM;
    (void)velocityMPerSecond;
    observedDisplacementM = 0.0F;
    observedVelocityMPerSecond = 0.0F;
    return false;
#endif
}

} // namespace physical_piano::physics::string::detail
