"""Exercise optional ASIO discovery without running setup.py's package-copy steps."""

import ast
import copy
import os
from pathlib import Path
import sys
from types import SimpleNamespace

import pytest
from setuptools import Distribution, Extension
from setuptools.command.build_ext import build_ext
from setuptools.errors import CompileError, LinkError


@pytest.fixture
def probe_namespace(monkeypatch):
    for variable in ("CPATH", "C_INCLUDE_PATH", "INCLUDE"):
        monkeypatch.delenv(variable, raising=False)
    setup = Path(__file__).resolve().parents[1] / "setup.py"
    tree = ast.parse(setup.read_text(encoding="utf-8"))
    names = {"_probe_portaudio_asio", "PrecisionBuildExt"}
    definitions = [node for node in tree.body if getattr(node, "name", None) in names]
    namespace = {"os": os, "sys": sys, "copy": copy, "build_ext": build_ext}
    exec(compile(ast.Module(body=definitions, type_ignores=[]), str(setup), "exec"), namespace)
    return namespace


class ProbeCompiler:
    def __init__(self, missing=None, include_dirs=None):
        self.missing = missing
        self.include_dirs = include_dirs or []
        self.calls = []

    def compile(self, sources, **kwargs):
        self.calls.append("compile")
        if self.missing == "compile":
            raise CompileError("simulated incompatible headers")
        return sources

    def link_executable(self, objects, output, **kwargs):
        self.calls.append("link")
        if self.missing == "link":
            raise LinkError("simulated missing ASIO symbols")


def test_absent_header_does_not_invoke_compiler(probe_namespace, tmp_path):
    compiler = ProbeCompiler()
    extension = SimpleNamespace(include_dirs=[str(tmp_path)], library_dirs=[])
    available, reason = probe_namespace["_probe_portaudio_asio"](compiler, extension, tmp_path)
    assert not available and "pa_asio.h" in reason
    assert compiler.calls == []
    assert not (tmp_path / "portaudio_asio_probe.c").exists()


@pytest.mark.parametrize("missing,expected", [(None, True), ("compile", False), ("link", False)])
def test_header_presence_still_requires_linkable_extensions(probe_namespace, tmp_path, missing, expected):
    (tmp_path / "pa_asio.h").write_text("/* simulated PortAudio header */\n", encoding="utf-8")
    compiler = ProbeCompiler(missing)
    extension = SimpleNamespace(include_dirs=[str(tmp_path)], library_dirs=[])
    available, reason = probe_namespace["_probe_portaudio_asio"](compiler, extension, tmp_path)
    assert available == expected
    assert compiler.calls == (["compile"] if missing == "compile" else ["compile", "link"])
    assert reason


@pytest.mark.parametrize("location", ["compiler", "environment"])
def test_additional_include_paths_are_respected(probe_namespace, tmp_path, monkeypatch, location):
    (tmp_path / "pa_asio.h").write_text("/* simulated PortAudio header */\n", encoding="utf-8")
    compiler = ProbeCompiler(include_dirs=[str(tmp_path)] if location == "compiler" else [])
    if location == "environment":
        monkeypatch.setenv("CPATH", str(tmp_path))
    extension = SimpleNamespace(include_dirs=[], library_dirs=[])
    assert probe_namespace["_probe_portaudio_asio"](compiler, extension, tmp_path)[0]


@pytest.mark.parametrize("required", [False, True])
def test_missing_asio_preserves_portaudio_unless_required(probe_namespace, tmp_path, monkeypatch, required):
    probe_namespace.update(
        build_with_sndfile=False,
        build_with_jack_support=False,
        build_with_pulseaudio_support=False,
        build_with_wasapi_support=True,
        build_with_asio_support=False,
        require_portaudio_asio=required,
    )
    command = probe_namespace["PrecisionBuildExt"](Distribution())
    command.extensions = [Extension(
        "pyo._pyo", ["ad_portaudio.c", "portaudio_backend.c"],
        define_macros=[("USE_PORTAUDIO", None)], include_dirs=[str(tmp_path)], libraries=["portaudio"],
    )]
    command.compiler = ProbeCompiler()
    command.build_temp = str(tmp_path)
    messages = []
    command.announce = lambda message, level=1: messages.append(message)
    monkeypatch.setattr(sys, "platform", "win32")
    monkeypatch.setattr(build_ext, "build_extensions", lambda self: None)
    if required:
        with pytest.raises(RuntimeError, match="ASIG_REQUIRE_PORTAUDIO_ASIO.*pa_asio.h"):
            command.build_extensions()
        return

    command.build_extensions()
    extension = command.extensions[0]
    assert "USE_PORTAUDIO" in dict(extension.define_macros)
    assert "portaudio" in extension.libraries
    assert extension.sources == ["ad_portaudio.c", "portaudio_backend.c"]
    assert dict(extension.define_macros)["ASIG_PORTAUDIO_ASIO"] == 0
    assert any("disabled (optional)" in message and "pa_asio.h" in message for message in messages)
    config = (tmp_path / "asig-config/asig_config.h").read_text(encoding="utf-8")
    assert "#define ASIG_HAS_PORTAUDIO 1" in config
    assert "#define ASIG_PORTAUDIO_ASIO 0" in config
    assert "#define ASIG_HAS_WASAPI 1" in config
