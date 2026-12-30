# The graphical launcher and its tests. Optional: without Qt 6 nothing here exists and the rest of the
# build is unchanged. It uses the Qt of the system, also in the release archive, where it is built apart
# from the static programs (packaging/linux/build_launcher_in_container.sh).

find_package(Qt6 6.5 QUIET COMPONENTS Widgets Test)
# ThreadSanitizer needs an instrumented Qt.
if(NOT Qt6_FOUND OR STUTTO_SANITIZE STREQUAL "thread")
  return()
endif()

# Everything but main(), so that the tests can use it.
add_library(stuttometer_launcher STATIC
  src/linux/launcher/capture_command.cpp
  src/linux/launcher/capture_options.cpp
  src/linux/launcher/capture_page.cpp
  src/linux/launcher/capture_process.cpp
  src/linux/launcher/capture_messages.cpp
  src/linux/launcher/capture_texts.cpp
  src/linux/launcher/disclaimer_page.cpp
  src/linux/launcher/disclaimer_record.cpp
  src/linux/launcher/files.cpp
  src/linux/launcher/game_checker.cpp
  src/linux/launcher/game_list.cpp
  src/linux/launcher/game_programs.cpp
  src/linux/launcher/game_verdict.cpp
  src/linux/launcher/look.cpp
  src/linux/launcher/main_window.cpp
  src/linux/launcher/mode_chooser.cpp
  src/linux/launcher/output_terminal.cpp
  src/linux/launcher/process_dialog.cpp
  src/linux/launcher/program_query.cpp
  src/linux/launcher/programs.cpp
  src/linux/launcher/quit_signals.cpp
  src/linux/launcher/report_file.cpp
  src/linux/launcher/report_folder.cpp
  src/linux/launcher/report_table.cpp
  src/linux/launcher/setup_page.cpp
  src/linux/launcher/sign_band.cpp
  src/linux/launcher/steam_library.cpp
  src/linux/launcher/stutter_panel.cpp
  src/linux/launcher/trace_model.cpp
  src/linux/launcher/trace_paint.cpp
  src/linux/launcher/trace_view.cpp
  src/linux/launcher/trace_view_paint.cpp
  src/linux/launcher/vdf.cpp
  src/linux/launcher/verdict_texts.cpp
  src/linux/launcher/widgets.cpp
)
target_include_directories(stuttometer_launcher PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(stuttometer_launcher PUBLIC stuttometer_core Qt6::Widgets)
target_compile_features(stuttometer_launcher PUBLIC cxx_std_20)
set_target_properties(stuttometer_launcher PROPERTIES AUTOMOC ON)
# Made from packaging/linux/stuttometer.svg with "rsvg-convert -w SIZE": drawing an SVG would need one more library of Qt.
qt_add_resources(stuttometer_launcher stuttometer_icons PREFIX /icons BASE src/linux/launcher/icons
  FILES src/linux/launcher/icons/stuttometer-32.png src/linux/launcher/icons/stuttometer-64.png src/linux/launcher/icons/stuttometer-128.png)
stuttometer_apply_warnings(stuttometer_launcher)

add_executable(stuttometer-launcher src/linux/launcher/main.cpp)
target_link_libraries(stuttometer-launcher PRIVATE stuttometer_launcher)
stuttometer_apply_warnings(stuttometer-launcher)
# It starts the program beside it.
add_dependencies(stuttometer-launcher stuttometer)
if(STUTTO_LAUNCHER_ONLY)  # the tests need the real program
  return()
endif()

# The fake programs have the names and the layout of the real ones.
set(_launcher_fakes ${CMAKE_CURRENT_BINARY_DIR}/launcher_fakes)
foreach(_fake stuttometer starter)
  add_executable(launcher_fake_${_fake} tests/linux/launcher/fake_${_fake}.cpp)
  set_target_properties(launcher_fake_${_fake} PROPERTIES OUTPUT_NAME ${_fake} RUNTIME_OUTPUT_DIRECTORY ${_launcher_fakes})
  stuttometer_apply_warnings(launcher_fake_${_fake})
endforeach()

foreach(_stutto_test test_launcher_files test_launcher_command test_launcher_guards test_launcher_process
                     test_launcher_answers test_launcher_window test_launcher_flow test_launcher_real
                     test_launcher_trace test_launcher_layout test_launcher_terminal
                     test_launcher_messages)
  add_executable(${_stutto_test} tests/linux/launcher/${_stutto_test}.cpp tests/linux/launcher/window_fixture.hpp)
  target_link_libraries(${_stutto_test} PRIVATE stuttometer_launcher Qt6::Test)
  target_compile_definitions(${_stutto_test} PRIVATE
    STT_LAUNCHER_SOURCES="${CMAKE_CURRENT_SOURCE_DIR}/src/linux/launcher"
    STT_FAKE_STUTTOMETER="${_launcher_fakes}/stuttometer"
    STT_FAKE_STARTER="${_launcher_fakes}/starter"
    STT_REAL_STUTTOMETER="$<TARGET_FILE:stuttometer>"
    STT_LAUNCHER="$<TARGET_FILE:stuttometer-launcher>"
  )
  set_target_properties(${_stutto_test} PROPERTIES AUTOMOC ON)
  add_dependencies(${_stutto_test} launcher_fake_stuttometer launcher_fake_starter stuttometer stuttometer-launcher)
  stuttometer_apply_warnings(${_stutto_test})
  add_test(NAME ${_stutto_test} COMMAND ${_stutto_test})
  set_tests_properties(${_stutto_test} PROPERTIES LABELS launcher TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# End to end in the VM: the same window, the real stuttometer as root for a moment, a fake game.
# Same rules as the other live captures in StuttometerLinuxCaptureTests.cmake.
add_executable(e2e_launcher tests/linux/vm/launcher/e2e_launcher.cpp tests/linux/vm/launcher/e2e_window.hpp)
target_link_libraries(e2e_launcher PRIVATE stuttometer_launcher Qt6::Test)
set_target_properties(e2e_launcher PROPERTIES AUTOMOC ON)
add_dependencies(e2e_launcher stuttometer stuttometer-launcher)
stuttometer_apply_warnings(e2e_launcher)
get_target_property(_qmake Qt6::qmake IMPORTED_LOCATION)
execute_process(COMMAND ${_qmake} -query QT_INSTALL_PLUGINS OUTPUT_VARIABLE _qt_plugins OUTPUT_STRIP_TRAILING_WHITESPACE)
set(STT_QT_PLUGINS "${_qt_plugins}" CACHE PATH "Plugins of Qt, for the VM" FORCE)
add_test(NAME vm_launcher COMMAND
  ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux/vm/capture/run_capture_test.sh ${CMAKE_CURRENT_BINARY_DIR} launcher)
set_tests_properties(vm_launcher PROPERTIES LABELS vm TIMEOUT 420 PROCESSORS 8 SKIP_RETURN_CODE 77)
