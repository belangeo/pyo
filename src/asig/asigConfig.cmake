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

include("${CMAKE_CURRENT_LIST_DIR}/asigTargets.cmake")

# Core consumers do not discover or link liblo. Request COMPONENTS OSC for OSC targets.
set(asig_OSC_FOUND FALSE)
if("OSC" IN_LIST asig_FIND_COMPONENTS AND @ASIG_HAS_OSC@)
    set(_asig_module_path "${CMAKE_MODULE_PATH}")
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")
    find_package(Liblo QUIET)
    set(CMAKE_MODULE_PATH "${_asig_module_path}")
    if(Liblo_FOUND)
        include("${CMAKE_CURRENT_LIST_DIR}/asigOscTargets.cmake")
        set(asig_OSC_FOUND TRUE)
    endif()
endif()
set(asig_SOUNDFILE_FOUND FALSE)
if("SOUNDFILE" IN_LIST asig_FIND_COMPONENTS)
    if(@ASIG_HAS_SNDFILE@)
        set(_asig_module_path "${CMAKE_MODULE_PATH}")
        list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")
        find_package(SndFile QUIET)
        set(CMAKE_MODULE_PATH "${_asig_module_path}")
    endif()
    if(NOT @ASIG_HAS_SNDFILE@ OR SndFile_FOUND)
        include("${CMAKE_CURRENT_LIST_DIR}/asigSoundfileTargets.cmake")
        set(asig_SOUNDFILE_FOUND TRUE)
    endif()
endif()
# Device dependencies are discovered only when the JACK component is requested.
set(asig_JACK_FOUND FALSE)
if("JACK" IN_LIST asig_FIND_COMPONENTS AND @ASIG_HAS_JACK@)
    set(_asig_module_path "${CMAKE_MODULE_PATH}")
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")
    find_package(Jack QUIET)
    set(CMAKE_MODULE_PATH "${_asig_module_path}")
    if(Jack_FOUND)
        include("${CMAKE_CURRENT_LIST_DIR}/asigJackTargets.cmake")
        set(asig_JACK_FOUND TRUE)
    endif()
endif()
# PulseAudio is discovered only by consumers requesting that optional component.
set(asig_PULSEAUDIO_FOUND FALSE)
if("PULSEAUDIO" IN_LIST asig_FIND_COMPONENTS AND @ASIG_HAS_PULSEAUDIO@)
    set(_asig_module_path "${CMAKE_MODULE_PATH}")
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")
    find_package(PulseAudio QUIET)
    set(CMAKE_MODULE_PATH "${_asig_module_path}")
    if(PulseAudio_FOUND)
        include("${CMAKE_CURRENT_LIST_DIR}/asigPulseAudioTargets.cmake")
        set(asig_PULSEAUDIO_FOUND TRUE)
    endif()
endif()
# Native WASAPI needs only the Windows SDK, without third-party dependency discovery.
set(asig_ASIO_FOUND FALSE)
if("ASIO" IN_LIST asig_FIND_COMPONENTS AND @ASIG_HAS_ASIO@ AND WIN32)
    include("${CMAKE_CURRENT_LIST_DIR}/asigAsioTargets.cmake")
    set(asig_ASIO_FOUND TRUE)
endif()
set(asig_WASAPI_FOUND FALSE)
if("WASAPI" IN_LIST asig_FIND_COMPONENTS AND @ASIG_HAS_WASAPI@ AND WIN32)
    include("${CMAKE_CURRENT_LIST_DIR}/asigWasapiTargets.cmake")
    set(asig_WASAPI_FOUND TRUE)
endif()
# Portable device dependencies are discovered only for explicitly requested components.
foreach(_device IN ITEMS PORTAUDIO PORTMIDI)
    set(asig_${_device}_FOUND FALSE)
    if(_device STREQUAL "PORTAUDIO")
        set(_package PortAudio)
        set(_available @ASIG_HAS_PORTAUDIO@)
    else()
        set(_package PortMidi)
        set(_available @ASIG_HAS_PORTMIDI@)
    endif()
    if("${_device}" IN_LIST asig_FIND_COMPONENTS AND _available)
        set(_asig_module_path "${CMAKE_MODULE_PATH}")
        list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")
        find_package(${_package} QUIET)
        find_package(Threads QUIET)
        set(CMAKE_MODULE_PATH "${_asig_module_path}")
        if(${_package}_FOUND AND Threads_FOUND)
            include("${CMAKE_CURRENT_LIST_DIR}/asig${_package}Targets.cmake")
            set(asig_${_device}_FOUND TRUE)
        endif()
    endif()
endforeach()
foreach(_component IN LISTS asig_FIND_COMPONENTS)
    if(NOT asig_${_component}_FOUND AND asig_FIND_REQUIRED_${_component})
        set(asig_FOUND FALSE)
        set(asig_NOT_FOUND_MESSAGE "Requested asig component ${_component} is unavailable or its dependency is missing.")
    endif()
endforeach()
