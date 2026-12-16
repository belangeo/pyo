# -*- coding: utf-8 -*-
"""
Copyright 2009-2026 Olivier Belanger

This file is part of pyo, a python module to help digital signal
processing script creation.

pyo is free software: you can redistribute it and/or modify
it under the terms of the GNU Lesser General Public License as
published by the Free Software Foundation, either version 3 of the
License, or (at your option) any later version.

pyo is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU Lesser General Public License for more details.

You should have received a copy of the GNU Lesser General Public
License along with pyo. If not, see <http://www.gnu.org/licenses/>.
"""

from setuptools import setup, Extension
from setuptools.command.build_ext import build_ext
import copy
import functools
import tempfile
import os, sys, subprocess, platform, glob, shutil


def _spawn_mingw(spawn, command, **kwargs):
    """Keep the extracted DSP object's link arguments below Windows' command limit."""
    if "-shared" not in command or "-c" in command:
        return spawn(command, **kwargs)

    # GCC response files use backslash escaping, including inside quoted paths.
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", suffix=".rsp", delete=False) as response:
        for argument in command[1:]:
            escaped = argument.replace("\\", "\\\\").replace('"', '\\"')
            response.write(f'"{escaped}"\n')

    try:
        return spawn([command[0], "@" + response.name], **kwargs)
    finally:
        os.remove(response.name)


def _probe_portaudio_asio(compiler, extension, config_dir):
    """Check optional ASIO extensions without compiling a known-missing header."""
    from pathlib import Path
    from setuptools.errors import CompileError, LinkError

    include_dirs = list(extension.include_dirs or []) + list(getattr(compiler, "include_dirs", None) or [])
    for variable in ("CPATH", "C_INCLUDE_PATH", "INCLUDE"):
        include_dirs.extend(directory for directory in os.environ.get(variable, "").split(os.pathsep) if directory)
    if not any((Path(directory) / "pa_asio.h").is_file() for directory in include_dirs):
        return False, "pa_asio.h was not found in the compiler include paths."

    probe = Path(config_dir) / "portaudio_asio_probe.c"
    probe.write_text(
        '#include <pa_asio.h>\n\nint main(void)\n{\n'
        '    long minimum, maximum, preferred, granularity;\n'
        '    const char *name;\n'
        '    int result = PaAsio_GetAvailableBufferSizes(0, &minimum, &maximum, &preferred, &granularity);\n'
        '    result += PaAsio_GetInputChannelName(0, 0, &name);\n'
        '    result += PaAsio_GetOutputChannelName(0, 0, &name);\n\n'
        '    return result;\n}\n',
        encoding="utf-8",
    )
    try:
        objects = compiler.compile([str(probe)], output_dir=str(config_dir), include_dirs=extension.include_dirs)
    except CompileError:
        return False, "PortAudio ASIO development headers could not be compiled."
    try:
        compiler.link_executable(
            objects, str(Path(config_dir) / "portaudio_asio_probe"),
            libraries=["portaudio"], library_dirs=extension.library_dirs,
        )
    except LinkError:
        return False, "The PortAudio library does not provide linkable ASIO extensions."

    return True, "PortAudio ASIO extensions are available."


