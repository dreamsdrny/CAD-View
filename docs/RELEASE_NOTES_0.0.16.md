# CAD 0.0.16 发布说明

## 修复：S-850-000900 建议拼版 DXF 中箭头（SOLID/HATCH 预览）无法选择/旋转/移动
- 原因：箭头等 SOLID/TRACE/图案 HATCH 导入为**只读预览**实体（`readOnly=true`, `sourceKey=…/preview`），`editable()` 排除只读对象，导致选中后移动/旋转/缩放/镜像/夹点全部不可用；保存时也不允许把只读预览写成新图元。
- 修复：
  - 新增 `Document::transformable()`：顶层只读预览几何（SOLID/HATCH/多段线等，排除文字/标注）允许选择与几何变换；`selected(...,editableOnly)`、Move/Copy/Mirror、夹点、属性编辑均接入。
  - `Document::commit()` **实体化**：被变换的只读预览转为普通实体（清除只读与 sourceKey），原顶层源记录记入 `deletedSources`，保存时写出新几何、删除原记录；数组/镜像复制出的副本自动去只读。
  - `DxfAdapter` 新增 **SOLID 写出**（`Kind::Hatch` → DXF SOLID，含 10/11/12/13 交叉顺序还原），并允许非只读 Hatch 作为新增图元保存；图案 HATCH 实体化后按闭合多段线写出。
  - 夹点编辑支持 Hatch 顶点。
- 回归 `readOnlyPreviewGeometryTransformsAndSaves`：SOLID 箭头移动后保存往返为新几何且仅一条实体。

## 验证
- CTest 16/16 通过（Core 66、UI 100 通过 / 24 实图门控跳过）。
- 产物：`dist/CAD-0.0.16.exe` 等；按需求复制单文件为 **`dist/CAD-0.0.1.exe`**。
