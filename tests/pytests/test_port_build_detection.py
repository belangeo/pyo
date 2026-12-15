"""Compile/link discovery must remove unavailable portable device backends from pyo."""
import copy
from pathlib import Path
import runpy
import sys
from unittest.mock import patch

import pytest
from setuptools import Distribution
from setuptools.command.build_ext import build_ext
from setuptools.errors import CompileError, LinkError


@pytest.mark.parametrize("library", ["portaudio", "portmidi"])
@pytest.mark.parametrize("missing", ["headers", "library"])
def test_port_dependency_detection(tmp_path, monkeypatch, library, missing):
    root = Path(__file__).resolve().parents[2]
    monkeypatch.chdir(root)
    monkeypatch.setattr(sys, "argv", ["setup.py", "build_ext"])
    monkeypatch.setenv("ASIG_WITH_PORTAUDIO", "ON")
    monkeypatch.setenv("ASIG_WITH_PORTMIDI", "ON")
    captured = {}
    with patch("setuptools.setup", side_effect=lambda **kwargs: captured.update(kwargs)):
        runpy.run_path(str(root / "setup.py"), run_name="__main__")

    class DiscoveryCompiler:
        def compile(self, sources, **kwargs):
            if missing == "headers" and any(Path(source).name == f"{library}_probe.c" for source in sources):
                raise CompileError("simulated missing device development headers")
            return sources

        def link_executable(self, objects, output, **kwargs):
            if missing == "library" and Path(output).name == f"{library}_probe":
                raise LinkError("simulated missing device development library")

    command = captured["cmdclass"]["build_ext"](Distribution())
    command.extensions = copy.deepcopy(captured["ext_modules"])
    command.build_temp = str(tmp_path)
    command.compiler = DiscoveryCompiler()
    with patch.object(build_ext, "build_extensions", lambda self: None), pytest.warns(UserWarning, match=library):
        command.build_extensions()
    extension = command.extensions[0]
    macros = dict(extension.define_macros)
    assert f"USE_{library.upper()}" not in macros
    assert library not in extension.libraries
    excluded = {f"{library}_backend.c", "ad_portaudio.c"} if library == "portaudio" else {
        "portmidi_backend.c", "md_portmidi.c", "midilistenermodule.c",
    }
    assert not excluded.intersection(Path(source).name for source in extension.sources)
    other = "portmidi" if library == "portaudio" else "portaudio"
    assert f"USE_{other.upper()}" in macros
    assert f"#define ASIG_HAS_{library.upper()} 0" in (tmp_path / "asig-config" / "asig_config.h").read_text()
