ASIO on Windows
===============

Pyo and asig provide two independent ASIO paths. Windows still defaults to native
WASAPI; Linux and macOS retain their platform defaults. Python 3.11 through 3.15
are supported. Driver DLLs must match the Python process architecture (64-bit).

PortAudio ASIO
--------------

An ordinary PortAudio installation may omit ASIO entirely. ``withPortaudio()``
alone does not establish ASIO support. ``withPortaudioAsio()`` reports linked ASIO
extensions, while ``pa_get_host_apis()`` reports the host APIs/drivers actually
available at runtime. Requesting an unavailable ASIO host raises ``RuntimeError``;
it never substitutes MME, DirectSound or WASAPI.

Supply an ASIO-enabled PortAudio installation when building pyo::

    $env:PORTAUDIO_ROOT = 'C:/deps/portaudio-asio/installed'
    $env:ASIG_REQUIRE_PORTAUDIO_ASIO = 'ON'
    python setup.py --use-double build_ext --inplace -j2

``PORTAUDIO_ROOT`` supplies ``include/portaudio.h``, ``include/pa_asio.h``,
``lib/portaudio.lib`` and ``bin/portaudio.dll``. Its headers, import library and
packaged DLL take precedence over vcpkg's PortAudio. Other dependencies continue
to use the existing dependency paths. A compile/link probe checks the extensions;
``ASIG_REQUIRE_PORTAUDIO_ASIO=ON`` makes their absence a build error.

Recent vcpkg ports offer ``portaudio[asio]:x64-windows``. Older ports, including
the previously used 19.7 revision 6 port, explicitly disable ASIO. To preserve
an existing vcpkg installation, ``scripts/win/build-portaudio-asio.ps1`` builds
PortAudio 19.7.0 into a separate directory from an external SDK::

    ./scripts/win/build-portaudio-asio.ps1

The helper defaults to ``C:/ASIOSDK``. Override it with
``-AsioSdkRoot C:/deps/ASIOSDK`` when the SDK is installed elsewhere.

Select devices using PortAudio indexes::

    from pyo import *

    print(pa_get_host_apis())
    pa_list_devices()
    s = Server(audio='portaudio', winhost='asio', sr=48000,
               buffersize=128, nchnls=2, ichnls=2)
    # If several ASIO drivers exist, select the same device for capture/playback.
    # s.setInputDevice(device_index).setOutputDevice(device_index)
    s.setAsioOptions(input_channels=[0, 3], output_channels=[2, 5])
    # print(pa_asio_get_info(device_index))
    s.boot()

``pa_asio_get_info(device_index)`` returns minimum/maximum/preferred hardware
buffer frames, granularity, and input/output channel names. Granularity ``-1``
means powers of two, ``0`` a fixed preferred size, and positive values a step.
PortAudio can adapt its callback block size to the hardware period. Both devices
must belong to the same host; ASIO duplex requires the same device. Requested
channels and offsets never silently shrink on ASIO. Explicit selectors require
zero offsets, distinct indexes and exactly as many entries as server channels.
Unsupported formats or a negotiated rate different from ``sr`` fail boot.

Native ASIO
-----------

Native ASIO has no PortAudio dependency. On Windows, the SDK root defaults to
``C:/ASIOSDK`` and must contain ``common/iasiodrv.h``. Enable native ASIO explicitly::

    python setup.py --use-asio --minimal --use-double build_ext --inplace -j2

Set the ``ASIO_SDK_ROOT`` environment variable to override the Python build's SDK location.

``ASIG_WITH_ASIO=ON`` is equivalent to ``--use-asio``. Missing SDK files or an
unsupported platform are configuration errors. Normal builds leave native ASIO
disabled. The bridge uses C++11 internally; asig's DSP core and public driver API
remain C. The SDK headers/sources are never installed or vendored by asig.
SDK 2.3.4's ``long`` integer signatures and SDK 2.3.5's fixed-width integer
signatures are both supported.

