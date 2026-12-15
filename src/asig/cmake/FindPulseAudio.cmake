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

# Discover libpulse with pkg-config or a supplied installation prefix.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(PC_PULSEAUDIO QUIET libpulse)
endif()
find_path(PulseAudio_INCLUDE_DIR NAMES pulse/pulseaudio.h HINTS ${PC_PULSEAUDIO_INCLUDE_DIRS})
find_library(PulseAudio_LIBRARY NAMES pulse libpulse HINTS ${PC_PULSEAUDIO_LIBRARY_DIRS})
set(PulseAudio_VERSION "${PC_PULSEAUDIO_VERSION}")
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(PulseAudio
    REQUIRED_VARS PulseAudio_LIBRARY PulseAudio_INCLUDE_DIR VERSION_VAR PulseAudio_VERSION)
if(PulseAudio_FOUND AND NOT TARGET PulseAudio::PulseAudio)
    add_library(PulseAudio::PulseAudio UNKNOWN IMPORTED)
    set_target_properties(PulseAudio::PulseAudio PROPERTIES
        IMPORTED_LOCATION "${PulseAudio_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${PulseAudio_INCLUDE_DIR}"
        INTERFACE_COMPILE_OPTIONS "${PC_PULSEAUDIO_CFLAGS_OTHER}")
endif()
mark_as_advanced(PulseAudio_INCLUDE_DIR PulseAudio_LIBRARY)
