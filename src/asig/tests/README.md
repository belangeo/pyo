# Native tests

asig's documented behavior is the test contract. The native suite does not carry
another DSP implementation or depend on a legacy pyo installation. Expected
results come from mathematics, explicit event timelines, signal properties and
ownership rules.

## Organization

- `unit/test_<processor>.c` contains a focused behavior unit for one processor.
  CMake discovers these files and registers `unit.<processor>` in CTest.
- `unit_expectations.json` describes the expectation of each direct unit.
- `contract_expectations.json` and `contract_units.cmake` expose existing useful
  lifecycle, callback, protocol and storage checks as named processor units.
  These reuse the relevant suite fixtures instead of duplicating them.
- `test_*.c` retains broader scheduling, lifetime, allocation-failure, boundary,
  wire-format and integration checks. Running one of these programs without an
  argument runs its complete suite. Programs used by contract registrations also
  accept their processor name to select the registered case.
- `test_support.h` supplies small borrowed-stream fixtures and precision-aware
  numerical assertions. It contains no DSP oracle.
- `benchmark_cache_layout.c` is a diagnostic timing program, separate from the
  correctness suite.

The configuration check in `check_processor_coverage.cmake` requires every public
`asig_<processor>_process` entry point to have a direct unit or an explicit
contract registration. Optional OSC units are declared even when liblo is
unavailable; CTest registers them when their supporting targets are built.
Tables, allocation objects and other supporting APIs have additional units and
retained storage tests beyond that processing-entry-point inventory.

On Windows, `wasapi_backend` uses simulated COM endpoints with real Windows
threads and events. It verifies IAudioClient3 periods, legacy shared fallback,
exclusive native format selection and alignment retries, PCM bytes, capture
offsets/overruns/silence, callback stop, rejected callback close, allocation
failures, device invalidation, and COM release on its owning thread.
`wasapi_validation` checks the public API without opening hardware. Physical
shared/exclusive tests are enabled only with `ASIG_TEST_WASAPI=ON` and require a
default playback device accepting 48000 Hz in both modes.

## Expectations

Numerical units use recognizable landmarks: scalar functions, frequency/MIDI
conversion, table positions, envelope endpoints, filter passbands and stopbands,
DC spectra, and impulse/step responses. Event units assert sample positions,
held values and completion pulses. Random processors are checked through bounds,
variation, pool membership and spectral properties rather than frozen RNG words.

Stateful processors also exercise block partitioning: the same input rendered in
17-sample blocks must agree with sample-at-a-time rendering under fixed controls.
These checks require nonzero output. They test continuity across block boundaries
and supplement the numerical landmarks, not a second implementation of the DSP.
Block-latched controls and one-shot stopping are tested according to their own
contracts rather than assuming every operation is partition-independent.

Views are tested with live producers, distinguishable output channels and
independent arithmetic. Storage and protocol checks cover copied versus borrowed
inputs, guards, failed-update rollback, callbacks and destruction order.
Assertions remain enabled in Release builds. Shared fixtures that create files
or local sockets are serialized through CTest resource locks where required.

## Run

From the repository root:

```sh
cmake -S src/asig -B build-asig-f32 -DCMAKE_BUILD_TYPE=Release
cmake --build build-asig-f32 --parallel
ctest --test-dir build-asig-f32 --output-on-failure

cmake -S src/asig -B build-asig-f64 -DCMAKE_BUILD_TYPE=Release -DASIG_USE_DOUBLE=ON
cmake --build build-asig-f64 --parallel
ctest --test-dir build-asig-f64 --output-on-failure
```

Run only processor units with `ctest --test-dir build-asig-f32 -L unit`, or one
processor with `ctest --test-dir build-asig-f32 -R '^unit\.average$'`.
OSC round trips need permission to bind localhost UDP sockets. Audio/MIDI hardware
tests remain opt-in through the environment flags described in the library README.

For memory and undefined-behavior checks, configure a separate build with
`-DASIG_SANITIZE=ON -DCMAKE_BUILD_TYPE=Debug`. Both precisions are supported.

## Add or update a test

Choose an observable expectation before writing the test. Prefer a known value,
a short event sequence, a transfer-function property or a conservation rule.
Exercise state changes and invalid inputs when they are material to that API.
Use meaningful tolerances for the chosen precision.

Add a direct unit file and describe it in `unit_expectations.json`, or extend a
relevant retained contract and its explicit registration. Check both precisions.
When an intended behavior changes, update the expectation and its explanation;
do not capture fresh output from the implementation and call it an oracle.


## Windows ASIO simulations

With `ASIG_WITH_ASIO=ON` and an external `ASIO_SDK_ROOT`, `asio_backend` uses a
fake IASIO COM driver with the real STA worker, Windows events and callback
dispatch. It verifies PCM/float conversion in both byte orders, planar routing,
buffer/rate rejection, worker ownership, callback stop/destruction guards,
clock invalidation and cleanup after partial open/start failures. No driver
registration or physical playback is required. `TEST_ASIO=ON` selects the
installed C API consumer; enable a C++ linker for static linking.

`portaudio_backend` additionally checks host/device mismatches, ASIO's refusal
to clamp channels, unsupported formats and negotiated-rate mismatches. When
ASIO extensions are detected it also exercises owned selector arrays, exact
selector counts and invalid/duplicate hardware channel indexes.
