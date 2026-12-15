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
| liblo | `ASIG_WITH_OSC` | OSC messaging. |

WAV reading and writing remain available without libsndfile.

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
