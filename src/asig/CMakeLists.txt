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

cmake_minimum_required(VERSION 3.16)
project(asig VERSION 0.1.0 LANGUAGES C)
include(GNUInstallDirs)
include(CTest)
option(ASIG_USE_DOUBLE "Use double instead of float samples" OFF)
option(ASIG_SANITIZE "Enable address and undefined-behavior sanitizers" OFF)
option(ASIG_COVERAGE "Enable GCC/Clang coverage instrumentation" OFF)
option(ASIG_BUILD_EXAMPLES "Build standalone examples and benchmark" ON)
option(ASIG_WITH_OSC "Build OSC objects when liblo is available" ON)
set(ASIG_HAS_OSC OFF)
if(ASIG_WITH_OSC)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
    find_package(Liblo QUIET)
    if(Liblo_FOUND)
        set(ASIG_HAS_OSC ON)
    else()
        message(WARNING "OSC support disabled: liblo development files were not found.")
    endif()
endif()
option(ASIG_WITH_SNDFILE "Use libsndfile for extended soundfile formats when available" ON)
set(ASIG_HAS_SNDFILE OFF)
if(ASIG_WITH_SNDFILE)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
    find_package(SndFile QUIET)
    if(SndFile_FOUND)
        set(ASIG_HAS_SNDFILE ON)
    else()
        message(WARNING "libsndfile unavailable: using built-in WAV-only soundfile I/O.")
    endif()
endif()
message(STATUS "asig libsndfile: requested=${ASIG_WITH_SNDFILE}, available=${ASIG_HAS_SNDFILE}; WAV is always enabled")
option(ASIG_WITH_JACK "Build standalone JACK driver when libjack is available" ON)
option(ASIG_TEST_JACK "Run integration tests against an already running JACK server" OFF)
set(ASIG_HAS_JACK OFF)
if(ASIG_WITH_JACK)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
    find_package(Jack QUIET)
    if(Jack_FOUND)
        set(ASIG_HAS_JACK ON)
    else()
        message(WARNING "JACK support disabled: libjack development files were not found.")
    endif()
endif()
message(STATUS "asig JACK: requested=${ASIG_WITH_JACK}, available=${ASIG_HAS_JACK}")
option(ASIG_WITH_PULSEAUDIO "Build the PulseAudio driver when libpulse is available on Linux" ON)
option(ASIG_TEST_PULSEAUDIO "Run integration tests against a PulseAudio null sink" OFF)
set(ASIG_HAS_PULSEAUDIO OFF)
if(ASIG_WITH_PULSEAUDIO AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
    find_package(PulseAudio QUIET)
    if(PulseAudio_FOUND)
        set(ASIG_HAS_PULSEAUDIO ON)
    else()
        message(WARNING "PulseAudio support disabled: libpulse development files were not found.")
    endif()
endif()
message(STATUS "asig PulseAudio: requested=${ASIG_WITH_PULSEAUDIO}, available=${ASIG_HAS_PULSEAUDIO}")
# Portable device libraries are optional, independently of JACK/PulseAudio and the DSP core.
foreach(component IN ITEMS PORTAUDIO PORTMIDI)
    if(component STREQUAL "PORTAUDIO")
        set(package PortAudio)
    else()
        set(package PortMidi)
    endif()
    option(ASIG_WITH_${component} "Build the ${package} backend when development files are available" ON)
    set(ASIG_HAS_${component} OFF)
    if(ASIG_WITH_${component})
        list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
        find_package(${package} QUIET)
        if(${package}_FOUND)
            set(ASIG_HAS_${component} ON)
        else()
            message(WARNING "${package} support disabled: development files were not found.")
        endif()
    endif()
    message(STATUS "asig ${package}: requested=${ASIG_WITH_${component}}, available=${ASIG_HAS_${component}}")
endforeach()
# Probe extensions by linking, so ASIO-disabled PortAudio packages remain supported.
option(ASIG_REQUIRE_PORTAUDIO_ASIO "Fail unless PortAudio exports its ASIO extensions" OFF)
set(ASIG_PORTAUDIO_ASIO OFF)
if(WIN32 AND ASIG_HAS_PORTAUDIO)
    include(CheckCSourceCompiles)
    set(CMAKE_REQUIRED_LIBRARIES PortAudio::PortAudio)
    unset(ASIG_PORTAUDIO_ASIO_LINKS CACHE)
    check_c_source_compiles("#include <pa_asio.h>\nint main(void) { long a,b,c,d; const char *n; return PaAsio_GetAvailableBufferSizes(0,&a,&b,&c,&d) + PaAsio_GetInputChannelName(0,0,&n) + PaAsio_GetOutputChannelName(0,0,&n); }" ASIG_PORTAUDIO_ASIO_LINKS)
    unset(CMAKE_REQUIRED_LIBRARIES)
    set(ASIG_PORTAUDIO_ASIO ${ASIG_PORTAUDIO_ASIO_LINKS})
endif()
if(ASIG_REQUIRE_PORTAUDIO_ASIO AND NOT ASIG_PORTAUDIO_ASIO)
    message(FATAL_ERROR "An ASIO-enabled PortAudio build with pa_asio.h is required")
endif()
# Native ASIO uses only the external interface headers; never compile or install SDK sources.
option(ASIG_WITH_ASIO "Build the native Windows ASIO backend using an external SDK" OFF)
set(ASIO_SDK_ROOT "" CACHE PATH "External ASIO SDK root containing common/iasiodrv.h")
# Apply the Windows default to unset paths, including older empty cache entries.
if(WIN32 AND ASIO_SDK_ROOT STREQUAL "")
    set(ASIO_SDK_ROOT "C:/ASIOSDK" CACHE PATH "External ASIO SDK root containing common/iasiodrv.h" FORCE)
endif()
set(ASIG_HAS_ASIO OFF)
if(ASIG_WITH_ASIO)
    if(NOT WIN32)
        message(FATAL_ERROR "Native ASIO is available on Windows only")
    endif()
    find_path(ASIO_SDK_INCLUDE_DIR iasiodrv.h HINTS "${ASIO_SDK_ROOT}/common" REQUIRED)
    enable_language(CXX)
    set(ASIG_HAS_ASIO ON)
endif()
# Native Windows audio requires only Windows SDK libraries, independently of portable backends.
option(ASIG_WITH_WASAPI "Build the native Windows WASAPI shared/exclusive backend" ON)
option(ASIG_TEST_WASAPI "Run WASAPI integration tests on the default Windows playback endpoint" OFF)
set(ASIG_HAS_WASAPI OFF)
if(WIN32 AND ASIG_WITH_WASAPI)
    set(ASIG_HAS_WASAPI ON)
endif()
if(ASIG_TEST_WASAPI AND NOT ASIG_HAS_WASAPI)
    message(FATAL_ERROR "ASIG_TEST_WASAPI requires WASAPI on Windows")
endif()
configure_file(src/asig_config.h.in asig_config.h @ONLY)
configure_file(asigConfig.cmake asigConfig.cmake @ONLY)
message(STATUS "asig OSC: requested=${ASIG_WITH_OSC}, available=${ASIG_HAS_OSC}")
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)

