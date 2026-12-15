"""Analysis window normalization and transactional Yin scalar validation."""
import math

import pytest
import pyo


@pytest.mark.parametrize('size', [-1, 0, 1, 2**31 - 1])
def test_invalid_yin_window_does_not_register(audio_server, size):
    source = pyo.Sig(0)
    count = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.Yin_base(source[0], winsize=size)
    assert audio_server.getNumberOfStreams() == count


def test_invalid_centroid_size_does_not_register(audio_server):
    source = pyo.Sig(0)
    count = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.Centroid_base(source[0], size=2**31 - 1)
    assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('keyword', ['tolerance', 'minfreq', 'maxfreq', 'cutoff'])
@pytest.mark.parametrize('value', [math.nan, math.inf, -math.inf, 1e300])
def test_invalid_yin_scalar_constructor(audio_server, keyword, value):
    source = pyo.Sig(0)
    count = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.Yin_base(source[0], **{keyword: value})
    assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('method', ['setTolerance', 'setMinfreq', 'setMaxfreq', 'setCutoff'])
def test_yin_scalar_failure_preserves_running_tracker(audio_server, method):
    source = pyo.Sine(440)
    tracker = pyo.Yin_base(source[0], winsize=1024)
    reference = pyo.Yin_base(source[0], winsize=1024)
    tracker.play()
    reference.play()
    audio_server.start()
    try:
        for _ in range(4):
            audio_server.process()
        for value in [math.nan, math.inf, -math.inf]:
            with pytest.raises(ValueError):
                getattr(tracker, method)(value)
            audio_server.process()
            assert tracker._getStream().getValue() == reference._getStream().getValue()
    finally:
        audio_server.stop()


def test_rounded_analysis_sizes_preserve_output(audio_server):
    source = pyo.Sine(440)
    odd = pyo.Yin_base(source[0], winsize=1023)
    even = pyo.Yin_base(source[0], winsize=1024)
    rounded = pyo.Centroid_base(source[0], size=513)
    power = pyo.Centroid_base(source[0], size=1024)
    for obj in [odd, even, rounded, power]:
        obj.play()
    audio_server.start()
    try:
        for _ in range(12):
            audio_server.process()
            assert odd._getStream().getValue() == even._getStream().getValue()
            assert rounded._getStream().getValue() == power._getStream().getValue()
    finally:
        audio_server.stop()