Use native CLSIDs, independently of PortAudio indexes::

    from pyo import *

    assert withAsio()
    drivers = asio_get_devices()  # Registry discovery only; does not load drivers.
    s = Server(audio='asio', sr=48000, buffersize=128, nchnls=2, ichnls=2)
    s.setAsioOptions(driver=drivers[0]['id'], input_channels=[0, 3], output_channels=[2, 5])
    s.boot()
    if s.getIsBooted():
        print(s.getAsioInfo())
        # s.asioControlPanel()  # Explicit, stopped-server operation; may block.

Omitting ``driver`` selects the first registered driver. Without channel selector
arrays, server offsets select contiguous hardware channels. A native ASIO stream
requires the exact requested ``buffersize`` and ``sr``; unsupported hardware periods
and clock rates fail without resampling or clamping. The driver panel or PortAudio
ASIO queries can help choose a supported buffer size. ``getAsioInfo()`` returns
hardware buffer constraints, actual rate, hardware channel counts, latencies in
frames, last driver error and a ``usable`` flag.

All COM initialization, driver control and teardown run on a dedicated STA worker
with a Windows message pump. The driver supplies the realtime audio callback.
Buffers and conversion storage are allocated before activation. Signed integer
PCM 16/24/32, right-justified 16/18/20/24 in 32-bit containers, and IEEE float32/64
are supported in either byte order. DSD is rejected. Integer output clips and
quantizes; float DSP processing does not promise bit-identical source playback.

Only one native ASIO driver can be open per backend library instance, because
ASIO's callbacks have no owner argument. Close it before opening another, and
avoid opening a physical driver simultaneously through native ASIO and PortAudio.
Reset, resync, latency-change or external clock-change notifications invalidate
the native stream and stop rendering. Inspect ``usable``/``error`` and shut down
and reboot to rebuild the graph at the intended rate. Stop from a DSP callback
requests deferred stopping; shutdown/destruction must run on a control thread.

Standalone asig
---------------

The native driver is a separate optional CMake component::

    cmake -S src/asig -B build/asig-asio -DASIG_WITH_ASIO=ON
    cmake --build build/asig-asio --config Release --parallel
    ctest --test-dir build/asig-asio -C Release --output-on-failure -R asio_backend

CMake also defaults to ``C:/ASIOSDK`` on Windows; override it with
``-DASIO_SDK_ROOT=C:/deps/ASIOSDK``.

Installed consumers request ``find_package(asig CONFIG REQUIRED COMPONENTS ASIO)``
and link ``asig::asig_asio_static`` or ``asig::asig_asio_shared``. Static consumers
need a C++ linker for the bridge. Consumers do not need SDK headers. Core-only
consumers do not acquire ASIO or C++ dependencies. The PortAudio targets retain
their existing names; ``ASIG_REQUIRE_PORTAUDIO_ASIO=ON`` verifies their extensions.

Licensing and validation
------------------------

Choose SDK terms appropriate to your distribution before enabling either path.
Steinberg now offers GPLv3 and proprietary licensing alternatives; COM loading
does not itself exempt interface use or redistribution from those terms. This
project does not change its licenses, accept an SDK agreement, redistribute SDK
sources, or include manufacturer drivers. See the
`Steinberg developer portal <https://www.steinberg.net/developers/>`_ and
`ASIO licensing FAQ <https://forums.steinberg.net/t/asio-sdk-proprietary-licensing-faq/1044024>`_.

Deterministic C/C++ tests exercise native ASIO negotiation, routing, conversion,
worker ownership, callback stop, reset/clock invalidation and partial-failure
cleanup without loading a physical driver. PortAudio simulations test planar
callbacks, offsets/selectors, host/device mismatches and rate/format failures.
Python tests cover discovery/configuration and unavailable-driver recovery.
These checks do not establish latency or compatibility for a manufacturer's
hardware; verify those on the intended interface before production use.
