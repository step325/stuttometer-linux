# Adds the number of the release of this fork to the version of the original: 0.16.2-linux.1.
# packaging/linux/RELEASE_NUMBER is its only place; release.sh writes it, version.sh reads it.

set(_release_number_file ${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/RELEASE_NUMBER)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_release_number_file})
file(STRINGS ${_release_number_file} _release_number)
if(NOT _release_number MATCHES "^(0|[1-9][0-9]*)$")
  message(FATAL_ERROR "${_release_number_file} must hold one number, not '${_release_number}'.")
endif()
add_compile_definitions("STUTTOMETER_VERSION_SUFFIX=\"-linux.${_release_number}\"")
