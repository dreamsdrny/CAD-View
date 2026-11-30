"""Generate independent ezdxf binary fixtures and audit native ASCII exports."""
import argparse
import hashlib
import subprocess
from pathlib import Path
import ezdxf


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("probe", type=Path)
    parser.add_argument("directory", type=Path)
    parser.add_argument("samples", type=Path, nargs="?")
    args = parser.parse_args()
    args.directory.mkdir(parents=True, exist_ok=True)
    for version in ("R12", "R2010", "R2018"):
        document = ezdxf.new(version)
        model = document.modelspace()
        model.add_line((1.25, -2.5), (7.5, 3.25))
        model.add_circle((10, 11), 2.5)
        model.add_text("TEST_BINARY", dxfattribs={"height": 2, "insert": (1, 3)})
        binary = args.directory / ("fixture-" + version + ".dxf")
        output = args.directory / ("output-" + version + ".dxf")
        document.saveas(binary, fmt="bin")
        source_hash = hashlib.sha256(binary.read_bytes()).digest()
        subprocess.run([str(args.probe), str(binary), str(output)], check=True)
        assert hashlib.sha256(binary.read_bytes()).digest() == source_hash
        result = ezdxf.readfile(output)
        audit = result.audit()
        assert not audit.errors and not audit.fixes, (audit.errors, audit.fixes)
        model = result.modelspace()
        line = list(model.query("LINE"))
        circle = list(model.query("CIRCLE"))
        text = list(model.query("TEXT"))
        assert len(line) == len(circle) == len(text) == 1
        assert tuple(line[0].dxf.start)[:2] == (1.25, -2.5)
        assert tuple(line[0].dxf.end)[:2] == (7.5, 3.25)
        assert circle[0].dxf.radius == 2.5
        assert text[0].dxf.text == "TEST_BINARY"
        print(version, "binary opened and ASCII copy independently audited")
    if args.samples:
        samples = args.samples
        for version in ("2000", "2018"):
            binary = samples / ("example_" + version + ".dxfb")
            if not binary.is_file():
                continue
            output = args.directory / ("libredwg-" + version + ".dxf")
            before = hashlib.sha256(binary.read_bytes()).digest()
            subprocess.run([str(args.probe), str(binary), str(output)], check=True)
            assert hashlib.sha256(binary.read_bytes()).digest() == before
            original = ezdxf.readfile(binary)
            generated = ezdxf.readfile(output)
            assert len(original.modelspace()) == len(generated.modelspace())
            audit = generated.audit()
            assert not audit.errors and not audit.fixes, (audit.errors, audit.fixes)
            print("LibreDWG", version, "binary fixture audited")


if __name__ == "__main__":
    main()
