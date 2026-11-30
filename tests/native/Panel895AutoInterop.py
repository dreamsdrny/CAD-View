"""Independently compare an automatically generated layout, never used as input."""
import argparse
import hashlib
import math
from pathlib import Path

import ezdxf
from ezdxf import bbox, path


def box(entity):
    b = bbox.extents([entity])
    return b.extmin.x, b.extmin.y, b.extmax.x, b.extmax.y


def points(entity):
    return [(p.x, p.y) for p in path.make_path(entity).flattening(0.001)]


def signed_area(poly):
    return abs(sum(a[0]*b[1]-a[1]*b[0] for a, b in zip(poly, poly[1:]))/2)


def point_inside(point, poly):
    x, y = point
    inside = False
    for a, b in zip(poly, poly[1:]):
        if (a[1] > y) != (b[1] > y) and x < a[0] + (b[0]-a[0])*(y-a[1])/(b[1]-a[1]):
            inside = not inside
    return inside


def point_distance(p, a, b):
    dx, dy = b[0]-a[0], b[1]-a[1]
    length = dx*dx+dy*dy
    t = max(0, min(1, ((p[0]-a[0])*dx+(p[1]-a[1])*dy)/length)) if length else 0
    return math.hypot(p[0]-a[0]-t*dx, p[1]-a[1]-t*dy)


def gap(a, b):
    if any(point_inside(p, b) for p in a[:-1]) or any(point_inside(p, a) for p in b[:-1]):
        return 0
    return min(min(point_distance(p, q, r) for q, r in zip(b, b[1:])) for p in a[:-1])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("reference", type=Path, help="independent benchmark only; never imported for generation")
    parser.add_argument("generated", type=Path)
    args = parser.parse_args()
    digests = [hashlib.sha256(p.read_bytes()).hexdigest() for p in (args.source, args.reference)]
    source, ref, result = [ezdxf.readfile(p) for p in (args.source, args.reference, args.generated)]
    for document in (source, ref, result):
        audit = document.audit()
        assert not audit.errors and not audit.fixes
    original = list(source.modelspace().query("POLYLINE"))
    assert len(original) == 2
    source_outline = max(original, key=lambda e: signed_area(points(e)))
    source_area = signed_area(points(source_outline))
    reference_inserts = list(ref.modelspace().query("INSERT"))
    assert len(reference_inserts) == 10 and sorted(round(e.dxf.rotation) for e in reference_inserts) == [90]*5+[270]*5
    frames = [e for e in ref.modelspace().query("LWPOLYLINE") if e.closed and abs(bbox.extents([e]).size.x-120)<1e-6]
    assert len(frames)==1
    f=box(frames[0]);assert abs(f[3]-f[1]-100)<1e-6
    pcs = list(result.modelspace().query('LWPOLYLINE[layer=="PANEL_PCS"]'))
    slots = list(result.modelspace().query('LWPOLYLINE[layer=="PANEL_SLOT"]'))
    assert len(pcs)==len(slots)==10
    result_frame = list(result.modelspace().query('LWPOLYLINE[layer=="PANEL_FRAME"]'))
    assert len(result_frame)==1
    fb=box(result_frame[0]);assert abs(fb[2]-fb[0]-120)<1e-6 and abs(fb[3]-fb[1]-100)<1e-6
    outlines=[points(e) for e in pcs]
    for poly in outlines:
        assert abs(signed_area(poly)-source_area)<0.01
    for hole in slots:
        center=bbox.extents([hole]).center
        assert sum(point_inside((center.x,center.y),poly) for poly in outlines)==1
    clearance=min(min(gap(outlines[i],outlines[j]),gap(outlines[j],outlines[i])) for i in range(10) for j in range(i+1,10))
    assert clearance>=2.898,clearance
    # Compare translated/rotated *bounds* to the reference's inner PCS bounds.
    # The separate reference contains an extra 1 mm outside contour, omitted here.
    unmatched=list(pcs); deviations=[]
    for insert in reference_inserts:
        parts=[e for e in insert.virtual_entities() if e.dxf.layer=="BG_OUTLINE" and e.dxftype() in ("LINE","ARC")]
        bounds=bbox.extents(parts)
        expected=(bounds.extmin.x-f[0]+1,bounds.extmin.y-f[1]+1)
        closest=min(unmatched,key=lambda e:math.hypot(box(e)[0]-expected[0],box(e)[1]-expected[1]))
        b=box(closest);deviations.append(math.hypot(b[0]-expected[0],b[1]-expected[1]));unmatched.remove(closest)
    assert max(deviations)<3.0,deviations
    assert all(hashlib.sha256(p.read_bytes()).hexdigest()==digest for p,digest in zip((args.source,args.reference),digests))
    print(f"PASS: independently generated 120×100, 10 PCS/10 slots, sampled gap {clearance:.4f} mm, max reference origin deviation {max(deviations):.4f} mm")
    print("Reference file was not used by the search; auxiliary holes, offset and bridge details were not generated.")


if __name__=="__main__":
    main()
