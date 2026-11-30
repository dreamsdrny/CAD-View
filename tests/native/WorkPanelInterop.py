"""Independent WPNL coupon, through-break and A/B checks using ezdxf (development only)."""
import argparse
from pathlib import Path
from FpcMaterialInterop import check_csv, check_dxf
import ezdxf
from ezdxf import bbox

def check_breaks(path,row):
    document=ezdxf.readfile(path);model=document.modelspace()
    audit=document.audit();assert not audit.errors and not audit.fixes
    bands=[]
    for entity in model.query('LWPOLYLINE[layer=="WPNL_BREAK"]'):
        points=[(p[0],p[1]) for p in entity.get_points()]
        assert len(points)==2
        width=entity.dxf.const_width
        assert abs(width-float(row["中裁槽宽mm"]))<1e-6,(width,row["中裁槽宽mm"])
        (x1,y1),(x2,y2)=points
        bands.append((x1,y1-width/2,x2,y2+width/2) if abs(y1-y2)<1e-9 else (x1-width/2,y1,x2+width/2,y2))
    assert len(bands)==int(row["中裁水平线数"])+int(row["中裁垂直线数"])
    for band in bands:
        for entity in model.query('LWPOLYLINE[layer=="FPC_SET"]'):
            points=[(p[0],p[1]) for p in entity.get_points()]
            x=min(p[0] for p in points);y=min(p[1] for p in points);X=max(p[0] for p in points);Y=max(p[1] for p in points)
            assert band[2]<=x+1e-6 or X<=band[0]+1e-6 or band[3]<=y+1e-6 or Y<=band[1]+1e-6,(band,(x,y,X,Y))
        for entity in model.query('LWPOLYLINE[layer=="WPNL_COUPON"]'):
            points=[(p[0],p[1]) for p in entity.get_points()]
            x=min(p[0] for p in points);y=min(p[1] for p in points);X=max(p[0] for p in points);Y=max(p[1] for p in points)
            assert band[2]<=x+1e-6 or X<=band[0]+1e-6 or band[3]<=y+1e-6 or Y<=band[1]+1e-6,(band,(x,y,X,Y))
    pieces=(int(row["中裁水平线数"])+1)*(int(row["中裁垂直线数"])+1)
    assert pieces==int(row["中裁块数"])
    assert len(list(model.query('DIMENSION[layer=="WPNL_BREAK_DIM"]')))==len(bands)
    print(path.name,f"PASS: {len(bands)} verified break bands, {pieces} pieces")

parser = argparse.ArgumentParser()
parser.add_argument("base", type=Path)
args = parser.parse_args()
rows = check_csv(Path(str(args.base)+".csv"))
check_dxf(Path(str(args.base)+".dxf"), rows[0])
break_rows = check_csv(Path(str(args.base)+"-break.csv"))
check_breaks(Path(str(args.base)+"-break.dxf"), break_rows[0])
mixed = check_csv(Path(str(args.base)+"-ab.csv"))
assert any(int(row.get("B数量") or 0) for row in mixed)
labels = [e.dxf.text for e in ezdxf.readfile(Path(str(args.base)+"-ab.dxf")).modelspace().query('TEXT[layer=="FPC_INFO"]') if "PCS" in e.dxf.text and (" A [" in e.dxf.text or " B [" in e.dxf.text)]
a = sum(" A [" in text for text in labels)
b = sum(" B [" in text for text in labels)
assert a and b
row = next(row for row in mixed if int(row["A数量"]) == a and int(row["B数量"]) == b)
check_dxf(Path(str(args.base)+"-ab.dxf"), row)
stock = ezdxf.readfile(Path(str(args.base)+"-cut.dxf"))
audit = stock.audit()
assert not audit.errors and not audit.fixes
panels = [bbox.extents([e]) for e in stock.modelspace() if e.dxf.layer.startswith("CUT_WPNL_")]
outer = bbox.extents(list(stock.modelspace().query('*[layer=="CUT_STOCK"]')))
assert panels
for i, a in enumerate(panels):
    assert a.extmin.x >= 5-1e-6 and a.extmin.y >= 5-1e-6
    assert a.extmax.x <= outer.extmax.x-5+1e-6 and a.extmax.y <= outer.extmax.y-5+1e-6
    for b in panels[:i]:
        assert a.extmax.x+2 <= b.extmin.x+1e-6 or b.extmax.x+2 <= a.extmin.x+1e-6 or a.extmax.y+2 <= b.extmin.y+1e-6 or b.extmax.y+2 <= a.extmin.y+1e-6
print("WPNL→stock PASS: bounds, kerf and no-overlap independently checked")