foreach(kind IN ITEMS STATIC SHARED)
    string(TOLOWER "${kind}" suffix)
    set(target asig_${suffix})
    add_library(
        ${target}
        ${kind}
        src/allocator.c
        src/arithmetic.c
        src/object.c
        src/chorus.c
        src/random.c
        src/record.c
        src/select.c
        src/sig.c
        src/sig_to.c
        src/var_port.c
        src/change.c
        src/control_rec.c
        src/control_read.c
        src/notein_rec.c
        src/notein_read.c
        src/randi.c
        src/randh.c
        src/choice.c
        src/rand_int.c
        src/rand_dur.c
        src/xnoise.c
        src/xnoise_midi.c
        src/xnoise_dur.c
        src/urn.c
        src/logi_map.c
        src/granulator.c
        src/looper.c
        src/granule.c
        src/particle.c
        src/particle2.c
        src/freeverb.c
        src/harmonizer.c
        src/hilbert.c
        src/panner.c
        src/pattern.c
        src/score.c
        src/call_after.c
        src/call_always.c
        src/pan.c
        src/s_panner.c
        src/s_pan.c
        src/switcher.c
        src/switch.c
        src/voice_manager.c
        src/mixer.c
        src/mixer_voice.c
        src/selector.c
        src/input.c
        src/lfo.c
        src/osc_bank.c
        src/noise.c
        src/pink_noise.c
        src/brown_noise.c
        src/input_buffer.c
        src/binaural.c
        src/vbap.c
        src/binaural_panner.c
        src/hrtf.c
        src/hrtf_data.c
        src/biquad.c
        src/biquadx.c
        src/biquada.c
        src/eq.c
        src/port.c
        src/tone.c
        src/atone.c
        src/dc_block.c
        src/allpass.c
        src/allpass2.c
        src/phaser.c
        src/vocoder.c
        src/svf.c
        src/svf2.c
        src/average.c
        src/reson.c
        src/resonx.c
        src/but_lp.c
        src/but_hp.c
        src/but_bp.c
        src/but_br.c
        src/complex_res.c
        src/moog_lp.c
        src/sine.c
        src/fast_sine.c
        src/sine_loop.c
        src/table_osc.c
        src/osc_loop.c
        src/osc_trig.c
        src/phasor.c
        src/pointer.c
        src/pointer2.c
        src/table_index.c
        src/lookup.c
        src/pulsar.c
        src/fm.c
        src/cross_fm.c
        src/blit.c
        src/rossler.c
        src/rossler_alt.c
        src/lorenz.c
        src/lorenz_alt.c
        src/chen_lee.c
        src/chen_lee_alt.c
        src/sum_osc.c
        src/super_saw.c
        src/rc_osc.c
        src/table_scale.c
        src/table_fill.c
        src/table_scan.c
        src/oscillator_table.c
        src/stream.c
        src/server.c
        src/table.c
        src/data_table.c
        src/trig_table_rec_time_stream.c
        src/table_rec_time_stream.c
        src/table_morph.c
        src/table_put.c
        src/trig_table_rec.c
        src/table_rec.c
        src/shared_table.c
        src/pad_synth_table.c
        src/new_table.c
        src/harm_table.c
        src/cheby_table.c
        src/hann_table.c
        src/sinc_table.c
        src/win_table.c
        src/para_table.c
        src/lin_table.c
        src/log_table.c
        src/cos_table.c
        src/cos_log_table.c
        src/curve_table.c
        src/exp_table.c
        src/atan_table.c

        src/table_read.c
        src/table_write.c
        src/matrix.c
        src/new_matrix.c
        src/matrix_rec.c
        src/matrix_morph.c
        src/matrix_rec_loop.c
        src/matrix_pointer.c
        src/multi_output.c
        src/mix.c
        src/input_fader.c
        src/output.c
        src/fft_kernel.c
        src/window.c
        src/fft.c
        src/ifft.c
        src/frame_delta.c
        src/frame_accum.c
        src/vectral.c
        src/cvl_verb.c
        src/spectrum.c
        src/ifft_matrix.c
        src/car_to_pol.c
        src/pol_to_car.c
        src/pv_stream.c
        src/pv_object.c
        src/pv_anal.c
        src/pv_verb.c
        src/pv_add_synth.c
        src/pv_transpose.c
        src/pv_gate.c
        src/pv_cross.c
        src/pv_mult.c
        src/pv_morph.c
        src/pv_filter.c
        src/pv_delay.c
        src/pv_buffer.c
        src/pv_shift.c
        src/pv_amp_mod.c
        src/pv_freq_mod.c
        src/pv_buf_loops.c
        src/pv_buf_tab_loops.c
        src/pv_mix.c
        src/pv_modulation.c
        src/pv_synth.c
        src/interpolation.c
        src/seqer.c
        src/clouder.c
        src/beater.c
        src/trig_burster.c
        src/trig.c
        src/seq.c
        src/cloud.c
        src/beat.c
        src/trig_burst.c
        src/beat_tap_stream.c
        src/beat_amp_stream.c
        src/beat_dur_stream.c
        src/beat_end_stream.c
        src/trig_burst_tap_stream.c
        src/trig_burst_amp_stream.c
        src/trig_burst_dur_stream.c
        src/trig_burst_end_stream.c
        src/midi_input.c
        src/ctl_scan.c
        src/ctl_scan2.c
        src/midictl.c
        src/bendin.c
        src/touchin.c
        src/programin.c
        src/midi_note.c
        src/notein.c
        src/notein_trig.c
        src/midi_adsr.c
        src/midi_del_adsr.c
        src/raw_midi.c
        src/midi_linseg.c
        src/metro.c
        src/trig_env.c
        src/print.c
        src/snap.c
        src/interp.c
        src/samp_hold.c
        src/track_hold.c
        src/compare.c
        src/between.c
        src/denorm.c
        src/db_to_a.c
        src/a_to_db.c
        src/scale.c
        src/cents_to_transpo.c
        src/transpo_to_cents.c
        src/m_to_f.c
        src/f_to_m.c
        src/m_to_t.c
        src/resample.c
        src/wg_verb.c
        src/st_reverb.c
        src/st_rev.c


        src/trig_rand_int.c
        src/trig_rand.c
        src/trig_choice.c
        src/trig_func.c
        src/trig_linseg.c
        src/trig_expseg.c
        src/trig_xnoise.c
        src/trig_xnoise_midi.c
        src/counter.c
        src/thresh.c
        src/percent.c
        src/timer.c
        src/iter.c
        src/count.c
        src/next_trig.c
        src/trig_val.c

        src/follower.c
        src/follower2.c
        src/z_cross.c
        src/yin.c
        src/centroid.c
        src/attack_detector.c
        src/peak_amp.c
        src/rms.c
        src/math_sin.c
        src/math_cos.c
        src/math_tan.c
        src/math_abs.c
        src/math_sqrt.c
        src/math_log.c
        src/math_log10.c
        src/math_log2.c
        src/math_pow.c
        src/math_atan2.c
        src/math_floor.c
        src/math_ceil.c
        src/math_round.c
        src/math_tanh.c
        src/math_exp.c
        src/math_div.c
        src/math_sub.c
        src/band_splitter.c
        src/four_band.c
        src/multi_band.c
        src/compress.c
        src/gate.c
        src/balance.c
        src/expand.c
        src/convolve.c
        src/ir_win_sinc.c
        src/ir_average.c
        src/ir_pulse.c
        src/ir_fm.c
        src/delay.c
        src/s_delay.c
        src/waveguide.c
        src/allpass_wg.c
        src/delay1.c
        src/smooth_delay.c
        src/disto.c
        src/clip.c
        src/mirror.c
        src/wrap.c
        src/degrade.c
        src/min.c
        src/max.c
        src/fader.c
        src/adsr.c
        src/linseg.c
        src/expseg.c
    )
    set_target_properties(${target} PROPERTIES
        OUTPUT_NAME asig
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${suffix}"
        C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    target_include_directories(${target} PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/asig>)
    if(ASIG_USE_DOUBLE)
        target_compile_definitions(${target} PUBLIC ASIG_USE_DOUBLE)
    endif()
    if(NOT MSVC)
        target_link_libraries(${target} PUBLIC m)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        if(ASIG_SANITIZE)
            target_compile_options(${target} PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(${target} PUBLIC -fsanitize=address,undefined)
        endif()
        if(ASIG_COVERAGE)
            target_compile_options(${target} PUBLIC --coverage -O0 -g)
            target_link_options(${target} PUBLIC --coverage)
        endif()
    endif()
    install(TARGETS ${target} EXPORT asigTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/${suffix}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endforeach()
# Separate device targets keep PortAudio and PortMidi out of core-only consumers.
if(ASIG_HAS_PORTAUDIO OR ASIG_HAS_PORTMIDI)
    find_package(Threads REQUIRED)
endif()
foreach(component IN ITEMS PORTAUDIO PORTMIDI)
    if(NOT ASIG_HAS_${component})
        continue()
    endif()
    string(TOLOWER "${component}" backend)
    if(component STREQUAL "PORTAUDIO")
        set(package PortAudio)
    else()
        set(package PortMidi)
    endif()
    foreach(kind IN ITEMS STATIC SHARED)
        string(TOLOWER "${kind}" suffix)
        set(target asig_${backend}_${suffix})
        add_library(${target} ${kind} src/${backend}_backend.c)
        set_target_properties(${target} PROPERTIES
            OUTPUT_NAME asig_${backend}
            ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${suffix}"
            C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        target_link_libraries(${target} PUBLIC asig_${suffix} ${package}::${package} PRIVATE Threads::Threads)
        if(component STREQUAL "PORTAUDIO")
            target_compile_definitions(${target} PRIVATE ASIG_PORTAUDIO_ASIO=$<BOOL:${ASIG_PORTAUDIO_ASIO}>)
        endif()
        if(NOT MSVC)
            target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        install(TARGETS ${target} EXPORT asig${package}Targets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/${suffix}
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endforeach()
    install(EXPORT asig${package}Targets NAMESPACE asig:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
    install(FILES src/${backend}_backend.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/asig)
    install(FILES cmake/Find${package}.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
    if(BUILD_TESTING)
        # Simulated vendor calls exercise callbacks and lifecycle failures without audio/MIDI hardware.
        add_executable(test_${backend} tests/test_${backend}.c src/${backend}_backend.c)
        target_include_directories(test_${backend} PRIVATE ${${package}_INCLUDE_DIR})
        if(component STREQUAL "PORTMIDI")
            target_include_directories(test_${backend} PRIVATE ${PortMidi_PORTTIME_INCLUDE_DIR})
        endif()
        target_link_libraries(test_${backend} PRIVATE asig_static Threads::Threads)
        if(component STREQUAL "PORTAUDIO")
            target_compile_definitions(test_${backend} PRIVATE ASIG_PORTAUDIO_ASIO=$<BOOL:${ASIG_PORTAUDIO_ASIO}>)
        endif()
        set_target_properties(test_${backend} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        add_test(NAME ${backend}_backend COMMAND test_${backend})
        set_tests_properties(${backend}_backend PROPERTIES TIMEOUT 30)
    endif()
    if(ASIG_BUILD_EXAMPLES)
        add_executable(${backend}_example examples/${backend}_example.c)
        target_link_libraries(${backend}_example PRIVATE asig_${backend}_shared)
        set_target_properties(${backend}_example PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        if(component STREQUAL "PORTAUDIO")
            add_executable(portaudio_sine examples/portaudio_sine.c)
            target_link_libraries(portaudio_sine PRIVATE asig_portaudio_shared)
            set_target_properties(portaudio_sine PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        endif()
    endif()
endforeach()

if(ASIG_HAS_ASIO)
    foreach(kind IN ITEMS STATIC SHARED)
        string(TOLOWER "${kind}" suffix)
        set(target asig_asio_${suffix})
        add_library(${target} ${kind} src/asio_backend.cpp)
        set_target_properties(${target} PROPERTIES OUTPUT_NAME asig_asio
            ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${suffix}"
            CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
        target_include_directories(${target} PRIVATE "${ASIO_SDK_INCLUDE_DIR}")
        target_link_libraries(${target} PUBLIC asig_${suffix} PRIVATE ole32 advapi32 user32)
        install(TARGETS ${target} EXPORT asigAsioTargets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/${suffix}
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endforeach()
    install(EXPORT asigAsioTargets NAMESPACE asig:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
    install(FILES src/asio_backend.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/asig)
    if(ASIG_BUILD_EXAMPLES)
        add_executable(asio_example examples/asio_example.c)
        target_link_libraries(asio_example PRIVATE asig_asio_shared)
    endif()
    if(BUILD_TESTING)
        add_executable(test_asio tests/test_asio.cpp)
        target_include_directories(test_asio PRIVATE "${ASIO_SDK_INCLUDE_DIR}")
        target_link_libraries(test_asio PRIVATE asig_static ole32 advapi32 user32)
        set_target_properties(test_asio PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES)
        add_test(NAME asio_backend COMMAND test_asio)
        set_tests_properties(asio_backend PROPERTIES TIMEOUT 30)
    endif()
endif()
option(ASIG_TEST_PORTMIDI "Run a private ALSA sequencer loopback on Linux" OFF)
if(ASIG_TEST_PORTMIDI)
    if(NOT ASIG_HAS_PORTMIDI OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "ASIG_TEST_PORTMIDI requires the PortMidi backend on Linux")
    endif()
    find_package(ALSA REQUIRED)
    add_executable(portmidi_loopback tests/portmidi_loopback.c)
    target_link_libraries(portmidi_loopback PRIVATE asig_portmidi_static ALSA::ALSA)
    set_target_properties(portmidi_loopback PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    if(BUILD_TESTING)
        add_test(NAME portmidi_loopback COMMAND portmidi_loopback)
        set_tests_properties(portmidi_loopback PROPERTIES TIMEOUT 15 SKIP_RETURN_CODE 77)
        if(ASIG_SANITIZE)
            set_tests_properties(portmidi_loopback PROPERTIES
                ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tests/portmidi_lsan.supp")
        endif()
    endif()
endif()
# Native WASAPI is a separate SDK-only component, enabled by default on Windows.
if(ASIG_HAS_WASAPI)
    foreach(kind IN ITEMS STATIC SHARED)
        string(TOLOWER "${kind}" suffix)
        set(target asig_wasapi_${suffix})
        add_library(${target} ${kind} src/wasapi_backend.c)
        set_target_properties(${target} PROPERTIES
            OUTPUT_NAME asig_wasapi
            ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${suffix}"
            C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        target_link_libraries(${target} PUBLIC asig_${suffix} PRIVATE ole32 uuid avrt)
        if(NOT MSVC)
            target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        install(TARGETS ${target} EXPORT asigWasapiTargets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/${suffix}
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endforeach()
    install(EXPORT asigWasapiTargets NAMESPACE asig:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
    install(FILES src/wasapi_backend.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/asig)
    if(ASIG_BUILD_EXAMPLES)
        add_executable(wasapi_sine examples/wasapi_sine.c)
        target_link_libraries(wasapi_sine PRIVATE asig_wasapi_shared)
        set_target_properties(wasapi_sine PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    endif()
    if(BUILD_TESTING)
        add_executable(test_wasapi tests/test_wasapi.c)
        target_link_libraries(test_wasapi PRIVATE asig_static ole32 uuid avrt)
        set_target_properties(test_wasapi PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        add_test(NAME wasapi_backend COMMAND test_wasapi)
        set_tests_properties(wasapi_backend PROPERTIES TIMEOUT 30)
        add_executable(test_wasapi_live tests/test_wasapi_live.c)
        target_link_libraries(test_wasapi_live PRIVATE asig_wasapi_static)
        set_target_properties(test_wasapi_live PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        add_test(NAME wasapi_validation COMMAND test_wasapi_live --validation)
        if(ASIG_TEST_WASAPI)
            add_test(NAME wasapi_shared_integration COMMAND test_wasapi_live)
            add_test(NAME wasapi_exclusive_integration COMMAND test_wasapi_live --exclusive)
            set_tests_properties(wasapi_shared_integration wasapi_exclusive_integration PROPERTIES TIMEOUT 30)
        endif()
    endif()
endif()
# The native PulseAudio driver is a separate optional component.
if(ASIG_HAS_PULSEAUDIO)
    foreach(kind IN ITEMS STATIC SHARED)
        string(TOLOWER "${kind}" suffix)
        set(target asig_pulse_${suffix})
        add_library(${target} ${kind} src/pulse_backend.c)
        set_target_properties(${target} PROPERTIES
            OUTPUT_NAME asig_pulse
            ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${suffix}"
            C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        target_link_libraries(${target} PUBLIC asig_${suffix} PRIVATE PulseAudio::PulseAudio)
        if(NOT MSVC)
            target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        install(TARGETS ${target} EXPORT asigPulseAudioTargets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/${suffix}
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endforeach()
    install(EXPORT asigPulseAudioTargets NAMESPACE asig:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
    install(FILES src/pulse_backend.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/asig)
    install(FILES cmake/FindPulseAudio.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
    if(ASIG_BUILD_EXAMPLES)
        add_executable(pulse_sine examples/pulse_sine.c)
        target_link_libraries(pulse_sine PRIVATE asig_pulse_shared)
        set_target_properties(pulse_sine PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    endif()
    if(BUILD_TESTING)
        add_executable(test_pulse tests/test_pulse.c)
        target_link_libraries(test_pulse PRIVATE asig_pulse_static)
        set_target_properties(test_pulse PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        add_test(NAME pulse_validation COMMAND test_pulse --validation)
        if(ASIG_TEST_PULSEAUDIO)
            add_test(NAME pulse_integration COMMAND test_pulse)
            set_tests_properties(pulse_integration PROPERTIES TIMEOUT 30)
        endif()
    endif()
elseif(ASIG_TEST_PULSEAUDIO)
    message(FATAL_ERROR "ASIG_TEST_PULSEAUDIO requires the PulseAudio backend on Linux")
endif()
# JACK remains optional and does not add device dependencies to the core targets.
if(ASIG_HAS_JACK)
    foreach(kind IN ITEMS STATIC SHARED)
        string(TOLOWER "${kind}" suffix)
        set(target asig_jack_${suffix})
        add_library(${target} ${kind} src/jack_backend.c)
        set_target_properties(${target} PROPERTIES
            OUTPUT_NAME asig_jack
            ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${suffix}"
            C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        target_link_libraries(${target} PUBLIC asig_${suffix} Jack::Jack)
        if(NOT MSVC)
            target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        install(TARGETS ${target} EXPORT asigJackTargets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/${suffix}
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endforeach()
    install(EXPORT asigJackTargets NAMESPACE asig:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
    install(FILES src/jack_backend.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/asig)
    install(FILES cmake/FindJack.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
    if(ASIG_BUILD_EXAMPLES)
        add_executable(jack_sine examples/jack_sine.c)
        target_link_libraries(jack_sine PRIVATE asig_jack_shared)
        set_target_properties(jack_sine PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    endif()
    if(BUILD_TESTING)
        add_executable(test_jack tests/test_jack.c)
        target_link_libraries(test_jack PRIVATE asig_jack_static)
        set_target_properties(test_jack PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        add_test(NAME jack_validation COMMAND test_jack --validation)
        if(ASIG_TEST_JACK)
            add_test(NAME jack_integration COMMAND test_jack)
            set_tests_properties(jack_integration PROPERTIES TIMEOUT 30)
        endif()
    endif()
elseif(ASIG_TEST_JACK)
    message(FATAL_ERROR "ASIG_TEST_JACK requires the JACK backend")
endif()
# File support and file processors are always present, independently of the selected backend.
foreach(kind IN ITEMS STATIC SHARED)
    string(TOLOWER "${kind}" suffix)
    set(target asig_soundfile_${suffix})
    add_library(${target} ${kind} src/soundfile.c src/snd_table.c src/wav_file.c src/sf_player.c src/sf_marker_shuffler.c src/sf_marker_looper.c src/sf_marker_shuffle.c src/sf_marker_loop.c src/sf_play.c)
    set_target_properties(${target} PROPERTIES
        OUTPUT_NAME asig_soundfile
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${suffix}"
        C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    # Both shared components install in the same directory, including in relocatable prefixes.
    if(kind STREQUAL "SHARED")
        if(APPLE)
            set_property(TARGET ${target} PROPERTY INSTALL_RPATH "@loader_path")
        elseif(UNIX)
            set_property(TARGET ${target} PROPERTY INSTALL_RPATH "$ORIGIN")
        endif()
    endif()
    target_link_libraries(${target} PUBLIC asig_${suffix})
    if(ASIG_HAS_SNDFILE)
        target_sources(${target} PRIVATE src/sndfile_file.c)
        target_link_libraries(${target} PRIVATE SndFile::SndFile)
    endif()
    if(NOT MSVC)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    install(TARGETS ${target} EXPORT asigSoundfileTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/${suffix}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endforeach()
if(BUILD_TESTING)
    add_executable(test_snd_table tests/test_snd_table.c)
    target_link_libraries(test_snd_table PRIVATE asig_soundfile_static)
    add_test(NAME snd_table COMMAND test_snd_table)

    add_executable(test_sf_markers tests/test_sf_markers.c)
    target_link_libraries(test_sf_markers PRIVATE asig_soundfile_static)
    add_test(NAME sf_markers COMMAND test_sf_markers)
    add_executable(test_soundfile tests/test_soundfile.c)
    target_link_libraries(test_soundfile PRIVATE asig_soundfile_static)
    add_test(NAME soundfile COMMAND test_soundfile)
endif()
install(EXPORT asigSoundfileTargets NAMESPACE asig:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
install(FILES src/soundfile.h src/sf_player.h src/sf_marker_shuffler.h src/sf_marker_looper.h src/sf_marker_shuffle.h src/sf_marker_loop.h src/sf_play.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/asig)
install(FILES cmake/FindSndFile.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
if(ASIG_HAS_OSC)
    foreach(kind IN ITEMS STATIC SHARED)
        string(TOLOWER "${kind}" suffix)
        set(target asig_osc_${suffix})
        add_library(${target}
            ${kind}
            src/osc_receiver.c
            src/osc_receive.c
            src/osc_send.c
            src/osc_list_receiver.c
            src/osc_list_receive.c
            src/osc_message.c
            src/osc_data_send.c
            src/osc_data_receive.c
        )
        set_target_properties(${target} PROPERTIES
            OUTPUT_NAME asig_osc
            ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${suffix}"
            C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        target_link_libraries(${target} PUBLIC asig_${suffix} PRIVATE Liblo::Liblo)
        if(NOT MSVC)
            target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        install(TARGETS ${target} EXPORT asigOscTargets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/${suffix}
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endforeach()
    if(BUILD_TESTING)
        add_executable(test_osc tests/test_osc.c)
        target_link_libraries(test_osc PRIVATE asig_osc_static Liblo::Liblo)
        add_test(NAME osc COMMAND test_osc)
        add_executable(test_osc_remaining tests/test_osc_remaining.c)
        target_link_libraries(test_osc_remaining PRIVATE asig_osc_static Liblo::Liblo)
        add_test(NAME osc_remaining COMMAND test_osc_remaining)
    endif()
    if(ASIG_BUILD_EXAMPLES)
        add_executable(osc_receive examples/osc_receive.c)
        target_link_libraries(osc_receive PRIVATE asig_osc_shared)
        if(BUILD_TESTING)
            add_test(NAME osc_receive_example COMMAND osc_receive)
        endif()
    endif()
    install(EXPORT asigOscTargets NAMESPACE asig:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
    install(FILES
        src/osc_receiver.h
        src/osc_receive.h
        src/osc_value.h
        src/osc_send.h
        src/osc_list_receiver.h
        src/osc_list_receive.h
        src/osc_message.h
        src/osc_data_send.h
        src/osc_data_receive.h
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/asig
    )
endif()
if(BUILD_TESTING)
    add_executable(test_fader_adsr tests/test_fader_adsr.c)
    target_link_libraries(test_fader_adsr PRIVATE asig_static)
    set_target_properties(test_fader_adsr PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    add_test(NAME fader_adsr COMMAND test_fader_adsr)
    add_executable(test_disto tests/test_disto.c)
    target_link_libraries(test_disto PRIVATE asig_static)
    set_target_properties(test_disto PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    add_test(NAME disto COMMAND test_disto)

    add_executable(test_degrade tests/test_degrade.c)
    target_link_libraries(test_degrade PRIVATE asig_static)
    set_target_properties(test_degrade PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    add_test(NAME degrade COMMAND test_degrade)

    add_executable(test_waveguide tests/test_waveguide.c)
    target_link_libraries(test_waveguide PRIVATE asig_static)
    set_target_properties(test_waveguide PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    add_test(NAME waveguide COMMAND test_waveguide)

    add_executable(test_range tests/test_range.c)
    target_link_libraries(test_range PRIVATE asig_static)
    set_target_properties(test_range PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME range COMMAND test_range)

    add_executable(test_mirror_wrap tests/test_mirror_wrap.c)
    target_link_libraries(test_mirror_wrap PRIVATE asig_static)
    set_target_properties(test_mirror_wrap PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME mirror_wrap COMMAND test_mirror_wrap)

    add_executable(test_delay tests/test_delay.c)
    target_link_libraries(test_delay PRIVATE asig_static)
    set_target_properties(test_delay PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME delay COMMAND test_delay)

    add_executable(test_smooth_delay tests/test_smooth_delay.c)
    target_link_libraries(test_smooth_delay PRIVATE asig_static)
    set_target_properties(test_smooth_delay PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME smooth_delay COMMAND test_smooth_delay)

    add_executable(test_expseg tests/test_expseg.c)
    target_link_libraries(test_expseg PRIVATE asig_static)
    set_target_properties(test_expseg PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME expseg COMMAND test_expseg)
    add_executable(test_linseg tests/test_linseg.c)
    target_link_libraries(test_linseg PRIVATE asig_static)
    set_target_properties(test_linseg PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME linseg COMMAND test_linseg)
    add_executable(test_allpass_wg tests/test_allpass_wg.c)
    target_link_libraries(test_allpass_wg PRIVATE asig_static)
    set_target_properties(test_allpass_wg PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME allpass_wg COMMAND test_allpass_wg)

    add_executable(test_convolution tests/test_convolution.c)
    target_link_libraries(test_convolution PRIVATE asig_static)
    set_target_properties(test_convolution PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME convolution COMMAND test_convolution)
    add_executable(test_dynamics tests/test_dynamics.c)
    target_link_libraries(test_dynamics PRIVATE asig_static)
    set_target_properties(test_dynamics PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME dynamics COMMAND test_dynamics)
    add_executable(test_band_splitter tests/test_band_splitter.c)
    target_link_libraries(test_band_splitter PRIVATE asig_static)
    set_target_properties(test_band_splitter PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME band_splitter COMMAND test_band_splitter)
    add_executable(test_four_band tests/test_four_band.c)
    target_link_libraries(test_four_band PRIVATE asig_static)
    set_target_properties(test_four_band PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME four_band COMMAND test_four_band)
    add_executable(test_multi_band tests/test_multi_band.c)
    target_link_libraries(test_multi_band PRIVATE asig_static)
    set_target_properties(test_multi_band PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME multi_band COMMAND test_multi_band)
    add_executable(test_math_unary tests/test_math_unary.c)
    target_link_libraries(test_math_unary PRIVATE asig_static)
    set_target_properties(test_math_unary PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME math_unary COMMAND test_math_unary)
    add_executable(test_math_binary tests/test_math_binary.c)
    target_link_libraries(test_math_binary PRIVATE asig_static)
    set_target_properties(test_math_binary PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME math_binary COMMAND test_math_binary)
    add_executable(test_analysis_meters tests/test_analysis_meters.c)
    target_link_libraries(test_analysis_meters PRIVATE asig_static)
    set_target_properties(test_analysis_meters PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME analysis_meters COMMAND test_analysis_meters)
    add_executable(test_followers tests/test_followers.c)
    target_link_libraries(test_followers PRIVATE asig_static)
    set_target_properties(test_followers PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME followers COMMAND test_followers)
    add_executable(test_pitch_spectral tests/test_pitch_spectral.c)
    target_link_libraries(test_pitch_spectral PRIVATE asig_static)
    set_target_properties(test_pitch_spectral PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME pitch_spectral COMMAND test_pitch_spectral)
    add_executable(test_attack_detector tests/test_attack_detector.c)
    target_link_libraries(test_attack_detector PRIVATE asig_static)
    set_target_properties(test_attack_detector PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME attack_detector COMMAND test_attack_detector)
    add_executable(test_triggers tests/test_triggers.c)
    target_link_libraries(test_triggers PRIVATE asig_static)
    set_target_properties(test_triggers PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME triggers COMMAND test_triggers)
    add_executable(test_vbap tests/test_vbap.c)
    target_link_libraries(test_vbap PRIVATE asig_static)
    add_test(NAME vbap COMMAND test_vbap)

    add_executable(test_wgverb tests/test_wgverb.c)
    target_link_libraries(test_wgverb PRIVATE asig_static)
    add_test(NAME wgverb COMMAND test_wgverb)

    add_executable(test_utils tests/test_utils.c)
    target_link_libraries(test_utils PRIVATE asig_static)
    add_test(NAME utils COMMAND test_utils)

    add_executable(test_trig_remaining tests/test_trig_remaining.c)
    target_link_libraries(test_trig_remaining PRIVATE asig_static)
    add_test(NAME trig_remaining COMMAND test_trig_remaining)

    add_executable(test_table_remaining tests/test_table_remaining.c)
    target_link_libraries(test_table_remaining PRIVATE asig_static)
    add_test(NAME table_remaining COMMAND test_table_remaining)

    add_executable(test_sig tests/test_sig.c)
    target_link_libraries(test_sig PRIVATE asig_static)
    add_test(NAME signals COMMAND test_sig)

    add_executable(test_select tests/test_select.c)
    target_link_libraries(test_select PRIVATE asig_static)
    add_test(NAME select_change COMMAND test_select)

    add_executable(test_record tests/test_record.c)
    target_link_libraries(test_record PRIVATE asig_static)
    add_test(NAME record COMMAND test_record)

    add_executable(test_random_generators tests/test_random_generators.c)
    target_link_libraries(test_random_generators PRIVATE asig_static)
    add_test(NAME random_generators COMMAND test_random_generators)

    add_executable(test_pv_remaining tests/test_pv_remaining.c)
    target_link_libraries(test_pv_remaining PRIVATE asig_static)
    add_test(NAME pv_remaining COMMAND test_pv_remaining)

    add_executable(test_pv tests/test_pv.c)
    target_link_libraries(test_pv PRIVATE asig_static)
    set_target_properties(test_pv PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME pv COMMAND test_pv)
    add_executable(test_lfo tests/test_lfo.c)
    target_link_libraries(test_lfo PRIVATE asig_static)
    add_test(NAME lfo COMMAND test_lfo)

    add_executable(test_oscillators tests/test_oscillators.c)
    target_link_libraries(test_oscillators PRIVATE asig_static)
    add_test(NAME oscillators COMMAND test_oscillators)

    add_executable(test_osc_bank tests/test_osc_bank.c)
    target_link_libraries(test_osc_bank PRIVATE asig_static)
    add_test(NAME osc_bank COMMAND test_osc_bank)

    add_executable(test_noise tests/test_noise.c)
    target_link_libraries(test_noise PRIVATE asig_static)
    add_test(NAME noise COMMAND test_noise)

    add_executable(test_matrix_remaining tests/test_matrix_remaining.c)
    target_link_libraries(test_matrix_remaining PRIVATE asig_static)
    add_test(NAME matrix_remaining COMMAND test_matrix_remaining)

    add_executable(test_input_fader tests/test_input_fader.c)
    target_link_libraries(test_input_fader PRIVATE asig_static)
    add_test(NAME input_fader COMMAND test_input_fader)

    add_executable(test_mix tests/test_mix.c)
    target_link_libraries(test_mix PRIVATE asig_static)
    add_test(NAME mix COMMAND test_mix)

    add_executable(test_metro_remaining tests/test_metro_remaining.c)
    target_link_libraries(test_metro_remaining PRIVATE asig_static)
    add_test(NAME metro_remaining COMMAND test_metro_remaining)

    add_executable(test_midi tests/test_midi.c)
    target_link_libraries(test_midi PRIVATE asig_static)
    add_test(NAME midi COMMAND test_midi)

    add_executable(test_input tests/test_input.c)
    target_link_libraries(test_input PRIVATE asig_static)
    add_test(NAME input COMMAND test_input)

    add_executable(test_hrtf tests/test_hrtf.c)
    target_link_libraries(test_hrtf PRIVATE asig_static)
    add_test(NAME hrtf COMMAND test_hrtf)

    add_executable(test_pattern tests/test_pattern.c)
    target_link_libraries(test_pattern PRIVATE asig_static)
    add_test(NAME pattern COMMAND test_pattern)

    add_executable(test_pan tests/test_pan.c)
    target_link_libraries(test_pan PRIVATE asig_static)
    add_test(NAME pan COMMAND test_pan)

    add_executable(test_hilbert tests/test_hilbert.c)
    target_link_libraries(test_hilbert PRIVATE asig_static)
    add_test(NAME hilbert COMMAND test_hilbert)

    add_executable(test_harmonizer tests/test_harmonizer.c)
    target_link_libraries(test_harmonizer PRIVATE asig_static)
    add_test(NAME harmonizer COMMAND test_harmonizer)

    add_executable(test_granular tests/test_granular.c)
    target_link_libraries(test_granular PRIVATE asig_static)
    add_test(NAME granular COMMAND test_granular)

    add_executable(test_freeverb tests/test_freeverb.c)
    target_link_libraries(test_freeverb PRIVATE asig_static)
    set_target_properties(test_freeverb PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME freeverb COMMAND test_freeverb)

    add_executable(test_filters tests/test_filters.c)
    target_link_libraries(test_filters PRIVATE asig_static)
    set_target_properties(test_filters PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME filters COMMAND test_filters)

    add_executable(test_fft_remaining tests/test_fft_remaining.c)
    target_link_libraries(test_fft_remaining PRIVATE asig_static)
    set_target_properties(test_fft_remaining PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME fft_remaining COMMAND test_fft_remaining)

    add_executable(test_spectral tests/test_spectral.c)
    target_link_libraries(test_spectral PRIVATE asig_static)
    set_target_properties(test_spectral PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME spectral COMMAND test_spectral)
    add_executable(test_matrices tests/test_matrices.c)
    target_link_libraries(test_matrices PRIVATE asig_static)
    set_target_properties(test_matrices PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME matrices COMMAND test_matrices)
    add_executable(test_tables tests/test_tables.c)
    target_link_libraries(test_tables PRIVATE asig_static)
    set_target_properties(test_tables PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME tables COMMAND test_tables)
    # Each processor behavior unit is independently discoverable and runnable through CTest.
    file(GLOB ASIG_PROCESSOR_UNIT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_*.c")
    set(ASIG_TESTED_PROCESSORS "")
    foreach(unit_source IN LISTS ASIG_PROCESSOR_UNIT_SOURCES)
        get_filename_component(unit_name "${unit_source}" NAME_WE)
        string(REGEX REPLACE "^test_" "" processor_name "${unit_name}")
        list(APPEND ASIG_TESTED_PROCESSORS "${processor_name}")
        add_executable(unit_${processor_name} "${unit_source}")
        target_include_directories(unit_${processor_name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        target_link_libraries(unit_${processor_name} PRIVATE asig_static)
        set_target_properties(unit_${processor_name} PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        add_test(NAME unit.${processor_name} COMMAND unit_${processor_name})
        set_tests_properties(unit.${processor_name} PROPERTIES LABELS "unit;processor")
    endforeach()

    add_executable(test_dsp tests/test_dsp.c)
    target_link_libraries(test_dsp PRIVATE asig_static)
    set_target_properties(test_dsp PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME dsp COMMAND test_dsp)
    add_executable(test_engine tests/test_engine.c)
    target_link_libraries(test_engine PRIVATE asig_static)
    set_target_properties(test_engine PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME engine COMMAND test_engine)
    add_executable(test_objects tests/test_objects.c)
    target_link_libraries(test_objects PRIVATE asig_static)
    set_target_properties(test_objects PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
    add_test(NAME objects COMMAND test_objects)
    include(tests/contract_units.cmake)
    include(tests/check_processor_coverage.cmake)

endif()
if(ASIG_BUILD_EXAMPLES)
    add_executable(triggers examples/triggers.c)
    target_link_libraries(triggers PRIVATE asig_shared)
    add_executable(sf_player examples/sf_player.c)
    target_link_libraries(sf_player PRIVATE asig_soundfile_shared)
    add_executable(phase_vocoder examples/phase_vocoder.c)
    target_link_libraries(phase_vocoder PRIVATE asig_shared)
    add_executable(spectral examples/spectral.c)
    target_link_libraries(spectral PRIVATE asig_shared)
    add_executable(matrices examples/matrices.c)
    target_link_libraries(matrices PRIVATE asig_shared)
    add_executable(tables examples/tables.c)
    target_link_libraries(tables PRIVATE asig_shared)
    add_executable(sine examples/sine.c)
    target_link_libraries(sine PRIVATE asig_shared)
    add_executable(chorus examples/chorus.c)
    target_link_libraries(chorus PRIVATE asig_shared)
    add_executable(benchmark_cache_layout tests/benchmark_cache_layout.c)
    target_link_libraries(benchmark_cache_layout PRIVATE asig_static)
    add_executable(render_chain examples/render_chain.c)
    target_link_libraries(render_chain PRIVATE asig_soundfile_shared)
    if(BUILD_TESTING)
        add_test(NAME sf_player_example COMMAND sf_player)
        add_test(NAME triggers_example COMMAND triggers)
        add_test(NAME phase_vocoder_example COMMAND phase_vocoder)
        add_test(NAME spectral_example COMMAND spectral)
        add_test(NAME matrices_example COMMAND matrices)
        add_test(NAME tables_example COMMAND tables)
        add_test(NAME sine_example COMMAND sine)
        add_test(NAME example COMMAND chorus)
        add_test(NAME render_chain COMMAND render_chain "${CMAKE_CURRENT_BINARY_DIR}/render_chain.wav")
    endif()
endif()
install(
    FILES
    src/asig.h
    src/types.h
    src/allocator.h
    src/arithmetic.h
    src/object.h
    src/chorus.h
    src/random.h
    src/record.h
    src/select.h
    src/sig.h
    src/sig_to.h
    src/var_port.h
    src/change.h
    src/control_rec.h
    src/control_read.h
    src/notein_rec.h
    src/notein_read.h
    src/randi.h
    src/randh.h
    src/choice.h
    src/rand_int.h
    src/rand_dur.h
    src/xnoise.h
    src/xnoise_midi.h
    src/xnoise_dur.h
    src/urn.h
    src/logi_map.h
    src/granulator.h
    src/looper.h
    src/granule.h
    src/particle.h
    src/particle2.h
    src/freeverb.h
    src/harmonizer.h
    src/hilbert.h
    src/panner.h
    src/pattern.h
    src/score.h
    src/call_after.h
    src/call_always.h
    src/pan.h
    src/s_panner.h
    src/s_pan.h
    src/switcher.h
    src/switch.h
    src/voice_manager.h
    src/mixer.h
    src/mixer_voice.h
    src/selector.h
    src/input.h
    src/lfo.h
    src/osc_bank.h
    src/noise.h
    src/pink_noise.h
    src/brown_noise.h
    src/input_buffer.h
    src/binaural.h
    src/vbap.h
    src/binaural_panner.h
    src/hrtf.h
    src/hrtf_data.h
    src/biquad.h
    src/biquadx.h
    src/biquada.h
    src/eq.h
    src/port.h
    src/tone.h
    src/atone.h
    src/dc_block.h
    src/allpass.h
    src/allpass2.h
    src/phaser.h
    src/vocoder.h
    src/svf.h
    src/svf2.h
    src/average.h
    src/reson.h
    src/resonx.h
    src/but_lp.h
    src/but_hp.h
    src/but_bp.h
    src/but_br.h
    src/complex_res.h
    src/moog_lp.h
    src/sine.h
    src/fast_sine.h
    src/sine_loop.h
    src/table_osc.h
    src/osc_loop.h
    src/osc_trig.h
    src/phasor.h
    src/pointer.h
    src/pointer2.h
    src/table_index.h
    src/lookup.h
    src/pulsar.h
    src/fm.h
    src/cross_fm.h
    src/blit.h
    src/rossler.h
    src/rossler_alt.h
    src/lorenz.h
    src/lorenz_alt.h
    src/chen_lee.h
    src/chen_lee_alt.h
    src/sum_osc.h
    src/super_saw.h
    src/rc_osc.h
    src/table_scale.h
    src/table_fill.h
    src/table_scan.h
    src/oscillator_table.h
    src/stream.h
    src/server.h
    src/table.h
    src/data_table.h
    src/trig_table_rec_time_stream.h
    src/table_rec_time_stream.h
    src/table_morph.h
    src/table_put.h
    src/trig_table_rec.h
    src/table_rec.h
    src/snd_table.h
    src/shared_table.h
    src/pad_synth_table.h
    src/new_table.h
    src/harm_table.h
    src/cheby_table.h
    src/hann_table.h
    src/sinc_table.h
    src/win_table.h
    src/para_table.h
    src/lin_table.h
    src/log_table.h
    src/cos_table.h
    src/cos_log_table.h
    src/curve_table.h
    src/exp_table.h
    src/atan_table.h

    src/table_read.h
    src/table_write.h
    src/matrix.h
    src/new_matrix.h
    src/matrix_rec.h
    src/matrix_morph.h
    src/matrix_rec_loop.h
    src/matrix_pointer.h
    src/multi_output.h
    src/mix.h
    src/input_fader.h
    src/output.h
    src/fft_kernel.h
    src/window.h
    src/fft.h
    src/ifft.h
    src/frame_delta.h
    src/frame_accum.h
    src/vectral.h
    src/cvl_verb.h
    src/spectrum.h
    src/ifft_matrix.h
    src/car_to_pol.h
    src/pol_to_car.h
    src/pv_stream.h
    src/pv_object.h
    src/pv_anal.h
    src/pv_verb.h
    src/pv_add_synth.h
    src/pv_transpose.h
    src/pv_gate.h
    src/pv_cross.h
    src/pv_mult.h
    src/pv_morph.h
    src/pv_filter.h
    src/pv_delay.h
    src/pv_buffer.h
    src/pv_shift.h
    src/pv_amp_mod.h
    src/pv_freq_mod.h
    src/pv_buf_loops.h
    src/pv_buf_tab_loops.h
    src/pv_mix.h
    src/pv_modulation.h
    src/pv_synth.h
    src/interpolation.h
    src/seqer.h
    src/clouder.h
    src/beater.h
    src/trig_burster.h
    src/trig.h
    src/seq.h
    src/cloud.h
    src/beat.h
    src/trig_burst.h
    src/beat_tap_stream.h
    src/beat_amp_stream.h
    src/beat_dur_stream.h
    src/beat_end_stream.h
    src/trig_burst_tap_stream.h
    src/trig_burst_amp_stream.h
    src/trig_burst_dur_stream.h
    src/trig_burst_end_stream.h
    src/midi_input.h
    src/ctl_scan.h
    src/ctl_scan2.h
    src/midictl.h
    src/bendin.h
    src/touchin.h
    src/programin.h
    src/midi_note.h
    src/notein.h
    src/notein_trig.h
    src/midi_adsr.h
    src/midi_del_adsr.h
    src/raw_midi.h
    src/midi_linseg.h
    src/metro.h
    src/trig_env.h
    src/print.h
    src/snap.h
    src/interp.h
    src/samp_hold.h
    src/track_hold.h
    src/compare.h
    src/between.h
    src/denorm.h
    src/db_to_a.h
    src/a_to_db.h
    src/scale.h
    src/cents_to_transpo.h
    src/transpo_to_cents.h
    src/m_to_f.h
    src/f_to_m.h
    src/m_to_t.h
    src/resample.h
    src/wg_verb.h
    src/st_reverb.h
    src/st_rev.h


    src/trig_rand_int.h
    src/trig_rand.h
    src/trig_choice.h
    src/trig_func.h
    src/trig_linseg.h
    src/trig_expseg.h
    src/trig_xnoise.h
    src/trig_xnoise_midi.h
    src/counter.h
    src/thresh.h
    src/percent.h
    src/timer.h
    src/iter.h
    src/count.h
    src/next_trig.h
    src/trig_val.h

    src/follower.h
    src/follower2.h
    src/z_cross.h
    src/yin.h
    src/centroid.h
    src/attack_detector.h
    src/peak_amp.h
    src/rms.h
    src/math_sin.h
    src/math_cos.h
    src/math_tan.h
    src/math_abs.h
    src/math_sqrt.h
    src/math_log.h
    src/math_log10.h
    src/math_log2.h
    src/math_pow.h
    src/math_atan2.h
    src/math_floor.h
    src/math_ceil.h
    src/math_round.h
    src/math_tanh.h
    src/math_exp.h
    src/math_div.h
    src/math_sub.h
    src/band_splitter.h
    src/four_band.h
    src/multi_band.h
    src/compress.h
    src/gate.h
    src/balance.h
    src/expand.h
    src/convolve.h
    src/ir_win_sinc.h
    src/ir_average.h
    src/ir_pulse.h
    src/ir_fm.h
    src/delay.h
    src/s_delay.h
    src/waveguide.h
    src/allpass_wg.h
    src/delay1.h
    src/smooth_delay.h
    src/disto.h
    src/clip.h
    src/mirror.h
    src/wrap.h
    src/degrade.h
    src/min.h
    src/max.h
    src/fader.h
    src/adsr.h
    src/linseg.h
    src/expseg.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/asig
)
install(EXPORT asigTargets NAMESPACE asig:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/asigConfig.cmake" cmake/FindLiblo.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/asig)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/asig_config.h" src/osc.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/asig)

# Distribute the ISC license with installed headers and libraries.
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/asig)
