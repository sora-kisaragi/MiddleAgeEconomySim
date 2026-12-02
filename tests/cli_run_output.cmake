file(REMOVE_RECURSE "${OUTPUT_DIR}")
file(MAKE_DIRECTORY "${OUTPUT_DIR}")
set(run "${OUTPUT_DIR}/complete")
execute_process(COMMAND "${PROGRAM}" --scenario balanced --days 3 --run-dir "${run}"
    OUTPUT_QUIET ERROR_VARIABLE diagnostic RESULT_VARIABLE code)
if(NOT code EQUAL 0)
    message(FATAL_ERROR "Run export failed: ${diagnostic}")
endif()

file(READ "${run}/config.json" config)
file(READ "${run}/manifest.json" manifest)
if(NOT config MATCHES "\"schema\":\"maes.config.v1\"" OR NOT config MATCHES "\"seed\":\"0\"")
    message(FATAL_ERROR "Missing versioned config: ${config}")
endif()
if(NOT manifest MATCHES "\"last_committed_day\":\"3\"" OR
   NOT manifest MATCHES "\"last_exported_day\":\"3\"" OR
   NOT manifest MATCHES "\"simulation_status\":\"complete\"" OR
   NOT manifest MATCHES "\"output_status\":\"complete\"")
    message(FATAL_ERROR "Unexpected run metadata: ${manifest}")
endif()
foreach(day RANGE 1 3)
    foreach(document actors.csv inventory.csv sectors.csv day.json)
        set(relative "day-${day}/${document}")
        file(SHA256 "${run}/${relative}" digest)
        if(NOT manifest MATCHES "\"path\":\"${relative}\",\"sha256\":\"${digest}\"")
            message(FATAL_ERROR "Missing or wrong digest: ${relative}")
        endif()
    endforeach()
    file(READ "${run}/day-${day}/day.json" report)
    if(NOT report MATCHES "\"cash\":\"7000\"" OR NOT report MATCHES "\"cash_residual\":\"0\"" OR
       NOT report MATCHES "\"debt_residual\":\"0\"" OR NOT report MATCHES "\"inventory_residual\":\"0\"")
        message(FATAL_ERROR "Nonzero or missing conservation result: ${report}")
    endif()
endforeach()
file(SHA256 "${run}/manifest.json" original_manifest)
file(SHA256 "${run}/journal.bin" original_journal)
execute_process(COMMAND "${PROGRAM}" --scenario balanced --days 1 --run-dir "${run}"
    OUTPUT_QUIET ERROR_QUIET RESULT_VARIABLE reuse)
file(SHA256 "${run}/manifest.json" current_manifest)
file(SHA256 "${run}/journal.bin" current_journal)
if(reuse EQUAL 0 OR NOT original_manifest STREQUAL current_manifest OR NOT original_journal STREQUAL current_journal)
    message(FATAL_ERROR "Existing run was overwritten or reused")
endif()

set(partial "${OUTPUT_DIR}/partial")
execute_process(COMMAND "${FAILURE_PROGRAM}" --scenario balanced --days 3 --run-dir "${partial}"
    OUTPUT_QUIET ERROR_QUIET RESULT_VARIABLE stopped)
if(stopped EQUAL 0 OR EXISTS "${partial}/day-1")
    message(FATAL_ERROR "Stopped simulation published an incomplete day")
endif()
file(READ "${partial}/manifest.json" partial_manifest)
if(NOT partial_manifest MATCHES "\"last_committed_day\":\"0\"" OR
   NOT partial_manifest MATCHES "\"incomplete_day\":\"1\"" OR
   NOT partial_manifest MATCHES "\"simulation_status\":\"failed\"")
    message(FATAL_ERROR "Stopped simulation has wrong metadata: ${partial_manifest}")
endif()
file(REMOVE "${partial}/manifest.json")
execute_process(COMMAND "${PROGRAM}" --scenario balanced --recover-journal "${partial}/journal.bin"
    OUTPUT_VARIABLE recovered ERROR_VARIABLE error RESULT_VARIABLE restored)
if(NOT restored EQUAL 0 OR NOT recovered MATCHES "last_committed_day=0\nincomplete_day=1")
    message(FATAL_ERROR "Journal could not identify accepted days without a manifest: ${error}")
endif()