class PrecisionBuildExt(build_ext):
    """Keep float/double object files separate, including parallel builds."""

    def build_extensions(self):
        from pathlib import Path
        import warnings
        from setuptools.errors import CompileError, LinkError

        if sys.platform == "win32" and getattr(self.compiler, "compiler_type", None) == "mingw32":
            self.compiler.spawn = functools.partial(_spawn_mingw, self.compiler.spawn)

        config_dir = Path(self.build_temp) / "asig-config"
        config_dir.mkdir(parents=True, exist_ok=True)
        wanted = any(name == "USE_OSC" for name, _ in self.extensions[0].define_macros)
        available = False
        if wanted:
            probe = config_dir / "liblo_probe.c"
            probe.write_text(
                '#include <lo/lo.h>\n\nint main(void)\n{\n'
                '    lo_version(0, 0, 0, 0, 0, 0, 0, 0, 0);\n\n    return 0;\n}\n'
            )
            ext = self.extensions[0]
            try:
                objects = self.compiler.compile(
                    [str(probe)],
                    output_dir=str(config_dir),
                    include_dirs=ext.include_dirs,
                )
                self.compiler.link_executable(
                    objects,
                    str(config_dir / "liblo_probe"),
                    libraries=["liblo", "ws2_32"] if sys.platform == "win32" else ["lo"],
                    library_dirs=ext.library_dirs,
                )
                available = True
            except (CompileError, LinkError):
                warnings.warn("OSC support disabled: liblo development files were not found.")

        sndfile_available = False
        if build_with_sndfile:
            probe = config_dir / "sndfile_probe.c"
            probe.write_text('#include <sndfile.h>\nint main(void) { return sf_version_string() == 0; }\n')
            ext = self.extensions[0]
            try:
                objects = self.compiler.compile(
                    [str(probe)],
                    output_dir=str(config_dir),
                    include_dirs=ext.include_dirs,
                )
                self.compiler.link_executable(
                    objects,
                    str(config_dir / "sndfile_probe"),
                    libraries=["sndfile"],
                    library_dirs=ext.library_dirs,
                )
                sndfile_available = True
            except (CompileError, LinkError):
                warnings.warn("libsndfile unavailable: using built-in WAV-only soundfile I/O.")

        # Portable device backends are optional even in a regular (non-minimal) build.
        device_available = {}
        portmidi_libraries = ["portmidi"]
        for macro, library, source in (
            ("USE_PORTAUDIO", "portaudio", '#include <portaudio.h>\nint main(void) { return Pa_Initialize(); }\n'),
            ("USE_PORTMIDI", "portmidi", '#include <portmidi.h>\n#include <porttime.h>\nint main(void) { return Pm_Initialize() + Pt_Start(1, 0, 0); }\n'),
        ):
            device_available[macro] = False
            if not any(name == macro for name, _ in self.extensions[0].define_macros):
                continue
            probe = config_dir / f"{library}_probe.c"
            probe.write_text(source)
            ext = self.extensions[0]
            try:
                objects = self.compiler.compile([str(probe)], output_dir=str(config_dir), include_dirs=ext.include_dirs)
                candidates = [[library]] if library == "portaudio" else [[library], [library, "porttime"]]
                for dependencies in candidates:
                    try:
                        self.compiler.link_executable(
                            objects, str(config_dir / f"{library}_probe"),
                            libraries=dependencies, library_dirs=ext.library_dirs,
                        )
                        device_available[macro] = True
                        if library == "portmidi":
                            portmidi_libraries = dependencies
                        break
                    except LinkError:
                        pass
            except CompileError:
                pass
            if not device_available[macro]:
                warnings.warn(f"{library} support disabled: development files were not found.")

        portaudio_asio = False
        asio_reason = "PortAudio support is unavailable on this build."
        if sys.platform == "win32" and device_available["USE_PORTAUDIO"]:
            portaudio_asio, asio_reason = _probe_portaudio_asio(
                self.compiler, self.extensions[0], config_dir,
            )
            if not portaudio_asio and not require_portaudio_asio:
                self.announce("PortAudio ASIO disabled (optional): " + asio_reason, level=2)
        if require_portaudio_asio and not portaudio_asio:
            raise RuntimeError(
                "ASIG_REQUIRE_PORTAUDIO_ASIO needs an ASIO-enabled PortAudio library and pa_asio.h. " + asio_reason
            )

        content = ("/* Optional components detected for this extension build. */\n"
                   "#ifndef ASIG_CONFIG_H\n#define ASIG_CONFIG_H\n\n"
                   "/* One when this extension includes the optional OSC objects. */\n"
                   f"#define ASIG_HAS_OSC {int(available)}\n"
                   "/* WAV support remains available when this backend is disabled. */\n"
                   f"#define ASIG_HAS_SNDFILE {int(sndfile_available)}\n"
                   "/* One when this extension includes the standalone JACK backend. */\n"
                   f"#define ASIG_HAS_JACK {int(build_with_jack_support)}\n"
                   "/* One when this extension includes the native PulseAudio backend. */\n"
                   f"#define ASIG_HAS_PULSEAUDIO {int(build_with_pulseaudio_support)}\n"
                   "/* Native Windows shared/exclusive audio uses the Windows SDK. */\n"
                   f"#define ASIG_HAS_WASAPI {int(build_with_wasapi_support)}\n"
                   "/* Opt-in native ASIO and separately detected PortAudio ASIO extensions. */\n"
                   f"#define ASIG_HAS_ASIO {int(build_with_asio_support)}\n"
                   f"#define ASIG_PORTAUDIO_ASIO {int(portaudio_asio)}\n"
                   "/* Portable device backends detected by compile/link probes. */\n"
                   f"#define ASIG_HAS_PORTAUDIO {int(device_available['USE_PORTAUDIO'])}\n"
                   f"#define ASIG_HAS_PORTMIDI {int(device_available['USE_PORTMIDI'])}\n\n#endif // ASIG_CONFIG_H\n")
        header = config_dir / "asig_config.h"
        changed = not header.exists() or header.read_text() != content
        if changed:
            header.write_text(content)
        for ext in self.extensions:
            ext.define_macros.append(("ASIG_PORTAUDIO_ASIO", int(portaudio_asio)))
            ext.include_dirs.insert(0, str(config_dir))
            for macro, library, excluded in (
                ("USE_PORTAUDIO", "portaudio", ("ad_portaudio.c", "portaudio_backend.c")),
                ("USE_PORTMIDI", "portmidi", ("md_portmidi.c", "midilistenermodule.c", "portmidi_backend.c")),
            ):
                if not device_available[macro]:
                    ext.sources = [source for source in ext.sources if os.path.basename(source) not in excluded]
                    ext.define_macros = [(name, value) for name, value in ext.define_macros if name != macro]
                    ext.libraries = [name for name in ext.libraries if name not in (library, "porttime")]
            if device_available["USE_PORTMIDI"]:
                for library in portmidi_libraries:
                    if library not in ext.libraries:
                        ext.libraries.append(library)
            if sndfile_available:
                if "sndfile" not in ext.libraries:
                    ext.libraries.append("sndfile")
            else:
                ext.sources = [source for source in ext.sources if os.path.basename(source) != "sndfile_file.c"]
                ext.libraries = [name for name in ext.libraries if name != "sndfile"]
            if available and sys.platform == "win32" and "ws2_32" not in ext.libraries:
                ext.libraries.append("ws2_32")
            if not available:
                ext.sources = [source for source in ext.sources if os.path.basename(source) not in
                               ("oscmodule.c", "osclistenermodule.c", "osc_receiver.c", "osc_receive.c", "osc_send.c", "osc_list_receiver.c", "osc_list_receive.c", "osc_message.c", "osc_data_send.c", "osc_data_receive.c")]
                ext.define_macros = [(name, value) for name, value in ext.define_macros if name != "USE_OSC"]
                ext.libraries = [name for name in ext.libraries if name not in ("lo", "liblo")]
        self.force = self.force or changed
        super().build_extensions()

    def build_extension(self, ext):
        worker = copy.copy(self)
        worker.compiler = copy.copy(self.compiler)
        worker.build_temp = os.path.join(self.build_temp, ext.name.replace(".", "_"))
        build_ext.build_extension(worker, ext)


