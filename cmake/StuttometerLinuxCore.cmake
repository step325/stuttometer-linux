# Linux flavour of stuttometer_core: drops the ETW translation units and adds the
# platform implementations.

get_target_property(_stutto_core_sources stuttometer_core SOURCES)
list(FILTER _stutto_core_sources EXCLUDE REGEX "src/etw_")
set_target_properties(stuttometer_core PROPERTIES SOURCES "${_stutto_core_sources}")

target_sources(stuttometer_core PRIVATE
  src/linux/platform_linux.cpp
  src/linux/encoding_linux.cpp
  src/linux/proc_scan_linux.cpp
  src/linux/process_ranker_linux.cpp
  src/linux/process_names_linux.cpp
  src/linux/process_watcher_linux.cpp
  src/linux/driver_symbols_linux.cpp
  src/linux/display_linux.cpp
  src/linux/redaction_linux.cpp
  src/linux/redaction_paths_linux.cpp
  src/linux/anticheat/signatures.cpp
  src/linux/anticheat/game_location.cpp
  src/linux/anticheat/process_facts.cpp
  src/linux/anticheat/inspection.cpp
)

find_package(Threads REQUIRED)
target_link_libraries(stuttometer_core
  PUBLIC
    nlohmann_json::nlohmann_json
    Threads::Threads
  PRIVATE
    CLI11::CLI11
)

# libdrm is optional: without it the refresh rate query reports failure (60 Hz default).
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(STUTTO_LIBDRM IMPORTED_TARGET libdrm)
endif()
if(STUTTO_LIBDRM_FOUND)
  target_link_libraries(stuttometer_core PRIVATE PkgConfig::STUTTO_LIBDRM)
  target_compile_definitions(stuttometer_core PRIVATE STUTTO_HAVE_LIBDRM)
else()
  message(WARNING "libdrm not found: display refresh rate detection is disabled.")
endif()
