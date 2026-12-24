# Tests for the Linux platform layer (tests/linux). The portable upstream tests are
# registered by the top-level CMakeLists.txt.

foreach(_stutto_test test_platform_linux test_process_names_linux test_driver_symbols_linux
                     test_redaction_linux test_redaction_stress_linux test_anticheat)
  add_executable(${_stutto_test} tests/linux/${_stutto_test}.cpp)
  target_include_directories(${_stutto_test} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
  )
  target_link_libraries(${_stutto_test} PRIVATE stuttometer_core)
  stuttometer_apply_warnings(${_stutto_test})
  add_test(NAME ${_stutto_test} COMMAND ${_stutto_test})
  set_tests_properties(${_stutto_test} PROPERTIES TIMEOUT 30)
endforeach()

# Scripts for releases and for the automatic tests. They need no build.
foreach(_script packaging/test_release packaging/test_install ci/test_summarize_ctest)
  get_filename_component(_stutto_test ${_script} NAME)
  add_test(NAME ${_stutto_test} COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux/${_script}.sh)
  set_tests_properties(${_stutto_test} PROPERTIES TIMEOUT 60)
endforeach()

# One of its cases asks for 2000 unknown addresses while a thread reads the kernel's symbols without pause.
# Each request may wait for a whole reading: from milliseconds to half a minute, as the threads take turns.
set_tests_properties(test_flight_recorder PROPERTIES TIMEOUT 180)

# TSan build only: every test of this directory runs with the narrow seqlock suppressions.
if(STUTTO_SANITIZE STREQUAL "thread")
  get_property(_stutto_all_tests DIRECTORY PROPERTY TESTS)
  set_property(TEST ${_stutto_all_tests} APPEND PROPERTY ENVIRONMENT
    "TSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tests/linux/tsan.supp:print_suppressions=1")
endif()
