"""Isolated STEP XDE reader: bounded assembly, colours and tessellation."""
import json
import math
import sys

from OCP.Bnd import Bnd_Box
from OCP.BRep import BRep_Tool
from OCP.BRepBndLib import BRepBndLib
from OCP.BRepCheck import BRepCheck_Analyzer
from OCP.BRepMesh import BRepMesh_IncrementalMesh
from OCP.IFSelect import IFSelect_RetDone
from OCP.Interface import Interface_Static
from OCP.STEPCAFControl import STEPCAFControl_Reader
from OCP.TCollection import TCollection_ExtendedString
from OCP.TDataStd import TDataStd_Name
from OCP.TDocStd import TDocStd_Document
from OCP.TopAbs import TopAbs_FACE, TopAbs_SOLID, TopAbs_REVERSED
from OCP.TopExp import TopExp_Explorer
from OCP.TopLoc import TopLoc_Location
from OCP.TopoDS import TopoDS
from OCP.XCAFDoc import XCAFDoc_DocumentTool
from OCP.XCAFPrs import (XCAFPrs, XCAFPrs_DocumentExplorer,
                         XCAFPrs_DocumentExplorerFlags_None,
                         XCAFPrs_IndexedDataMapOfShapeStyle)

MAX_TRIANGLES = 500000
MAX_FACES = 100000
MAX_NODES = 10000
MAX_DEPTH = 64
MAX_STYLES = 100000


def count_shapes(shape, kind):
    explorer = TopExp_Explorer(shape, kind)
    count = 0
    while explorer.More():
        count += 1
        if count > MAX_FACES:
            raise ValueError("模型面或实体数量超过限制")
        explorer.Next()
    return count


def bounds_of(shape):
    box = Bnd_Box()
    BRepBndLib.AddOptimal_s(shape, box, False, False)
    if box.IsVoid() or box.IsOpen():
        raise ValueError("模型包围范围为空或无界，无法确定高度")
    bounds = list(box.Get())
    if any(not math.isfinite(v) or abs(v) > 1e9 for v in bounds):
        raise ValueError("模型尺寸无效或超过范围")
    return bounds


def label_name(label):
    attribute = TDataStd_Name()
    if label.IsNull() or not label.FindAttribute(TDataStd_Name.GetID_s(), attribute):
        return ""
    return attribute.Get().ToExtString()[:1024]


def style_color(style):
    if not style.IsSetColorSurf():
        return None
    color = style.GetColorSurf()
    return [color.Red(), color.Green(), color.Blue()]


