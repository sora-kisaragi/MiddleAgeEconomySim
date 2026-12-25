cmake_minimum_required(VERSION 3.14)

# コンパイラの明示的な設定（GCCを強制）
set(CMAKE_C_COMPILER "gcc-14")
set(CMAKE_CXX_COMPILER "g++-14")

project(MiddleAgeEconomySim VERSION 0.1.0 LANGUAGES CXX)

# C++17を指定
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 警告レベルを設定
if(MSVC)
  add_compile_options(/W4)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# インクルードディレクトリ
include_directories(include)

# Preserve the exact source revision in exported run metadata.
find_package(Git QUIET)
set(ECONOMY_BUILD_REVISION "unknown")
if(Git_FOUND)
  execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" OUTPUT_VARIABLE economy_git_head
    RESULT_VARIABLE economy_git_result OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(economy_git_result EQUAL 0)
    set(ECONOMY_BUILD_REVISION "${economy_git_head}")
    execute_process(COMMAND "${GIT_EXECUTABLE}" status --porcelain
      WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" OUTPUT_VARIABLE economy_git_changes ERROR_QUIET)
    if(NOT economy_git_changes STREQUAL "")
      string(APPEND ECONOMY_BUILD_REVISION "-dirty")
    endif()
  endif()
endif()
add_compile_definitions(ECONOMY_BUILD_REVISION="${ECONOMY_BUILD_REVISION}")

# ソースファイルを収集
file(GLOB_RECURSE SOURCES "src/*.cpp")

# メインの実行ファイルのビルドを条件付きに
if(NOT DEFINED BUILD_MAIN OR BUILD_MAIN)
    add_executable(${PROJECT_NAME} ${SOURCES})
endif()

# テスト設定
enable_testing()
add_subdirectory(tests)

if(TARGET ${PROJECT_NAME})
  add_executable(simulation_failure_cli tests/cli_failure_stub.cpp src/main.cpp src/agent.cpp
    src/personality.cpp src/simulation_options.cpp src/settlement_service.cpp src/settlement_journal.cpp src/run_output.cpp src/run_report.cpp)
  target_compile_definitions(simulation_failure_cli PRIVATE ECONOMY_LEGACY_CLI_TEST_STUB=1)
  add_test(NAME CliScenario.Village
    COMMAND ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:${PROJECT_NAME}>"
      "-DOUTPUT_DIR=${CMAKE_BINARY_DIR}/village-cli-test" -P "${CMAKE_SOURCE_DIR}/tests/cli_village.cmake")
  add_test(NAME CliScenario.StopReasons
    COMMAND ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:${PROJECT_NAME}>"
      "-DOUTPUT_DIR=${CMAKE_BINARY_DIR}/stop-cli-test" -P "${CMAKE_SOURCE_DIR}/tests/cli_run_stop.cmake")
  add_test(NAME CliScenario.FailedDay
    COMMAND ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:simulation_failure_cli>"
      -P "${CMAKE_SOURCE_DIR}/tests/cli_failure.cmake")
  add_test(NAME CliScenario.Csv
    COMMAND ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:${PROJECT_NAME}>"
      "-DFAILURE_PROGRAM=$<TARGET_FILE:simulation_failure_cli>"
      "-DOUTPUT_DIR=${CMAKE_BINARY_DIR}/csv-cli-test" -P "${CMAKE_SOURCE_DIR}/tests/cli_csv.cmake")
  add_test(NAME CliScenario.Timeline
    COMMAND ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:${PROJECT_NAME}>"
      "-DFAILURE_PROGRAM=$<TARGET_FILE:simulation_failure_cli>"
      "-DOUTPUT_DIR=${CMAKE_BINARY_DIR}/timeline-cli-test" -P "${CMAKE_SOURCE_DIR}/tests/cli_timeline.cmake")
  add_test(NAME CliScenario.Journal
    COMMAND ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:${PROJECT_NAME}>"
      "-DFAILURE_PROGRAM=$<TARGET_FILE:simulation_failure_cli>"
      "-DOUTPUT_DIR=${CMAKE_BINARY_DIR}/journal-cli-test" -P "${CMAKE_SOURCE_DIR}/tests/cli_journal.cmake")
  add_test(NAME CliScenario.RunOutput
    COMMAND ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:${PROJECT_NAME}>"
      "-DFAILURE_PROGRAM=$<TARGET_FILE:simulation_failure_cli>"
      "-DOUTPUT_DIR=${CMAKE_BINARY_DIR}/run-output-cli-test" -P "${CMAKE_SOURCE_DIR}/tests/cli_run_output.cmake")
  add_test(NAME CliScenario.ArchiveTimeline
    COMMAND ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:${PROJECT_NAME}>"
      "-DOUTPUT_DIR=${CMAKE_BINARY_DIR}/archive-timeline-cli-test"
      "-DCONFIG=${CMAKE_SOURCE_DIR}/validation/village-v4/baseline-v4.json"
      -P "${CMAKE_SOURCE_DIR}/tests/cli_archive_timeline.cmake")
  add_test(NAME CliScenario.RunReport
    COMMAND ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:${PROJECT_NAME}>"
      "-DFAILURE_PROGRAM=$<TARGET_FILE:simulation_failure_cli>"
      "-DOUTPUT_DIR=${CMAKE_BINARY_DIR}/run-report-cli-test" -P "${CMAKE_SOURCE_DIR}/tests/cli_run_report.cmake")
  foreach(scenario balanced shortage oversupply)
    add_test(NAME CliScenario.${scenario}
      COMMAND ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:${PROJECT_NAME}>"
        "-DSCENARIO=${scenario}" -P "${CMAKE_SOURCE_DIR}/tests/cli_scenario.cmake")
  endforeach()
  add_test(NAME CliScenario.InvalidDays COMMAND ${PROJECT_NAME} --days 0)
  set_tests_properties(CliScenario.InvalidDays PROPERTIES WILL_FAIL TRUE)
endif()


# パッケージ設定
set(CPACK_PROJECT_NAME ${PROJECT_NAME})
set(CPACK_PROJECT_VERSION ${PROJECT_VERSION})
include(CPack)

# コードカバレッジの設定（ローカルのみ）
# Phase 1ではカバレッジ収集を行わない
set(PHASE_1 TRUE)
if(PHASE_1)
  message(STATUS "Phase 1: Code coverage is disabled")
  option(CODE_COVERAGE "Enable coverage reporting" OFF)
else()
  option(CODE_COVERAGE "Enable coverage reporting" OFF)
endif()

if(CODE_COVERAGE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU" AND NOT PHASE_1)
  # カバレッジレポート生成用のターゲット
  find_program(LCOV lcov REQUIRED)
  find_program(GENHTML genhtml REQUIRED)
  
  # 実行ファイルとテストにカバレッジフラグを追加
  target_compile_options(${PROJECT_NAME} PRIVATE --coverage -O0)
  target_link_options(${PROJECT_NAME} PRIVATE --coverage)
  
  add_custom_target(coverage
    # カバレッジデータの収集
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/coverage
    COMMAND ${LCOV} --directory . --capture --output-file coverage.info
    # 不要なファイルの除外
    COMMAND ${LCOV} --remove coverage.info '/usr/*' '*/tests/*' '*/googletest/*' --output-file coverage.info
    # HTMLレポートの生成
    COMMAND ${GENHTML} --output-directory coverage coverage.info
    COMMAND ${CMAKE_COMMAND} -E echo "Coverage report generated: file://${CMAKE_BINARY_DIR}/coverage/index.html"
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Generating code coverage report"
  )
endif()
