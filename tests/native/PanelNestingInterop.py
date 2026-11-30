"""Independent straight-outline audit of native pair + filler DXF fixtures."""
import argparse
import math
from pathlib import Path
import ezdxf


def area(points):
    origin = points[0]
    pts = [(x-origin[0], y-origin[1]) for x, y in points]
    return sum(a[0]*b[1]-b[0]*a[1] for a, b in zip(pts, pts[1:]+pts[:1]))/2


def projection(p, a, b):
    dx, dy = b[0]-a[0], b[1]-a[1]
    length = dx*dx+dy*dy
    t = 0 if not length else max(0, min(1, ((p[0]-a[0])*dx+(p[1]-a[1])*dy)/length))
    return a[0]+t*dx, a[1]+t*dy


def cross(a, b, c):
    return (b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0])


def segment_gap(a, b, c, d):
    ac, ad, ca, cb = cross(a, b, c), cross(a, b, d), cross(c, d, a), cross(c, d, b)
    if ac*ad < 0 and ca*cb < 0:
        return 0
    return min(math.dist(p, projection(p, u, v)) for p, u, v in ((a,c,d),(b,c,d),(c,a,b),(d,a,b)))


def inside(p, points):
    result = False
    for a, b in zip(points, points[1:]+points[:1]):
        if (a[1] > p[1]) != (b[1] > p[1]) and p[0] < (b[0]-a[0])*(p[1]-a[1])/(b[1]-a[1])+a[0]:
            result = not result
    return result


def check(path, minimum, require_single=False, expected_count=None):
    document = ezdxf.readfile(path)
    audit = document.audit()
    assert not audit.errors and not audit.fixes, (audit.errors, audit.fixes)
    assert document.units == 4
    model = document.modelspace()
    pcs = list(model.query('LWPOLYLINE[layer=="PANEL_PCS"]'))
    assert pcs
    if expected_count is not None:
        assert len(pcs) == expected_count, (path, len(pcs))
    polygons = []
    for entity in pcs:
        assert entity.closed
        assert all(abs(p[4]) < 1e-10 for p in entity.get_points()), "Fixture must be straight-outline"
        points = [(p[0], p[1]) for p in entity.get_points()]
        polygons.append(points)
    reference = area(polygons[0])
    assert reference > 0
    for points in polygons:
        assert math.isclose(area(points), reference, abs_tol=1e-6), "Scale/mirror/area mismatch"
    width, height = [d.get_measurement() for d in model.query('DIMENSION[layer=="PANEL_DIM_SET"]')]
    for i, points in enumerate(polygons):
        assert all(5-1e-6 <= x <= width-5+1e-6 and 5-1e-6 <= y <= height-5+1e-6 for x,y in points)
        for other in polygons[:i]:
            assert not inside(points[0], other) and not inside(other[0], points), "Contained PCS overlap"
            distance = min(segment_gap(a,b,c,d) for a,b in zip(points,points[1:]+points[:1]) for c,d in zip(other,other[1:]+other[:1]))
            assert distance >= minimum-1e-6, (path, i, distance)
    labels = list(model.query('TEXT[layer=="PANEL_PLACEMENT"]'))
    assert len(labels) == len(pcs)
    assert any("PAIR" in e.dxf.text for e in labels)
    if require_single:
        assert len(pcs) == 5
        assert any("SINGLE" in e.dxf.text for e in labels)
    for dimension in model.query("DIMENSION"):
        label = list(document.blocks[dimension.dxf.geometry].query("TEXT"))[0].dxf.text
        assert abs(float(label.split()[-1])-dimension.get_measurement()) <= 0.000501
    print(path.name, f"PASS: {len(pcs)} independent PCS, no mirror/overlap; gap and SET margins verified")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("base", type=Path)
    args = parser.parse_args()
    check(Path(str(args.base)+".dxf"), 0.2)
    check(Path(str(args.base)+"-fill.dxf"), 0.2, True)
    check(Path(str(args.base)+"-dense.dxf"), 0.5, expected_count=12)
    fused = ezdxf.readfile(Path(str(args.base)+"-fused.dxf"))
    audit = fused.audit()
    assert not audit.errors and not audit.fixes
    assert list(fused.modelspace().query('LWPOLYLINE[layer=="PANEL_FUSED"]'))


if __name__ == "__main__":
    main()