if sys.platform == "win32":
    with open("setup.cfg", "w") as f:
        f.write("[build]\ncompiler = mingw32")

build_with_sndfile = "--without-sndfile" not in sys.argv and os.environ.get("ASIG_WITH_SNDFILE", "ON").upper() not in ("OFF", "0", "FALSE", "NO")
if "--without-sndfile" in sys.argv:
    sys.argv.remove("--without-sndfile")

build_with_jack_support = False
build_with_pulseaudio_support = False
build_with_wasapi_support = sys.platform == "win32" and os.environ.get("ASIG_WITH_WASAPI", "ON").upper() not in (
    "OFF", "0", "FALSE", "NO"
)
if "--without-wasapi" in sys.argv:
    sys.argv.remove("--without-wasapi")
    build_with_wasapi_support = False
if "--use-wasapi" in sys.argv:
    sys.argv.remove("--use-wasapi")
    if sys.platform != "win32":
        raise RuntimeError("The WASAPI backend is supported on Windows only.")
    build_with_wasapi_support = True

build_with_asio_support = os.environ.get("ASIG_WITH_ASIO", "OFF").upper() in ("ON", "1", "TRUE", "YES")
if "--use-asio" in sys.argv:
    sys.argv.remove("--use-asio")
    build_with_asio_support = True
asio_sdk_root = os.environ.get("ASIO_SDK_ROOT", r"C:\ASIOSDK" if sys.platform == "win32" else "")
if build_with_asio_support:
    if sys.platform != "win32":
        raise RuntimeError("Native ASIO is supported on Windows only.")
    if not os.path.isfile(os.path.join(asio_sdk_root, "common", "iasiodrv.h")):
        raise RuntimeError(
            f"Native ASIO requires an SDK containing common/iasiodrv.h under {asio_sdk_root!r}. "
            "Set ASIO_SDK_ROOT to override the SDK location."
        )
require_portaudio_asio = os.environ.get("ASIG_REQUIRE_PORTAUDIO_ASIO", "OFF").upper() in ("ON", "1", "TRUE", "YES")
compile_externals = False
win_arch = platform.architecture()[0]

macros = []
extension_names = ["pyo._pyo"]
extra_macros_per_extension = [[]]

