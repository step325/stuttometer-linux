# Linux-only compile/link hardening and sanitizer selection. Included before any
# target is defined so it also covers the capture targets.

include(CheckPIESupported)
check_pie_supported()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(STUTTO_SANITIZE "" CACHE STRING "Sanitizers to enable: empty, address,undefined or thread")
set_property(CACHE STUTTO_SANITIZE PROPERTY STRINGS "" "address,undefined" "thread")

# Without a build type there is no optimization, and with it no fortification.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

add_compile_options(-fstack-protector-strong -fstack-clash-protection -fcf-protection=full)
add_compile_definitions($<$<COMPILE_LANGUAGE:CXX>:_GLIBCXX_ASSERTIONS>)
add_link_options(-Wl,-z,relro,-z,now)

if(STUTTO_SANITIZE STREQUAL "address,undefined" OR STUTTO_SANITIZE STREQUAL "thread")
  # No _FORTIFY_SOURCE here, which some distributions set by default: its checked libc wrappers bypass
  # sanitizer interceptors, and take the place of the functions that the suppressions name.
  # -g: the suppressions name functions, and an inlined one is known from debug information only.
  add_compile_options(-g -U_FORTIFY_SOURCE -fsanitize=${STUTTO_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=all)
  add_link_options(-fsanitize=${STUTTO_SANITIZE})
elseif(STUTTO_SANITIZE STREQUAL "")
  # Fortification needs an optimizing build.
  add_compile_options(
    "$<$<NOT:$<CONFIG:Debug>>:-U_FORTIFY_SOURCE>"
    "$<$<NOT:$<CONFIG:Debug>>:-D_FORTIFY_SOURCE=3>"
  )
else()
  message(FATAL_ERROR "STUTTO_SANITIZE must be empty, 'address,undefined' or 'thread'.")
endif()
