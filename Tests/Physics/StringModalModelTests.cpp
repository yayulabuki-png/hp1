#include "../../Source/Calibration/PianoScale.h"
#include "../../Source/Physics/String/InharmonicityModel.h"
#include "../../Source/Physics/String/PianoStringLoss.h"
#include "../../Source/Physics/String/StringModalModel.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iostream>
#include <limits>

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

[[nodiscard]] physical_piano::physics::string::StringPhysicalParameters makeA0() {
    const auto* record =
        physical_piano::calibration::PianoScale::findEstoniaByMidiNote(21);
    if (record == nullptr) {
        return {};
    }

    const auto parameters =
        physical_piano::physics::string::StringPhysicalParameters::
            fromNominalCourseRecord(*record, 0U);
    return parameters.value_or(
        physical_piano::physics::string::StringPhysicalParameters{});
}

[[nodiscard]] physical_piano::physics::string::StringModalConfiguration
makeConfiguration(double sampleRateHz) {
    return {
        sampleRateHz,
        64U,
        0.000639,
        0.8,
        1.0e-5,
        0.125,
        0.37
    };
}

void testAllSupportedSampleRates() {
    using physical_piano::physics::string::StringModalModel;
    const auto parameters = makeA0();
    expect(parameters.isValid(), "Estonia A0 nominal string parameters are valid");

    constexpr double sampleRates[] = {44100.0, 48000.0, 96000.0, 192000.0};
    std::size_t previousModeCount = 0U;

    for (const double sampleRate : sampleRates) {
        StringModalModel model;
        const auto error = model.prepare(parameters, makeConfiguration(sampleRate));
        expect(error == physical_piano::physics::string::StringModalError::None,
               "modal model prepares at each supported sample rate");
        expect(model.isPrepared(), "modal model reports prepared state");
        expect(model.getActiveModeCount() > 0U,
               "at least one mode remains below the guarded Nyquist frequency");
        expect(model.getActiveModeCount() <= StringModalModel::maximumModeCount,
               "active mode count never exceeds fixed storage");

        for (std::size_t mode = 0U; mode < model.getActiveModeCount(); ++mode) {
            const double frequency = model.getModeFrequencyHz(mode);
            expect(std::isfinite(frequency) && frequency > 0.0,
                   "prepared modal frequency is finite and positive");
            expect(frequency < 0.45 * sampleRate,
                   "prepared modal frequency stays below Nyquist guard");
            if (mode > 0U) {
                expect(frequency > model.getModeFrequencyHz(mode - 1U),
                       "stiff-string modal frequencies increase with mode number");
            }
        }

        expect(model.isFinite(), "prepared model has finite state");
        expectNear(model.getSampleRateHz(), sampleRate, 0.0,
                   "configured sample rate is retained");

        if (previousModeCount != 0U) {
            expect(model.getActiveModeCount() >= previousModeCount,
                   "higher sample rates do not remove previously representable modes");
        }
        previousModeCount = model.getActiveModeCount();
    }
}

void testProjectionFreeZeroForcePathPreservesDynamics() {
    using physical_piano::physics::string::StringModalError;
    using physical_piano::physics::string::StringModalModel;

    const auto parameters = makeA0();
    StringModalModel freePath;
    StringModalModel referencePath;
    const auto configuration = makeConfiguration(48000.0);
    expect(freePath.prepare(parameters, configuration) == StringModalError::None,
           "free-ringing modal model prepares");
    expect(referencePath.prepare(parameters, configuration) == StringModalError::None,
           "reference modal model prepares");
    if (!freePath.isPrepared() || !referencePath.isPrepared()) {
        return;
    }

    constexpr float strikeForce = 950.0F;
    constexpr float contactWidth = 0.0015F;
    const auto actualStrike =
        freePath.processSample(strikeForce, contactWidth, false, false);
    const auto referenceStrike =
        referencePath.processSample(strikeForce, contactWidth, false, false);
    expect(static_cast<bool>(actualStrike) && static_cast<bool>(referenceStrike),
           "both modal models receive the same finite-width strike");
    if (!actualStrike || !referenceStrike) {
        return;
    }

    for (int step = 0; step < 64; ++step) {
        const auto actual = freePath.processSample(
            0.0F, contactWidth, false, false);
        const auto expected = referencePath.processSample(
            0.0F, contactWidth, false, true);
        expect(static_cast<bool>(actual) && static_cast<bool>(expected),
               "free-ringing and projection-reference samples remain valid");
        if (!actual || !expected) {
            return;
        }
        expectNear(actual.displacementM, expected.displacementM, 1.0e-7,
                   "free-ringing path preserves observation displacement");
        expectNear(actual.velocityMPerSecond, expected.velocityMPerSecond, 1.0e-7,
                   "free-ringing path preserves observation velocity");
    }
}

