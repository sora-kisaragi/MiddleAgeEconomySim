file(REMOVE_RECURSE "${OUTPUT_DIR}")
file(MAKE_DIRECTORY "${OUTPUT_DIR}")
set(run "${OUTPUT_DIR}/source")
execute_process(COMMAND "${PROGRAM}" --scenario balanced --days 3 --run-dir "${run}"
    RESULT_VARIABLE sim OUTPUT_QUIET ERROR_VARIABLE err)
if(NOT sim EQUAL 0)
    message(FATAL_ERROR "Report source simulation failed: ${err}")
endif()
file(SHA256 "${run}/journal.bin" journal_before)
file(SHA256 "${run}/manifest.json" manifest_before)

# This executable cannot run any simulated day. Regeneration must still work.
execute_process(COMMAND "${FAILURE_PROGRAM}" --regenerate-report "${run}"
    RESULT_VARIABLE report_code OUTPUT_VARIABLE status ERROR_VARIABLE error)
if(NOT report_code EQUAL 0 OR NOT status MATCHES "simulation_status=complete\nreport_status=complete")
    message(FATAL_ERROR "Regen invoked the simulation or failed: ${status} ${error}")
endif()
file(READ "${run}/report.html" html)
if(NOT html MATCHES "data-simulation-status=\"complete\"" OR NOT html MATCHES ">7000<")
    message(FATAL_ERROR "Saved report misses archived daily data")
endif()
file(SHA256 "${run}/report.html" first_html)
set(second "${OUTPUT_DIR}/second.html")
execute_process(COMMAND "${PROGRAM}" --regenerate-report "${run}" --report-out "${second}"
    RESULT_VARIABLE second_code OUTPUT_QUIET ERROR_VARIABLE second_error)
if(NOT second_code EQUAL 0)
    message(FATAL_ERROR "Output-only retry failed: ${second_error}")
endif()
file(SHA256 "${second}" second_html)
if(NOT first_html STREQUAL second_html)
    message(FATAL_ERROR "Same archive produced a different HTML report")
endif()

execute_process(COMMAND "${PROGRAM}" --regenerate-report "${run}"
    RESULT_VARIABLE conflict OUTPUT_QUIET ERROR_VARIABLE conflict_error)
if(NOT conflict EQUAL 4 OR NOT conflict_error MATCHES "report_status=failed" OR
   NOT conflict_error MATCHES "simulation_status=complete" OR
   NOT conflict_error MATCHES "exit_reason=finished" OR NOT conflict_error MATCHES "output=.*report.html")
    message(FATAL_ERROR "Existing report overwrite was not rejected with diagnostics: ${conflict_error}")
endif()
file(SHA256 "${run}/journal.bin" journal_after)
file(SHA256 "${run}/manifest.json" manifest_after)
file(SHA256 "${run}/report.html" final_html)
if(NOT journal_before STREQUAL journal_after OR NOT manifest_before STREQUAL manifest_after OR NOT final_html STREQUAL first_html)
    message(FATAL_ERROR "Report-only operation rewrote original files")
endif()

set(copied "${OUTPUT_DIR}/copied")
file(COPY "${run}/" DESTINATION "${copied}")
file(READ "${copied}/config.json" config)
file(READ "${copied}/manifest.json" original_manifest)
file(SHA256 "${copied}/config.json" original_hash)
foreach(problem mixed unsupported)
    if(problem STREQUAL "mixed")
        string(REPLACE "\"run_id\":\"source\"" "\"run_id\":\"other\"" changed "${config}")
    else()
        string(REPLACE "maes.config.v1" "maes.config.v99" changed "${config}")
    endif()
    file(WRITE "${copied}/config.json" "${changed}")
    file(SHA256 "${copied}/config.json" current_hash)
    string(REPLACE "${original_hash}" "${current_hash}" updated_manifest "${original_manifest}")
    file(WRITE "${copied}/manifest.json" "${updated_manifest}")
    set(invalid_report "${OUTPUT_DIR}/${problem}.html")
    execute_process(COMMAND "${PROGRAM}" --regenerate-report "${copied}" --report-out "${invalid_report}"
        RESULT_VARIABLE invalid_code OUTPUT_QUIET ERROR_VARIABLE invalid_message)
    if(NOT invalid_code EQUAL 4 OR EXISTS "${invalid_report}" OR
       NOT invalid_message MATCHES "different run or unsupported configuration schema")
        message(FATAL_ERROR "Wrong-run or unsupported config was accepted: ${invalid_message}")
    endif()
endforeach()

set(partial "${OUTPUT_DIR}/stopped")
execute_process(COMMAND "${FAILURE_PROGRAM}" --scenario balanced --days 3 --run-dir "${partial}"
    RESULT_VARIABLE stopped OUTPUT_QUIET ERROR_QUIET)
if(stopped EQUAL 0)
    message(FATAL_ERROR "Partial fixture failed to halt")
endif()
execute_process(COMMAND "${FAILURE_PROGRAM}" --regenerate-report "${partial}"
    RESULT_VARIABLE rendered OUTPUT_VARIABLE partial_status ERROR_VARIABLE partial_error)
if(NOT rendered EQUAL 0 OR NOT partial_status MATCHES "simulation_status=failed"
   OR NOT partial_status MATCHES "included_days=0" OR NOT partial_status MATCHES "exit_reason=daily processing failed")
    message(FATAL_ERROR "Partial report was not recoverable: ${partial_status} ${partial_error}")
endif()
file(READ "${partial}/report.html" partial_html)
if(NOT partial_html MATCHES "data-simulation-status=\"failed\"" OR
   NOT partial_html MATCHES "daily processing failed" OR partial_html MATCHES "<th scope=\"row\">")
    message(FATAL_ERROR "Failed day appears in the report")
endif()
