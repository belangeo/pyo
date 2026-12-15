"""Run PortAudio's ALSA host through a private PulseAudio null sink without hardware."""
from contextlib import contextmanager
import subprocess
import sys
import tempfile
from pathlib import Path

from pulse_test_server import pulse_server


@contextmanager
def portaudio_server():
    with pulse_server() as (process, environment), tempfile.TemporaryDirectory(prefix="asig-alsa-") as directory:
        configuration = Path(directory) / "asound.conf"
        configuration.write_text(
            'pcm.!default {\n    type pulse\n    hint { show on description "asig null-sink test" }\n}\n'
            'ctl.!default { type pulse }\n'
        )
        environment["ALSA_CONFIG_PATH"] = str(configuration)
        yield process, environment


if __name__ == "__main__":
    with portaudio_server() as (_, environment):
        result = subprocess.run(sys.argv[1:], env=environment)
    raise SystemExit(result.returncode)
