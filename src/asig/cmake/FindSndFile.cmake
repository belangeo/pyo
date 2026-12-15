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

# Prefer the library's own package, then pkg-config hints and normal file searches.
find_package(SndFile CONFIG QUIET)
if(TARGET SndFile::sndfile)
    if(NOT TARGET SndFile::SndFile)
        add_library(SndFile::SndFile INTERFACE IMPORTED)
        set_property(TARGET SndFile::SndFile PROPERTY INTERFACE_LINK_LIBRARIES SndFile::sndfile)
    endif()
    set(SndFile_FOUND TRUE)
    return()
endif()
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(PC_SNDFILE QUIET sndfile)
endif()
find_path(SndFile_INCLUDE_DIR NAMES sndfile.h HINTS ${PC_SNDFILE_INCLUDE_DIRS})
find_library(SndFile_LIBRARY NAMES sndfile libsndfile HINTS ${PC_SNDFILE_LIBRARY_DIRS})
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(SndFile REQUIRED_VARS SndFile_INCLUDE_DIR SndFile_LIBRARY)
if(SndFile_FOUND AND NOT TARGET SndFile::SndFile)
    add_library(SndFile::SndFile UNKNOWN IMPORTED)
    set(_sndfile_dependencies)
    if(SndFile_LIBRARY MATCHES "\\.a$" AND NOT SndFile_LIBRARY MATCHES "\\.dll\\.a$")
        set(_sndfile_dependency_names ${PC_SNDFILE_STATIC_LIBRARIES})
        set(_sndfile_link_options ${PC_SNDFILE_STATIC_LDFLAGS_OTHER})
    else()
        set(_sndfile_dependency_names ${PC_SNDFILE_LIBRARIES})
        set(_sndfile_link_options ${PC_SNDFILE_LDFLAGS_OTHER})
    endif()
    foreach(_library IN LISTS _sndfile_dependency_names)
        if(NOT _library STREQUAL "sndfile")
            list(APPEND _sndfile_dependencies "${_library}")
        endif()
    endforeach()
    set_target_properties(SndFile::SndFile PROPERTIES
        IMPORTED_LOCATION "${SndFile_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${SndFile_INCLUDE_DIR}"
        INTERFACE_LINK_DIRECTORIES "${PC_SNDFILE_STATIC_LIBRARY_DIRS}"
        INTERFACE_LINK_OPTIONS "${_sndfile_link_options}"
        INTERFACE_LINK_LIBRARIES "${_sndfile_dependencies}")
endif()
# A development installation is usable only if its public API can actually link.
if(SndFile_FOUND)
    include(CheckCSourceCompiles)
    set(_sndfile_required_libraries "${CMAKE_REQUIRED_LIBRARIES}")
    set(_sndfile_required_quiet "${CMAKE_REQUIRED_QUIET}")
    set(CMAKE_REQUIRED_LIBRARIES SndFile::SndFile)
    set(CMAKE_REQUIRED_QUIET TRUE)
    unset(SndFile_LINKS CACHE)
    check_c_source_compiles("#include <sndfile.h>\nint main(void)\n{\n    return sf_version_string() == 0;\n}\n" SndFile_LINKS)
    set(CMAKE_REQUIRED_LIBRARIES "${_sndfile_required_libraries}")
    set(CMAKE_REQUIRED_QUIET "${_sndfile_required_quiet}")
    if(NOT SndFile_LINKS)
        set(SndFile_FOUND FALSE)
    endif()
endif()
mark_as_advanced(SndFile_INCLUDE_DIR SndFile_LIBRARY)
