# asig extraction status and migration sequence

## License

The standalone asig module uses the ISC license, with
`Copyright (c) 2026 Olivier Belanger`. `LICENSE` contains the complete terms,
and native sources, headers and reference tests carry the same notice. CMake
installs the license alongside the standalone library distribution.

## Module naming and build interface

The standalone native library is named **asig** and lives in `src/asig`.
Its umbrella header is `asig.h`; public C types/functions use the `asig_`
prefix, and constants, header guards and build options use `ASIG_`.
CMake builds `asig_static`/`asig_shared` and installs `asigConfig.cmake`;
consumers use `find_package(asig CONFIG REQUIRED)` and link
`asig::asig_static` or `asig::asig_shared`.
The Python binding helpers are `include/asigmodule.h` and
`src/engine/asigmodule.c`. The Python package and extension names remain
`pyo`, `pyo64`, `_pyo` and `_pyo64`.

## JACK driver extraction

The optional `jack_backend.h/c` owns JACK client/port lifecycle, negotiation, interleaved/planar
conversion, short MIDI input/output, bounded scheduling, transport dispatch, and connection/name
operations. `src/engine/ad_jack.c` now translates Python settings and supplies render/MIDI/transport
hooks to that implementation. Other audio drivers remain in pyo. CMake exports a separate `JACK`
component; `setup.py --use-jack` compiles the same source for pyo and pyo64.

`examples/jack_sine.c` is a standalone real-time host. Explicit dummy-server integration tests cover
both directions of audio with offsets, MIDI ordering and short message sizes, reopen/cleanup, and
live block-size changes. The Python integration test covers recording, MIDI loopback, stop/restart,
and reboot. Live dimension changes now silence the driver instead of mutating dimensions of existing
allocations. Idle MIDI buffers are cleared each cycle, failed output reservations cannot be dereferenced,
short incoming messages are bounds checked, and all partial open failures close their clients.
Shutdown notifications defer Python cleanup instead of closing a client inside its JACK callback.

## PulseAudio driver

`pulse_backend.h/c` adds optional Linux playback/capture through libpulse. It owns the threaded
mainloop, connection and stream lifecycle, fixed block conversion, capture ring, cork/flush controls,
and failure notifications. The renderer dimensions remain fixed; PulseAudio performs device-side
resampling. The `PULSEAUDIO` CMake component has no effect on core-only consumers or the JACK component.
`examples/pulse_sine.c` runs without Python. `src/engine/ad_pulse.c` adapts pyo rendering, capture,
recording, and failure cleanup to the same driver, selected using `audio="pulseaudio"` after building
with `--use-pulseaudio`. Both precisions expose `withPulseAudio()`.

Null-sink tests validate actual playback/capture, different renderer rates and non-power-of-two block
sizes, offsets, control-thread and callback stop, restart, reopening, and connection failure. Python
integration adds Input capture, WAV recording, reboot, and cleanup after remote PulseAudio termination.
PulseAudio has no MIDI transport; pyo's separate PortMidi implementation remains available.

## PortAudio and PortMidi device backends

The portable audio and MIDI implementations now live in `portaudio_backend.h/c` and
`portmidi_backend.h/c`. Native code owns device selection, initialization leases, callback buffer
conversion, stream lifecycle, timestamped MIDI/SysEx, input filtering, bounded reads, and independent
MIDI polling. `backend_thread.h` contains private platform synchronization helpers. Public examples
and separately exported `PORTAUDIO`/`PORTMIDI` CMake components work without Python.

Pyo's `ad_portaudio.c`, `md_portmidi.c`, and `midilistenermodule.c` now adapt Python arguments,
callbacks, queries, and object lifetimes to those native APIs. All runtime vendor device calls are in
asig. Development-library probing controls the optional `USE_PORTAUDIO`/`USE_PORTMIDI` binding switches;
explicit options/environment switches independently disable either component. SDK absence no longer
prevents unrelated parts of pyo from building.

The native suites cover simulated vendor lifecycle/error paths in both precisions. Optional private
ALSA/PulseAudio integration tests exercise real playback/capture, scheduled MIDI notes, controllers,
SysEx, concurrent independent clients, queries during rendering, and callback stop/restart. Device
query descriptors are consumed before releasing their initialization lease. MIDI handles close before
the final shared library/timer lease is released, and read errors terminate bounded traversals.

## Current milestone

Completed: independent build and allocator override; Chorus, Sine, arithmetic,
stream scheduling and server rendering; DataTable storage and numerical edits,
TableRead playback/triggers, and TableWrite recording; NewMatrix storage/edits,
MatrixRec recording/triggers, and MatrixPointer reading; multiple-output FFT,
IFFT, CarToPol, and PolToCar, split-radix kernels and window generation; PVAnal,
PVVerb, PVSynth and the shared PV frame/scheduling boundary; Metro, TrigEnv,
shared interpolation and trigger-output views; optional liblo discovery and
OscReceive and its shared receiver; their Python adapters;
independent C suites and Python characterization fixtures. The C-only
`render_chain` program renders a Sine LFO → Sine carrier → Chorus graph into a
stereo WAV. The `tables` example records samples into a DataTable and replays
that shared storage with TableRead.

The NewMatrix, MatrixRec, and MatrixPointer review slice is accepted. The plain
FFT/FFTMain, IFFT, CarToPol, and PolToCar slice is **reviewed and accepted
(2026-11-30)**, including its multiple-output ownership model and FFT/window
helpers. Other oscillators/processors and remaining device/file/network adapters
remain pending. PVAnal → PVVerb → PVSynth and the shared PyoPVObject/PVStream
boundary are **reviewed and accepted (2026-11-30)**, including the legacy bridge,
callback safeguards and source/control lifetime corrections. The remaining PV
processors are extracted in a separate implementation/review boundary below (2026-12-08). Metro and TrigEnv now prototype trigger timing and completion chaining. This
slice is **implemented; awaiting review** before further trigger ports.
The optional OSC build pattern and OscReceive/shared receiver are **reviewed and
accepted (2026-12-01)**. The remaining `oscmodule.c` objects and typed-message helpers are reviewed and
accepted (2026-12-06); OscListener remains planned in its separate engine source.

Review points established by this slice:

- Plain public C structs, a build-selected sample typedef, cached mode dispatch.
- Sine scalar controls preserve the original double-to-sample conversion points.
- Object processing frame counts and loop indices use `int`, matching the
  validated positive native buffer size. Arithmetic kernels accept `int` frame
  counts too. Allocation sizes, byte counts and checked buffer offsets retain
  `size_t` where needed.
- Concrete processors own their stream, output buffer, parameters and dispatch,
  using a shared audio-object base. Hosts only connect/configure them; the server
  owns registry/scratch storage. Source connections borrow provider streams.
- Migrated Python bindings hold server/stream and connected-source lifetime
  references. Scalars, parameter modes, rate, block size, output and dispatch
  live only in native state; Python properties read/write that state.
- The native server owns base rate/block size and current/previous resampling
  factors. Native constructors snapshot its effective configuration without
  Python getter calls or dependence on subsequent resampling-block changes.
- Object destruction unregisters its stream; server destruction clears registration
  links. Keep connected source objects alive while consumers use them.
- Live mutation semantics, block counters and synchronous stop/lifetime hooks.
- Existing float output, gain-ramp order, Python callbacks and GIL boundaries.
- A zero padding sample fixes Chorus's inherited rounded-endpoint read without
  adding a per-sample branch or changing defined numerical results.

## Source readability

Follow the repository guidelines in `AGENTS.md` when adding or migrating code.
Keep one object per header/source pair, including base objects; each concrete
processor or table has its own files. For formatting,
separate function groups with blank lines, keep signatures shorter than 120
characters on one line, and otherwise put one parameter on each line. Function
calls exceeding 120 characters put exactly one argument on each continuation
line. Put code
block opening braces on their own line (Allman style) and leave a blank line
after completed blocks. Keep attached clauses and declaration trailers together;
data initializer lists retain their existing layout. List enum
values on separate lines and place concise single-line comments before type,
macro and other significant declarations. Annotate each `#endif` with a trailing `//` comment containing its
matching condition label, without repeating the directive. Keep header-guard
`#ifndef`/`#define` lines consecutive without explanatory comments, and surround
include blocks with blank lines. Separate local asig headers from standard-library
headers with a blank line, preserving include order. Keep conditional bodies on separate lines. The current asig sources and migrated bindings use these conventions;
formatting changes preserve the numerical code and frozen reference tokens.

## Objects excluded from algorithm ports to asig

The following objects and families will remain in pyo. Their algorithms are
excluded from the asig migration backlog and completion criteria. Expr and MML
now use the shared native infrastructure described in their integration slice below.

| Objects / family | Existing Python module(s) |
|---|---|
| Entire SLMap family | `pyo/lib/_maps.py` |
| Scope | `src/objects/analysismodule.c`, `pyo/lib/analysis.py` |
| All UI widgets | `pyo/lib/_tkwidgets.py`, `pyo/lib/_widgets.py`, `pyo/lib/_wxwidgets.py`, `pyo/lib/wxgui.py` |
| All event objects | `pyo/lib/events.py` |
| Expr | `pyo/lib/expression.py` |
| MML and MMLParser | `pyo/lib/mmlmusic.py` |

Expr evaluation and MML sequencing remain in `src/objects/exprmodule.c` and
`src/objects/mmlmodule.c`; parsing and Python dependencies also remain in pyo.
No standalone asig Expr or MML algorithm implementation is planned.

Adapt these native objects, including Expr's producer/output objects and MML's
component stream objects, to use asig's shared object, stream, scheduling, and
arithmetic infrastructure. Use checked binding helpers and explicit source/view
ownership while preserving existing numerical behavior, event timing, and public
Python APIs. MMLParser remains in Python.

This integration work is implemented and awaiting review. Expr and MML no longer
depend on legacy object layouts, initialization or numerical arithmetic macros;
the unused definitions can be considered in a separate compatibility cleanup. Normal Python stream
wrappers remain part of the binding interface. Validate the integration with
float/double characterization, scheduling, arithmetic, interoperability, and
ownership/GC regressions before retiring the compatibility paths.

## Granular processors (implemented; awaiting review)

`granulator.h/c`, `looper.h/c`, `granule.h/c`, `particle.h/c` and `particle2.h/c`
own all grain/loop state, numerical processing and cached scalar/audio dispatch.
Granulator, Looper and Granule use the common audio object; Particle producers use
`asig_multi_output`, and channel/time adapters reuse `asig_output`. Looper also
publishes a stable trigger descriptor. Bindings retain table descriptors, controls
and producer owners; their clear paths detach streams before freeing native state.
Constructors snapshot effective server configuration, including resampling blocks.

`random.h/c` owns the explicit-state word recurrence and sample-precision uniform
conversion. The legacy `pyorand` entry point forwards to it. Bindings retain the
existing server seed counters and share the same module state word with unported
random processors. Native render callbacks never call Python or allocate. Successful
Granulator grain-count changes prepare replacement storage before consuming phase
jitter draws; failed changes preserve both processing and RNG state.

Live descriptor edits remain visible. Granulator preserves its constructor-cached
source-rate ratio on table replacement; Particle producers refresh theirs, matching
the original implementations. Active grains outside a resized table read silence.
Looper bounds index conversions and handles the fade lookup endpoint explicitly;
the frozen reference supplies a padding sample for the original endpoint lookahead.
These guards define previously invalid reads/conversions without changing captured
valid outputs. Other grain equations, rounding and control-sampling points remain
unchanged, including the original per-block grain-launch flag behavior.

The standalone granular suite compares independent original state/kernels in both
precisions across all control combinations (including 512 Particle2 combinations),
mono/stereo/multichannel panning, loop modes/fades/interpolation, table-rate changes,
time/trigger buffers, allocation failures and configuration snapshots. Python fixtures
captured before extraction cover shared RNG ordering, resource/control changes,
stop/restart and views. Adapter tests also cover cycles, retained owners, rejected
updates, live resize, facade construction, scheduling and resampling in both directions.

## Harmonizer (implemented; awaiting review)

`harmonizer.h/c` owns the one-second delay allocation, half-sine coefficients,
phase and write positions, DC-blocker memories, scalar/audio controls and four
cached kernels. It reuses `asig_object` for scheduling and arithmetic. The Python
adapter retains source/control owners, reads scalar properties from native state,
and snapshots effective server configuration without Python rate/block getters.
All processing, including feedback clipping and reset, is independent of Python.
Reset clears only the delay line; it retains phase, write position, DC-blocker
memories and the current output, matching the original behavior.

The original coefficient literals, conversion points and expression order remain
unchanged. Extra coefficient/ring padding defines rounded endpoint lookahead reads.
Fractional-rate rings allocate enough storage for the write counter and guards;
out-of-range/nonfinite phase increments are normalized before subsequent reads.
Ordinary single-wrap phase arithmetic remains unchanged. Invalid window durations
now raise `ValueError` instead of printing and ignoring the update; facade validation
rejects all invalid channel values before changing stored properties or native state.

Independent float/double reference tests cover every control mode, positive/negative/
zero shifts, multiple windows/rates/block sizes, full ring wraps, live input/control/
window edits, reset memories, arithmetic modes, allocation failures, extreme controls,
fractional-rate safety, scheduling and configuration snapshots. Python pre-extraction
fixtures cover both precisions; adapter tests cover retained providers, cycles,
transactional errors, detached/mismatched streams, facade construction and resampling.

## Hilbert (implemented; awaiting review)

`hilbert.h/c` owns the two six-stage allpass branches, original sample-precision
pole/coefficient calculations and filter memories. Its `asig_multi_output` base
publishes real (0) and imaginary (1) descriptors; `asig_output` supplies independent
component scheduling and arithmetic. Register only the producer scheduling stream.
Rendering allocates nothing and makes no Python calls. Producer stop/play retains
both allpass memories and the last component blocks, so an active view continues
reading the previous block while the producer is stopped, matching the original.

The `HilbertMain_base` adapter retains its input/provider stream and snapshots the
effective server rate/block length. Its input property and `setInput` use checked
native replacement. `Hilbert_base` retains the matching producer and checks the
component index before construction. Views inherit the producer's configuration,
including construction after leaving a resampling block. Both adapters detach
stream wrappers before native destruction and release connected owners afterward.
The existing Hilbert facade, InputFader crossfade and FreqShift composition remain
unchanged. Invalid providers/components now fail without registering a stream.

Independent C tests compare original coefficients and both branch outputs for
impulses, silence and continuous signals, including input replacement, integer and
fractional rates and multiple block sizes. They cover every component arithmetic
mode, repeated view reads without producer advancement, independent scheduling,
configuration snapshots, storage isolation, allocation failures and invalid inputs.
Pre-extraction float/double Python fixtures include both components, all arithmetic
modes, facade crossfades, FreqShift and producer/view stop/restart. Adapter tests
cover ownership, cycles, detached/mismatched providers, rejected constructors and
views created outside the producer's resampling scope.

## Panning, selection, voice allocation and routing mixer

Status: **reviewed and accepted (2026-12-06)**. All numerical processing,
dispatch, component blocks, busy flags and gain-ramp history from
`src/objects/panmodule.c` now live in standalone C. Concrete native pairs are
`panner.h/c`, `pan.h/c`, `s_panner.h/c`, `s_pan.h/c`, `switcher.h/c`, `switch.h/c`,
`voice_manager.h/c`, `mixer.h/c`, `mixer_voice.h/c` and `selector.h/c`.
All are core sources, available with every optional backend disabled. Each
producer owns an `asig_multi_output`; the four concrete component-view types
reuse `asig_output` for independently scheduled copying and output arithmetic.

Panner retains the stereo sine/cosine law and circular multichannel cosine-power
spread law. SPanner retains the stereo square-root law and circular adjacent-pair
gains. Switcher retains bounded adjacent-voice square-root gains. Scalar/audio
control dispatch and original sample conversion points are preserved, including
SPanner/Switcher's previous-pair cleanup when switching from audio to scalar
control. Stopping a producer preserves its last component blocks; views do not
advance producers and may continue reading those blocks independently.
Selector retains both equal-power and linear interpolation and bounded fractional
voice positions. VoiceManager releases voices before allocating each sample,
recognizes exactly `1.0` triggers, chooses the first free voice and outputs `-1`
when no allocation occurs; replacing its release-trigger list clears busy flags.

Mixer owns insertion-ordered input routes and per-output target/last/current gain,
step and sample counter state. It preserves the original increment-before-output
ramp, retargeting from current gain, final-sample target snap, stop/play history,
route replacement/reset and setTime counter behavior. Hashable Python keys map to
native identities only in the adapter; no Python dictionaries, boxed numerical
state or `_getStream` calls remain in DSP processing. Native route/list edits
prepare allocations and validate complete connections before committing. Render
callbacks do not allocate or call host code.

The adapters retain each source and resolved stream, and component views retain
their matching producer. Native configuration snapshots the effective server
rate/block size; views inherit it even when created after a resampling scope.
Checked setters update references only after native success. GC traverses input,
control, arithmetic, trigger-list and route owners, unregisters/detaches streams
before releasing native buffers, and safely collects feedback cycles. Server and
stream identities are read-only. Existing Python facade expansion, InputFader
crossfades, channel ordering and routing methods remain unchanged.

