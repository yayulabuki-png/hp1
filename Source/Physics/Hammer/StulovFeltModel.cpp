#include "StulovFeltModel.h"

#include <algorithm>
#include <cmath>

namespace physical_piano::physics::hammer {
namespace {

[[nodiscard]] bool positiveFinite(double value) noexcept {
    return std::isfinite(value) && value > 0.0;
}

[[nodiscard]] bool nonNegativeFinite(double value) noexcept {
    return std::isfinite(value) && value >= 0.0;
}

} // namespace

StulovFeltError StulovFeltModel::prepare(
    const StulovFeltConfiguration& configuration) noexcept {
    reset();

    if (!positiveFinite(configuration.forceScaleN)) {
        return StulovFeltError::InvalidForceScale;
    }
    if (!std::isfinite(configuration.compressionExponent) ||
        configuration.compressionExponent <= 1.0) {
        return StulovFeltError::InvalidExponent;
    }
    if (!positiveFinite(configuration.relaxationTimeSeconds)) {
        return StulovFeltError::InvalidRelaxationTime;
    }
    if (!nonNegativeFinite(configuration.hysteresisRatio) ||
        configuration.hysteresisRatio >= 1.0) {
        return StulovFeltError::InvalidHysteresisRatio;
    }

    configuration_ = configuration;
    prepared_ = true;
    return StulovFeltError::None;
}

void StulovFeltModel::reset() noexcept {
    configuration_ = {};
    memoryState_ = 0.0;
    cachedCompression_ = 0.0;
    cachedCompressionPower_ = 0.0;
    compressionPowerCacheValid_ = false;
    cachedTimeStepSeconds_ = 0.0;
    cachedDecay_ = 0.0;
    cachedOneMinusDecay_ = 0.0;
    cachedRampWeight_ = 0.0;
    timeStepCacheValid_ = false;
    prepared_ = false;
}

void StulovFeltModel::resetState() noexcept {
    memoryState_ = 0.0;
}

StulovFeltEvaluation StulovFeltModel::evaluate(
    double normalizedCompression,
    bool includeEnergyDiagnostics) const noexcept {
    if (!prepared_) {
        return {StulovFeltError::InvalidState};
    }
    if (!nonNegativeFinite(normalizedCompression)) {
        return {StulovFeltError::InvalidCompression};
    }

    const double elastic = compressionPower(normalizedCompression);
    const double rawForce = configuration_.forceScaleN *
        (elastic - configuration_.hysteresisRatio * memoryState_);
    if (!std::isfinite(elastic) || !std::isfinite(rawForce)) {
        return {StulovFeltError::NumericalFailure};
    }

    double freeEnergy = 0.0;
    double dissipation = 0.0;
    if (includeEnergyDiagnostics) {
        const double exponent = configuration_.compressionExponent;
        const double epsilon = configuration_.hysteresisRatio;
        const double rootState = memoryState_ == 0.0
            ? 0.0 : std::pow(memoryState_, 1.0 / exponent);
        freeEnergy = configuration_.forceScaleN *
            (normalizedCompression * elastic / (exponent + 1.0) -
             epsilon * normalizedCompression * memoryState_ +
             epsilon * exponent * memoryState_ * rootState /
                 (exponent + 1.0));
        const double dissipationScale =
            configuration_.forceScaleN * epsilon /
            configuration_.relaxationTimeSeconds;
        dissipation = std::max(
            0.0,
            dissipationScale * (normalizedCompression - rootState) *
                (elastic - memoryState_));

        if (!std::isfinite(rootState) || !std::isfinite(freeEnergy) ||
            !std::isfinite(dissipation) || freeEnergy < 0.0 ||
            dissipation < 0.0) {
            return {StulovFeltError::NumericalFailure};
        }
    }

    return {
        StulovFeltError::None,
        configuration_.forceScaleN * elastic,
        std::max(0.0, rawForce),
        freeEnergy,
        dissipation
    };
}

StulovFeltError StulovFeltModel::advance(
    double normalizedCompressionStart,
    double normalizedCompressionEnd,
    double timeStepSeconds) noexcept {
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
        const double ratio =
            timeStepSeconds / configuration_.relaxationTimeSeconds;
        cachedDecay_ = std::exp(-ratio);
        cachedOneMinusDecay_ = -std::expm1(-ratio);
        cachedRampWeight_ = ratio < 1.0e-4
            ? ratio * (0.5 + ratio * (-1.0 / 6.0 +
                ratio * (1.0 / 24.0 - ratio / 120.0)))
            : 1.0 - cachedOneMinusDecay_ / ratio;
        cachedTimeStepSeconds_ = timeStepSeconds;
        timeStepCacheValid_ = true;
    }

    const double g0 = compressionPower(normalizedCompressionStart);
    const double g1 = compressionPower(normalizedCompressionEnd);
    const double newState =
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

double StulovFeltModel::getMemoryState() const noexcept {
    return memoryState_;
}

bool StulovFeltModel::isPrepared() const noexcept {
    return prepared_;
}

bool StulovFeltModel::isFinite() const noexcept {
    return prepared_ &&
        positiveFinite(configuration_.forceScaleN) &&
        std::isfinite(configuration_.compressionExponent) &&
        configuration_.compressionExponent > 1.0 &&
        positiveFinite(configuration_.relaxationTimeSeconds) &&
        nonNegativeFinite(configuration_.hysteresisRatio) &&
        configuration_.hysteresisRatio < 1.0 &&
        nonNegativeFinite(memoryState_);
}

double StulovFeltModel::compressionPower(
    double normalizedCompression) const noexcept {
    if (compressionPowerCacheValid_ &&
        normalizedCompression == cachedCompression_) {
        return cachedCompressionPower_;
    }

    cachedCompression_ = normalizedCompression;
    cachedCompressionPower_ = normalizedCompression == 0.0
        ? 0.0
        : std::pow(normalizedCompression, configuration_.compressionExponent);
    compressionPowerCacheValid_ = true;
    return cachedCompressionPower_;
}

double StulovFeltModel::calculateFreeEnergyPerNormalizedUnit(
    double normalizedCompression) const noexcept {
    const double p = configuration_.compressionExponent;
    const double epsilon = configuration_.hysteresisRatio;
    const double z = memoryState_;
    const double zPower = z == 0.0 ? 0.0 : std::pow(z, (p + 1.0) / p);
    return configuration_.forceScaleN *
        (std::pow(normalizedCompression, p + 1.0) / (p + 1.0) -
         epsilon * normalizedCompression * z +
         epsilon * p * zPower / (p + 1.0));
}

double StulovFeltModel::calculateDissipationRatePerNormalizedUnit(
    double normalizedCompression) const noexcept {
    const double p = configuration_.compressionExponent;
    const double z = memoryState_;
    const double rootState = z == 0.0 ? 0.0 : std::pow(z, 1.0 / p);
    const double compressionPowerValue = compressionPower(normalizedCompression);
    const double product =
        (normalizedCompression - rootState) *
        (compressionPowerValue - z);
    const double scale =
        configuration_.forceScaleN *
        configuration_.hysteresisRatio /
        configuration_.relaxationTimeSeconds;

    return std::max(0.0, scale * product);
}

} // namespace physical_piano::physics::hammer
