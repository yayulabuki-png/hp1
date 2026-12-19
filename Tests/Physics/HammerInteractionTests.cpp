#include "../../Source/Calibration/PianoScale.h"
#include "../../Source/Physics/Hammer/HammerCrownModel.h"
#include "../../Source/Physics/Hammer/SharedHammerUnisonCoupler.h"
#include "../../Source/Physics/Hammer/StulovFeltCalibration.h"
#include "../../Source/Physics/Hammer/StulovFeltModel.h"
#include "../../Source/Physics/String/StringModalModel.h"
#include "../../Source/Physics/String/StringPhysicalParameters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <span>

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void expectNear(double actual, double expected, double tolerance,
                const char* message) {
    const double fp32Tolerance = 3.0e-6 *
        std::max(std::abs(expected), 1.0e-6);
    const double effectiveTolerance = std::max(tolerance, fp32Tolerance);
    expect(std::isfinite(actual) &&
               std::abs(actual - expected) <= effectiveTolerance,
           message);
}

[[nodiscard]] physical_piano::physics::hammer::StulovFeltConfiguration
makeFeltConfiguration() {
    return {6000.0, 3.12, 0.003, 0.25};
}

void testHammerCrownGeometryAndKeyInterpolation() {
    using physical_piano::physics::hammer::HammerCrownError;
    using physical_piano::physics::hammer::HammerCrownModel;

    float radius{};
    expect(HammerCrownModel::radiusForMidiNote(21, radius) ==
               HammerCrownError::None,
           "A0 crown radius lookup succeeds");
    expectNear(radius, 0.017, 0.0, "A0 crown radius is 17 mm");
    expect(HammerCrownModel::radiusForMidiNote(57, radius) ==
               HammerCrownError::None,
           "A3 crown radius lookup succeeds");
    expectNear(radius, 0.011, 0.0, "A3 crown radius is 11 mm");
    expect(HammerCrownModel::radiusForMidiNote(93, radius) ==
               HammerCrownError::None,
           "A6 crown radius lookup succeeds");
    expectNear(radius, 0.005, 0.0, "A6 crown radius is 5 mm");

    expect(HammerCrownModel::radiusForMidiNote(75, radius) ==
               HammerCrownError::None,
           "intermediate crown radius lookup succeeds");
    expectNear(radius, std::sqrt(0.011 * 0.005), 1.0e-15,
               "crown radius uses logarithmic interpolation");

    expect(HammerCrownModel::radiusForMidiNote(-1, radius) ==
               HammerCrownError::InvalidMidiNote,
           "negative MIDI key is rejected");

    float width{};
    expect(HammerCrownModel::contactHalfWidth(0.017F, 0.0F, width) ==
               HammerCrownError::None,
           "zero indentation geometry is valid");
    expectNear(width, 0.0, 0.0, "zero indentation has zero contact width");
    expect(HammerCrownModel::contactHalfWidth(0.017F, 0.005F, width) ==
               HammerCrownError::None,
           "positive indentation geometry is valid");
    expectNear(width, std::sqrt(0.005 * (2.0 * 0.017 - 0.005)),
               1.0e-15, "circular crown contact width matches its equation");
    expect(HammerCrownModel::contactHalfWidth(0.017F, 0.03F, width) ==
               HammerCrownError::None,
           "indentation above crown radius is clamped");
    expectNear(width, 0.017, 1.0e-15,
               "clamped half-width does not exceed crown radius");
    expect(HammerCrownModel::contactHalfWidth(0.017F, -0.001F, width) ==
               HammerCrownError::InvalidIndentation,
           "negative indentation is rejected");
}

void testStulovFeltPowerTableAccuracy() {
    using physical_piano::physics::hammer::StulovFeltPowerTable;

    constexpr std::array<float, 3U> exponents{
        2.95F, 3.12F, 3.40F
    };
    for (const float exponent : exponents) {
        StulovFeltPowerTable table;
        expect(table.prepare(exponent),
               "felt compression-power table prepares for a literature exponent");
        for (std::size_t sample = 0U; sample <= 8000U; ++sample) {
            const float proportion =
                static_cast<float>(sample) / 8000.0F;
            const float compression =
                StulovFeltPowerTable::minimumCompression +
                proportion * (StulovFeltPowerTable::maximumCompression -
                              StulovFeltPowerTable::minimumCompression);
            float actual{};
            expect(table.evaluate(compression, actual),
                   "felt power table evaluates an in-range compression");
            const float exact = std::pow(compression, exponent);
            const float tolerance = std::max(1.0e-9F, exact * 3.0e-6F);
            expect(std::isfinite(actual) && std::abs(actual - exact) <= tolerance,
                   "Hermite felt power interpolation stays within FP32 tolerance");
        }
        float unused{};
        expect(!table.evaluate(0.049F, unused),
               "felt power table declines values below its domain");
        expect(!table.evaluate(8.001F, unused),
               "felt power table declines values above its domain");
        expect(!table.isPreparedFor(exponent + 0.01F),
               "felt power table rejects a different compression exponent");
    }
}