def read(path):
    reader = STEPCAFControl_Reader()
    reader.SetColorMode(True)
    reader.SetNameMode(True)
    reader.SetLayerMode(True)
    if not Interface_Static.SetCVal_s("xstep.cascade.unit", "MM"):
        raise ValueError("无法设置 STEP 输出单位为毫米")
    if reader.ReadFile(path) != IFSelect_RetDone:
        raise ValueError("STEP 文件无法解析")
    roots = reader.Reader().NbRootsForTransfer()
    doc = TDocStd_Document(TCollection_ExtendedString("MDTV-XCAF"))
    if not reader.Transfer(doc):
        raise ValueError("STEP 中没有可转换的三维模型")
    transferred = reader.Reader().NbShapes()
    shape = reader.Reader().OneShape()
    if shape.IsNull() or transferred <= 0:
        raise ValueError("STEP 模型为空")
    # NbShapes counts converted roots, not descendants in the assembly tree.
    if transferred > roots:
        raise ValueError("STEP 根节点转换统计不一致")
    bounds = bounds_of(shape)
    faces = count_shapes(shape, TopAbs_FACE)
    solids = count_shapes(shape, TopAbs_SOLID)
    valid = BRepCheck_Analyzer(shape).IsValid()
    diagonal = math.dist(bounds[:3], bounds[3:])
    deflection = max(0.01, min(1.0, diagonal * 0.001))
    shape_tool = XCAFDoc_DocumentTool.ShapeTool_s(doc.Main())
    explorer = XCAFPrs_DocumentExplorer(doc, XCAFPrs_DocumentExplorerFlags_None)
    nodes, triangles, stack = [], [], []
    missing = 0
    while explorer.More():
        current = explorer.Current()
        depth = explorer.CurrentDepth()
        if len(nodes) >= MAX_NODES or depth > MAX_DEPTH or depth > len(stack):
            raise ValueError("STEP 装配节点数量或层级超过限制")
        del stack[depth:]
        parent = stack[-1] if stack else -1
        node_id = len(nodes)
        name, definition = label_name(current.Label), label_name(current.RefLabel)
        node = {"name": name, "definition": definition, "parent": parent,
                "assembly": bool(current.IsAssembly), "bounds_mm": None,
                "first_triangle": len(triangles), "triangle_count": 0,
                "color": style_color(current.Style)}
        nodes.append(node)
        stack.append(node_id)
        if not current.IsAssembly:
            # RefLabel is the unlocated definition. Explorer.Location is the
            # complete accumulated instance location including all parents.
            local = shape_tool.GetShape_s(current.RefLabel)
            if local.IsNull():
                raise ValueError("STEP 装配对象的几何为空或为外部引用，无法安全显示")
            world = local.Moved(current.Location)
            node["bounds_mm"] = bounds_of(world)
            # Mesh the definition once; OpenCascade caches it across instances.
            mesher = BRepMesh_IncrementalMesh(local, deflection, False, 0.5, True)
            if not mesher.IsDone():
                raise ValueError("模型网格生成失败")
            styles = XCAFPrs_IndexedDataMapOfShapeStyle()
            XCAFPrs.CollectStyleSettings_s(current.RefLabel, TopLoc_Location(), styles)
            if styles.Extent() > MAX_STYLES:
                raise ValueError("STEP 面颜色数量超过限制")
            iterator = TopExp_Explorer(local, TopAbs_FACE)
            while iterator.More():
                face = TopoDS.Face_s(iterator.Current())
                location = TopLoc_Location()
                mesh = BRep_Tool.Triangulation_s(face, location)
                if not mesh:
                    missing += 1
                else:
                    if len(triangles) + mesh.NbTriangles() > MAX_TRIANGLES:
                        raise ValueError("模型三角面超过 500000，无法安全预览")
                    face_color = None
                    if styles.FindIndex(face):
                        face_color = style_color(styles.FindFromKey(face))
                    transform = current.Location.Multiplied(location).Transformation()
                    for i in range(1, mesh.NbTriangles() + 1):
                        indices = list(mesh.Triangle(i).Get())
                        if face.Orientation() == TopAbs_REVERSED:
                            indices[1], indices[2] = indices[2], indices[1]
                        triangle = []
                        for index in indices:
                            triangle.extend(mesh.Node(index).Transformed(transform).Coord())
                        triangles.append(triangle + [node_id] + (face_color or []))
                iterator.Next()
            node["triangle_count"] = len(triangles) - node["first_triangle"]
        explorer.Next()
    if not triangles:
        raise ValueError("没有可显示的实体表面；线框模型暂不支持")
    # Assemblies show a geometric union of descendants, not a fabricated part.
    for index in range(len(nodes) - 1, -1, -1):
        node = nodes[index]
        if node["parent"] < 0 or node["bounds_mm"] is None:
            continue
        parent = nodes[node["parent"]]
        if parent["bounds_mm"] is None:
            parent["bounds_mm"] = node["bounds_mm"][:]
        else:
            for axis in range(3):
                parent["bounds_mm"][axis] = min(parent["bounds_mm"][axis], node["bounds_mm"][axis])
                parent["bounds_mm"][axis + 3] = max(parent["bounds_mm"][axis + 3], node["bounds_mm"][axis + 3])
    return {"schema": 2, "ok": True, "bounds_mm": bounds, "valid": valid,
            "faces": faces, "solids": solids, "roots": roots,
            "transferred": transferred, "missing_faces": missing,
            "deflection_mm": deflection, "nodes": nodes, "triangles": triangles}


def main():
    if len(sys.argv) != 3:
        return 2
    try:
        result = read(sys.argv[1])
        with open(sys.argv[2], "w", encoding="utf-8", newline="\n") as output:
            json.dump(result, output, separators=(",", ":"), allow_nan=False)
        return 0
    except Exception as error:
        print(str(error), file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
