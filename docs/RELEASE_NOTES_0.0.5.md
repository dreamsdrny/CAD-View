# CAD 0.0.5：外部参照 (XREF) + 出图命令 (PLOT)

## 外部参照
- **附着 XATTACH**：选择 DXF 作为只读参照，插入到锁定图层 `XREF:<名>`，可设插入点；不污染源文件。
- **拆离 XDETACH**：选择参照图层，移除其对象与图层（可撤销）。
- 菜单「文件→外部参照」+ 命令行 XATTACH/XDETACH。

## 出图
- **PLOT/PRINT** 命令直达「导出工程 PDF」设置（纸张 A4-A2/Letter/Legal、纵横向、比例 1:1/适合/自定义、页边距、彩色/线宽）。

## 验证
- 新增 `xrefLayerLockAndDetach` 单测（参照读写/锁定/只读/拆离）。
- CTest 17/17 通过。
- 交付：**`dist/CAD-0.0.5.exe`** 与 **`dist/CAD-0.0.5-Setup.exe`**（另有 `-Windows-x64.zip`）。