void testStulovFeltUsesPreparedPowerTable() {
    using physical_piano::physics::hammer::StulovFeltModel;
    using physical_piano::physics::hammer::StulovFeltPowerTable;

    StulovFeltPowerTable table;
    expect(table.prepare(3.12F),
           "prepared felt power table is available for the model");
    auto configuration = makeFeltConfiguration();
    configuration.compressionPowerTable = &table;

    StulovFeltModel felt;
    expect(felt.prepare(configuration) ==
               physical_piano::physics::hammer::StulovFeltError::None,
           "felt model binds the immutable precomputed power table");
    if (!felt.isPrepared()) {
        return;
    }

    for (int step = 0; step <= 160; ++step) {
        const float compression = 0.05F + static_cast<float>(step) * 0.05F;
        const auto evaluation = felt.evaluate(compression, false);
        const float exactElastic =
            static_cast<float>(configuration.forceScaleN) *
            std::pow(compression,
                     static_cast<float>(configuration.compressionExponent));
        expect(static_cast<bool>(evaluation),
               "felt evaluation with a prepared table succeeds");
        expectNear(evaluation.elasticForceN, exactElastic,
                   std::abs(static_cast<double>(exactElastic)) * 3.0e-6,
                   "table-backed felt elastic force matches the FP32 power law");
    }

    const float outOfRangeCompression = 9.0F;
    const auto fallback = felt.evaluate(outOfRangeCompression, false);
    const float exactFallback =
        static_cast<float>(configuration.forceScaleN) *
        std::pow(outOfRangeCompression,
                 static_cast<float>(configuration.compressionExponent));
    expect(static_cast<bool>(fallback),
           "out-of-table-domain compression uses the exact pow fallback");
    expectNear(fallback.elasticForceN, exactFallback,
               std::abs(static_cast<double>(exactFallback)) * 3.0e-6,
               "out-of-domain fallback matches the FP32 power law");

    auto mismatchedConfiguration = configuration;
    mismatchedConfiguration.compressionExponent = 3.40;
    StulovFeltModel mismatched;
    expect(mismatched.prepare(mismatchedConfiguration) ==
               physical_piano::physics::hammer::StulovFeltError::InvalidExponent,
           "a table built for a different felt exponent is rejected");
}

void testStulovFeltLiteratureCalibrationAnchors() {
    using physical_piano::physics::hammer::StulovFeltCalibration;

    const auto a0 = StulovFeltCalibration::forMidiNote(21);
    const auto a3 = StulovFeltCalibration::forMidiNote(57);
    const auto a6 = StulovFeltCalibration::forMidiNote(93);
    expect(a0.has_value() && a3.has_value() && a6.has_value(),
           "Stulov A0/A3/A6 anchors are available");
    if (!a0 || !a3 || !a6) {
        return;
    }

    expectNear(a0->forceScaleN, 200600.0, 0.0, "A0 F0 matches Table II");
    expectNear(a0->compressionExponent, 2.95, 0.0, "A0 p matches Table II");
    expectNear(a0->relaxationTimeSeconds, 11.5e-6, 0.0,
               "A0 tau0 matches Table II");
    expectNear(a0->hysteresisRatio, 0.947, 0.0, "A0 epsilon matches Table II");
    expectNear(a0->stringDiameterM, 0.0049, 0.0, "A0 d matches Table I");
    expectNear(a0->hammerCrownRadiusM, 0.017, 0.0, "A0 crown radius matches");

    expectNear(a3->forceScaleN, 9430.0, 0.0, "A3 F0 matches Table II");
    expectNear(a3->compressionExponent, 3.40, 0.0, "A3 p matches Table II");
    expectNear(a3->relaxationTimeSeconds, 5.5e-6, 0.0,
               "A3 tau0 matches Table II");
    expectNear(a3->hysteresisRatio, 0.968, 0.0, "A3 epsilon matches Table II");
    expectNear(a3->stringDiameterM, 0.001075, 0.0, "A3 d matches Table I");
    expectNear(a3->hammerCrownRadiusM, 0.011, 0.0, "A3 crown radius matches");

    expectNear(a6->forceScaleN, 9310.0, 0.0, "A6 F0 matches Table II");
    expectNear(a6->compressionExponent, 3.12, 0.0, "A6 p matches Table II");
    expectNear(a6->relaxationTimeSeconds, 2.1e-6, 0.0,
               "A6 tau0 matches Table II");
    expectNear(a6->hysteresisRatio, 0.985, 0.0, "A6 epsilon matches Table II");
    expectNear(a6->stringDiameterM, 0.000875, 0.0, "A6 d matches Table I");
    expectNear(a6->hammerCrownRadiusM, 0.005, 0.0, "A6 crown radius matches");

    const auto middle = StulovFeltCalibration::forMidiNote(60);
    expect(middle.has_value(), "C4 Stulov values are interpolated");
    if (middle) {
        expect(middle->forceScaleN > 9310.0 && middle->forceScaleN < 9430.0,
               "C4 F0 lies between A3 and A6 literature anchors");
        expect(middle->compressionExponent > 3.12 &&
                   middle->compressionExponent < 3.40,
               "C4 exponent lies between A3 and A6 anchors");
        expect(middle->stringDiameterM > 0.000875 &&
                   middle->stringDiameterM < 0.001075,
               "C4 diameter lies between A3 and A6 anchors");
    }
    expect(!StulovFeltCalibration::forMidiNote(-1).has_value(),
           "negative MIDI note has no Stulov profile");
    expect(!StulovFeltCalibration::forMidiNote(128).has_value(),
           "MIDI note above 127 has no Stulov profile");
}

