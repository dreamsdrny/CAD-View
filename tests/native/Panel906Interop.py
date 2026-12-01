"""Independent audit: reference is a benchmark, never an input to the search.

Generate fixtures using CAD_TEST_PANEL_SOURCE_906 / CAD_TEST_PANEL_OUT_906
and cad_panel_tests actual906OffsetPairNoReference, then pass this script the
original DXF, supplier reference DXF and the fixture prefix.
"""
import argparse
import hashlib
import math
from pathlib import Path

import ezdxf
import numpy as np
from ezdxf import bbox, math as dxfmath


def polygon(entity):
    # Sample actual bulge arcs, not the cubic-Bezier DXF path approximation:
    # the latter introduces an additional, radius-dependent shape error.
    vertices = list(entity.get_points())
    points = []
    for a, b in zip(vertices, vertices[1:]+vertices[:1]):
        if abs(a[4]) < 1e-12:
            points.append((a[0], a[1]))
            continue
        theta = 4*math.atan(a[4])
        center, _, _, radius = dxfmath.bulge_to_arc(a[:2], b[:2], a[4])
        start = math.atan2(a[1]-center.y, a[0]-center.x)
        segments = max(2, math.ceil(abs(theta)/(2*math.acos(max(-1, 1-0.0005/radius)))))
        points.extend((center.x+radius*math.cos(start+theta*i/segments), center.y+radius*math.sin(start+theta*i/segments)) for i in range(segments))
    points = np.array(points)
    if not np.allclose(points[0], points[-1], atol=1e-9, rtol=0):
        points = np.vstack((points, points[0]))
    return points


def cross(a, b):
    return a[..., 0]*b[..., 1]-a[..., 1]*b[..., 0]


def area(points):
    points = points-points[0]
    return np.sum(cross(points[:-1], points[1:]))/2


def point_edge_distances(points, starts, ends):
    edges = ends-starts
    delta = points[:, None, :]-starts[None, :, :]
    length = np.sum(edges*edges, axis=1)
    t = np.clip(np.sum(delta*edges[None, :, :], axis=2)/np.maximum(length, 1e-30), 0, 1)
    return np.sqrt(np.sum((delta-t[..., None]*edges[None, :, :])**2, axis=2))


def inside(point, poly):
    a, b = poly[:-1], poly[1:]
    mask = (a[:, 1] > point[1]) != (b[:, 1] > point[1])
    return np.count_nonzero(point[0] < a[mask, 0]+(point[1]-a[mask, 1])*(b[mask, 0]-a[mask, 0])/(b[mask, 1]-a[mask, 1])) % 2 == 1


