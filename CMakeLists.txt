cmake_minimum_required(VERSION 3.24)

set(NATAMBIO_VERSION "2026.11.29" CACHE STRING
    "Numeric NatAmbio VST3 release version (YYYY.M.D or YYYY.M.D.N)")
if(NOT NATAMBIO_VERSION MATCHES "^[0-9][0-9][0-9][0-9]\\.[0-9]+\\.[0-9]+(\\.[0-9]+)?$")
    message(FATAL_ERROR
        "NATAMBIO_VERSION must use YYYY.M.D or YYYY.M.D.N; prerelease suffixes belong on the Git tag")
endif()

option(NATAMBIO_MACOS_UNIVERSAL "Build universal arm64/x86_64 public macOS artifacts" ON)

# These values must be established before project() enables the compilers.
# A universal binary cannot run on an arm64 macOS version older than 11.0.
if(CMAKE_HOST_APPLE)
    set(NATAMBIO_MACOS_DEPLOYMENT_TARGET "11.0" CACHE STRING
        "Minimum macOS version supported by NatAmbio")

    if(NATAMBIO_MACOS_UNIVERSAL)
        if(NOT DEFINED CMAKE_OSX_ARCHITECTURES
           OR CMAKE_OSX_ARCHITECTURES STREQUAL ""
           OR (DEFINED NATAMBIO_MANAGED_OSX_ARCHITECTURES
               AND "${CMAKE_OSX_ARCHITECTURES}" STREQUAL
                   "${NATAMBIO_MANAGED_OSX_ARCHITECTURES}"))
            set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING
                "macOS architectures" FORCE)
            set(NATAMBIO_MANAGED_OSX_ARCHITECTURES "arm64;x86_64" CACHE INTERNAL
                "CMAKE_OSX_ARCHITECTURES value managed by NatAmbio")
        else()
            unset(NATAMBIO_MANAGED_OSX_ARCHITECTURES CACHE)
        endif()
    elseif(DEFINED NATAMBIO_MANAGED_OSX_ARCHITECTURES)
        if("${CMAKE_OSX_ARCHITECTURES}" STREQUAL
           "${NATAMBIO_MANAGED_OSX_ARCHITECTURES}")
            unset(CMAKE_OSX_ARCHITECTURES CACHE)
        endif()
        unset(NATAMBIO_MANAGED_OSX_ARCHITECTURES CACHE)
    endif()

    if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET
       OR CMAKE_OSX_DEPLOYMENT_TARGET STREQUAL ""
       OR (DEFINED NATAMBIO_MANAGED_OSX_DEPLOYMENT_TARGET
           AND "${CMAKE_OSX_DEPLOYMENT_TARGET}" STREQUAL
               "${NATAMBIO_MANAGED_OSX_DEPLOYMENT_TARGET}"))
        set(CMAKE_OSX_DEPLOYMENT_TARGET "${NATAMBIO_MACOS_DEPLOYMENT_TARGET}" CACHE STRING
            "Minimum macOS deployment version" FORCE)
        set(NATAMBIO_MANAGED_OSX_DEPLOYMENT_TARGET
            "${NATAMBIO_MACOS_DEPLOYMENT_TARGET}" CACHE INTERNAL
            "CMAKE_OSX_DEPLOYMENT_TARGET value managed by NatAmbio")
    else()
        unset(NATAMBIO_MANAGED_OSX_DEPLOYMENT_TARGET CACHE)
    endif()
endif()

project(NatAmbioVST3 VERSION "${NATAMBIO_VERSION}" LANGUAGES C CXX)

set(NATAMBIO_PRODUCT_NAME "NatAmbio")

include(CheckIPOSupported)
check_ipo_supported(RESULT NATAMBIO_IPO_SUPPORTED
    OUTPUT NATAMBIO_IPO_ERROR
    LANGUAGES CXX)
if(NOT NATAMBIO_IPO_SUPPORTED)
    message(FATAL_ERROR "NatAmbio Release builds require interprocedural optimization: ${NATAMBIO_IPO_ERROR}")