void testStulovConstantCompressionMemoryRelaxation() {
    using physical_piano::physics::hammer::StulovFeltModel;

    StulovFeltModel felt;
    const auto configuration = makeFeltConfiguration();
    expect(felt.prepare(configuration) ==
               physical_piano::physics::hammer::StulovFeltError::None,
           "Stulov felt configuration prepares");

    constexpr float compression = 0.4F;
    constexpr float timeStep = 0.0001F;
    constexpr int steps = 1000;
    for (int index = 0; index < steps; ++index) {
        expect(felt.advance(compression, compression, timeStep) ==
                   physical_piano::physics::hammer::StulovFeltError::None,
               "constant-compression FOH update succeeds");
    }

    const double target = std::pow(compression, configuration.compressionExponent);
    const double expected = target *
        (1.0 - std::exp(-steps * timeStep /
                        configuration.relaxationTimeSeconds));
    expectNear(felt.getMemoryState(), expected, 2.0e-13,
               "constant compression approaches the exact first-order memory response");
    expect(felt.isFinite(), "constant-compression felt memory remains finite");
}

void testStulovFirstOrderHoldRampUpdate() {
    using physical_piano::physics::hammer::StulovFeltModel;

    StulovFeltModel felt;
    const auto configuration = makeFeltConfiguration();
    expect(felt.prepare(configuration) ==
               physical_piano::physics::hammer::StulovFeltError::None,
           "Stulov felt prepares for FOH ramp test");

    constexpr float u0 = 0.1F;
    constexpr float u1 = 0.2F;
    constexpr float h = 0.001F;
    const double ratio = h / configuration.relaxationTimeSeconds;
    const double decay = std::exp(-ratio);
    const double g0 = std::pow(u0, configuration.compressionExponent);
    const double g1 = std::pow(u1, configuration.compressionExponent);
    const double expected =
        (1.0 - decay) * g0 +
        (1.0 - (1.0 - decay) / ratio) * (g1 - g0);

    expect(felt.advance(u0, u1, h) ==
               physical_piano::physics::hammer::StulovFeltError::None,
           "FOH ramp update succeeds");
    expectNear(felt.getMemoryState(), expected, 2.0e-15,
               "FOH ramp update matches the analytical memory equation");
}

void testStulovSmallStepRampIsStable() {
    using physical_piano::physics::hammer::StulovFeltModel;

    StulovFeltModel felt;
    const auto configuration = makeFeltConfiguration();
    expect(felt.prepare(configuration) ==
               physical_piano::physics::hammer::StulovFeltError::None,
           "Stulov felt prepares for a very small time-step test");

    constexpr float u0 = 0.2F;
    constexpr float u1 = 0.5F;
    constexpr float h = 1.0e-12F;
    const double ratio = h / configuration.relaxationTimeSeconds;
    const double rampWeight = ratio *
        (0.5 + ratio * (-1.0 / 6.0 +
            ratio * (1.0 / 24.0 - ratio / 120.0)));
    const double decay = std::exp(-ratio);
    const double g0 = std::pow(u0, configuration.compressionExponent);
    const double g1 = std::pow(u1, configuration.compressionExponent);
    const double expected = -std::expm1(-ratio) * g0 +
                            rampWeight * (g1 - g0);

    expect(felt.advance(u0, u1, h) ==
               physical_piano::physics::hammer::StulovFeltError::None,
           "very small FOH ramp time step is accepted");
    expectNear(felt.getMemoryState(), expected, 1.0e-20,
               "small-step FOH ramp coefficient remains cancellation-safe");
    expect(std::isfinite(decay), "small-step decay coefficient remains finite");
}

void testStulovForceAndDissipationRemainNonnegative() {
    using physical_piano::physics::hammer::StulovFeltModel;

    StulovFeltModel felt;
    expect(felt.prepare(makeFeltConfiguration()) ==
               physical_piano::physics::hammer::StulovFeltError::None,
           "Stulov felt prepares for passivity test");

    constexpr std::array<float, 8U> compressionPath{
        0.0F, 0.05F, 0.1F, 0.2F, 0.4F, 0.7F, 0.3F, 0.0F
    };

    for (std::size_t index = 0U; index + 1U < compressionPath.size(); ++index) {
        const auto evaluation = felt.evaluate(compressionPath[index]);
        expect(static_cast<bool>(evaluation),
               "Stulov force and energy evaluation succeeds");
        if (evaluation) {
            expect(evaluation.contactForceN >= 0.0,
                   "unilateral contact force never becomes tensile");
            expect(evaluation.dissipationRatePerNormalizedUnitW >= 0.0,
                   "Stulov dissipation rate is nonnegative");
            expect(evaluation.storedFreeEnergyPerNormalizedUnit >= 0.0,
                   "candidate felt free energy remains nonnegative");
        }
        expect(felt.advance(compressionPath[index],
                            compressionPath[index + 1U],
                            0.0002F) ==
                   physical_piano::physics::hammer::StulovFeltError::None,
               "compression path advances felt memory");
    }

    const auto separated = felt.evaluate(0.0F);
    expect(static_cast<bool>(separated), "separated felt state evaluates");
    if (separated) {
        expectNear(separated.contactForceN, 0.0, 0.0,
                   "open contact carries no tensile force");
    }
}

