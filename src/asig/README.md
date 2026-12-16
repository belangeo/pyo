# asig

A C99 digital signal processing library for building audio engines, synthesizers,
effects and offline renderers. asig is pyo's DSP core, extracted from its Python
integration.

The library provides oscillators, filters, envelopes, effects, spectral processing,
sample playback, tables, matrices and block-based stream scheduling. Objects have
explicit lifetimes, configurable allocation and host-controlled processing. The
same API supports float and double sample precision.

Optional components provide audio, MIDI, OSC and soundfile I/O. The DSP core can
be used independently of device backends.

## Build

Requirements: CMake 3.16 or newer and a C99 compiler. Optional device backends
require a compiler with C11 support.

Run these commands from the asig repository root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

This builds static and shared libraries, tests, examples and benchmarks.

Common configuration options:

| Option | Default | Purpose |
| --- | --- | --- |
| `ASIG_USE_DOUBLE` | `OFF` | Use double-precision samples instead of float. |
| `BUILD_TESTING` | `ON` | Build the test programs. |
| `ASIG_BUILD_EXAMPLES` | `ON` | Build examples and the benchmark. |
| `ASIG_SANITIZE` | `OFF` | Enable AddressSanitizer and UndefinedBehaviorSanitizer on supported compilers. |

For example, to build double-precision libraries without tests or examples:

```sh
cmake -S . -B build-double -DASIG_USE_DOUBLE=ON \
    -DBUILD_TESTING=OFF -DASIG_BUILD_EXAMPLES=OFF
cmake --build build-double --config Release --parallel
```

Use separate build and installation directories for each precision.

## Optional dependencies

Available dependencies are detected automatically. Set the corresponding option
to `OFF` to disable a component.

| Dependency | CMake option | Adds |
| --- | --- | --- |
| libsndfile | `ASIG_WITH_SNDFILE` | Soundfile formats beyond built-in WAV support. |
| PortAudio | `ASIG_WITH_PORTAUDIO` | Audio input and output. |
| PortMidi | `ASIG_WITH_PORTMIDI` | MIDI input and output. |
| JACK | `ASIG_WITH_JACK` | JACK audio and MIDI. |
| libpulse | `ASIG_WITH_PULSEAUDIO` | PulseAudio playback and capture on Linux. |
| Windows SDK | `ASIG_WITH_WASAPI` | Native shared/exclusive WASAPI playback and capture on Windows. |
| liblo | `ASIG_WITH_OSC` | OSC messaging. |

WAV reading and writing remain available without libsndfile.

### Native Windows audio

WASAPI is enabled by default on Windows and has no PortAudio or third-party
dependency. It builds as separate `asig_wasapi_static` and `asig_wasapi_shared`
targets; include `wasapi_backend.h`. Other platforms do not build or link Windows
sources. Set `ASIG_WITH_WASAPI=OFF` to exclude this component explicitly.

Zero-initialize `asig_wasapi` and `asig_wasapi_config`, configure an `asig_server`,
and call `asig_wasapi_open`, `asig_wasapi_activate`, `asig_wasapi_deactivate`, and
`asig_wasapi_close`. Keep the server, graph, allocator, and optional hook context
alive through close. All COM audio interfaces belong to one event-driven MMCSS
worker thread. Control-thread deactivation waits for rendering to finish;
deactivation inside a callback requests stopping, and callback close is rejected.

`ASIG_WASAPI_SHARED` mixes with other applications. It tries
`IAudioClient3::InitializeSharedAudioStream` with a supported engine period,
rounding `period_frames` to the device's granularity. Zero selects the smallest
period. Unsupported formats/interfaces or a locked engine fall back to standard
shared WASAPI with Windows format conversion. The renderer's sample rate and DSP
block size remain unchanged. Use `asig_wasapi_get_info` to inspect the actual
period, buffer size, wire format, and whether IAudioClient3 was used; a small
period is not a guarantee of end-to-end latency.

`ASIG_WASAPI_EXCLUSIVE` requires exclusive device access and a supported native
float/PCM format at the exact configured rate. Unsupported rates, exclusive access
denied by Windows settings, or devices already in use cause failure, without
resampling or shared-mode fallback. This path bypasses the Windows mixer; integer
devices still require quantizing/clipping float DSP output. The backend adds no
dither, and does not promise arbitrary source material will remain bit-identical
through DSP or downstream hardware processing. Close releases exclusive ownership.

`asig_wasapi_enumerate` returns UTF-8 endpoint IDs and friendly names. Set
`input_device` and `output_device` to those IDs, or leave them NULL for the default
multimedia endpoints. These IDs are independent of PortAudio indexes. Set
`input_channels` to enable capture; offsets select physical channels. Capture is
buffered because separate input/output devices may have independent clocks:
underruns insert silence and overruns discard oldest frames. Device invalidation
marks the driver unusable and invokes the optional failure hook once; close and
reopen from the host control thread.

For an installed CMake consumer:

