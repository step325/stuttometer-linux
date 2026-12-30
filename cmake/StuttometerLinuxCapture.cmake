# Linux capture backend: BPF objects, their skeletons, the stuttometer executable and the
# driver probe helper.

# The release builds the launcher apart from the rest, with another toolchain and without the BPF tools.
option(STUTTO_LAUNCHER_ONLY "Leave out the capture programs and what needs them" OFF)
if(STUTTO_LAUNCHER_ONLY)
  add_custom_target(stuttometer)  # empty: other targets name it as a dependency
  return()
endif()

find_program(STUTTO_CLANG clang REQUIRED)
find_program(STUTTO_BPFTOOL bpftool REQUIRED PATHS /usr/sbin /sbin)
find_program(STUTTO_LLVM_STRIP llvm-strip REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(STUTTO_LIBBPF REQUIRED IMPORTED_TARGET libbpf>=1.3)
set(STUTTO_VMLINUX_BTF /sys/kernel/btf/vmlinux CACHE FILEPATH "Kernel BTF used to generate vmlinux.h")

set(_bpf_src ${CMAKE_CURRENT_SOURCE_DIR}/bpf)
set(_bpf_out ${CMAKE_CURRENT_BINARY_DIR}/bpf)
file(MAKE_DIRECTORY ${_bpf_out})

add_custom_command(
  OUTPUT ${_bpf_out}/vmlinux.h
  COMMAND ${STUTTO_BPFTOOL} btf dump file ${STUTTO_VMLINUX_BTF} format c > ${_bpf_out}/vmlinux.h
  COMMENT "Generating vmlinux.h from ${STUTTO_VMLINUX_BTF}"
  VERBATIM
)

set(_bpf_flags
  -g -O2 -Wall -Wextra -Werror -Wno-missing-declarations -Wno-unused-parameter
  -target bpf -mcpu=v3 -D__TARGET_ARCH_x86 -I${_bpf_out} -I${_bpf_src}
)
foreach(_dir ${STUTTO_LIBBPF_INCLUDE_DIRS})  # libbpf outside /usr/include
  list(APPEND _bpf_flags -I${_dir})
endforeach()
set(_skeletons)
foreach(_name frames process audio sched irq block memory present)
  # The unstripped object is temporary; BTF and relocations stay after llvm-strip -g.
  add_custom_command(
    OUTPUT ${_bpf_out}/${_name}.bpf.o ${_bpf_out}/${_name}.skel.h
    COMMAND ${STUTTO_CLANG} ${_bpf_flags} -c ${_bpf_src}/${_name}.bpf.c -o ${_bpf_out}/${_name}.bpf.o
    COMMAND ${STUTTO_LLVM_STRIP} -g ${_bpf_out}/${_name}.bpf.o
    COMMAND ${STUTTO_BPFTOOL} gen skeleton ${_bpf_out}/${_name}.bpf.o name stt_${_name} > ${_bpf_out}/${_name}.skel.h
    DEPENDS
      ${_bpf_out}/vmlinux.h ${_bpf_src}/${_name}.bpf.c
      ${_bpf_src}/stt_abi.h ${_bpf_src}/stt_common.bpf.h ${_bpf_src}/stt_calls.bpf.h
      ${_bpf_src}/stt_owner.bpf.h
    COMMENT "Building BPF object ${_name}"
    VERBATIM
  )
  list(APPEND _skeletons ${_bpf_out}/${_name}.skel.h)
endforeach()
add_custom_target(stuttometer_bpf DEPENDS ${_skeletons})

add_library(stuttometer_capture STATIC
  src/linux/privileges.cpp
  src/linux/privilege_drop.cpp
  src/linux/self_check.cpp
  src/linux/terminal_filter.cpp
  src/linux/capture/bpf_programs.cpp
  src/linux/capture/bpf_tables.cpp
  src/linux/capture/event_filter.cpp
  src/linux/capture/capture_session.cpp
  src/linux/capture/elf_symbols.cpp
  src/linux/capture/present_translator.cpp
  src/linux/capture/process_maps.cpp
  src/linux/capture/ring_consumer.cpp
  src/linux/capture/sampler.cpp
  src/linux/capture/session_state.cpp
  src/linux/capture/supervisor.cpp
  src/linux/capture/supervisor_notices.cpp
  src/linux/capture/system_translator.cpp
  src/linux/capture/target_binder.cpp
  src/linux/capture/vk_offsets.cpp
  src/linux/capture/vk_probe_process.cpp
  src/linux/mangohud/log_finder.cpp
  src/linux/mangohud/log_parser.cpp
  src/linux/mangohud/log_reader.cpp
)
add_dependencies(stuttometer_capture stuttometer_bpf)
target_include_directories(stuttometer_capture PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${_bpf_src})
# Generated headers: SYSTEM, their warnings are not ours.
target_include_directories(stuttometer_capture SYSTEM PRIVATE ${_bpf_out})
target_link_libraries(stuttometer_capture PUBLIC stuttometer_core PkgConfig::STUTTO_LIBBPF)
target_compile_features(stuttometer_capture PUBLIC cxx_std_20)
stuttometer_apply_warnings(stuttometer_capture)
# The shared set_associative_cache.hpp clears trivially copyable values with memset.
target_compile_options(stuttometer_capture PRIVATE -Wno-class-memaccess)

add_executable(stuttometer src/main.cpp)
target_include_directories(stuttometer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(stuttometer PRIVATE stuttometer_capture CLI11::CLI11)
stuttometer_apply_warnings(stuttometer)

enable_language(C)
add_executable(stuttometer-vkprobe src/linux/vkprobe/main.c)
target_include_directories(stuttometer-vkprobe PRIVATE ${_bpf_src})
target_compile_definitions(stuttometer-vkprobe PRIVATE _GNU_SOURCE)
set_target_properties(stuttometer-vkprobe PROPERTIES C_STANDARD 17 C_EXTENSIONS OFF)
target_link_libraries(stuttometer-vkprobe PRIVATE ${CMAKE_DL_LIBS})
stuttometer_apply_warnings(stuttometer-vkprobe)
add_dependencies(stuttometer stuttometer-vkprobe)