void testStulovInvalidInputsAndMemoryReset() {
    using physical_piano::physics::hammer::StulovFeltError;
    using physical_piano::physics::hammer::StulovFeltModel;

    StulovFeltModel felt;
    auto configuration = makeFeltConfiguration();
    configuration.relaxationTimeSeconds = 0.0;
    expect(felt.prepare(configuration) == StulovFeltError::InvalidRelaxationTime,
           "zero relaxation time is rejected");

    configuration = makeFeltConfiguration();
    expect(felt.prepare(configuration) == StulovFeltError::None,
           "valid felt configuration is accepted after invalid configuration");
    expect(felt.advance(0.2F, 0.4F, 0.001F) == StulovFeltError::None,
           "felt memory can be excited");
    expect(felt.getMemoryState() > 0.0, "felt memory state becomes positive");
    felt.resetState();
    expectNear(felt.getMemoryState(), 0.0, 0.0,
               "memory-only reset retains model configuration and clears z");
    expect(felt.isPrepared(), "memory-only reset leaves model prepared");

    expect(felt.advance(-0.1F, 0.1F, 0.001F) == StulovFeltError::InvalidCompression,
           "negative normalized compression is rejected");
    expect(felt.advance(0.1F, 0.1F, 0.0F) == StulovFeltError::InvalidTimeStep,
           "zero time step is rejected");
    expect(felt.isFinite(), "invalid input does not poison felt memory");
}

struct ThreeStringFixture final {
    std::array<physical_piano::physics::string::StringModalModel, 3U> models{};
    std::array<physical_piano::physics::string::StringModalModel*, 3U> pointers{};
    std::array<physical_piano::physics::hammer::StulovFeltConfiguration, 3U> felt{};
    std::array<float, 3U> compressionScalesM{};
    float crownRadiusM{};
    bool valid{};

    void rebindPointers() noexcept {
        for (std::size_t index = 0U; index < models.size(); ++index) {
            pointers[index] = &models[index];
        }
    }
};

[[nodiscard]] ThreeStringFixture makeThreeStringFixture() {
    using physical_piano::calibration::PianoScale;
    using physical_piano::physics::string::StringModalConfiguration;
    using physical_piano::physics::string::StringPhysicalParameters;

    ThreeStringFixture fixture;
    const auto* c4 = PianoScale::findEstoniaByMidiNote(60);
    const auto profile =
        physical_piano::physics::hammer::StulovFeltCalibration::forMidiNote(60);
    if (c4 == nullptr || c4->stringsPerNote != 3U || !profile.has_value()) {
        return fixture;
    }

    fixture.crownRadiusM = static_cast<float>(profile->hammerCrownRadiusM);
    const double strikePositionRatio =
        c4->hammerStrikeDistanceFromNearEndM / c4->speakingLengthM;
    for (std::size_t index = 0U; index < fixture.models.size(); ++index) {
        const auto parameters =
            StringPhysicalParameters::fromNominalCourseRecord(
                *c4, static_cast<std::uint8_t>(index));
        if (!parameters.has_value()) {
            return fixture;
        }

        const StringModalConfiguration configuration{
            48000.0,
            32U,
            0.000306,
            0.8,
            1.0e-5,
            strikePositionRatio,
            strikePositionRatio
        };
        const auto error = fixture.models[index].prepare(*parameters, configuration);
        if (error != physical_piano::physics::string::StringModalError::None) {
            return fixture;
        }

        fixture.pointers[index] = &fixture.models[index];
        fixture.compressionScalesM[index] = static_cast<float>(profile->stringDiameterM);
        fixture.felt[index] = {
            profile->forceScaleN,
            profile->compressionExponent,
            profile->relaxationTimeSeconds,
            profile->hysteresisRatio
        };
    }

    fixture.valid = true;
    return fixture;
}

