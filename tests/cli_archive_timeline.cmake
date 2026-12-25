file(REMOVE_RECURSE "${OUTPUT_DIR}")
file(MAKE_DIRECTORY "${OUTPUT_DIR}/off" "${OUTPUT_DIR}/on")
set(arguments --scenario village-standard --village-config "${CONFIG}"
    --village-condition B0 --seed 42 --days 3)
set(trace "${OUTPUT_DIR}/trace.csv")
foreach(mode off on)
    set(extras)
    if(mode STREQUAL "on")
        set(extras --timeline "${trace}")
    endif()
    execute_process(COMMAND "${PROGRAM}" ${arguments}
        --run-dir "${OUTPUT_DIR}/${mode}/run" ${extras}
        RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE stderr)
    if(NOT status STREQUAL "0" OR NOT stderr STREQUAL "")
        message(FATAL_ERROR "${mode} archive run failed: ${status} ${stderr}")
    endif()
endforeach()

# Keep the run ID exactly the same across the two independent directories.
# Byte equality of the journal includes command/quote and day-commit payloads.
set(off "${OUTPUT_DIR}/off/run")
set(on "${OUTPUT_DIR}/on/run")
file(GLOB_RECURSE before RELATIVE "${off}" "${off}/*")
file(GLOB_RECURSE after RELATIVE "${on}" "${on}/*")
list(LENGTH before count)
if(NOT before STREQUAL after OR NOT count EQUAL 15)
    message(FATAL_ERROR "Unexpected archive files: ${before} / ${after}")
endif()
foreach(relative IN LISTS before)
    file(SHA256 "${off}/${relative}" checksum_off)
    file(SHA256 "${on}/${relative}" checksum_on)
    if(NOT checksum_off STREQUAL checksum_on)
        message(FATAL_ERROR "Timeline affected archive file ${relative}")
    endif()
endforeach()
file(READ "${on}/manifest.json" manifest)
if(NOT manifest MATCHES "\"last_committed_day\":\"3\"" OR
   NOT manifest MATCHES "\"last_exported_day\":\"3\"" OR
   NOT manifest MATCHES "\"output_status\":\"complete\"")
    message(FATAL_ERROR "Expected three complete committed/exported days")
endif()
file(READ "${trace}" timeline)
if(NOT timeline MATCHES "ACTOR_REGISTERED,100,0,0,")
    message(FATAL_ERROR "Expected registered village residents in the diagnostic")
endif()
foreach(day RANGE 1 3)
    if(NOT timeline MATCHES "DAY_STARTED,,${day},1,1" OR
       NOT timeline MATCHES "PHASE_ENTERED,,${day},12,13" OR
       NOT timeline MATCHES "DAY_COMPLETED,,${day},12,14")
        message(FATAL_ERROR "Missing boundaries for day ${day}")
    endif()
endforeach()

set(fresh "${OUTPUT_DIR}/fresh")
file(SHA256 "${trace}" trace_before)
foreach(bad "${fresh}" "${fresh}/./trace.csv" "${OUTPUT_DIR}" "${trace}")
    execute_process(COMMAND "${PROGRAM}" ${arguments} --run-dir "${fresh}" --timeline "${bad}"
        RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET)
    if(NOT status STREQUAL "2" OR EXISTS "${fresh}")
        message(FATAL_ERROR "Overlapping/existing timeline was not refused before export: ${bad}")
    endif()
endforeach()
execute_process(COMMAND "${PROGRAM}" ${arguments} --run-dir "${on}" --timeline "${OUTPUT_DIR}/new.csv"
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET)
file(SHA256 "${trace}" trace_after)
file(SHA256 "${on}/manifest.json" manifest_after)
file(SHA256 "${off}/manifest.json" manifest_before)
if(NOT status STREQUAL "2" OR EXISTS "${OUTPUT_DIR}/new.csv" OR
   NOT trace_before STREQUAL trace_after OR NOT manifest_before STREQUAL manifest_after)
    message(FATAL_ERROR "Existing archive or diagnostic was disturbed")
endif()
