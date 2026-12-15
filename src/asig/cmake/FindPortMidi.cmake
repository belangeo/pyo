# SPDX-License-Identifier: ISC
#
# Copyright (c) 2026 Olivier Belanger
#
# Permission to use, copy, modify, and/or distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

# Discover PortMidi headers and library using pkg-config or a supplied prefix.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(PC_PortMidi QUIET portmidi)
endif()
find_path(PortMidi_INCLUDE_DIR NAMES portmidi.h HINTS ${PC_PortMidi_INCLUDE_DIRS})
find_library(PortMidi_LIBRARY NAMES portmidi libportmidi HINTS ${PC_PortMidi_LIBRARY_DIRS})
set(PortMidi_VERSION "${PC_PortMidi_VERSION}")
find_path(PortMidi_PORTTIME_INCLUDE_DIR NAMES porttime.h HINTS ${PortMidi_INCLUDE_DIR} ${PC_PortMidi_INCLUDE_DIRS})
find_library(PortMidi_PORTTIME_LIBRARY NAMES porttime HINTS ${PC_PortMidi_LIBRARY_DIRS})
# Preserve private SDK dependencies when pkg-config describes static vendor libraries.
set(PortMidi_EXTRA_LIBRARIES "" CACHE STRING "Extra dependencies for manually located static PortMidi")
set(_PortMidi_dependencies ${PortMidi_EXTRA_LIBRARIES})
foreach(_library IN LISTS PC_PortMidi_STATIC_LIBRARIES)
    if(NOT _library STREQUAL "portmidi" AND NOT _library STREQUAL "libportmidi")
        list(APPEND _PortMidi_dependencies "${_library}")
    endif()
endforeach()
# Verify PortTime symbols whether supplied by PortMidi itself or a separate library.
include(CheckCSourceCompiles)
if(PortMidi_LIBRARY AND PortMidi_INCLUDE_DIR AND PortMidi_PORTTIME_INCLUDE_DIR)
    set(_portmidi_required_includes "${CMAKE_REQUIRED_INCLUDES}")
    set(_portmidi_required_libraries "${CMAKE_REQUIRED_LIBRARIES}")
    set(CMAKE_REQUIRED_INCLUDES ${PortMidi_INCLUDE_DIR} ${PortMidi_PORTTIME_INCLUDE_DIR})
    set(CMAKE_REQUIRED_LIBRARIES ${PortMidi_LIBRARY} ${_PortMidi_dependencies})
    if(PortMidi_PORTTIME_LIBRARY)
        list(APPEND CMAKE_REQUIRED_LIBRARIES "${PortMidi_PORTTIME_LIBRARY}")
    endif()
    check_c_source_compiles("#include <portmidi.h>
#include <porttime.h>
int main(void) { return Pm_Initialize() + Pt_Start(1, 0, 0); }" PortMidi_LINKS)
    set(CMAKE_REQUIRED_INCLUDES "${_portmidi_required_includes}")
    set(CMAKE_REQUIRED_LIBRARIES "${_portmidi_required_libraries}")
endif()
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(PortMidi
    REQUIRED_VARS PortMidi_LIBRARY PortMidi_INCLUDE_DIR PortMidi_PORTTIME_INCLUDE_DIR PortMidi_LINKS VERSION_VAR PortMidi_VERSION)
if(PortMidi_FOUND AND NOT TARGET PortMidi::PortMidi)
    add_library(PortMidi::PortMidi UNKNOWN IMPORTED)
    set_target_properties(PortMidi::PortMidi PROPERTIES
        IMPORTED_LOCATION "${PortMidi_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${PortMidi_INCLUDE_DIR};${PortMidi_PORTTIME_INCLUDE_DIR}"
        INTERFACE_COMPILE_OPTIONS "${PC_PortMidi_CFLAGS_OTHER}"
        INTERFACE_LINK_OPTIONS "${PC_PortMidi_STATIC_LDFLAGS_OTHER}"
        INTERFACE_LINK_LIBRARIES "${_PortMidi_dependencies}")
    if(PortMidi_PORTTIME_LIBRARY)
        set_property(TARGET PortMidi::PortMidi APPEND PROPERTY INTERFACE_LINK_LIBRARIES "${PortMidi_PORTTIME_LIBRARY}")
    endif()
endif()
mark_as_advanced(PortMidi_INCLUDE_DIR PortMidi_LIBRARY)
