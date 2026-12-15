"""AttackDetector reference timing, validation and native binding lifetime."""
import gc
import math

import pytest
import pyo
from pyo.lib import _core as native


@pytest.mark.parametrize("parameter", ["Deltime", "Cutoff", "Maxthresh", "Minthresh", "Reltime"])
def test_attack_detector_rejects_nonfinite(audio_server, parameter):
    source = pyo.Sig(0)
    detector = pyo.AttackDetector(source)
    for invalid in (math.nan, math.inf, -math.inf):
        with pytest.raises(ValueError):
            getattr(detector[0], "set" + parameter)(invalid)


def test_attack_detector_source_and_stream_lifetime(audio_server):
    source = native.Sine_base(440)
    count = audio_server.getNumberOfStreams()
    detector = native.AttackDetector_base(source)
    stream = detector._getStream()
    del source
    gc.collect()
    detector.play()
    audio_server.start()
    audio_server.process()
    assert stream.isPlaying()
    detector.mul = 2
    detector.add = 0.5
    assert detector.mul == 2 and detector.add == 0.5
    del detector
    gc.collect()
    assert not stream.isPlaying()
    assert audio_server.getNumberOfStreams() == count - 1


def test_attack_detector_bad_input_does_not_register(audio_server):
    before = audio_server.getNumberOfStreams()
    with pytest.raises((TypeError, AttributeError)):
        native.AttackDetector_base(object())
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