if "--use-double" in sys.argv:
    sys.argv.remove("--use-double")
    extension_names.append("pyo._pyo64")
    extra_macros_per_extension.append(
        [("USE_DOUBLE", None), ("ASIG_USE_DOUBLE", None)]
    )

if "--no-messages" in sys.argv:
    sys.argv.remove("--no-messages")
    macros.append(("NO_MESSAGES", None))

if "--compile-externals" in sys.argv:
    compile_externals = True
    sys.argv.remove("--compile-externals")
    macros.append(("COMPILE_EXTERNALS", None))

if "--debug" in sys.argv:
    sys.argv.remove("--debug")
    gflag = ["-g3", "-UNDEBUG"]
else:
    gflag = ["-g0", "-DNDEBUG"]

if "--fast-compile" in sys.argv:
    sys.argv.remove("--fast-compile")
    oflag = ["-O0"]
else:
    oflag = ["-O3"]

# Specific audio drivers source files to compile
ad_files = []
obj_files = []
libraries = []
if build_with_wasapi_support:
    macros.append(("USE_WASAPI", None))
    ad_files.append("ad_wasapi.c")
    libraries.extend(["ole32", "uuid", "avrt"])
if build_with_asio_support:
    macros.append(("USE_ASIO", None))
    ad_files.append("ad_asio.c")
    libraries += ["ole32", "advapi32", "user32"]

# Special flag to build without portaudio, portmidi and liblo deps.
if "--minimal" in sys.argv:
    sys.argv.remove("--minimal")
else:
    if "--without-portaudio" not in sys.argv and os.environ.get("ASIG_WITH_PORTAUDIO", "ON").upper() not in ("OFF", "0", "FALSE", "NO"):
        macros.append(("USE_PORTAUDIO", None))
        ad_files.append("ad_portaudio.c")
        libraries.append("portaudio")
    if "--without-portmidi" not in sys.argv and os.environ.get("ASIG_WITH_PORTMIDI", "ON").upper() not in ("OFF", "0", "FALSE", "NO"):
        macros.append(("USE_PORTMIDI", None))
        ad_files.append("md_portmidi.c")
        ad_files.append("midilistenermodule.c")
        libraries.append("portmidi")
    # liblo is optional; compilation/linking is probed by build_ext below.
    if "--without-osc" not in sys.argv and os.environ.get("ASIG_WITH_OSC", "ON").upper() not in ("OFF", "0", "FALSE", "NO"):
        macros.append(("USE_OSC", None))
        ad_files.append("osclistenermodule.c")
        obj_files.append("oscmodule.c")
        libraries.append("liblo" if sys.platform == "win32" else "lo")

for option in ("--without-portaudio", "--without-portmidi"):
    if option in sys.argv:
        sys.argv.remove(option)

if "--without-osc" in sys.argv:
    sys.argv.remove("--without-osc")

# libsndfile is selected by the compile/link probe; WAV file support is unconditional.

# Optional Audio / Midi drivers
if "--use-jack" in sys.argv:
    sys.argv.remove("--use-jack")
    build_with_jack_support = True
    macros.append(("USE_JACK", None))
    if "--jack-force-old-api" in sys.argv:
        sys.argv.remove("--jack-force-old-api")
        macros.append(("JACK_OLD_API", None))
    else:
        # Don't use the old API anymore
        macros.append(("JACK_NEW_API", None))
    ad_files.append("ad_jack.c")

if "--use-pulseaudio" in sys.argv:
    sys.argv.remove("--use-pulseaudio")
    if not sys.platform.startswith("linux"):
        raise RuntimeError("The PulseAudio backend is supported on Linux only.")
    build_with_pulseaudio_support = True
    macros.append(("USE_PULSEAUDIO", None))
    ad_files.append("ad_pulse.c")
    libraries.append("pulse")

if "--use-coreaudio" in sys.argv:
    sys.argv.remove("--use-coreaudio")
    macros.append(("USE_COREAUDIO", None))
    ad_files.append("ad_coreaudio.c")

# Source files
path = "src/engine"
files = [
    f
    for f in os.listdir(path)
    if not f.startswith("ad_") and not f.startswith("md_") and "listener" not in f
] + ad_files
source_files = [os.path.join(path, f) for f in files]

path = "src/objects"
files = [f for f in os.listdir(path) if "oscmodule" not in f] + obj_files

if compile_externals:
    source_files = (
        source_files + ["externals/externalmodule.c"] + [os.path.join(path, f) for f in files]
    )
else:
    source_files = source_files + [os.path.join(path, f) for f in files]