void testModeFrequencyMatchesStiffStringEquation() {
    using physical_piano::physics::string::InharmonicityModel;
    using physical_piano::physics::string::StringModalModel;

    const auto parameters = makeA0();
    StringModalModel model;
    const auto configuration = makeConfiguration(96000.0);
    const auto error = model.prepare(parameters, configuration);

    expect(error == physical_piano::physics::string::StringModalError::None,
           "model prepares for analytic frequency comparison");
    if (error != physical_piano::physics::string::StringModalError::None) {
        return;
    }

    const auto flexuralFundamental =
        InharmonicityModel::calculateFlexuralFundamentalHz(
            parameters.speakingLengthM,
            parameters.tensionN,
            parameters.linearDensityKgPerM);
    expect(static_cast<bool>(flexuralFundamental),
           "flexural fundamental is available for analytic comparison");
    if (!flexuralFundamental) {
        return;
    }

    for (unsigned int partial = 1U;
         partial <= static_cast<unsigned int>(model.getActiveModeCount());
         ++partial) {
        const auto expected =
            InharmonicityModel::calculatePartialFrequencyFromFlexuralFundamentalHz(
                flexuralFundamental.value,
                configuration.inharmonicityB,
                partial);
        expect(static_cast<bool>(expected),
               "analytic stiff-string partial calculation succeeds");
        if (expected) {
            expectNear(model.getModeFrequencyHz(partial - 1U),
                       expected.value,
                       expected.value * 1.0e-13,
                       "modal frequency exactly follows configured stiff-string equation");
        }
    }
}

void testExcitationAndFreeDecayEnergy() {
    using physical_piano::physics::string::StringModalModel;

    const auto parameters = makeA0();
    StringModalModel model;
    const auto error = model.prepare(parameters, makeConfiguration(48000.0));
    expect(error == physical_piano::physics::string::StringModalError::None,
           "model prepares for excitation test");
    if (error != physical_piano::physics::string::StringModalError::None) {
        return;
    }

    auto sample = model.processSample(1200.0);
    expect(static_cast<bool>(sample), "finite hammer force advances the model");
    expect(sample.storedEnergyJ > 0.0, "finite excitation injects modal energy");
    expect(std::isfinite(sample.displacementM),
           "observed displacement remains finite after excitation");
    expect(std::isfinite(sample.forcePointVelocityMPerSecond),
           "force-point velocity remains finite after excitation");

    double previousEnergy = sample.storedEnergyJ;
    for (int index = 0; index < 12000; ++index) {
        sample = model.processSample(0.0);
        expect(static_cast<bool>(sample),
               "unforced modal state advances without numerical failure");
        expect(sample.storedEnergyJ <= previousEnergy +
                   std::max(1.0e-18, previousEnergy * 1.0e-11),
               "free-decay stored energy does not increase beyond roundoff tolerance");
        previousEnergy = sample.storedEnergyJ;
    }

    expect(model.isFinite(), "free-decay state remains finite");
    expectNear(model.getStoredEnergyJ(), previousEnergy,
               std::max(1.0e-18, previousEnergy * 1.0e-11),
               "stored-energy accessor agrees with final sample energy");

    model.reset();
    expectNear(model.getStoredEnergyJ(), 0.0, 0.0,
               "reset clears all modal displacement and velocity");
}

