"""Launch a disposable PulseAudio server without touching the desktop audio session."""
from contextlib import contextmanager
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time


@contextmanager
def pulse_server():
    with tempfile.TemporaryDirectory(prefix="asig-pulse-") as directory:
        root = Path(directory)
        runtime = root / "runtime"
        runtime.mkdir(mode=0o700)
        config = root / "config"
        config.mkdir()
        cookie = root / "cookie"
        cookie.write_bytes(os.urandom(256))
        environment = dict(
            os.environ, XDG_RUNTIME_DIR=str(runtime), XDG_CONFIG_HOME=str(config),
            DBUS_SESSION_BUS_ADDRESS=f"unix:path={root}/no-session-bus",
            PULSE_SERVER=f"unix:{root}/native", PULSE_SINK="asig_test",
            PULSE_SOURCE="asig_test.monitor", PULSE_COOKIE=str(cookie),
        )
        with (root / "server.log").open("w+") as log:
            process = subprocess.Popen(
                [shutil.which("pulseaudio"), "--daemonize=no", "--exit-idle-time=-1",
                 "--use-pid-file=no", "--disable-shm=yes", "--high-priority=no", "--realtime=no", "-n",
                 f"--load=module-native-protocol-unix socket={root}/native auth-anonymous=1",
                 "--load=module-null-sink sink_name=asig_test rate=48000 channels=2"],
                env=environment, stdout=log, stderr=log,
            )
            try:
                deadline = time.monotonic() + 5
                while True:
                    if process.poll() is not None:
                        log.seek(0)
                        raise AssertionError(log.read())
                    result = subprocess.run(
                        [shutil.which("pactl"), "info"], env=environment,
                        capture_output=True, timeout=2,
                    )
                    if result.returncode == 0:
                        break
                    assert time.monotonic() < deadline, "PulseAudio null sink did not start"
                    time.sleep(0.02)
                yield process, environment
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait(timeout=5)


if __name__ == "__main__":
    with pulse_server() as (_, environment):
        result = subprocess.run(sys.argv[1:], env=environment)
    raise SystemExit(result.returncode)
