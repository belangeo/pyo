"""Native-backed arithmetic expression eager output, ownership and scheduling."""
import gc
import importlib
import pytest


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
@pytest.mark.parametrize('operation', ['multiply', 'add', 'divide', 'subtract'])
def test_expression_initial_output_and_scheduling(module, operation):
    p = importlib.import_module(module)
    server = p.Server(sr=8000, buffersize=16, audio='manual').boot()
    try:
        source = p.Sig(.4)
        functions = {'multiply': lambda: source * 2, 'add': lambda: source + 2,
                     'divide': lambda: source / 2, 'subtract': lambda: source - 2}
        expected = {'multiply': .8, 'add': 2.4, 'divide': .2, 'subtract': -1.6}[operation]
        expression = functions[operation]()
        assert expression.get() == pytest.approx(expected)
        assert expression.isPlaying()
        expression.stop()
        assert not expression.isPlaying()
        expression.play(delay=.003, dur=.003)
        server.start()
        server.process()
        server.process()
        server.process()
        assert expression.get() == pytest.approx(expected)
        server.process()
        assert not expression.isPlaying()
    finally:
        server.shutdown()


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
def test_direct_dummy_eager_setters_and_gc(module):
    p = importlib.import_module(module)
    server = p.Server(sr=8000, buffersize=16, audio='manual').boot()
    try:
        count = server.getNumberOfStreams()
        obj = p.Dummy_base()
        assert obj.input == 0
        obj.setMul(2)
        obj.setAdd(.1)
        obj.setInput(.3)
        assert obj._getStream().getValue() == pytest.approx(.7)
        source = p.Sig(.5)
        obj.input = source[0]
        del source
        gc.collect()
        assert obj._getStream().getValue() == pytest.approx(1.1)
        previous = obj.input
        with pytest.raises((TypeError, ValueError, AttributeError)):
            obj.input = object()
        assert obj.input is previous
        del previous
        obj.input = obj
        stream = obj._getStream()
        del obj
        gc.collect()
        assert server.getNumberOfStreams() == count
        with pytest.raises(RuntimeError):
            stream.getValue()
    finally:
        server.shutdown()


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
def test_dummy_effective_configuration_and_rejected_connections(module):
    p = importlib.import_module(module)
    server = p.Server(sr=8000, buffersize=16, audio='manual').boot()
    try:
        source = p.Sig(.5)
        obj = p.Dummy_base()
        obj.setInput(source[0])
        server.beginResamplingBlock(-2)
        short = p.Sig(.3)
        smaller = p.Dummy_base()
        smaller.setInput(short[0])
        server.endResamplingBlock()
        assert smaller._getStream().getValue() == pytest.approx(.3)
        with pytest.raises((TypeError, ValueError)):
            obj.setInput(short[0])
        assert obj.input is source[0]
        for name in ['input', 'mul', 'add']:
            with pytest.raises(TypeError):
                delattr(obj, name)
        for name in ['server', 'stream']:
            with pytest.raises((TypeError, AttributeError)):
                setattr(obj, name, None)
    finally:
        server.shutdown()


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
@pytest.mark.parametrize('operation', ['__mul__', '__add__', '__sub__', '__truediv__'])
def test_failed_expression_construction_unregisters_stream(module, operation):
    p = importlib.import_module(module)
    server = p.Server(sr=8000, buffersize=16, audio='manual').boot()
    try:
        source = p.Sig(.25)
        count = server.getNumberOfStreams()
        with pytest.raises((TypeError, ValueError, AttributeError)):
            getattr(source[0], operation)(object())
        gc.collect()
        assert server.getNumberOfStreams() == count
    finally:
        server.shutdown()


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
def test_legacy_expr_arithmetic_uses_native_dummy(module):
    p = importlib.import_module(module)
    server = p.Server(sr=8000, buffersize=16, audio='manual').boot().start()
    try:
        source = p.Sig(.25)
        expression = p.Expr(source, '$x[0]')
        server.process()
        result = expression * 2 + .1
        assert result.get() == pytest.approx(.6)
        server.process()
        assert result.get() == pytest.approx(.6)
    finally:
        server.shutdown()
