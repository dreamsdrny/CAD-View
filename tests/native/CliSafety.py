"""Run command-line safety checks only against isolated temporary files."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    exe = Path(sys.argv[1]).resolve()
    env = os.environ.copy()
    env["QT_QPA_PLATFORM"] = "offscreen"

    def run(*args):
        return subprocess.run([str(exe), *map(str, args)], env=env,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=15)

    with tempfile.TemporaryDirectory(prefix="cad-cli-safety-") as directory:
        base = Path(directory)
        source = base / "original.dxf"
        original = b"0\nSECTION\n2\nENTITIES\n0\nLINE\n8\n0\n10\n0\n20\n0\n11\n1\n21\n1\n0\nENDSEC\n0\nEOF\n"
        source.write_bytes(original)
        alias = base / "hardlink.dxf"
        os.link(source, alias)
        for output in (source, alias):
            assert run("--check-open", source, output).returncode != 0
            assert run("--check-open", source, base / "report.json", output).returncode != 0
            assert run("--roundtrip-test", source, output).returncode != 0
            assert source.read_bytes() == original
        report = base / "report.json"
        assert run("--check-open", source, report).returncode == 0
        assert json.loads(report.read_text(encoding="utf-8"))["success"]
        screenshot = base / "screen.png"
        assert run("--check-open", source, report, screenshot).returncode == 0
        assert screenshot.read_bytes().startswith(b"\x89PNG\r\n\x1a\n")
        assert run("--check-open", source, report, report).returncode != 0
        bad = base / "bad.dxf"
        bad.write_bytes(b"not a drawing")
        failure = base / "failure.json"
        assert run("--check-open", bad, failure).returncode != 0
        assert not json.loads(failure.read_text(encoding="utf-8"))["success"]
        assert bad.read_bytes() == b"not a drawing"
        step = base / "invalid.step"
        step.write_bytes(b"not a STEP model")
        assert run("--check-step", step, step).returncode != 0
        step_alias = base / "step-alias.step"
        os.link(step, step_alias)
        assert run("--check-step", step, step_alias).returncode != 0
        assert step.read_bytes() == b"not a STEP model"
        assert run("--check-step", step, base / "step.json").returncode != 0
        assert not (base / "step.json").exists()
        assert run("--unknown-command").returncode != 0


if __name__ == "__main__":
    main()