endif()
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(NATAMBIO_ENABLE_NATIVE_OPTIMIZATIONS "Use host-specific SIMD/instruction tuning" OFF)

if(MSVC)
    add_compile_options(/W4 /permissive- /EHsc)
    # Visual Studio maps IPO to incremental LTCG on x86/x64. /Gy packages
    # functions as COMDATs so /OPT:REF can discard unreferenced code.
    add_compile_options($<$<CONFIG:Release>:/Gy>)
    if(NATAMBIO_ENABLE_NATIVE_OPTIMIZATIONS)
        string(REPLACE "/arch:SSE2" "" CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")
        add_compile_options($<$<CONFIG:Release>:/arch:AVX2>)
    endif()
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
    add_compile_options($<$<CONFIG:Release>:-O3>)
    if(NATAMBIO_ENABLE_NATIVE_OPTIMIZATIONS)
        add_compile_options($<$<CONFIG:Release>:-march=native>)
    endif()
endif()

set(NATAMBIO_UPSTREAM_COMMIT "6723da8807807aacc71b5d60610dc4f6b808a120")

option(NATAMBIO_BUILD_TESTS "Build shared NatAmbio DSP tests" ON)
option(NATAMBIO_BUILD_VST3 "Build the NatAmbio VST3 target" ON)
option(NATAMBIO_BUILD_VERIFICATION_DRIVER "Build JUCE verification driver" OFF)
option(NATAMBIO_BUILD_BENCHMARKS "Build NatAmbio DSP benchmarks" OFF)
option(NATAMBIO_USE_LEGACY_EDITOR "Build the legacy NatAmbio editor instead of Radar2" OFF)
option(NATAMBIO_ENABLE_RT_DIAGNOSTICS "Enable realtime timing telemetry in release plugin builds" ON)

if(APPLE)
    set(NATAMBIO_MACOS_CODESIGN_IDENTITY "-" CACHE STRING
        "codesign identity for the completed VST3 bundle ('-' selects ad-hoc signing)")
    set(NATAMBIO_MACOS_CODESIGN_HARDENED_RUNTIME "AUTO" CACHE STRING
        "Enable the hardened runtime while signing: AUTO, ON, or OFF")
    set_property(CACHE NATAMBIO_MACOS_CODESIGN_HARDENED_RUNTIME PROPERTY STRINGS AUTO ON OFF)
    set(NATAMBIO_MACOS_CODESIGN_TIMESTAMP "AUTO" CACHE STRING
        "Request a trusted signing timestamp: AUTO, ON, or OFF")
    set_property(CACHE NATAMBIO_MACOS_CODESIGN_TIMESTAMP PROPERTY STRINGS AUTO ON OFF)
    set(NATAMBIO_MACOS_CODESIGN_ENTITLEMENTS "" CACHE FILEPATH
        "Optional entitlements plist used when signing the completed VST3 bundle")
    option(NATAMBIO_MACOS_VERIFY_SIGNATURE
        "Fail the build unless the completed VST3 bundle passes strict codesign verification" ON)
endif()

set(NATAMBIO_CORE_SOURCES
    Source/DSP/Metering/OvrMeterState.h
    Source/DSP/Metering/PeakLatch.h
    Source/DSP/NatAmbio/NatAmbioConstants.h
    Source/DSP/NatAmbio/NaeProcessor.h
    Source/DSP/NatAmbio/NaeProcessor.cpp
    Source/DSP/NatAmbio/XtcFilterDesigner.h
    Source/DSP/NatAmbio/XtcFilterDesigner.cpp
    Source/DSP/NatAmbio/XtcProcessor.h
    Source/DSP/NatAmbio/XtcProcessor.cpp
    Source/DSP/NatAmbio/NatAmbioCoreProcessor.h
    Source/DSP/NatAmbio/NatAmbioCoreProcessor.cpp
    Source/DSP/NatAmbio/PartitionedConvolver.h
    Source/DSP/NatAmbio/PartitionedConvolver.cpp
)

add_library(natambio_core STATIC ${NATAMBIO_CORE_SOURCES})
target_include_directories(natambio_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/Source"
)
target_compile_definitions(natambio_core PUBLIC
    NATAMBIO_ENABLE_NAE=1
    NATAMBIO_ENABLE_XTC=1
)
set_target_properties(natambio_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(NATAMBIO_BUILD_VERIFICATION_DRIVER)
    add_library(natambio_core_verification STATIC ${NATAMBIO_CORE_SOURCES})
    target_include_directories(natambio_core_verification PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/Source"
    )
    target_compile_definitions(natambio_core_verification PUBLIC
        NATAMBIO_ENABLE_NAE=1
        NATAMBIO_ENABLE_XTC=1
        NATAMBIO_VERIFICATION_BUILD=1
    )
    set_target_properties(natambio_core_verification PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

if(NATAMBIO_BUILD_VST3 OR NATAMBIO_BUILD_VERIFICATION_DRIVER)
    set(NATAMBIO_JUCE_VST3_PATCH_SCRIPT
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ApplyJuceVst3AsyncRestart.cmake")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
        execute_process(
            COMMAND "${CMAKE_COMMAND}"
                "-DJUCE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/JUCE"
                -P "${NATAMBIO_JUCE_VST3_PATCH_SCRIPT}"
            RESULT_VARIABLE NATAMBIO_JUCE_PATCH_RESULT
        )
        if(NOT NATAMBIO_JUCE_PATCH_RESULT EQUAL 0)
            message(FATAL_ERROR "Could not apply the JUCE VST3 lifecycle patch")
        endif()
        add_subdirectory(JUCE)
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 2cdfca8feb300fb424002ba2c2751569e5bacb64 # JUCE 8.0.14
            PATCH_COMMAND "${CMAKE_COMMAND}"
                "-DJUCE_SOURCE_DIR=<SOURCE_DIR>"
                -P "${NATAMBIO_JUCE_VST3_PATCH_SCRIPT}"
        )
        FetchContent_MakeAvailable(JUCE)
    endif()
endif()

if(NATAMBIO_BUILD_VERIFICATION_DRIVER)
    add_executable(NatAmbio_VerificationDriver
        Tests/VerificationDriver.cpp
    )
    target_include_directories(NatAmbio_VerificationDriver PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/Source"
    )
    target_link_libraries(NatAmbio_VerificationDriver PRIVATE
        natambio_core_verification
        juce::juce_audio_basics
        juce::juce_audio_formats
        juce::juce_core
        juce::juce_recommended_config_flags
    )
    target_compile_definitions(NatAmbio_VerificationDriver PRIVATE
        NATAMBIO_VERIFICATION_BUILD=1
        JUCE_USE_CURL=0
    )
endif()

if(NATAMBIO_BUILD_TESTS)
    enable_testing()

    add_executable(XtcRadarGeometryTest
        Tests/XtcRadarGeometryTest.cpp
    )
    target_include_directories(XtcRadarGeometryTest PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/Source"
    )
    add_test(NAME xtc_radar_geometry COMMAND XtcRadarGeometryTest)

    add_executable(PeakLatchTest
        Tests/PeakLatchTest.cpp
    )
    target_include_directories(PeakLatchTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
    add_test(NAME peak_latch COMMAND PeakLatchTest)

    add_executable(LiveStereoMeterTest
        Tests/LiveStereoMeterTest.cpp
    )
    target_include_directories(LiveStereoMeterTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
    add_test(NAME live_stereo_meter COMMAND LiveStereoMeterTest)

    add_executable(OvrMeterStateTest
        Tests/OvrMeterStateTest.cpp
    )
    target_include_directories(OvrMeterStateTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
    add_test(NAME ovr_meter_state COMMAND OvrMeterStateTest)

    add_executable(NaePcaAnalysisTest
        Tests/NaePcaAnalysisTest.cpp
    )
    target_link_libraries(NaePcaAnalysisTest PRIVATE natambio_core)
    add_test(NAME nae_pca_analysis COMMAND NaePcaAnalysisTest)

    add_executable(NaeAmbienceBalanceTest
        Tests/NaeAmbienceBalanceTest.cpp
    )
    target_link_libraries(NaeAmbienceBalanceTest PRIVATE natambio_core)
    add_test(NAME nae_ambience_balance COMMAND NaeAmbienceBalanceTest)

    add_executable(SymCompareSyncTest
        Tests/SymCompareSyncTest.cpp
    )
    target_link_libraries(SymCompareSyncTest PRIVATE natambio_core)
    add_test(NAME sym_compare_sync COMMAND SymCompareSyncTest)

    add_executable(NatAmbioTelemetryAbiTest
        Tests/NatAmbioTelemetryAbiTest.cpp
    )
    target_include_directories(NatAmbioTelemetryAbiTest PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/Source"
    )
    add_test(NAME natambio_telemetry_abi COMMAND NatAmbioTelemetryAbiTest)

    add_executable(NatAmbioCoreSafetyTest
        Tests/NatAmbioCoreSafetyTest.cpp
    )
    target_link_libraries(NatAmbioCoreSafetyTest PRIVATE natambio_core)
    add_test(NAME natambio_core_safety COMMAND NatAmbioCoreSafetyTest all)

    add_executable(NaeSourceParityTest
        Tests/NaeSourceParityTest.cpp
    )
    target_link_libraries(NaeSourceParityTest PRIVATE natambio_core)
    add_test(NAME nae_source_parity COMMAND NaeSourceParityTest)

    add_executable(XtcSourceParityTest
        Tests/XtcSourceParityTest.cpp
    )
    target_link_libraries(XtcSourceParityTest PRIVATE natambio_core)
    add_test(NAME xtc_source_parity COMMAND XtcSourceParityTest)

    add_executable(XtcProcessReferenceTest
        Tests/XtcProcessReferenceTest.cpp
    )
    target_link_libraries(XtcProcessReferenceTest PRIVATE natambio_core)
    add_test(NAME xtc_process_reference COMMAND XtcProcessReferenceTest)

    add_executable(XtcFractionalAsymTest
        Tests/XtcFractionalAsymTest.cpp
    )
    target_link_libraries(XtcFractionalAsymTest PRIVATE natambio_core)
    add_test(NAME xtc_fractional_asym COMMAND XtcFractionalAsymTest)

    add_executable(NatAmbioMusicSanityTest
        Tests/NatAmbioMusicSanityTest.cpp
    )
    target_link_libraries(NatAmbioMusicSanityTest PRIVATE natambio_core)
    add_test(NAME natambio_music_sanity COMMAND NatAmbioMusicSanityTest)
endif()

if(NATAMBIO_BUILD_BENCHMARKS)
    add_executable(NatAmbioCoreBenchmark
        Tests/NatAmbioCoreBenchmark.cpp
    )
    target_link_libraries(NatAmbioCoreBenchmark PRIVATE natambio_core)
endif()

if(NATAMBIO_BUILD_VST3)
    set(PLUGIN_SOURCES
        Source/Plugin.cpp
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/Telemetry/NatAmbioTelemetry.h
        Source/Telemetry/PcaPresentationTiming.h
        Source/DSP/Metering/LiveStereoSpectrum.h
        Source/Parameters.h
        Source/State.h
        Source/UI/LookAndFeel.cpp
        Source/UI/LookAndFeel.h
        Source/UI/Theme.h
        Source/DSP/NatAmbio/NatAmbioConfig.h
        Source/DSP/NatAmbio/NatAmbioConfig.cpp
        Source/DSP/NatAmbio/NatAmbioStereoProcessor.h
        Source/DSP/NatAmbio/NatAmbioStereoProcessor.cpp
    )

    if(NATAMBIO_USE_LEGACY_EDITOR)
        set(NATAMBIO_EDITOR_SOURCES
            Source/PluginEditor.cpp
            Source/PluginEditor.h
            Source/UI/Windows/EditorWindow.cpp
            Source/UI/Windows/EditorWindow.h
            Source/UI/Components/ControlPanel.cpp
            Source/UI/Components/ControlPanel.h
            Source/UI/Components/DSPStatsComponent.cpp
            Source/UI/Components/DSPStatsComponent.h
        )
    else()
        # The default product uses the current sound-first Radar2 editor.
        set(NATAMBIO_EDITOR_SOURCES
            Source/UI/Radar2/Radar2ControlPanel.cpp
            Source/UI/Radar2/Radar2ControlPanel.h
            Source/UI/Radar2/Radar2LookAndFeel.cpp
            Source/UI/Radar2/Radar2LookAndFeel.h
            Source/UI/Radar2/Radar2PluginEditor.cpp
            Source/UI/Radar2/Radar2PluginEditor.h
            Source/UI/Radar2/Radar2StatsComponent.cpp
            Source/UI/Radar2/Radar2StatsComponent.h
            Source/UI/Radar/RadarLookAndFeel.cpp
            Source/UI/Radar/RadarLookAndFeel.h
            Source/UI/Radar/XtcRadarComponent.cpp
            Source/UI/Radar/XtcRadarComponent.h
            Source/UI/Radar/XtcRadarGeometry.h
            Source/UI/ClassicRadar/ClassicRadarComponent.cpp
            Source/UI/ClassicRadar/ClassicRadarComponent.h
            Source/UI/ClassicRadar/ClassicRadarGeometry.h
        )
    endif()

    juce_add_plugin(NatAmbio
        # Keep the redundant format name out of both NatAmbio.vst3 and the
        # plug-in name shown by hosts.
        PRODUCT_NAME "NatAmbio"
        PLUGIN_NAME "${NATAMBIO_PRODUCT_NAME}"
        COMPANY_NAME "digitalfrost"
        COMPANY_WEBSITE "https://github.com/digitalfrost84/NatAmbio-VST3"
        BUNDLE_ID "com.github.digitalfrost84.NatAmbio"
        VERSION "${PROJECT_VERSION}"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        PLUGIN_MANUFACTURER_CODE Namb
        PLUGIN_CODE NaX3
        FORMATS VST3
        VST3_CATEGORIES "Fx" "Spatial"
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Icons/NatAmbioLogo.png"
        ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Icons/NatAmbioLogo.png"
    )

    target_sources(NatAmbio PRIVATE ${PLUGIN_SOURCES} ${NATAMBIO_EDITOR_SOURCES})
    target_include_directories(NatAmbio PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
    target_link_libraries(NatAmbio PRIVATE
        natambio_core
        juce::juce_audio_basics
        juce::juce_audio_processors
        juce::juce_core
        juce::juce_data_structures
        juce::juce_dsp
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_recommended_config_flags
    )

    juce_add_binary_data(NatAmbioAssets
        SOURCES
            Assets/Fonts/InterMedium.ttf
            Assets/Fonts/RecursiveMonoSans-Regular.ttf
    )
    target_link_libraries(NatAmbio PRIVATE NatAmbioAssets)

    target_compile_definitions(NatAmbio PRIVATE
        NATAMBIO_USE_LEGACY_EDITOR=$<BOOL:${NATAMBIO_USE_LEGACY_EDITOR}>
        NATAMBIO_TELEMETRY_PREFIX=\"NatAmbioVst3Telemetry_\"
        JUCE_VST3_CAN_REPLACE_VST2=0
        NATAMBIO_ENABLE_RT_DIAGNOSTICS=$<BOOL:${NATAMBIO_ENABLE_RT_DIAGNOSTICS}>
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=0
        JUCE_PLUGINHOST_VST=0
        JUCE_PLUGINHOST_AU=0
        JUCE_PLUGINHOST_LADSPA=0
        JUCE_PLUGINHOST_LV2=0
        JUCE_PLUGINHOST_ARA=0
    )

    if(APPLE)
        # This expression resolves to the .vst3 bundle itself. Deriving the
        # path from the binary location is not portable to Apple generators.
        set(NATAMBIO_VST3_TEST_PATH "$<TARGET_BUNDLE_DIR:NatAmbio_VST3>")
    elseif(WIN32)
        set(NATAMBIO_VST3_TEST_PATH "$<TARGET_FILE:NatAmbio_VST3>")
    else()
        set(NATAMBIO_VST3_TEST_PATH "$<TARGET_FILE_DIR:NatAmbio_VST3>/../..")
    endif()

    if(NATAMBIO_BUILD_TESTS)
        add_executable(LiveStereoSpectrumTest
            Tests/LiveStereoSpectrumTest.cpp
        )
        target_include_directories(LiveStereoSpectrumTest PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/Source"
        )
        target_link_libraries(LiveStereoSpectrumTest PRIVATE
            juce::juce_dsp
            juce::juce_recommended_config_flags
        )
        target_compile_definitions(LiveStereoSpectrumTest PRIVATE
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
        )
        add_test(NAME live_stereo_spectrum COMMAND LiveStereoSpectrumTest)

        # JUCE module targets carry their implementation sources as interface
        # sources. Compile the host stack once instead of once per VST3 probe;
        # this keeps local and CI builds bounded without reducing coverage.
        add_library(NatAmbioHostTestSupport STATIC
            Tests/JuceHostTestSupport.cpp
        )
        target_include_directories(NatAmbioHostTestSupport PUBLIC
            "${JUCE_SOURCE_DIR}/modules"
        )
        target_link_libraries(NatAmbioHostTestSupport PRIVATE
            juce::juce_audio_basics
            juce::juce_audio_processors
            juce::juce_audio_utils
            juce::juce_core
            juce::juce_data_structures
            juce::juce_events
            juce::juce_graphics
            juce::juce_gui_basics
            juce::juce_recommended_config_flags
        )
        target_compile_definitions(NatAmbioHostTestSupport PUBLIC
            JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
            JUCE_MODAL_LOOPS_PERMITTED=1
            JUCE_PLUGINHOST_VST3=1
            JUCE_PLUGINHOST_VST=0
            JUCE_PLUGINHOST_AU=0
            JUCE_PLUGINHOST_LADSPA=0
            JUCE_PLUGINHOST_LV2=0
            JUCE_PLUGINHOST_ARA=0
            JUCE_STANDALONE_APPLICATION=1
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
        )

        add_executable(Vst3RenderSanityTest
            Tests/Vst3RenderSanityTest.cpp
        )
        target_include_directories(Vst3RenderSanityTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
        target_link_libraries(Vst3RenderSanityTest PRIVATE
            natambio_core
            NatAmbioHostTestSupport
        )
        add_dependencies(Vst3RenderSanityTest NatAmbio_VST3)
        add_test(NAME vst3_render_sanity
            COMMAND Vst3RenderSanityTest "${NATAMBIO_VST3_TEST_PATH}"
        )

        add_executable(Vst3PresetProbe
            Tests/Vst3PresetProbe.cpp
        )
        target_link_libraries(Vst3PresetProbe PRIVATE
            NatAmbioHostTestSupport
        )
        target_compile_definitions(Vst3PresetProbe PRIVATE
            NATAMBIO_EXPECTED_VERSION=\"${PROJECT_VERSION}\"
            NATAMBIO_EXPECTED_NAME=\"${NATAMBIO_PRODUCT_NAME}\"
        )
        add_dependencies(Vst3PresetProbe NatAmbio_VST3)
        add_test(NAME vst3_contract_probe
            COMMAND Vst3PresetProbe "${NATAMBIO_VST3_TEST_PATH}"
        )

        if(NATAMBIO_USE_LEGACY_EDITOR)
            set(NATAMBIO_EDITOR_SMOKE_SOURCE Tests/LegacyEditorSmokeTest.cpp)
            set(NATAMBIO_EDITOR_SMOKE_NAME natambio_legacy_editor_smoke)
        else()
            set(NATAMBIO_EDITOR_SMOKE_SOURCE Tests/NatAmbioEditorSmokeTest.cpp)
            set(NATAMBIO_EDITOR_SMOKE_NAME natambio_editor_smoke)
        endif()

        add_executable(NatAmbioEditorSmokeTest ${NATAMBIO_EDITOR_SMOKE_SOURCE})
        target_include_directories(NatAmbioEditorSmokeTest PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/Source"
            "${JUCE_SOURCE_DIR}/modules"
        )
        target_link_libraries(NatAmbioEditorSmokeTest PRIVATE
            NatAmbio
        )
        target_compile_definitions(NatAmbioEditorSmokeTest PRIVATE
            JucePlugin_Name="${NATAMBIO_PRODUCT_NAME}"
            NATAMBIO_USE_LEGACY_EDITOR=$<BOOL:${NATAMBIO_USE_LEGACY_EDITOR}>
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
        )
        add_test(NAME ${NATAMBIO_EDITOR_SMOKE_NAME} COMMAND NatAmbioEditorSmokeTest)

        if(WIN32)
            if(NOT NATAMBIO_USE_LEGACY_EDITOR)
                add_executable(NatAmbioTelemetryIpcTest
                Tests/NatAmbioTelemetryIpcTest.cpp
                )
                target_include_directories(NatAmbioTelemetryIpcTest PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/Source"
                "${JUCE_SOURCE_DIR}/modules"
                )
                target_link_libraries(NatAmbioTelemetryIpcTest PRIVATE
                NatAmbio
                )
                target_compile_definitions(NatAmbioTelemetryIpcTest PRIVATE
                JucePlugin_Name="${NATAMBIO_PRODUCT_NAME}"
                NATAMBIO_TELEMETRY_PREFIX=\"NatAmbioVst3Telemetry_\"
                JUCE_WEB_BROWSER=0
                JUCE_USE_CURL=0
                )
                add_test(NAME natambio_live_telemetry_ipc COMMAND NatAmbioTelemetryIpcTest)
                set_tests_properties(natambio_live_telemetry_ipc PROPERTIES
                RUN_SERIAL TRUE
                TIMEOUT 30
                )
            endif()

            add_executable(Vst3ModuleUnloadTest
                Tests/Vst3ModuleUnloadTest.cpp
            )
            target_link_libraries(Vst3ModuleUnloadTest PRIVATE
                juce::juce_vst3_headers
                user32
            )
            target_compile_definitions(Vst3ModuleUnloadTest PRIVATE
                UNICODE
                _UNICODE
                WIN32_LEAN_AND_MEAN
                NOMINMAX
            )
            add_dependencies(Vst3ModuleUnloadTest NatAmbio_VST3)
            add_test(NAME natambio_vst3_unload_compliant
                COMMAND Vst3ModuleUnloadTest compliant "${NATAMBIO_VST3_TEST_PATH}")
            add_test(NAME natambio_vst3_unload_broken_host
                COMMAND Vst3ModuleUnloadTest broken-host "${NATAMBIO_VST3_TEST_PATH}")
            add_test(NAME natambio_vst3_unload_off_thread_teardown
                COMMAND Vst3ModuleUnloadTest off-thread-teardown "${NATAMBIO_VST3_TEST_PATH}")
            set_tests_properties(
                natambio_vst3_unload_compliant
                natambio_vst3_unload_broken_host
                natambio_vst3_unload_off_thread_teardown
                PROPERTIES RUN_SERIAL TRUE TIMEOUT 15
            )
        endif()

        add_executable(PluginProcessorContractTest
            Tests/PluginProcessorContractTest.cpp
        )
        target_include_directories(PluginProcessorContractTest PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/Source"
            "${JUCE_SOURCE_DIR}/modules"
        )
        target_link_libraries(PluginProcessorContractTest PRIVATE
            NatAmbio
        )
        target_compile_definitions(PluginProcessorContractTest PRIVATE
            JucePlugin_Name="${NATAMBIO_PRODUCT_NAME}"
            JUCE_PLUGINHOST_VST3=0
            JUCE_PLUGINHOST_VST=0
            JUCE_PLUGINHOST_AU=0
            JUCE_PLUGINHOST_LADSPA=0
            JUCE_PLUGINHOST_LV2=0
            JUCE_PLUGINHOST_ARA=0
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
        )
        add_test(NAME plugin_processor_contracts COMMAND PluginProcessorContractTest)
    endif()


    if(WIN32)
        target_compile_definitions(NatAmbio PRIVATE JUCE_WIN_PER_MONITOR_DPI_AWARE=1)

        set(NATAMBIO_WINDOWS_VERSION_TWEAK "${PROJECT_VERSION_TWEAK}")
        if(NATAMBIO_WINDOWS_VERSION_TWEAK STREQUAL "")
            set(NATAMBIO_WINDOWS_VERSION_TWEAK 0)
        endif()
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
        set(NATAMBIO_DPI_MANIFEST_PATH
            "${CMAKE_CURRENT_BINARY_DIR}/generated/NatAmbioDpiAware.manifest")
        configure_file(
            "${CMAKE_CURRENT_SOURCE_DIR}/Source/Windows/NatAmbioDpiAware.manifest.in"
            "${NATAMBIO_DPI_MANIFEST_PATH}"
            @ONLY)

        if(TARGET NatAmbio_VST3)
            add_custom_command(TARGET NatAmbio_VST3 POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Icons/NatAmbio.ico"
                    "$<TARGET_FILE_DIR:NatAmbio_VST3>/../../PlugIn.ico"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Icons/NatAmbio.ico"
                    "$<TARGET_FILE_DIR:NatAmbio_VST3>/../../NatAmbio.ico"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_CURRENT_SOURCE_DIR}/Source/Windows/NatAmbioBundleDesktop.ini"
                    "$<TARGET_FILE_DIR:NatAmbio_VST3>/../../desktop.ini"
                VERBATIM
            )
        endif()

        if(TARGET NatAmbio_VST3 AND MSVC)
            target_link_options(NatAmbio_VST3 PRIVATE
                "/MANIFESTINPUT:${NATAMBIO_DPI_MANIFEST_PATH}")
        endif()
    endif()

    if(APPLE)
        # JUCE creates moduleinfo.json in a POST_BUILD command. Append our
        # signer after juce_add_plugin() and all bundle mutations so the final
        # signature seals the manifest. Xcode's own signing is disabled for
        # this target to keep that ordering deterministic across generators.
        set_target_properties(NatAmbio_VST3 PROPERTIES
            XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
            XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED "NO")

        add_custom_command(TARGET NatAmbio_VST3 POST_BUILD
            COMMAND "${CMAKE_COMMAND}"
                "-DNATAMBIO_BUNDLE_PATH=$<TARGET_BUNDLE_DIR:NatAmbio_VST3>"
                "-DNATAMBIO_CODESIGN_IDENTITY=${NATAMBIO_MACOS_CODESIGN_IDENTITY}"
                "-DNATAMBIO_CODESIGN_HARDENED_RUNTIME=${NATAMBIO_MACOS_CODESIGN_HARDENED_RUNTIME}"
                "-DNATAMBIO_CODESIGN_TIMESTAMP=${NATAMBIO_MACOS_CODESIGN_TIMESTAMP}"
                "-DNATAMBIO_CODESIGN_ENTITLEMENTS=${NATAMBIO_MACOS_CODESIGN_ENTITLEMENTS}"
                "-DNATAMBIO_VERIFY_SIGNATURE=${NATAMBIO_MACOS_VERIFY_SIGNATURE}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/SignMacVst3Bundle.cmake"
            COMMENT "Signing and verifying the completed NatAmbio VST3 bundle"
            VERBATIM)
    endif()

endif()