# The DSP directory also builds independently, without setuptools or Python.
source_files += [
    os.path.join("src", "asig", "src", name)
    for name in (
        "allocator.c",
        "arithmetic.c",
        "object.c",
        "chorus.c",
        "random.c",
        "record.c",
        "select.c",
        "sig.c",
        "sig_to.c",
        "var_port.c",
        "change.c",
        "control_rec.c",
        "control_read.c",
        "notein_rec.c",
        "notein_read.c",
        "randi.c",
        "randh.c",
        "choice.c",
        "rand_int.c",
        "rand_dur.c",
        "xnoise.c",
        "xnoise_midi.c",
        "xnoise_dur.c",
        "urn.c",
        "logi_map.c",
        "granulator.c",
        "looper.c",
        "granule.c",
        "particle.c",
        "particle2.c",
        "freeverb.c",
        "harmonizer.c",
        "hilbert.c",
        "panner.c",
        "pattern.c",
        "score.c",
        "call_after.c",
        "call_always.c",
        "pan.c",
        "s_panner.c",
        "s_pan.c",
        "switcher.c",
        "switch.c",
        "voice_manager.c",
        "mixer.c",
        "mixer_voice.c",
        "selector.c",
        "input.c",
        "lfo.c",
        "osc_bank.c",
        "noise.c",
        "pink_noise.c",
        "brown_noise.c",
        "input_buffer.c",
        "binaural.c",
        "vbap.c",
        "binaural_panner.c",
        "hrtf.c",
        "hrtf_data.c",
        "biquad.c",
        "biquadx.c",
        "biquada.c",
        "eq.c",
        "port.c",
        "tone.c",
        "atone.c",
        "dc_block.c",
        "allpass.c",
        "allpass2.c",
        "phaser.c",
        "vocoder.c",
        "svf.c",
        "svf2.c",
        "average.c",
        "reson.c",
        "resonx.c",
        "but_lp.c",
        "but_hp.c",
        "but_bp.c",
        "but_br.c",
        "complex_res.c",
        "moog_lp.c",
        "sine.c",
        "fast_sine.c",
        "sine_loop.c",
        "table_osc.c",
        "osc_loop.c",
        "osc_trig.c",
        "phasor.c",
        "pointer.c",
        "pointer2.c",
        "table_index.c",
        "lookup.c",
        "pulsar.c",
        "fm.c",
        "cross_fm.c",
        "blit.c",
        "rossler.c",
        "rossler_alt.c",
        "lorenz.c",
        "lorenz_alt.c",
        "chen_lee.c",
        "chen_lee_alt.c",
        "sum_osc.c",
        "super_saw.c",
        "rc_osc.c",
        "table_scale.c",
        "table_fill.c",
        "table_scan.c",
        "oscillator_table.c",
        "stream.c",
        "server.c",
        "table.c",
        "data_table.c",
        "trig_table_rec_time_stream.c",
        "table_rec_time_stream.c",
        "table_morph.c",
        "table_put.c",
        "trig_table_rec.c",
        "table_rec.c",
        "snd_table.c",
        "shared_table.c",
        "pad_synth_table.c",
        "new_table.c",
        "harm_table.c",
        "cheby_table.c",
        "hann_table.c",
        "sinc_table.c",
        "win_table.c",
        "para_table.c",
        "lin_table.c",
        "log_table.c",
        "cos_table.c",
        "cos_log_table.c",
        "curve_table.c",
        "exp_table.c",
        "atan_table.c",

        "table_read.c",
        "table_write.c",
        "matrix.c",
        "new_matrix.c",
        "matrix_rec.c",
        "matrix_morph.c",
        "matrix_rec_loop.c",
        "matrix_pointer.c",
        "multi_output.c",
        "mix.c",
        "input_fader.c",
        "output.c",
        "fft_kernel.c",
        "window.c",
        "fft.c",
        "ifft.c",
        "frame_delta.c",
        "frame_accum.c",
        "vectral.c",
        "cvl_verb.c",
        "spectrum.c",
        "ifft_matrix.c",
        "car_to_pol.c",
        "pol_to_car.c",
        "pv_stream.c",
        "pv_object.c",
        "pv_anal.c",
        "pv_verb.c",
        "pv_add_synth.c",
        "pv_transpose.c",
        "pv_gate.c",
        "pv_cross.c",
        "pv_mult.c",
        "pv_morph.c",
        "pv_filter.c",
        "pv_delay.c",
        "pv_buffer.c",
        "pv_shift.c",
        "pv_amp_mod.c",
        "pv_freq_mod.c",
        "pv_buf_loops.c",
        "pv_buf_tab_loops.c",
        "pv_mix.c",
        "pv_modulation.c",
        "pv_synth.c",
        "interpolation.c",
        "seqer.c",
        "clouder.c",
        "beater.c",
        "trig_burster.c",
        "trig.c",
        "seq.c",
        "cloud.c",
        "beat.c",
        "trig_burst.c",
        "beat_tap_stream.c",
        "beat_amp_stream.c",
        "beat_dur_stream.c",
        "beat_end_stream.c",
        "trig_burst_tap_stream.c",
        "trig_burst_amp_stream.c",
        "trig_burst_dur_stream.c",
        "trig_burst_end_stream.c",
        "midi_input.c",
        "ctl_scan.c",
        "ctl_scan2.c",
        "midictl.c",
        "bendin.c",
        "touchin.c",
        "programin.c",
        "midi_note.c",
        "notein.c",
        "notein_trig.c",
        "midi_adsr.c",
        "midi_del_adsr.c",
        "raw_midi.c",
        "midi_linseg.c",
        "metro.c",
        "trig_env.c",
        "print.c",
        "snap.c",
        "interp.c",
        "samp_hold.c",
        "track_hold.c",
        "compare.c",
        "between.c",
        "denorm.c",
        "db_to_a.c",
        "a_to_db.c",
        "scale.c",
        "cents_to_transpo.c",
        "transpo_to_cents.c",
        "m_to_f.c",
        "f_to_m.c",
        "m_to_t.c",
        "resample.c",
        "wg_verb.c",
        "st_reverb.c",
        "st_rev.c",


        "trig_rand_int.c",
        "trig_rand.c",
        "trig_choice.c",
        "trig_func.c",
        "trig_linseg.c",
        "trig_expseg.c",
        "trig_xnoise.c",
        "trig_xnoise_midi.c",
        "counter.c",
        "thresh.c",
        "percent.c",
        "timer.c",
        "iter.c",
        "count.c",
        "next_trig.c",
        "trig_val.c",

        "follower.c",
        "follower2.c",
        "z_cross.c",
        "yin.c",
        "centroid.c",
        "attack_detector.c",
        "peak_amp.c",
        "rms.c",
        "math_sin.c",
        "math_cos.c",
        "math_tan.c",
        "math_abs.c",
        "math_sqrt.c",
        "math_log.c",
        "math_log10.c",
        "math_log2.c",
        "math_pow.c",
        "math_atan2.c",
        "math_floor.c",
        "math_ceil.c",
        "math_round.c",
        "math_tanh.c",
        "math_exp.c",
        "math_div.c",
        "math_sub.c",
        "band_splitter.c",
        "four_band.c",
        "multi_band.c",
        "compress.c",
        "gate.c",
        "balance.c",
        "expand.c",
        "convolve.c",
        "ir_win_sinc.c",
        "ir_average.c",
        "ir_pulse.c",
        "ir_fm.c",
        "delay.c",
        "s_delay.c",
        "waveguide.c",
        "allpass_wg.c",
        "delay1.c",
        "smooth_delay.c",
        "disto.c",
        "clip.c",
        "mirror.c",
        "wrap.c",
        "degrade.c",
        "min.c",
        "max.c",
        "fader.c",
        "adsr.c",
        "linseg.c",
        "expseg.c",
    )
]

