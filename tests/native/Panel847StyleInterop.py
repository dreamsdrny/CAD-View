"""Audit the generated 847 reference-style layout without using reference coordinates in search.

Source is the closed, millimetre PCS DXF; reference is used for comparison only.
Output must have 18 rigidly placed pieces, two slots per PCS and optionally one
separate visual-only reference contour per PCS. Uses independently sampled bulges.
"""
import argparse
import hashlib
import math
from pathlib import Path

import ezdxf
import numpy as np
from ezdxf import bbox
from Panel906Interop import area, clearance, inside, point_edge_distances, polygon


def rotation(angle):
    radians = math.radians(angle)
    return np.array([[math.cos(radians), -math.sin(radians)],
                     [math.sin(radians), math.cos(radians)]])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("reference", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    hashes = [hashlib.sha256(path.read_bytes()).digest() for path in (args.source, args.reference)]
    source, reference, result = [ezdxf.readfile(path) for path in (args.source, args.reference, args.output)]
    assert source.units == result.units == 4
    audit = result.audit()
    assert not audit.errors and not audit.fixes
    loops = list(source.modelspace().query("LWPOLYLINE"))
    assert len(loops) == 3
    original = max(loops, key=lambda e: abs(area(polygon(e))))
    original_points = np.array([(p[0], p[1]) for p in original.get_points()])
    original_bulges = np.array([p[4] for p in original.get_points()])
    source_slots = [np.array([(p[0], p[1]) for p in e.get_points()]) for e in loops if e is not original]
    model = result.modelspace()
    pcs = list(model.query('LWPOLYLINE[layer=="PANEL_PCS"]'))
    inner = list(model.query('LWPOLYLINE[layer=="PANEL_SLOT"]'))
    visual = list(model.query('LWPOLYLINE[layer=="PANEL_VISUAL_OFFSET_NOT_FOR_CUT"]'))
    warning = list(model.query('TEXT[layer=="PANEL_VISUAL_OFFSET_NOT_FOR_CUT"]'))
    assert len(pcs) == len(visual) == 18 and len(inner) == 36
    assert len(warning) == 1 and "NOT A CUTTING PATH" in warning[0].dxf.text
    frame = list(model.query('LWPOLYLINE[layer=="PANEL_FRAME"]'))
    assert len(frame) == 1
    fb = bbox.extents(frame)
    assert abs(fb.size.x-250) < 1e-6 and abs(fb.size.y-152.982423) < 1e-6
    transforms, polys, lows = [], [], []
    unmatched = inner[:]
    for entity in pcs:
        assert entity.closed
        vertices = np.array([(p[0], p[1]) for p in entity.get_points()])
        assert vertices.shape == original_points.shape
        assert np.allclose([p[4] for p in entity.get_points()], original_bulges, atol=1e-9, rtol=0)
        match = None
        for angle in (0, 180):
            r = rotation(angle)
            transformed = original_points @ r.T
            if np.allclose(vertices-vertices[0], transformed-transformed[0], atol=1e-6, rtol=0):
                match = (angle, r, vertices[0]-transformed[0])
                break
        assert match is not None, "unexpected rotation, mirror, scale or altered PCS"
        angle, r, translation = match
        poly = polygon(entity)
        low, high = np.min(poly, axis=0), np.max(poly, axis=0)
        assert low[0] >= 5-1e-6 and low[1] >= 5-1e-6
        assert high[0] <= 245+1e-6 and high[1] <= 147.982423+1e-6
        for slot in source_slots:
            expected = slot @ r.T + translation
            candidates = [s for s in unmatched if np.array([(p[0], p[1]) for p in s.get_points()]).shape == expected.shape
                          and np.allclose([(p[0], p[1]) for p in s.get_points()], expected, atol=1e-6, rtol=0)]
            assert len(candidates) == 1
            assert all(inside(p, poly) for p in expected)
            unmatched.remove(candidates[0])
        transforms.append(angle)
        polys.append(poly)
        lows.append(low)
    assert not unmatched
    assert transforms.count(0) == transforms.count(180) == 9
    order = np.argsort([p[0] for p in lows])
    assert all(transforms[a] != transforms[b] for a, b in zip(order, order[1:]))
    stagger = abs(lows[order[0]][1]-lows[order[1]][1])
    assert 25 < stagger < 28, stagger
    distance = min(clearance(a, b) for i, a in enumerate(polys) for b in polys[:i])
    assert distance >= 1.998, distance
    # Compare visual outlines against the requested 0.5 mm nominal offset;
    # these are NOT checked as cutter paths or physical clearances.
    unmatched_visual = visual[:]
    for poly in polys:
        low, high = np.min(poly, axis=0), np.max(poly, axis=0)
        candidates = []
        for e in unmatched_visual:
            vp = polygon(e)
            vlo, vhi = np.min(vp, axis=0), np.max(vp, axis=0)
            if np.allclose(vlo, low-0.5, atol=0.01, rtol=0) and np.allclose(vhi, high+0.5, atol=0.01, rtol=0):
                candidates.append((e, vp))
        assert len(candidates) == 1
        entity, vp = candidates[0]
        deviation = np.min(point_edge_distances(poly[:-1], vp[:-1], vp[1:]), axis=1)
        # QPainterPath's rounded joins are approximate and can be clipped around
        # concavities. This is only a visual check, not a cutter-offset guarantee.
        assert np.all((deviation >= 0.40) & (deviation <= 0.80)), (np.min(deviation), np.max(deviation))
        unmatched_visual.remove(entity)
    assert not unmatched_visual
    reference_boxes = []
    for e in reference.modelspace().query("INSERT"):
        if e.dxf.name == "232":
            b = bbox.extents(e.virtual_entities(), fast=False)
            reference_boxes.append((b.extmin.x, b.extmin.y, round(e.dxf.rotation) % 360))
    reference_boxes.sort()
    assert len(reference_boxes) == 18
    assert sum(e[2] == 0 for e in reference_boxes) == sum(e[2] == 180 for e in reference_boxes) == 9
    reference_stagger = abs(reference_boxes[0][1]-reference_boxes[1][1])
    assert abs(stagger-reference_stagger) < 2, (stagger, reference_stagger)
    assert [hashlib.sha256(path.read_bytes()).digest() for path in (args.source, args.reference)] == hashes
    print(f"PASS: 18 PCS / 36 slots / 18 non-cut visual offsets; gap {distance:.5f} mm; "
          f"stagger {stagger:.5f} mm vs reference {reference_stagger:.5f} mm; sources unchanged")


if __name__ == "__main__":
    main()
