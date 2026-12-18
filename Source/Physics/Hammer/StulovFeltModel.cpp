#include "StulovFeltModel.h"

#include <algorithm>
#include <cmath>

namespace physical_piano::physics::hammer {
namespace {

[[nodiscard]] bool positiveFinite(float value) noexcept {
    return std::isfinite(value) && value > 0.0F;
}

[[nodiscard]] bool positiveFinite(double value) noexcept {
    return std::isfinite(value) && value > 0.0;
}

[[nodiscard]] bool nonNegativeFinite(float value) noexcept {
    return std::isfinite(value) && value >= 0.0F;
}

[[nodiscard]] bool nonNegativeFinite(double value) noexcept {
    return std::isfinite(value) && value >= 0.0;
}

} // namespace

bool StulovFeltPowerTable::prepare(float compressionExponent) noexcept {
    prepared_ = false;
    compressionExponent_ = 0.0F;
    step_ = 0.0F;
    inverseStep_ = 0.0F;
    values_.fill(0.0F);
    derivatives_.fill(0.0F);

    if (!std::isfinite(compressionExponent) || compressionExponent <= 1.0F) {
        return false;
    }

    step_ = (maximumCompression - minimumCompression) /
            static_cast<float>(entryCount - 1U);
    inverseStep_ = 1.0F / step_;
    for (std::size_t index = 0U; index < entryCount; ++index) {
        const float compression =
            minimumCompression + static_cast<float>(index) * step_;
        const float value = std::pow(compression, compressionExponent);
        const float derivative =
            compressionExponent *
            std::pow(compression, compressionExponent - 1.0F);
        if (!std::isfinite(value) || !std::isfinite(derivative)) {
            values_.fill(0.0F);
            derivatives_.fill(0.0F);
            return false;
        }
        values_[index] = value;
        derivatives_[index] = derivative;
    }

    compressionExponent_ = compressionExponent;
    prepared_ = true;
    return true;
}

bool StulovFeltPowerTable::evaluate(
    float normalizedCompression,
    float& compressionPower) const noexcept {
    compressionPower = 0.0F;
    if (!prepared_ || !std::isfinite(normalizedCompression) ||
        normalizedCompression < minimumCompression ||
        normalizedCompression > maximumCompression) {
        return false;
    }

    const float tablePosition =
        (normalizedCompression - minimumCompression) * inverseStep_;
    const auto lowerIndex = std::min(
        static_cast<std::size_t>(tablePosition), entryCount - 2U);
    const float t = std::clamp(
        tablePosition - static_cast<float>(lowerIndex), 0.0F, 1.0F);
    const float tSquared = t * t;
    const float tCubed = tSquared * t;

    const float h00 = 2.0F * tCubed - 3.0F * tSquared + 1.0F;
    const float h10 = tCubed - 2.0F * tSquared + t;
    const float h01 = -2.0F * tCubed + 3.0F * tSquared;
    const float h11 = tCubed - tSquared;

    compressionPower =
        h00 * values_[lowerIndex] +
        h10 * step_ * derivatives_[lowerIndex] +
        h01 * values_[lowerIndex + 1U] +
        h11 * step_ * derivatives_[lowerIndex + 1U];
    return std::isfinite(compressionPower) && compressionPower >= 0.0F;
}

bool StulovFeltPowerTable::isPreparedFor(float compressionExponent) const noexcept {
    return prepared_ && compressionExponent == compressionExponent_;
}

StulovFeltError StulovFeltModel::prepare(
    const StulovFeltConfiguration& configuration) noexcept {
    reset();

    if (!positiveFinite(configuration.forceScaleN)) {
        return StulovFeltError::InvalidForceScale;
    }
    if (!std::isfinite(configuration.compressionExponent) ||
        configuration.compressionExponent <= 1.0F) {
        return StulovFeltError::InvalidExponent;
    }
    if (!positiveFinite(configuration.relaxationTimeSeconds)) {
        return StulovFeltError::InvalidRelaxationTime;
    }
    if (!nonNegativeFinite(configuration.hysteresisRatio) ||
        configuration.hysteresisRatio >= 1.0F) {
        return StulovFeltError::InvalidHysteresisRatio;
    }

    if (configuration.compressionPowerTable != nullptr &&
        !configuration.compressionPowerTable->isPreparedFor(
            static_cast<float>(configuration.compressionExponent))) {
        return StulovFeltError::InvalidExponent;
    }

    configuration_ = {
        static_cast<float>(configuration.forceScaleN),
        static_cast<float>(configuration.compressionExponent),
        static_cast<float>(configuration.relaxationTimeSeconds),
        static_cast<float>(configuration.hysteresisRatio)
    };
    compressionPowerTable_ = configuration.compressionPowerTable;
    prepared_ = true;
    return StulovFeltError::None;
}

void StulovFeltModel::reset() noexcept {
    configuration_ = {};
    compressionPowerTable_ = nullptr;
    memoryState_ = 0.0F;
    cachedCompression_ = 0.0F;
    cachedCompressionPower_ = 0.0F;
    compressionPowerCacheValid_ = false;
    cachedTimeStepSeconds_ = 0.0F;
    cachedDecay_ = 0.0F;
    cachedOneMinusDecay_ = 0.0F;
    cachedRampWeight_ = 0.0F;
    timeStepCacheValid_ = false;
    prepared_ = false;
}

void StulovFeltModel::resetState() noexcept {
    memoryState_ = 0.0F;
}

StulovFeltEvaluation StulovFeltModel::evaluate(
    float normalizedCompression,
    bool includeEnergyDiagnostics) const noexcept {
    if (!prepared_) {
        return {StulovFeltError::InvalidState};
    }
    if (!nonNegativeFinite(normalizedCompression)) {
        return {StulovFeltError::InvalidCompression};
    }

    const float elastic = compressionPower(normalizedCompression);
    const float rawForce = configuration_.forceScaleN *
        (elastic - configuration_.hysteresisRatio * memoryState_);
    if (!std::isfinite(elastic) || !std::isfinite(rawForce)) {
        return {StulovFeltError::NumericalFailure};
    }

    float freeEnergy = 0.0F;
    float dissipation = 0.0F;
    if (includeEnergyDiagnostics) {
        const float exponent = configuration_.compressionExponent;
        const float epsilon = configuration_.hysteresisRatio;
        const float rootState = memoryState_ == 0.0F
            ? 0.0F : std::pow(memoryState_, 1.0F / exponent);
        freeEnergy = configuration_.forceScaleN *
            (normalizedCompression * elastic / (exponent + 1.0F) -
             epsilon * normalizedCompression * memoryState_ +
             epsilon * exponent * memoryState_ * rootState /
                 (exponent + 1.0F));
        const float dissipationScale =
            configuration_.forceScaleN * epsilon /
            configuration_.relaxationTimeSeconds;
        dissipation = std::max(
            0.0F,
            dissipationScale * (normalizedCompression - rootState) *
                (elastic - memoryState_));

        if (!std::isfinite(rootState) || !std::isfinite(freeEnergy) ||
            !std::isfinite(dissipation) || freeEnergy < 0.0F ||
            dissipation < 0.0F) {
            return {StulovFeltError::NumericalFailure};
        }
    }

    return {
        StulovFeltError::None,
        configuration_.forceScaleN * elastic,
        std::max(0.0F, rawForce),
        freeEnergy,
        dissipation
    };
}

StulovFeltError StulovFeltModel::advance(
    float normalizedCompressionStart,
    float normalizedCompressionEnd,
    float timeStepSeconds) noexcept {
    if (!prepared_) {
        return StulovFeltError::InvalidState;
    }
    if (!nonNegativeFinite(normalizedCompressionStart) ||
        !nonNegativeFinite(normalizedCompressionEnd)) {
        return StulovFeltError::InvalidCompression;
    }
    if (!positiveFinite(timeStepSeconds)) {
        return StulovFeltError::InvalidTimeStep;
    }

    if (!timeStepCacheValid_ || timeStepSeconds != cachedTimeStepSeconds_) {
        const float ratio =
            timeStepSeconds / configuration_.relaxationTimeSeconds;
        cachedDecay_ = std::exp(-ratio);
        cachedOneMinusDecay_ = -std::expm1(-ratio);
        cachedRampWeight_ = ratio < 1.0e-4F
            ? ratio * (0.5F + ratio * (-1.0F / 6.0F +
                ratio * (1.0F / 24.0F - ratio / 120.0F)))
            : 1.0F - cachedOneMinusDecay_ / ratio;
        cachedTimeStepSeconds_ = timeStepSeconds;
        timeStepCacheValid_ = true;
    }

    const float g0 = compressionPower(normalizedCompressionStart);
    const float g1 = compressionPower(normalizedCompressionEnd);
    const float newState =
        cachedDecay_ * memoryState_ +
        cachedOneMinusDecay_ * g0 +
        cachedRampWeight_ * (g1 - g0);

    if (!std::isfinite(cachedDecay_) ||
        !std::isfinite(cachedOneMinusDecay_) ||
        !std::isfinite(g0) || !std::isfinite(g1) ||
        !std::isfinite(cachedRampWeight_) ||
        !nonNegativeFinite(newState)) {
        return StulovFeltError::NumericalFailure;
    }

    memoryState_ = newState;
    return StulovFeltError::None;
}

float StulovFeltModel::getMemoryState() const noexcept {
    return memoryState_;
}

bool StulovFeltModel::isPrepared() const noexcept {
    return prepared_;
}

bool StulovFeltModel::isFinite() const noexcept {
    return prepared_ &&
        positiveFinite(configuration_.forceScaleN) &&
        std::isfinite(configuration_.compressionExponent) &&
        configuration_.compressionExponent > 1.0F &&
        positiveFinite(configuration_.relaxationTimeSeconds) &&
        nonNegativeFinite(configuration_.hysteresisRatio) &&
        configuration_.hysteresisRatio < 1.0F &&
        nonNegativeFinite(memoryState_) &&
        (compressionPowerTable_ == nullptr ||
         compressionPowerTable_->isPreparedFor(configuration_.compressionExponent));
}

float StulovFeltModel::compressionPower(
    float normalizedCompression) const noexcept {
    if (compressionPowerCacheValid_ &&
        normalizedCompression == cachedCompression_) {
        return cachedCompressionPower_;
    }

    cachedCompression_ = normalizedCompression;
    float tableValue{};
    if (normalizedCompression == 0.0F) {
        cachedCompressionPower_ = 0.0F;
    } else if (compressionPowerTable_ != nullptr &&
               compressionPowerTable_->evaluate(normalizedCompression, tableValue)) {
        cachedCompressionPower_ = tableValue;
    } else {
        cachedCompressionPower_ =
            std::pow(normalizedCompression, configuration_.compressionExponent);
    }
    compressionPowerCacheValid_ = true;
    return cachedCompressionPower_;
}

float StulovFeltModel::calculateFreeEnergyPerNormalizedUnit(
    float normalizedCompression) const noexcept {
    const float p = configuration_.compressionExponent;
    const float epsilon = configuration_.hysteresisRatio;
    const float z = memoryState_;
    const float zPower = z == 0.0F ? 0.0F : std::pow(z, (p + 1.0F) / p);
    return configuration_.forceScaleN *
        (std::pow(normalizedCompression, p + 1.0F) / (p + 1.0F) -
         epsilon * normalizedCompression * z +
         epsilon * p * zPower / (p + 1.0F));
}

float StulovFeltModel::calculateDissipationRatePerNormalizedUnit(
    float normalizedCompression) const noexcept {
    const float p = configuration_.compressionExponent;
    const float z = memoryState_;
    const float rootState = z == 0.0F ? 0.0F : std::pow(z, 1.0F / p);
    const float compressionPowerValue = compressionPower(normalizedCompression);
    const float product =
        (normalizedCompression - rootState) *
        (compressionPowerValue - z);
    const float scale =
        configuration_.forceScaleN *
        configuration_.hysteresisRatio /
        configuration_.relaxationTimeSeconds;

    return std::max(0.0F, scale * product);
}

} // namespace physical_piano::physics::hammer