for macro, source in (("USE_PORTAUDIO", "portaudio_backend.c"), ("USE_PORTMIDI", "portmidi_backend.c")):
    if any(name == macro for name, _ in macros):
        source_files.append(os.path.join("src", "asig", "src", source))

if build_with_pulseaudio_support:
    source_files.append("src/asig/src/pulse_backend.c")

if build_with_wasapi_support:
    source_files.append("src/asig/src/wasapi_backend.c")

if build_with_asio_support:
    source_files.append("src/asig/src/asio_backend.cpp")

if build_with_jack_support:
    source_files.append("src/asig/src/jack_backend.c")

if any(name == "USE_OSC" for name, _ in macros):
    source_files += ["src/asig/src/osc_receiver.c", "src/asig/src/osc_receive.c", "src/asig/src/osc_send.c", "src/asig/src/osc_list_receiver.c", "src/asig/src/osc_list_receive.c", "src/asig/src/osc_message.c", "src/asig/src/osc_data_send.c", "src/asig/src/osc_data_receive.c"]

source_files += ["src/asig/src/soundfile.c", "src/asig/src/wav_file.c", "src/asig/src/sndfile_file.c", "src/asig/src/sf_player.c", "src/asig/src/sf_marker_shuffler.c", "src/asig/src/sf_marker_looper.c", "src/asig/src/sf_marker_shuffle.c", "src/asig/src/sf_marker_loop.c", "src/asig/src/sf_play.c"]

