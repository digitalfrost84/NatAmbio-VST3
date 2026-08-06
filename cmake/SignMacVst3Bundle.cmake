cmake_minimum_required(VERSION 3.24)

foreach(_required_variable
        NATAMBIO_BUNDLE_PATH
        NATAMBIO_CODESIGN_IDENTITY
        NATAMBIO_CODESIGN_HARDENED_RUNTIME
        NATAMBIO_CODESIGN_TIMESTAMP
        NATAMBIO_VERIFY_SIGNATURE)
    if(NOT DEFINED ${_required_variable})
        message(FATAL_ERROR "${_required_variable} was not provided")
    endif()
endforeach()

if(NATAMBIO_CODESIGN_IDENTITY STREQUAL "")
    message(FATAL_ERROR "NATAMBIO_CODESIGN_IDENTITY must not be empty; use '-' for ad-hoc signing")
endif()

if(NOT IS_DIRECTORY "${NATAMBIO_BUNDLE_PATH}")
    message(FATAL_ERROR "VST3 bundle was not found: ${NATAMBIO_BUNDLE_PATH}")
endif()

# JUCE writes this file in a POST_BUILD step. Requiring it here both catches a
# broken bundle and guarantees that the signature seals the final manifest.
set(_module_info "${NATAMBIO_BUNDLE_PATH}/Contents/Resources/moduleinfo.json")
if(NOT EXISTS "${_module_info}")
    message(FATAL_ERROR "VST3 moduleinfo.json was not generated before signing: ${_module_info}")
endif()

find_program(_natambio_codesign codesign REQUIRED)

function(_natambio_resolve_auto_setting input output)
    string(TOUPPER "${input}" _value)

    if(_value STREQUAL "AUTO")
        if(NATAMBIO_CODESIGN_IDENTITY STREQUAL "-")
            set(_value OFF)
        else()
            set(_value ON)
        endif()
    elseif(NOT _value STREQUAL "ON" AND NOT _value STREQUAL "OFF")
        message(FATAL_ERROR "Expected AUTO, ON, or OFF; received '${input}'")
    endif()

    set(${output} "${_value}" PARENT_SCOPE)
endfunction()

_natambio_resolve_auto_setting(
    "${NATAMBIO_CODESIGN_HARDENED_RUNTIME}" _hardened_runtime)
_natambio_resolve_auto_setting(
    "${NATAMBIO_CODESIGN_TIMESTAMP}" _trusted_timestamp)

set(_sign_arguments --force --sign "${NATAMBIO_CODESIGN_IDENTITY}")

if(_hardened_runtime)
    list(APPEND _sign_arguments --options runtime)
endif()

if(_trusted_timestamp)
    list(APPEND _sign_arguments --timestamp)
else()
    list(APPEND _sign_arguments --timestamp=none)
endif()

if(DEFINED NATAMBIO_CODESIGN_ENTITLEMENTS
   AND NOT NATAMBIO_CODESIGN_ENTITLEMENTS STREQUAL "")
    if(NOT EXISTS "${NATAMBIO_CODESIGN_ENTITLEMENTS}")
        message(FATAL_ERROR
            "codesign entitlements file was not found: ${NATAMBIO_CODESIGN_ENTITLEMENTS}")
    endif()
    list(APPEND _sign_arguments --entitlements "${NATAMBIO_CODESIGN_ENTITLEMENTS}")
endif()

execute_process(
    COMMAND "${_natambio_codesign}" ${_sign_arguments} "${NATAMBIO_BUNDLE_PATH}"
    RESULT_VARIABLE _sign_result
    OUTPUT_VARIABLE _sign_output
    ERROR_VARIABLE _sign_error)

if(NOT _sign_result EQUAL 0)
    message(FATAL_ERROR
        "Signing the completed VST3 bundle failed (${_sign_result}).\n${_sign_output}${_sign_error}")
endif()

if(NATAMBIO_VERIFY_SIGNATURE)
    execute_process(
        COMMAND "${_natambio_codesign}"
            --verify --deep --strict --all-architectures --verbose=2
            "${NATAMBIO_BUNDLE_PATH}"
        RESULT_VARIABLE _verify_result
        OUTPUT_VARIABLE _verify_output
        ERROR_VARIABLE _verify_error)

    if(NOT _verify_result EQUAL 0)
        message(FATAL_ERROR
            "Strict VST3 signature verification failed (${_verify_result}).\n"
            "${_verify_output}${_verify_error}")
    endif()

    message(STATUS "Signed and verified completed VST3 bundle: ${NATAMBIO_BUNDLE_PATH}")
else()
    message(STATUS "Signed completed VST3 bundle: ${NATAMBIO_BUNDLE_PATH}")
endif()