void testCriticalAndOverdampedTransitions() {
    using physical_piano::physics::string::InharmonicityModel;
    using physical_piano::physics::string::StringModalModel;

    const auto parameters = makeA0();
    const auto flexuralFundamental =
        InharmonicityModel::calculateFlexuralFundamentalHz(
            parameters.speakingLengthM,
            parameters.tensionN,
            parameters.linearDensityKgPerM);
    expect(static_cast<bool>(flexuralFundamental),
           "flexural fundamental is available for damping-regime setup");
    if (!flexuralFundamental) {
        return;
    }

    constexpr double inharmonicityB = 0.000639;
    constexpr double twoPi = 6.283185307179586476925286766559;
    const double firstModeHz =
        flexuralFundamental.value * std::sqrt(1.0 + inharmonicityB);
    const double firstModeAngularFrequency = twoPi * firstModeHz;

    for (const double dampingMultiplier : {1.0, 4.0}) {
        auto configuration = makeConfiguration(48000.0);
        configuration.requestedModeCount = 1U;
        configuration.inharmonicityB = inharmonicityB;
        configuration.sigma0PerSecond =
            dampingMultiplier * firstModeAngularFrequency;
        configuration.sigma1M2PerSecond = 0.0;

        StringModalModel model;
        const auto error = model.prepare(parameters, configuration);
        expect(error == physical_piano::physics::string::StringModalError::None,
               "critical or overdamped one-mode configuration prepares");
        if (error != physical_piano::physics::string::StringModalError::None) {
            continue;
        }

        auto sample = model.processSample(200.0);
        expect(static_cast<bool>(sample) && sample.storedEnergyJ > 0.0,
               "critical or overdamped mode accepts finite excitation");

        double previousEnergy = sample.storedEnergyJ;
        for (int index = 0; index < 3000; ++index) {
            sample = model.processSample(0.0);
            expect(static_cast<bool>(sample),
                   "critical or overdamped state advances without failure");
            expect(sample.storedEnergyJ <= previousEnergy +
                       std::max(1.0e-18, previousEnergy * 1.0e-10),
                   "critical or overdamped free response dissipates energy");
            previousEnergy = sample.storedEnergyJ;
        }
        expect(model.isFinite(),
               "critical or overdamped modal state remains finite");
    }
}

void testAll88KeyReferenceProfileCanBePrepared() {
    using physical_piano::calibration::PianoScale;
    using physical_piano::physics::string::StringModalModel;
    using physical_piano::physics::string::StringPhysicalParameters;

    const auto scale = PianoScale::estoniaParlour();
    const auto inharmonicity = PianoScale::willeyAverageInharmonicity();
    expect(scale.size() == 88U && inharmonicity.size() == 88U,
           "both independent reference profiles contain 88 notes");

    for (std::size_t index = 0U; index < scale.size(); ++index) {
        const auto& scaleRecord = scale[index];
        const auto& bRecord = inharmonicity[index];
        expect(scaleRecord.midiNote == bRecord.midiNote,
               "independent profiles map the same MIDI note at each index");

        const auto parameters =
            StringPhysicalParameters::fromNominalCourseRecord(scaleRecord, 0U);
        expect(parameters.has_value(),
               "first physical string is available for every key");
        if (!parameters.has_value()) {
            continue;
        }

        auto configuration = makeConfiguration(44100.0);
        configuration.inharmonicityB = bRecord.averageB;

        StringModalModel model;
        const auto error = model.prepare(*parameters, configuration);
        expect(error == physical_piano::physics::string::StringModalError::None,
               "cross-source reference scenario prepares for every key");
        expect(model.getActiveModeCount() > 0U,
               "every key has at least one mode below the sample-rate guard");
        expect(model.isFinite(),
               "all-key prepared modal state is finite");
    }
}

void testObservationCacheTracksModalState() {
    using physical_piano::physics::string::StringModalError;
    using physical_piano::physics::string::StringModalModel;

    auto parameters = makeA0();
    StringModalModel model;
    expect(model.prepare(parameters, makeConfiguration(48000.0)) ==
               StringModalError::None,
           "observation cache test model prepares");
    if (!model.isPrepared()) {
        return;
    }

    expectNear(model.getObservationDisplacementM(), 0.0, 1.0e-8,
               "newly prepared observation displacement cache starts at zero");
    expectNear(model.getObservationVelocityMPerSecond(), 0.0, 1.0e-8,
               "newly prepared observation velocity cache starts at zero");

    float lastDisplacement = 0.0F;
    float lastVelocity = 0.0F;
    for (int sampleIndex = 0; sampleIndex < 32; ++sampleIndex) {
        const auto sample = model.processSample(0.25F, 0.0F, false, false);
        expect(static_cast<bool>(sample),
               "modal sample advances while refreshing observation caches");
        if (!sample) {
            break;
        }
        expectNear(model.getObservationDisplacementM(), sample.displacementM,
                   1.0e-7,
                   "cached observation displacement equals the returned sample");
        expectNear(model.getObservationVelocityMPerSecond(), sample.velocityMPerSecond,
                   1.0e-7,
                   "cached observation velocity equals the returned sample");
        lastDisplacement = sample.displacementM;
        lastVelocity = sample.velocityMPerSecond;
    }

    expect(model.scaleState(0.5F) == StringModalError::None,
           "modal state scaling succeeds");
    expectNear(model.getObservationDisplacementM(),
               static_cast<double>(lastDisplacement * 0.5F),
               1.0e-7,
               "cached displacement scales with the modal state");
    expectNear(model.getObservationVelocityMPerSecond(),
               static_cast<double>(lastVelocity * 0.5F),
               1.0e-7,
               "cached velocity scales with the modal state");
    model.reset();
    expectNear(model.getObservationDisplacementM(), 0.0, 1.0e-8,
               "reset clears cached observation displacement");
    expectNear(model.getObservationVelocityMPerSecond(), 0.0, 1.0e-8,
               "reset clears cached observation velocity");
}