# Platform-specific build settings for the pyo extension(s).
if sys.platform == "win32":
    pkgs_3rdpary = {
        # package flags: (include, lib, bin)
        "FLAC": (False, False, True),
        "liblo": (True, True, True),
        "ogg": (False, False, True),
        "sndfile": (True, True, True),
        "vorbis": (False, False, True),
        "opus": (False, False, True),
        "portaudio": (True, True, True),
        "portmidi": (True, True, True),
        "libmp3lame": (False, False, True),
        "mpg123": (False, False, True),
    }
    # We can't use relative path fot vcpkg because the build system copies the entire repo
    # in a temp folder and build from there. VCPKG_ROOT should be defined to build on a user computer.
    vcpkg_root = os.environ.get(
        "VCPKG_ROOT", os.environ.get("VCPKG_INSTALLATION_ROOT", r"C:\Users\belan\git\vcpkg")
    )
    vcpkg_packages_root = os.environ.get(
        "VCPKG_PACKAGES_ROOT", os.path.join(vcpkg_root, "installed")
    )
    vcpkg_triplet = os.environ.get("VCPKG_DEFAULT_TRIPLET", "x64-windows")
    msys2_mingw_root = os.environ.get("MSYS2_MINGW_ROOT", r"C:\msys64\mingw64")

    include_dirs = ["include"]
    library_dirs = []
    binary_dirs = []

    if win_arch == "32bit":
        print("setup.py is no more configured to compile on 32-bit windows.")
        sys.exit()
    else:
        # newer vcpkg stores unified deps in root/installed/triplet/(include|bin|lib)
        vcpkg_shared_base = os.path.join(vcpkg_packages_root, vcpkg_triplet)
        include_dirs.append(os.path.join(vcpkg_shared_base, "include"))
        library_dirs.append(os.path.join(vcpkg_shared_base, "lib"))
        binary_dirs.append(os.path.join(vcpkg_shared_base, "bin"))
        include_dirs.extend(
            [
                os.path.join(msys2_mingw_root, "include"),
                "include",
            ]
        )

        # Soundfile backend linkage is selected after probing.

elif sys.platform == "darwin":
    # package flags: (include, lib)
    pkgs_3rdpary = {
        "flac": (False, True),
        "liblo": (True, True),
        "libogg": (False, True),
        "libsndfile": (True, True),
        "libvorbis": (False, True),
        "opus": (False, True),
        "portaudio": (True, True),
        "portmidi": (True, True),
        "lame": (False, True),
        "mpg123": (False, True),
    }

    mac_arch = arch = platform.machine()
    if mac_arch == "arm64":
        brew_opt_root = "/opt/homebrew/opt"
    else:
        brew_opt_root = "/usr/local/opt"
    brew_opt_root = os.environ.get("BREW_OPT_ROOT", brew_opt_root)

    include_dirs = ["include"]
    library_dirs = []

    # Check for pyenv on macOS
    pyenv_include_dir = None
    pyenv_library_dir = None
    try:
        pyenv_prefix = subprocess.check_output(["pyenv", "prefix"], text=True).strip()
        if pyenv_prefix:
            py_version = f"{sys.version_info.major}.{sys.version_info.minor}"
            pyenv_include_dir = os.path.join(pyenv_prefix, "include", f"python{py_version}")
            pyenv_library_dir = os.path.join(pyenv_prefix, "lib")
    except (subprocess.CalledProcessError, FileNotFoundError):
        # pyenv not installed or not active, continue without pyenv paths
        pass

    if pyenv_include_dir and os.path.isdir(pyenv_include_dir):
        include_dirs.insert(0, pyenv_include_dir)
    if pyenv_library_dir and os.path.isdir(pyenv_library_dir):
        library_dirs.insert(0, pyenv_library_dir)

    for pkg, (want_include, want_lib) in pkgs_3rdpary.items():
        pkg_dir = os.path.join(brew_opt_root, pkg)
        if not os.path.isdir(pkg_dir):
            continue
        if want_include:
            include_dirs.append(os.path.join(pkg_dir, "include"))
        if want_lib:
            library_dirs.append(os.path.join(pkg_dir, "lib"))
