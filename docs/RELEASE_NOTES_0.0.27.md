# CAD 0.0.27：DWG 打开后可编辑（解锁源图层）

- 打开 .dwg 后与 DXF 同等可编辑：选择、移动、复制、旋转、缩放、镜像、夹点、属性、删除、文字/标注编辑（预览对象首次修改自动转为独立可编辑图元）。
- **修复 DWG“无法编辑”**：源 DWG 常带锁定图层，导入后自动解锁全部图层（状态行提示），原文件不受影响；编辑结果另存为 DXF（或配置 ODA 后存 DWG）。
- 评估过内置 LibreDWG `dxf2dwg` 写 DWG：其输出丢失实体（BLOCK_CONTROL 缺失），**不采用**，避免数据丢失；DWG 写入仍走 ODA，未配置时另存 DXF。
- 新增回归 `dwgOpenUnlocksLayersForEditing`：锁定图层的 DWG 打开后可编辑。
- CTest 16/16 通过。
- 交付：`dist/CAD-0.0.27.exe` / `-Setup.exe` / `-Windows-x64.zip`；按既有命名另存 **`dist/CAD-0.0.2.exe`**。
