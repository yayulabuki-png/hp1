cmake_minimum_required(VERSION 3.22)

project(PhysicalPiano
    VERSION 0.1.0
    DESCRIPTION "FP32 physical-modeling piano instrument"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(PHYSICAL_PIANO_BUILD_PLUGIN "Build JUCE Standalone and VST3 targets" ON)
option(PHYSICAL_PIANO_BUILD_TESTS "Build headless physical-model tests" ON)

if(MSVC)
    add_compile_options(/W4 /permissive- /Zc:__cplusplus)
endif()

add_library(PhysicalPianoCore STATIC
    Source/Audio/PianoVoiceEngine.cpp
    Source/Calibration/PianoScale.cpp
    Source/Physics/String/StringPhysicalParameters.cpp
    Source/Physics/String/InharmonicityModel.cpp
    Source/Physics/String/PianoStringLoss.cpp
    Source/Physics/String/StringModalModel.cpp
    Source/Physics/String/StringModalKernelsAVX2.cpp
    Source/Physics/Hammer/HammerCrownModel.cpp
    Source/Physics/Hammer/StulovFeltCalibration.cpp
    Source/Physics/Hammer/StulovFeltModel.cpp
    Source/Physics/Hammer/SharedHammerUnisonCoupler.cpp
)

target_include_directories(PhysicalPianoCore
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Source
)

target_compile_features(PhysicalPianoCore PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(PhysicalPianoCore PRIVATE /W4 /permissive- /Zc:__cplusplus)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|amd64|x86_64|X86|x86")
        # Isolate AVX2 instructions to one translation unit. Runtime dispatch
        # is performed by baseline code before this function is ever called.
        set_source_files_properties(
            Source/Physics/String/StringModalKernelsAVX2.cpp
            PROPERTIES COMPILE_OPTIONS "/arch:AVX2"
        )
    endif()
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND
       CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|amd64|x86_64|X86|x86")
    set_source_files_properties(
        Source/Physics/String/StringModalKernelsAVX2.cpp
        PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma"
    )
endif()

if(PHYSICAL_PIANO_BUILD_TESTS)
    include(CTest)
    enable_testing()
    add_subdirectory(Tests)
endif()

if(PHYSICAL_PIANO_BUILD_PLUGIN)
    include(FetchContent)

    set(JUCE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(JUCE_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)

    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.7
        GIT_SHALLOW TRUE
        GIT_PROGRESS TRUE
    )

    FetchContent_MakeAvailable(JUCE)

    juce_add_plugin(PhysicalPiano
        COMPANY_NAME "Physical Piano Project"
        BUNDLE_ID com.physicalpiano.instrument
        PLUGIN_MANUFACTURER_CODE PhPy
        PLUGIN_CODE Pp01
        PRODUCT_NAME "Physical Piano"
        PLUGIN_NAME "Physical Piano"
        DESCRIPTION "FP32 physically modelled piano instrument"
        VERSION 0.1.0
        FORMATS VST3 Standalone
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        COPY_PLUGIN_AFTER_BUILD FALSE
    )

    target_sources(PhysicalPiano
        PRIVATE
            Source/Plugin/PluginProcessor.cpp
            Source/Plugin/PluginEditor.cpp
            Source/Plugin/PluginProcessor.h
            Source/Plugin/PluginEditor.h
    )

    target_compile_features(PhysicalPiano PRIVATE cxx_std_20)

    target_compile_definitions(PhysicalPiano
        PUBLIC
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            # This project has no released VST2 counterpart or legacy VST2 automation.
            # Disabling replacement avoids JUCE's VST2/VST3 parameter-ID migration guard.
            JUCE_VST3_CAN_REPLACE_VST2=0
    )

    target_link_libraries(PhysicalPiano
        PRIVATE
            PhysicalPianoCore
            juce::juce_audio_utils
            juce::juce_dsp
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags
    )

    juce_generate_juce_header(PhysicalPiano)

    if(PHYSICAL_PIANO_BUILD_TESTS)
        add_executable(PhysicalPianoPluginRealtimeTests
            Tests/Plugin/PluginProcessorRealtimeTests.cpp
        )
        target_include_directories(PhysicalPianoPluginRealtimeTests
            PRIVATE
                ${CMAKE_CURRENT_BINARY_DIR}/PhysicalPiano_artefacts/JuceLibraryCode
        )
        target_compile_features(PhysicalPianoPluginRealtimeTests PRIVATE cxx_std_20)
        target_link_libraries(PhysicalPianoPluginRealtimeTests
            PRIVATE
                PhysicalPiano
                juce::juce_audio_utils
                juce::juce_dsp
                juce::juce_recommended_config_flags
                juce::juce_recommended_warning_flags
        )
        add_test(
            NAME PhysicalPiano.PluginRealTime
            COMMAND PhysicalPianoPluginRealtimeTests --ci-timing-tolerance
        )
        if(MSVC)
            target_compile_options(PhysicalPianoPluginRealtimeTests
                PRIVATE /W4 /permissive- /Zc:__cplusplus
            )
        endif()
    endif()
endif()