Explicit connection-container boundary: Selector inputs and VoiceManager release
triggers are copied into native descriptor snapshots at construction or the
corresponding setter. In-place list edits require `setInputs`/`setTriggers` again
(or assignment of the base object's `inputs`/`triggers` property). Stream samples
remain live. Mixer base-object `inputs` and `gains` are read-only snapshot
properties; use `addInput`, `delInput` and `setAmp` to change routing. Mutating a
returned dictionary or gain list does not change native routing. The public
Mixer facade already uses these methods. Recursive mixer edits from provider
resolution, numeric conversion or key hashing fail safely before commit.

Safety changes are separate from valid-input parity: invalid producer types,
components, short/detached streams, nonpositive Switcher/Mixer output counts,
empty/singleton Selector lists and allocation-size overflow are rejected.
Switcher with one output now passes input through instead of indexing a negative
channel. NaN control positions are bounded before indexing. Mixer initializes its
default ramp after rate initialization; finite nonnegative ramp times shorter
than one sample use a one-sample ramp, and invalid/nonrepresentable times or gains
are rejected. Missing routes and invalid output indices raise clean exceptions.
MixerVoice always initializes arithmetic, fixing a legacy low-level constructor
crash when optional mul/add arguments were omitted. Original list/provider and
mixer dictionary reference leaks are removed.

Frozen original-binding float/double fixtures cover three rates and block sizes,
stereo/multichannel laws, scalar/audio transitions, all nine arithmetic modes,
facades/fades, producer stop/play, list replacement, voice release/allocation,
route changes and interrupted gain ramps. Outputs match exactly in both
precisions. Native tests add independent mathematical gain/selection oracles,
release-before-allocation expectations, analytical mixer ramps, all component
APIs, configuration snapshots, scheduling, allocation-failure rollback and
allocation-free rendering. Python tests cover provider lookup counts, retained
owners, invalid constructors/setters, snapshots, cyclic GC and detached streams.
Local Linux validation (2026-12-06): all 38 panning Python tests pass with the
debug allocator; the full DSP/base-object selection passes 1,832 tests with 6
skips. ASan/UBSan standalone suites pass all 49 tests in each precision.
Installed core-only static/shared C consumers pass in both precisions, including
Release consumers; public headers and the consumer compile as C++11. All ten
native sources compile as strict C99 with warnings treated as errors in both
precisions. Doxygen adds no new-header warnings, and whitespace checks pass.
The CI core matrix includes the new native test; Python regression and installed
panning consumer checks are added to the existing CI jobs. macOS/Windows runtime
checks were not executed locally.

## Pattern, Score, CallAfter and CallAlways event callbacks

Status: **reviewed and accepted (2026-12-08)**. Four separate native
pairs, `pattern.h/c`, `score.h/c`, `call_after.h/c` and `call_always.h/c`, own all
timing, control dispatch, integer-change history and event generation previously
in `src/objects/patternmodule.c`. Each owns an `asig_object` with fixed effective
server configuration, scheduling and a zero-filled readable block. These silent
buffers retain the original low-level stream behavior; the facades remain event
objects. All four are unconditional core sources, independent of optional
network, device and file backends.

Native callbacks receive a borrowed host owner and a zero-based sample offset;
Score additionally supplies the changed integer. CallAlways emits once at offset
zero per processed block. Pattern retains sample-precision reciprocal-rate
conversion, double elapsed-time accumulation, immediate first event on play,
comparison before increment, elapsed reset rather than overshoot subtraction,
scalar interval sampling at block entry and cached scalar/audio dispatch. Its
current audio source pointer is fixed for the block while sample values stay
live. Nonpositive finite intervals emit every sample. Callback-driven control
changes select future block dispatch; callback/argument replacements take effect
at the next invocation, including later samples of the current block. A callback
that stops Pattern does not cancel remaining events in that block. Playing again
requests an immediate first event in the next block.

CallAfter checks its live sample-precision delay before advancing time, stops its
stream before calling the host, and ends the processing block after that call.
Its play reset starts elapsed time at zero; callbacks may reset and restart it
for later blocks. Score truncates finite representable samples toward zero,
compares against a last-value sentinel initialized to `-99`, invokes on changes,
and commits history after each callback. Stop/play and input replacement retain
that history. No native callback path allocates or calls Python implicitly;
explicit host callbacks may perform host work and allocate.

The Python adapters retain live providers and resolved streams. During rendering
they also pin the current timer/Score source until the block returns, so replacing
and dropping it inside a callback cannot invalidate cached sample storage. Each
Python invocation pins its callable and argument through return. Arguments retain
the original zero-argument behavior for None and one-argument behavior for every
other object, including tuples at construction and through setArg. Callback
exceptions are printed and cleared, preserving later processing. Score retains
`__main__` lookup/execution through the existing formatted Python command on each
integer change; its prefix is now owned Unicode storage. Python lookup, argument
conversion, weak-method policy, facade expansion, activation and InputFader
behavior remain outside the core. Existing server hooks supply the GIL; no worker
thread is introduced.

Callbacks may replace controls, stop/restart streams, register objects or drop
Python owners. GC traverses callback, argument, provider and server references;
stream wrappers are detached and unregistered before native buffers are freed.
Native recursive process calls fail, recursive Python server rendering uses the
existing server guard, and callback-requested native destruction is deferred
until the current process call unwinds. Hosts must keep storage and borrowed
owners alive throughout that call. Server/stream identities are read-only;
Pattern.time and Score.input use checked native-backed connection setters.

Safety corrections are separate from valid-domain parity: invalid callables and
nonfinite/unrepresentable scalar times now raise clean exceptions, incompatible
or detached streams fail before committing state, and invalid constructors leave
no registered stream. Nonfinite audio intervals suppress events instead of
poisoning timer history. Nonfinite/out-of-int-range Score samples are ignored
instead of invoking undefined C conversion. Score's omitted prefix uses the
documented `event_` default and its lifetime is independent of caller strings.
None, tuple and callback argument ownership no longer leaks or steals borrowed
references. Malformed scheduling arguments do not reset native timer history.

Frozen original-binding fixtures match callback order and block timing exactly
in both precisions over four rate/block configurations, covering scalar/audio
intervals, argument/function edits, stop/play, durations/delays, delayed rearming,
Score history and facade activation. Additional characterization preserves
same-block callback replacement/stop and self-rearming CallAfter behavior.
Independent C tests compare original timer recurrences and event sample offsets,
Score truncation/change sequences, release/restart ordering, effective
configuration snapshots, delayed/duration scheduling, recursive-call rejection,
deferred destruction, allocator failures and allocation-free event generation.
Python tests add source/callable replacement during callbacks, tuple arguments,
exceptions, owner drops, cycles, detached streams, invalid arguments and facade
broadcasting. Local Linux checks (2026-12-06) pass all 33 new Python tests under
the debug allocator and 50 native ASan/UBSan tests in each precision. Installed
static/shared Release C consumers pass in both precisions, and the public API
and consumer compile as C++11. All four native sources compile as strict C99
with warnings treated as errors in both precisions. Doxygen adds no warnings
for the new headers, and whitespace checks pass. The native test and Python/
installed-consumer CI checks are included in the existing matrices. macOS and
Windows runtime validation was not performed locally. The full DSP/base-object
Python regression selection passes 1,866 tests with 6 skipped.

## HRTF and Binaural (implemented; awaiting review)

`hrtf_data.h/c` owns measured-impulse copying, mirrored ear construction, FFT
preparation and magnitude/phase conversion for the fixed fourteen-row dataset.
Its C constructor accepts flat per-ear measurements. Python snapshots and validates
nested containers, converts samples, and retains no boxed numerical data afterward.
Complete prefixes of longer containers remain accepted, matching the original
reader. Unsupported FFT lengths, incomplete data and numeric conversion errors now
fail safely; partial native construction is always safe to destroy.

`hrtf.h/c` owns the input ring, smoothed directions, interpolated spectra, inverse
FFT workspace and impulse crossfade. It retains the original impulse-length control
sampling, 360-to-zero chirp suppression, magnitude/phase interpolation (including
the three-point top-elevation case), zero Nyquist bin and convolution/write order.
Scratch storage is prepared at construction; processing has no variable-length
stack buffers, allocation or host calls. Nonfinite or excessively negative directions
are bounded before integer indexing; ordinary angular arithmetic remains unchanged.

`binaural.h/c` owns the sixteen virtual-speaker histories, original 128-tap response
constants, block-sampled controls and gain smoothing. `binaural_panner.h/c` supplies
the original float-precision VBAP gain/spread equations in both builds. Its eight
triplet matrices are prepared from the original fixed sixteen-speaker coordinates,
in their original order. Independent tests verify their inverse relation to those
coordinates, and pre-extraction Python fixtures compare against the original runtime
geometry construction. The fixed-layout wrapper now delegates gain/spread processing to the general
`vbap.h/c` implementation; configurable geometry, file loading and the other
panning variants are described in the shared configurable VBAP slice below.

Both producers reuse `asig_multi_output`, and retained stereo adapters reuse
`asig_output`. Bindings own input/control/dataset lifetimes, validate producer types
and component indices, and unregister/detach streams before freeing native state.
Scalars and effective configuration live only in the core. Producer stop/play keeps
history and the last component blocks while views retain independent scheduling.
The HRTFData/HRTF/Binaural facades and their file/dataset selection policies remain
in Python.

Standalone float/double tests compare independent original preparation, interpolation,
convolution, VBAP and smoothing state; exercise every control and output-arithmetic
mode; and check geometry, live replacement, rejected connections, allocator failures,
no-allocation callbacks, scheduling and resampling snapshots. Pre-extraction Python
fixtures cover default/custom data, both ears, all control modes, facade crossfades
and stop/restart. Adapter tests cover malformed/truncated datasets, retained owners,
cycles, transactional errors, detached/mismatched controls and view construction
outside the producer's resampling scope.

## Input capture reader (implemented; awaiting review)

`input.h/c` owns mono channel selection, output, arithmetic and scheduling. Its
`input_buffer.h/c` source is a stable, borrowed descriptor of frame-major sample-
precision interleaved capture. The host supplies samples and publishes pointer/
dimension changes between renders. The Python Server owns and publishes that
descriptor after allocation, disconnects it during shutdown, and invalidates it
before freeing/replacing capture storage. Input retains the Server owner; its
render callback accesses only native state and never calls Python or allocates.

Rate and block size snapshot effective native server configuration; the input
stride snapshots the connected capture descriptor. Normal selection copies the
same samples as the original modulo loop. Out-of-range channel integers preserve
the original no-write behavior and repeated arithmetic on the previous output.
Downsampling contexts read the available prefix without resampling. Oversized
blocks now zero-fill their unavailable tail instead of reading beyond the capture
allocation. Unavailable capture or changed channel stride supplies silence before
arithmetic; reconnecting a descriptor explicitly snapshots its new stride.

The adapter exposes native-backed arithmetic and read-only server/stream identities.
Server boot validates capture products and retained-buffer compatibility before
reuse; allocation failures cannot reach capture clearing with a NULL buffer.
Reboot with newBuffer=False requires matching retained dimensions; a new allocation
publishes new dimensions. Existing driver-side capture filling remains in its
backend adapter and uses the same server-owned memory.

Standalone float/double tests compare the original channel-selection loop for zero
through eight input channels, every valid and adjacent invalid selection, multiple
block sizes, all arithmetic modes and live pointer replacement. They also cover
unavailable/short capture, stride changes, rejected descriptor updates, allocation
failures, configuration snapshots, scheduling and independent instances. Python
pre-extraction fixtures cover live interleaved capture, scalar/audio/reverse
arithmetic, invalid channels, facade expansion and stop/restart in both precisions.
Adapter tests cover ownership cycles, failed updates/constructors, retained and new
capture buffers across reboot, resampling prefix/tail behavior, and scheduling.

## LFO (implemented; awaiting review)

`lfo.h/c` owns the eight waveform equations, four cached scalar/audio control
kernels, clipping, harmonic limits, three oscillator phases and held random values.
It reuses `asig_object` for scheduling/arithmetic and `random.h/c` for sample/hold
random draws. All original sample/double conversion points, math precision and
operation order remain unchanged for defined inputs. Reset clears only the three
phases; it retains held values, controls, current output and scheduling. Waveform
changes and stop/play retain all oscillator history.

The binding snapshots effective native server configuration and retains audio
controls. Native initialization can defer RNG attachment; Python applies controls,
registers the stream, preserves the existing LFO server seed counter, then attaches
the shared module word and consumes exactly one uniform draw for both initial held
values. Render callbacks share draw order with unported random processors without
calling Python. Allocation/configuration failures do not consume draws.

Harmonic/sample-count conversions now saturate at INT_MAX, with nonpositive/NaN
counts mapping to zero, avoiding integer-cast overflow at very low frequencies.
Defined conversions are unchanged, including zero transition counts producing an
infinite sample/hold phase increment at full sharpness. Waveform indices outside
zero through seven now raise an exception; the facade validates complete type lists
before updating any instance or stored property. Scalars, mode selection and type
properties read/write native state rather than boxed wrapper values.

Independent float/double reference tests cover every waveform/control combination,
multiple rates/block sizes, scalar/audio/reverse arithmetic, type/control changes,
phase/held-value reset semantics, RNG state equality, no-allocation rendering,
failed allocations/connections, extreme controls, resampling snapshots, isolation
and scheduling. Pre-extraction Python fixtures cover both precisions and shared RNG
ordering with Noise and newly created LFOs. Adapter tests cover retained providers,
cycles, rejected type lists, detached/mismatched controls, failed-constructor RNG
preservation, facade behavior and delay/duration/stop/restart.

## Next batches

The plain FFT and PyoPVObject/PVAnal/PVVerb/PVSynth slices below are accepted.
The PV descriptor/legacy bridge and complete analysis/effect/synthesis chain
establish the boundary for subsequent PV migrations. Other PV effects remain
pending and need separate plans and reviews. Next review the implemented Metro/TrigEnv trigger prototype below, including
its interpolation and completion-view dependencies. The broader remaining sequence is:

1. Move remaining numeric types, FFT variants, and random
   operations out of Python headers. The FFT/window dependencies needed by the
   accepted plain FFT slice are already extracted. Preserve random sequences and seeding
   order with explicit state rather than replacing the generator.
2. Extract independent generators, filters, effects, envelopes, analysis, and
   triggers, one processor family per review. Reuse native arithmetic and the
   minimal binding header. Do not duplicate scalar values, processing modes,
   configuration or function dispatch in Python wrapper structs.
3. Extend the shared table and matrix descriptors to remaining resource
   implementations and processors. DataTable, TableRead, and TableWrite establish
   owned storage,
   borrowed access, recording metadata, writable buffer exports, and trigger
   output; see the table milestone below. Extend matrix and phase-vocoder views,
   remaining trigger interfaces, and their numerical resource operations.
4. Extract granular, spectral, convolution, and sequencing evaluation within
   the remaining migration scope. Supply prepared C arrays/instructions to processors; keep
   language-level parsing and object construction in adapters.
5. Extend the reviewed stream/renderer boundary to remaining resource and
   transport adapters; keep file/device/MIDI/OSC dependencies outside the core.
6. Expr and MML now use shared asig integration while keeping their algorithms
   in pyo (implemented; awaiting review). Review this slice before retiring unused
   legacy object compatibility definitions; no Expr or MML algorithm port is planned.

The soundfile validation slice is implemented and awaits review: an always-available
WAV read/write backend, optional libsndfile expansion, transitional file integration
and SfPlayer. Soundfile objects are never excluded by backend discovery.

Every migrated processor needs an independent C suite covering its modes,
state transitions, limits, allocation failures, and numerical reference output,
plus Python adapter tests. Update the inventory with each migration. Capture
behavior before moving code; isolate intentional algorithm fixes separately.

### Numerical helper modules to move into asig

The following source/header pairs are intended to become Python-independent
asig modules, with their numerical implementations removed from the legacy
engine once callers have transitioned:

| Existing pair | Native destination, status and sequence |
|---|---|
| `src/engine/fft.c` + `include/fft.h` | Used split-radix forward/inverse/twiddle routines now delegate to `src/asig/src/fft_kernel.h/c`; remaining packed/radix-2 variants await migration |
| `src/engine/wind.c` + `include/wind.h` | Implemented in `src/asig/src/window.h/c`; legacy `gen_window` delegates to it |
| `src/engine/interpolation.c` + `include/interpolation.h` | Implemented in `src/asig/src/interpolation.h/c`; all four legacy entry points forward to it, and TableRead reuses it through signature-preserving adapters |
| `src/engine/vbap.c` + `include/vbap.h` | Moved to `src/asig/src/vbap.h/c`: configurable geometry, prepared sets, file loading and all gain/spread variants; `binaural_panner.h/c` delegates to this shared implementation (implemented; awaiting review) |

FFT/window destination names distinguish the numerical FFT kernels from the
`asig_fft` processor and give window generation a descriptive module
name. Replace dependencies on `pyomodule.h`, Python allocation, and host macros
with asig sample types, allocators, and documented C contracts. Preserve precision,
operation order, and defined numerical behavior through independent float/double
comparisons. Audit existing interpolation copies when extracting the shared
module so migrated processors can reuse it without silently changing algorithms.

Temporary legacy headers/entry points may forward to asig while unported objects
still need them. They are compatibility adapters, not permanent duplicate
implementations. Remove the compatibility paths after their final consumers
transition. FFT variants deferred by the accepted plain FFT slice remain scheduled
for later helper moves; interpolation and the general VBAP port have their own
scope.

## Stream/server boundary

C streams now hold scheduling counters, activity/output state, sample-buffer
metadata, process/stop/lifetime callbacks, and an opaque `object` owner pointer. Engine instances
own the ordered registry, mixing scratch, gain ramp, and elapsed sample count.
Python `Server` embeds the engine. A Python `Stream` borrows the concrete
processor's native stream and owns no DSP storage. A null `core` denotes an
unbound or detached wrapper. Unregister and detach before destroying native
storage. Detachment caches the stream ID and last output channel; activity and
output queries return false, and sample/owner access raises RuntimeError.
Registration rejects unbound wrappers before changing the registry. Python
retains its ownership list for introspection/lifetime management. Registry
operations update both representations together. Existing C struct layouts
changed, so extensions using these headers must rebuild and include the DSP
header directory. Table, matrix and PV wrappers likewise borrow only native
descriptors and clear their pointers before releasing owners; they contain no
embedded fallback descriptors.

The implementation preserves live ordering rather than sorting or snapshotting
streams. C process callbacks may mutate the registry synchronously. Host hooks
keep Python exceptions, callbacks, GUI/time notification and recording outside
the core, with the existing GIL boundaries. Duration expiry calls the object's
stop method, preserving envelopes/tails; paired lifetime hooks protect a current
node that loses its last external owner during a callback.

The native engine emits interleaved float output in either precision. The DSP
server owns base sampling rate/block size and current/last resampling factors.
Its effective-configuration getters apply the factor for new objects; rendering
uses base dimensions. begin/end resampling replace/reset the factor and preserve
the previous-factor behavior used by Resample. Invalid factors, overflow and
empty effective buffers are rejected without changing state. The Python server
delegates resampling methods and configuration getters to this API, without
a mirrored Python factor or power-of-two validation. Invalid public factors
now raise ValueError (and non-integers TypeError) instead of only printing. Device
adapters negotiate base configuration directly in native state.

Sine/Chorus init_from_server constructors snapshot the effective configuration;
ending a block does not reconfigure existing objects. Explicit rate/block-size
constructors remain available for other C hosts. Resampling streams can use
their own buffer size when not routed directly to output.
Hosts serialize state access and keep borrowed storage alive. Recursive renders
and configure/destroy during rendering are unsupported. GIL removal, deferred
callbacks and a new threading model remain separate work.

Stream callbacks receive their owner through `object`, including processing,
duration and lifetime callbacks. `asig_object_init` names its base-state receiver
`self` and its opaque callback owner `object`. Allocator state and server-hook
state retain the name `context`; they serve separate purposes.

## Table resource milestone

DataTable is the first migrated `PyoTableObject`. Tables are shared resources,
with no processing callback, output arithmetic, or server registration.
`asig_data_table` owns a single-channel allocation and embeds a stable
`asig_table` descriptor. The descriptor holds the sample pointer, logical length,
creation sampling rate, sequential recording pointer, and shared feedback.
The descriptor's logical length and recording pointer use `size_t`, as do
DataTable allocation/resizing sizes, validated copy offsets, arithmetic array
lengths, and reversal/rotation array indices. Rotation amounts and normalized
signed rotation remainders use `ptrdiff_t`; writing-history sentinel positions
also retain signed types. Python validates signed sizes before
conversion and handles negative sample indices in signed arithmetic. Native
sizes are bounded by allocation limits and `PTRDIFF_MAX` for signed-index
consumers.
Storage includes one additional guard sample, excluded from the logical length
and Python buffer exports. Table operations retain their original guard-update
behavior, including operations that leave it unchanged; raw buffer writes do
not automatically refresh it.

`table.h/c` contains only the shared `asig_table` descriptor and its numerical
operations: sample replacement, sample-range copying, normalization, reset, DC
removal, reversal, rotation, inversion, rectification, bipolar gain, powers,
lowpass filtering, fades, and scalar/array arithmetic. `data_table.h/c` contains
only the concrete `asig_data_table` owner and its allocation, initialization,
resizing, and destruction functions. Future concrete table types each receive
their own header/source pair.
Double control arrays preserve the original list-arithmetic conversion points.
The allocator is copied and initialization/reallocation failures leave state
safe to destroy; a failed resize preserves the existing allocation/descriptor.
The public Python DataTable size remains read-only; internal list loading can
replace storage through the checked native resize API.

Shared validation helpers now define the reusable initialization checks:
`asig_allocator_is_valid` in `allocator.h/c`, `asig_sample_rate_is_valid` in
`server.h/c`, `asig_table_size_is_valid` in `table.h/c`, and
`asig_stream_is_valid` in `stream.h/c`. Table size validation includes positive
length, signed-index representability, and allocation space for the guard.
Stream validation checks a non-NULL descriptor/data pointer and the requested
minimum frame count; zero required frames supports connections made before
processor initialization. Allocator selection preserves a descriptor passed
from inside the destination object before initialization clears that object.
The Python buffer adapter additionally checks that its byte length fits
`Py_ssize_t`; native sample-count validation does not replace this host limit.

Intentional conversions to sample precision are explicit casts at the original
conversion points, including lookup constants and double control operands.
`asig_table_fade_shape` names the linear, square-root, sine, and squared curves
while retaining Python's existing values 0–3 and the linear fallback.
`asig_table_copy` rejects destination ranges outside the logical table without
copying, using subtraction to avoid unsigned addition overflow. Source ranges
remain a caller precondition, and overlapping copies retain forward order.

Readers and writers borrow the descriptor, not a permanent copy of its data
pointer or size. Hosts serialize storage replacement, edits, and rendering;
borrowers reacquire samples and length each block. Native C hosts must keep
owners alive and prevent resizing while their own exported buffers exist.
Creation rates come from the native server's effective configuration.
DataTable `getRate()`, lowpass, and fades retain their use of the current server
rate, independently of the descriptor's creation-rate snapshot.

`asig_table_read` uses the common audio-object base and owns its trigger block,
frequency state, position, loop/keep-last controls, interpolation dispatch, and
completion state. It preserves all four interpolation modes, scalar/audio
frequency conversions, forward/reverse playback, reset/restart and delayed stop
behavior, output arithmetic, and wrap/completion trigger timing. A native stop
hook handles standalone duration expiry; Python binding hooks retain calls to
the actual object's `stop()` method. Python trigger wrappers retain their owner
and detach safely during collection.

`asig_table_write` is a scheduled processor with no audible output or public
mul/add controls. It borrows input/position streams and a writable descriptor.
Normalized/raw position rounding, repeated-position averaging, forward/backward
gap interpolation, `max_window`, feedback, and writing history live in native
state. Python retains InputFader and channel broadcasting; native processing
receives its output stream. No allocation occurs in either processing loop.
The server's existing registry order determines which writes a reader sees in
the same block; no dependency sorting or buffer snapshot is introduced.

The Python TableStream bridge selects either a migrated owner's descriptor or
an embedded descriptor for unported tables. Existing getters/setters and
recording helpers delegate through it, so native and legacy processors/tables
can be combined in either direction. Stream wrappers retain table owners;
traversal/clear paths account for these cycles. Buffer views remain writable
and zero-copy, keep storage alive, and expose only logical samples. Legacy and
native storage replacement raises BufferError while views are exported;
in-place edits remain available. The embedded TableStream descriptor remains useful as the detached state after
owner cleanup; every concrete tablemodule owner now supplies native storage.

The object-level port boundary is:

| Object or interface | Current status |
|---|---|
| DataTable | Native storage owner and numerical edits in `data_table.h/c` and `table.h/c`; Python parsing, drawing, buffer exports, and ownership remain adapters |
| TableRead | Native playback, arithmetic, and trigger output in `table_read.h/c`; Python adapter in `oscilmodule.c` |
| TableWrite | Native recording in `table_write.h/c`; Python adapter in `tablemodule.c` |
| TableStream | Shared-descriptor, recording, lifetime, and buffer-export adapter; all tablemodule owners select stable native descriptors, with the embedded descriptor used for detached wrappers |
| Other table owners | Waveform/envelope generators, NewTable, PadSynthTable, SndTable and SharedTable now have separate native owner pairs; reviewed and accepted 2026-12-11 in the remaining-table slice below |
| Other table processors | TableIndex, TableScale, TableFill, TableScan and all remaining oscillator/table processors in `oscilmodule.c` are extracted (reviewed and accepted 2026-12-06); processors in other modules retain their individual statuses below |

TableStream access changes in otherwise unported processors are compatibility
work, not completed DSP ports. Tablemodule owners now share a Python conversion/drawing adapter over native table edits;
legacy table-edit macros in `include/pyomodule.h` are no longer used in tablemodule.c. Remaining matrix processors, phase-vocoder
resource extraction and file decoding remain pending. InputFader is now implemented
in the separate slice below, awaiting review. File access and GUI integration
must keep their host-adapter boundary as numerical code moves.

Approved boundary corrections accompany this milestone: looping TableRead
normalizes positions spanning multiple table lengths; TableWrite discards
history when a table replacement or resize invalidates its previous position;
list loading excludes the guard from the logical TableStream size. Nonfinite
frequency controls/overflowing increments hold playback position, and nonfinite
or out-of-range writing positions are ignored before integer conversion.
These cases previously permitted invalid indices or undefined conversions.
Defined numerical paths retain independent frozen comparisons.

Validation includes independent C playback/recording references, allocation
failure and resize tests, validation-helper limits, destination copy bounds
and overlap, signed rotations including `PTRDIFF_MIN`, interpolation/trigger
and boundary checks, shared writer/reader ordering, and the standalone `tables`
example in both precisions.
Python tests cover frozen table-edit/playback/recording output, channel expansion,
legacy/native combinations (including NewTable and SndTable), table replacement,
keep-last, feedback, exported-buffer/NumPy lifetimes, resize rejection, and
collectible owner cycles. Remaining table generators and specialized processors are
implemented in their own review boundary below. Remaining file/GUI integration has separate
migrations or host adapter responsibilities. InputFader is implemented separately below.

The table-specific validation entry points are `src/asig/tests/test_tables.c`,
`src/asig/examples/tables.c`, `tests/pytests/test_table_dsp.py`, and
`tests/pytests/table_scenario.py` with
`tests/pytests/fixtures/table_legacy.json`. Run the
standalone build/tests separately with `ASIG_USE_DOUBLE=OFF` and `ON`. The Python
table suite exercises the normal adapter and compares frozen output through
both `pyo` and `pyo64` when the double extension is installed. The standalone
workflow defines Linux, macOS, and Windows builds in both precisions.

## Mix: reviewed and accepted (2026-12-05)

`mix.h/c` now owns the numerical processing previously in
`src/engine/mixmodule.c`. The concrete `asig_mix` owns output, scheduling, fixed
configuration, cached base arithmetic, a copied source-stream pointer list and
one full-block summing workspace. Constructors remain inactive and unregistered;
`init_from_server` snapshots the effective native rate/block length in either
resampling direction. Source streams are borrowed and their owners must outlive
the connections. Empty lists are valid and produce zero before arithmetic.

Rendering preserves the original source-list order, duplicates, sample-precision
sum storage and `input + previous_sum` expression order. The full sum is prepared
before output is overwritten, preserving self-references and aliased source
views of the preceding output block. The shared native base then applies the
existing scalar/audio multiplication, division, addition or subtraction kernels,
including divisor clipping and scalar conversion points. No Python calls, source
lookups, allocations or stack VLAs remain in rendering. Stop/play and delayed or
duration-limited output use native scheduling without changing membership or
arithmetic.

Source membership is now prepared at construction, low-level `setInput(list)` or
`input = list` assignment. Editing that list in place alone does not reconnect
sources; call `setInput` or reassign `input` after editing. This explicit boundary
removes Python list traversal and `_getStream` calls from the render callback.
The public Mix facade already constructs private routing lists, so its existing
voice distribution, input duplication, channel broadcasting and `.mix()` behavior
remain unchanged. Live edits to prepared source data/descriptors remain visible.
Providers whose `_getStream` result changes must be prepared again explicitly.

The Python adapter retains the supplied list plus separate immutable provider
and Stream snapshots. Prepared providers stay alive even if the caller mutates
or clears its original list. Every source and arithmetic connection is validated
before committing native state. Invalid/detached/short streams and non-list
membership updates fail without changing previous connections or arithmetic.
Native replacement allocates/copies before releasing its old pointer array; empty
replacement requires no allocation. Python replacement publishes all new references
before releasing the old set. Constructors register only after full initialization
and parameter validation. GC clear unregisters and detaches output before freeing
native state or clearing connected owners; self/provider/arithmetic cycles are
collectible and surviving output wrappers detach safely. `input`, `mul` and `add`
are checked properties; server/stream identities are read-only.

`tests/legacy_mix.h` retains independent sum storage and arithmetic evaluation.
`test_mix.c` compares every output sample over two rates, block lengths 1/7/64,
0/1/3/12 sources, all nine arithmetic modes, duplicates, replacement and output
aliases. It covers cancellation-sensitive sum order, nonfinite propagation,
constructor allocation failures, rejected replacement rollback, allocation-free
rendering/empty replacement, effective configuration, instance isolation, channel
routing and delayed/duration scheduling. `mix_scenario.py` and
`fixtures/mix_legacy.json.gz` freeze pre-extraction output in both precisions,
including source replacement, scalar reverse arithmetic, self-references,
stop/restart, arithmetic operators and facade voice routing. Python tests also
cover provider lookup counts and retention after list edits, checked properties,
failed construction, detached/short connections, cycles and scheduling. The new
pair is in the umbrella header, standalone build/install, float/double Python
builds and CI test selection. This slice is reviewed and accepted (2026-12-05),
including explicit source-membership preparation after list edits. Earlier
accepted slices keep their existing review boundaries.

Local Linux verification (2026-12-05): all 43 native suites pass in each precision
under address/undefined-behavior sanitizers, with leak detection disabled for the
sandbox. The Mix, InputFader, engine, matrix, table, PV and existing base-object
Python regressions pass together: 243 tests with `PYTHONMALLOC=debug`. Float and
double captures match the frozen legacy output. Strict C99 checks pass; public
Doxygen generation adds no warnings for `mix.h`. Installed C++11 consumers build
and run through exported CMake targets in both precisions. Existing unrelated
Doxygen warnings remain outside this slice.

## InputFader: implemented; awaiting review

`input_fader.h/c` now owns the numerical processing previously in
`src/engine/inputfadermodule.c`. Its concrete `asig_input_fader` owns output,
scheduling, fixed configuration, two borrowed source-stream slots, cached
copy/directional fade kernels, the sample-precision fade duration, and double
elapsed-time/sample-period state. Constructors remain inactive and unregistered;
`init_from_server` snapshots the effective rate/block length in either resampling
direction. Rendering performs no allocations or Python calls and has no arithmetic
stage, matching the original processor.

The original square-root target gain and complementary starting gain retain all
conversion points and expression order. Source replacement alternates slots and
restarts elapsed time at zero. During an interrupted fade, the previous target
source becomes the starting source; the current mixed output is not captured.
Zero duration retains the 0.0001-second fallback. Nonzero durations are not clamped:
negative durations and NaN select the target immediately, positive infinity holds
the starting source, and subnormal durations retain their original floating-point
behavior. Completion switches to a copy kernel only at the block end. Stop/play
preserves direction and elapsed time. Both source connections remain borrowed
until explicitly replaced, including the inactive slot after completion.

The Python binding retains both provider/Stream pairs, parses durations at the
original sample precision, and registers only after native construction succeeds.
An omitted low-level `fadetime` reuses the effective native duration. Constructor
and setter validation reject missing, detached or short streams before changing
connections, direction or progress. Native updates commit before both new Python
references are published and old references are released. GC cleanup unregisters
and detaches the output wrapper before freeing native output or clearing providers;
self/provider cycles are collectible and surviving wrappers detach safely.

The existing `input1`/`input2` attributes are now checked connection properties.
Assigning a valid source updates the corresponding native slot without restarting
the fade; invalid assignment/deletion is rejected. The initially disconnected
`input2` still reads as `0.0`. This corrects the old writable boxed attributes,
which could diverge from the actual DSP source. Server/stream identities are
read-only. The public InputFader facade continues to own channel expansion and
source broadcasting; its public crossfade API is unchanged.

`tests/legacy_input_fader.h` preserves independent pre-extraction kernels and
state. `test_input_fader.c` compares every sample and fade-progress state over
three sample rates, block lengths 1/7/17/64, both fade directions, interruptions,
slot replacements, exact boundaries and unusual durations. It also checks
allocation failure/cleanup, rejected-update rollback, allocation-free processing,
completion/copy dispatch, effective configuration, instance isolation, channel
routing and delayed/duration scheduling. Python fixtures freeze the legacy output
in both precisions, including stop/restart and omitted durations. Binding tests
cover checked slots, unchanged progress after failed updates, provider retention
in both slots, collectible cycles, detached output wrappers, short-source rejection,
resampling, channel expansion and scheduling. Both file pairs are in the umbrella
header, standalone build/install, float/double Python builds and CI test selection.
This slice is implemented and awaits review; earlier accepted slices keep their
existing review boundaries.

Local Linux verification (2026-12-05): all 42 native suites pass in both precisions
under address/undefined-behavior sanitizers, with leak detection disabled for the
sandbox. The InputFader, matrix, table, engine, PV and existing base-object Python
regressions pass together: 230 tests with `PYTHONMALLOC=debug`. Both precision
captures match their frozen pre-extraction outputs. Strict C99 checks pass; public
Doxygen generation adds no warnings for `input_fader.h`. Installed C++11 consumers
build and run in both precisions through the exported CMake targets, which supply
the matching precision definition. Existing unrelated documentation warnings remain.

## Matrix resource review slice

Status: **implemented, reviewed, and accepted for the current migration sequence.**
This slice includes NewMatrix (`PyoMatrixObject` storage), MatrixRec (one-shot writer
with completion triggers), and MatrixPointer (audio-rate two-dimensional reader),
with Python adapters in `matrixmodule.c` and `matrixprocessmodule.c`. MatrixRecLoop
and MatrixMorph are implemented in the separate remaining matrix slice below,
awaiting review; other matrix processors remain legacy. IFFTMatrix
now uses that descriptor in the remaining FFT slice below (awaiting review).

### Native files and ownership

| Header/source pair | Responsibility |
|---|---|
| `matrix.h/c` | Shared `asig_matrix` descriptor, dimension validation, cell access, periodic bilinear interpolation, normalization/blur/boost/terrain edits, and sequential row-major recording |
| `new_matrix.h/c` | Concrete `asig_new_matrix` storage owner, copied allocator, zero-filled initialization, transactional resize/replacement, and destruction |
| `matrix_rec.h/c` | Concrete `asig_matrix_rec`, borrowing a matrix and input stream; owns scheduling, recording progress, delay/fade state, trigger output, and processing scratch |
| `matrix_pointer.h/c` | Concrete `asig_matrix_pointer`, borrowing a matrix and X/Y streams; owns output, scheduling, and cached arithmetic through `asig_object` |

Each concrete object and the shared descriptor has its own file pair and public
Doxygen contracts. The descriptor uses `size_t` for logical width/height and its
shared X/Y recording cursor. The owner allocates a contiguous sample block with
one guard row and column, plus a row-pointer array for `data[y][x]` access.
`asig_matrix_size_is_valid` checks positive dimensions, guarded sample and row
allocations, and the `INT_MAX` limits of remaining legacy consumers. Signed
Python dimensions/indices are checked before conversion.

NewMatrix is unscheduled storage and has no creation sample rate. Its Python
`getRate()` retains the current server rate divided by width; `getSize()` now
reads the current native dimensions after `setData` or text-file loading.
Same-size `setMatrix` updates logical cells while retaining guards and cursor.
`asig_new_matrix_resize` preserves the common logical rectangle, zeroes newly
allocated samples/guards, and wraps shared cursor coordinates into the new
dimensions; unchanged dimensions are a no-op. `asig_new_matrix_replace`, used
by Python `setData`, prepares all new storage and values before swapping, even
when dimensions are unchanged. Allocation and conversion failures preserve
the existing descriptor, samples, dimensions, and cursor.

MatrixStream retains its NewMatrix owner and points at the owner's stable
native descriptor. GC traversal/clear handles that cycle; clear detaches the
stream before freeing storage. `Asig_GetMatrix` resolves a retained initialized
matrix bridge, and `Asig_GetStream` validates and retains audio connections.
Readers/writers borrow descriptors and reacquire storage/dimensions every block.
Hosts serialize edits, replacement, and processing and keep all borrowed owners
alive. A detached embedded descriptor permits safe surviving-wrapper cleanup;
there is no second active copy of matrix dimensions or samples in the wrapper.
Matrix buffer exports remain outside this slice.

### Numerical and scheduling behavior

- Numerical edits retain their operation-specific guard behavior. `put` updates
  the legacy corner/edge selected by its conditional chain. Sequential recording
  updates guards after advancing X. Same-size replacement and terrain generation
  do not refresh all guards. New allocations, including guards, are initialized.
- Normalization retains its peak scan seeded from `(0, 0)` and continued from
  row/column one. Boost retains its float midpoint in either precision. Blur
  updates interior cells using three rolling scratch rows of width - 2 samples,
  with row-major writes and no allocation for dimensions below three. The
  `asig_matrix_blur_scratch_size` helper reports the required sample count.
  The reviewed kernel is the symmetric outer product of [1, 2, 1], divided
  by 16, applied through separable horizontal/vertical passes. All interior cells
  use the same kernel, including those next to the outer edges. Finite constant
  fields are preserved exactly, including subnormal and maximum finite samples;
  horizontal/vertical symmetry is preserved within sample-rounding precision.
  Outer rows/columns, guards, and the cursor remain unchanged. This intentionally
  replaces the asymmetric legacy boundary calculations and truncated one-third
  coefficients. Terrain and interpolation retain sample-precision math and the
  original arithmetic/conversion order.
- MatrixPointer uses normalized audio-rate X/Y streams and periodic bilinear
  interpolation through the guard row and column, including multiple-cycle and
  negative positions. Native cached mul/add/sub/div dispatch handles all output
  arithmetic. Coordinate, matrix, and arithmetic properties delegate to native
  setters and retain only Python ownership references.
- MatrixRec is inactive at construction and produces silent audio output, with
  no public arithmetic controls. Native state owns sample delay, fade duration,
  the legacy `roundf` fade conversion in both precisions, per-recorder progress,
  completion eligibility, trigger block, and block scratch. Processing performs
  no allocations or Python calls. The zero-second fade still rounds to one
  sample; an exact block fill triggers at sample zero of the following block.
  Partial fills retain the original trigger position, including delay behavior.
- MatrixRec `play` resets recorder progress/completion and delay counters while
  leaving the matrix's shared recording cursor unchanged. Restart after a
  partial stop therefore resumes matrix storage from that cursor. Changing
  destinations retains recorder progress and initial fade settings. If the
  current matrix shrinks below progress, processing clamps progress to its new
  end and reports completion once if still eligible. The effective fade length
  is capped at the current logical sample count before computing fade bounds.
- Shared access follows the native server's registry order without sorting or
  snapshots. Both processors offer explicit and `init_from_server` constructors
  that snapshot effective rate/block size; NewMatrix itself needs only
  dimensions and an allocator.

Python retains InputFader, channel broadcasting, list/text-file parsing, GUI/image
conversion, exceptions, and source/owner references. InputFader's minimum
crossfade remains unchanged. Native connection updates commit before replaced
Python references are released. Processor clear paths unregister and detach
streams before destruction; retained trigger wrappers keep their recorder alive,
and retained audio wrappers detach safely after their owner dies. The matrix
numerical/state macros in `include/pyomodule.h` have been removed now that their
sole storage implementation is native. Legacy writers use the native shared
recording helper. IFFTMatrix now borrows the native matrix descriptor directly.

Boundary corrections reject nonpositive/overflowing dimensions, empty/ragged
lists, negative/out-of-range cell indices, invalid matrix/audio connections,
negative sample delays, and nonfinite/negative fade durations before mutation.
Nonfinite/overflowing audio read positions produce a zero raw sample before
normal output arithmetic; Python normalized cell access raises an exception for
nonfinite/out-of-range coordinates. Matrix/image/blur variable-length stack
arrays have been replaced with checked allocated storage or owned scratch.
Python image conversion handles nonfinite/out-of-range values without undefined
integer conversion. These safety changes are separate from the preserved guard,
normalization, fade, and completion quirks identified above.

### Validation and review boundary

`tests/pytests/matrix_scenario.py` and `fixtures/matrix_legacy.json` freeze float
and double output captured before extraction: storage edits, interpolation,
MatrixPointer output, recording/fades/delays, and completion triggers. The
historical capture is retained intact; `fixtures/matrix_gaussian.json` explicitly
supplies the reviewed Gaussian blur expectations, independently calculated from
its new kernel. All other frozen outputs retain their pre-extraction expectations.
`src/asig/tests/legacy_matrix.h` independently retains the original interpolation
and recording algorithms; `test_matrices.c` compares numerical output, guarded
storage, cursors, and triggers over multiple dimensions, block sizes, and delays.
A separate direct two-dimensional Gaussian convolution checks the separable blur
on rectangular matrices and repeated passes. Impulse weights, constant-field
preservation, transpose symmetry, minimum workspace bounds, and unchanged guards
and cursors have explicit tests. The suite also tests allocator failures at every
owned allocation, failed replacement preserving state, shrink behavior, and
absence of processing allocations.

`tests/pytests/test_matrix_dsp.py` covers frozen output, nested-list conversion
failures, invalid connections and dimensions, live descriptor replacement,
shrink/restart, coordinate/arithmetic setters, owner collection, surviving
stream/trigger wrappers, channel expansion, effective server configuration,
image conversion, and mixed access by MatrixRecLoop/MatrixMorph (legacy at the
time of that review). Existing
`TestPyoMatrixObject` storage/interpolation tests remain applicable.
`src/asig/examples/matrices.c` demonstrates native same-block recording/reading
in registry order. The four file pairs are part of the umbrella header,
standalone build/install, Python float/double extensions, and public documentation.
The existing standalone workflow builds/tests this slice on Linux, macOS, and
Windows in both precisions.

Local verification on Linux (2026-11-27): all ten standalone C tests/examples
pass in each precision with address/undefined-behavior sanitizers; leak detection
is disabled because this environment runs under ptrace. Python matrix, table,
engine, and chorus regressions pass with `PYTHONMALLOC=debug`, alongside existing
matrix storage/interpolation tests and a text-file resize/roundtrip case. The
matrix characterization explicitly imports the workspace build and compares both
rebuilt Python precisions against the historical fixtures plus the reviewed
Gaussian blur expectations. Public Doxygen generation and installation of the new
headers/libraries succeed. Matrix public headers introduce no Doxygen warnings;
existing warnings in other object headers remain outside this slice.

The reviewed boundary covers descriptor layout and legacy dimension limits,
allocation/replacement contracts, shared cursor versus recorder progress,
guard-update quirks, trigger timing, shrink policy, Python lifetime boundaries,
and independent numerical comparisons. The Gaussian blur correction is
characterized separately from historical outputs. Further algorithm changes need explicit characterization and updated
expectations. MatrixRecLoop and MatrixMorph are now implemented in the separate
slice below and await review. Remaining table processors retain their individual statuses; the remaining
phase-vocoder extraction is recorded in its separate section below.

## Remaining matrix writers: implemented; awaiting review

The remaining DSP in `matrixmodule.c` now lives in `matrix_rec_loop.h/c` and
`matrix_morph.h/c`, one concrete object per pair. This slice leaves the accepted
NewMatrix/MatrixStream and one-shot MatrixRec resource contracts in place. Image,
text and nested-list conversion remain Python adapter responsibilities. Both new
pairs are exported by the umbrella header, CMake installation and both Python
precision builds. Their inactive constructors snapshot effective native server
configuration, and registration happens only after complete preparation.

`asig_matrix_rec_loop` owns silent output, scheduling, a separate trigger stream,
input snapshot storage and independent trigger progress. It borrows the live
matrix descriptor and input stream. The legacy trigger cadence is deliberately
preserved: one trigger per `width * height + 1` input samples, distinct from the
matrix's shared recording cursor. Matrix replacement, resize and stop/play retain
trigger progress. Recording snapshots the complete input block before writing,
including aliased storage; no render-time allocation or VLA remains.

`asig_matrix_morph` owns scheduling, silent output, an immutable copy of source
pointer membership and prepared interpolation storage. Only control sample zero
selects adjacent sources, with the original sample-precision clipping/remainder
and interpolation order. A full snapshot precedes sequential recording, preserving
source/destination aliasing, shared cursor position and existing guard updates.
Connected matrix edits and descriptor resizes remain live. Only selected source
pairs need matching dimensions during rendering; constructors and setters validate
all prepared sources. Destination growth beyond prepared logical capacity skips
writing until `set_matrix` prepares it again. Calling `set_matrix` after shrinking
also resets that logical capacity, matching the original prepared buffer bound.

Source-list membership is now prepared explicitly at construction or `setSources`.
Mutating the low-level Python list alone does not reconnect sources; call
`setSources` again. The public facade already built a private source list, so its
public-list edits did not previously reconnect sources. The adapter retains both
provider and stream snapshots, keeping the prepared connections alive even if the
caller's list changes. This boundary removes Python calls/list traversal from the
render callback. Matrix sample edits remain immediately visible. NaN control now
skips writing instead of reaching the former undefined float-to-int conversion;
positive/negative infinity retain their clipped endpoint behavior.

Native setters prepare allocations and validate dimensions before committing.
Bindings likewise retain new providers/streams before releasing old ones, expose
checked input/matrix/source properties, and protect server/stream identities.
The MatrixMorph facade validates all destinations before dimension-changing
updates, leaving its properties and connections unchanged on invalid input. GC
cleanup unregisters and detaches streams before releasing providers or native
storage; trigger consumers retain their looping recorder.

`tests/legacy_matrix_remaining.h` retains independent loop/morph kernels and
separate guarded matrix state. `test_matrix_remaining.c` compares every cell,
guard, cursor and trigger over 1x1, rectangular matrices, block lengths 1/7/17/64,
shared writers and aliased destinations. It also checks constructor allocation
failures, failed setter rollback, live growth, nonfinite controls, allocation-free
processing, resampling snapshots and delayed/duration scheduling. The Python
scenario's pre-extraction float/double capture is frozen in
`fixtures/matrix_remaining_legacy.json.gz`; the regression suite compares both
rebuilt extensions, including source edits, replacement, shrink/growth, aliases
and stop/restart. Binding tests cover failed construction, checked properties,
source snapshots/owner retention, provider cycles, trigger lifetimes, detached
and short streams, facade validation and resampling/scheduling. CI includes the
new native and Python suites. This implementation awaits review; it does not
extend the acceptance status of the earlier matrix resource slice.

Local Linux verification (2026-12-04): all 41 native tests pass in each precision
under address/undefined-behavior sanitizers (leak detection disabled for the
sandbox). The matrix, table, remaining FFT, spectral, trigger, engine and existing
base-object Python suites pass together: 254 tests with `PYTHONMALLOC=debug`.
Both precision captures match the frozen legacy output. New native sources pass
strict C99 compilation; installation and C++11 umbrella-header checks pass.
Public Doxygen generation adds no warnings for either new header; existing
warnings in unrelated headers remain.

## Plain FFT and coordinate conversion: reviewed and accepted

The FFT/FFTMain, IFFT, CarToPol, and PolToCar slice delegates to native objects
and was accepted on 2026-11-30 after implementation review and fine-tuning.
FrameDelta, FrameAccum, Vectral, CvlVerb, Spectrum, and IFFTMatrix are implemented
in the separate remaining FFT slice below and await review. The separately reviewed PVAnal/PVVerb/PVSynth slice and the remaining
phase-vocoder implementation are described below.
Shared interpolation and general VBAP are now implemented in their own slices;
retained packed/radix-2 FFT variants remain later work.

### Files and responsibilities

| Header/source pair | Implemented responsibility |
|---|---|
| `multi_output.h/c` | `asig_multi_output`: one processing-only scheduling stream, copied allocator/configuration, fixed component count, zero-initialized component blocks and stable raw descriptors |
| `output.h/c` | `asig_output`: one independently scheduled `asig_object`, copying a borrowed component before applying its own cached arithmetic |
| `fft.h/c` | `asig_fft`: analysis producer owning frame/window/twiddle state, borrowing one input, exposing `ASIG_FFT_REAL`, `ASIG_FFT_IMAG`, `ASIG_FFT_BIN` |
| `ifft.h/c` | `asig_ifft`: synthesis object borrowing real/imaginary streams and owning work storage, window and one ordinary audio output |
| `car_to_pol.h/c` | `asig_car_to_pol`: paired producer borrowing real/imaginary streams, exposing `ASIG_CAR_TO_POL_MAG` and `ASIG_CAR_TO_POL_ANGLE` |
| `pol_to_car.h/c` | `asig_pol_to_car`: paired producer borrowing magnitude/angle streams, exposing `ASIG_POL_TO_CAR_REAL` and `ASIG_POL_TO_CAR_IMAG` |
| `fft_kernel.h/c` | Checked split-radix transforms and twiddle preparation, independent of Python |
| `window.h/c` | Named window shapes preserving IDs 0–8, formulas, sample precision and Hann fallback |

Every object, including each base, has its own pair. All pairs are in the
umbrella header, standalone static/shared builds, install exports, public
Doxygen and both Python extension precisions. `examples/spectral.c` demonstrates
a device-free FFT → magnitude/angle → real/imaginary → IFFT graph with a
separately scheduled magnitude view and a block size that does not divide N.

### Streams, scheduling, and lifetimes

Register only a producer's processing stream, before its views and downstream
consumers. Raw descriptors are readable buffer views, never extra scheduled
producers. One callback computes all components once per block; selecting or
processing another view does not advance the producer. The renderer retains
its ordered, live registry traversal without dependency sorting.

An output view copies its selected block and applies its own native
mul/add/sub/div. Its play/stop/delay/duration state is independent of siblings
and the producer. Stopping a view zeros its audio buffer without changing raw
components. Stopping a processing-only producer leaves its last raw block
available to active views. Logical FFT/converter play/stop controls its
producer(s) and all views. No consumer-count suspension or lazy evaluation was
introduced. Direct native consumers can use raw components without allocating
output views when separate scheduling/arithmetic is unnecessary.

Converters intentionally compute paired components atomically from the same
input block. Each high-level pair now registers one producer plus two view
streams, replacing two independent computing streams. Low-level legacy
converter-base calls create a private producer plus one view; repeated named
selection creates no extra producer or buffer. Callbacks can no longer mutate
an input between the two component calculations. This scheduling-granularity
change is part of the accepted design; ordinary graph results are preserved.

Python `FFTMain_base`, internal `CarToPolMain_base`/`PolToCarMain_base`,
`FFT_base`, converter component wrappers and `IFFT_base` own native DSP state.
Each producer has its own concrete Python struct (`FFTMain`, `CarToPolMain`,
`PolToCarMain`), containing only its matching native processor and input
references. Processing, source updates and cleanup use concrete callbacks;
there is no shared producer union or runtime kind tag. Component wrappers
retain producers through Python object references and borrow their raw output
streams through the existing checked construction path. `SpectralOutput` remains
the shared Python component-view implementation, containing a producer reference
and `asig_output`, without combining concrete producer state.

`fftmodule.c` groups each object's struct, functions, properties and type metadata
together. The plain object sections follow FFT/FFTMain, IFFT, CarToPolMain/CarToPol,
then PolToCarMain/PolToCar; shared helpers and output-view code are kept together.
Forward-declared native-base accessors let the shared output adapter reference
converter producers defined after IFFT.

Wrappers retain server/Stream and source lifetimes; views strongly retain their
producer, so named Dummy outputs survive deletion of the parent facade. Native
connections commit before old Python references are released. Source properties
update checked native connections; server/stream identities are read-only.
Binding scheduling parsing now accepts stream/rate/block size directly through
`Asig_PlayStream`/`Asig_StopStream`, with existing audio-object entry points
forwarding to them. Destruction unregisters and detaches streams before freeing
storage. Native hosts must disconnect borrowed views before destroying producers.

### Names, layout, numerical behavior, and validation

Python keeps `"real"`, `"imag"`, `"bin"`, `"mag"`, `"ang"`, and the `inang`
argument. Native fields and selectors use `angle`; Python retains `"ang"`
without an additional alias. Angles are radians; bin values are
indices represented in sample precision. These are ordinary audio-rate sample
streams, not PVStream frames. IFFT accepts arbitrary compatible real/imaginary
streams; it does not infer alignment or resample them.

FFT producers and named lists retain overlap-major, then channel order, with
offset `size * overlap_index // overlaps`. Converter base lists interleave their
two components per expanded input pair. IFFT preserves valid broadcasting and
hop grouping, returning separate overlap outputs for user-controlled mixing.
Nonpositive overlaps and incomplete IFFT groups now raise exceptions.

The used legacy split-radix and window entry points forward into native helpers.
Forward FFT still divides by N; inverse FFT is unnormalized. Analysis and
synthesis both apply the selected window. Conversion retains sample-precision
`sqrt(real * real + imag * imag)`, `atan2(imag, real)`, and magnitude-times-
cosine/sine, including signed zero and nonfinite behavior. No `hypot`, phase
normalization or spectral sanitization was substituted.

Defined legacy slot behavior is preserved: negative FFT startup counters skip
writes, the Nyquist branch writes real without assigning imaginary, and upper
half-cycle output is zero. IFFT skips output writes during negative startup,
then applies arithmetic to the entire buffer, including retained slots. FFT
size replacement zeros raw component blocks; IFFT size replacement resets work
storage/counters while retaining its output buffer. These behaviors remain part
of the accepted migration; any complete-buffer zeroing change
requires separate characterization and review.

`asig_fft_size_is_valid` accepts powers of two from 2 through 2**27, additionally
bounded by allocation and signed-shift limits. Tests establish sizes 2 and 4 as
supported. Hop offsets must be in [0, N). Counts, allocation products, selectors,
sample rates and stream compatibility are checked before mutation.
`asig_multi_output_size_is_valid(frames, output_count)` centralizes positive
block/output dimensions and overflow checks for descriptor and sample allocations;
`asig_multi_output_init` uses it. Window counts retain the INT_MAX/2 limit;
`asig_window_generate` uses `size_t` for its size, index and Tukey-bound casts.
Singleton windows are defined as one, correcting legacy division-by-zero
behavior at length one; ordinary window formulas and unknown-selector Hann fallback remain.

Transform replacements prepare one frame/window/twiddle allocation before
committing. Failed allocation preserves configuration, counters and connections.
Raw descriptors/component storage remain fixed across transform-size changes;
block size and output count are immutable. Processing and in-place window
updates allocate nothing. Constructors support explicit configuration and
`init_from_server` snapshots of effective configuration. Hosts serialize edits
and processing and keep borrowed input/producer storage alive.

### Characterization and review boundary

`tests/pytests/spectral_scenario.py` and `fixtures/spectral_legacy.json` freeze
pre-extraction float/double output for complete multi-channel/overlap FFT →
CarToPol → PolToCar → IFFT chains, windows, nondividing block lengths, every named
component, and conversion quadrants/arithmetic. Fixture subprocesses explicitly
import the workspace build. The historical capture is retained unchanged.

`tests/test_spectral.c` compares split packing/sign/scaling and round trips with
an independent direct DFT, and all window shapes against frozen original
formulas in `tests/legacy_window.h`. It checks analysis/synthesis frame boundaries,
hop startup and retained slots, blocks shorter/longer than N, signed zero and
nonfinite conversion, paired raw outputs, independent view arithmetic/stop,
once-per-block producer execution, descriptor stability, invalid connections,
allocation failure and absence of processing allocations. The Python suite
covers frozen output in both precisions, parent/source
collection, live resize, independent views/arithmetic, retained connections,
legacy private-base calls, invalid sizes/hops/selectors and overlap grouping.
Concrete producer tests cover failed construction, source replacement through
producer/view properties, and collection of producer/view reference cycles.

Local validation uses Linux float/double builds, address/undefined-behavior
sanitizers (leak detection disabled under ptrace), standalone examples, rebuilt
Python extensions with `PYTHONMALLOC=debug`, prior migrated-object regressions,
public Doxygen and installation checks. The existing standalone CI matrix
includes Linux, macOS and Windows in both precisions; those remote runs are not
claimed as local verification.

Recorded validation includes 12 standalone tests/examples in each precision
under address/undefined-behavior sanitizers, and 106 Python regressions after
separating concrete producer structs. The final object-order changes rebuild
both Python precisions without warnings; all 23 targeted spectral/lifecycle
tests pass with `PYTHONMALLOC=debug`, including float/double fixture comparisons.
This acceptance covers the preserved numerical/reset behavior, paired scheduling,
stream/lifetime ownership, concrete Python producer layout, public API and
failure contracts. Remaining processors and numerical helpers need their own
migration plans and review boundaries.

## Remaining FFT objects: implemented, awaiting review

Status: **implemented; awaiting review (2026-12-04)**. This completes the DSP
extraction of `src/objects/fftmodule.c` without changing the accepted plain FFT
slice's review status.

| Header/source pair | Responsibility |
|---|---|
| `frame_delta.h/c` | Phase differences and legacy iterative wrapping, shared overlap history, stable raw outputs |
| `frame_accum.h/c` | Phase accumulation across overlap channels and frame boundaries |
| `vectral.h/c` | Magnitude smoothing and bin damping with scalar or first-sample block controls |
| `cvl_verb.h/c` | Prepared mono impulse partition transforms, accumulation and scalar/audio wet/dry kernels |
| `spectrum.h/c` | Windowed 50-percent-overlap FFT analysis, temporal/frequency smoothing and interpolated magnitudes |
| `ifft_matrix.h/c` | Matrix-derived magnitudes, serialized position/phase, inverse transform and native output arithmetic |

Each producer has its own concrete C and Python state. FrameDelta, FrameAccum
and Vectral use `asig_multi_output`; their independently scheduled component
adapters reuse `SpectralOutput`/`asig_output`. Input blocks are snapshotted into
owned scratch storage before the overlap loops, preserving feedback semantics
without variable-length stack arrays or Python calls during processing. Vectral
retains block-rate control sampling and precision conversion points. Output
descriptors remain stable across transactional frame-history replacement.

Wrappers retain copied input lists and their checked stream wrappers. Mutable
caller lists and returned property lists cannot bypass native connections.
Native input/control updates commit before old Python owners are released.
Clear paths unregister/detach streams before freeing state or releasing cyclic
source owners. Constructors snapshot the effective native server configuration;
invalid dimensions, incomplete overlap groups, selectors and mismatched streams
raise exceptions before registration. Failed allocation or resize leaves live
state intact. Extremely large/nonfinite phase differences no longer enter a
non-progressing wrap loop; ordinary phase-domain results retain the frozen loop.

CvlVerb takes prepared mono samples in C. Its Python adapter opens the shared
soundfile facade through the extension bridge, validates file/channel dimensions
and complete reads, selects the channel, then closes/frees preparation resources
before returning. It preserves partition normalization, wet gain of 100 and the
inherited partition-boundary loop-counter behavior, including skipped block tails
when a partition ends inside a block. That numerical behavior is characterized
and deliberately remains unchanged by extraction. A future timing correction
requires a separately characterized algorithm change.

Spectrum keeps display dimensions, scaling, frequency bounds and Python point
construction in its presentation adapter; analysis history, window/twiddle data
and magnitude interpolation belong to C. Point/list allocations are checked and
nonfinite/overflowing pixel coordinates avoid undefined integer conversion.
IFFTMatrix borrows the shared guarded descriptor and preserves its magnitude,
phase and inverse normalization formulas. Its facade setters now use the stored
overlap count and overlap-major channel index, correcting the undefined local
and wrong index that prevented exercising those native controls.

Validation lives in `tests/test_fft_remaining.c`, six independent frozen
`tests/legacy_*.h` reference loops, `tests/pytests/test_fft_remaining_dsp.py`,
`fft_remaining_scenario.py`, and the float/double `fft_remaining_legacy.json`
fixture captured before extraction. Native comparisons cover overlap counts,
non-dividing blocks, all window IDs, control transitions, impulse partitions,
output arithmetic, invalid connections, and every allocation point plus resize
rollback. Adapter regressions cover retained views, list snapshots, GC cycles,
detached stream wrappers, file/channel errors, facade setters, scheduling and
both resampling directions. All six pairs are included in CMake builds/install,
the umbrella API, Doxygen and both Python extension precisions.

## PyoPVObject and phase-vocoder chain: reviewed and accepted

PVAnal, PVVerb and PVSynth delegate to native objects. This slice was reviewed
and accepted on 2026-11-30. It establishes the descriptor/scheduling boundary
behind PyoPVObject and the end-to-end PVAnal → PVVerb → PVSynth effect chain.
PyoPVObject remains the Python facade; PVSynth remains a PyoObject producing
ordinary audio. The fifteen remaining processors are now extracted in the
separate 2026-12-08 implementation/review boundary below. Their earlier bridge/
lifetime updates alone did not constitute numerical extraction.

### Native objects and file pairs

| Header/source pair | Implemented responsibility |
|---|---|
| `pv_stream.h/c` | `asig_pv_stream`: borrowed magnitude/frequency rows, per-sample hop counts, FFT/overlap/rate/block metadata and block-validity flag; allocation/configuration/readability validation |
| `pv_object.h/c` | `asig_pv_object`: allocator, one processing-only scheduling stream, stable embedded PV descriptor, owned planes/row pointers/counts; transactional resize without unused audio output/arithmetic |
| `pv_anal.h/c` | `asig_pv_anal`: borrowed audio input, FIFO, rotation, FFT/window workspace, phase history and optional synchronous frame hook |
| `pv_verb.h/c` | `asig_pv_verb`: borrowed PV input, owned output/history, cached scalar/audio revtime/damp modes and explicit input preparation |
| `pv_synth.h/c` | `asig_pv_synth`: borrowed PV input, phase integration, inverse FFT/window/overlap-add buffers and ordinary asig_object output/arithmetic |

The five pairs are included in the umbrella header, standalone static/shared
builds, install exports, Doxygen and both Python precisions. Analysis and synthesis
reuse `fft_kernel.h/c` and `window.h/c` directly. They do not wrap the plain FFT
objects: overlapped FIFOs and phase/frequency histories differ from serialized
real/imaginary component streams. Constructors support explicit configuration
and `init_from_server` snapshots. Hosts serialize configuration and processing
and keep borrowed input storage alive until disconnected.

### Frame format, scheduling and preserved numerical behavior

For FFT length N and overlap count O, magnitude and instantaneous-frequency
planes have O rotating rows of N/2 bins; Nyquist is omitted. Frequencies are Hz,
not radians. Hop length H=N/O and input latency L=N-H define a count array of
one value per audio sample, ranging from L through N-1. Count N-1 marks a
completed hop at that sample. Descriptor addresses survive successful resize;
row/count storage can change and must be refreshed before processing.

Register analysis, effect and synthesis once each, in that order, with audio
controls before their consumers. PV descriptors are borrowed views and are
never scheduled independently. PV nodes have no unused audio allocation;
synthesis owns its standard audio stream. Multiple consumers do not advance the
producer. Reverb owns its output/history and does not edit its source.
Stopping PV processing preserves its existing ring/count contents, including
legacy downstream behavior on a stopped source.

Analysis retains the zero-padded first hop, windowing, rotation by H*overlap_row,
normalized forward transform, DC imaginary zero, phase wrapping/history and
frequency conversion `(phase_delta + bin*2*pi*H/N) * rate/(H*2*pi)`. The optional
frame hook runs after each completed analysis row, before FIFO shift/cursor advance.

Synthesis reads its current audio sample before processing the hop boundary.
It preserves frequency-to-phase integration, forced-zero Nyquist, unnormalized
inverse transform, inverse rotation, synthesis window, `1/sqrt(O)` amplitude
factor and overlap-add/FIFO shift. A dry round trip is not assumed to have unity
gain for arbitrary windows/overlaps; no COLA correction was substituted.

PVVerb preserves all four scalar/audio modes. Audio controls are read at the
hop-ending sample. Both controls are clipped to [0,1], then mapped through
`revtime*.25+.75` and `damp*.003+.997`; damping multiplies across bins. Rising
magnitude immediately replaces magnitude and frequency history. Otherwise both
blend toward the new input with the same decay coefficient. Revtime remains a
dimensionless factor, not seconds, and zero does not bypass the effect. Sample
conversion points, math precision and defined nonfinite behavior are preserved.

When more than O hops complete in one audio block, the rotating rows can be
overwritten before downstream traversal. The migration preserves those existing
ring/count results, including blocks larger than N; it does not invent immutable
per-event frames or a queue. A future correction requires a separate protocol,
numerical/timing characterization and review. Same-size analysis reset and
same-dimension source replacement preserve downstream history/cursors; changed
N/O resets the corresponding consumer workspaces as before.

### Validation, preparation and failure contracts

`asig_pv_stream_size_is_valid` checks positive block length, FFT-supported
power-of-two N>=8, power-of-two O in [1,N], and workspace/plane/row/count allocation
products. `asig_pv_stream_is_valid` checks the live block, rate/block compatibility,
readable rows and every counter bound before processing. Counts/FFT loop dimensions
remain checked int values; allocation products and row offsets use size_t.

Positive Python size requests retain checked upward power-of-two normalization;
overlap setters do likewise. Nonpositive/overflowing dimensions, N<8 after
normalization, O>N and non-power-of-two constructor overlaps are rejected before
allocation. The constructor overlap check now matches its documented contract.
Python size/overlap properties expose effective committed native dimensions;
failed edits preserve the previous configuration and connections.

Owned replacement buffers, twiddles and windows are prepared before commit.
Same-dimension PV plane reset reuses existing allocations. Native processing
functions allocate nothing; PVVerb/PVSynth expose explicit `prepare_input`
operations for source/configuration updates. Native hosts prepare in dependency
order outside processing. Python callbacks perform preparation at block entry
when upstream dimensions change, before native numerical processing. That live
control path can allocate and is not claimed to be hard-real-time-safe.

Failed preparation retains previous owned buffers. Failure while following the
current source invalidates the current PV block or silences synthesis, so a
consumer cannot read old workspace using new dimensions. Processing validates
this state and propagates it downstream. Explicit replacement with an invalid
new source preserves the existing connection. Python adapters report failures
once per status change without leaving an exception pending in a void callback,
and retry at a later block boundary. This is a node transaction, not a graph-wide
rollback of an already committed upstream size change.

### Python adapters, callbacks and legacy interoperability

PVAnal, PVVerb and PVSynth have separate concrete Python structs, each owning
only its native processor and lifetime references. Each struct is grouped with
its functions, properties and type metadata. Native scheduling/arithmetic use
existing binding helpers; Python retains InputFader, channel/list expansion,
parameter automation and public constructors/play/stop/duration interfaces.

PVAnal's optional C frame hook receives borrowed magnitude/frequency rows,
number of bins and hop-ending block offset. Native-only operation has no Python
dependency or per-hop allocation. The Python hook retains the callable and owner,
creates the two float lists under the existing GIL boundary and calls it once
per hop/channel. Callback errors retain print-and-continue behavior; invalid
callback assignment raises a normal TypeError.

Size/overlap and low-level audio-source edits requested from an analysis callback
are queued until the next block entry, protecting storage still in use. Callback
replacement/removal and in-place window changes remain synchronous. Recursive
manual server processing from callbacks now raises RuntimeError before traversal;
a render-in-progress flag prevents a recursive PV callback from advancing the
rest of the graph twice. Native hooks must not destroy, move or structurally
reconfigure their active processor. These reentrancy safeguards are explicit
boundary corrections, separate from normal numerical parity.

PVStream is a GC-aware native descriptor view that retains its owner. An
unbound or detached wrapper has a null core. Source resolution validates live
rate/block/frame compatibility and retains both input and descriptor. Input
replacement resolves before committing/releasing old references. The subsequent
legacy cleanup removed fallback metadata, compatibility getters/setters and
legacy creation helpers after all producers adopted native descriptors. Audio
clear paths unregister and detach before releasing providers or interpreter
resources, including cyclic graphs reachable through collected PV owners.

Scalar/audio binding conversion now validates a control stream's block length
before committing native state or releasing its previous owner; arithmetic uses
the receiver's asig_object block length. InputFader construction/replacement also
uses checked audio-source resolution and commits source/stream references together,
with GC traversal/cleanup for both source wrappers. Its fade algorithms were
legacy at this review; they now live in the separate InputFader slice below.
These checks prevent short resampling-block sources from causing reads
past their buffers and leave previous connections intact on rejection.

### Characterization and review boundary

`tests/pytests/pv_scenario.py` and `fixtures/pv_legacy.json` contain pre-extraction
workspace captures in float/double: per-hop analysis magnitude/frequency frames,
dry and wet stereo audio, nondividing and oversized blocks, windows/overlaps,
all scalar/audio reverb modes and decay tails. Initial rebuilt output matches
these captures exactly in both precisions; regression comparisons retain
precision-appropriate tolerances for math-library rounding.

`tests/legacy_pv.h` retains independent pre-extraction phase-vocoder loops with
direct DFT/inverse transforms replacing the FFT kernels. `tests/test_pv.c`
compares frames, hop counts, reverb history and synthesized audio, with
magnitude-weighted frequency tolerance for ill-conditioned near-silent bins.
It tests DC, omitted Nyquist, impulse synthesis, notification offsets,
allocation failures during initialization and replacement, preserved storage,
invalid counts, failure propagation/recovery, descriptor stability and absence
of steady-state allocations. `examples/phase_vocoder.c` runs Sine → PVAnal →
PVVerb → PVSynth plus a dry branch, checking finite output and a nonzero reverb
tail after silence without devices or files.

`tests/pytests/test_pv_dsp.py` checks workspace captures, dimension normalization
and rejection, failed edits, live resize following, source/control replacement,
arithmetic, effective resampling configuration, retained descriptors/schedules,
callback exceptions/replacement/deferred edits/parent deletion, reentrant render
rejection, GC cycles and migrated/legacy PVTranspose/PVGate/PVDelay chains.
Existing TestPyoPVObject behavior and prior object/engine suites remain applicable.

Local Linux verification: all 14 standalone C tests/examples pass in each
precision with address/undefined-behavior sanitizers (leak detection disabled
under ptrace). All 232 Python tests across the new PV suite, prior migrated-object
suites and test_baseObjects pass with PYTHONMALLOC=debug. Existing tests that
write temporary files under the home directory use a test-only /tmp path redirect
in this sandbox; no source behavior or HOME environment value is changed for
that check. Both rebuilt extensions preserve the workspace float/double captures.
Installed C libraries compile and run the phase-vocoder example in both
precisions. Strict native compilation, public Doxygen and installation checks
pass; the new PV headers introduce no Doxygen warnings. Remote Linux/macOS/Windows
CI results are not claimed as local verification.

The accepted review boundary covers the native API, frame/phase/reset protocol,
resize preparation, callback boundaries, legacy bridge, checked source/control
connections and shared lifecycle correction. Preserved ring-overwrite and
same-size reset behavior remain explicit contracts; future changes need separate
characterization and review. The remaining algorithms and numerical helpers are
covered by the separate implementation below; their bridge compatibility alone
did not mark them as migrated.

## Remaining phase-vocoder processors

Status: **reviewed and accepted (2026-12-09)**. This completes numerical
extraction of `src/objects/phasevocmodule.c`. The earlier accepted PVAnal,
PVVerb, PVSynth and shared frame/scheduling APIs retain their review boundary;
the fifteen remaining processors are accepted by the separate review on 2026-12-09.

| Concrete native pair | Responsibility |
|---|---|
| `pv_add_synth.h/c` | Additive oscillator-bank synthesis, frequency/amplitude ramps and audio arithmetic |
| `pv_transpose.h/c` | Spectral bin remapping and frequency scaling |
| `pv_gate.h/c` | Threshold/damping and inverse spectral gating |
| `pv_cross.h/c` | Magnitude crossfade retaining the first input's frequencies |
| `pv_mult.h/c` | Magnitude multiplication retaining the first input's frequencies |
| `pv_morph.h/c` | Magnitude/frequency morphing |
| `pv_filter.h/c` | Direct or scaled guarded-table magnitude filtering |
| `pv_delay.h/c` | Per-bin spectral delay/feedback histories |
| `pv_buffer.h/c` | Spectral recording and indexed/pitch-scaled playback |
| `pv_shift.h/c` | Frequency shift and integer-bin displacement |
| `pv_amp_mod.h/c` | Independent per-bin amplitude modulators |
| `pv_freq_mod.h/c` | Per-bin frequency modulation and remapping |
| `pv_buf_loops.h/c` | Per-bin recorded-frame looping with deterministic/random speed distributions |
| `pv_buf_tab_loops.h/c` | Recorded-frame looping with live table-selected speeds |
| `pv_mix.h/c` | Magnitude-selected spectral mixing |

`pv_modulation.h/c` provides the shared guarded modulation-waveform numerical
helper. `pv_internal.h` is private bounds/wrapping glue, excluded from installed
headers and public Doxygen. All pairs are unconditional core sources and are
included in static/shared builds, installation, the umbrella header and Python
source lists. Each concrete native object has its own header/source pair.

Each spectral processor owns an `asig_pv_object` with a stable output descriptor;
PVAddSynth owns ordinary `asig_object` audio/arithmetic state. Sources, audio
controls and guarded table descriptors are borrowed; native hosts keep their
owners alive through connection lifetime and serialize graph edits/rendering.
Constructors are inactive/unregistered and snapshot the effective server rate
and block length. Python facades retain broadcasting, activation, arithmetic and
input/table selection. Bindings retain original providers and resolved streams,
expose checked native-backed properties and detach/unregister wrappers before
native destruction. A retained PV output descriptor now retains its producer and
upstream graph, matching the accepted native PV ownership model; legacy fallback
descriptor creation sites and their numerical/resource implementations have
been removed from this source. Shared compatibility accessors remain available.

Original scalar/audio kernels, hop-ending control sampling, sample conversion
points, arithmetic order, overlap-row rotation and same-dimension histories are
preserved. Output planes/counts retain the accepted ring-overwrite protocol for
blocks containing more hops than overlap rows; no frame queue is introduced.
Two-input kernels require matching rate, block, FFT and overlap dimensions and
keep their original first-input hop schedule. PVAddSynth retains its guarded
sine table, advance-before-lookup order, per-hop linear amplitude/frequency ramps
and original initial-frequency conversion. Its partial setters retain clipping
and oscillator-history resets. PVDelay keeps its original direct bypass for
zero delay, feedback/write order and scaled-table interpolation. PVBuffer keeps
record-before-read order and its indexed bin remapping. Buffer/loop play restarts
recording, loop play also resets pointers, and reset methods preserve recorded
frames. Modulator play preserves phase until explicit reset. Existing cached
loop-speed endpoint/mode behavior across dimension resets is retained.

Modulation shapes retain their original values, guard sample and random draw
counts. Loop distributions retain all seven modes, including the original
float intermediate in deterministic distributions. The Python loop-mode setter
continues ignoring selections outside 0–6. Native objects use an owned
fallback RNG or an explicitly borrowed shared state; Python connects the module's
existing state so random table generation, live shape/distribution changes and
other random processors preserve interleaved draw ordering. Native processing
contains no Python dependency, allocations or host callbacks.

Dimension changes use explicit native `prepare_input` calls outside rendering.
Workspaces, row pointers and owned PV storage are prepared before commit;
allocation failure keeps previous owned allocations. Same dimensions preserve
history; changed dimensions reset the corresponding caches, planes and counts.
Python adapters prepare at block entry to follow live upstream changes, then run
the allocation-free kernel. That control path can allocate and is not claimed
to be hard-real-time safe. Failure following an already changed upstream source
invalidates the current spectral block or silences additive output; downstream
nodes propagate invalidity. A later successful prepare recovers. Explicit invalid
replacement leaves the previous connection and usable output intact, including
replacement of either source in a two-input processor. This is a node transaction,
not a graph-wide rollback. Preparation errors are reported once per changed
status without leaving an exception pending in a render callback.

Intentional safety changes are separate from normal-domain parity: storage
lengths must be finite/positive and round to at least one hop; allocation products,
partial/bin products and int conversions are checked. Failed length/partial edits
preserve the previous configuration, histories and buffers. PVBuffer index one
now selects the last stored frame instead of reading past its allocation.
Negative/nonfinite/out-of-range remapping indices are suppressed; extreme shifts
are bounded before integer conversion. Phase wrapping preserves ordinary repeated
addition/subtraction but uses bounded fmod fallback for extreme increments, and
nonfinite pointer updates are repaired before a later lookup. NaN delay-table
entries select zero delay. Scaled table access respects the supplied guard even
when sample-precision rounding reaches an endpoint. Short/detached sources,
invalid providers, malformed counts and incompatible second sources are rejected
before kernels can access them. Invalid constructors leave no registered streams.
Table properties retain the original provider as well as the resolved live
guarded descriptor; edits and resizes remain visible without per-render Python
lookups. The accepted analysis callback mutation/defer/GIL protocol remains in use.

Pre-extraction float/double fixtures cover all fifteen processors over four
rate/block/FFT/overlap configurations, including oversized blocks, every control
family, live table changes, shapes/random draws, recording/looping, stop/play,
reset, additive partial changes and source replacement. Rebuilt samples match
exactly in both precisions. `tests/legacy_pv_remaining.h` retains independent
original loops; native tests publish synthetic magnitude/frequency/count planes
and compare all kernels and control combinations without relying on FFT analysis
or synthesis. They verify allocation-free processing, each constructor allocation
failure, every resize-allocation rollback/retry, malformed-input suppression,
explicit connection rollback, endpoint/wrap safety and transactional control edits.
Python tests cover retained descriptors/providers/tables, cycles, detached
streams, resize recovery, effective resampling snapshots and checked setters.
Local Linux validation (2026-12-08): all 120 accepted/new PV Python tests pass
under the debug allocator; the broader DSP/base-object selection passes 1,960
tests with 6 skipped. ASan/UBSan standalone suites pass all 51 tests in each
precision, with follow-up native checks for the final explicit-input rollback
and extreme-index cases. Installed static/shared Release C consumers exercise
all fifteen APIs in both precisions; public headers and the consumer compile as
C++11. All sixteen new sources compile as strict C99 with warnings treated as
errors in both precisions. Doxygen adds no warnings for new headers, and
whitespace checks pass. The native test, Python suite and installed-consumer
checks are added to the existing CI matrices. macOS/Windows runtime validation
was not performed locally.

## Remaining oscillators and table processors: reviewed and accepted (2026-12-06)

All remaining numerical processing in `src/objects/oscilmodule.c` now lives in
26 concrete native header/source pairs. The earlier Sine and TableRead
implementations retain their existing review boundaries and binding code.
The new objects reuse `asig_object` arithmetic/scheduling and the existing
guarded table/interpolation boundary. Alternate chaotic outputs compose
`asig_output` with independent arithmetic and scheduling. Native construction is
inactive and unregistered, snapshots effective server configuration and leaves
failed initialization safe to destroy. Each concrete object has its own pair.

| Native pairs | Processing |
|---|---|
| `fast_sine.h/c`, `sine_loop.h/c`, `phasor.h/c` | Parabolic sine approximation, sine feedback and phase ramp |
| `table_osc.h/c`, `osc_loop.h/c`, `osc_trig.h/c`, `pulsar.h/c` | Guarded waveform interpolation, table feedback, exact-one trigger resets and pulse/envelope synthesis |
| `pointer.h/c`, `pointer2.h/c`, `table_index.h/c`, `lookup.h/c` | Normalized, adaptively smoothed, integer and bipolar table reads |
| `fm.h/c`, `cross_fm.h/c`, `blit.h/c`, `sum_osc.h/c`, `super_saw.h/c`, `rc_osc.h/c` | Frequency/cross modulation, impulse train, sum of cosines, detuned saws and RC waveform |
| `rossler.h/c`, `lorenz.h/c`, `chen_lee.h/c` | Independent chaotic integrators and stable alternate raw output descriptors |
| `rossler_alt.h/c`, `lorenz_alt.h/c`, `chen_lee_alt.h/c` | Typed independently scheduled alternate-output copies |
| `table_scale.h/c`, `table_fill.h/c`, `table_scan.h/c` | Forward table arithmetic, continuous recording and sequential playback |

`oscillator_table.h/c` supplies the exact fixed sine/cosine constants in selected
sample precision. SuperSaw retains its original fixed detune/balance values.
`oscillator_internal.h` is private wrapping/conversion glue, excluded from the
installed API and public Doxygen. CrossFM allocates its four control blocks during
initialization instead of creating variable-length arrays during rendering.

All scalar/audio dispatch combinations preserve the original dedicated kernels,
conversion points, operation order, math precision, increments and reset behavior.
FastSine keeps its clipped initial phase and constructor quality, one-sided phase
wrap and optional approximation correction. Its reset restores the initial phase.
Osc and OscTrig advance before lookup; Phasor emits before advancing. OscTrig
resets only for a trigger sample equal to one. SineLoop/OscLoop keep their last
feedback sample; Pointer2 keeps both smoothing memories and the last table
position, using the live table sampling rate in its adaptive coefficient.
Pulsar keeps sample-precision phase, duty-cycle selection and independent waveform/
envelope interpolation. FM/CrossFM keep both phases and feedback state; SumOsc
retains its DC blocker. SuperSaw retains seven double-precision phases and filter
history. Chaotic integrations retain sample-precision states, normalization and
legacy divergence/nonfinite output at some settings and rates.

Borrowed table descriptors remain live: edits, storage/length replacement and
sampling-rate changes are observed without resetting history. TableFill play
resets recording position; ordinary stop retains it. TableScan reset clears its
position. Both normalize a position beyond a resized table before the next access.
TableScale preserves forward aliasing order, writes only the shared logical table
prefix and leaves guard samples and excess output samples unchanged. Scalar
arithmetic covers that entire prefix. Audio arithmetic now limits writes to the
available control block, leaving a longer tail unchanged instead of reading past
its buffer. Reverse audio arithmetic uses the native division/subtraction kernels;
the previous binding had no valid dispatch for those modes. TableFill/TableScale
continue to leave their main output buffers zero and do not postprocess them.

Ordinary defined phase wraps and integer conversions retain their original
operations. Extreme/nonfinite conversions are bounded before casts; overflowing
wraps use a remainder, and invalid table lookup positions map to zero. Exact or
rounded endpoints that could read beyond a guard are normalized safely. Invalidated
table descriptors supply silence or skip table edits until restored. Nonfinite
controls may still propagate through numerical state/output where the original
arithmetic permits it; the migration does not add frequency clamps or alter
chaotic integration equations.

Python retains parsing, expansion, waveform/input/control owners and stream
wrappers. All original methods, number slots and attributes are retained;
attributes now read/write checked native state, and server/stream/producer identities
are read-only. Fm/CrossFm retain their `carrier` property. Required index/input/
trigger sources must expose compatible initialized blocks. Alternate views validate
the concrete producer, server and effective configuration, retain its owner and
borrow a stable raw descriptor. A stopped producer leaves its last raw alternate
block available. GC unregisters and detaches before releasing native storage or
providers; surviving wrappers detach safely. Render callbacks have no Python
calls or dynamic allocation.

Interpolation accepts 0 (normalized to linear) through 4; other values now raise
instead of leaving an invalid or stale dispatch pointer. FastSine constructor
quality still clips to 0/1, while invalid quality setter values now raise. Facades
validate complete interpolation/quality lists before changing any instance or
stored property. Failed native table/control updates preserve settings and owners.

Independent original kernels, fixed data, wrapping and interpolation compare
all scalar/audio combinations, every sample and persistent numerical state,
all arithmetic modes, interpolation/quality/smoothing edits, reset, required
triggers, table effects and raw alternate blocks at multiple rates/block lengths.
Fault-injecting allocators check every owned allocation and callback allocation
counts. Additional native tests cover rejected connections, minimal guarded tables,
nonfinite/extreme controls, table shrink/invalidation, bounded and reverse table
arithmetic, effective resampling snapshots, independent instances and scheduling.
Pre-extraction fixtures freeze both precisions, stop/restart, facade control edits,
live table replacement and table-write snapshots. Adapter tests cover native
properties, retained providers, cycles, short/detached controls, typed view
lifetimes/configuration, rejected constructors, facade expansion and atomic list
validation. All pairs are in the umbrella header, native build/install, both
Python precision builds, public Doxygen and CI test selection.

Local Linux verification (2026-12-06): all 48 native suites pass in each
precision under address/undefined-behavior sanitizers, with leak detection
disabled for the sandbox. The final combined Python regressions pass with
`PYTHONMALLOC=debug`: 1,042 tests, including 339 new oscillator adapter tests.
Both precision captures match the frozen legacy outputs, including matching
nonfinite chaotic samples and exact table-write snapshots. Strict C99 warning
checks pass for all new native sources. Public Doxygen adds no new oscillator-
header warnings. Installed C++11 consumers build and exercise all 26 new types
in both precisions under the same sanitizers. The earlier Sine and TableRead
adapters remain byte-identical to their pre-batch implementations.

## OscBank: reviewed and accepted (2026-12-06)

`osc_bank.h/c` now owns all numerical processing from
`src/objects/oscbankmodule.c`: partial frequencies and phases, waveform lookup,
amplitude slope, jitter, interpolated random frequency/amplitude targets, and
output arithmetic/scheduling through `asig_object`. The eight per-partial arrays
share one checked, zero-initialized native workspace. Construction is inactive
and unregistered, snapshots effective server configuration and consumes no RNG
words; failed initialization is safe to destroy. Partial counts must be positive
and allocation products must fit size_t. The Python facade validates complete
count lists before constructing any bank.

Seven scalar/stream controls are sampled once per block, retaining the original
double-to-sample conversions, coefficient order and linear table interpolation.
The bank borrows a stable `asig_table` descriptor with a guard sample and reads
its current storage/length each block. Table replacement retains phases and
modulation history. Initial gain remains 1/num, with successive gains multiplied
by slope. Stop/play retains all numerical state.

Jitter and random-target generation borrow the explicit shared `random.h/c` word.
The adapter preserves the existing server seed counter after successful control
setup and registration, without a constructor draw. First-render and simultaneous
frequency/jitter edits preserve repeated frequency recomputation and its RNG draw
order. Local 16-bit recurrences use unsigned arithmetic to preserve their low-bit
sequence without signed overflow. A jitter value of exactly one enables jitter;
other integer values remain supported. A change to exactly zero also resets
phases at the next render, as before.

Random depths select the original four processing branches by exact comparison
with zero. Only new target generation clamps depths to [0,1]; amplitude mixing
continues to use raw arnda. Random rates update their increments only when a new
target is chosen. Times subtract one at most once per block, even at rates above
the block rate. Disabling modulation freezes its history; re-enabling resumes it.

Phase wrapping retains the original integer operations whenever their casts and
products are defined. Overflowing wraps use a bounded remainder instead;
nonfinite phases map to zero. Exact negative periods and rounded endpoints now
normalize to sample zero instead of reading beyond the table guard. Tables must
have a valid positive length no greater than INT_MAX. Invalidated live descriptors
supply silence before arithmetic and freeze phase, modulation and RNG history.
These protections isolate previously undefined reads/conversions from ordinary
numerical behavior.

The Python adapter retains the waveform stream and all control/arithmetic
providers, exposes checked native-backed properties, and keeps server, stream
and partial count read-only. Failed table/control replacements preserve native
settings and owners. GC unregisters and detaches before destroying storage or
releasing providers, so surviving output wrappers fail safely. Rendering performs
no Python calls or allocations.

Independent original kernels compare every output sample, all eight arrays,
modulation times/increments and shared RNG words. Tests cover all 128 scalar/
stream combinations, all four modulation branches and nine arithmetic modes,
multiple rates/block lengths/partial counts, jitter changes, target clipping,
latched rates, table storage/length replacement, RNG reconnection, allocation
failures, invalid connections, extreme phase safety, resampling snapshots,
isolation and delayed/duration scheduling. Pre-extraction Python fixtures freeze
both precisions, negative frequencies, arithmetic, table/type edits, later bank
construction and shared Noise draw order. Adapter tests add provider retention,
cycles, short/detached sources, rejected updates, failed-constructor RNG/registry
preservation and facade expansion. The pair is in the umbrella header, CMake
build/install, both Python precision builds, public Doxygen and CI selection.

Local Linux verification (2026-12-06): 703 selected Python regressions pass with
`PYTHONMALLOC=debug`; both precision captures match their frozen legacy output.
All 47 native suites pass in each precision under address/undefined-behavior
sanitizers, with leak detection disabled for the sandbox. Strict C99 warning
checks pass for the native source and its independent reference suite. Public
Doxygen generation adds no OscBank-header warnings. Installed C++11 consumers
build and render a shared-RNG Noise-to-OscBank graph in both precisions under
the same sanitizers.

## Remaining table owners and recording processors

Status: **reviewed and accepted (2026-12-11)**. All 25 concrete objects in
`src/objects/tablemodule.c` now use standalone native storage or processing state.
This completes the module beside the previously extracted DataTable and TableWrite.
Each remaining concrete type has its own public header/source pair:

- HarmTable, ChebyTable, HannTable, SincTable, WinTable, ParaTable, LinTable,
  LogTable, CosTable, CosLogTable, CurveTable, ExpTable and AtanTable use
  their respective `*_table.h/c` pairs. Native owners allocate samples and the
  interpolation guard, retain generation controls, and generate from borrowed
  harmonic arrays or typed `asig_table_point` breakpoints. ChebyTable's
  normalization-curve algorithm is native too. Python retains list conversion,
  point-list scaling on resize, drawing coordinates and public list references.
- `new_table.h/c` owns duration-based allocation, feedback, sample rounding and
  size/length changes, including original sample-rate conversions and resize guard behavior. `pad_synth_table.h/c` owns harmonic spectrum generation,
  inverse FFT, normalization and transactional table/workspace replacement.
  PadSynth retains the C-library rand sequence and the Python constructor's
  time-based seed; native callers may seed it themselves and serialize access.
- `shared_table.h/c` owns POSIX shared-memory names, mapping, initialization,
  unmapping and creator unlink. Existing mappings survive unlink; hosts agree on
  size/sample precision and provide cross-process synchronization. Windows
  reports unsupported operation. Mapped storage cannot be resized through the
  ordinary allocation API; Python setData requires the existing logical length.
- `snd_table.h/c`, in the always-available SOUNDFILE component, owns bounded
  channel decoding, file-region selection, append/prepend/interior splicing,
  square-root crossfades and envelope extraction. Reads use bounded frame chunks
  and commit completed storage atomically. Paths are consumed within calls.
  Python handles filesystem argument conversion, exceptions and waveform drawing.
  File-rate metadata and the sample-precision creation-time host rate retain their distinct uses;
  regions use file-rate seconds and splice/fade sample counts use host-rate seconds.
  Splices preserve the legacy integer file-duration test that selects append.
- `table_rec.h/c`, `trig_table_rec.h/c`, `table_put.h/c` and `table_morph.h/c`
  own recording progress, triggers, fade state, interpolation and scratch storage.
  `table_rec_time_stream.h/c` and `trig_table_rec_time_stream.h/c` own position
  output, scheduling and all nine arithmetic modes. Python retains compatible
  providers, destination descriptors, trigger wrappers and recorder/view lifetimes.

TableRec preserves the distinction between partial-fill completion and exact
block-end completion on the next block. TrigTableRec preserves sample-equals-one
triggering, its within-block restart offset, completion-trigger positions and its
original fade formulas. TablePut records only changed values and retains its last
value across play. Shared descriptor cursors and feedback retain server registry
ordering. Time views borrow their producer and observe its current position block
when scheduled after it. Initializers leave processing streams inactive and
unregistered; hosts keep initialized objects stationary and retain borrowers.

TableMorph snapshots and retains source descriptors in setSources. Interpolation
uses the first control sample, the original clipping/fmod conversion and the
minimum participating table length, with a complete scratch pass before recording
so aliases keep their original ordering. Its scratch allocation can grow when a
participating destination grows; this control-rate operation may allocate and
skips the write on allocation failure. The fixed-block recording/time-view loops
allocate no storage and invoke no Python code. All host edits must be serialized
against rendering and all exported buffers released before storage replacement.

Accepted behavior changes for this slice:

- Generated-table sizes must lie between 2 and INT_MAX/2; PadSynth sizes round
  upward to a supported power of two, starting at eight. Invalid dimensions,
  nonfinite generation controls, malformed point arrays and resource failures
  raise errors instead of permitting invalid allocation/index conversions.
  Native initialization/failing resize remains safe to destroy and preserves
  borrowed descriptor addresses. Undefined uninitialized table prefixes now
  start at zero. Existing list/guard update rules remain on defined paths.
- TableMorph list edits require another setSources call. Numerical processing no
  longer calls getTableStream on list entries each block. Failed source edits
  preserve the prior connection; setSources no longer mistakenly treats its
  source list as the destination table. Connection identity fields are read-only.
- NewTable initial lists are padded/truncated into owned samples without mutating
  the caller's list. Growth zero-fills newly exposed samples. NewTable and
  PadSynth setData dispatch through their concrete native resize implementations.
- Recorders clamp stale progress after destination shrink. Source/table/trigger
  references and exported storage keep their owners alive; collection detaches
  streams before native storage is released. SharedTable now unmaps its mapping,
  owns its copied name and checks an existing mapping's file length before use.
- SndTable rejects invalid channels, empty regions, truncated reads and invalid
  envelope counts before mutation. Long-file reads stop at the requested region.
  Too-short interior crossfades are clamped to zero, and zero-fade interior inserts
  preserve the old tail instead of using uninitialized loop indices. These paths
  previously allowed overruns, invalid arithmetic or undefined sample contents.

Native frozen generator fixtures and Python float/double fixtures characterize
samples, regeneration, resize, edits, sound-file regions/crossfades and recording
behavior. Native tests exercise typed position views, completion boundaries,
recording feedback, malformed dimensions, scratch ownership and allocator failure.
Python tests add buffer/export lifetime, collectible provider ownership, checked
replacement, source-list snapshots, PadSynth workspace resizing and POSIX mappings.
File tests run against libsndfile and the built-in WAV backend. Installed C/C++11
consumers exercise core rendering and the independent SOUNDFILE component through
both static and shared targets in both precisions; CI includes the new suites.
The shared SOUNDFILE library now resolves its sibling core library relative to
its installed location, including consumers that call only file-component APIs.

Validation: all 58 native suites pass in each precision under address/undefined-
behavior sanitizers (leak detection disabled in this sandbox). The full Python
regression run passes 2,319 tests with six skips, including 49 new table tests.
Installed C and C++11 consumers pass with static/shared linkage in both precisions,
including built-in WAV-only file support. Strict C99 checks pass; public Doxygen
adds no warnings beyond the same 25 pre-existing unrelated warnings. Linux results
are local; macOS/Windows remain CI checks.

## Signal constants, ramps and portamento callbacks

Status: **reviewed and accepted (2026-12-10)**. All three concrete objects
in `src/objects/sigmodule.c` now have separate native pairs: `sig.h/c`,
`sig_to.h/c` and `var_port.h/c`. Each owns an `asig_object`, fixed configuration,
arithmetic and numerical state; Python retains only provider/callback ownership,
argument conversion and scheduling adaptation. Native initialization is inactive
and unregistered and snapshots effective server rate/block length. Hosts keep
initialized storage stationary, retain borrowed controls and serialize access.
Native rendering allocates no storage. VarPort alone can invoke an explicit host
completion callback; Sig and SigTo invoke no host code.

Sig preserves scalar-to-sample conversion and direct per-sample copying from a
connected value stream before applying all nine arithmetic modes. Python Sig
construction computes its first complete block after controls/arithmetic are
configured, even before play. Later value/arithmetic setters do not render eagerly.
Scalar getters retain the stored double precision. NaN, infinity and numeric
sample overflow remain usable signal data, including through Sig control sources.

SigTo preserves target-change detection at sample precision and samples duration
only when a target changes. A scalar target samples audio duration at index zero;
audio targets use duration at the changed sample. Positive durations truncate
seconds*sample_rate into sample counts, prepare the original increment, advance
before output and land exactly on the final ramp sample. Nonpositive durations
select an immediate transition. Duration changes alone do not restart an existing
ramp, and target/value-source changes retain the current ramp value/history.
Its constructor output is the raw sample-precision initial value, with arithmetic
applied only after the first processed block. Stop/play retains ramp state.

VarPort retains sample-precision value/time controls, target-or-duration restart,
its time_step+1 increment, target landing, full-block counter updates and a
truncated (time+0.1)*sample_rate completion threshold. Completion is tested once
after generation, clears flag before notification and precedes output arithmetic.
The callback may reenter value/time setters to prepare a subsequent ramp; changing
arithmetic affects the current raw block. A stop from the callback clears that raw
block before the normal postprocessing phase. Callback exceptions retain the
existing Python printing/clearing behavior and arithmetic still finishes.

The original low-level VarPort omitted-time behavior is explicit: default time
and last_time are .025 seconds, but cached time_step/timeout initially remain zero
until setTime is called. This permits first-block completion when time is omitted.
The facade supplies its default time explicitly. SigTo/VarPort both expose raw
initial constructor output without arithmetic. Play never resets their ramp or
completion histories. Native VarPort exposes a typed borrowed-owner callback;
Python invocation stays in a trampoline that snapshots callable/argument references
across reentrant setters and GC. None disables notification at construction; the
existing setFunction API continues requiring a callable.

Checked native-backed value/time/arithmetic properties replace unsafe raw member
assignment. Bindings retain original providers/resolved streams and traverse them
and callback owners for GC. Clear unregisters and detaches wrappers before native
destruction or provider release. Server and stream identities are read-only.
The existing Python facades, channel expansion and SigTo/VarPort out bypass remain
unchanged. Native edits are per-object transactions; facade list broadcasting is
not a whole-graph transaction.

Accepted behavior changes for this slice:

- Scalar durations must produce finite signed 64-bit sample counts after their
  original sample conversion. Invalid or overflowing duration edits raise without
  changing settings/connections. Invalid live SigTo durations use an immediate
  transition rather than an undefined float-to-integer conversion.
- Counters use signed 64-bit storage across platforms. VarPort's running count
  saturates instead of overflowing near its upper bound; defined normal-duration
  results and callback blocks remain unchanged.
- Bad, detached or short providers preserve the previous native connection and
  retained owner. VarPort rejects nonnumeric values instead of silently restoring
  the last target. Invalid callback assignment/construction raises TypeError;
  setFunction no longer returns a value with a pending exception.
- VarPort callback references are retained safely across reentry and destruction
  of user references. Checked low-level value/time/function properties are added
  for consistent native-backed state access.

All three pairs are unconditional CMake/setuptools core sources, installed public
headers and umbrella exports. `sig_internal.h` is private checked duration glue,
excluded from installation/public Doxygen. `legacy_sig.h` retains independent
original signal/ramp/completion loops. `test_sig.c` compares raw-derived outputs,
ramp state and callback counts across three rates/block lengths 1/7/64, all
scalar/audio combinations and all nine arithmetic modes. It checks callback phase
and reentry, allocation-free rendering, failed initialization, duration overflow
and invalid live duration handling. Pre-extraction float/double fixtures cover
constructor snapshots, changed targets/durations, stop/restart, arithmetic and
callback blocks/raw observations/reentry. They retain dense transition samples,
callback neighborhoods and sampled settled tails. The 48 adapter tests also cover
property rollback, retained source cycles, constructor cleanup, nonfinite signals,
callback argument cycles/errors and omitted-time completion. CI selects the new
suite and an installed native chain/callback consumer.

Local Linux verification (2026-12-10): all 56 native suites pass in each precision
under address/undefined-behavior sanitizers, with sandbox leak detection disabled.
Both frozen precision captures and all 48 new adapter tests pass with
`PYTHONMALLOC=debug`. The broader migrated DSP/base-object run passes 2,270 tests
with six skips. Existing OSC regressions use local UDP sockets; existing
home-directory fixture writes use the test-only /tmp redirect without changing
HOME or product code. Strict C99 warning checks pass for all three sources and
their independent reference suite. Public Doxygen adds no new-header warnings
(25 unrelated warnings remain). Installed Release C consumers execute the native
signal/ramp chain and callback against static/shared core libraries in both
precisions; the consumer also compiles as C++11 with warnings treated as errors.
CI selects the suite/consumer; local checks do not claim Windows/macOS runs.

## Soundfile marker players and concrete channel views

Status: **reviewed and accepted (2026-12-10)**. This completes the remaining
algorithms in `src/objects/sfplayermodule.c`. Existing `sf_player.h/c` processing and
its review boundary remain in place. Five new concrete native pairs cover all
remaining producer/view types, including replacing SfPlay's former generic-output
embedding with its own concrete pair.

| Native pair | Responsibility |
|---|---|
| `sf_marker_shuffler.h/c` | File-backed random marker selection, ten distributions, direction/pointer state and planar channel blocks |
| `sf_marker_looper.h/c` | File-backed selected-marker looping, delayed marker lookahead and planar channel blocks |
| `sf_marker_shuffle.h/c` | Independently scheduled arithmetic channel view of a shuffler |
| `sf_marker_loop.h/c` | Independently scheduled arithmetic channel view of a looper |
| `sf_play.h/c` | Concrete independently scheduled arithmetic channel view of SfPlayer |

Marker producers own an `asig_multi_output`, open `asig_soundfile`, cue endpoints,
interpolation selection and read workspace. They borrow first-sample-per-block
speed controls; the looper also borrows a marker control sampled when selecting an
interval. Channel views own an `asig_object` output/arithmetic/scheduling state and
borrow stable raw producer descriptors without rendering the producer again.
Native construction is inactive/unregistered and snapshots effective server
configuration. Hosts keep initialized storage stationary, retain borrowed owners
and serialize edits/rendering. Register a producer once before its views.
Python adapters retain producers and control owners, validate typed channel
selection and unregister/detach wrappers before closing files/freeing native data.

All five pairs belong to the always-available SOUNDFILE component, umbrella headers,
CMake/setuptools builds and installed public API. Neither marker decoding nor
channel views require libsndfile: the built-in WAV backend imports cues and reads
the same native kernels. `sf_marker_internal.h` is private read-window, cue and
bounds glue, excluded from installation/public Doxygen. No legacy marker kernel,
Python-boxed numerical state, file handle or numerical VLA remains in this source.

Defined legacy behavior is preserved: source/server rate scaling at sample
precision; speed sampling at block index zero; the rounded frames*abs(speed)*ratio
window plus 64 frames; current/next interval lookahead; two-part seam reads;
planar deinterleaving and full-window reversal; the reverse index+1 convention;
interpolation modes 0–4; block-end marker advancement and sample-precision
overshoot. Original forward/backward marker indexing and the 0.99 random-index
factor remain. Looper mark truncation and out-of-range midpoint selection retain
their defined results, with marker edits delayed by the already prepared next
interval. Zero speed clears direction and emits silence. Stop/play retains pointer,
region, interpolation and lookahead history; stopping a producer leaves its last
raw channel block available to independently running views. Arithmetic applies
only to views, using all nine cached base modes. No completion output is added.

All ten random distributions preserve their formulas, parameter transformations,
clipping and draw order. Shufflers use an owned fallback RNG initialized to one or
an explicitly borrowed shared word; initialization draws no random values. Python
commits each family's existing server seed after successful parsing, native
preparation, retained controls and registration. Looper construction still advances
its existing server seed counter although looping draws no random values. Shared
ordering with Noise and other random objects is frozen in both precisions. Failed
construction does not commit a family seed; reentrant source conversion now runs
before seed commit.

Native `prepare` replaces stack-sized buffers with checked owned workspace outside
rendering. Scalar speed changes prepare storage before committing their setting;
hosts call prepare before rendering changed live speeds. Existing storage and raw
descriptors survive allocation failure. A process call with invalid speed or
insufficient workspace emits silence without advancing playback or allocating.
The Python adapter prepares at block entry; that path can allocate. Native render
kernels allocate no asig storage or call Python/host code, but soundfile backend
read/seek operations remain synchronous and may block or allocate internally.
These disk players are not claimed to be hard-real-time safe.

Accepted behavior changes for this slice (2026-12-10):

- Files without cues now use one whole-file interval. Duplicate and boundary cues
  are removed, including duplicate endpoints after sample conversion. Unordered,
  out-of-file or collapsed final intervals are rejected. Native cue import supports
  all representable cues rather than the compatibility bridge's fixed cue limit.
  getMarkers returns independent integer lists and no longer leaks lists/items.
- Reverse-to-forward transitions now reorient prepared lookahead, including after
  a zero-speed pause. The old code could promote a descending interval into forward
  playback and use a negative read length. Excess overshoot strictly beyond a
  following interval wraps within that interval without extra marker draws.
- Reads before frame zero and beyond EOF are explicitly zero-padded. Invalid live
  speed/window sizes produce silence; invalid mark-to-int conversions select the
  midpoint interval. Huge/invalid allocation products fail instead of creating
  unbounded VLAs or undefined integer conversions.
- Invalid interpolation/distribution selections, nonfinite scalar controls/shape
  parameters, embedded-NUL paths and incompatible source connections raise while
  preserving the previous native setting. Checked properties replace raw member
  assignment; server/stream identities and channel mainPlayer identities are
  read-only. Processing-only producer streams have no audio buffer and cannot be
  used directly as speed/mark controls; connect a channel view when needed.
- Typed channel views reject wrong producer types and invalid/short channel sources.
  GC traverses all producer/control/stream references and releases files safely
  after surviving channel references disconnect. Native edits are node transactions;
  existing facade list broadcasting is not promoted to a whole-graph transaction.

`legacy_sf_markers.h` retains independent original distribution, marker and read
loops with a memory-backed file reference. `test_sf_markers.c` compares every raw
sample, interval/pointer state and shared RNG word across three rates/block lengths
1/7/64, all ten distributions and five interpolation selections. It checks
allocation-free native rendering, constructor failure unwind, workspace rollback,
invalid live controls, direction/overshoot safety and all three typed view APIs.
Legacy parity cases use defined legacy direction sequences; unsafe reversals are
separate safety tests. Pre-extraction Python fixtures use the original source
compiled in an isolated package and cover both precisions, block-rate controls,
marker changes, pauses/restarts, shared Noise draws and nine channel arithmetic
modes. The 43 adapter tests also exercise typed indices, retained providers, cycles,
invalid edits, missing/malformed cues, tiny files and reverse/pause/forward recovery.
CI runs the new suite and installed consumers with either backend.

Local Linux verification (2026-12-10): all 55 native suites pass in each precision
under address/undefined-behavior sanitizers, with leak detection disabled for the
sandbox. The independent marker/reference and safety suite also passes with
libsndfile disabled in both precisions. Both frozen captures and all 43 new adapter
tests pass with `PYTHONMALLOC=debug`; final marker plus existing soundfile checks
pass all 71 tests. The broader migrated DSP/base-object run passes 2,222 tests with
six skips. Existing OSC regressions use local UDP sockets; existing home-directory
fixture writes use the test-only /tmp redirect without changing HOME or product
code. Strict C99 warning checks pass for all five new sources and their reference
suite. Public Doxygen adds no new-header warnings (25 unrelated warnings remain).
Installed Release C consumers execute native file producers and all three typed
views against static/shared SOUNDFILE libraries in both precisions with libsndfile
disabled; the public consumer also compiles as C++11 with warnings treated as
errors. CI covers library/WAV/missing-library backend configurations and the new
suite/consumer. Local checks do not claim Windows/macOS results.

## Select and Change detectors

Status: **reviewed and accepted (2026-12-10)**. Both concrete processors in
`src/objects/selectmodule.c` now have separate native pairs: `select.h/c` and
`change.h/c`. Each owns an `asig_object` output, scheduling/arithmetic and detector
history and borrows a readable input stream. Native construction is inactive and
unregistered, snapshots effective server rate/block length and leaves failed
storage safe to destroy. Hosts retain source owners, keep initialized storage
stationary and serialize rendering, edits and destruction. Processing allocates
nothing and contains no Python calls or host callbacks.

Select preserves exact input equality with its signed integer target and inequality
with the preceding input sample. Its initial preceding value remains -99, so an
initial input/target of -99 emits no pulse. Every input sample, including NaN,
updates that history. The integer comparison uses the original sample-precision
conversion: large targets can therefore match rounded float/double sample values.
Changing the target preserves the preceding sample, and switching targets while
the input is unchanged does not generate a new transition.

Change preserves strict comparisons against last_value minus/plus the double
literal 0.00001. Its initial last_value remains zero. Only a triggering input
updates history, so successive small movements can accumulate past the tolerance.
NaN input comparisons are false and retain the previous history; repeated equal
infinities do not retrigger. Neither detector resets history during stop/play or
input replacement. Both produce ordinary audio trigger samples and apply all nine
cached base arithmetic modes after detection; there is no separate trigger stream.

Python retains parsing, channel expansion, InputFader crossfades and arithmetic/
source owners. The adapters resolve/retain input streams outside rendering,
unregister and detach output wrappers before native destruction, and traverse all
provider/stream references for GC. Native-backed input/arithmetic properties route
assignment through checked setters. The Select target has a checked native-backed
value property. Existing constructor ordering and defaults are retained, including
the low-level Change constructor's required mul/add arguments. Both facades keep
their existing out bypass.

Accepted behavior changes for this slice (2026-12-10):

- Select setValue now uses the same signed 64-bit conversion/range as construction
  on every platform, rather than platform-width long. Overflow and invalid types
  raise without changing the target; non-integer updates are no longer silently
  ignored. Low-level integer conversion supports the constructor's index protocol.
- The Select facade validates every entry of a nonempty target list before changing
  any native channel or its stored property; failed construction rejects such lists
  before creating InputFader objects.
- Checked low-level setInput/input assignment can replace a live source without
  resetting detector history. Invalid, detached or short providers preserve the
  previous native connection and owner. Arithmetic assignments are also checked;
  server/stream identities are read-only.

Both pairs are unconditional CMake/Python core sources, installed public headers
and umbrella exports. `legacy_select.h` retains independent original detector
loops. `test_select.c` compares outputs and history at three rates and block
lengths 1/7/64, all nine arithmetic modes, signed target extrema and precision
boundaries, NaN/infinite inputs, accumulated small changes, target/source edits and
stop/play. It also checks allocation-free processing, constructor allocation
failure, rejected connections, native server scheduling and fixed configuration
snapshots. Frozen pre-extraction Python fixtures capture both precisions, all
arithmetic modes, target edits, cross-block histories, stop/restart and large
integer comparisons. The 40 adapter tests cover these captures, checked property
updates, retained providers, detached/short sources, cycles, failed constructor
registry cleanup and atomic facade-list validation. CI selects these suites and
an installed public consumer of both APIs.

Local Linux verification (2026-12-10): all 54 native suites pass in each precision
with address/undefined-behavior sanitizers and sandbox leak detection disabled.
The final detector reference suite also passes after adding sample-precision
threshold-neighbor cases. Both frozen precision captures and all 40 new adapter
tests pass with `PYTHONMALLOC=debug`; the broader migrated DSP/base-object run
passes 2,179 tests with six skips. Existing OSC regressions use local UDP sockets;
existing home-directory fixture writes use the test-only /tmp redirect without
changing HOME or product code. Strict C99 warning checks pass for both native
sources and the independent reference suite. Public Doxygen adds no warnings for
the new headers (the same 25 unrelated warnings remain). Installed Release C
consumers execute both APIs against static/shared libraries in both precisions;
the public consumer also compiles as C++11 with warnings treated as errors. CI
selection is updated; local checks do not claim Windows/macOS results.

## Recording and control/note playback

Status: **reviewed and accepted (2026-12-10)**. Numerical processing in
`src/objects/recordmodule.c` now lives in five separate native header/source pairs.

| Native pair | Responsibility |
|---|---|
| `record.h/c` | Ordered input summation, channel folding and interleaved full-chunk buffering |
| `control_rec.h/c` | Fixed-duration or indefinite decimated control-signal history |
| `control_read.h/c` | Guarded control-value playback, interpolation, polling phase and completion pulses |
| `notein_rec.h/c` | Pitch/velocity change detection, timestamps and append-only event history |
| `notein_read.h/c` | Timestamped held-value playback, looping and completion pulses |

Every concrete object owns an `asig_object`, fixed rate/block snapshot and its
numerical state. Constructors are inactive/unregistered and leave failed storage
safe to destroy. Sources are borrowed native descriptors; hosts retain their
providers and serialize edits, preparation, processing and destruction. Playback
arrays and Record's ordered input-pointer snapshot are copied before commit.
All five pairs are unconditional core sources with installed public headers,
umbrella exports and Python float/double source entries. `record_internal.h`
contains private checked history growth and sampling-period helpers and is
excluded from installed headers and public Doxygen.

Record preserves original input order, duplicate contributions, channel j modulo
channel count, sample-precision accumulation, zeroed initial chunks and clearing
before reuse. It submits only complete groups of buffering blocks; stopping or
destroying it drops a partial final group. Native processing performs no file I/O:
`get_chunk` exposes a completed interleaved block until the next process call.
The Python host adapter retains path/format/quality policy, shared soundfile
open/write/close operations and external error state. File writing is synchronous
in that adapter and is not claimed to be real-time safe. Immediate stop finalizes
the file; delayed/duration stop retains the original deferred-close behavior,
with explicit immediate stop or destruction performing finalization. Restarting
before close preserves the partial chunk; playing a closed/failed file now raises.
Write/finalization failures are reported by stop instead of silently losing data.

Record now retains prepared provider/stream snapshots rather than resolving a
mutable Python list on every rendered block. In-place input-list edits require
`setInput` or reassignment of `input`. Replacement validates every source and
prepares storage before commit; failure preserves the previous connection set,
partial chunk and provider owners. Source buffer contents remain live.

ControlRec preserves trunc(sample_rate/rate) decimation, sampling at time zero,
fixed length trunc(sample_precision_duration*rate+1), initially zero fixed tails
and fixed completion within the current block. Play resets time/count for fixed
recording without clearing its stored tail. Indefinite play restarts time while
appending to the previous history; getData stops indefinite recording and reports
nominal i/rate times at the original sample-precision conversion points. NoteinRec
preserves exact pitch-or-velocity change detection, initially zero last values,
float sample-counter conversion before timestamp division, and retained last
pitch/velocity/history across play while restarting its time counter.

Indefinite history is native-owned. Hosts call `prepare` outside rendering before
each block; it grows capacity geometrically and preserves existing history on
failure. The Python adapter performs that preparation at block entry, which can
allocate and is not a hard-real-time path. Native processing performs no allocation
or Python calls. Insufficient prepared capacity stops without consuming input or
writing beyond storage; status records the failure. Successful preparation alone
does not reactivate a stopped stream. Fixed histories require no growth.

ControlRead preserves its guarded final sample, all five interpolation selections
(zero aliases linear), original index advancement at modulo zero including the
first sample, and completion when the advanced index reaches size-1. A singleton
therefore completes on its first sample. Rate/interpolation edits retain phase;
value replacement resets index/time without re-enabling completed playback.
NoteinRead preserves independent value/timestamp snapshots, playback length equal
to their minimum, truncation of seconds into sample offsets, negative/unsorted
and duplicate timestamps, and at most one delivered event per audio sample.
Loop wrap resets time/count and then increments time, preserving the original
one-sample loop phase. Play resets indices/time/go but retains its held value;
value/timestamp replacement also zeros the held value while retaining go.

Both players preserve stopping at the start of the next processed block after go
becomes zero, followed by generation and arithmetic for that block. ControlRead
pulses only at its completion transition. NoteinRead pulses on every remaining
sample after its final event, including the final stop block. Raw trigger buffers
retain their last contents while the producer is inactive. Completion descriptors
are stable, unscheduled and bypass all nine output arithmetic modes. Requested
Python trigger wrappers retain their producers. GC unregisters/detaches wrappers
before native destruction and releasing providers.

Accepted behavior changes for this slice (2026-12-10):

- Record list membership is prepared explicitly as described above; checked source
  properties and read-only server/stream/trigger identities replace unsafe raw
  member assignment.
- Recording dimensions, allocation products, nonnegative durations and rates that
  produce a period in [1,INT_MAX] are validated. Invalid edits preserve prior state.
  Unsupported loop/interpolation selections and invalid file settings now raise.
- Playback arrays are copied from a list snapshot before numeric conversions, so
  reentrant mutation cannot invalidate traversal. Empty arrays and unrepresentable
  timestamp conversions are rejected atomically. Native timestamps use signed
  64-bit sample offsets across platforms; elapsed counters use defined unsigned
  arithmetic rather than overflowing signed long.
- ControlRec/NoteinRec getData now returns independent tuples/floats and can safely
  be called repeatedly. The old indefinite/history paths stole references from
  internal lists; their temporary per-sample Python float leaks are also removed.
- Automatic completion now stops the native stream directly, without per-sample
  Python stop-method dispatch or subclass stop overrides. Explicit Python scheduling
  calls still use the public methods.
- Native history growth and all constructor allocations unwind on failure; reader
  array replacement retains stable trigger descriptors and preserves prior arrays
  and timing on failure.

`legacy_record.h` retains independent original capture/playback loops.
`test_record.c` compares every sample, trigger, counter and history at block lengths
1/7/64, all interpolation/loop modes and all nine arithmetic modes. It covers
ordered channel packing, chunk boundaries, restart histories, no allocations during
processing, constructor failure unwind, failed growth/array replacement and
insufficient-capacity handling. Frozen pre-extraction Python fixtures cover both
precisions at three rates/block lengths, file samples, partial-chunk dropping,
fixed/indefinite histories, timestamp changes, playback restarts and pulse tails.
The 56 adapter tests also cover checked properties/cycles, retained triggers,
reentrant list conversion, safe repeated getData, invalid constructors/edits,
failed opens, prepared Record inputs and closed-file behavior.

Local Linux verification (2026-12-10): all 53 native suites pass in each precision
with address/undefined-behavior sanitizers; leak detection is disabled in the
sandbox. The final recording reference/edge suite passes in both precisions after
cleanup. All six frozen precision/rate cases and all 56 new Python adapter tests
pass with `PYTHONMALLOC=debug`. The broader migrated DSP/base-object regression
run passes 2,139 tests with six skips. Existing OSC tests use local UDP sockets;
existing home-directory fixture writes use the test-only /tmp redirect without
changing HOME or product code. Strict C99 warning checks pass for the five native
sources and independent reference suite. Public Doxygen adds no warnings for the
new headers (25 unrelated existing warnings remain). Installed Release C consumers
exercise all five APIs and WAV writing through static/shared libraries in both
precisions with the libsndfile backend disabled; the public consumer also compiles
as C++11 with warnings treated as errors. CI includes the new suites/consumer;
local verification does not claim Windows/macOS runs.

## Random generators

Status: **reviewed and accepted (2026-12-10)**. Numerical processing in
`src/objects/randommodule.c` now lives in ten separate concrete native pairs.

| Native pair | Responsibility |
|---|---|
| `randi.h/c` | Linear interpolation between random endpoints |
| `randh.h/c` | Sample-and-hold random values |
| `choice.h/c` | Random selection from an owned candidate snapshot |
| `rand_int.h/c` | Truncated integer-valued random output |
| `rand_dur.h/c` | Uniform random durations controlling their own update rate |
| `xnoise.h/c` | Thirteen random distributions with persistent histories |
| `xnoise_midi.h/c` | Distribution output mapped to MIDI notes, Hz or ratios |
| `xnoise_dur.h/c` | Distribution-selected durations controlling their own update rate |
| `urn.h/c` | Sampling without replacement and completion pulses |
| `logi_map.h/c` | Logistic-map iteration and polling phase |

Each owns an `asig_object` output, arithmetic and scheduling state. Native
initialization is inactive and unregistered and snapshots effective server rate
and block size. Scalar/audio connections borrow readable stream descriptors;
shared RNG connections borrow an explicit word. Hosts retain providers and RNG
storage and serialize edits with rendering. Each random object also has an
owned RNG word initialized to one when no shared word is connected. LogiMap
has no RNG dependency. Constructors leave failed storage safe to destroy.
All pairs are unconditional CMake/Python sources, installed public headers and
umbrella-header exports. `random_internal.h` contains private precision/bounds
helpers and is excluded from installation and public Doxygen.

Original scalar/audio kernels, sample conversion points, arithmetic order,
advance-before-wrap timing and the single-update-per-sample behavior at high or
negative polling rates are preserved. Randi/Randh start from the midpoint of
current bounds, using the first sample for audio bounds. Duration generators
retain their initial midpoint and reciprocal-duration update rate. RandDur
retains its original floating infinite increment after a generated zero duration;
XnoiseDur instead holds at zero increment. Stop/play preserves random histories;
LogiMap play restores its initial map value while preserving its polling phase.
The default low-level LogiMap initial value is now deterministically .5, matching
the facade, instead of reading an uninitialized omitted argument.

All thirteen distributions retain clipping, Poisson-table truncation, walker and
recorded-loop histories. Distribution switches retain those histories. MIDI
mapping retains note clipping and the original precision-specific exponentiation.
The default ratio midpoint remains 64 for [0,127]; explicitly setting that range
recomputes the integer midpoint as 63. Descending and extended MIDI ranges remain
supported when their sum and difference fit int.

Python connects the existing module RNG word and preserves successful constructor
seed counters and interleaved draws with Noise and other random consumers.
Distribution initialization consumes one shared loop-length draw; other migrated
constructors consume none after seeding. Parsing, source resolution, allocation,
arithmetic and registration now succeed before committing the server seed and
shared draws. Failed construction leaves shared RNG state and family counters
unchanged. Reentrant provider conversions consequently run before seed commit.

Choice continues copying candidate values: in-place list edits already required
another `setChoice` call before this migration. The adapter snapshots the list
before numeric conversions so reentrant list mutation is safe. Replacement is
atomic on conversion, validation or allocation failure and preserves the held
value and polling phase. Urn owns reusable pool storage and an independent
completion-pulse buffer; refill performs no allocation. It preserves the original
index-based first-draw exclusion, pool order, draw counts and pulse timing.
Pool resizing prepares replacement storage before commit and retains the stable
trigger descriptor. Trigger output bypasses arithmetic and is not separately
scheduled. A requested Python trigger wrapper retains the producer until released;
GC unregisters/detaches wrappers before freeing native storage.

Accepted behavior changes for this slice (2026-12-10):

- Empty Choice pools, nonfinite candidate values and Urn pool sizes below two
  raise instead of permitting invalid indexing or a nonterminating singleton draw.
- Distribution indices outside 0–12 and MIDI scales outside 0–2 raise. Invalid
  MIDI tuples or endpoint integer overflow are rejected before changing state.
- Generator scalar controls must be finite and representable at sample precision;
  bad, detached or short source connections preserve the previous setting and owner.
  Arithmetic keeps the existing shared arithmetic API's numeric policy.
- The single-precision uniform endpoint is clamped to the final valid Choice index.
  Undefined integer conversions, empty/overflowing Poisson tables and invalid
  walker moduli are guarded. Ordinary valid-input values and RNG draw counts stay
  unchanged. Nonfinite live audio controls can still produce nonfinite output.
- Native-backed control properties route assignments through checked setters;
  server/stream identities and the Urn trigger identity are read-only.

`legacy_random.h` preserves independent original numerical kernels and state.
`test_random_generators.c` compares every sample and RNG word for all scalar/audio
combinations and all thirteen distributions, MIDI scales and Urn pulse blocks at
block lengths 1/7/64. It checks allocation-free processing, constructor allocation
failure unwind, atomic pool replacement, invalid distribution controls, the float
uniform endpoint, and MIDI midpoint/range behavior. Frozen pre-extraction Python
fixtures cover both precisions at three rates/block lengths, shared Noise draws,
later constructors, arithmetic, pool/type/range changes and stop/restart.
`test_random_dsp.py` also checks provider properties/cycles, reentrant list edits,
trigger retention, failed constructor registry/seed/counter preservation and
transactional invalid-input handling. CI selects the Python suite and builds an
installed public consumer of all ten APIs.

Local Linux verification (2026-12-09): all 52 native suites pass in each precision
under address/undefined-behavior sanitizers, with leak detection disabled for the
sandbox. The final random reference/edge suite also passes after the final source
cleanup. Both rebuilt Python precisions preserve the frozen legacy outputs;
all 123 new adapter tests pass with `PYTHONMALLOC=debug`. The broader migrated DSP
and base-object regression run passes 2,083 tests with six skips. Existing OSC
regressions require local UDP sockets; existing home-directory fixture writes use
the test-only /tmp redirect without changing HOME or product code. Strict C99
warning checks pass for all ten native sources and the independent reference suite.
Public Doxygen generation adds no warnings for the new headers (the same 25
unrelated existing warnings remain). Installed Release C consumers execute all
ten APIs against static/shared libraries in both precisions, and the public
consumer compiles as C++11 with warnings treated as errors. Cross-platform CI
selection is updated; local verification does not claim Windows/macOS results.

## Noise generators: reviewed and accepted (2026-12-06)

The numerical processing in `src/objects/noisemodule.c` now lives in three
concrete native pairs: `noise.h/c`, `pink_noise.h/c` and `brown_noise.h/c`.
Each owns its output, arithmetic and scheduling through `asig_object`; native
construction is inactive and unregistered, snapshots effective server
configuration, and leaves failed initialization safe to destroy. Python retains
argument parsing, channel expansion, server/stream identities and arithmetic
provider ownership. Render callbacks contain no Python calls or allocation.

White noise preserves both algorithms: shared sample-precision uniform draws
scaled by 1.98 and offset by -0.99, and a private 16-bit recurrence scaled into
[-1,1). The cheap recurrence uses unsigned wrapping arithmetic instead of signed
overflow, preserving the legacy low-16-bit sequence. Cached type dispatch changes
neither random state; returning to cheap generation continues its previous seed.
Pink noise retains all seven sample-precision filter states and the original
coefficient/accumulation order. Brown noise retains the sample-precision 20 Hz
coefficient calculation, low-pass history and gain of 20. Stop/play retains all
numerical history. Both precisions preserve the original conversion points.

All three generators borrow explicit shared RNG state from `random.h/c`.
Initialization consumes no draws. Native callers may supply NULL for zero uniform
values, connect another word without resetting history, and independently seed
white noise's private generator. Python applies arithmetic and registers before
preserving each generator's existing server seed counter. Noise then consumes
exactly one shared word to initialize its private seed; PinkNoise and BrownNoise
consume none during construction. Rendering retains shared ordering with LFO,
unported random processors and later constructors. Failed constructors do not
consume draws or advance family seed counters.

Bindings expose native-backed arithmetic and a checked Noise type property;
server and stream references are read-only. Noise type values outside zero and
one now raise instead of silently ignoring the update. The facade validates an
entire type list before changing any instance or its stored property. Failed
arithmetic updates retain both native settings and connected owners. GC
unregisters and detaches before destroying native storage or releasing providers;
surviving stream wrappers fail safely after their owner is collected.

Independent original numerical kernels and RNG state compare every sample,
filter state and random word at four rates and block lengths 1/17/64/512. The
native suite covers all nine arithmetic modes, type changes, private reseeding,
shared RNG disconnection/reconnection, zero divisors, allocation failures,
invalid configuration/settings, allocation-free rendering, effective resampling
snapshots, instance isolation and delayed/duration scheduling. Pre-extraction
Python fixtures freeze both precisions, shared LFO draw order, later noise/LFO
construction, arithmetic, type changes and stop/restart. Adapter tests cover
provider retention, cycles, detached/short providers, transactional rejection,
failed-constructor RNG/registry preservation, facade expansion and resampling.
All three pairs are in the umbrella header, CMake build/install, Python float/
double builds, public Doxygen and CI test selection.

Local Linux verification (2026-12-06): 647 selected Python regressions pass with
`PYTHONMALLOC=debug`; both precision captures match the frozen legacy output.
All 46 native suites pass in each precision under address/undefined-behavior
sanitizers, with leak detection disabled for the sandbox. Strict C99 warning
checks pass for all three native sources. Public Doxygen generation adds no
noise-header warnings. Installed C++11 consumers build and render a graph of
all three noise generators in both precisions under the same sanitizers.

## MIDI processors: reviewed and accepted (2026-12-06)

The numerical/event processing in `src/objects/midimodule.c` now lives in 13
concrete native pairs plus the shared `midi_input.h/c` block boundary. Core
processors have no PortMidi, JACK or Python dependency. Existing backend event
collection remains a host responsibility. Native constructors are inactive and
unregistered, snapshot effective configuration, validate sizes/settings and leave
failed storage destroyable. Python construction preserves the existing initial
activation of the processors and their views.

| Native pairs | Responsibility |
|---|---|
| `midi_input.h/c` | Borrowed host event descriptor, packed message decoding, defined unsigned packing and timestamp/sample conversion |
| `ctl_scan.h/c`, `ctl_scan2.h/c` | Controller-number or controller/channel change tracking, with explicit native change/print sinks |
| `midictl.h/c`, `bendin.h/c`, `touchin.h/c`, `programin.h/c` | MIDI controller, bend, pressure and program value streams with native arithmetic/scheduling |
| `midi_note.h/c` | Note filtering, round-robin allocation/stealing, hold policies, injected notes and raw on/off triggers |
| `notein.h/c`, `notein_trig.h/c` | Separate typed pitch/velocity and note-trigger views retaining their handler |
| `midi_adsr.h/c`, `midi_del_adsr.h/c` | Gate/velocity-driven ADSR envelopes and sample-precision coefficient caches |
| `raw_midi.h/c` | Ordered raw-byte dispatch to an explicit host sink |
| `midi_linseg.h/c` | Gate-driven held breakpoint playback, prepared point replacement and raw completion output |

### Host MIDI publication and timing

`asig_midi_message` preserves the existing two-long event record layout.
`PyoMidiEvent` aliases it directly; optional backend `asig_midi_event` records
remain their separate transport interface. The Python server adapter owns a
stable `midi_input_block`. `Server_getMidiInput` publishes the current borrowed
event array, active count, initialized capacity, host clock offset, elapsed
sample counter and timestamp mode. Each MIDI binding refreshes this metadata
before native processing. Events injected by an earlier Python callback therefore
remain visible to later consumers in the same block; each dispatcher captures
its own loop count before invoking callbacks.

Millisecond conversion retains the original integer millisecond truncations,
consumer-rate/block conversion order and clamping. Sample-offset input uses the
same fixed consumer configuration. Signed clock differences and floating-to-long
conversions now saturate before narrowing, and all final sample positions clamp
to the valid block. Invalid JACK-style offsets previously permitted out-of-bounds
writes; these inputs have separate safety tests. Event order is preserved rather
than sorted. Host arrays and every advertised capacity slot remain initialized
and alive while borrowed; note release retains its per-voice timestamp-slot
policy, using timestamp zero when a voice exceeds available host slots.

### Numerical and event compatibility

Midictl, Bendin and Touchin retain every matched transition and fill intervening
samples using the prior held value. Scaling and sample/double conversion points
are unchanged. Scale/range edits do not recompute held values until a new
matching event. Transposition-mode Bendin starts with held value one. Programin
retains the first matching program change per block and fills the whole block,
ignoring timestamps. All four use the shared cached native arithmetic kernels.

MidiNote preserves filtering, voice search/stealing order, channel-agnostic pitch
matching in omni mode, the five hold policies, velocity endpoint swapping and
central-key behavior. Injected notes precede host events. The fixed injected-note
counter still resets to zero after every 64th enqueue, retaining that defined
queue behavior. Final pitch/velocity/position records are distinct from raw
interleaved on/off trigger blocks, which retain all generated events. Notein
views use the final record and latest position. Pitch views retain output when
inactive and bypass arithmetic; velocity views apply native arithmetic. Trigger
views copy stable raw descriptors without advancing or consuming the handler.
Stopping the processing-only handler retains raw component storage.

MidiAdsr/MidiDelAdsr retain sample-precision timing increments and coefficients,
double elapsed clocks, exponent normalization/latching, sustain latching and the
previous-block scratch value at the same sample index on a new gate. Constructor
and setter minimum times/sustain clipping remain unchanged. Positive gate samples
start a note, zero releases, and negative samples retain gate state. Stop/play
retains internal envelope state while ordinary output follows base scheduling.

MidiLinseg retains one-boundary-per-sample transitions, held-point behavior,
restart-from-current-level state, sample-precision points/time increments and raw
completion pulses independent of arithmetic. Constructor/`setList` now copy and
validate points outside rendering. Pending/retired storage swaps at note-on
without allocation or freeing in the callback. In-place list edits require
another `setList` call. Finite repeated/decreasing times retain their existing
transition behavior. The facade validates before creating or updating voices
and commits its list property after a successful update.

CtlScan/CtlScan2 retain deduplication and reset order, and RawMidi retains every
message's three decoded bytes. Native sinks preserve synchronous ordering;
Python callable invocation, exception printing and stdout formatting remain
explicit adapter operations. Callable replacement/reset/stop during callbacks
continues to work. Stream retain/release hooks keep callback owners alive through
rendering, including callbacks that drop their last external owner. Print dispatch
checks the post-callback state, preserving reset/print reentry behavior. Native
MIDI decoding and envelope rendering allocate nothing; configured host callbacks
may perform host work.

### Validation, ownership and verification

Channels, selectors, controller/pitch/velocity bounds, integer narrowing, finite
scalar settings, point storage and voice/block allocation products are validated.
Invalid updates raise without replacing native settings or connected providers.
Empty/malformed/nonfinite point lists are rejected before adoption. Handler views
check concrete type, voice/mode, server identity and effective configuration.
Notein arithmetic expansion maps extra views back onto valid allocated voices,
correcting out-of-bounds handler reads while preserving the public polyphony
count and defined ordinary routing. The server event record layout is unchanged.

Bindings retain their server, stream, input provider/wrapper, handler and callback
references as appropriate. Checked properties expose native settings and reject
unsafe replacement/deletion; server/stream identities are immutable. GC unregisters
and detaches before destroying native storage or releasing providers. Surviving
output wrappers detach safely, and completion consumers retain their envelope.
No legacy DSP modes, boxed scalar controls or Python point conversion remain in
the migrated numerical callbacks.

`midi_scenario.py` and `fixtures/midi_legacy.json.gz` freeze both pre-extraction
precisions, covering controller/channel filters, bend/program ordering, note
allocation/holds/scales, injected notes, callback traces, envelope edits/exponents,
point replacement/holds/completion, and stop/restart. Independent legacy headers
retain numerical state and the original timestamp/envelope algorithms.
`test_midi.c` compares every sample, voice record and trigger at block lengths
1/7/64, both timestamp modes, all hold/scale/stealing combinations and all nine
arithmetic modes. It checks allocation failure cleanup, pending-update rollback,
allocation-free callbacks, queue wrap, timestamp overflow/clamping, oversized
voice release, resampling snapshots and ordered handler/view rendering. Python
tests cover validation, callback replacement/errors/reset/printing/injection,
callback-owner destruction, provider cycles, typed view retention, completion
ownership, facade expansion, point snapshots and delayed/duration scheduling.
All new pairs are in the umbrella header, CMake build/install, float/double
Python builds, Doxygen and CI selection. This slice is reviewed and accepted
(2026-12-06); existing backend and earlier generator acceptance boundaries remain intact.

Local Linux verification (2026-12-05): all 45 native suites pass in each precision
under address/undefined-behavior sanitizers, with leak detection disabled for the
sandbox. The MIDI and related Python regressions pass together: 342 tests with
`PYTHONMALLOC=debug`. Both MIDI precision captures match their frozen legacy
outputs. Strict C99 warning checks pass for all new native sources, public Doxygen
generation adds no MIDI-header warnings, and installed C++11 MIDI graph consumers
build and run in both precisions.

## Remaining metronome generators: reviewed and accepted (2026-12-05)

The remaining numerical processing in `src/objects/metromodule.c` now lives in
17 concrete native header/source pairs, retaining the earlier Metro prototype
unchanged. Producers reuse `asig_multi_output` for processing-only scheduling and
stable channel-major raw descriptors; each concrete channel/auxiliary view has
its own pair and owns an `asig_output` for independent copying, arithmetic and
scheduling. Native consumers can borrow raw descriptors directly without
creating scheduled views. Native constructors remain inactive and unregistered,
snapshot effective server configuration, validate allocation products, and leave
failed storage safe to destroy. Python construction preserves the original
initial activation of Trig, TrigBurster and component views.

| Native pairs | Responsibility |
|---|---|
| `seqer.h/c`, `seq.h/c` | Polyphonic duration sequencer and independent pulse-channel view |
| `clouder.h/c`, `cloud.h/c` | Shared-RNG random trigger cloud and independent pulse-channel view |
| `trig.h/c` | Armed sample-zero pulse with existing low-level arithmetic |
| `beater.h/c`, `beat.h/c` | Probabilistic pattern generation, presets/fills, five raw planes and pulse view |
| `beat_tap_stream.h/c`, `beat_amp_stream.h/c`, `beat_dur_stream.h/c`, `beat_end_stream.h/c` | Separate Beat tap, amplitude, duration and end views |
| `trig_burster.h/c`, `trig_burst.h/c` | Retriggerable geometric burst producer and pulse view |
| `trig_burst_tap_stream.h/c`, `trig_burst_amp_stream.h/c`, `trig_burst_dur_stream.h/c`, `trig_burst_end_stream.h/c` | Separate burst auxiliary views |

### Timing, patterns and numerical compatibility

Seq retains double interval/speed conversion points, increment-before-test clock
order, one event per input sample, round-robin voice order, and latched next
intervals. A sequence update is copied and validated in `setSeq`; its prepared
storage is swapped at cycle completion with no render-time allocation or free.
Repeated updates before that boundary replace the pending sequence. In-place
edits to the supplied list require another `setSeq` call; rendering no longer
reads Python lists or converts their elements. The facade validates/copies every
sequence group before updating expanded players and commits its property after
success. Empty/nonfinite/negative sequence values are rejected; zero multipliers
retain their existing per-sample behavior. Play resets clock/tap/voice counters
and retains the historical pending one-shot stop flag.

Cloud preserves sample-precision density clipping to [0, sample_rate], the
subsequent factor of one half, one shared RNG draw per processed sample, and
round-robin voice progression on success. Scalar and audio density retain their
original conversion points and NaN/infinity clipping/comparison behavior. Beat
preserves accent/probability draws and pattern-duration calculations, including
the 0.005-second subtraction. Fill/save/restore, deferred regeneration, weight or
tap changes, preset store/recall, and immediate `new` retain their existing cycle
boundaries and shared RNG ordering. Preset row validation/copying occurs outside
rendering; malformed updates preserve every stored row. Constructor failures
occur before seeding or advancing Python's shared random state.

Beat retains its five channel-major planes: pulse, tap, amplitude, duration in
seconds, and end pulse. Tap/duration slots are written only for the current voice;
amplitude slots update all voices, and other auxiliary cells retain their
previous contents. End pulses retain the penultimate-tap condition. Play clears
pending completion stop and resets clock/tap/voice counters; `reset` keeps its
original narrower scope. Stopping a processing-only producer retains held raw
component contents; views have independent stop/output state.

TrigBurst tests exact input equality to one, latches time/count/expansion/fade on
retrigger, and retains round-robin voice position and held auxiliaries while
replacing the current burst. Geometric power evaluation and scalar conversion
points are unchanged. End pulses mark the penultimate event; a one-event burst
has no end pulse. Initial finite scalar values remain unclamped, while setters
retain their time/ratio/count minimums. Trig retains its armed sample-zero pulse
and only refreshes sample zero before arithmetic; other samples retain previous
arithmetic results. Play rearms it, and stop zeroes its ordinary output.

Seq and Beat one-shot completion retains the partial final block and stops on
the following producer callback, after clearing pulse/end output as applicable.
Stopping now calls the native scheduler directly, without invoking Python `stop`
overrides in rendering. All native rendering paths are allocation-free and
Python-free. Component reads neither advance nor consume their producer.

### Validation and ownership boundary

Every polyphony/block/plane product is validated before allocation, including
32-bit size limits and int loop bounds. Scalar Seq/Beat times must be finite and
positive; Seq speed must be finite. Invalid audio time/speed samples hold the
clock and emit no event. Beat skips a block whose first interval sample is
invalid, clears pulse/end planes and still honors pending completion stop.
These invalid-control policies are separate corrections from valid captured
output. Burst counts must be positive at construction; finite constructor
settings preserve the original unclamped behavior. Integer settings and preset
values reject narrowing overflow. Probability thresholds retain unclipped
behavior while reserving room for the fill's +20 calculation.

Python adapters own control providers and retained stream wrappers. Checked
properties update native state before releasing old references; server/stream
identities are immutable. Views check the concrete producer type, channel bounds,
server identity and effective configuration before construction, then retain the
producer for their full lifetime. GC unregisters/detaches streams before native
destruction or provider release. Producer/control cycles are collectible, and
surviving wrappers detach safely. Seq, Cloud, Beat and TrigBurst facades retain
voice expansion order, input crossfades, broadcasting and auxiliary indexing;
obviously invalid expansion settings are rejected before allocating voices.

`metro_remaining_scenario.py` and `fixtures/metro_remaining_legacy.json.gz` freeze
pre-extraction float/double output, including all scalar/audio Seq modes, Cloud
voices, Beat auxiliaries, preset/fill/new operations, burst retriggers/latching,
Trig arithmetic, one-shot/restart behavior and interleaved Noise RNG draws.
Independent `legacy_seqer.h`, `legacy_clouder.h`, `legacy_beater.h` and
`legacy_trig_burster.h` kernels use separate state, buffers and the original RNG
recurrence. `test_metro_remaining.c` compares every plane, clock/counter and RNG
state over block lengths 1/7/64, all control modes, several pattern lengths,
updates/fills, and every concrete view. It also tests constructor/setter fault
injection, rollback, allocation-free callbacks, resampling snapshots, ordered
producer/view rendering and deferred completion. Python tests cover typed and
independent views, all nine arithmetic modes, validation, source cycles,
producer retention, failed-constructor RNG isolation, invalid-control recovery,
facade sequence validation and native stopping. All new pairs are in the umbrella
header, CMake build/install, both Python precision builds, Doxygen and CI tests.
This slice is reviewed and accepted (2026-12-05), including explicit sequence
preparation through `setSeq` after list edits. It does not change the acceptance
status of earlier trigger or engine slices.

Local Linux verification (2026-12-05): all 44 native suites pass in each precision
under address/undefined-behavior sanitizers, with leak detection disabled for the
sandbox. The remaining-metro, trigger, matrix, table, engine, PV, InputFader, Mix
and existing base-object Python regressions pass together: 319 tests with
`PYTHONMALLOC=debug`. Both precision captures match their frozen pre-extraction
outputs. Every new native source passes strict C99 warning checks. Doxygen adds
no warnings for the new headers; existing unrelated header warnings remain.
Installed C++11 consumers build and render an ordered producer/view graph through
the exported CMake targets in both precisions, then unregister all objects cleanly.
The prior Metro implementation is unchanged apart from the new include block.

## Standalone repository source layout

Status: **implemented; awaiting review (2026-12-12)**.

All 672 library `.c`/`.h` files and the `asig_config.h.in` template now live in
`src/` beneath the standalone asig root (`src/asig/src/` in pyo). Each concrete
object retains its header/source pair. Tests, reference fixtures, examples and
CMake modules remain in their dedicated root directories. File pairs named
throughout this plan are relative to the library's `src/` directory unless an
explicit repository path is given.

CMake source lists, build include directories, optional backend targets and
header installation paths use the new location. The build-generated
`asig_config.h` stays in the build directory. Installed include paths, exported
targets and public include spellings remain unchanged. Setuptools uses the new
source/include paths, relative test includes follow the moved headers, and
Doxygen reads public headers from `src/`. Source-distribution grafting already
includes the new directory.

Validation builds both precisions of standalone libraries, examples/test targets
and Python extensions; checks installed static/shared consumers and documentation
generation; and runs focused engine, object, backend/build-discovery and Python
binding tests. The full numerical suite remains deferred.

## Soundfile compatibility bridge retirement

Status: **implemented; awaiting review (2026-12-12)**.

The final extension callers use `asig_soundfile` and `asig_soundfile_info`
directly: metadata, sample/table saving and file resampling in `pyomodule.c`,
server recording, Record's file sink, and CvlVerb's impulse loader. Removed
`include/soundfile_bridge.h`, `src/engine/soundfile_bridge.c`, their prefixed
handle/metadata/count/format/command definitions, and the precision-selected
`SF_READ`/`SF_WRITE` macros. Removed the stale table-module include. Setuptools
already discovers engine sources, so deleting the source removes it from both
extension builds without a separate build-list exception.

Transfers request complete multichannel frames and check native status plus the
actual frame count. Sample-precision bindings select the native float/double
operations explicitly; server output remains interleaved float in both builds.
The metadata tuple retains its frame/rate/channel/container/encoding meanings.
Native quality operations replace generic commands. The unused compatibility
cue-command implementation is gone; migrated marker players already obtain
64-bit cue offsets directly through the native facade.

Record owns its native file inline; server recordings own a stationary allocated
native file and prepare replacements before closing the prior file. Failed
opens preserve an active recording. Write failures stop file submission and are
reported by stop/finalization; a closed failed server recording can be replaced
with a fresh file. Repeated cleanup is safe. Offline rendering stops after an
open/write failure, synchronous offline failures raise OSError, and asynchronous
failures are logged. Global bridge error state and wrapper allocations are gone.

Table saving validates compatible channel lengths and writes bounded 4096-frame
interleaving chunks, checking every transfer and the final close. Sample saving
validates/converts channels before opening the destination. Resampling retains
the existing per-channel filter kernels, frame-count remainder behavior, metadata
and samples; zero-initialized input storage supplies any ordinary EOF tail.
Invalid dimensions/factors/paths raise ValueError, and file open/read/write/close
failures now raise OSError instead of resampling's former printed failure/ignored
return. All file conversion, allocation and exceptions remain in pyo adapters.

Validation covers both extension precisions with libsndfile and with the WAV-only
facade. The focused suites cover file helpers, recording, CvlVerb, server output,
pre-removal mono/stereo resampling fixtures, frame counts, partial final table
chunks, failed replacement, bad sample conversion, repeated close, offline open
failure and failing-output-device errors. WAV-only test extensions relink current
objects against a backend-disabled facade without libsndfile linkage. No full
test suite was run; the final migration-wide run remains deferred.

## Legacy macro and stream fallback removal

Status: **implemented; awaiting review (2026-12-11)**.

Removed 72 obsolete macros from the Python compatibility headers: legacy audio
and table layouts, source initialization, arithmetic/post-processing, scheduling,
table mutation, and descriptor allocation/setter helpers. The last two live
`INIT_INPUT_STREAM` sites (Chorus and TableWrite) now use checked source resolution.
Required Python type, arithmetic protocol, trigger and callback helpers remain.

Stream, PVStream, TableStream and MatrixStream no longer embed fallback native
descriptors. Unbound/detached handles have null native pointers. Audio handles
retain only the ID and output channel for safe introspection after owner death;
registration rejects handles without native state or callback owners. Descriptor
validation and table buffer exports reject missing storage. Dead C accessors and
recording helpers with no remaining callers were removed. Processing, duration
and lifetime callbacks remain required for host interpreters and Python callbacks.

The optional Gain extension template now owns a concrete native processor and
uses checked source/control bindings, native arithmetic/scheduling, GC traversal
and explicit unregister/detach cleanup. Its header documents the native API and
its README describes building against the new layout. Custom extensions using
the removed macros must adopt native bindings and rebuild. The subsequent
soundfile retirement slice removes the remaining file adapter.

Validation uses float/double extension builds, focused audio/table/matrix/PV
binding and rendering tests, retained-wrapper/invalid-descriptor regression tests,
and the shared native engine/object tests under ASan/UBSan in both precisions.
The optional Gain template is compiled and exercised in both precisions. The
runtime table fixtures exposed an earlier TrigTableRec extraction regression:
nonzero fade durations used floor instead of the original nearest-sample rounding
with a half-sample offset. That conversion is restored, with a native regression
assertion and the original full-buffer fixtures as coverage. No full
test suite is run; the final migration-wide run remains deferred.

## Expr and MML host integration

Status: **implemented; awaiting review (2026-12-11)**. Expr evaluation and MML
sequencing still execute in pyo, as required by the algorithm exclusions. Their
Python parsers, event representation, evaluation order and public facades remain
in place. No standalone asig Expr or MML algorithm objects have been added.

`Exprer` now owns `asig_multi_output` storage and scheduling for its configured
output count. Its feedback/output array aliases stable native component blocks;
the input-history scratch and expression nodes remain host resources. Inputs are
resolved once to checked, retained provider/Stream pairs before rendering, rather
than calling `_getStream()` for each input at every sample. The input list is a
prepared snapshot: external list edits and edits to the getter's returned list
require `setInput` or reassignment of `input` to change connections. Replacement
must preserve the compiled input-channel count, commits all providers atomically,
and retains evaluation histories. Invalid/short sources preserve the existing bank.

`MMLMain` owns one `asig_multi_output` containing eight banks of polyphony-sized
channels: trigger, frequency, amplitude, duration, completion, X, Y and Z. Existing
sequencing arrays alias these blocks; six per-voice value arrays share one checked
host allocation. Scalar state, loop positions, pending-list behavior, Python token
interpretation, RNG use and event timing remain in the host algorithm. Sequence,
pending and update setters validate lists of strings before committing references;
`sequence` property assignment follows the same setter. Lists remain Python lists
with their existing event-edit semantics. The low-level default polyphony is now
one; nonpositive or unrepresentable dimensions are rejected before allocation.

Expr and all eight MML output/component types own `asig_output` views over the
appropriate stable raw descriptor. Each view retains its producer, applies shared
native arithmetic, schedules independently and never advances the producer.
Constructors validate producer types, channel ranges and effective block lengths
before registration. Source/producer lifetimes survive facade deletion. Checked
mul/add properties retain scalar/audio control owners and preserve prior settings
on failure. Server/stream identities are read-only. Producers use native stream
play/stop parsing, preserving MML's voice-position restart rule and effective
resampling configuration snapshots.

All eleven concrete host types have removed `pyo_audio_HEAD`, legacy object
initialization/deallocation, mode arrays, numerical post-processing macros and
PLAY/OUT/STOP dependencies. Clear paths unregister/detach wrappers before releasing
native blocks, prepared source banks, controls, interpreter resources and producer
references. Partial constructor failures are destroyable; native dimensions and
host buffer products are checked. TriggerDummy is unchanged. The later soundfile retirement slice removes the
remaining file adapter. Ordinary Python stream wrappers and native callback/lifetime adapters
remain necessary binding infrastructure. The subsequent legacy cleanup removes
the unused macro definitions and embedded descriptor fallbacks.

Validation is limited to this integration. Frozen pre-change expression and MML
fixtures compare complete sample buffers and block probes in both precisions:
multiple inputs/outputs, recursive feedback, variables/expression edits, polyphonic
trigger/frequency/amplitude/duration/end/X/Y/Z streams, pending music updates,
loops and timed stop/restart. The baseline uses the original interpreter source
against the same supporting native library. Focused Python checks cover all nine
view types, eager Dummy interoperability, producer/source retention, GC cycles,
constructor unwind, invalid dimensions/channels, checked property rollback,
prepared input replacement and short producers. Shared native `engine` and
`objects` suites pass under ASan/UBSan in both precisions. Both Python extension
precisions build successfully. No full test suite was run; it remains deferred.

## Native Dummy expressions and shared configurable VBAP

Status: **implemented; awaiting review (2026-12-11)**.

Ordinary Python Dummy now embeds `asig_sig` and checked `AsigParameter` references
instead of boxed scalar state, legacy processing selectors, mode arrays and a
Python-owned sample buffer. Native Sig supplies scalar fill/audio copy, output
arithmetic and scheduling. No separate `asig_dummy` processor is needed. Input
setters still render immediately after successful connection/configuration so
arithmetic expressions retain their eager initial output. Construction retains
the active-stream default. Explicit Dummy base construction now initializes a
usable zero-valued object instead of exposing uninitialized binding state.

Dummy retains audio providers and stream wrappers; checked `input`, `mul` and
`add` properties use the same setters as methods. Invalid sources and short
streams leave prior state intact, while server/stream identities are read-only.
GC clear unregisters and detaches before releasing native storage and providers.
The existing extra arithmetic-expression reference and ArithmeticDummy's matching
`decref` path are retained. Shared arithmetic construction macros now check
initializer failures and release the initializer's temporary None reference;
setter failures continue to unwind the partially registered expression. The
TriggerDummy implementation is unchanged.

The general implementation formerly in `src/engine/vbap.c` and `include/vbap.h`
now lives in the core `src/asig/src/vbap.h/c`, without Python dependencies. The old
source/header have been removed because no remaining repository caller uses
their interface. `asig_vbap` owns float-precision gain/smoothing arrays, output
mapping and prepared pair/triplet matrices. Layout initialization prepares
original 2D pair selection or 3D geometry outside rendering, supports explicit
zero-based triplets, and validates counts, finite coordinates, physical indices
and allocator sizes. Builder allocations use copied asig callbacks and unwind
partial failures. Up to eight prepared sets are stored inline; larger layouts
own allocator-backed matrices. Both forms require stationary initialized storage.

Public C APIs provide prepared-matrix initialization, configurable angular
layouts, speaker-layout text loading with status-based errors, independent
cloning, physical output remapping, caller-buffer triplet queries, scalar angular
spread and separate horizontal/vertical span variants, including exchanged Y/Z
axes. These replace legacy Python allocation/errors, nested exported allocations
and the broken explicit-triplet path that attempted to open a literal filename.
No fatal process exits remain. Gain computation performs no allocation or file
I/O. Nonfinite directions/spreads normalize to zero; scalar spread clips to
[0,100] degrees and span controls to [0,1]. A zero spread-normalization sum yields
zero gains. Ordinary finite gain equations and operation order are preserved.

`binaural_panner.h/c` now only prepares the fixed sixteen-speaker/eight-triplet
layout and delegates directly to `asig_vbap_compute_spans`. Its public panner/type
names alias the general VBAP types, preserving access to smoothing and prepared
matrix fields. The fixed eight-set layout requires no allocation or destruction.
Binaural's prepared matrices, speaker numbering, float precision, gain smoothing
and convolution stay unchanged. C consumers must rebuild against the updated
headers because the panner now shares the general layout's storage dimensions.

Focused validation covers eager expressions, scheduling, checked connections,
source retention, direct GC cycles, failed arithmetic construction, legacy Expr
interoperability and both Python precisions. Existing arithmetic/base-object
cases and the HRTF/Binaural frozen fixtures are selected without running the full
suite. The independent `vbap` native suite compares all four runtime variants
against original loops in both dimensions and checks automatic/explicit geometry,
remapping, cloning, file errors, every builder allocation failure and allocation-free
gain rendering. The existing `hrtf` and `signals` suites cover the reused panner
and Sig algorithms. Native checks use ASan/UBSan in both precisions; installed
static/shared C and strict C++11 consumers cover the exported APIs. Strict C99
checks pass and Doxygen adds no new warnings. The complete suite remains deferred.

## Waveguide reverberation and stereo channel views

Status: **implemented; awaiting review (2026-12-11)**. The three concrete types
in `src/objects/wgverbmodule.c` now have separate native pairs: `wg_verb.h/c`
for WGVerb, `st_reverb.h/c` for the stereo STReverb producer, and `st_rev.h/c`
for independently scheduled STRev channel views. All are core sources, installed
public headers and part of both Python precision builds.

WGVerb owns its common `asig_object`, eight fractional delay lines, damping
cache, junction state and jitter histories. STReverb owns an `asig_multi_output`
producer with two stable raw channel descriptors, two eight-line networks,
thirteen early-reflection lines and dry-panning scratch blocks. STRev owns an
`asig_object` and borrows one raw producer descriptor, copies that channel and
applies native output arithmetic without advancing the producer. The Python view
retains the concrete producer and exposes its `mainSplitter` identity read-only.
Register a producer before its views; native hosts retain borrowed providers,
producer and RNG storage until all connections are removed.

All objects support explicit and effective-server-snapshot initialization, remain
inactive/unregistered after initialization, and unwind partial allocation failures.
Rings and scratch share one owned allocation per processor. Initializers validate
rates, positive representable ring lengths, quarter-size early-reflection lengths
and allocation products. Extremely short delays normalize otherwise invalid
interpolation indices before reading; regular-rate output and arithmetic order
remain unchanged. Failed source/control edits preserve prior connections. Render,
reset and room edits allocate no memory and invoke no host callbacks.

Scalar/audio dispatch is selected when controls are connected. WGVerb samples
feedback, cutoff and wet mix per sample for audio controls. STReverb samples
position, cutoff and mix per sample, while audio revtime reads sample zero once
per block. Damping, feedback clipping, position-dependent early-reflection panning,
wet/dry mixing, decay-time conversion and planar channel ordering retain the
original loops. Both producers use an explicit borrowed shared RNG word, with an
owned fallback initially seeded to one; Python connects its existing module word
without adding seed calls or constructor draws. Draw order matches the original
network loops, including when other random objects share the word.

Reset behavior is preserved rather than generalized: WGVerb clears rings and
interpolation guards, positions, filter memories and junction sum while retaining
jitter phases/targets and damping cache. STReverb clears active ring samples but
retains their guard samples, clears complete early-reflection allocations, panning
scratch and output blocks, and retains jitter phases/targets and damping caches.
Room edits clip finite scaling to [0.25,4], reset ring positions and jitter targets,
recompute delay/decay lengths and clear the original two-room-unit prefixes of
preallocated four-room-unit buffers. Storage beyond those prefixes, current
output blocks and damping caches remain intact. Room edits never move output
descriptors. First-reflection gain retains its dB-to-amplitude conversion.

Python adapters own parsing, provider/stream retention, heap types and numeric
protocols. Checked native-backed properties replace writable raw pointer members;
server/stream identities and the view's producer identity are read-only. GC clear
unregisters streams and detaches retained wrappers before freeing native storage.
STRev rejects wrong producer types, invalid channels and short producer blocks.

Focused validation: all 48 frozen scenarios per precision match pre-extraction
tails across 8000/44100 Hz, all scalar/audio modes, shared RNG order, resets,
room-size/gain edits and output arithmetic. Independent native reference loops
compare every sample and RNG word across all 24 mode combinations and long tails.
The `wgverb` C target adds partial-allocation failures, allocation-free render/edit,
provider rollback, reset histories, stable stereo descriptors, invalid dimensions,
and short-delay/room-boundary coverage. It passes ASan/UBSan in both precisions.
Python ownership checks cover constructor unwind, cycles, checked properties,
channel validation, producer retention and arithmetic control retention. Installed
C and strict C++11 consumers render a scheduled producer/view graph against
static/shared libraries in both precisions. Strict C99 checks pass; Doxygen adds
no new header warnings. **The complete suite remains deferred until migration is
complete.**

## Utility processors, conversions and integer resampling

Status: **reviewed and accepted (2026-12-11)**. All 17 concrete types in
`src/objects/utilsmodule.c` now use individual native public header/source pairs:
`print`, `snap`, `interp`, `samp_hold`, `track_hold`, `compare`, `between`,
`denorm`, `db_to_a`, `a_to_db`, `scale`, `cents_to_transpo`,
`transpo_to_cents`, `m_to_f`, `f_to_m`, `m_to_t` and `resample`.
They belong to the core CMake targets, installed umbrella header and both Python
precision builds. No Python objects or C API calls enter their numerical state.

Each processor owns an `asig_object`, output storage, scheduling/arithmetic
configuration and numerical history. Explicit initialization accepts output rate,
block size and allocator; `_init_from_server` snapshots the effective server
configuration without registering or starting a stream. Connections borrow
validated native stream descriptors; hosts keep providers alive and serialize
edits against rendering. Scalar/audio kernel selection is cached on setters.
Rendering allocates no memory; Print's explicitly supplied host reporter may
invoke host services. `utils_internal.h` contains private precision-selected math
and bounded integer conversion helpers.

Interp retains per-sample interpolation clipping. SampHold and TrackHold retain
their separate target windows and capture/rearm behavior. Compare retains all six
predicates, including approximate equality and inequality both including their
boundary endpoints. Between keeps its inclusive minimum and exclusive maximum.
Scale reads the first sample of each audio control once per block, and preserves
reversed ranges, degenerate inputs, exponent clipping and all direction branches.
Denorm borrows an explicit shared RNG word or uses its own seeded fallback; the
Python constructor retains the DENORM seed coordination and exact sample-precision
word conversion, including the different float/double noise amplitudes.

Conversions retain their initial caches and clipping rules. FToM intentionally
retains its existing changed-frequency behavior: it updates the conversion cache
without writing that output slot; unchanged frequencies write the cached note.
Its 8.1758 comparison/8.1578 replacement is preserved. MToT retains the initial
cached output of 8.1757989156437 for input zero; changing central key does not
invalidate a held input note. These behaviors are characterized, not repaired as
part of extraction.

Snap copies finite, nonempty pitch choices transactionally. **Mutating the original
Python list requires another `setChoice` call.** Choice/scale edits preserve the
held input/output cache, so an unchanged input still retains its current pitch.
The last choice determines the repetition period, including for unsorted pools.
Nonfinite and out-of-int-range input pitches hold the prior output; large positive
pitches use bounded remainder reduction, and output integer conversion saturates.
These boundaries replace undefined integer conversions and potentially stalled
large-pitch subtraction loops.

Print owns interval/change detection and calls a typed native reporter with an
opaque `object` and selected sample. Python owns Unicode messages and stdout
formatting, pins each message through a write, and pins the input provider and
stream through the entire compute block. Stdout callbacks may replace providers,
messages and controls while the current block finishes reading its cached input.
Its output remains silent and it has no output arithmetic.

Resample snapshots the previous/current server resampling factors and validates
its fixed conversion direction, ratio and required input length independently of
output block length. Modes zero/one retain zero-padding or sample-hold upsampling
and discard downsampling; higher modes retain original polyphase coefficients,
processing order and circular histories. Filter construction uses temporary
allocator storage outside rendering. Mode replacement prepares all rows,
coefficients and histories before committing; allocation failure leaves every
old pointer and history sample intact. Successful replacement clears histories
and bounds the write position for a shorter filter. Switching to unfiltered mode
releases old filter storage. The low-level Python constructor now defaults to
mode one, matching the facade, instead of relying on an uninitialized mode.

Python adapters retain providers/stream wrappers, argument parsing, seed IDs,
message printing and numeric protocols. Native-backed source/control properties
perform the same checked setters as method calls; invalid edits preserve prior
connections, and `server`/`stream` identities are read-only. GC traversal and clear
unregister streams and detach retained stream wrappers before releasing storage.

Validation is limited to this migration: independent C reference loops cover all
scalar/audio dispatch combinations, comparison/scale modes, cache behavior, noise,
both resampling directions and filtered/unfiltered modes. Additional native checks
cover allocation failure at every initialization stage, transactional pool/filter
edits, allocation-free processing, server snapshots, shorter filter histories,
extreme pitch conversion and typed reporting. The `utils` target passes ASan and
UBSan in both precisions. Frozen pre-extraction captures match all 323 scenarios
per precision. Focused Python checks cover sources, scalar/audio properties,
secondary inputs, constructor unwind, cycles, copied choices, arithmetic and
stdout reentry; only the two existing engine resampling cases are selected from
that suite. Installed C and strict C++11 consumers pass against static/shared
core libraries in both precisions. Strict C99 checks pass; Doxygen adds no new
warnings. **The complete test suite is deferred until migration is complete.**

## Remaining triggered processors and callback dispatch

Status: **reviewed and accepted (2026-12-11)**. All 17 concrete types in
`src/objects/trigmodule.c` now use native processing state. TrigEnv retains its
existing implementation and review boundary; the other 16 types each have their
own public header/source pair:

- `trig_rand_int`, `trig_rand`, `trig_choice`, `trig_xnoise`, `trig_xnoise_midi`
  and `percent` own held targets, portamento, distribution histories, copied
  choices, cached scalar/audio dispatch and explicit RNG connections. Python
  retains existing server seed IDs and the shared module RNG word. TrigRandInt's
  constructor draws its first held integer; the two Xnoise families draw their
  initial loop length after connecting the shared RNG. Draw counts, ordering,
  control sampling points and distribution histories match the frozen cases.
- `trig_linseg` and `trig_expseg` own active/prepared point storage, segment
  timing, current values, increments/phases, latched shape controls and raw
  completion blocks. A setter converts and prepares replacement storage; the next
  unit trigger swaps it into use without allocating or freeing during rendering.
  The old allocation remains available for control-thread replacement/destruction.
  Their original sample-precision time arrays and reciprocal-rate conversion,
  double accumulation, completion ordering and endpoint output behavior are retained.
- `iter` owns typed scalar/audio choices, selection progress, held output and its
  completion block. Python resolves/retains providers and stream wrappers when
  setting choices. Replacing a list retains an audio source still selected from
  the old list until a later selection, including after external references die.
- `counter`, `thresh`, `timer`, `count`, `next_trig` and `trig_val` own their
  numerical histories, bounds/direction, threshold arm state, gate state and held
  samples. Timer checks stop before start at each sample; NextTrig tests its input
  before arming from input2. Count retains its inclusive maximum/zero-unbounded
  rule, while Counter uses its existing exclusive upper bound and bounce order.
- `trig_func` scans exact unit events and invokes an explicit typed native host
  callback. Its Python trampoline snapshots the callable/argument for each event,
  preserves synchronous callback edits for later triggers in the same block and
  prints callback errors before aborting the rest of that block. Input/provider
  references remain pinned through the whole block, including reentrant input
  replacement. It produces silence and applies no output arithmetic.

Each processor owns an `asig_object`; initialization is inactive/unregistered and
supports explicit rate/block sizes or `init_from_server` snapshots. Source owners
and shared RNG words remain borrowed in C. Hosts keep initialized objects stationary
and serialize edits/rendering. Fixed processing allocates no storage or Python
objects; only TrigFunc invokes explicit host code. Python retains facade expansion,
InputFader behavior, argument parsing, source/callback ownership and scheduling.
All ordinary outputs use the existing nine arithmetic modes; completion outputs
remain raw zero/one. TrigLinseg, TrigExpseg and Iter also expose stable nonscheduled
`completion` descriptors for native chaining, without registering another producer.

Existing defined behavior is preserved: consecutive unit inputs retrigger at
every sample; nonunit values are not events. Threshold detection retains its
separate comparison/arming rules. Stop/play retains numerical histories, and
completion views retain the existing segment/Iter stop behavior. Pending point
and shape edits do not interrupt an active segment. No dependency sorting, event
queue, extra trigger gap or Python call within numerical distribution kernels is
introduced. The already accepted random conversion/Poisson/walker guards are
reused by the triggered distribution implementations.

Accepted behavior changes for this slice:

- Iter choices and segment point arrays are converted at their setter/constructor
  boundary. In-place list edits now require another setChoice/setList call. For
  segments, that prepared snapshot still takes effect on the next trigger.
  Invalid list replacements preserve the existing native arrays and connections.
- Empty choices, malformed/nonfinite envelope points, decreasing time arrays,
  nonzero initial point times, incompatible source buffers and invalid discrete
  modes now raise errors. MIDI endpoint sums/differences must fit signed int;
  reversed and outside-[0,127] ranges retain their clipped note mapping behavior.
  Unsafe low-level identity fields are read-only; scalar/audio properties use
  checked setters with reference rollback.
- Positive ports shorter than one sample use one sample, avoiding a zero-step
  division/stalled transition. Nonfinite or unrepresentable port durations raise
  before changing the native state. Random integer conversion saturates safely,
  and a rounded random-choice endpoint selects the final valid entry.
- Counter and Timer/Count histories use fixed signed/unsigned 64-bit storage.
  Counter transitions and Timer elapsed counts saturate at their relevant signed/
  unsigned limits; Count retains unsigned wrapping. Negative/out-of-range Iter
  reset indices select zero instead of permitting an invalid list access.
- Callback assignment requires a callable and failure preserves the old function.
  Reentrant callable/argument/input edits retain live references through dispatch;
  callback failure aborts only the current block. Native C callback owners must
  retain replaced input storage until the current process call returns.

Validation is scoped to this change: `test_trig_remaining` compares independent
original kernels, scalar/audio controls, three block lengths, envelope completion,
all thirteen distributions, RNG ordering, resource rollback, allocation-free
rendering and failed initialization/cleanup. The existing `triggers` native suite
protects the unchanged prototype. Both run with address/undefined-behavior
sanitizers in float and double. Pre-extraction Python fixtures cover 160 scenarios
per precision; the related Python suites cover checked edits, pending lists,
old-bank audio ownership, callback reentry/errors and GC cycles. Installed C/C++11
consumers exercise native graph processing through static/shared libraries in both
precisions. CMake, setuptools, umbrella/install exports and CI include all pairs.
The two related native suites pass in each precision under sanitizers; all 80
related Python tests pass with debug allocation enabled. Strict C99 checks pass,
and Doxygen adds no warnings beyond the same 25 unrelated existing warnings.
Installed C and C++11 consumers pass with static/shared linkage in both precisions.
Local execution is Linux; macOS/Windows remain CI checks. The complete regression
suite is intentionally deferred until migration completion.

## Trigger timing with Metro and TrigEnv: implemented, awaiting review

Status: **implemented; awaiting review.** The plain FFT and PV slices
remain accepted. Metro is ported from `src/objects/metromodule.c` and TrigEnv from
`src/objects/trigmodule.c`, retaining their facades in `pyo/lib/triggers.py`.
The standalone `examples/triggers.c` exercises Metro → TrigEnv → Sine gain and
completion → second TrigEnv, retaining full audio buffers and event sample indices
through an idle tail. The remaining generators from `metromodule.c` are reviewed
and accepted (2026-12-05) in the separate slice above. The remaining trigmodule
processors are now extracted in the separate implementation/review slice below;
the prototype validation described here predates those ports. This prototype and the later generator slice have separate
review boundaries.

### Implemented boundary and validation

- Concrete native processors live in `metro.h/c` and `trig_env.h/c`; shared
  `interpolation.h/c` supplies all four algorithms. CMake static/shared targets,
  installation, umbrella headers, both Python precisions and Doxygen include them.
- Separate Python Metro/TrigEnv structs own native state and connection references.
  TriggerDummy uses `asig_output` over a checked borrowed raw trigger block and
  retains its provider, scheduling wrapper and TriggerStream. Its block callback
  refreshes the raw pointer without invoking the producer. TrigEnv completion
  wrappers retain their producer, and TriggerStream clears its raw pointer before
  releasing that owner. Each getter creates a view; the producer does not retain
  views, avoiding a producer/view cycle and preserving immediate graph teardown.
- At this trigger slice, ordinary Dummy remained numerically legacy; it now uses
  native Sig as documented in the Dummy expression slice above. Its input setter validates frame
  counts and commits source/wrapper references together. The four shared arithmetic
  construction macros propagate setter failures instead of printing/clearing them;
  this prevents Metro's polyphony multiplication from hiding short control sources.
  Legacy trigger producers remain numerically unchanged: retaining each provider
  keeps their raw buffer alive through the view, including scheduling-only streams.
- `trigger_scenario.py` and `fixtures/trigger_legacy.json` capture float/double
  output before extraction, including every polyphonic Metro voice, scalar/audio
  controls, start/stop/resume, fractional periods/durations, all interpolation modes,
  envelope arithmetic and completion blocks. Undefined endpoint reads are excluded.
  Accepted TableRead and MatrixRec frozen suites also cover the shared helper/view.
- `tests/test_triggers.c` independently checks pulse clocks across block sizes,
  exact unit inputs, held/adjacent triggers, endpoints and short guarded tables,
  duration latching, shrink behavior, setter rollback, descriptor stability,
  all owned allocation failures and allocation-free processing. Python tests cover
  parity, control validation, graph GC, two completion views, legacy TrigFunc and
  TrigRand consumers, input crossfades and block-quantized delayed/finite scheduling.
- Intentional safety corrections have separate expectations: invalid audio periods
  emit zero while advancing the finite clock; clock overflow saturates at DBL_MAX.
  Nonfinite or unrepresentable latched durations/steps cancel without completion.
  Endpoints read the guard safely (cubic size-one retains data[0]); shrinking past
  the active position emits zero audio and one completion. Explicit, delayed and
  duration-expiry TrigEnv stops clear both outputs. Normal completion remains
  strictly position > size and never stops scheduling.

Validation: all **16 C tests/examples pass in each precision** with AddressSanitizer
and UndefinedBehaviorSanitizer. Both Python extensions build; **257 Python tests
pass** with `PYTHONMALLOC=debug`, including all previously migrated suites and
`test_baseObjects.py`. The frozen trigger captures match in float and double.
Strict C99 warning checks pass in both precisions, the standalone example compiles
and runs against both installed shared libraries, and Doxygen reports no warnings
from the new headers. Validation ran locally on Linux; the existing Windows/macOS/
Linux precision matrix includes these tests, but those platforms were not run
locally. No additional trigger family is included in this implementation.

### Representation and native files

A trigger is carried as an ordinary audio-rate sample stream: a canonical event
is one sample equal to one, with zeros elsewhere. Reuse `asig_stream` and existing
ordered rendering. No event queue, trigger-only scheduler, event-list transport,
or new trigger-object base is needed for this prototype. Consumers test exact
`sample == 1`, preserving pyo behavior. Do not substitute nonzero, threshold,
zero-crossing or rising-edge detection: consecutive incoming ones retrigger at
each sample, while values such as .5, -1 or 2 are not triggers. Do not insert a
mandatory gap or debounce an arbitrary incoming stream.

| Header/source pair | Implemented responsibility |
|---|---|
| `metro.h/c` | `asig_metro`: one scheduled periodic unit-pulse output, native scalar/audio interval, fixed phase offset, double clock state and armed flag; one instance per expanded Python voice |
| `trig_env.h/c` | `asig_trig_env`: borrowed trigger/audio source and native table descriptor, scalar/audio duration, cached interpolation, latched playback state, ordinary envelope audio output and separate owned completion-trigger block/descriptor |
| `interpolation.h/c` | Shared Python-independent nearest/linear/cosine/cubic numerical helpers and cached selection, extracted from the complete four-function legacy interpolation module |

Use one concrete object per pair, including bases if later required. Both new
processors can reuse `asig_object` for scheduling and ordinary output storage.
Metro's generated output is the trigger signal itself, with canonical zero/one
samples before any explicitly requested low-level arithmetic. Its Python facade
continues to bypass out() and expose no effective mul/add controls. Preserve the existing
low-level base arithmetic methods via native arithmetic. A deliberately scaled/
offset ordinary audio view is no longer guaranteed to contain canonical pulses.
TrigEnv's envelope has standard native mul/add/sub/div; its completion block
stays raw zero/one and is unaffected by envelope arithmetic.

TrigEnv exposes a stable borrowed `asig_stream` descriptor for its completion
buffer, with block metadata but no process callback or separate registration.
Native hosts can connect that descriptor directly to another envelope. It must
remain alive until borrowers disconnect. Multiple consumers read it without
advancing, clearing or consuming the producer's events. Reuse the existing
Python TriggerStream/TriggerDummy path for `env['trig']`; a generic native
`asig_output` view can supply TriggerDummy's independent copy/scheduling/arithmetic.
Ordinary Dummy now reuses native Sig in its separate expression slice; other
producers retain their own migration boundaries.

### Metro clock, polyphony and scheduling

Preserve the current double `current_time`, `sample_to_sec`, fractional offset
and flag algorithm, including operation order. Scalar time remains double;
audio time samples are converted to double at each sample. The boundary branch
first emits zero, subtracts one period and arms the next pulse. A pulse is emitted
only by the later `else if` branch when its offset threshold is reached. Do not
replace this with an integer-period counter, oscillator, catch-up loop or a pulse
on the wrap sample. Freeze first-pulse timing, nonintegral periods, fractional
roundoff and the extra sample between a wrap and the offset-zero pulse.

Native Metro represents one voice with time in seconds and a normalized offset.
The Python facade retains its current expansion: input-major then polyphony,
period `time * poly`, offset `voice/poly`, and independent native clock/flag state
per voice. Audio controls retain their existing multiplication streams and
registration order. Validate positive polyphony and checked expansion products
before constructing voices; preserve scalar/audio/list broadcasting.

Metro is initially inactive: construction does not call play. Play/stop retains
the existing phase/flag state rather than silently restarting a fresh cycle.
A stopped main output is zeroed through the usual stream behavior. Test resume,
repeated play, delayed play, duration expiry, interval changes and polyphonic
staggering explicitly. Existing scheduling arguments remain rounded to audio
blocks by the shared parser; sample-accurate pulse placement within a rendered
block does not imply sample-exact arbitrary play(delay) or duration scheduling.
No renderer-wide scheduling change belongs to this slice.

Native interval validation: scalar time is finite and positive, offset
is finite in [0,1), and effective sample rate/block size are valid. Invalid scalar
updates fail without replacing state or references. Invalid audio time samples
emit zero, advance the finite clock by one sample and leave the armed flag
unchanged; do not let NaN/Inf poison future timing. This invalid-audio policy is
an explicit boundary correction to characterize separately. Positive periods
near/below one sample retain the current branch behavior, including cases where
wraps prevent subsequent pulses; imposing a minimum period or a new high-rate
algorithm would be a separate reviewed change.

### TrigEnv playback and completion

Read the trigger source as ordinary audio, using exact equality to one. On a
trigger, reset position to zero, latch duration at that sample, and compute the
playback increment from the table's current logical size. Scalar duration is
converted to sample precision before multiplication by the double sample rate,
matching legacy conversion points; audio duration is sampled only at the trigger.
Keep latched sample duration/increment at sample precision and position as double.
Changes to duration between triggers do not retime an envelope already playing.

Retriggering replaces the current playback from its beginning at that exact
sample; it does not mix voices, queue envelopes or emit completion for an
interrupted envelope. Nonpositive duration cancels playback without an end
trigger, as before. Reject nonfinite scalar durations; a nonfinite latched audio
duration disables playback and clears unusable state without manufacturing a
completion event. Characterize arithmetic overflow/subnormal cases before any
integer index conversion; no NaN/Inf or out-of-range position may be cast to an
index. These safety cases have separate expectations from defined legacy output.

Preserve sample ordering: clear the current completion slot, handle input event,
read the envelope sample if active, advance its position, then check completion.
The existing completion condition is strictly `pointer_pos > table_size`, not
`>=`. An exactly representable duration can therefore read the endpoint on the
following sample before completing. Capture and retain that timing, including
block-boundary events and a retrigger coinciding with a would-be completion.
Do not silently change it to a different duration convention.

The endpoint read needs a safety correction: legacy linear/cubic interpolation
can read beyond the single guard when the integer index equals logical size.
Read the guard directly at that endpoint without accessing size+1, while
preserving defined short-table cases such as cubic size-one returning its sole
logical sample. Keep the strict completion sample independently of this bound
fix. Historical captures must not turn undefined endpoint memory reads into a
numerical oracle; add analytical endpoint expectations separately.

Borrow a stable `asig_table` through the existing owner-backed TableStream bridge.
Validate replacements before releasing the old owner. During active replacement
or resize, preserve the latched increment and playback position as the old code
does; do not rescale progress automatically. Re-read current descriptor storage
at block entry. If a shrink leaves the active position past the new endpoint,
complete safely at the first affected sample with zero raw audio and one end
pulse, before any table access. Freeze this boundary correction separately.
Test size-one/two tables, guard values, growth/shrink and same-size replacement.

Keep envelope activity distinct from scheduling activity. A scheduled TrigEnv
continues producing zeros while idle and can accept the next event. Stop/play
preserves its playback position/activity unless a trigger retriggers it. Concrete
stop handling clears both audio and completion outputs so stale end pulses cannot
replay through a still-active view. Apply it consistently to explicit/delayed
stop and duration hooks, using the concrete stop function. This is a deliberate
side-buffer correction; characterize expiry ordering with completion consumers
before accepting it. Normal envelope completion does not stop scheduling and its
one pulse remains available to all same-block consumers, then clears next block.

### Shared interpolation and compatibility paths

Move the existing four interpolation algorithms into `interpolation.h/c` with
sample-precision math, documented guarded-table contracts and named mode values
preserving IDs 1–4; mode zero normalizes to linear. Unsupported modes are rejected
rather than leaving a null/stale dispatch pointer. Use a cached function pointer
selected by setters, without per-sample mode switches or allocation.

Keep `include/interpolation.h` and legacy function names as thin forwarding
entry points for remaining callers. Replace TableRead's duplicate numerical
implementations with private forwarding adapters while retaining its accepted
public interpolation callback typedef/signature. New shared helper interfaces
use const data and size_t indices/counts; signed legacy adapters check their
arguments before conversion. Audit valid-domain callers and preserve numerical
operation order, cosine argument conversion and cubic edge extrapolation.
Centralize safe endpoint behavior without clamping/wrapping ordinary positions
or normalizing table values. TableRead's frozen float/double fixtures and native
reference suite must remain unchanged by helper extraction.

### Python bridges, ownership and trigger views

Use separate concrete Python Metro and TrigEnv structs, each owning only its
matching native state plus server/stream/source/table references. Group each
struct with its methods, properties and type metadata. Native state owns time,
mode dispatch, position, latched duration, interpolation and output buffers;
Python handles expansion, InputFader ownership, parameter conversion and UI.
Use existing checked audio/control/table binding helpers and receiver block
validation. Check underlying sources as well as InputFader/arithmetic proxies,
so a correctly sized proxy cannot hide a short resampling-block input. Constructors support explicit native configuration and effective
`init_from_server` snapshots. Setters prepare/validate before committing and
release previous Python references only after native connections are updated.

Retain TrigEnv's InputFader semantics. Crossfading two trigger signals can produce
fractional values that fail the exact-one predicate; do not silently replace that
crossfade with a hard event switch. Capture input replacement/crossfade behavior
explicitly, including coincident pulses from old/new sources.

TriggerStream already supports an optional owner reference for native TableRead
and MatrixRec outputs. Apply GC-aware owner/detachment rules to TrigEnv, with independently allocated
Python views retaining their producer rather than a producer-owned wrapper cycle.
Keep completion wrappers valid after parent facade deletion; detach data before
native storage is destroyed. TriggerDummy's view retains the producer and raw
trigger wrapper, validates nonnull data and block length using the producer's
scheduling stream, then copies/postprocesses without rerunning the source. This
avoids inventing a new native trigger representation or changing every existing
TriggerStream layout solely for this prototype. For a legacy raw trigger buffer,
the view can embed a nonscheduled asig_stream descriptor over its checked data
and provider frame count, refreshing the borrowed data pointer through the C
accessor at block entry if needed.

Audit legacy `_getTriggerStream` ownership/free paths that interact with the
bridge; use mechanical safe detachment where necessary without porting their
numerical processors. Do not silence all trigger views just because their owner
is inactive: TableRead/MatrixRec final-event timing is already characterized and
must stay intact. The concrete TrigEnv stop policy above is separate from a
global change to recorder/table completion behavior.

Register Metro, input fader, TrigEnv, completion view and downstream consumers in
dependency order, with control sources before readers. Same-block registry order
must preserve pulse sample indices through the chain; no lazy processing,
implicit source autoplay, dependency sorting or per-event Python call is added.
TrigFunc was retained as a legacy interoperability consumer in this prototype. It
now uses explicit native callback dispatch in the separate remaining-trigger slice.
Python execution time is not a hard-real-time guarantee; a native trigger denotes
an audio sample instant independently.

### Implementation, characterization and review boundary

1. Capture workspace float/double characterization before changing numerical
   code: every Metro voice, TrigEnv audio and completion samples, downstream
   event counts, scalar/audio time/duration, interpolation modes and channel/poly
   ordering. Include fractional periods/durations and start/stop/retrigger edits;
   exclude unsafe endpoint reads from historical numerical expectations.
2. Extract/test interpolation and compatibility forwarding first. Verify accepted
   TableRead results, short-table and guard boundaries in both precisions.
3. Port Metro and its Python adapter. Test exact pulse indices independently,
   including inactive construction, offsets, polyphony, clock carry across blocks,
   invalid audio samples and control/source lifetimes.
4. Port TrigEnv, its completion descriptor and TriggerDummy's native output-view
   adapter. Validate with deterministic hand-authored trigger buffers before
   connecting Metro; keep the completion path independent of envelope arithmetic.
5. Add a standalone Metro → TrigEnv → Sine-gain example, plus completion → second
   TrigEnv chaining. Capture full buffers/event indices and an idle/tail interval,
   without devices or Python callbacks. Add pairs to umbrella headers, builds,
   install exports, both extensions and Doxygen; update README and this inventory.
6. Run native sanitizers/reference suites and Python debug-allocation regressions,
   then stop for review/fine-tuning before porting more trigger processors.

Native tests cover impulses at every block position, multiple and adjacent event
samples, no-event blocks, held ones and nonunit/nonfinite inputs; retrigger before,
at and after completion; duration sampling, nonpositive/nonfinite durations,
strict endpoint timing, interpolation/guards, resize/shrink and scalar/audio
arithmetic. Metro tests cover zero/fractional offsets, long-running fractional
clocks, poly ordering, first/resumed pulse and sub-sample intervals. Inject failure
at each owned allocation; prove stable descriptors, failed setter rollback and
allocation-free processing. Distinguish sample-accurate DSP events from the
existing block-quantized scheduling API.

Python tests cover public Metro/TrigEnv behavior, checked controls and tables,
resampling-block snapshots, InputFader transitions, poly/channel broadcasting,
multiple independent trigger consumers, stop/delay/duration, parent/source/table/
completion-view GC and cycles, live registry mutation and legacy TrigFunc/random/
envelope consumers. Re-run accepted TableRead/MatrixRec trigger fixtures and all
prior migrated-family suites. Use the existing Linux/macOS/Windows standalone
precision matrix, float/double workspace subprocess fixtures and public docs/
install checks. Keep intentional invalid-input, endpoint, shrink and stop-buffer
corrections explicit; do not mark this slice accepted until its
code, validation and review are complete.

## Optional OSC component and OscReceive: accepted

Status: **reviewed and accepted (2026-12-01)**. The optional dependency pattern,
OscReceive shared UDP producer, per-address audio views and Python adapters are
accepted. The remaining OSC ports are planned below; interoperability testing
does not mark those implementations migrated.

- `ASIG_WITH_OSC` defaults to ON. OFF skips discovery and excludes OSC quietly.
  ON discovers liblo development files, enables OSC when found, and otherwise
  emits a configure warning and continues with OSC excluded. `ASIG_HAS_OSC` is
  the effective result in a generated, installed header; failed discovery does
  not rewrite the requested cache option.
- `cmake/FindLiblo.cmake` supports pkg-config hints and header/library fallback,
  nonstandard prefixes, imported dependency targets and static dependency metadata.
  Separate static/shared OSC libraries keep liblo outside the core targets.
  Installed consumers request `COMPONENTS OSC`; core-only package discovery and
  linkage work without liblo. Disabled builds omit OSC implementation headers,
  targets, examples and tests, and still install the guarded feature interface.
- `osc_receiver.h/c` owns the UDP socket, latest-value address storage and a
  processing-only scheduling stream. `osc_receive.h/c` owns one per-address audio
  output, copied path, smoothing history/coefficient, arithmetic and scheduling.
  The Python producer/output structs retain server, streams and source owners;
  value storage, polling and numerical processing delegate to their native objects.
- Preserve exact address lookup, precision-specific liblo numeric coercion,
  target sampling once per block, sample-precision smoothing and coefficient,
  channel/arithmetic broadcasting, interpolation toggles, and stop/play history.
  Incoming unknown paths remain stored. Deleted paths safely read zero through
  retained views. Invalid paths/configuration and socket failures report errors
  instead of unsafe dictionary casts or NULL liblo calls. Poll errors terminate
  draining rather than repeating on a negative receive result.
- Polling may allocate inside liblo and when adding an unknown address, so no
  hard real-time guarantee is claimed. Per-address audio processing allocates
  nothing and performs no network calls. Serialize polling, edits and rendering;
  register/poll the producer before its readers and keep it alive while borrowed.
- The setuptools build uses compile/link discovery, the same availability macro,
  and actual source/registration exclusion. `withOSC()` reports the resulting
  build capability. Explicit disablement uses `--without-osc`, the
  `ASIG_WITH_OSC=OFF` environment setting, or `--minimal`; unavailable facade
  construction raises a clear RuntimeError.

Validation includes frozen float/double workspace output captured before the
port, native independent smoothing references, local UDP float/double/integer
messages, multiple paths, live address removal with retained readers, ownership,
configuration snapshots, allocation failure injection and allocation-free audio
processing. Enabled builds pass 18 native tests/examples in each precision with
ASan/UBSan, and 274 Python regressions pass with debug allocation. Explicit OFF
and simulated unavailable-liblo configurations build and pass the 16 core tests;
header/library fallback works with pkg-config discovery disabled. Installed core,
static OSC and shared OSC consumers are checked separately. Local validation is
on Linux. An isolated OSC-disabled Python extension imports, renders core audio,
reports `withOSC() == False`, and raises RuntimeError for OscReceive. The Python
probe's missing-library path is verified with compiler failure injection, and its
success path compiles and links against installed liblo. Installed core-only,
shared OSC, static OSC and double static consumers run; required OSC discovery
fails clearly when the dependency is unavailable. Strict C99 warnings pass in
both precisions; Doxygen adds no new-header warnings. CI now includes explicit
ON/OFF precision builds with liblo installed, missing-dependency builds, and
installed consumers. Windows/macOS OSC runtime tests were not run locally.

### Remaining OSC migration sequence

Status: **steps 1–4 reviewed and accepted (2026-12-06)**. The requested
`oscmodule.c` migration implements these separate review boundaries together;
step 5 remains planned in `src/engine/osclistenermodule.c`. The overall sequence
is not complete. Retain separate concrete native/Python structs; each native object has its own header/
source pair. Keep all implementations in the optional `asig_osc_static` and
`asig_osc_shared` targets under the accepted `ASIG_WITH_OSC`/`ASIG_HAS_OSC` policy.
No liblo types or dependencies enter the core library or general public headers.

| Order | Existing object and source | Native pair(s) and boundary | Status |
|---|---|---|---|
| 1 | OscSend, `oscmodule.c` / `opensndctrl.py` | `osc_send.h/c`: borrowed audio input, owned destination/path, block-rate counter and numeric UDP sending; Python retains InputFader, broadcasting and references | Reviewed and accepted 2026-12-06 |
| 2 | OscListReceive and OscListReceiver, `oscmodule.c` / `opensndctrl.py` | `osc_list_receiver.h/c`: socket and per-path fixed-length numeric vectors; `osc_list_receive.h/c`: one smoothed/arithmetic audio output for a copied path/component index | Reviewed and accepted 2026-12-06 |
| 3 | OscDataSend, `oscmodule.c` / `opensndctrl.py` | `osc_data_send.h/c`: destination, typed pending messages and scheduled sending; Python validates/converts Python values and retains facade routing | Reviewed and accepted 2026-12-06 |
| 4 | OscDataReceive, `oscmodule.c` / `opensndctrl.py` | `osc_data_receive.h/c`: socket polling, OSC pattern filters and borrowed typed-message callback; Python owns callable, GIL handling and tuple/list conversion | Reviewed and accepted 2026-12-06 |
| 5 | OscListener, `osclistenermodule.c` / `listener.py` | `osc_listener.h/c`: explicitly polled listener with a typed-message callback; Python retains the daemon thread, polling interval, lock and callable behavior | Planned |

Share Python-independent typed-value validation/message-conversion helpers where
needed by the data sender, data receiver and listener. Introduce a documented
`osc_value.h` descriptor/callback contract and, if owned prepared messages are
needed, a separate `osc_message.h/c` pair for that object. Keep transport handles
private. Reuse helpers without combining concrete processors into one generic
OSC object or imposing the scalar receiver's exact-path/numeric policy on typed
or list receivers.

### Object-specific behavior to preserve and audit

**OscSend:** sample the input's first sample when the incremented block counter
reaches `bufrate`, send once, and reset the counter. Preserve the initial count,
`setBufferRate` changes, stop/play history, delayed/duration scheduling, InputFader
behavior and channel/host/path expansion. The wire type is explicitly OSC `f`
with float conversion, including in double builds. Validate `bufrate >= 1`,
ports, copied host/path storage and receiver-frame compatibility before committing
connections; replacing an audio source must not release its owner prematurely.
Use a processing-only stream and report transport failures through native status.

**OscListReceive:** keep `num` fixed at initialization and validate positive num,
checked expansion/storage products and component indices. Preserve input-major,
then component order, `_op_duplicate`, address lookup returning num outputs,
per-component arithmetic, once-per-block target sampling and the scalar receiver's
smoothing recurrence/history. The legacy handler accepts at least num arguments,
checks the first num tags against the precision-specific `TYPE_F`, and ignores
extra arguments. Preserve this strict filter, including float/double differences;
do not apply scalar receiver coercion implicitly. Prepare complete vector updates
before commit, retain stable producer descriptors, and define retained readers of
deleted paths to read zero as in the accepted scalar bridge. Validate add/delete/
setValue behavior, resizing restrictions and reader lifetime before changing buffers.

**OscDataSend:** capture deferred `send()` behavior before extraction. Pending
Python lists are currently drained last-in-first-out at a scheduled processing
block, rather than FIFO or immediately on `send()`. Characterize list mutation
between enqueue and processing, stop/resume, multiple pending sends and address
routing. Preserve defined timing/order and observable payload semantics; do not
silently replace them with enqueue-time snapshots. Python-to-native preparation
must validate type/payload lengths before committing a pending message, with
explicit ownership until send/cancel/destruction. Audit `i`, `h`, `f`, `d`, `s`,
`b`, `m`, `c`, `T`, `F` and `N`, including full-width int64 handling on Windows,
blob byte counts, character encoding, four MIDI bytes and boolean/nil payload
conventions. Separate fixes for unsafe/truncating conversions from legacy parity.
Document liblo/message allocation and send failures without claiming allocation-
free networking or silently introducing a different queue policy.

**OscDataReceive:** preserve registered OSC pattern matching, including the
existing match direction, one callback per matching message even when multiple
patterns match, path-first callback arguments, packet order and all supported
argument conversions. The native callback exposes only borrowed typed data whose
path/string/blob storage is valid during the callback; adapters copy into owned
Python objects before exposing values to Python code. Keep callback execution on
the polling/render thread as currently scheduled, with GIL and callable lifetime
handling in the adapter. Protect the poller's lifetime through callback-driven
reference drops and defer unsafe structural edits or destruction until polling
returns. Isolate callback exceptions and reject recursive rendering using the
existing server boundary; do not introduce a native Python dependency or worker
thread.

**OscListener:** audit the complete listener bridge separately from the scheduled
OscDataReceive processor. Keep `listener.py`'s background daemon polling loop and
its approximately 1 ms sleep, callback lock and Python callable semantics in the
adapter. Native polling is explicit and creates no thread. Reuse typed conversion
helpers while preserving callback order and object lifetimes; synchronize socket
teardown with in-flight polling and never let a callback retain borrowed liblo
payload storage. Apply the same unavailable-feature error behavior as the other
OSC facades when liblo is excluded.

### Characterization and completion requirements

Before changing each object, capture float/double workspace behavior with local
UDP and deterministic manual rendering. Test OscSend's exact block counts and
wire tags, list receiver channel/component order and type rejection, data sender
LIFO/deferred mutation semantics, pattern matching and callback argument types,
and listener callback-thread behavior. Use independent wire encoders/decoders
and analytical smoothing expectations so round trips cannot hide two matching
bugs. Audit bytes/Unicode and missing/deleted addresses against the public facade;
document intentional safety corrections independently of valid-domain fixtures.

For every slice, verify malformed/truncated packets and invalid arguments cannot
cause out-of-bounds accesses, NULL liblo calls, partially initialized resource
leaks or endless polling on negative receive results. Exercise local loopback,
multiple addresses/destinations, unavailable/busy ports, callback exceptions,
live registration/address edits, dropped owners and cyclic GC. Inject failure at
each asig-owned allocation and verify connection/update rollback. Socket polling,
message preparation, callbacks and transport may allocate or call Python as
documented; keep pure audio-view processing allocation-free and distinguish OSC
block/poll timing from sample-accurate trigger timing.

Extend the optional build source/install lists, exported targets and Doxygen as
each pair is implemented. Re-run enabled, explicit OFF and missing-liblo builds,
pkg-config fallback, installed core/static/shared consumers, and both precisions.
Retain `withOSC()` and actual source/type-registration exclusion in Python builds.
Extend Linux/macOS/Windows CI coverage where liblo is available and keep the
existing accepted receiver/core regressions passing. Completion requires removal
of each migrated object's legacy numerical/resource implementation and temporary
compatibility dependencies while retaining its Python-facing adapter. The typed
message helpers and each object family require review before marking this
remaining OSC sequence complete.

### oscmodule.c implementation and review boundaries

Status: **reviewed and accepted (2026-12-06)** for steps 1–4 and the typed
message helpers. The accepted scalar OscReceiver/OscReceive migration remains
accepted; the listener in its separate engine source remains planned.

Each new concrete processor has its own header/source pair. `osc_value.h` exposes
borrowed typed descriptors; `osc_message.h/c` owns a prepared liblo message.
Transport handles and liblo headers remain private. All new networking sources
belong only to the optional OSC libraries and Python source selection. Public
headers document ownership, initialization, errors and callback lifetimes.

`osc_send` preserves increment-before-test block timing, the first input sample,
OSC `f` conversion in both precisions, and counter history across stop/play.
The Python setter retains legacy clamping below one. Native connections reject
incompatible input frames/rates. The facade retains InputFader and expansion.
`osc_list_receiver` owns fixed-size per-path vectors, validates complete updates
before commit, accepts at least `num` arguments with strict precision-specific
`f`/`d` tags, and ignores extra arguments. `osc_list_receive` owns one audio view
per component, preserves the original smoothing recurrence and arithmetic, and
reads deleted paths as zero. Pure audio view processing does not allocate.

`osc_data_send` retains LIFO processing, mutable Python payload lists until the
scheduled send, pending messages across stop/play, and facade address routing.
Its native queue owns host tokens through explicit retain/release callbacks;
the Python GC traverses these tokens without a parallel pending queue. Preparation
copies a stable payload before constructing an owned message. Native callers may
instead enqueue copied typed values. Failed preparation discards that entry and
leaves remaining entries pending; transport failure drains pending sends as
before. Networking and message preparation may allocate. Recursion is rejected,
and destruction requested from a preparation callback waits until unwinding.

`osc_data_receive` preserves `lo_pattern_match(path, pattern)`, one callback even
for overlapping patterns, packet order and path-first callback arguments. The
adapter refreshes the shared Python pattern list before each message, preserving
in-place edits, including edits from the preceding callback in the same block.
Native path/string/blob data is borrowed during the callback; Python receives
owned values that remain valid afterward. Callbacks run on the scheduled polling
thread; the existing server boundary supplies the GIL. Callback exceptions are
printed/cleared, recursive rendering is rejected, and socket destruction during
callbacks is deferred. No worker thread is introduced. New legacy base objects
remain inactive until `play()`; the public facades activate them.

Intentional safety/correctness changes are separate from valid-input parity:
full-width signed 64-bit conversions are portable; blob bytes and four MIDI bytes
are validated and copied; characters are restricted to ASCII. Flag/nil payload
placeholders remain accepted. Invalid lengths, ports, paths, numeric bounds and
component/configuration mismatches fail before committing state. Negative socket
receive results terminate polling. Callback ownership no longer double-decrements
Python values. Legacy list receiver initialization reused stolen references;
new native vectors own initialized zero values rather than reproducing dangling
Python references. `OscDataReceive.addAddress`/`delAddress` now mutate their shared
Python list once, fixing duplicate additions and the second removal that could
raise after an otherwise valid deletion.

The preceding waveform migration reused `osc.h`, which is also the accepted OSC
compatibility umbrella. Its concrete oscillator now lives in `table_osc.h/c`,
retaining all `asig_osc` symbols. `osc.h` again includes the waveform API plus
feature-gated networking APIs. Core `asig.h` includes `table_osc.h`; core builds
and consumers require no liblo dependency.

Validation uses frozen original-binding float/double sender/callback fixtures,
independent packet encoders and decoders, and analytical list smoothing checks.
The unsafe legacy list initialization is not a parity oracle. Native checks cover
allocation-failure rollback, exact counters/tags, all arithmetic modes and typed
payloads, strict list tags, callback pattern edits, reentrancy and deferred
teardown. Python checks cover facade expansion, deferred mutation, shared-list
edits, malformed packets, callback exceptions, cyclic GC and detached streams.
Local Linux validation (2026-12-06): 69 OSC Python tests pass with the debug
allocator; the full DSP regression selection passes 1,694 tests with 6 skips.
ASan/UBSan native suites pass 60 tests per precision with OSC enabled and 48 per
precision with OSC disabled. Installed C++ consumers exercise the waveform
umbrella and new networking APIs with static/shared libraries in both precisions.
Explicit-OFF and simulated missing-liblo Python builds exclude the actual OSC
base types and render core audio in both precisions. CMake missing-liblo core
builds and discovery without pkg-config succeed. New sources compile as strict
C99 with warnings treated as errors in both precisions; Doxygen reports no new
OSC header warnings, and whitespace checks pass. Linux/macOS/Windows OSC ON/OFF
precision jobs are configured; macOS/Windows runtime checks were not executed
locally.

## Soundfile backends and SfPlayer validation slice

Status: **implemented; awaiting review (2026-12-01)**. Soundfile-dependent objects
are fundamental and stay available in every asig configuration. The optional
part is the libsndfile backend and its additional formats, not SfPlayer, SndTable,
CvlVerb or the other file readers/writers. The shared read/write layer and SfPlayer
are implemented; review this slice before planning another soundfile processor implementation.
SndTable storage, decoding, channel selection and splice algorithms are now separately
implemented in the remaining-table slice below; its review remains independent of
this file-backend slice. Adapting file access alone does not constitute a DSP migration.

### Implemented slice and review notes

- The facade, built-in WAV reader/writer, private libsndfile adapter, always-installed
  SOUNDFILE component and native multichannel SfPlayer are implemented. The core
  still has no soundfile-library dependency. CMake and setuptools select the same
  backend policy; Python exposes the effective result as `withSndfile()`.
- This initial slice routed extension file users through a temporary prefixed
  `soundfile_bridge`; the subsequent retirement slice converts the final callers
  to the native facade and deletes that adapter. EOF tails, cue import and
  compression controls retain explicit native handling. Read/write/finalization failures reach
  Python file helpers and recording APIs. Failed opens and repeated cleanup do
  not leave recording handles or registered player streams behind.
- SfPlayer uses a fixed 256-frame interleaved cache, stable planar channel
  descriptors, generic arithmetic views and an independently borrowed completion
  descriptor. File changes are prepared before commit and must preserve channel
  count. Mixed-path lists derive channel counts from each actual path.
- Legacy capture comparisons preserve sample-precision controls, block-rate audio
  speed, interpolation and defined completion timing, including index-zero pulses
  and reverse startup suppression. Zero-speed blocks clear stale completion.
  Invalid/nonfinite controls, large steps, tiny files and formerly unsafe reverse
  edge reads have explicit safe behavior; no speed-dependent stack allocation remains.
- WAV counterparts of the bundled `transparent.aif` and `accord.aif` assets support
  fallback regression fixtures without removing classes. Unsupported fallback
  formats fail explicitly; existing destination files survive unsupported writes.
- Local Linux validation passes all 18 native tests/examples in float/double for
  both backends under ASan/UBSan, plus installed static/shared core and SOUNDFILE
  consumers. Missing/unlinkable libsndfile simulation passes both precisions.
  Both complete Python extension configurations pass 302 regression tests each,
  including frozen SfPlayer audio/timing, migrated families and legacy WAV users.
  Parser tests include 2,000 mutations, odd chunks, data-before-format, sparse
  offsets beyond 2 GiB, and 128 cue points. Strict C99 warning checks pass.
- CI now covers requested libsndfile ON/OFF on Linux/macOS/Windows, both sample
  precisions, simulated missing dependencies, and installed component consumers.
  Windows/macOS execution remains a CI check; local results above are Linux.

Review the backend contracts, build policy, bridge scope and SfPlayer behavior
before accepting this slice. SndTable is now separately extracted in the remaining-table
slice below; server-recording DSP remains independent of file integration.
Record is now separately extracted in the recording/playback slice;
its native chunk packing remains independent of the soundfile service. CvlVerb DSP is now separately extracted in the remaining FFT slice,
with file decoding and channel selection retained in its Python adapter.

### Configuration and always-available file support

- Add `ASIG_WITH_SNDFILE`, default ON. ON discovers libsndfile development files
  and uses it when available. If discovery fails, warn that the built-in WAV-only
  backend is selected and continue successfully. OFF explicitly selects the WAV
  backend without a missing-dependency warning. Keep the requested cache option
  separate from detected `ASIG_HAS_SNDFILE`; print the selected backend and format
  capability in the configure summary and generated installed configuration.
- Provide `cmake/FindSndFile.cmake` with package-config/pkg-config discovery and
  header/library fallback, nonstandard-prefix overrides and imported dependency
  targets. Handle private dependencies for static libsndfile installations. No
  automatic downloading, and no source/class exclusion for soundfile objects.
- Always build/install `asig_soundfile_static` and `asig_soundfile_shared`, linked
  to the matching core target. These companion targets contain the shared file
  API and SfPlayer; they use either libsndfile or the built-in backend. Keep pure
  DSP core targets independent of file libraries. An installed SOUNDFILE component
  is always available, with backend-specific dependency discovery/linkage only
  when that build selected libsndfile. WAV-only consumers need no external file
  library. Unlike OSC, neither target nor public processor headers disappear.
- Keep libsndfile types/constants private to its adapter. Public headers and
  exported sample/frame types compile without `sndfile.h`. A capability query
  reports the active backend and supported container/encoding combinations;
  `ASIG_HAS_SNDFILE == 0` means reduced formats, not absent soundfile support.
- When libsndfile is selected, delegate format discovery, validation, decoding
  and encoding to the linked library. Do not add a short container whitelist that
  restricts its supported formats/subtypes; account for codecs enabled in that
  particular libsndfile build. Explicit raw-file parameters may be supplied where
  required. A failed libsndfile open reports its error rather than silently trying
  a different decoder or treating a corrupt file as raw PCM.

### Shared native files and contracts

| Header/source pair | Responsibility |
|---|---|
| `soundfile.h/c` | Always-available `asig_soundfile` facade: backend selection, owned handle/path, metadata and capability queries, frame-based read/write, seeking, errors and close/finalization |
| `wav_file.h/c` | Built-in WAV file object and chunk parser/writer, with portable byte conversion, seek state, metadata and header finalization |
| `sndfile_file.h/c` | Optional private backend object forwarding to libsndfile, including all supported format/encoding combinations and metadata translation |
| `sf_player.h/c` | Concrete scheduled multichannel disk player: file ownership, speed/offset/loop state, interpolation, bounded streaming workspace, raw audio outputs and completion descriptor |
| Existing `output.h/c` | Reusable per-channel scheduled copy/arithmetic views for the Python SfPlay adapters; no duplicate concrete DSP object when this behavior is sufficient |

Keep one concrete object per pair and backend dispatch private/cached after open.
Use interleaved, frame-based file I/O and explicit channel counts at the shared
boundary; the player's raw audio blocks are planar. Distinguish file frames,
individual sample items and byte counts. Use checked 64-bit file/frame positions
and signed seek offsets, `size_t` for memory capacities, and validated `int` audio
block lengths. Validate every frame*channel*sample-size and byte-offset product
before allocation, conversion or seek. No dependence on Windows `long` being
64-bit; use appropriate large-file seek/tell APIs with checked conversions.

Document normalized PCM conversion, floating sample handling, endianness,
interleaving, actual frames read/written, EOF versus short/truncated reads and
I/O errors. Unread portions of a player's requested block must be initialized.
Define clipping/rounding and nonfinite-to-integer write behavior explicitly,
compare valid-domain conversion with libsndfile, and separate deliberate boundary
corrections from compatibility captures. Float WAV data is not automatically
clamped merely because normalized PCM uses a different range.

Open/configure resources and prepare owned buffers before commit. Close/finalize
must report flush, short-write and header-update failures; destruction remains
safe for zero/failed initialization and repeated cleanup. Distinguish unsupported
container/encoding, malformed input, invalid arguments, allocation failure and
I/O failure in status/error reporting. Own path storage, define the public path
encoding contract, and support Unicode paths on Windows through wide-path APIs.
Hosts serialize file edits/closing and rendering; opening a replacement must not
invalidate the current resource on failure.

### Built-in WAV reader and writer baseline

The fallback is handwritten C with no external codec dependency. The initial
supported set is uncompressed little-endian RIFF/WAVE: unsigned PCM 8-bit, signed
PCM 16/24/32-bit, and IEEE float 32/64-bit, with mono and multichannel data. Read
WAVE_FORMAT_EXTENSIBLE PCM/float variants with validated subtype GUID, valid-bit
count and channel-mask metadata; preserve stored channel order. Write appropriate
standard/extensible format headers and required float metadata. WAV-only means
these supported WAV encodings, not every codec that can be placed in a WAV
container. Compressed WAV, RF64/W64, big-endian RIFX and non-WAV containers are
outside the initial fallback and return explicit unsupported errors. libsndfile
builds retain their library-supported variants.

Parse RIFF chunks instead of assuming a 44-byte header. Locate/validate `fmt `
and `data`, skip unknown chunks with checked lengths and odd-byte padding, and
handle metadata before/after audio and noncanonical chunk placement. Check format
fields, block alignment, sample rate, channels, byte rate, valid bits, declared
chunk/file bounds, partial frames and truncated payloads. Use explicit byte
assembly/`memcpy`, not unaligned pointer casts or native packed-struct reads.
Define handling of duplicate/ambiguous chunks and never read outside a validated
data region. Empty files may be valid metadata inputs but must be handled safely
by a player with no playable frames.

Implement bounded streaming reads, frame-accurate seeking and portable PCM/float
conversion, including 24-bit sign extension without undefined shifts. Writing
must encode interleaved frames, account for pad bytes, update RIFF/data sizes and
float frame metadata on finalization, and reject classic RIFF size overflow
before corrupting/truncating size fields. Do not silently label WAV data as a
requested AIFF/FLAC/other format. Unsupported write requests fail clearly and
validate before creating/truncating a destination. Initially require seekable
files for finalized output; pipes/streaming formats need a separate contract.

Preserve WAV `cue ` frame offsets through the shared metadata interface so legacy
marker players remain usable with marked WAV files through the compatibility
bridge. Validate counts, positions and allocation sizes; importing cue metadata
does not migrate marker-player algorithms or promise support for every metadata
chunk. Audit other metadata commands used by existing callers. Compression-only
controls have explicit capability behavior in WAV mode and must not make ordinary
WAV recording fail. Reuse the shared writer in `examples/render_chain.c` after
validation rather than retaining its minimal, separate header writer as the
production file implementation.

### Python integration and transitional callers

SfPlayer's facade calls `sndinfo` before creating its native producer; converting
only `sfplayermodule.c` cannot make a Python build independent of libsndfile.
Audit all direct includes, file handles, metadata structures, SF_READ/SF_WRITE
macros, format mappings and file API calls in `pyomodule.c`, `pyomodule.h`, `servermodule.c`,
`servermodule.h`, `tablemodule.c`, `recordmodule.c`, `fftmodule.c`, `hrtfmodule.c`
and the remaining players. Remove the unconditional setuptools sndfile linkage
and its Windows/macOS dependency assumptions only when those paths are bridged.

Route `sndinfo`, save/write helpers, server recording and existing file users
through the same always-available native facade. Introduce an explicitly temporary,
extension-only adapter for the subset still needed by legacy objects, with
prefixed compatibility types/functions and metadata/format translations. Avoid
exporting a counterfeit libsndfile API or defining `sf_*` symbols that collide
with the real library. Convert legacy item-count operations to frame operations
deliberately. Keep libsndfile includes restricted to the private backend, and keep
Python allocation, object conversion and exceptions in binding code. Preserve
existing metadata tuple meanings and defined format/subtype naming.

All fundamental Python classes stay registered in both backend configurations;
non-WAV requests in fallback mode report the unsupported format rather than an
unavailable-object error. Probe backend capability at build time, expose the
result to Python, and retain WAV read/write support even in `--minimal` builds.
Supply WAV counterparts for bundled fixtures/default assets needed by fallback
examples or default resource loading; user-supplied non-WAV files still report
unsupported format. Bridge coverage must allow both complete float/double
extensions to build without libsndfile, while unrelated processor algorithms
remain unported. Remove each temporary bridge path as its final caller adopts
the native API; exclude it from the standalone installed public API.

### SfPlayer producer, channel views and timing

Use a separate native/Python producer and SfPlay channel adapters, preserving
`_base_players`, input-major then file-channel expansion, routing/arithmetic and
per-channel completion views. Reuse `asig_multi_output` for stable raw channel
descriptors and `asig_output` for independently scheduled arithmetic views where
applicable. Decode once per producer block, not once per channel. Expose a stable
borrowed raw completion descriptor unaffected by audio arithmetic. Multiple
readers copy pulses without rerunning or consuming the producer; retain producers
until views disconnect and detach Python wrappers safely before destruction.

Preserve scalar speed narrowing, source-rate/processing-rate scaling and double
playback position with sample-precision increments/conversion points. Audio speed
currently samples only the first input sample of each block: retain that control
rate instead of introducing per-sample speed modulation. Characterize forward,
reverse, zero speed, direction changes, offsets, rate conversion, all four
interpolation modes and mode-zero normalization. Preserve play/out resetting to
the configured start offset, stop/play behavior, loop endpoints, reverse startup
suppression and existing block scheduling.

Capture completion conventions before changing code: current forward/end and
reverse boundary detection writes a pulse at index zero of the produced block,
with reverse startup suppression; it is not a new sample-exact EOF convention.
Preserve defined timing and duplicate Python trigger-view expansion across file
channels. Zero-speed processing must clear completion pulses instead of replaying
stale ones; validate this safety correction separately, along with explicit stop,
delayed stop and duration-expiry clearing of raw outputs. Test boundary crossings
inside and exactly at block ends, retrigger/play calls and multiple loop crossings.

Replace speed-dependent VLAs and unchecked stack scratch with prepared bounded
owned streaming/cache buffers and interpolation halos. Preserve streaming rather
than implicitly loading the entire file. Read/cache needed windows using checked
positions, handling partial reads, zero padding, loop wrapping and reverse edges
without exposing uninitialized samples. Large steps or tiny loops may cross many
boundaries; valid repeated traversal must stay bounded in memory and fully fill
the output. Keep defined legacy samples unchanged; isolate legacy reverse-read/
wrap/short-read defects and interpolation-bound violations as analytical fixes.
Defined numerical inconsistencies require a separate reviewed decision before
changing their output. Reject nonfinite scalar speeds and offsets; retain the
legacy reset-to-zero policy for finite out-of-range offsets. Define a nonfinite/overflowing
audio-speed block to emit zeros, hold playback position and clear completion,
then recover when control becomes usable. Validate before integer index casts.

Disk seeks/reads can block and the backend may allocate internally. Do not claim
hard real-time safety for disk streaming. Prepare all asig-owned workspace outside
processing and avoid allocation growth driven by arbitrary audio speed; pure
channel copy/arithmetic views remain allocation-free. On I/O failure, report
status and clear unusable audio/trigger data without manufacturing completion or
silently replaying a stale block. Opening, replacement and destruction are
serialized with processing.

`setPath`/native replacement prepares and validates the new file and storage
before closing the old file or releasing Python references. Enforce the existing
same-channel-count requirement in native code, retain descriptor addresses and
reset start/position as the current replacement contract specifies. Preserve the
old file and state on failure. Resolve metadata for each actual wrapped path;
the facade currently consults `path[0]` for every producer, which must not cause
wrong channel views for mixed-channel path lists. Characterize safe cases first
and test this correction independently. Offset edits retain their existing effect
on later play/loop behavior rather than forcing an unreviewed immediate seek.

### Implementation sequence, validation and review boundary

1. Inventory all file/metadata dependencies and capture current libsndfile-backed
   float/double SfPlayer audio, channel order, triggers, setters and scheduling
   before changing numerical or bridge code. Generate small deterministic WAV
   fixtures independently, plus non-WAV fixtures for the extended backend.
2. Implement/test the facade and complete built-in WAV read/write baseline. Add
   optional libsndfile discovery/adapter and always-available targets, headers,
   capability/error reporting, package exports and Doxygen. Test forced WAV mode
   even on a machine with libsndfile installed; do not limit testing to discovery.
3. Route Python metadata/file helpers and legacy direct callers through the
   temporary extension bridge, then prove complete extensions build/import and
   fundamental WAV-based objects work without libsndfile. Verify this is file
   integration only, not additional processor algorithm ports.
4. Port SfPlayer producer, reuse channel/completion views and preserve its facade.
   Validate transactional replacement, stable descriptors, source/file/GC lifetime,
   preparation failures and bounded streaming behavior before broader integration.
5. Demonstrate native WAV write → metadata/read/seek → multichannel SfPlayer →
   audio/channel views, including completion consumers and an idle tail. Add an
   extended-format read/write/play case when libsndfile is enabled.
6. Run both sample precisions with libsndfile present, forced OFF and simulated
   missing development files. Add Linux/macOS/Windows CI and installed static/
   shared consumer checks, with and without libsndfile discovery on consumers.
   Stop for review and fine-tuning before porting another soundfile object family.

Use independent binary fixtures and analytical expectations so writer/reader
round trips cannot hide paired errors. Compare fallback and libsndfile decoding
of every shared PCM/float WAV encoding, interleaving, extreme sample values,
quantization and seek positions. Cross-read output with independent tools and
libsndfile where available; verify headers, pad bytes, metadata and finalized
lengths. Add malformed/truncated chunks, unsupported codecs/containers, overflow,
large/sparse file offsets, Unicode paths, read-only/unwritable files, short I/O,
failed finalization and allocation-failure tests. Fuzz the built-in parser under
ASan/UBSan. No libsndfile symbol/header/link dependency may remain in a WAV-only
standalone or complete Python build.

SfPlayer tests include mono/stereo/multichannel and mixed path lists, file rates
above/below server rate, block sizes, scalar/audio-first-sample speed, negative/
zero/fractional/large speeds, tiny and empty files, offsets, modes 0–4, repeated
loops, completion consumers, stop/delay/duration, file replacement and unsupported
file rollback. Replay accepted migrated-family tests in both backend modes using
WAV fixtures rather than skipping fundamental objects. Mark only the shared
backend/bridge and SfPlayer slice implemented after code and validation are
complete; acceptance and later soundfile-family plans follow review.

Design references: [libsndfile API and format/frame operations](https://libsndfile.github.io/libsndfile/api.html)
and [Microsoft RIFF chunk layout and padding](https://learn.microsoft.com/en-us/windows/win32/xaudio2/resource-interchange-file-format--riff-).

## Analysis module batch

The `analysismodule.c` batch is **implemented; awaiting review**. Follower,
Follower2, ZCross, Yin, Centroid, AttackDetector, PeakAmp and RMS each have a
separate native header/source pair. Scope remains in pyo and is
excluded from the algorithm migration backlog because it serves the UI.

Each native processor owns its `asig_object` output, arithmetic, scheduling and
configuration snapshot. Inputs and audio-rate controls are borrowed; C hosts
keep their providers alive. Python adapters retain those providers and stream
wrappers, validate connections, expose native arithmetic/control properties,
and unregister and detach output wrappers before destroying native state.
Use the shared `asig_object` API through `.base` for arithmetic and scheduling.

Scope's capture, display and Python callbacks remain entirely in
`analysismodule.c`; there is no standalone native Scope processor. Its binding
embeds the common `asig_object` for configuration, zero-valued output storage
and stream scheduling, uses checked input ownership and the common stream bridge,
and detaches/unregisters before releasing sources or callbacks. It no longer
uses `pyo_audio_HEAD`, legacy object initialization/GC/deallocation or PLAY/STOP
macros. Those compatibility definitions remain available for other unported
modules. Headless float/double fixtures preserve display coordinates, callback
boundaries, polling, resizing and stop/delay/duration behavior.

Scope preparation now checks allocation and input failures, initializes capture
storage before the first display, bounds window sizing without unchecked integer
conversion or iteration, and rejects nonpositive/nonfinite lengths. Positive
windows shorter than a block use one full block, and capture capacity is at least
a block even for blocks longer than one second. Gain/dimension conversion errors
and invalid callbacks report exceptions without replacing the existing state.

The port preserves scalar narrowing, sample-precision math, control-mode
selection, cached envelope/filter state and block latency. ZCross, PeakAmp and
RMS output the previous block's measurement; PeakAmp/RMS `getValue` reports the
new raw measurement before arithmetic. Yin retains its process-call accumulator
reset and existing period interpolation. Centroid retains the shared inner/outer
loop-index behavior, including skipped/retained output samples at FFT boundaries;
correcting that behavior requires a separate numerical change.

Native validation rejects invalid configuration, short/aliased inputs, impossible
window/storage dimensions, and nonfinite Yin/AttackDetector scalar controls.
AttackDetector additionally rejects unrepresentable release intervals and
saturates its elapsed counter to avoid signed overflow. These checks concern
previously invalid or undefined inputs; finite, defined legacy outputs are
compared against frozen references. Finite negative/zero follower controls and
legacy AttackDetector threshold/time clamping retain their existing semantics.

Four independent native suites (`analysis_meters`, `followers`, `pitch_spectral`,
`attack_detector`) cover numerical results, all control modes, live changes,
arithmetic, dimensions, allocation failures and source/scheduling lifetimes.
Frozen Python float/double fixtures were captured before extraction, including
small non-power-of-two blocks, FFT/window boundaries, setters, stop/restart and
raw meter values. Adapter tests also cover failed construction, source cycles,
stream detachment and native-backed properties. Sanitizer runs disable only leak
sanitizer where the local environment disallows its process inspection; custom
allocator tests independently assert that all owned allocations are released.

## Arithmetic module batch

The `arithmeticmodule.c` batch is **implemented; awaiting review**. All 17
objects have independent native header/source pairs: `math_sin`, `math_cos`,
`math_tan`, `math_abs`, `math_sqrt`, `math_log`, `math_log10`, `math_log2`,
`math_pow`, `math_atan2`, `math_floor`, `math_ceil`, `math_round`, `math_tanh`,
`math_exp`, `math_div` and `math_sub`. Their public names use `asig_math_` to
distinguish sample transformations from oscillators and the shared output
arithmetic kernels in `arithmetic.h/c`.

Each processor owns an `asig_object` base and borrows its input/control streams.
Unary processors take one audio input. Binary processors retain scalar defaults
and cache one of four kernels selected by the scalar/audio modes of their two
operands. Scalars stay double precision in native state and narrow to sample
precision at the original processing points. Pow defaults to base 10/exponent 1;
Atan2, Div and Sub default to 1/1. Atan2 retains the Python b/a argument order.
Shared base operations provide output arithmetic, routing and scheduling.

Preserved numerical rules include negative Sqrt input yielding zero,
nonpositive Log/Log10/Log2 input yielding zero, the branch-based Abs operation,
and precision-selected libm functions, including halfway-away-from-zero Round.
Div replaces denominators strictly between -1e-10 and 1e-10 with positive 1e-10;
this remains distinct from the shared output arithmetic division threshold.
Other domain, nonfinite and overflow results follow the original selected
C math functions. No additional clamping, domain repair or finite-only scalar
restriction is introduced.

Python adapters contain references and concrete native state, without legacy
`pyo_audio_HEAD`, boxed scalar parameters, copied modes, dispatch or dimensions.
Unary `input` and binary operand properties now update checked native connections
and commit source/Stream references only after success. Shared parameter assignment
also discards provisional references when a binding setter raises an exception.
Invalid, short or directly aliased inputs leave previous state intact. Sources
remain retained until replaced or disconnected; clear unregisters and detaches
streams before native destruction and cyclic-source release.

Independent `math_unary` and `math_binary` C suites cover every processor,
all operand/control modes, live transitions, nine output arithmetic modes,
allocation failures, configuration limits, source replacement, resampling,
scheduling and destruction order. Frozen reference kernels preserve pre-extraction
algorithms and conversion points. Python fixtures were captured before rebuilding
and exercise 133 active cases per precision, including every unary arithmetic
mode, every binary operand mode, live scalar/audio changes and boundary inputs.
Adapter regressions cover native-backed properties, transactional failure,
source/arithmetic cycles, surviving stream wrappers, scheduling, routing and
resampling configurations. This batch does not add a generic math processor or
combine concrete objects into one native module.

## Band splitting module batch

The `bandsplitmodule.c` batch is **implemented; awaiting review**. Independent
`band_splitter.h/c`, `four_band.h/c` and `multi_band.h/c` producers own their
filter state, configuration, prepared workspace and one `asig_multi_output`
base. Every band has a stable raw stream descriptor. BandSplit, FourBand and
MultiBand Python channel objects reuse `asig_output`, with separate scheduling,
routing and arithmetic; copying a band does not advance the producer. Python
views retain the producer, which retains its input and control providers.
Register producers before their readers. Destroy/disconnect readers before
native producers. Producer stop preserves the last raw band blocks, matching
legacy active-reader behavior; stopping a view clears only that view's output.

BandSplitter retains geometric center-frequency spacing, sample-precision
coefficients, first-input-sample history priming and scalar/audio loop order.
FourBand and MultiBand retain double coefficients and histories, with the
original sample-precision narrowing between splitting/phase-alignment stages.
FourBand reads each audio frequency control at sample zero of the block,
retains double scalar frequency controls, and does not introduce crossover
sorting or clamping. Prepared scratch replaces processing-time stack VLAs.
MultiBand retains integer band-count clamping to [2, 16], its default cubic
frequency spacing, and caller-supplied frequency order. Its Python frequency
setter still ignores non-list arguments and lists with the wrong length.
Correct-length lists convert completely before native coefficient preparation;
conversion/preparation failures leave all crossovers unchanged.

The BandSplitter audit found a pre-existing uninitialized-coefficient path:
its constructor skipped coefficient calculation whenever Q was explicitly
passed, while `setQ` only changed metadata/mode. The port always prepares Q=1
coefficients before selecting the requested control mode. This safety correction
makes explicit scalar-Q construction deterministic. It does not change the
defined scalar setter behavior: scalar Q edits retain prepared coefficients;
audio-to-scalar switches retain coefficients from the last processed audio sample.
A functional scalar-Q coefficient update needs a separate numerical change.
The low-level Python constructor also supplies the facade's 20/20000 Hz endpoint
defaults instead of relying on zero-initialized endpoints. Invalid preparation
and connection arguments report exceptions before registration or reference
replacement. Native contracts document singular/nonfinite control policies.

Python producers and channel views no longer use `pyo_audio_HEAD`, legacy
initialization/GC, boxed scalar controls, copied mode arrays or numerical
processing macros. Their clear paths unregister/detach streams before freeing
native state or releasing cyclic sources. Channel constructors validate producer
type, server and band index, and snapshot the producer's dimensions even when
created after a resampling block ends.

Independent native suites cover each producer, scalar/audio controls, live
changes, filter history, multiple readers, all output arithmetic modes,
allocation failures, stable descriptors, configuration limits and lifetimes.
Pre-extraction Python float/double fixtures cover every FourBand control mode,
multiple band counts, initialized scalar/audio Q, all raw band outputs, arithmetic,
frequency edits, stop/restart and retained raw blocks. Additional adapter tests
cover checked input replacement, malformed constructors and frequency lists,
source cycles, producer/view lifetime, detached streams and resampling snapshots.

## Dynamics module batch

The `compressmodule.c` batch is **implemented; awaiting review**. Compress,
Gate, Balance and Expand each have their own `compress.h/c`, `gate.h/c`,
`balance.h/c` and `expand.h/c` native pairs. Each owns an `asig_object` base;
Compress, Gate and Expand additionally own their prepared 25 ms lookahead
rings. Inputs and controls are borrowed by C processors and retained with their
stream wrappers by Python adapters. Balance retains both its signal and
reference source. Python clear unregisters and detaches before releasing native
state or cyclic providers. No legacy `pyo_audio_HEAD`, boxed scalar controls,
mode arrays, mirrored configuration or numerical processing macros remain in
this module's adapters.

Compress and Expand read audio controls at sample zero once per block, retaining
original sample-precision conversions and scalar double storage. Gate preserves
its eight per-sample control kernels, squared-level threshold behavior and
cached ramp coefficients. Nonpositive times retain their original fallbacks:
Compress/Expand use 0.001 s; Gate uses 0.0001 s except for its all-audio-control
kernel, which uses 0.001 s. Balance preserves its rectified followers, minimum
0.1 Hz cutoff and 0.001 signal-follower floor, with per-sample frequency controls.
Compression/expansion equations, knee behavior, threshold clamp order, gain-only
output, IEEE nonfinite arithmetic, and all nine output arithmetic modes remain
unchanged.

Lookahead processing still reads before writing: a configured zero-sample delay
retains a full-ring cycle of latency. The migration does not change this timing.
The native setter narrows milliseconds to sample precision before checking its
[0, 25] range and truncating the sample offset. Fractional offsets are checked
against the valid truncated index, preserving 25 ms at rates such as 22050 Hz.
Negative/nonfinite/unrepresentable lookahead and configurations producing an
empty ring are rejected before unsafe casts or reads. Invalid knee values also
return status without changing state. Python reports these rejected lookahead
and knee requests with ValueError, replacing legacy warnings or unsafe indexing.
Non-number lookahead/knee method arguments retain their existing ignored behavior.

The independent `dynamics` C suite compares all four processors against frozen
original kernels, exercising every control mode, live coefficient/parameter
changes, audio/gain output, lookahead/ring wrap, all arithmetic modes, allocation
failures, source validation, scheduling and resampling snapshots. Pre-extraction
float/double Python fixtures cover 150 active cases and complete sample blocks;
adapter tests cover source/reference ownership, cycles, surviving stream wrappers,
checked property updates, invalid preparation, scheduling, routing and facade
interoperability with migrated and legacy consumers. Native tests keep assertions
active in release builds; processing uses prepared storage and allocates no memory.

## Envelope module batch

The `fadermodule.c` batch is **implemented; awaiting review**. Fader, Adsr,
Linseg and Expseg each have a separate native pair. Native state owns envelope
clocks, sample/double precision state, point snapshots, dispatch, arithmetic and
scheduling. Fader and Adsr own raw completion buffers and stable nonscheduled
stream descriptors. Python completion views retain the producer without a
producer-to-view cycle; clear unregisters and detaches before freeing state.

Fader/Adsr retain manual release versus automatic duration, retrigger offsets,
parameter narrowing and cached mode selection. Setting duration alone does not
refresh dispatch; play and arithmetic updates do. Their stop methods retain
legacy ignored wait arguments and immediate release/abort policy. Internal stop
preserves stream counters and the exact Adsr last-block completion behavior,
including a raw pulse retained after deactivation in an exact endpoint case.
Completion blocks remain independent of output arithmetic.

Linseg/Expseg preserve double point/time state, boundary advancement, loops,
pause eligibility, clear behavior and retained increment/curve state. Expseg
exponent/inverse changes latch only at restart or loop wrap. Point replacements
are copied transactionally in setters, then adopted at restart or loop boundary
without allocating or freeing during native processing. Python validates complete
nonempty lists of point tuples and converts before native commit. Explicit play
rereads a dirty retained list, including the first play. For loop adoption, the
prepared setList snapshot is authoritative: edits to the retained Python list
after setList require another setList call to change that pending snapshot.
Negative/decreasing/duplicate times retain defined original behavior; Expseg
rejects positive/NaN initial times that formerly reached an index before the
first target. Malformed lists and failed numeric conversions preserve prior state.

Independent frozen C references and pre-extraction float/double Python recordings
cover envelope samples, raw completion samples, stream activity, retriggering,
release, duration expiry, point/curve changes, pause, clear and all arithmetic
modes. Additional tests cover allocation failures, pending-update rollback,
no-allocation processing, owner/source cycles, effective resampling configuration,
scheduling and installed static/shared consumers.

## Direct convolution module batch

The `distomodule.c` batch is **implemented; awaiting review**. Disto, Clip,
Mirror, Wrap, Degrade, Min and Max each have their own native header/source pair.
Native state owns scalar controls, cached control-rate selection, output
arithmetic and scheduling. Disto retains its recursive filter history; Degrade
retains its held value and sample counter. Python adapters keep connected owners
alive and commit checked source/control updates before releasing prior references.

Original sample-narrowing points, comparison order, inverted/equal-bound behavior,
negative quantization asymmetry and live parameter transitions are preserved.
Mirror checks reflections that cannot converge, Wrap checks unrepresentable
integer wraps, and Degrade checks unsafe quantization/hold-count conversions.
Invalid-input behavior is documented in the public headers. Frozen original C
kernels and pre-extraction Python recordings exercise all control-rate modes in
both precisions; additional tests cover arithmetic, lifecycle and scheduling.

The `delaymodule.c` batch is **implemented; awaiting review**. Delay, SDelay,
Waveguide, AllpassWG, Delay1 and SmoothDelay each have their own native header
and source pair. Native objects own history, control selection, arithmetic and
scheduling; Python retains source lifetimes and delegates checked updates.
Original control-rate kernels, narrowing points, reset behavior, waveguide
feedback caches and SmoothDelay crossfade timing are retained. Constructors
snapshot effective server configuration and remain inactive until played.

Invalid ring dimensions and unrepresentable crossfade/index calculations now
fail before allocation or integer conversion. Delay/SDelay/SmoothDelay scalar NaN delay and Waveguide scalar NaN frequency
are rejected. AllpassWG checks computed indices during processing for both
scalar and audio controls, silencing invalid samples while preserving history.
Native audio-control fallbacks are documented in each header. Interpolated rings include endpoint
padding to make rounded boundary reads safe. These checks do not change defined
legacy numerical behavior. Frozen pre-extraction float/double Python recordings
and independent original C kernels cover all control-rate combinations and state
transitions; native tests also exercise allocation failure and lifecycle cleanup.

The `convolvemodule.c` batch is **implemented; awaiting review**. Convolve,
IRWinSinc, IRAverage, IRPulse and IRFM each have independent `convolve.h/c`,
`ir_win_sinc.h/c`, `ir_average.h/c`, `ir_pulse.h/c` and `ir_fm.h/c` pairs. Each
owns an `asig_object` base and a zero-initialized circular input history.
IR processors also own their impulse/design workspace. No numerical processing,
impulse design, boxed scalar controls or legacy object/mode/lifecycle macros
remain in the Python adapter module.

Convolve borrows a stable live `asig_table` descriptor and uses the smaller of
its table length and configured ring length on each block. Live table edits,
resizes and shorter replacement impulses remain visible without copying or
resetting history. The adapter retains an owner-backed TableStream, visits it
for GC and validates replacements before releasing previous ownership. Other
inputs and controls use checked references, native-backed properties and shared
stream detachment/scheduling, arithmetic and source lifetime utilities.

All five processors retain the original read-before-write ring order, including
its one-sample input delay. Positive odd orders round up to even and produce
order+1 taps. IRAverage retains its normalized Blackman coefficients. IRWinSinc
retains its original half-window lookup and lowpass/highpass/bandreject/bandpass
construction; a repeated interpolation guard endpoint avoids a rounded-endpoint
out-of-bounds read without changing defined window values. IRPulse retains all
four pulse shapes and normalization order. IRFM retains its FM/Hann construction
and absolute-sum normalization. IR audio controls use sample zero per block,
with retained double scalars narrowed at the original points; cached sample
values/type edits decide when to regenerate the impulse. History is not cleared
by control, type or table replacement, or stop/restart.

Sizes/orders and allocation products are checked before preparation. IRPulse
additionally validates the period/width calculations before float-to-int casts
or modulo: NaN scalar controls are rejected transactionally; positive/negative
infinities retain their original clamping. An audio control block unable to
produce positive representable integer periods emits raw zeros and holds
history/impulse/cache state until usable controls resume. Output arithmetic
still applies. Other floating-point singular/nonfinite results retain the
original equations, including normalization results. Out-of-range integer type
selectors retain their original branch/impulse-retention semantics.

The independent `convolution` native suite freezes original kernels and tests
all five objects, filter types, scalar/audio combinations, live transitions,
impulse/ring wrapping, table changes, all output arithmetic modes, allocation
failures, invalid connections, scheduling and resampling. Analytical tests verify
the one-sample delay and invalid-control recovery. Pre-extraction float/double
Python fixtures cover 45 active cases, with adapter regressions for ownership,
cycles, detached wrappers, table retention and transactional replacement,
configuration rejection, facade interoperability and scheduling snapshots.

## Filters: implemented, awaiting review

Status: **implemented; awaiting review (2026-12-04)**. All DSP and persistent
state from `src/objects/filtremodule.c` now live in independent native pairs.

| Header/source pairs | Processors |
|---|---|
| `biquad.h/c`, `biquadx.h/c`, `biquada.h/c`, `eq.h/c` | Biquad, Biquadx, six-audio-coefficient Biquada and EQ |
| `port.h/c`, `tone.h/c`, `atone.h/c`, `dc_block.h/c` | Slew smoothing, one-pole low/high pass and DC blocking |
| `allpass.h/c`, `allpass2.h/c`, `phaser.h/c` | Delay allpass, second-order allpass and cascaded Phaser |
| `vocoder.h/c` | Analysis/excitation filter bank with envelope followers |
| `svf.h/c`, `svf2.h/c` | Both state-variable filter implementations and SVF2 response ordering |
| `average.h/c` | Moving average with double accumulator and original startup behavior |
| `reson.h/c`, `resonx.h/c` | Resonant filters and cascades |
| `but_lp.h/c`, `but_hp.h/c`, `but_bp.h/c`, `but_br.h/c` | Four Butterworth responses |
| `complex_res.h/c`, `moog_lp.h/c` | Complex resonator and recursive ladder lowpass |

Each concrete object owns its `asig_object`, configuration snapshot, scalar
controls, cached processing/coefficient dispatch and history. Cascades, Vocoder,
Phaser, Allpass and Average also own checked contiguous workspace. Biquada borrows
six coefficient streams; Vocoder borrows both envelope and excitation inputs.
Hosts keep borrowed providers alive and serialize processing and updates.

The Python module now contains only argument parsing, retained source/Stream
references, checked setters/properties, arithmetic/scheduling adapters and type
metadata. Scalars and mode selection are exclusively native. Every source and
coefficient replacement commits the native connection before releasing the old
Python owners. Clear paths unregister and detach streams before freeing state
or releasing sources, including cycles and retained detached Stream wrappers.
All pairs are in the umbrella header, static/shared builds, install exports,
Doxygen and both extension precisions.

The port preserves the original equations, sample conversion points, clamp and
cache behavior, first-input initialization, cascade order, average startup and
read/write order, coefficient interpolation, stage-indexed Phaser lookup and
stop/restart history. Vocoder slope and SVF2 Q/shelf audio controls still read
sample zero per block; the remaining audio controls retain per-sample reads.
Control mode changes and integer response edits keep their original dispatch
and preparation timing. Stage and average-size replacement reset the original
history/initialization state and commit only after successful allocation.

Boundary corrections reject invalid/overflowing dimensions, unsupported integer
Biquad/EQ selectors, incompatible/detached audio streams and invalid SVF2 order
entries. Phaser accepts at most 512 stages, the bounds of its inherited lookup.
Allpass checks finite positive representable maximum delay and rejects scalar
NaN delay. Its ring includes a second guard endpoint so a rounded float position
at the ring length can retain the defined endpoint value without an out-of-bounds
interpolation read. Invalid audio delay indices emit raw zero and hold ring state
for that sample. Nonfinite SVF2 response positions use response zero and values
at/above ten avoid overflowing integer conversion. Phaser nonfinite lookup
positions also avoid integer conversion; the floating-point equations otherwise
retain their results. These checks preserve ordinary frozen outputs.

The Biquad/Biquadx/EQ, cascade, Phaser and Average facades validate all broadcast
integer values before constructing objects or changing live instances. Their
properties commit after native setters succeed. SVF2 order edits validate first
and retain a list snapshot. Allpass delay and SVF2 response-position facade edits
reject scalar NaN before updating any broadcast instance. No unrelated filter
algorithms were corrected.

Validation: `tests/test_filters.c` compares all 23 implementations against
separately stored original kernels in `tests/legacy_filter_*.h`, across every
control-rate combination, response types, 7/17-sample blocks, live transitions
and all nine output arithmetic modes. It also covers each allocation failure,
transactional resize, invalid connections, index boundaries, scheduling,
unregistration and both effective resampling directions. The Python
`filter_scenario.py` fixture captures 167 active cases per precision before
extraction, including live controls, response/stage/size/order edits and output
arithmetic. `test_filter_dsp.py` compares those float/double recordings and covers
source/coefficient ownership, GC cycles, detached wrappers, read-only identities,
configuration rollback, facade updates and resampling snapshots.

## Freeverb: implemented, awaiting review

Status: **implemented; awaiting review (2026-12-04)**. `freeverb.h/c` owns the
complete eight-comb/four-allpass network, delay tuning/storage, damping memories,
scalar controls, cached eight-way processing dispatch, reset, scheduling and
output arithmetic. The Python adapter owns only checked source/Stream references
and normal binding identities. The pair is in the umbrella API, static/shared
builds, install exports, Doxygen and both Python extension precisions.

All eight scalar/audio combinations preserve the original sample conversion,
clipping, feedback and damping coefficients, comb summation order, allpass update
order, fixed wet gain and square-root wet/dry mixing. Native scalars retain
original double values until each kernel's sample conversion point. Audio
controls remain sampled per frame. Finite/infinite controls clip to the unit
interval; NaN values retain floating-point propagation. The block workspace is
preallocated alongside the checked delay storage, replacing variable-length
stack arrays without changing numerical processing. No allocation or Python
parameter lookup occurs while rendering.

Construction preserves the observed fixed tuning: the original random offset
was stored in an integer after dividing a 10–30 sample quantity by 44100, so it
was always zero. The binding still invokes `Server_generateSeed(FREEVERB_ID)`
and consumes exactly one `pyorand` word after controls and registration succeed,
preserving the shared per-module RNG sequence and per-object counter order.
The native processor has no random dependency. No generator or seeding policy
was replaced, and the unused rate factor calculated before binding initialization
has been removed. Deliberate randomized tuning would require a separately
characterized algorithm change; it is not introduced by extraction.

Native initialization snapshots effective server dimensions and validates every
rounded delay length, intermediate integer/sample conversion and allocation
product. Too-small rates producing zero-length rings and unrepresentable tunings
fail before allocation. Initialization failures are safe to destroy; allocator
callbacks embedded in the object are copied before clearing storage. A single
zeroed allocation owns all rings and block scratch. Source/control replacement
commits native connections before releasing previous Python owners; incompatible
or detached streams leave existing state intact. Clear paths unregister/detach
before releasing storage and cyclic source references.

Reset clears ring positions, comb filter memories and the entire delay workspace.
It preserves controls, connections, cached dispatch, the current output block,
arithmetic, scheduling and RNG state. Stop/play preserves the reverb tail.
The high-level Python `bal` argument still maps to base/native `mix`, with the
existing constructor keywords, methods, broadcasting and arithmetic facade.

`tests/test_freeverb.c` compares separately stored original kernels in
`tests/legacy_freeverb.h` across all eight control rates, all nine output
arithmetic modes, live source modes, clipping, resets, multiple ring wraps,
1/7/64/97-sample blocks and rates from 100 through 192000 Hz. It adds analytical
impulse latency/gain, dry/wet mixing and reset checks, every allocation failure,
invalid connections/dimensions, allocator aliasing, zeroed/repeated cleanup,
scheduling, server destruction, instance isolation and both resampling snapshots.
`freeverb_scenario.py` records the pre-extraction float/double network and a
shared Noise source before/after another Freeverb construction, control edits,
reset and stop/restart. `test_freeverb_dsp.py` checks those frozen fixtures plus
native-backed properties, source retention, GC cycles, detached wrappers,
scheduling, configuration snapshots and high-level integration.

## Public API documentation

Public headers document their functions, types, and callbacks using
Doxygen. Function contracts cover parameters, units, return values, initialization,
ownership, borrowed-source lifetimes, and observable scheduling or reset behavior.
Concrete processor declarations use `self`, matching their implementations.
Reference headers in `tests/` are documented as internal helpers and are
not part of the installed API. Maintain these contracts with each migration;
implementation history belongs here rather than in public function comments.
`build_docs.sh` uses the versioned `Doxyfile` to generate the public HTML reference
in `build-docs/html`. The script works from any working directory and requires
only Doxygen plus a POSIX shell. Internal reference headers are excluded, and
Graphviz/LaTeX are not required. A documentation publication pipeline remains a
separate task.

## Native member naming

All native structure members use `snake_case`, including scheduling counters,
server configuration, gain-ramp state, and oscillator positions. Python bindings,
device adapters, examples, tests, and API documentation use the same member names.
Reference structures follow the convention without changing their algorithms.
Member renaming preserves field types and structure layout; C consumers must
update direct member accesses when rebuilding against these headers.

## Source inventory

Each row covers both numerical and host/binding portions of the file. “Pending”
means the implementation remains in its original location. Files with multiple
objects need an object-level audit as their batch starts. Algorithm exclusions
keep implementations in pyo; integration work remains pending where specified.

| Existing source | Destination / status |
|---|---|
| `src/engine/ad_coreaudio.c` | Optional transport/device adapter; pending |
| `src/engine/ad_jack.c` | Optional transport/device adapter; pending |
| `src/engine/ad_portaudio.c` | Optional transport/device adapter; pending |
| `src/engine/dummymodule.c` | TriggerDummy retains its native `asig_output` view; ordinary Dummy now reuses `asig_sig` for processing/arithmetic/scheduling with checked provider ownership and eager expression output (implemented; awaiting review) |
| `src/engine/fft.c` | Extracted: used split-radix forward/inverse/twiddle routines in `src/asig/src/fft_kernel.h/c`; legacy entry points forward to them; remaining packed/radix-2 variants pending |
| `src/engine/inputfadermodule.c` | Extracted: two-slot crossfade/copy kernels, progress, dispatch and scheduling in `input_fader.h/c` (implemented; awaiting review); Python retains providers, stream wrappers, argument parsing and channel expansion |
| `src/engine/interpolation.c` | Implemented: four shared native interpolation helpers, legacy forwarding functions and TableRead duplicate removal |
| `src/engine/md_portmidi.c` | Optional transport/device adapter; pending |
| `src/engine/midilistenermodule.c` | Optional transport/device adapter; pending |
| `src/engine/mixmodule.c` | Ordered summing, owned workspace, prepared source list and cached arithmetic extracted to `mix.h/c` (reviewed and accepted 2026-12-05); Python retains provider/stream snapshots, parsing and channel routing |
| `src/engine/osclistenermodule.c` | Optional liblo listener; native polling/typed callback extraction planned in `osc_listener.h/c`, with Python thread/GIL/lock integration retained |
| `src/engine/pvstreammodule.c` | Extracted and accepted descriptor boundary: native-only PV view with GC-aware owner/detachment bridge and checked source resolution |
| `src/engine/pyomodule.c` | Numeric utility audit pending; metadata, save and file-resampling helpers use the native soundfile facade directly, with bridge removed (awaiting review); Python module/runtime glue retained |
| `src/engine/servermodule.c` | Extracted: renderer, registry, ramps, elapsed time, meters, base rate/block size and resampling configuration; Python/device coordination retained |
| `src/engine/asigmodule.c` | Minimal migrated-object binding: source references, conversion, native setter/property adapters and scheduling argument parsing |
| `src/engine/streammodule.c` | Native-only stream handle with explicit detached state and cached ID/channel; required Python callback/lifetime hooks and trigger wrappers retained |
| `src/engine/vbap.c` | Moved with `include/vbap.h` into `src/asig/src/vbap.h/c`; general geometry and all runtime variants use native allocation/errors, and the fixed Binaural panner delegates directly to it (implemented; awaiting review) |
| `src/engine/wind.c` | Extracted: window generation in `src/asig/src/window.h/c`; legacy `gen_window`/`include/wind.h` retained as compatibility entry points |
| `src/objects/analysismodule.c` | Follower, Follower2, ZCross, Yin, Centroid, AttackDetector, PeakAmp and RMS extracted with checked Python adapters (implemented; awaiting review). Scope display/callback processing remains in pyo, with shared asig object/stream, scheduling and checked binding lifetimes; excluded from algorithm migration |
| `src/objects/arithmeticmodule.c` | All 17 processors extracted into separate `math_*.h/c` pairs with checked, native-backed Python adapters (implemented; awaiting review) |
| `src/objects/bandsplitmodule.c` | BandSplitter, FourBandMain and MultiBandMain extracted; BandSplit/FourBand/MultiBand channel adapters reuse `asig_output` (implemented; awaiting review) |
| `src/objects/chorusmodule.c` | Extracted: core Chorus/arithmetic; Python adapter retained |
| `src/objects/compressmodule.c` | Compress, Gate, Balance and Expand extracted into independent native pairs with checked Python adapters (implemented; awaiting review) |
| `src/objects/convolvemodule.c` | Convolve, IRWinSinc, IRAverage, IRPulse and IRFM extracted into separate native pairs; checked table/source adapters retained in pyo (implemented; awaiting review) |
| `src/objects/delaymodule.c` | Delay, SDelay, Waveguide, AllpassWG, Delay1 and SmoothDelay extracted into separate native pairs with checked source/control adapters (implemented; awaiting review) |
| `src/objects/distomodule.c` | Disto, Clip, Mirror, Wrap, Degrade, Min and Max extracted into separate native pairs with checked source/control adapters (implemented; awaiting review) |
| `src/objects/exprmodule.c` | Algorithm excluded: Expr evaluation remains in pyo; producer uses native multi-output storage/scheduling with prepared input providers, and Expr views use native output/arithmetic with checked ownership (implemented; awaiting review) |
| `src/objects/fadermodule.c` | Fader, Adsr, Linseg and Expseg extracted into separate native pairs with checked preparation/scheduling adapters and owner-backed completion views (implemented; awaiting review) |
| `src/objects/fftmodule.c` | FFT/FFTMain, IFFT, CarToPol, PolToCar and component views accepted. FrameDelta, FrameAccum, Vectral, CvlVerb, Spectrum and IFFTMatrix extracted into individual native pairs with checked Python adapters (implemented; awaiting review). File decoding/channel selection and Spectrum display point construction remain in pyo |
| `src/objects/filtremodule.c` | All 23 processors extracted into separate native pairs with checked Python adapters, native arithmetic/scheduling and retained sources (implemented; awaiting review) |
| `src/objects/freeverbmodule.c` | Freeverb extracted into `freeverb.h/c`; checked native-backed adapter retains source ownership and constructor RNG coordination (implemented; awaiting review) |
| `src/objects/granulatormodule.c` | Granulator, Looper, Granule and both Particle producers extracted into separate native pairs; checked table/control adapters and owner-backed time, trigger and channel views (implemented; awaiting review) |
| `src/objects/harmonizermodule.c` | Harmonizer extracted into `harmonizer.h/c`, with native controls/arithmetic/scheduling and a checked source-owning Python adapter (implemented; awaiting review) |
| `src/objects/hilbertmodule.c` | Hilbert producer extracted into `hilbert.h/c`, reusing native multiple-output storage and component views with checked Python ownership adapters (implemented; awaiting review) |
| `src/objects/hrtfmodule.c` | HRTFData preparation, HRTF spatial rendering and fixed-layout Binaural rendering extracted into separate native pairs with checked retained-provider stereo adapters (implemented; awaiting review) |
| `src/objects/inputmodule.c` | Input extracted into `input.h/c` with native arithmetic/scheduling and a live `input_buffer.h/c` capture descriptor published by the retained server adapter (implemented; awaiting review) |
| `src/objects/lfomodule.c` | All eight LFO waveforms and four control-rate kernels extracted into `lfo.h/c`, with explicit shared RNG state, native arithmetic/scheduling and checked retained-control adapters (implemented; awaiting review) |
| `src/objects/matrixmodule.c` | Extracted: NewMatrix storage/edits, MatrixRec recording/triggers, and MatrixStream descriptor/ownership bridge; MatrixRecLoop and MatrixMorph implemented in separate native objects (awaiting review); Python resource parsing/ownership remains in the adapter |
| `src/objects/matrixprocessmodule.c` | Extracted: MatrixPointer bilinear reading, native arithmetic, and Python connection adapters |
| `src/objects/metromodule.c` | Metro retains its earlier prototype review boundary; Seqer/Seq, Clouder/Cloud, Trig, Beater/Beat and TrigBurster/TrigBurst with all auxiliary views are extracted in separate native pairs (reviewed and accepted 2026-12-05); Python retains parsing, expansion and owners |
| `src/objects/midimodule.c` | MIDI controller decoding, note allocation/views, scanners/raw dispatch and gate envelopes extracted into separate native pairs (reviewed and accepted 2026-12-06); Python retains host block publication, callback invocation/printing, parsing, expansion and owners |
| `src/objects/mmlmodule.c` | Algorithm excluded: MML sequencing remains in pyo; producer uses native multi-output storage/scheduling and all eight component streams use native output/arithmetic with checked ownership (implemented; awaiting review); MMLParser remains in Python |
| `src/objects/noisemodule.c` | Noise, PinkNoise and BrownNoise extracted into separate native pairs with explicit shared RNG state, native arithmetic/scheduling and checked provider-owning Python adapters (reviewed and accepted 2026-12-06) |
| `src/objects/oscbankmodule.c` | OscBank extracted into `osc_bank.h/c` with owned partial/modulation storage, borrowed table/control descriptors, explicit shared RNG and checked provider-owning Python adapter (reviewed and accepted 2026-12-06) |
| `src/objects/oscilmodule.c` | Earlier Sine/TableRead review boundaries retained; all 26 remaining oscillators, table processors and typed chaotic-output views extracted into separate native pairs with checked retained-provider adapters (reviewed and accepted 2026-12-06) |
| `src/objects/oscmodule.c` | OscReceive producer/views and optional build pattern accepted (2026-12-01); OscSend, OscListReceiver/OscListReceive, OscDataSend and OscDataReceive extracted into separate optional native pairs; typed values/messages shared without Python dependencies (reviewed and accepted 2026-12-06); OscListener remains planned in its separate engine source |
| `src/objects/panmodule.c` | Panner/Pan, SPanner/SPan, Switcher/Switch, VoiceManager, Mixer/MixerVoice and Selector extracted into ten separate native pairs with retained, checked Python adapters (reviewed and accepted 2026-12-06) |
| `src/objects/patternmodule.c` | Pattern, Score, CallAfter and CallAlways timers/change detection extracted into four native callback objects; Python invocation, arguments and Score name lookup remain in checked adapters (reviewed and accepted 2026-12-08) |
| `src/objects/phasevocmodule.c` | PVAnal/PVVerb/PVSynth and shared PV boundary retain their accepted review; fifteen remaining processors and shared modulation helper extracted into separate native pairs with checked retained-provider adapters (reviewed and accepted 2026-12-09) |
| `src/objects/randommodule.c` | Randi, Randh, Choice, RandInt, RandDur, Xnoise, XnoiseMidi, XnoiseDur, Urn and LogiMap extracted into ten native pairs with explicit shared RNG and checked retained-provider adapters (reviewed and accepted 2026-12-10) |
| `src/objects/recordmodule.c` | Record, ControlRec, ControlRead, NoteinRec and NoteinRead extracted into five native pairs with prepared histories/connections and checked retained-provider adapters; file service remains in the host adapter (reviewed and accepted 2026-12-10) |
| `src/objects/selectmodule.c` | Select and Change extracted into separate native pairs with preserved detector histories, native arithmetic/scheduling and checked provider-owning adapters (reviewed and accepted 2026-12-10) |
| `src/objects/sfplayermodule.c` | Existing SfPlayer producer retained; SfMarkerShuffler/SfMarkerLooper and all three channel view types use separate native pairs with always-available soundfile I/O, explicit RNG and checked owner-retaining adapters (reviewed and accepted 2026-12-10) |
| `src/objects/sigmodule.c` | Sig, SigTo and VarPort extracted into separate native pairs with retained constructor/ramp timing, native arithmetic/scheduling and a checked Python callback/provider adapter (reviewed and accepted 2026-12-10) |
| `src/objects/tablemodule.c` | All 25 concrete types extracted: 23 new native pairs complete generated/duration/file/shared table owners, recorders, morphing and time views alongside DataTable and TableWrite; Python ownership/conversion/drawing adapters remain (reviewed and accepted 2026-12-11) |
| `src/objects/trigmodule.c` | All 17 concrete types extracted: existing TrigEnv plus 16 separate native pairs for triggered random/distribution generators, segment envelopes, callback dispatch, counters, thresholds, probability gates, timing, Iter, NextTrig and TrigVal; checked Python conversion/ownership adapters remain (reviewed and accepted 2026-12-11) |
| `src/objects/utilsmodule.c` | All 17 utility processors extracted into individual native pairs with checked provider-owning adapters, copied Snap choices, typed Print reporting and transactional integer resampling (reviewed and accepted 2026-12-11) |
| `src/objects/wgverbmodule.c` | WGVerb, STReverb producer and STRev channel view extracted into three native pairs with explicit shared RNG, prepared delay storage and checked provider-owning Python adapters (implemented; awaiting review) |

Shared `include/pyomodule.h` macros require their own audit: numeric types/math,
table and matrix operations, lifecycle macros, processing arithmetic, and
scheduling macros previously mixed the two layers. PLAY/OUT/STOP now delegate
block state/buffer operations to the C stream and retain Python parsing and
seconds rounding. Chorus and Sine delegate complete block processing and
arithmetic to their self-contained native objects. Their wrappers use
`asig_audio_HEAD` from `include/asigmodule.h`, rather than `pyo_audio_HEAD`.
`INIT_OBJECT_COMMON_DSP` allocates only the binding stream and retains the server;
native constructors supply defaults and configuration. `AsigParameter` holds
only connected Python source/Stream references, never boxed scalar values.
Properties construct Python numbers on demand or return the retained audio
source; property writes and methods call native setters directly. Ordinary
parameter callbacks take context, scalar and stream only; the operation argument
is reserved for mul/add arithmetic callbacks. There are no
wrapper mode arrays or processing-selection callbacks. Native configuration is
used for scheduling, including objects created inside resampling blocks.
Reference updates commit native state before releasing replaced sources. Cached
processing reads no Python parameter state. Their GC clear paths unregister and detach
streams before releasing cyclic source references. All audio adapters now use
native storage/scheduling, including the retained host interpreters. The unused
legacy numerical and lifecycle macros have been removed. Native resampling tests
cover both directions, configuration snapshots,
instance isolation and rejected updates. Binding tests cover native-backed
properties, scalar/audio transitions, arithmetic and source lifetime.

Full extraction is complete when all numerical processing and scheduling use the
core, standalone C tests cover migrated implementations, and every remaining
implementation has an explicit adapter role. Existing valid Python calls and
numerical behavior are preserved. Invalid resampling requests now report errors
through exceptions from the native validation boundary.
