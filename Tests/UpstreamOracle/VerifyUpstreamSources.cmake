if(NOT DEFINED SOURCE_ROOT)
    get_filename_component(SOURCE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
endif()

include("${CMAKE_CURRENT_LIST_DIR}/UpstreamSourceHashes.cmake")
foreach(manifest_entry IN LISTS NATAMBIO_ORACLE_SOURCE_HASHES)
    string(REPLACE "|" ";" fields "${manifest_entry}")
    list(GET fields 0 relative_path)
    list(GET fields 1 expected_hash)
    set(source_path "${SOURCE_ROOT}/${relative_path}")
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

message(STATUS "Verified pinned upstream oracle sources")
