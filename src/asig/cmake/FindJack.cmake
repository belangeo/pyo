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

# Discover libjack without adding it to core-only consumers.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(PC_JACK QUIET jack)
endif()
find_path(Jack_INCLUDE_DIR NAMES jack/jack.h HINTS ${PC_JACK_INCLUDE_DIRS})
find_library(Jack_LIBRARY NAMES jack libjack HINTS ${PC_JACK_LIBRARY_DIRS})
set(Jack_VERSION "${PC_JACK_VERSION}")
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Jack REQUIRED_VARS Jack_LIBRARY Jack_INCLUDE_DIR VERSION_VAR Jack_VERSION)
if(Jack_FOUND AND NOT TARGET Jack::Jack)
    add_library(Jack::Jack UNKNOWN IMPORTED)
    set_target_properties(Jack::Jack PROPERTIES
        IMPORTED_LOCATION "${Jack_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${Jack_INCLUDE_DIR}"
        INTERFACE_COMPILE_OPTIONS "${PC_JACK_CFLAGS_OTHER}")
endif()
mark_as_advanced(Jack_INCLUDE_DIR Jack_LIBRARY)
