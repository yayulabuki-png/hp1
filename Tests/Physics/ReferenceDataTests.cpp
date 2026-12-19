#include "../../Source/Calibration/PianoScale.h"
#include "../../Source/Physics/String/StringPhysicalParameters.h"

#include <cmath>
#include <iostream>

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void testEstoniaScaleHasAll88Keys() {
    const auto scale = physical_piano::calibration::PianoScale::estoniaParlour();
    expect(scale.size() == 88U, "Estonia scale contains exactly 88 records");
    expect(scale.front().midiNote == 21U, "first Estonia record is A0 / MIDI 21");
    expect(scale.front().noteName == "A0", "first Estonia note name is A0");
    expect(scale.back().midiNote == 108U, "last Estonia record is C8 / MIDI 108");
    expect(scale.back().noteName == "C8", "last Estonia note name is C8");

    for (std::size_t index = 0; index < scale.size(); ++index) {
        const auto& record = scale[index];
        expect(record.keyIndex1Based == index + 1U, "Estonia key index is sequential");
        expect(record.midiNote == 21U + index, "Estonia MIDI notes are sequential");
        expect(record.stringsPerNote >= 1U && record.stringsPerNote <= 3U,
               "Estonia strings-per-note value is in the supported range");
        expect(std::isfinite(record.speakingLengthM) && record.speakingLengthM > 0.0,
               "Estonia speaking length is positive and finite");
        expect(std::isfinite(record.tensionPerStringN) && record.tensionPerStringN > 0.0,
               "Estonia per-string tension is positive and finite");
        expect(std::isfinite(record.linearDensityKgPerM) && record.linearDensityKgPerM > 0.0,
               "Estonia linear density is positive and finite");
    }
}

void testWilleyReferenceRemainsSeparate() {
    const auto values = physical_piano::calibration::PianoScale::willeyAverageInharmonicity();
    expect(values.size() == 88U, "Willey reference contains exactly 88 values");
    expect(values.front().midiNote == 21U && values.front().averageB > 0.0,
           "Willey reference begins at A0 with positive B");
    expect(values.back().midiNote == 108U && values.back().averageB > 0.0,
           "Willey reference ends at C8 with positive B");

    const auto* estoniaA0 = physical_piano::calibration::PianoScale::findEstoniaByMidiNote(21);
    const auto* willeyA0 = physical_piano::calibration::PianoScale::findWilleyByMidiNote(21);
    expect(estoniaA0 != nullptr && willeyA0 != nullptr, "A0 exists in both independent profiles");
    if (estoniaA0 != nullptr) {
        auto stringParameters = physical_piano::physics::string::StringPhysicalParameters::
            fromNominalCourseRecord(*estoniaA0, 0U);
        expect(stringParameters.has_value(), "A0 nominal string parameters can be created");
        if (stringParameters.has_value()) {
            expect(!stringParameters->measuredInharmonicityB.has_value(),
                   "Willey average B is not silently assigned as Estonia measurement");
            expect(!stringParameters->effectiveBendingRigidityNm2.has_value(),
                   "unknown composite bending rigidity remains unset");
        }
    }

    const auto* c4 = physical_piano::calibration::PianoScale::findWilleyByMidiNote(60);
    const auto* c8 = physical_piano::calibration::PianoScale::findWilleyByMidiNote(108);
    expect(c4 != nullptr && std::abs(c4->averageB - 0.000306) < 1.0e-12,
           "Willey C4 average B matches its source value");
    expect(c8 != nullptr && std::abs(c8->averageB - 0.021400) < 1.0e-12,
           "Willey C8 average B matches its source value");
}

void testStringParameterFactory() {
    const auto* a0 = physical_piano::calibration::PianoScale::findEstoniaByMidiNote(21);
    expect(a0 != nullptr, "A0 scale record is available");
    if (a0 == nullptr) {
        return;
    }

    const auto validString = physical_piano::physics::string::StringPhysicalParameters::
        fromNominalCourseRecord(*a0, 0U);
    expect(validString.has_value(), "first A0 string is created");
    expect(!physical_piano::physics::string::StringPhysicalParameters::
        fromNominalCourseRecord(*a0, 1U).has_value(), "A0 does not accept a nonexistent second string");

    const auto* c4 = physical_piano::calibration::PianoScale::findEstoniaByMidiNote(60);
    expect(c4 != nullptr, "C4 scale record is available");
    if (c4 != nullptr) {
        expect(c4->stringsPerNote == 3U, "C4 is a three-string course in the reference scale");
        expect(physical_piano::physics::string::StringPhysicalParameters::
            fromNominalCourseRecord(*c4, 2U).has_value(),
            "third C4 string can be represented independently");
    }

    expect(physical_piano::calibration::PianoScale::findEstoniaByMidiNote(20) == nullptr,
           "MIDI notes below A0 are not found");
    expect(physical_piano::calibration::PianoScale::findEstoniaByMidiNote(109) == nullptr,
           "MIDI notes above C8 are not found");
}

} // namespace

int main() {
    testEstoniaScaleHasAll88Keys();
    testWilleyReferenceRemainsSeparate();
    testStringParameterFactory();

    if (failures != 0) {
        std::cerr << failures << " reference-data test(s) failed.\n";
        return 1;
    }

    std::cout << "All reference-data tests passed.\n";
    return 0;
}
