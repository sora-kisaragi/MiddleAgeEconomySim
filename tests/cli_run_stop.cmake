if(NOT PROGRAM OR NOT OUTPUT_DIR)
  message(FATAL_ERROR "PROGRAM and OUTPUT_DIR are required")
endif()
file(REMOVE_RECURSE "${OUTPUT_DIR}")
file(MAKE_DIRECTORY "${OUTPUT_DIR}")
execute_process(COMMAND "${PROGRAM}" --days 0
  RESULT_VARIABLE invalid ERROR_VARIABLE invalid_detail)
if(NOT invalid EQUAL 2 OR NOT invalid_detail MATCHES "exit_reason=invalid input")
  message(FATAL_ERROR "Input rejection has an unexpected status: ${invalid} ${invalid_detail}")
endif()

execute_process(COMMAND "${PROGRAM}" --scenario balanced --stop-on-impairment
  RESULT_VARIABLE unsupported ERROR_VARIABLE unsupported_detail)
if(NOT unsupported EQUAL 2 OR NOT unsupported_detail MATCHES "requires a configured village")
  message(FATAL_ERROR "Impairment stopping on a legacy scenario must fail during setup")
endif()

set(shortage "${OUTPUT_DIR}/shortage")
execute_process(COMMAND "${PROGRAM}" --scenario village-shortage --days 20 --stop-on-impairment --run-dir "${shortage}"
  RESULT_VARIABLE impaired OUTPUT_VARIABLE shortage_output ERROR_VARIABLE shortage_error)
if(NOT impaired EQUAL 5 OR NOT shortage_error MATCHES "exit_reason=economic impairment")
  message(FATAL_ERROR "Expected the configured economy to stop at impairment: ${impaired}\n${shortage_error}\n${shortage_output}")
endif()
file(READ "${shortage}/manifest.json" metadata)
foreach(value IN ITEMS "\"exit_reason\":\"economic impairment\"" "\"last_committed_day\":\"14\""
    "\"last_exported_day\":\"14\"" "\"incomplete_day\":null")
  string(FIND "${metadata}" "${value}" position)
  if(position LESS 0)
    message(FATAL_ERROR "Wrong day-14 archive metadata, missing ${value}")
  endif()
endforeach()
if(EXISTS "${shortage}/day-15")
  message(FATAL_ERROR "A day was exported after the requested impairment stop")
endif()
execute_process(COMMAND "${PROGRAM}" --regenerate-report "${shortage}"
  RESULT_VARIABLE report_result OUTPUT_VARIABLE report_output ERROR_VARIABLE report_error)
if(NOT report_result EQUAL 0 OR NOT report_output MATCHES "included_days=14")
  message(FATAL_ERROR "The impairment report lost committed data: ${report_error}")
endif()

foreach(version IN ITEMS a b)
  execute_process(COMMAND "${PROGRAM}" --scenario village-fixture --days 3 --journal "${OUTPUT_DIR}/repeat-${version}.bin"
    RESULT_VARIABLE completed OUTPUT_VARIABLE simulation_${version} ERROR_VARIABLE error_detail)
  if(NOT completed EQUAL 0)
    message(FATAL_ERROR "Reproducibility execution ${version} failed: ${error_detail}")
  endif()
endforeach()
file(SHA256 "${OUTPUT_DIR}/repeat-a.bin" journal_a)
file(SHA256 "${OUTPUT_DIR}/repeat-b.bin" journal_b)
if(NOT journal_a STREQUAL journal_b OR NOT simulation_a STREQUAL simulation_b)
  message(FATAL_ERROR "The fixed scenario produced different histories on repetition")
endif()

if(UNIX)
  set(manual "${OUTPUT_DIR}/manual")
  execute_process(COMMAND /bin/sh -c [=[
"$1" --scenario balanced --days 10000 --run-dir "$2" >"$3" 2>&1 &
child=$!
while [ ! -f "$2/day-1/day.json" ] && kill -0 "$child" 2>/dev/null; do
  sleep 0.01
done
kill -TERM "$child" 2>/dev/null
wait "$child"
]=] sh "${PROGRAM}" "${manual}" "${OUTPUT_DIR}/manual.log"
      RESULT_VARIABLE stopped TIMEOUT 30)
  if(NOT stopped EQUAL 143)
    message(FATAL_ERROR "Manual stop should return 143, got ${stopped}")
  endif()
  file(READ "${manual}/manifest.json" metadata)
  foreach(value IN ITEMS "\"simulation_status\":\"partial\"" "\"exit_reason\":\"manual stop\"" "\"incomplete_day\":null")
    string(FIND "${metadata}" "${value}" position)
    if(position LESS 0)
      message(FATAL_ERROR "Manual stop archive is missing ${value}: ${metadata}")
    endif()
  endforeach()
endif()
