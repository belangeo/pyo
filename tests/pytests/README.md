# Python tests

These tests exercise the public Python API and its native bindings: argument
validation, properties, channel expansion, scheduling, callbacks, storage views,
resource ownership and garbage collection. Numerical expectations use explicit
behavioral contracts rather than recordings of a previous implementation.

Processor correctness tests live in `src/asig/tests`; see that directory's
`README.md` for native units and precision coverage. Python integration checks
remain useful even when the corresponding native processor has a unit test.

From the repository root, after building the extensions in place:

```sh
PYTHONPATH="$PWD" PYO_TEST_PACKAGE_ROOT="$PWD" python -m pytest tests/pytests
```

The remaining `*_scenario.py` scripts support opt-in audio/MIDI backend
integration tests. OSC round trips require localhost UDP sockets. Hardware and
daemon integration tests use the opt-in settings described in their test modules.
