# Fuzzing of everything that reads outside data on Linux (tests/linux/fuzz).
#
# Always: one replay test per harness, which runs the stored regressions and seeds.
# With STUTTO_FUZZ (clang only): the libFuzzer programs, target "stuttometer_fuzzers".
# tests/linux/fuzz/run_fuzz.sh configures, builds and runs them.

if(NOT TARGET stuttometer_capture)  # STUTTO_LAUNCHER_ONLY
  return()
endif()

option(STUTTO_FUZZ "Build the libFuzzer harnesses (requires clang)" OFF)

set(_fuzz_src ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux/fuzz)
set(_fuzz_seeds ${CMAKE_CURRENT_BINARY_DIR}/fuzz/seeds)
set(_fuzz_harnesses elf maps vkprobe events text names config_gui config_cli redaction mangohud anticheat)

# ------------------------------------------------------------------------------
# Seeds that are built rather than stored
# ------------------------------------------------------------------------------
foreach(_bits 64 32)
  add_custom_command(
    OUTPUT ${_fuzz_seeds}/elf/library${_bits}.so
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_fuzz_seeds}/elf
    COMMAND ${STUTTO_CLANG} -m${_bits} -Os -fPIC -shared -nostdlib -Wl,-soname,libvulkan.so.1 -Wl,--build-id=none
            -Wl,-z,max-page-size=4096 -Wl,-z,noseparate-code
            -o ${_fuzz_seeds}/elf/library${_bits}.so ${_fuzz_src}/seed_library.c
    DEPENDS ${_fuzz_src}/seed_library.c
    COMMENT "Building the ${_bits}-bit ELF seed"
    VERBATIM
  )
endforeach()

add_executable(make_event_seeds ${_fuzz_src}/make_event_seeds.cpp)
target_include_directories(make_event_seeds PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/bpf)
target_compile_features(make_event_seeds PRIVATE cxx_std_20)
stuttometer_apply_warnings(make_event_seeds)
add_custom_command(
  OUTPUT ${_fuzz_seeds}/events/frames ${_fuzz_seeds}/events/kinds
  COMMAND make_event_seeds ${_fuzz_seeds}/events
  COMMENT "Writing the event seeds"
  VERBATIM
)
add_custom_target(stuttometer_fuzz_seeds DEPENDS
  ${_fuzz_seeds}/elf/library64.so ${_fuzz_seeds}/elf/library32.so ${_fuzz_seeds}/events/frames)

# ------------------------------------------------------------------------------
# Replay tests, part of the normal suite
# ------------------------------------------------------------------------------
foreach(_name ${_fuzz_harnesses})
  set(_replay fuzz_replay_${_name})
  add_executable(${_replay} ${_fuzz_src}/replay_main.cpp ${_fuzz_src}/fuzz_${_name}.cpp)
  target_link_libraries(${_replay} PRIVATE stuttometer_capture)
  stuttometer_apply_warnings(${_replay})
  target_compile_options(${_replay} PRIVATE -Wno-class-memaccess)
  add_dependencies(${_replay} stuttometer_fuzz_seeds)
  add_test(NAME ${_replay} COMMAND ${_replay}
    ${_fuzz_src}/regressions/${_name} ${_fuzz_src}/corpus/${_name} ${_fuzz_seeds}/${_name})
  set_tests_properties(${_replay} PROPERTIES TIMEOUT 120 LABELS fuzz_replay)
endforeach()

if(NOT STUTTO_FUZZ)
  return()
endif()

# ------------------------------------------------------------------------------
# libFuzzer programs
# ------------------------------------------------------------------------------
if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  message(FATAL_ERROR "STUTTO_FUZZ needs clang: configure with -DCMAKE_CXX_COMPILER=clang++.")
endif()

# The code under test is compiled again with coverage. Assertions stay on: a failed one is a
# finding. Fortified libc calls would bypass the sanitizers.
set(_fuzz_flags -g -O1 -fno-omit-frame-pointer -UNDEBUG -U_FORTIFY_SOURCE -D_GLIBCXX_ASSERTIONS
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all)
get_target_property(_fuzz_core_sources stuttometer_core SOURCES)
add_library(stuttometer_fuzz_code STATIC EXCLUDE_FROM_ALL
  ${_fuzz_core_sources}
  src/linux/terminal_filter.cpp
  src/linux/mangohud/log_parser.cpp
  src/linux/mangohud/log_reader.cpp
  src/linux/capture/elf_symbols.cpp
  src/linux/capture/present_translator.cpp
  src/linux/capture/process_maps.cpp
  src/linux/capture/system_translator.cpp
  src/linux/capture/vk_offsets.cpp
)
target_include_directories(stuttometer_fuzz_code PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/bpf)
target_compile_features(stuttometer_fuzz_code PUBLIC cxx_std_20)
target_compile_options(stuttometer_fuzz_code PRIVATE ${_fuzz_flags} -fsanitize=fuzzer-no-link
  -fsanitize-coverage-ignorelist=${_fuzz_src}/coverage_ignore.txt)
target_link_libraries(stuttometer_fuzz_code PUBLIC nlohmann_json::nlohmann_json Threads::Threads PRIVATE CLI11::CLI11)
target_link_options(stuttometer_fuzz_code PUBLIC -fsanitize=address,undefined)

add_custom_target(stuttometer_fuzzers DEPENDS stuttometer_fuzz_seeds)
foreach(_name ${_fuzz_harnesses})
  add_executable(fuzz_${_name} EXCLUDE_FROM_ALL ${_fuzz_src}/fuzz_${_name}.cpp)
  target_link_libraries(fuzz_${_name} PRIVATE stuttometer_fuzz_code)
  target_compile_options(fuzz_${_name} PRIVATE ${_fuzz_flags} -fsanitize=fuzzer)
  target_link_options(fuzz_${_name} PRIVATE -fsanitize=fuzzer)
  stuttometer_apply_warnings(fuzz_${_name})
  add_dependencies(stuttometer_fuzzers fuzz_${_name})
endforeach()
