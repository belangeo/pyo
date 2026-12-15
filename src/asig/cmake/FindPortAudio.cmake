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

# Discover PortAudio headers and library using pkg-config or a supplied prefix.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(PC_PortAudio QUIET portaudio-2.0)
endif()
find_path(PortAudio_INCLUDE_DIR NAMES portaudio.h HINTS ${PC_PortAudio_INCLUDE_DIRS})
find_library(PortAudio_LIBRARY NAMES portaudio libportaudio HINTS ${PC_PortAudio_LIBRARY_DIRS})
set(PortAudio_VERSION "${PC_PortAudio_VERSION}")
# Preserve private SDK dependencies when pkg-config describes static vendor libraries.
set(PortAudio_EXTRA_LIBRARIES "" CACHE STRING "Extra dependencies for manually located static PortAudio")
set(_PortAudio_dependencies ${PortAudio_EXTRA_LIBRARIES})
foreach(_library IN LISTS PC_PortAudio_STATIC_LIBRARIES)
    if(NOT _library STREQUAL "portaudio" AND NOT _library STREQUAL "libportaudio")
        list(APPEND _PortAudio_dependencies "${_library}")
    endif()
endforeach()
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(PortAudio
    REQUIRED_VARS PortAudio_LIBRARY PortAudio_INCLUDE_DIR VERSION_VAR PortAudio_VERSION)
if(PortAudio_FOUND AND NOT TARGET PortAudio::PortAudio)
    add_library(PortAudio::PortAudio UNKNOWN IMPORTED)
    set_target_properties(PortAudio::PortAudio PROPERTIES
        IMPORTED_LOCATION "${PortAudio_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${PortAudio_INCLUDE_DIR}"
        INTERFACE_COMPILE_OPTIONS "${PC_PortAudio_CFLAGS_OTHER}"
        INTERFACE_LINK_OPTIONS "${PC_PortAudio_STATIC_LDFLAGS_OTHER}"
        INTERFACE_LINK_LIBRARIES "${_PortAudio_dependencies}")
endif()
mark_as_advanced(PortAudio_INCLUDE_DIR PortAudio_LIBRARY)