```cmake
find_package(asig CONFIG REQUIRED COMPONENTS WASAPI)
target_link_libraries(my_app PRIVATE asig::asig_wasapi_shared)
```

`wasapi_sine --devices` lists playback endpoints. `wasapi_sine --seconds 1`
plays a quiet tone using shared mode; add `--exclusive` to request exclusive mode.
The default native tests use simulated COM devices and need no audio hardware.
Set `ASIG_TEST_WASAPI=ON` to run the additional physical shared/exclusive lifecycle
tests against a default playback device supporting 48000 Hz.

## Test

```sh
ctest --test-dir build -C Release --output-on-failure
```

Processor units assert mathematical, event, signal and ownership contracts.
Legacy implementations and frozen migration samples are not part of the native
suite. See the [test guide](tests/README.md) for per-processor expectations,
coverage checks, both precisions and sanitizer builds.

The default tests need no audio hardware or external test framework. Live device
integration tests are opt-in through `ASIG_TEST_JACK`, `ASIG_TEST_PULSEAUDIO` and
`ASIG_TEST_PORTMIDI`.

`benchmark_cache_layout` compares ordinary and padded state storage in selected
processors, checking identical output while alternating the timing order. For
example, `./build/benchmark_cache_layout bandsplit 1024 0 4 --packed-reference`
compares scalar-Q filtering with 1024 bands against the original packed state.
Build in Release mode for useful timing results. See the
[cache-layout audit](docs/cache-layout-audit.md) for measured cases, argument
details and limitations.

## Run examples

```sh
./build/sine
./build/render_chain output.wav
```

`sine` processes an oscillator block and prints a sample. `render_chain` writes
a two-second stereo WAV file using oscillators and a chorus effect. Neither
requires an audio device. More programs are in [examples/](examples/), including
live audio examples for enabled device backends.

With a multi-configuration generator, executables are under `build/Release/`.

## Install and use

```sh
cmake --install build --config Release --prefix /path/to/install
```

In a consuming CMake project:

```cmake
find_package(asig CONFIG REQUIRED)
add_executable(my_app main.c)
target_link_libraries(my_app PRIVATE asig::asig_shared)
```

Pass `-DCMAKE_PREFIX_PATH=/path/to/install` when configuring the consumer.
Use `asig::asig_static` for static linking. Include `asig.h` for the complete API
or an individual processor header. Exported targets propagate the selected sample
precision; manual builds must define `ASIG_USE_DOUBLE` consistently when using
double-precision libraries.

Initialize objects before use, keep connected providers alive, and destroy objects
when finished. Serialize graph edits and destruction with processing. Public
headers document each function's inputs, ownership and processing requirements.

## Documentation and layout

Library sources and headers are in [src/](src/), tests in [tests/](tests/), and
CMake support modules in [cmake/](cmake/).

To generate the API reference with Doxygen installed:

```sh
./build_docs.sh
```

Open `build-docs/html/index.html` after generation. The reference opens with a
data structure glossary grouped by category, with links to each type's API.

## License

[ISC](LICENSE). Copyright (c) 2026 Olivier Belanger.


## Optional Windows ASIO

Native ASIO is a separate opt-in component, independent of PortAudio and the C DSP core:

```powershell
cmake -S src/asig -B build/asig-asio -DASIG_WITH_ASIO=ON
cmake --build build/asig-asio --config Release --parallel
ctest --test-dir build/asig-asio -C Release --output-on-failure -R asio_backend
```

The SDK root defaults to `C:/ASIOSDK` on Windows and must contain
`common/iasiodrv.h`. Override it with `-DASIO_SDK_ROOT=C:/deps/ASIOSDK`.
A C++11 bridge uses the
driver's COM interface without compiling/installing SDK sources. The public API
is C (`asio_backend.h`); installed consumers request the `ASIO` component and
link `asig::asig_asio_static` or `asig::asig_asio_shared`. Static consumers need
a C++ linker. Core-only builds do not enable C++ or link ASIO dependencies.

The native driver owns a dedicated STA control worker, supports arbitrary
multichannel selectors, and requires the exact configured sample rate and
buffer size. Reset/clock notifications invalidate the stream; inspect status
and close/reopen rather than continuing with a stale DSP graph. One native
driver may be open per backend library instance. Driver callbacks can request
stop; close/destruction must happen on the host control thread.

The existing PortAudio backend independently supports ASIO planar callbacks,
strict host/device matching, exact rates and optional channel selectors.
`ASIG_REQUIRE_PORTAUDIO_ASIO=ON` requires linked ASIO extensions; ordinary
PortAudio packages that omit ASIO remain supported without that flag.
`asig_portaudio_has_asio()` reports extension support, not installed drivers.

Choose appropriate Steinberg GPLv3 or proprietary SDK terms before enabling
either path. Dynamic COM loading is not a licensing exemption. The project
does not change its licenses or redistribute SDK sources or hardware drivers.
See [Windows ASIO documentation](../../documentation/source/asio.rst) for
dependency builds, pyo usage and validation limits.
