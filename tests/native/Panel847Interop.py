"""Independent 847 source / spline / DXF panel audit. Reference is benchmark only."""
import argparse
import hashlib
import math
from pathlib import Path

import ezdxf
import numpy as np
from ezdxf import bbox
from ezdxf.math import BSpline

from Panel906Interop import area, clearance, inside, point_edge_distances, polygon


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("reference", type=Path)
    parser.add_argument("prefix", type=Path)
    args = parser.parse_args()
    files = (args.source, args.reference)
    hashes = [hashlib.sha256(p.read_bytes()).hexdigest() for p in files]
    source, reference = [ezdxf.readfile(p) for p in files]
    assert source.units == 1
    detected = ezdxf.readfile(str(args.prefix)+"-contours.dxf")
    approximate = ezdxf.readfile(str(args.prefix)+"-splines.dxf")
    # Verify every source spline independently against the generated open
    # approximation. The reference DXF never enters the calculation.
    curves = list(source.modelspace().query("SPLINE"))
    edges = list(approximate.modelspace().query("LWPOLYLINE"))
    assert len(curves) == len(edges) == 21
    worst = 0
    for spline in curves:
        curve = BSpline(spline.control_points, order=spline.dxf.degree+1, knots=spline.knots,
                        weights=spline.weights if spline.weights else None)
        samples = np.array([(p.x*25.4, p.y*25.4) for p in curve.flattening(distance=0.000001/25.4, segments=8)])
        def endpoint_error(edge):
            vertices = np.array([(p[0], p[1]) for p in edge.get_points()])
            return min(np.linalg.norm(vertices[0]-samples[0])+np.linalg.norm(vertices[-1]-samples[-1]),
                       np.linalg.norm(vertices[-1]-samples[0])+np.linalg.norm(vertices[0]-samples[-1]))
        edge = min(edges, key=endpoint_error)
        assert endpoint_error(edge) < 1e-7
        vertices = np.array([(p[0], p[1]) for p in edge.get_points()])
        worst = max(worst, np.max(np.min(point_edge_distances(samples, vertices[:-1], vertices[1:]), axis=1)))
        edges.remove(edge)
    assert worst <= 0.000501, worst

    original = max(detected.modelspace().query("LWPOLYLINE"), key=lambda e: abs(area(polygon(e))))
    original_poly = polygon(original)
    original_vertices = np.array([(p[0], p[1]) for p in original.get_points()])
    original_slots = [e for e in detected.modelspace().query("LWPOLYLINE") if e is not original]
    assert len(original_slots) == 2
    slot_vertices = [np.array([(p[0], p[1]) for p in e.get_points()]) for e in original_slots]
    bulges = np.array([p[4] for p in original.get_points()])
    for suffix in ("-auto.dxf", "-ui.dxf", "-18pcs.dxf", "-18pcs-ui.dxf"):
        target = Path(str(args.prefix)+suffix)
        if not target.exists():
            continue
        result = ezdxf.readfile(target); audit = result.audit()
        assert not audit.errors and not audit.fixes
        assert result.units == 4
        model = result.modelspace()
        pcs = list(model.query('LWPOLYLINE[layer=="PANEL_PCS"]'))
        holes = list(model.query('LWPOLYLINE[layer=="PANEL_SLOT"]'))
        staggered = "18pcs" in suffix
        count, width, height = (18, 250, 152.982423) if staggered else (10, 155, 154)
        assert len(pcs) == count and len(holes) == count*2
        polygons, transforms = [], []
        for e in pcs:
            v = np.array([(p[0], p[1]) for p in e.get_points()])
            assert e.closed and len(v) == len(original_vertices)
            assert np.allclose([p[4] for p in e.get_points()], bulges, atol=1e-10, rtol=0)
            matching = None
            for angle in (0, 90, 180, 270):
                a = math.radians(angle); r = np.array([[math.cos(a), -math.sin(a)], [math.sin(a), math.cos(a)]])
                rotated = original_vertices @ r.T
                if np.allclose(v-v[0], rotated-rotated[0], atol=1e-7, rtol=0):
                    matching = (r, v[0]-rotated[0])
                    break
            assert matching is not None, "unapproved mirror, scale or geometry change"
            poly = polygon(e); low, high = np.min(poly, axis=0), np.max(poly, axis=0)
            assert low[0]>=5-1e-6 and low[1]>=5-1e-6 and high[0]<=width-5+1e-6 and high[1]<=height-5+1e-6
            assert abs(area(poly)-area(original_poly)) < 0.005
            polygons.append(poly)
            transforms.append(matching)
        unmatched = holes[:]
        for poly, (rotation, translation) in zip(polygons, transforms):
            for slot in slot_vertices:
                expected = slot @ rotation.T + translation
                matched = None
                for candidate in unmatched:
                    vertices = np.array([(p[0], p[1]) for p in candidate.get_points()])
                    if vertices.shape == expected.shape and np.allclose(vertices, expected, atol=1e-7, rtol=0):
                        matched = candidate
                        break
                assert matched is not None, "slot not transformed with its PCS"
                assert all(inside(p, poly) for p in expected), "slot outside PCS"
                unmatched.remove(matched)
        assert not unmatched
        frame = list(model.query('LWPOLYLINE[layer=="PANEL_FRAME"]'))
        assert len(frame)==1
        frame_bounds = bbox.extents(frame)
        assert abs(frame_bounds.size.x-width)<1e-7 and abs(frame_bounds.size.y-height)<1e-7
        if staggered:
            angles = [round(math.degrees(math.atan2(r[1, 0], r[0, 0]))) % 360 for r, _ in transforms]
            assert angles.count(0) == angles.count(180) == 9
            ordered = sorted(zip(pcs, angles), key=lambda item: min(p[0] for p in item[0].get_points()))
            assert all(a[1] != b[1] for a, b in zip(ordered, ordered[1:]))
        distance = min(clearance(a, b) for i, a in enumerate(polygons) for b in polygons[:i])
        # Arc and spline sampling error is under 0.001 mm per outline.
        assert distance >= 1.998, distance
        print(f"PASS {target.name}: {width}×{height} mm, {count} PCS, {count*2} slots, sampled clearance {distance:.5f} mm, no crossing/containment, rigid copies and margins")
    inserts = [e for e in reference.modelspace().query("INSERT") if e.dxf.name=="232"]
    assert len(inserts)==18
    print(f"Reference only: {len(inserts)} PCS inserts, rotations {[sum(round(e.dxf.rotation)%360==a for e in inserts) for a in (0,180)]}.")
    assert [hashlib.sha256(p.read_bytes()).hexdigest() for p in files] == hashes
    print(f"Worst sampled source spline deviation {worst:.6f} mm; originals unchanged.")


if __name__ == "__main__":
    main()