void testOneHammerCouplesThreeIndependentStrings() {
    using physical_piano::physics::hammer::SharedHammerError;
    using physical_piano::physics::hammer::SharedHammerUnisonCoupler;

    auto fixture = makeThreeStringFixture();
    fixture.rebindPointers();
    expect(fixture.valid, "C4 three-string modal fixture prepares");
    if (!fixture.valid) {
        return;
    }

    SharedHammerUnisonCoupler coupler;
    expect(coupler.prepare(
               0.010F,
               fixture.crownRadiusM,
               std::span<const float>(
                   fixture.compressionScalesM.data(),
                   fixture.compressionScalesM.size()),
               std::span<physical_piano::physics::string::StringModalModel* const>(
                   fixture.pointers.data(), fixture.pointers.size()),
               std::span<const physical_piano::physics::hammer::StulovFeltConfiguration>(
                   fixture.felt.data(), fixture.felt.size())) ==
               SharedHammerError::None,
           "one shared crowned hammer prepares against three separate strings");
    expect(coupler.getStringCount() == 3U,
           "unison course retains three separate string states");
    expect(coupler.trigger(0.15F) == SharedHammerError::None,
           "one hammer strike starts the shared hammer state");

    bool observedContact = false;
    bool observedThreeWayForce = false;
    bool observedFiniteWidth = false;
    physical_piano::physics::hammer::SharedHammerSample sample;

    for (int index = 0; index < 1200 && coupler.isActive(); ++index) {
        sample = coupler.processSample();
        if (!sample) {
            std::cerr << "Hammer sample failure at step " << index
                      << ", error=" << static_cast<int>(sample.error)
                      << ", hammerPosition=" << coupler.getHammerPositionM()
                      << ", hammerVelocity=" << coupler.getHammerVelocityMPerSecond()
                      << ", couplerFinite=" << (coupler.isFinite() ? "true" : "false")
                      << '\n';
            expect(false,
                   "shared hammer/string sample advances without numerical failure");
            break;
        }

        const double forceSum =
            sample.stringContactForcesN[0] +
            sample.stringContactForcesN[1] +
            sample.stringContactForcesN[2];
        expectNear(sample.totalContactForceN, forceSum,
                   std::max(1.0e-12, forceSum * 1.0e-12),
                   "shared hammer reaction equals sum of individual string contact forces");
        expectNear(sample.hammerAccelerationMPerSecondSquared,
                   -sample.totalContactForceN / 0.010,
                   std::max(1.0e-10,
                            std::abs(sample.hammerAccelerationMPerSecondSquared) * 1.0e-12),
                   "one hammer mass receives the total unison contact reaction");

        if (sample.activeContactCount > 0U) {
            observedContact = true;
        }
        if (sample.activeContactCount == 3U) {
            observedThreeWayForce = true;
        }
        for (std::size_t stringIndex = 0U;
             stringIndex < sample.stringCount;
             ++stringIndex) {
            const double width = sample.stringContactHalfWidthsM[stringIndex];
            expect(width >= 0.0 &&
                       width <= fixture.crownRadiusM + 1.0e-15,
                   "contact half-width does not exceed the crown radius");
            if (sample.stringContactForcesN[stringIndex] > 0.0 && width > 0.0) {
                observedFiniteWidth = true;
            }
        }

        expect(std::isfinite(sample.storedMechanicalEnergyJ) &&
                   sample.storedMechanicalEnergyJ >= 0.0,
               "coupled mechanical and felt stored energy remains finite");
        expect(std::isfinite(sample.energyBalanceResidualJ),
               "discrete energy-balance residual remains finite");
        expect(sample.dissipatedEnergyJ >= 0.0,
               "accumulated felt dissipation remains nonnegative");
    }

    expect(observedContact, "hammer makes contact with the string course");
    expect(observedThreeWayForce,
           "the shared hammer transmits force to all three unison strings");
    expect(observedFiniteWidth,
           "crown indentation produces finite nonzero contact width");
    for (const auto& stringModel : fixture.models) {
        expect(stringModel.getStoredEnergyJ() > 0.0,
               "each independent unison string receives vibrational energy");
        expect(stringModel.isFinite(),
               "each unison string remains numerically finite");
    }
    expect(coupler.isFinite(), "shared hammer and all felt states remain finite");
}

