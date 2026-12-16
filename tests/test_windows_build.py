"""Exercise the Windows linker path without importing or building pyo."""

import ast
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

import pytest


@pytest.fixture
def spawn_mingw():
    setup = Path(__file__).resolve().parents[1] / "setup.py"
    tree = ast.parse(setup.read_text(encoding="utf-8"))
    helper = next(node for node in tree.body if isinstance(node, ast.FunctionDef) and node.name == "_spawn_mingw")
    namespace = {"os": os, "tempfile": tempfile}
    exec(compile(ast.Module(body=[helper], type_ignores=[]), str(setup), "exec"), namespace)
    return namespace[helper.name]


@pytest.mark.skipif(sys.platform != "win32", reason="Exercises the Windows MinGW linker")
def test_link_command_exceeding_windows_limit(spawn_mingw, tmp_path):
    gcc = shutil.which("gcc")
    if gcc is None:
        pytest.skip("GCC is required to validate its response-file parser")

    directory = tmp_path / "objects with spaces and an apostrophe's"
    directory.mkdir()
    source = directory / "answer.c"
    source.write_text("int answer(void)\n{\n    return 42;\n}\n", encoding="utf-8")
    object_file = directory / "answer.o"
    subprocess.run([gcc, "-c", str(source), "-o", str(object_file)], check=True)
    output = directory / "answer.dll"
    import_library = directory / "answer.a"
    command = [gcc, "-shared", str(object_file)]
    command += ["-L" + str(directory / ("unused-search-path-" * 5))] * 400
    command += ["-Wl,--out-implib," + str(import_library), "-o", str(output)]
    assert len(subprocess.list2cmdline(command)) > 32767
    response_files = []

    def spawn(arguments, **kwargs):
        response_files.append(Path(arguments[1][1:]))
        assert response_files[-1].is_file()
        subprocess.run(arguments, check=True, **kwargs)

    spawn_mingw(spawn, command)
    assert output.is_file() and import_library.is_file()
    assert len(response_files) == 1 and not response_files[0].exists()


def test_failed_link_removes_response_file(spawn_mingw):
    response_files = []

    def spawn(arguments, **kwargs):
        response_files.append(Path(arguments[1][1:]))
        assert response_files[-1].is_file()
        raise subprocess.CalledProcessError(1, arguments)

    with pytest.raises(subprocess.CalledProcessError):
        spawn_mingw(spawn, ["gcc", "-shared", "missing.o"])

    assert not response_files[0].exists()


@pytest.mark.parametrize("command", [["gcc", "-shared", "-c", "source.c"], ["gcc", "probe.o", "-o", "probe"]])
def test_compilation_and_probes_keep_original_arguments(spawn_mingw, command):
    calls = []
    spawn_mingw(lambda arguments, **kwargs: calls.append((arguments, kwargs)), command, dry_run=True)
    assert calls == [(command, {"dry_run": True})]
