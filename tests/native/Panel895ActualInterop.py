"""Independent geometry audit for the S-860-000895 reference workflow."""
import argparse
import hashlib
import math
from pathlib import Path

import ezdxf
from ezdxf import bbox, path


def box(entity):
    b = bbox.extents([entity])
    return (b.extmin.x, b.extmin.y, b.extmax.x, b.extmax.y)


def sampled(entity):
    return [(p.x, p.y) for p in path.make_path(entity).flattening(0.001)]


def distance_to_segments(point, polygon):
    x, y = point
    best = float("inf")
    for a, b in zip(polygon, polygon[1:]):
        dx, dy = b[0] - a[0], b[1] - a[1]
        length = dx * dx + dy * dy
        t = max(0, min(1, ((x - a[0]) * dx + (y - a[1]) * dy) / length)) if length else 0
        best = min(best, math.hypot(x - a[0] - t * dx, y - a[1] - t * dy))
    return best


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("reference", type=Path)
    parser.add_argument("generated", type=Path)
    args = parser.parse_args()
    hashes = [hashlib.sha256(p.read_bytes()).hexdigest() for p in (args.source, args.reference)]
    source, reference, generated = [ezdxf.readfile(p) for p in (args.source, args.reference, args.generated)]
    for document in (source, reference, generated):
        audit = document.audit()
        assert not audit.errors and not audit.fixes
    src = list(source.modelspace().query("POLYLINE"))
    assert len(src) == 2
    inserts = list(reference.modelspace().query("INSERT"))
    assert len(inserts) == 10 and sorted(round(e.dxf.rotation) for e in inserts) == [90]*5+[270]*5
    frames = [e for e in reference.modelspace().query("LWPOLYLINE") if e.closed and abs(bbox.extents([e]).size.x - 120) < 1e-6]
    assert len(frames) == 1
    frame = box(frames[0]); assert abs(frame[3]-frame[1]-100)<1e-6
    pcs = list(generated.modelspace().query('LWPOLYLINE[layer=="PANEL_PCS"]'))
    slots = list(generated.modelspace().query('LWPOLYLINE[layer=="PANEL_SLOT"]'))
    assert len(pcs) == len(slots) == 10
    assert len(generated.modelspace().query('CIRCLE[layer=="PANEL_TOOLING"]')) == 5
    assert len(generated.modelspace().query('CIRCLE[layer=="PANEL_FIDUCIAL"]')) == 4
    assert len(generated.modelspace().query('LWPOLYLINE[layer=="PANEL_MARK"]')) == 2
    unmatched = pcs[:]
    for insert in inserts:
        # The reference contains an additional 1 mm outer offset around the
        # PCS. Compare origins approximately; do not call them exact matches.
        local = [e for e in insert.virtual_entities() if e.dxf.layer == "BG_OUTLINE" and e.dxftype() in ("LINE", "ARC")]
        combined = bbox.extents(local)
        expected = (combined.extmin.x - frame[0] + 1, combined.extmin.y - frame[1] + 1)
        candidate = min(unmatched, key=lambda e: math.hypot(box(e)[0]-expected[0], box(e)[1]-expected[1]))
        actual = box(candidate)
        assert math.hypot(actual[0]-expected[0], actual[1]-expected[1]) < 0.02
        unmatched.remove(candidate)
    outlines = [sampled(e) for e in pcs]
    min_gap = min(min(distance_to_segments(p, outlines[j]) for p in outlines[i])
                  for i in range(10) for j in range(i+1, 10))
    assert min_gap >= 0.198, min_gap  # 0.001 mm flattening on each contour
    assert all(hashlib.sha256(p.read_bytes()).hexdigest() == digest
               for p, digest in zip((args.source, args.reference), hashes))
    print(f"PASS: 120x100, 10 PCS, 10 slots, 11 auxiliary features; sampled PCS gap {min_gap:.4f} mm; source hashes unchanged")
    print("Reference offset, bridges, HATCH and wiring are not reproduced by this audit.")


if __name__ == "__main__":
    main()