void testRuntimePathSkipsDiagnosticsWithoutChangingDynamics() {
    using physical_piano::physics::hammer::SharedHammerError;
    using physical_piano::physics::hammer::SharedHammerUnisonCoupler;

    auto diagnosticFixture = makeThreeStringFixture();
    auto runtimeFixture = makeThreeStringFixture();
    auto collapsedFixture = makeThreeStringFixture();
    diagnosticFixture.rebindPointers();
    runtimeFixture.rebindPointers();
    collapsedFixture.rebindPointers();
    expect(diagnosticFixture.valid && runtimeFixture.valid && collapsedFixture.valid,
           "paired fixtures prepare for diagnostic-path equivalence");
    if (!diagnosticFixture.valid || !runtimeFixture.valid || !collapsedFixture.valid) {
        return;
    }

    const auto prepareCoupler = [](SharedHammerUnisonCoupler& coupler,
                                   ThreeStringFixture& fixture,
                                   bool diagnostics,
                                   bool mirrorEquivalentStringStates) {
        return coupler.prepare(
            0.010F,
            fixture.crownRadiusM,
            std::span<const float>(
                fixture.compressionScalesM.data(),
                fixture.compressionScalesM.size()),
            std::span<physical_piano::physics::string::StringModalModel* const>(
                fixture.pointers.data(), fixture.pointers.size()),
            std::span<const physical_piano::physics::hammer::StulovFeltConfiguration>(
                fixture.felt.data(), fixture.felt.size()),
            diagnostics,
            mirrorEquivalentStringStates);
    };

    SharedHammerUnisonCoupler diagnosticCoupler;
    SharedHammerUnisonCoupler runtimeCoupler;
    SharedHammerUnisonCoupler collapsedCoupler;
    expect(prepareCoupler(diagnosticCoupler, diagnosticFixture, true, true) ==
               SharedHammerError::None,
           "diagnostic hammer prepares");
    expect(prepareCoupler(runtimeCoupler, runtimeFixture, false, true) ==
               SharedHammerError::None,
           "real-time hammer prepares with state mirroring enabled");
    expect(prepareCoupler(collapsedCoupler, collapsedFixture, false, false) ==
               SharedHammerError::None,
           "private voice path prepares with representative-only state updates");
    if (!diagnosticCoupler.isPrepared() || !runtimeCoupler.isPrepared() ||
        !collapsedCoupler.isPrepared()) {
        return;
    }
    expect(!diagnosticCoupler.usesEquivalentStringFastPath(),
           "energy-diagnostic reference retains independent string transitions");
    expect(runtimeCoupler.usesEquivalentStringFastPath(),
           "identical runtime unison strings select the representative-state path");
    expect(collapsedCoupler.usesEquivalentStringFastPath(),
           "collapsed private voice course retains the exact-equivalence fast path");

    expect(diagnosticCoupler.trigger(0.15F) == SharedHammerError::None &&
               runtimeCoupler.trigger(0.15F) == SharedHammerError::None &&
               collapsedCoupler.trigger(0.15F) == SharedHammerError::None,
           "both hammer instances receive identical initial strikes");

    for (int sampleIndex = 0;
         sampleIndex < 1500 &&
             diagnosticCoupler.isActive() && runtimeCoupler.isActive() &&
             collapsedCoupler.isActive();
         ++sampleIndex) {
        const auto diagnostic = diagnosticCoupler.processSample();
        const auto runtime = runtimeCoupler.processSample();
        const auto collapsed = collapsedCoupler.processSample();
        expect(static_cast<bool>(diagnostic) && static_cast<bool>(runtime) &&
                   static_cast<bool>(collapsed),
               "diagnostic and real-time paths both advance successfully");
        if (!diagnostic || !runtime || !collapsed) {
            break;
        }

        expectNear(collapsed.hammerPositionM, diagnostic.hammerPositionM,
                   1.0e-14,
                   "collapsed course preserves hammer position");
        expectNear(collapsed.hammerVelocityMPerSecond,
                   diagnostic.hammerVelocityMPerSecond,
                   1.0e-14,
                   "collapsed course preserves hammer velocity");
        expectNear(collapsed.totalContactForceN, diagnostic.totalContactForceN,
                   std::max(1.0e-10, diagnostic.totalContactForceN * 1.0e-12),
                   "collapsed course preserves total contact force");
        expect(collapsed.activeContactCount == diagnostic.activeContactCount,
               "collapsed course preserves active contact count");
        expectNear(runtime.hammerPositionM, diagnostic.hammerPositionM,
                   1.0e-14,
                   "disabling diagnostics preserves hammer position");
        expectNear(runtime.hammerVelocityMPerSecond,
                   diagnostic.hammerVelocityMPerSecond,
                   1.0e-14,
                   "disabling diagnostics preserves hammer velocity");
        expectNear(runtime.totalContactForceN, diagnostic.totalContactForceN,
                   std::max(1.0e-10, diagnostic.totalContactForceN * 1.0e-12),
                   "disabling diagnostics preserves total contact force");
        expect(runtime.activeContactCount == diagnostic.activeContactCount,
               "disabling diagnostics preserves active contact count");
        expect(!runtime.energyDiagnosticsAvailable,
               "real-time samples explicitly mark energy diagnostics unavailable");
        expect(diagnostic.energyDiagnosticsAvailable,
               "diagnostic samples explicitly mark energy diagnostics available");
        expect(runtime.storedMechanicalEnergyJ == 0.0 &&
                   runtime.dissipatedEnergyJ == 0.0 &&
                   runtime.energyBalanceResidualJ == 0.0,
               "disabled diagnostic fields are left at their documented zero values");

        for (std::size_t index = 0U; index < diagnostic.stringCount; ++index) {
            expectNear(runtime.stringContactForcesN[index],
                       diagnostic.stringContactForcesN[index],
                       std::max(1.0e-10,
                                diagnostic.stringContactForcesN[index] * 1.0e-12),
                       "disabling diagnostics preserves per-string contact force");
            expectNear(runtime.stringObservationVelocitiesMPerSecond[index],
                       diagnostic.stringObservationVelocitiesMPerSecond[index],
                       1.0e-14,
                       "real-time result returns the same string observation velocity");
            expectNear(collapsed.stringContactForcesN[index],
                       diagnostic.stringContactForcesN[index],
                       std::max(1.0e-10,
                                diagnostic.stringContactForcesN[index] * 1.0e-12),
                       "collapsed course preserves per-string contact force");
            expectNear(collapsed.stringObservationVelocitiesMPerSecond[index],
                       diagnostic.stringObservationVelocitiesMPerSecond[index],
                       1.0e-14,
                       "collapsed course repeats representative observation for every string");
            expectNear(
                runtimeFixture.models[index].getObservationDisplacementM(),
                diagnosticFixture.models[index].getObservationDisplacementM(),
                1.0e-14,
                "disabling diagnostics preserves string displacement");
            expectNear(
                runtimeFixture.models[index].getObservationVelocityMPerSecond(),
                diagnosticFixture.models[index].getObservationVelocityMPerSecond(),
                1.0e-14,
                "disabling diagnostics preserves string velocity");
            if (index > 0U) {
                expect(runtimeFixture.models[index].hasSamePreparedConfigurationAndState(
                           runtimeFixture.models[0]),
                       "mirrored runtime modal state remains synchronized across unison strings");
                expectNear(collapsedFixture.models[index].getObservationDisplacementM(),
                           0.0, 1.0e-15,
                           "collapsed path leaves redundant modal displacement storage untouched");
                expectNear(collapsedFixture.models[index].getObservationVelocityMPerSecond(),
                           0.0, 1.0e-15,
                           "collapsed path leaves redundant modal velocity storage untouched");
            }
        }
        expect(collapsedCoupler.isFinite(),
               "collapsed representative course remains numerically finite");
    }

    if (!diagnosticCoupler.isActive() && !runtimeCoupler.isActive() &&
        !collapsedCoupler.isActive()) {
        constexpr float damperScale = 0.9995F;
        for (int sampleIndex = 0; sampleIndex < 256; ++sampleIndex) {
            float diagnosticVelocity = 0.0F;
            bool diagnosticOk = true;
            for (auto& model : diagnosticFixture.models) {
                const auto sample = model.processSample(0.0F, 0.0F, false, false);
                if (!sample) {
                    diagnosticOk = false;
                    break;
                }
                diagnosticVelocity += sample.velocityMPerSecond;
                if (model.scaleState(damperScale) !=
                    physical_piano::physics::string::StringModalError::None) {
                    diagnosticOk = false;
                    break;
                }
            }

            const auto representative = runtimeFixture.models[0].processSample(
                0.0F, 0.0F, false, false);
            bool runtimeOk = static_cast<bool>(representative);
            if (runtimeOk) {
                float runtimeVelocity = 0.0F;
                for (std::size_t index = 0U; index < runtimeFixture.models.size(); ++index) {
                    runtimeVelocity += representative.velocityMPerSecond;
                    if (index > 0U &&
                        !runtimeFixture.models[index].copyStateFromKnownEquivalent(
                            runtimeFixture.models[0])) {
                        runtimeOk = false;
                        break;
                    }
                }
                if (runtimeOk) {
                    runtimeOk = runtimeFixture.models[0].scaleState(damperScale) ==
                        physical_piano::physics::string::StringModalError::None;
                    for (std::size_t index = 1U;
                         runtimeOk && index < runtimeFixture.models.size(); ++index) {
                        runtimeOk = runtimeFixture.models[index].copyStateFromKnownEquivalent(
                            runtimeFixture.models[0]);
                    }
                }
                diagnosticVelocity *= damperScale;
                runtimeVelocity *= damperScale;
                expectNear(runtimeVelocity, diagnosticVelocity, 1.0e-14,
                           "representative free ringing and damper decay preserve the course output");
            }
            const auto collapsedRepresentative = collapsedFixture.models[0].processSample(
                0.0F, 0.0F, false, false);
            bool collapsedOk = static_cast<bool>(collapsedRepresentative);
            float collapsedVelocity = 0.0F;
            if (collapsedOk) {
                for (std::size_t index = 0U;
                     index < collapsedFixture.models.size(); ++index) {
                    collapsedVelocity += collapsedRepresentative.velocityMPerSecond;
                }
                collapsedOk = collapsedFixture.models[0].scaleState(damperScale) ==
                    physical_piano::physics::string::StringModalError::None;
            }
            expectNear(collapsedVelocity * damperScale, diagnosticVelocity, 1.0e-14,
                       "collapsed free ringing and damper decay preserve course output");
            expect(diagnosticOk && runtimeOk && collapsedOk,
                   "free-ringing and damper state updates remain valid");
            for (std::size_t index = 1U; index < runtimeFixture.models.size(); ++index) {
                expect(runtimeFixture.models[index].hasSamePreparedConfigurationAndState(
                           runtimeFixture.models[0]),
                       "free-ringing damper decay keeps mirrored modal states synchronized");
                expectNear(collapsedFixture.models[index].getObservationDisplacementM(),
                           0.0, 1.0e-15,
                           "collapsed free-ringing does not update redundant modal state");
            }
        }
    }
}