void testFiniteWidthModalProjectionAndEndClipping() {
    using physical_piano::calibration::PianoScale;
    using physical_piano::physics::string::StringModalError;
    using physical_piano::physics::string::StringModalModel;
    using physical_piano::physics::string::StringPhysicalParameters;

    constexpr double pi = 3.141592653589793238462643383279502884;

    const auto a0Parameters = makeA0();
    StringModalModel a0Model;
    expect(a0Model.prepare(a0Parameters, makeConfiguration(192000.0)) ==
               StringModalError::None,
           "A0 model prepares for finite-width contact projection");
    if (!a0Model.isPrepared()) {
        return;
    }

    constexpr std::size_t modeIndex = 30U;
    constexpr float interiorHalfWidthM = 0.010F;
    const double pointProjection =
        a0Model.getModeForceProjection(modeIndex, 0.0F);
    const double waveNumber =
        static_cast<double>(modeIndex + 1U) * pi /
        a0Parameters.speakingLengthM;
    const double phase = waveNumber * interiorHalfWidthM;
    const double expectedInterior =
        pointProjection * std::sin(phase) / phase;
    const double actualInterior =
        a0Model.getModeForceProjection(modeIndex, interiorHalfWidthM);
    expect(std::abs(pointProjection) > 0.1,
           "selected A0 mode has a nonzero point-strike shape");
    expectNear(actualInterior, expectedInterior, 1.0e-6,
               "interior window projection equals point shape times sinc");

    constexpr float tableBranchHalfWidthM = 0.020F;
    const double tableBranchPhase =
        static_cast<double>(waveNumber) * tableBranchHalfWidthM;
    const double expectedTableBranch =
        pointProjection * std::sin(tableBranchPhase) / tableBranchPhase;
    const double actualTableBranch =
        a0Model.getModeForceProjection(modeIndex, tableBranchHalfWidthM);
    expectNear(actualTableBranch, expectedTableBranch, 2.0e-6,
               "interior sinc lookup table agrees with the analytical sinc");

    const auto* c8Record = PianoScale::findEstoniaByMidiNote(108);
    expect(c8Record != nullptr, "C8 reference scale row exists");
    if (c8Record == nullptr) {
        return;
    }
    const auto c8Parameters =
        StringPhysicalParameters::fromNominalCourseRecord(*c8Record, 0U);
    expect(c8Parameters.has_value(), "C8 physical string parameters are available");
    if (!c8Parameters.has_value()) {
        return;
    }

    auto c8Configuration = makeConfiguration(192000.0);
    c8Configuration.inharmonicityB = 0.0214;
    c8Configuration.forcePositionRatio =
        c8Record->hammerStrikeDistanceFromNearEndM /
        c8Record->speakingLengthM;
    c8Configuration.observationPositionRatio = 0.5;

    StringModalModel c8Model;
    expect(c8Model.prepare(*c8Parameters, c8Configuration) ==
               StringModalError::None,
           "C8 model prepares for near-end clipping");
    if (!c8Model.isPrepared() || c8Model.getActiveModeCount() < 2U) {
        return;
    }

    constexpr float clippedHalfWidthM = 0.005F;
    const double strikePositionM =
        c8Record->hammerStrikeDistanceFromNearEndM;
    const double clippedRightM = strikePositionM + clippedHalfWidthM;
    const double secondModeWaveNumber =
        2.0 * pi / c8Parameters->speakingLengthM;
    const double clippedPhase = secondModeWaveNumber * clippedRightM;
    const double expectedClipped =
        (1.0 - std::cos(clippedPhase)) / clippedPhase;
    const double actualClipped =
        c8Model.getModeForceProjection(1U, clippedHalfWidthM);

    expect(strikePositionM < clippedHalfWidthM,
           "C8 contact window crosses the near speaking termination");
    expectNear(actualClipped, expectedClipped, 2.0e-6,
               "clipped window is normalized across the remaining string span");

    const auto negativeWidth =
        c8Model.processSample(1.0F, -1.0e-6F);
    expect(negativeWidth.error == StringModalError::InvalidContactWidth,
           "negative contact half-width is rejected");
    const auto nonFiniteWidth = c8Model.processSample(
        1.0F, std::numeric_limits<float>::quiet_NaN());
    expect(nonFiniteWidth.error == StringModalError::InvalidContactWidth,
           "non-finite contact half-width is rejected");
    expect(c8Model.isFinite(),
           "rejected contact widths do not corrupt modal state");
}