else:
    pyenv_include_dir = None
    pyenv_library_dir = None
    try:
        pyenv_prefix = subprocess.check_output(["pyenv", "prefix"], text=True).strip()
        if pyenv_prefix:
            py_version = f"{sys.version_info.major}.{sys.version_info.minor}"
            pyenv_include_dir = os.path.join(pyenv_prefix, "include", f"python{py_version}")
            pyenv_library_dir = os.path.join(pyenv_prefix, "lib")
    except (subprocess.CalledProcessError, FileNotFoundError):
        # pyenv not installed or not active, continue without pyenv paths
        pass

    include_dirs = ["include", "/usr/include", "/usr/local/include"]
    if pyenv_include_dir and os.path.isdir(pyenv_include_dir):
        include_dirs.insert(0, pyenv_include_dir)

    libraries += ["rt"]
    library_dirs = ["/usr/lib", "/usr/local/lib"]
    if pyenv_library_dir and os.path.isdir(pyenv_library_dir):
        library_dirs.insert(0, pyenv_library_dir)

    if build_with_jack_support:
        libraries.append("jack")

# Explicit PortAudio dependencies take precedence over system/vcpkg packages.
portaudio_root = os.environ.get("PORTAUDIO_ROOT")
if portaudio_root:
    if not os.path.isfile(os.path.join(portaudio_root, "include", "portaudio.h")):
        raise RuntimeError("PORTAUDIO_ROOT must supply include/portaudio.h.")
    if not any(os.path.isfile(os.path.join(portaudio_root, "lib", name)) for name in (
        "portaudio.lib", "libportaudio.dll.a", "libportaudio.a", "libportaudio.so", "libportaudio.dylib",
    )):
        raise RuntimeError("PORTAUDIO_ROOT must supply a PortAudio library in lib/.")
    include_dirs.insert(0, os.path.join(portaudio_root, "include"))
    library_dirs.insert(0, os.path.join(portaudio_root, "lib"))
if build_with_asio_support:
    include_dirs.append(os.path.join(asio_sdk_root, "common"))

# Platform-specific data files
dlls = []
data_files = []
if sys.platform == "win32":
    for bind in binary_dirs:
        dlls.extend(glob.glob(os.path.join(bind, "*.dll")))
    dlls = [item for item in dlls if "FLAC++" not in item]  # Lame: remove this manually
    dlls.extend(glob.glob(os.path.join(msys2_mingw_root, "bin", "lib*pthread*.dll")))
    if portaudio_root:
        selected_dll = os.path.join(portaudio_root, "bin", "portaudio.dll")
        if not os.path.isfile(selected_dll):
            raise RuntimeError("PORTAUDIO_ROOT must supply bin/portaudio.dll on Windows.")
        dlls = [item for item in dlls if os.path.basename(item).lower() != "portaudio.dll"]
        dlls.append(selected_dll)
elif sys.platform == "darwin":
    if "bdist_wheel" in sys.argv:
        dylibs = []
        for bind in library_dirs:
            dylibs.extend(glob.glob(os.path.join(bind, "*.dylib")))
        dylibs = [dylib for dylib in dylibs if not os.path.islink(dylib)]
        dylibs = [
            os.path.relpath(dylib)
            for dylib in dylibs
            if "FLAC++" not in dylib and "portaudiocpp" not in dylib
        ]
        data_files = (("/pyo", dylibs),)

include_dirs.append(os.path.join("src", "asig", "src"))
libraries += ["m"]
extra_compile_args = (
    ["-Wno-strict-prototypes", "-Wno-strict-aliasing", "-Wno-incompatible-pointer-types"]
    + oflag
    + gflag
)

extensions = []
for extension_name, extra_macros in zip(extension_names, extra_macros_per_extension):
    extensions.append(
        Extension(
            extension_name,
            source_files,
            libraries=libraries,
            library_dirs=library_dirs,
            include_dirs=include_dirs,
            extra_compile_args=extra_compile_args,
            extra_link_args=(["-static-libgcc"] + (["-static-libstdc++"] if build_with_asio_support else []))
            if sys.platform == "win32" else [],
            define_macros=macros + extra_macros,
        )
    )

if compile_externals:
    include_dirs.append("externals")
    os.system("cp externals/external.py pyo/lib/")

# Copy dlls to package to pyo folder
if sys.platform == "win32":
    for dll in dlls:
        shutil.copy(dll, "pyo/")

setup(
    ext_modules=extensions,
    cmdclass={"build_ext": PrecisionBuildExt},
    # To install files outside the package (third-party libs).
    data_files=data_files,
)

if compile_externals:
    os.system("rm pyo/lib/external.py")

if sys.platform == "win32" and os.path.isfile("setup.cfg"):
    os.remove("setup.cfg")

# Remove packaged dlls from pyo folder
if sys.platform == "win32":
    for dll in dlls:
        try:
            os.remove(os.path.join("pyo", os.path.basename(dll)))
        except FileNotFoundError:
            # Another build may already have removed this shared staging file.
            pass