void testEquivalentCourseFastPathRejectsMismatchedStateOrFelt() {
    using physical_piano::physics::hammer::SharedHammerError;
    using physical_piano::physics::hammer::SharedHammerUnisonCoupler;

    auto stateFixture = makeThreeStringFixture();
    stateFixture.rebindPointers();
    expect(stateFixture.valid, "state-mismatch fixture prepares");
    if (!stateFixture.valid) {
        return;
    }
    expect(stateFixture.models[1].hasSamePreparedConfigurationAndState(
               stateFixture.models[0]),
           "nominally identical strings begin with matching modal states");
    const auto changedState = stateFixture.models[1].processSample(0.25F);
    expect(static_cast<bool>(changedState),
           "one string accepts a perturbing force for the mismatch test");
    expect(!stateFixture.models[1].hasSamePreparedConfigurationAndState(
               stateFixture.models[0]),
           "different modal history prevents equivalence certification");

    SharedHammerUnisonCoupler stateMismatchCoupler;
    expect(stateMismatchCoupler.prepare(
               0.010F, stateFixture.crownRadiusM,
               std::span<const float>(stateFixture.compressionScalesM.data(), 3U),
               std::span<physical_piano::physics::string::StringModalModel* const>(
                   stateFixture.pointers.data(), 3U),
               std::span<const physical_piano::physics::hammer::StulovFeltConfiguration>(
                   stateFixture.felt.data(), 3U), false) == SharedHammerError::None,
           "coupler accepts a course whose strings have different modal histories");
    expect(!stateMismatchCoupler.usesEquivalentStringFastPath(),
           "a state mismatch safely selects independent string processing");

    expect(stateFixture.models[1].copyStateFrom(stateFixture.models[0]),
           "checked state synchronization accepts an exactly matching configuration");
    expect(stateFixture.models[1].hasSamePreparedConfigurationAndState(
               stateFixture.models[0]),
           "checked state synchronization restores exact modal equivalence");

    auto feltFixture = makeThreeStringFixture();
    feltFixture.rebindPointers();
    expect(feltFixture.valid, "felt-mismatch fixture prepares");
    if (!feltFixture.valid) {
        return;
    }
    feltFixture.felt[1].forceScaleN += 1.0;
    SharedHammerUnisonCoupler feltMismatchCoupler;
    expect(feltMismatchCoupler.prepare(
               0.010F, feltFixture.crownRadiusM,
               std::span<const float>(feltFixture.compressionScalesM.data(), 3U),
               std::span<physical_piano::physics::string::StringModalModel* const>(
                   feltFixture.pointers.data(), 3U),
               std::span<const physical_piano::physics::hammer::StulovFeltConfiguration>(
                   feltFixture.felt.data(), 3U), false) == SharedHammerError::None,
           "coupler accepts individually calibrated felt configurations");
    expect(!feltMismatchCoupler.usesEquivalentStringFastPath(),
           "different per-string felt calibration prevents aggregation");
}