void testBensaLossPriorAppliesOnlyToPlainStrings() {
    using physical_piano::calibration::PianoScale;
    using physical_piano::physics::string::InharmonicityModel;
    using physical_piano::physics::string::PianoStringLoss;
    using physical_piano::physics::string::StringConstruction;
    using physical_piano::physics::string::StringModalConfiguration;
    using physical_piano::physics::string::StringModalError;
    using physical_piano::physics::string::StringModalModel;
    using physical_piano::physics::string::StringPhysicalParameters;

    const auto scale = PianoScale::estoniaParlour();
    const auto averageB = PianoScale::willeyAverageInharmonicity();
    expect(scale.size() == PianoScale::keyCount &&
               averageB.size() == PianoScale::keyCount,
           "independent Estonia scale and Willey B profiles both have 88 rows");

    std::size_t plainStringCount = 0U;
    std::size_t woundStringCount = 0U;

    for (const auto& key : scale) {
        const auto parameters =
            StringPhysicalParameters::fromNominalCourseRecord(key, 0U);
        const auto* bRecord = PianoScale::findWilleyByMidiNote(key.midiNote);
        expect(parameters.has_value(),
               "every nominal scale record converts to valid string parameters");
        expect(bRecord != nullptr,
               "every note has a separately sourced average-B reference");
        if (!parameters || bRecord == nullptr) {
            continue;
        }

        const double strikePositionRatio =
            key.hammerStrikeDistanceFromNearEndM / key.speakingLengthM;
        const StringModalConfiguration configuration{
            48000.0,
            24U,
            bRecord->averageB,
            0.0,
            0.0,
            strikePositionRatio,
            0.5
        };

        StringModalModel model;
        const auto error =
            model.prepareWithBensaLossPrior(*parameters, configuration);

        if (parameters->construction == StringConstruction::Wound) {
            ++woundStringCount;
            expect(error == StringModalError::UnsupportedLossProfileForConstruction,
                   "Bensa loss prior is refused for wound-string construction");
            expect(!model.isPrepared(),
                   "rejected wound-string prior leaves the model unprepared");
            continue;
        }

        ++plainStringCount;
        expect(error == StringModalError::None,
               "Bensa loss prior prepares a plain-steel string");
        if (error != StringModalError::None) {
            continue;
        }

        const auto flexuralFundamental =
            InharmonicityModel::calculateFlexuralFundamentalHz(
                parameters->speakingLengthM,
                parameters->tensionN,
                parameters->linearDensityKgPerM);
        expect(static_cast<bool>(flexuralFundamental),
               "plain string ideal fundamental is valid");
        if (!flexuralFundamental) {
            continue;
        }

        const auto firstPartial =
            InharmonicityModel::calculatePartialFrequencyFromFlexuralFundamentalHz(
                flexuralFundamental.value, bRecord->averageB, 1U);
        expect(static_cast<bool>(firstPartial),
               "plain string first stiff partial is valid");
        if (!firstPartial) {
            continue;
        }

        const auto loss = PianoStringLoss::fromFundamentalHz(firstPartial.value);
        expect(static_cast<bool>(loss),
               "plain string has valid frequency-dependent loss coefficients");
        if (!loss) {
            continue;
        }

        constexpr double pi = 3.141592653589793238462643383279502884;
        const double firstModeWaveNumber =
            pi / parameters->speakingLengthM;
        const double expectedDamping =
            loss.coefficients.sigma0PerSecond +
            loss.coefficients.sigma1M2PerSecond *
                firstModeWaveNumber * firstModeWaveNumber;

        expectNear(model.getModeFrequencyHz(0U), firstPartial.value, 1.0e-9,
                   "modal model uses the same actual fundamental used for Bensa loss");
        expectNear(model.getModeDampingPerSecond(0U), expectedDamping, 1.0e-9,
                   "modal model installs the Bensa sigma0 and sigma1 coefficients");
        expect(model.isPrepared() && model.isFinite(),
               "loss-profiled plain-string modal model is prepared and finite");
    }

    expect(plainStringCount == 63U,
           "the Estonia reference contains 63 plain-steel note records");
    expect(woundStringCount == 25U,
           "the Estonia reference contains 25 wound bass note records");
}


