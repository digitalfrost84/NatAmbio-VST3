# Include this file through CMAKE_PROJECT_INCLUDE.  The deferred call runs after
# the repository's top-level CMakeLists has declared the local verification
# driver and its normal tests.
# Clear a stale guard left by older versions after a failed configure.
if(DEFINED CACHE{NATAMBIO_PARITY_INCLUDE_SCHEDULED})
    unset(NATAMBIO_PARITY_INCLUDE_SCHEDULED CACHE)
endif()
if(NATAMBIO_PARITY_INCLUDE_SCHEDULED)
    return()
endif()
# Keep this guard local to one configure run. A cached guard survives a failed
# dependency check and suppresses oracle target creation on every retry.
set(NATAMBIO_PARITY_INCLUDE_SCHEDULED TRUE)

option(NATAMBIO_BUILD_UPSTREAM_ORACLE "Build the compiled upstream parity oracle" ON)
set(NATAMBIO_PARITY_TIER "smoke" CACHE STRING "Compiled upstream parity tier")
set_property(CACHE NATAMBIO_PARITY_TIER PROPERTY STRINGS smoke full)

function(natambio_add_upstream_parity)
    if(NOT NATAMBIO_BUILD_UPSTREAM_ORACLE)
        return()
    endif()
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "The compiled upstream NAE oracle currently requires Linux/POSIX semaphores")
    endif()
    if(NOT TARGET NatAmbio_VerificationDriver)
        message(FATAL_ERROR "Upstream parity requires NATAMBIO_BUILD_VERIFICATION_DRIVER=ON")
    endif()

    set(expected_commit "6723da8807807aacc71b5d60610dc4f6b808a120")
    foreach(commit_file IN ITEMS
            "${CMAKE_SOURCE_DIR}/external/natambio/UPSTREAM_COMMIT.txt"
            "${CMAKE_SOURCE_DIR}/Tests/golden_refs/UPSTREAM_COMMIT.txt")
        file(READ "${commit_file}" actual_commit)
        string(STRIP "${actual_commit}" actual_commit)
        if(NOT actual_commit STREQUAL expected_commit)
            message(FATAL_ERROR "Upstream commit mismatch in ${commit_file}: ${actual_commit}")
        endif()
    endforeach()
    if(NOT NATAMBIO_UPSTREAM_COMMIT STREQUAL expected_commit)
        message(FATAL_ERROR "NATAMBIO_UPSTREAM_COMMIT does not match the oracle commit")
    endif()

    include("${CMAKE_SOURCE_DIR}/Tests/UpstreamOracle/UpstreamSourceHashes.cmake")
    foreach(manifest_entry IN LISTS NATAMBIO_ORACLE_SOURCE_HASHES)
        string(REPLACE "|" ";" fields "${manifest_entry}")
        list(GET fields 0 relative_path)
        list(GET fields 1 expected_hash)
        set(source_path "${CMAKE_SOURCE_DIR}/${relative_path}")
        file(READ "${source_path}" source_text)
        string(REPLACE "\r\n" "\n" source_text "${source_text}")
        string(REPLACE "\r" "\n" source_text "${source_text}")
        string(SHA256 actual_hash "${source_text}")
        if(NOT actual_hash STREQUAL expected_hash)
            message(FATAL_ERROR
                "Pinned upstream source hash mismatch: ${relative_path}\n"
                "expected ${expected_hash}\nactual   ${actual_hash}")
        endif()
    endforeach()

    set(INPUT_CPP "${CMAKE_SOURCE_DIR}/external/natambio/src/nae.cpp")
    set(INPUT_HPP "${CMAKE_SOURCE_DIR}/external/natambio/src/nae.hpp")
    set(OUTPUT_DIR "${CMAKE_BINARY_DIR}/generated/upstream_oracle")
    include("${CMAKE_SOURCE_DIR}/Tests/UpstreamOracle/PrepareNaeOracle.cmake")

    find_package(Threads REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FFTW3F REQUIRED IMPORTED_TARGET fftw3f)
    pkg_check_modules(FFTW3 REQUIRED IMPORTED_TARGET fftw3)
    find_path(SNDFILE_INCLUDE_DIR sndfile.h REQUIRED)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)

    add_library(natambio_upstream_oracle_dsp STATIC
        "${OUTPUT_DIR}/nae.cpp"
        "${OUTPUT_DIR}/nae.hpp"
        "${CMAKE_SOURCE_DIR}/external/natambio/src/structs.hpp"
        "${CMAKE_SOURCE_DIR}/external/natambio/lib/xtc.c"
        "${CMAKE_SOURCE_DIR}/external/natambio/lib/xtc.h"
        "${CMAKE_SOURCE_DIR}/external/natambio/lib/dsp.c"
        "${CMAKE_SOURCE_DIR}/external/natambio/lib/dsp.h"
        "${CMAKE_SOURCE_DIR}/external/natambio/lib/binaural_cues.c"
        "${CMAKE_SOURCE_DIR}/external/natambio/lib/binaural_cues.h"
    )
    target_include_directories(natambio_upstream_oracle_dsp PRIVATE
        "${OUTPUT_DIR}"
        "${CMAKE_SOURCE_DIR}/external/natambio/src"
        "${CMAKE_SOURCE_DIR}/external/natambio/lib"
        "${SNDFILE_INCLUDE_DIR}"
    )
    target_compile_features(natambio_upstream_oracle_dsp PRIVATE c_std_99 cxx_std_20)
    target_link_libraries(natambio_upstream_oracle_dsp PRIVATE
        Threads::Threads
        PkgConfig::FFTW3F
        PkgConfig::FFTW3
        m
    )
    set_target_properties(natambio_upstream_oracle_dsp PROPERTIES
        LINKER_LANGUAGE CXX
        POSITION_INDEPENDENT_CODE ON
    )

    add_executable(natambio_upstream_oracle
        "${CMAKE_SOURCE_DIR}/Tests/UpstreamOracle/UpstreamOracleMain.cpp"
    )
    target_include_directories(natambio_upstream_oracle PRIVATE
        "${OUTPUT_DIR}"
        "${CMAKE_SOURCE_DIR}/external/natambio/src"
        "${CMAKE_SOURCE_DIR}/external/natambio/lib"
        "${SNDFILE_INCLUDE_DIR}"
    )
    target_compile_features(natambio_upstream_oracle PRIVATE cxx_std_20)
    target_link_libraries(natambio_upstream_oracle PRIVATE
        natambio_upstream_oracle_dsp
        Threads::Threads
        PkgConfig::FFTW3F
        PkgConfig::FFTW3
        m
    )

    add_test(NAME upstream_parity_comparator_self_test
        COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/Tests/run_compiled_upstream_parity.py"
                --self-test
    )
    set_tests_properties(upstream_parity_comparator_self_test PROPERTIES
        LABELS "upstream-parity;negative-controls"
    )

    add_test(NAME compiled_upstream_parity
        COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/Tests/run_compiled_upstream_parity.py"
                --oracle $<TARGET_FILE:natambio_upstream_oracle>
                --local $<TARGET_FILE:NatAmbio_VerificationDriver>
                --tier "${NATAMBIO_PARITY_TIER}"
                --work-dir "${CMAKE_BINARY_DIR}/upstream-parity-work"
                --report "${CMAKE_BINARY_DIR}/upstream-parity-report.json"
    )
    set_tests_properties(compiled_upstream_parity PROPERTIES
        LABELS "upstream-parity;compiled-oracle"
        TIMEOUT 1800
    )

    add_test(NAME compiled_upstream_pipeline_parity
        COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/Tests/run_compiled_upstream_pipeline.py"
                --oracle $<TARGET_FILE:natambio_upstream_oracle>
                --local $<TARGET_FILE:NatAmbio_VerificationDriver>
                --tier "${NATAMBIO_PARITY_TIER}"
                --work-dir "${CMAKE_BINARY_DIR}/upstream-pipeline-work"
                --report "${CMAKE_BINARY_DIR}/upstream-pipeline-report.json"
    )
    set_tests_properties(compiled_upstream_pipeline_parity PROPERTIES
        LABELS "upstream-parity;compiled-oracle;pipeline"
        TIMEOUT 1800
    )
endfunction()

cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL natambio_add_upstream_parity)