void testSharedHammerRejectsInvalidConfiguration() {
    using physical_piano::physics::hammer::SharedHammerError;
    using physical_piano::physics::hammer::SharedHammerUnisonCoupler;

    auto fixture = makeThreeStringFixture();
    fixture.rebindPointers();
    expect(fixture.valid, "fixture prepares for invalid coupler tests");
    if (!fixture.valid) {
        return;
    }

    SharedHammerUnisonCoupler coupler;
    const auto stringSpan =
        std::span<physical_piano::physics::string::StringModalModel* const>(
            fixture.pointers.data(), fixture.pointers.size());
    const auto feltSpan =
        std::span<const physical_piano::physics::hammer::StulovFeltConfiguration>(
            fixture.felt.data(), fixture.felt.size());
    const auto scaleSpan =
        std::span<const float>(
            fixture.compressionScalesM.data(),
            fixture.compressionScalesM.size());

    expect(coupler.prepare(
               0.01F, -0.001F, scaleSpan, stringSpan, feltSpan) ==
               SharedHammerError::InvalidCrownRadius,
           "negative crown radius is rejected");
    auto invalidScales = fixture.compressionScalesM;
    invalidScales[1] = 0.0F;
    expect(coupler.prepare(
               0.01F, fixture.crownRadiusM,
               std::span<const float>(invalidScales.data(), invalidScales.size()),
               stringSpan, feltSpan) ==
               SharedHammerError::InvalidCompressionScale,
           "a zero per-string compression scale is rejected");

    expect(coupler.prepare(0.0F, 0.001F, stringSpan, feltSpan) ==
               SharedHammerError::InvalidHammerMass,
           "zero hammer mass is rejected");
    expect(coupler.prepare(0.01F, 0.0F, stringSpan, feltSpan) ==
               SharedHammerError::InvalidCompressionScale,
           "zero compression scale is rejected");
    expect(coupler.prepare(0.01F, 0.001F, stringSpan.first(2U), feltSpan) ==
               SharedHammerError::InvalidStringCount,
           "mismatched unison and felt counts are rejected");

    const std::array<physical_piano::physics::string::StringModalModel*, 2U>
        duplicateStrings{fixture.pointers[0], fixture.pointers[0]};
    expect(coupler.prepare(
               0.01F,
               0.001F,
               std::span<physical_piano::physics::string::StringModalModel* const>(
                   duplicateStrings.data(), duplicateStrings.size()),
               feltSpan.first(2U)) == SharedHammerError::InvalidStringPointer,
           "one string state cannot be counted twice in a unison course");

    expect(coupler.prepare(0.01F, 0.001F, stringSpan, feltSpan) ==
               SharedHammerError::None,
           "valid shared hammer configuration succeeds after invalid inputs");
    expect(coupler.trigger(0.0F) == SharedHammerError::InvalidInitialVelocity,
           "zero initial hammer velocity is rejected");
    expect(!coupler.isActive(),
           "invalid hammer trigger does not activate the coupler");
    expect(coupler.trigger(std::numeric_limits<float>::max()) ==
               SharedHammerError::NumericalFailure,
           "initial hammer kinetic-energy overflow is rejected");
    expect(!coupler.isActive(),
           "overflowing hammer trigger leaves the coupler inactive");
}

} // namespace

int main() {
    testHammerCrownGeometryAndKeyInterpolation();
    testStulovFeltPowerTableAccuracy();
    testStulovFeltUsesPreparedPowerTable();
    testStulovFeltLiteratureCalibrationAnchors();
    testStulovConstantCompressionMemoryRelaxation();
    testStulovFirstOrderHoldRampUpdate();
    testStulovSmallStepRampIsStable();
    testStulovForceAndDissipationRemainNonnegative();
    testStulovInvalidInputsAndMemoryReset();
    testOneHammerCouplesThreeIndependentStrings();
    testRuntimePathSkipsDiagnosticsWithoutChangingDynamics();
    testEquivalentCourseFastPathRejectsMismatchedStateOrFelt();
    testSharedHammerRejectsInvalidConfiguration();

    if (failures != 0) {
        std::cerr << failures << " hammer interaction test(s) failed.\n";
        return 1;
    }

    std::cout << "All hammer interaction tests passed.\n";
    return 0;
}