void testModalStateScalingForDamperSurrogate() {
    using physical_piano::physics::string::StringModalError;
    using physical_piano::physics::string::StringModalModel;
    using physical_piano::physics::string::StringPhysicalParameters;
    const auto* c4 = physical_piano::calibration::PianoScale::findEstoniaByMidiNote(60);
    expect(c4 != nullptr, "C4 row exists for modal scaling");
    if (c4 == nullptr) return;
    const auto parameters = StringPhysicalParameters::fromNominalCourseRecord(*c4, 0U);
    expect(parameters.has_value(), "C4 parameters exist for modal scaling");
    if (!parameters) return;
    StringModalModel model;
    auto configuration = makeConfiguration(48000.0);
    expect(model.prepare(*parameters, configuration) == StringModalError::None,
           "modal model prepares for damper state scaling");
    for (int i = 0; i < 200; ++i)
        expect(static_cast<bool>(model.processSample(100.0)),
               "modal model accepts excitation before scaling");
    const double before = model.getStoredEnergyJ();
    expect(before > 0.0, "modal energy is positive before scaling");
    expect(model.scaleState(0.5) == StringModalError::None,
           "bounded modal multiplier is accepted");
    expectNear(model.getStoredEnergyJ(), before * 0.25,
               std::max(1.0e-20, before * 1.0e-12),
               "halving modal displacement and velocity quarters energy");
    expect(model.scaleState(-0.1F) == StringModalError::InvalidStateScale,
           "negative state multiplier is rejected");
    expect(model.scaleState(1.1F) == StringModalError::InvalidStateScale,
           "state multiplier above unity is rejected");
    expect(model.isFinite(), "invalid scaling does not corrupt modal state");
}

void testInvalidConfigurationAndForceAreRejected() {
    using physical_piano::physics::string::StringModalError;
    using physical_piano::physics::string::StringModalModel;

    const auto parameters = makeA0();
    StringModalModel model;
    auto configuration = makeConfiguration(48000.0);

    configuration.requestedModeCount = 0U;
    expect(model.prepare(parameters, configuration) ==
               StringModalError::InvalidModeCount,
           "zero requested modes are rejected");

    configuration = makeConfiguration(48000.0);
    configuration.inharmonicityB = -0.001;
    expect(model.prepare(parameters, configuration) ==
               StringModalError::InvalidInharmonicity,
           "negative inharmonicity is rejected");

    configuration = makeConfiguration(48000.0);
    configuration.sigma0PerSecond =
        std::numeric_limits<double>::quiet_NaN();
    expect(model.prepare(parameters, configuration) ==
               StringModalError::InvalidDamping,
           "non-finite damping is rejected");

    configuration = makeConfiguration(48000.0);
    configuration.forcePositionRatio = 1.0;
    expect(model.prepare(parameters, configuration) ==
               StringModalError::InvalidPosition,
           "force position at a fixed endpoint is rejected");

    configuration = makeConfiguration(48000.0);
    expect(model.prepare(parameters, configuration) ==
               StringModalError::None,
           "valid configuration succeeds after invalid configurations");

    const auto badForce =
        model.processSample(std::numeric_limits<float>::infinity());
    expect(badForce.error == StringModalError::NonFiniteForce,
           "non-finite applied force is rejected");
    expect(model.isFinite(),
           "invalid external force does not poison the modal state");
}

} // namespace

int main() {
    testAllSupportedSampleRates();
    testProjectionFreeZeroForcePathPreservesDynamics();
    testModeFrequencyMatchesStiffStringEquation();
    testExcitationAndFreeDecayEnergy();
    testCriticalAndOverdampedTransitions();
    testAll88KeyReferenceProfileCanBePrepared();
    testObservationCacheTracksModalState();
    testFiniteWidthModalProjectionAndEndClipping();
    testBensaLossPriorAppliesOnlyToPlainStrings();
    testModalStateScalingForDamperSurrogate();
    testInvalidConfigurationAndForceAreRejected();

    if (failures != 0) {
        std::cerr << failures << " string modal test(s) failed.\n";
        return 1;
    }

    std::cout << "All string modal model tests passed.\n";
    return 0;
}
