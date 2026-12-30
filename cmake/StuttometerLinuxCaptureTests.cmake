# Tests of the Linux capture backend. Unit tests need no root. Live tests boot a VM and
# carry the label "vm": run them with "ctest -L vm", skip them with "ctest -LE vm".

if(NOT TARGET stuttometer_capture)  # STUTTO_LAUNCHER_ONLY
  return()
endif()

# The fake game's libraries stand in for libvulkan, libEGL, libGL and a driver.
set(_fake_game_src ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux/fixtures/fake_game)
set(_fake_game_out ${CMAKE_CURRENT_BINARY_DIR}/fake_game)
file(GLOB _fake_game_files CONFIGURE_DEPENDS ${_fake_game_src}/*.c ${_fake_game_src}/*.h ${_fake_game_src}/Makefile)
add_custom_command(
  OUTPUT ${_fake_game_out}/fake_game
  COMMAND make -s -C ${_fake_game_src} OUT=${_fake_game_out}
  DEPENDS ${_fake_game_files}
  COMMENT "Building the fake game"
  VERBATIM
)
add_custom_target(stuttometer_fake_game ALL DEPENDS ${_fake_game_out}/fake_game)

foreach(_stutto_test test_privileges_unit test_present_translator test_system_translator test_probe_resolver
                     test_target_binder test_vkprobe_parser test_bpf_objects test_session_bundle_linux test_report_text
                     test_mangohud_log)
  add_executable(${_stutto_test} tests/linux/${_stutto_test}.cpp)
  target_include_directories(${_stutto_test} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
  target_link_libraries(${_stutto_test} PRIVATE stuttometer_capture)
  target_compile_definitions(${_stutto_test} PRIVATE
    STT_FAKE_LIB_DIR="${_fake_game_out}"
    STT_BPF_DIR="${CMAKE_CURRENT_BINARY_DIR}/bpf"
    STT_WORD_LIST="${CMAKE_CURRENT_SOURCE_DIR}/tests/linux/windows_words.txt"
  )
  add_dependencies(${_stutto_test} stuttometer_fake_game)
  stuttometer_apply_warnings(${_stutto_test})
  target_compile_options(${_stutto_test} PRIVATE -Wno-class-memaccess)
  add_test(NAME ${_stutto_test} COMMAND ${_stutto_test})
  set_tests_properties(${_stutto_test} PROPERTIES TIMEOUT 60)
endforeach()

# Runs the real binary as a normal user, so it links nothing of the capture backend.
add_executable(test_unprivileged_cli tests/linux/test_unprivileged_cli.cpp)
target_include_directories(test_unprivileged_cli PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_compile_definitions(test_unprivileged_cli PRIVATE STT_CLI_PATH="$<TARGET_FILE:stuttometer>"
  STT_ORIGINAL_VERSION="${PROJECT_VERSION}" STT_RELEASE_NUMBER="${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/RELEASE_NUMBER"
  STT_WORD_LIST="${CMAKE_CURRENT_SOURCE_DIR}/tests/linux/windows_words.txt")
target_compile_features(test_unprivileged_cli PRIVATE cxx_std_20)
add_dependencies(test_unprivileged_cli stuttometer)
stuttometer_apply_warnings(test_unprivileged_cli)
add_test(NAME test_unprivileged_cli COMMAND test_unprivileged_cli)
set_tests_properties(test_unprivileged_cli PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)

# At most two VMs at a time, whatever "ctest -j" says. An unusable harness (exit 125) is a failure.
# Exit 77 is a run that proves nothing because the host was overloaded: ctest lists it as skipped, not passed.
foreach(_case self_check frames causes audio compaction isolation exports lifecycle faults soak anticheat no_probe
               kernel_frames)
  add_test(NAME vm_${_case} COMMAND
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux/vm/capture/run_capture_test.sh ${CMAKE_CURRENT_BINARY_DIR} ${_case})
  set_tests_properties(vm_${_case} PROPERTIES LABELS vm TIMEOUT 300 PROCESSORS 8 SKIP_RETURN_CODE 77)
endforeach()

# Regression tests of the BPF programs alone, on their tables (tests/linux/vm/regress).
foreach(_case threads disk)
  add_test(NAME vm_regress_${_case} COMMAND
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux/vm/regress/run_regress_test.sh ${CMAKE_CURRENT_BINARY_DIR} ${_case})
  set_tests_properties(vm_regress_${_case} PROPERTIES LABELS vm TIMEOUT 120 PROCESSORS 8)
endforeach()
