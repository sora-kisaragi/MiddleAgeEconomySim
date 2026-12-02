file(REMOVE_RECURSE "${OUTPUT_DIR}")
file(MAKE_DIRECTORY "${OUTPUT_DIR}")
set(journal "${OUTPUT_DIR}/complete.journal")
set(csv "${OUTPUT_DIR}/observations.csv")

execute_process(COMMAND "${PROGRAM}" --scenario balanced --days 3 --journal "${journal}" --csv "${csv}"
    RESULT_VARIABLE run_code ERROR_VARIABLE run_error OUTPUT_QUIET)
if(NOT run_code EQUAL 0)
    message(FATAL_ERROR "Journaled run failed: ${run_error}")
endif()
file(SHA256 "${journal}" before)
execute_process(COMMAND "${PROGRAM}" --scenario balanced --recover-journal "${journal}"
    RESULT_VARIABLE restore_code OUTPUT_VARIABLE restored ERROR_VARIABLE restore_error)
if(NOT restore_code EQUAL 0 OR NOT restored MATCHES "last_committed_day=3\nincomplete_day=none\npartial_tail=no")
    message(FATAL_ERROR "Full recovery failed: ${restored} ${restore_error}")
endif()

execute_process(COMMAND "${PROGRAM}" --scenario balanced --days 3 --journal "${journal}"
    RESULT_VARIABLE replace_code ERROR_QUIET OUTPUT_QUIET)
if(replace_code EQUAL 0)
    message(FATAL_ERROR "Journal could be overwritten")
endif()
execute_process(COMMAND "${PROGRAM}" --scenario balanced --journal "${journal}" --csv "${journal}"
    RESULT_VARIABLE alias_code ERROR_QUIET OUTPUT_QUIET)
if(alias_code EQUAL 0)
    message(FATAL_ERROR "Journal and observation file alias accepted")
endif()
execute_process(COMMAND "${PROGRAM}" --scenario demo --recover-journal "${journal}"
    RESULT_VARIABLE scenario_code ERROR_QUIET OUTPUT_QUIET)
if(scenario_code EQUAL 0)
    message(FATAL_ERROR "Wrong opening configuration accepted")
endif()
file(SHA256 "${journal}" after)
if(NOT before STREQUAL after)
    message(FATAL_ERROR "A read-only or failed operation changed the journal")
endif()

set(partial "${OUTPUT_DIR}/partial.journal")
set(partial_csv "${OUTPUT_DIR}/partial.csv")
execute_process(COMMAND "${FAILURE_PROGRAM}" --scenario balanced --days 3 --journal "${partial}" --csv "${partial_csv}"
    RESULT_VARIABLE failure_code ERROR_QUIET OUTPUT_QUIET)
if(failure_code EQUAL 0)
    message(FATAL_ERROR "Injected daily failure returned success")
endif()
file(STRINGS "${partial_csv}" lines)
list(LENGTH lines row_count)
if(NOT row_count EQUAL 1)
    message(FATAL_ERROR "Incomplete day was exported as normal daily output")
endif()
execute_process(COMMAND "${PROGRAM}" --scenario balanced --recover-journal "${partial}"
    RESULT_VARIABLE partial_code OUTPUT_VARIABLE partial_result ERROR_VARIABLE partial_error)
if(NOT partial_code EQUAL 0 OR NOT partial_result MATCHES "last_committed_day=0\nincomplete_day=1\npartial_tail=no")
    message(FATAL_ERROR "Incomplete-day recovery failed: ${partial_result} ${partial_error}")
endif()
