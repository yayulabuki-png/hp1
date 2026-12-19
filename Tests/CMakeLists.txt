add_executable(PhysicalPianoReferenceDataTests
    Physics/ReferenceDataTests.cpp
)

target_link_libraries(PhysicalPianoReferenceDataTests
    PRIVATE
        PhysicalPianoCore
)

target_compile_features(PhysicalPianoReferenceDataTests PRIVATE cxx_std_20)

add_test(
    NAME PhysicalPiano.ReferenceData
    COMMAND PhysicalPianoReferenceDataTests
)

add_executable(PhysicalPianoInharmonicityTests
    Physics/InharmonicityTests.cpp
)

target_link_libraries(PhysicalPianoInharmonicityTests
    PRIVATE
        PhysicalPianoCore
)

target_compile_features(PhysicalPianoInharmonicityTests PRIVATE cxx_std_20)

add_test(
    NAME PhysicalPiano.Inharmonicity
    COMMAND PhysicalPianoInharmonicityTests
)

add_executable(PhysicalPianoStringLossTests
    Physics/PianoStringLossTests.cpp
)

target_link_libraries(PhysicalPianoStringLossTests
    PRIVATE
        PhysicalPianoCore
)

target_compile_features(PhysicalPianoStringLossTests PRIVATE cxx_std_20)

add_test(
    NAME PhysicalPiano.StringLoss
    COMMAND PhysicalPianoStringLossTests
)

add_executable(PhysicalPianoStringModalTests
    Physics/StringModalModelTests.cpp
)

target_link_libraries(PhysicalPianoStringModalTests
    PRIVATE
        PhysicalPianoCore
)

target_compile_features(PhysicalPianoStringModalTests PRIVATE cxx_std_20)

add_test(
    NAME PhysicalPiano.StringModalModel
    COMMAND PhysicalPianoStringModalTests
)

add_executable(PhysicalPianoRealtimePerformanceTests
    Audio/PianoVoiceEngineRealtimeTests.cpp
)
target_link_libraries(PhysicalPianoRealtimePerformanceTests PRIVATE PhysicalPianoCore)
target_compile_features(PhysicalPianoRealtimePerformanceTests PRIVATE cxx_std_20)
add_test(
    NAME PhysicalPiano.RealTimePerformance
    COMMAND PhysicalPianoRealtimePerformanceTests
)

add_executable(PhysicalPianoModalKernelTests
    Physics/StringModalKernelTests.cpp
)
target_link_libraries(PhysicalPianoModalKernelTests PRIVATE PhysicalPianoCore)
target_compile_features(PhysicalPianoModalKernelTests PRIVATE cxx_std_20)
add_test(NAME PhysicalPiano.StringModalKernels COMMAND PhysicalPianoModalKernelTests)

add_executable(PhysicalPianoHammerInteractionTests
    Physics/HammerInteractionTests.cpp
)

target_link_libraries(PhysicalPianoHammerInteractionTests
    PRIVATE
        PhysicalPianoCore
)

target_compile_features(PhysicalPianoHammerInteractionTests PRIVATE cxx_std_20)

add_test(
    NAME PhysicalPiano.HammerInteraction
    COMMAND PhysicalPianoHammerInteractionTests
)

if(MSVC)
    target_compile_options(PhysicalPianoReferenceDataTests PRIVATE /W4 /permissive- /Zc:__cplusplus)
    target_compile_options(PhysicalPianoInharmonicityTests PRIVATE /W4 /permissive- /Zc:__cplusplus)
    target_compile_options(PhysicalPianoStringLossTests PRIVATE /W4 /permissive- /Zc:__cplusplus)
    target_compile_options(PhysicalPianoStringModalTests PRIVATE /W4 /permissive- /Zc:__cplusplus)
    target_compile_options(PhysicalPianoHammerInteractionTests PRIVATE /W4 /permissive- /Zc:__cplusplus)
    target_compile_options(PhysicalPianoModalKernelTests PRIVATE /W4 /permissive- /Zc:__cplusplus)
    target_compile_options(PhysicalPianoRealtimePerformanceTests PRIVATE /W4 /permissive- /Zc:__cplusplus)
endif()


add_executable(PhysicalPianoVoiceEngineTests
    Audio/PianoVoiceEngineTests.cpp
)
target_link_libraries(PhysicalPianoVoiceEngineTests PRIVATE PhysicalPianoCore)
target_compile_features(PhysicalPianoVoiceEngineTests PRIVATE cxx_std_20)
add_test(NAME PhysicalPiano.VoiceEngine COMMAND PhysicalPianoVoiceEngineTests)
if(MSVC)
    target_compile_options(PhysicalPianoVoiceEngineTests PRIVATE /W4 /permissive- /Zc:__cplusplus)
endif()
