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

# Discover liblo development files with or without pkg-config.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(PC_LIBLO QUIET liblo)
endif()
find_path(Liblo_INCLUDE_DIR NAMES lo/lo.h HINTS ${PC_LIBLO_INCLUDE_DIRS})
find_library(Liblo_LIBRARY NAMES lo liblo HINTS ${PC_LIBLO_LIBRARY_DIRS})
set(Liblo_VERSION "${PC_LIBLO_VERSION}")
set(Liblo_EXTRA_LIBRARIES "" CACHE STRING "Extra dependencies for a manually located static liblo")
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Liblo
    REQUIRED_VARS Liblo_LIBRARY Liblo_INCLUDE_DIR
    VERSION_VAR Liblo_VERSION)
if(Liblo_FOUND AND NOT TARGET Liblo::Liblo)
    add_library(Liblo::Liblo UNKNOWN IMPORTED)
    set_target_properties(Liblo::Liblo PROPERTIES
        IMPORTED_LOCATION "${Liblo_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${Liblo_INCLUDE_DIR}"
        INTERFACE_COMPILE_OPTIONS "${PC_LIBLO_CFLAGS_OTHER}"
        INTERFACE_LINK_OPTIONS "${PC_LIBLO_STATIC_LDFLAGS_OTHER}"
        INTERFACE_LINK_DIRECTORIES "${PC_LIBLO_STATIC_LIBRARY_DIRS}")
    # pkg-config's static metadata includes private dependencies for static liblo builds.
    set(_liblo_dependencies ${Liblo_EXTRA_LIBRARIES})
    foreach(_library IN LISTS PC_LIBLO_STATIC_LIBRARIES)
        if(NOT _library STREQUAL "lo" AND NOT _library STREQUAL "liblo")
            list(APPEND _liblo_dependencies "${_library}")
        endif()
    endforeach()
    if(WIN32)
        list(APPEND _liblo_dependencies ws2_32)
    endif()
    set_property(TARGET Liblo::Liblo PROPERTY INTERFACE_LINK_LIBRARIES "${_liblo_dependencies}")
endif()
mark_as_advanced(Liblo_INCLUDE_DIR Liblo_LIBRARY Liblo_EXTRA_LIBRARIES)
