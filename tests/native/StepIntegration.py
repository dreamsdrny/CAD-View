"""Independent real OCCT box fixture and production STEP helper validation."""
import json
import os
from pathlib import Path
import subprocess
import sys
from OCP.BRepPrimAPI import BRepPrimAPI_MakeBox
from OCP.STEPControl import STEPControl_Writer, STEPControl_AsIs
from OCP.Interface import Interface_Static
from OCP.TCollection import TCollection_ExtendedString
from OCP.TDataStd import TDataStd_Name
from OCP.TDocStd import TDocStd_Document
from OCP.STEPCAFControl import STEPCAFControl_Writer
from OCP.XCAFDoc import XCAFDoc_DocumentTool, XCAFDoc_ColorSurf
from OCP.Quantity import Quantity_Color, Quantity_TOC_RGB
from OCP.TopLoc import TopLoc_Location
from OCP.TopExp import TopExp_Explorer
from OCP.TopAbs import TopAbs_FACE
from OCP.gp import gp_Trsf, gp_Vec


def make_assembly(path):
    doc = TDocStd_Document(TCollection_ExtendedString("MDTV-XCAF"))
    shapes = XCAFDoc_DocumentTool.ShapeTool_s(doc.Main())
    colors = XCAFDoc_DocumentTool.ColorTool_s(doc.Main())
    root = shapes.NewShape()
    TDataStd_Name.Set_s(root, TCollection_ExtendedString("BoardAssembly"))
    box_shape = BRepPrimAPI_MakeBox(2, 3, 4).Shape()
    box = shapes.AddShape(box_shape, False)
    TDataStd_Name.Set_s(box, TCollection_ExtendedString("Package"))
    colors.SetColor(box, Quantity_Color(1, 0, 0, Quantity_TOC_RGB), XCAFDoc_ColorSurf)
    face = TopExp_Explorer(box_shape, TopAbs_FACE).Current()
    face_label = shapes.AddSubShape(box, face)
    colors.SetColor(face_label, Quantity_Color(0, 0, 1, Quantity_TOC_RGB), XCAFDoc_ColorSurf)
    sub = shapes.NewShape()
    TDataStd_Name.Set_s(sub, TCollection_ExtendedString("SubAssembly"))
    transform = gp_Trsf(); transform.SetTranslation(gp_Vec(3, 0, 2))
    nested = shapes.AddComponent(sub, box, TopLoc_Location(transform))
    TDataStd_Name.Set_s(nested, TCollection_ExtendedString("R1"))
    transform = gp_Trsf(); transform.SetTranslation(gp_Vec(10, 20, 30))
    nested_sub = shapes.AddComponent(root, sub, TopLoc_Location(transform))
    TDataStd_Name.Set_s(nested_sub, TCollection_ExtendedString("SubInstance"))
    transform = gp_Trsf(); transform.SetTranslation(gp_Vec(-10, -20, -30))
    instance = shapes.AddComponent(root, box, TopLoc_Location(transform))
    TDataStd_Name.Set_s(instance, TCollection_ExtendedString("R2"))
    shapes.UpdateAssemblies()
    writer = STEPCAFControl_Writer(); writer.SetColorMode(True); writer.SetNameMode(True)
    assert writer.Transfer(doc) and str(writer.Write(str(path))).endswith("IFSelect_RetDone")


def main():
    exe = Path(sys.argv[1]).resolve()
    directory = Path(sys.argv[2]).resolve()
    directory.mkdir(parents=True, exist_ok=True)
    source = directory / "height-3mm.step"
    report = directory / "height-report.json"
    writer = STEPControl_Writer()
    writer.Transfer(BRepPrimAPI_MakeBox(20, 10, 3).Shape(), STEPControl_AsIs)
    writer.Write(str(source))
    original = source.read_bytes()
    env = os.environ.copy()
    env["QT_QPA_PLATFORM"] = "offscreen"
    subprocess.run([str(exe), "--check-step", str(source), str(report)], env=env, check=True, timeout=120)
    result = json.loads(report.read_text(encoding="utf-8"))
    assert result["success"] and result["valid"]
    assert abs(result["height_mm"] - 3) < 1e-6, result
    assert result["solids"] >= 1 and result["triangles"] > 0
    assert source.read_bytes() == original
    # Existing reports and filesystem aliases must never replace the model.
    assert subprocess.run([str(exe), "--check-step", str(source), str(source)], env=env, timeout=15).returncode != 0
    assert source.read_bytes() == original
    inches = directory / "height-inches.step"
    inch_report = directory / "height-inches-report.json"
    assert Interface_Static.SetCVal_s("write.step.unit", "INCH")
    writer = STEPControl_Writer()
    writer.Transfer(BRepPrimAPI_MakeBox(20, 10, 3).Shape(), STEPControl_AsIs)
    writer.Write(str(inches))
    subprocess.run([str(exe), "--check-step", str(inches), str(inch_report)], env=env, check=True, timeout=120)
    inch_result = json.loads(inch_report.read_text(encoding="utf-8"))
    # This OCCT writer encodes the 3-unit box as 3 inches in this fixture.
    assert abs(inch_result["height_mm"] - 76.2) < 1e-5, inch_result
    assert Interface_Static.SetCVal_s("write.step.unit", "MM")
    assembly = directory / "named-colored-assembly.step"
    make_assembly(assembly)
    source_bytes = assembly.read_bytes()
    helper = exe.parent / "tools" / "step-v2" / "cad-step-reader.exe"
    data_path = directory / "assembly-data.json"
    subprocess.run([str(helper), str(assembly), str(data_path)], env=env, check=True, timeout=120)
    data = json.loads(data_path.read_text(encoding="utf-8"))
    parts = {node["name"]: node for node in data["nodes"]}
    for name in ("R1", "R2"):
        assert name in parts, parts.keys()
        assert parts[name]["definition"] == "Package"
        color = parts[name]["color"]
        assert color is not None and color[0] > 0.99 and color[1] < 0.01 and color[2] < 0.01
        assert abs(parts[name]["bounds_mm"][5] - parts[name]["bounds_mm"][2] - 4) < 1e-6
        start = parts[name]["first_triangle"]
        triangles = data["triangles"][start:start + parts[name]["triangle_count"]]
        assert triangles
        for axis in range(3):
            assert abs(min(t[k * 3 + axis] for t in triangles for k in range(3)) - parts[name]["bounds_mm"][axis]) < 1e-6
            assert abs(max(t[k * 3 + axis] for t in triangles for k in range(3)) - parts[name]["bounds_mm"][axis + 3]) < 1e-6
        assert any(len(t) == 13 and t[10] < 0.01 and t[11] < 0.01 and t[12] > 0.99 for t in triangles), "face colour missing"
    assert abs(parts["R1"]["bounds_mm"][0] - 13) < 1e-6
    assert abs(parts["R1"]["bounds_mm"][2] - 32) < 1e-6
    assert abs(parts["R2"]["bounds_mm"][0] + 10) < 1e-6
    assert parts["R1"]["parent"] != parts["R2"]["parent"]
    assert assembly.read_bytes() == source_bytes
    invalid = directory / "invalid.step"
    invalid.write_text("not a STEP model", encoding="ascii")
    bad_report = directory / "invalid-report.json"
    if bad_report.exists():
        bad_report.unlink()
    failed = subprocess.run([str(exe), "--check-step", str(invalid), str(bad_report)], env=env, timeout=120)
    assert failed.returncode != 0 and not bad_report.exists()
    print("STEP box: 20 × 10 × 3 mm, height and source preservation verified")


if __name__ == "__main__":
    main()