def clearance(first, second):
    a, b, c, d = first[:-1], first[1:], second[:-1], second[1:]
    ab, cd = b-a, d-c
    ac, ad = c[None, :, :]-a[:, None, :], d[None, :, :]-a[:, None, :]
    ca, cb = -ac, b[:, None, :]-c[None, :, :]
    assert not np.any((cross(ab[:, None, :], ac)*cross(ab[:, None, :], ad) < -1e-18)
                      & (cross(cd[None, :, :], ca)*cross(cd[None, :, :], cb) < -1e-18)), "crossing PCS edges"
    assert not inside(a[0], second) and not inside(c[0], first), "contained PCS"
    return min(np.min(point_edge_distances(a, c, d)), np.min(point_edge_distances(c, a, b)))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("reference", type=Path)
    parser.add_argument("prefix", type=Path)
    args = parser.parse_args()
    originals = [args.source, args.reference]
    digests = [hashlib.sha256(p.read_bytes()).hexdigest() for p in originals]
    source, reference = [ezdxf.readfile(p) for p in originals]
    detected = ezdxf.readfile(str(args.prefix)+"-contours.dxf")
    outline = next(iter(detected.modelspace().query("LWPOLYLINE")))
    points = polygon(outline)
    # Confirm the independently read original line/arc geometry actually supports
    # the detected outer contour. The original is in inches, outputs are mm.
    assert source.units == 1
    starts, ends = [], []
    for e in source.modelspace().query("LINE ARC"):
        if e.dxftype() == "LINE":
            sampled = np.array([(e.dxf.start.x*25.4, e.dxf.start.y*25.4), (e.dxf.end.x*25.4, e.dxf.end.y*25.4)])
        else:
            radius = e.dxf.radius*25.4
            start = math.radians(e.dxf.start_angle)
            sweep = math.radians((e.dxf.end_angle-e.dxf.start_angle) % 360)
            n = max(2, math.ceil(sweep/(2*math.acos(max(-1, 1-0.0001/radius)))))
            sampled = np.array([(e.dxf.center.x*25.4+radius*math.cos(start+sweep*i/n), e.dxf.center.y*25.4+radius*math.sin(start+sweep*i/n)) for i in range(n+1)])
        starts.extend(sampled[:-1]); ends.extend(sampled[1:])
    error = np.max(np.min(point_edge_distances(points, np.array(starts), np.array(ends)), axis=1))
    assert error < 0.003, error
    original_vertices = np.array([(p[0], p[1]) for p in outline.get_points()])
    original_bulges = np.array([p[4] for p in outline.get_points()])
    for suffix, count, minimum in [("pair", 2, 2.9), ("set", 4, 2.5), ("auto", 4, 2.5)]:
        generated = ezdxf.readfile(str(args.prefix)+f"-{suffix}.dxf")
        audit = generated.audit()
        assert not audit.errors and not audit.fixes
        assert generated.units == 4
        pcs = list(generated.modelspace().query('LWPOLYLINE[layer=="PANEL_PCS"]'))
        assert len(pcs) == count, (suffix, len(pcs))
        frame = list(generated.modelspace().query('LWPOLYLINE[layer=="PANEL_FRAME"]'))
        assert len(frame) == 1
        fb = bbox.extents(frame)
        polygons = []
        origins = []
        for e in pcs:
            assert e.closed
            vertices = np.array([(p[0], p[1]) for p in e.get_points()])
            assert len(vertices) == len(original_vertices)
            assert np.allclose([p[4] for p in e.get_points()], original_bulges, atol=1e-10, rtol=0), "bulges changed"
            # Preserve the exact original vertex order under a right-angle rigid
            # transform: no scaling, mirroring, simplification or curve changes.
            matched = False
            for angle in (0, 90, 180, 270):
                r = math.radians(angle)
                rotation = np.array([[math.cos(r), -math.sin(r)], [math.sin(r), math.cos(r)]])
                rotated = original_vertices @ rotation.T
                matched |= np.allclose(vertices-vertices[0], rotated-rotated[0], atol=1e-7, rtol=0)
            assert matched, "PCS differs from original geometry"
            poly = polygon(e)
            assert abs(area(poly)-area(points)) < 0.005
            low, high = np.min(poly, axis=0), np.max(poly, axis=0)
            origins.append(tuple(low))
            assert low[0] >= 5-1e-7 and low[1] >= 5-1e-7
            assert high[0] <= fb.extmax.x-5+1e-7 and high[1] <= fb.extmax.y-5+1e-7
            polygons.append(poly)
        gap = min(clearance(a, b) for i, a in enumerate(polygons) for b in polygons[:i])
        assert gap >= minimum-0.002, gap
        assert any(abs(a[0]-b[0]) > 1 and abs(a[1]-b[1]) > 1 for i, a in enumerate(origins) for b in origins[:i])
        if suffix != "pair":
            assert abs(fb.size.x-91.64682) < 1e-7 and abs(fb.size.y-182.539585) < 1e-7
        print(f"PASS {suffix}: {count} PCS, sampled gap {gap:.5f} mm; rigid transforms, bulges, margins and DXF audit verified")
    reference_pcs = [e for e in reference.modelspace().query("POLYLINE") if e.is_closed]
    assert len(reference_pcs) == 4
    rb = bbox.extents([reference_pcs[0]])
    size = np.max(points, axis=0)-np.min(points, axis=0)
    print(f"Benchmark only: reference has 4 expanded contours ({rb.size.x:.4f} x {rb.size.y:.4f}); sampled original PCS {size[0]:.4f} x {size[1]:.4f} mm")
    assert [hashlib.sha256(p.read_bytes()).hexdigest() for p in originals] == digests
    print(f"Original boundary support error {error:.6f} mm; original/reference files unchanged.")


if __name__ == "__main__":
    main()
