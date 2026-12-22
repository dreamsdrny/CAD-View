# CAD 0.0.20：打开的 DXF 对象可直接编辑

- 修复 0.0.19 中“编辑 / 移动过的预览文字再删除，保存时报‘只读的 DXF 预览对象不能删除；原始记录已保留’”的问题。删除预览对象时现在始终记录并移除其顶层源记录。
- 打开的 DXF 预览对象不再只读：文字 / MTEXT、HATCH / SOLID、SPLINE、部分显示的块实例、外部 DIMENSION 等都可以选择、移动、复制、旋转、缩放、镜像、夹点编辑、修改属性和删除。
  - 首次修改时自动转为独立可编辑图元，并在保存时替换原源记录；未修改的预览仍按原记录原样保留。
  - 多行 MTEXT 转为多行独立 TEXT；多环 HATCH 转为闭合多段线；SPLINE 转为可编辑折线；块 / 外部标注实例整体转为独立图元，不影响共享块定义或其他实例。
  - 编辑过的对象在保存、重新打开和撤销 / 恢复后保持修改结果。
- 工程检查对未修改的预览仍保持原有保守排除策略；用户主动编辑转为普通图元后按普通几何参与。
- 新增回归：`editedPreviewTextDeletionAndSaveRoundtrip`、`previewGeometryEditsMaterializeAndSave`、`partialBlockGeometryEditMaterializesInstance`。
- 交付文件名：`dist/CAD-0.0.20.exe`、`dist/CAD-0.0.20-Setup.exe`、`dist/CAD-0.0.20-Windows-x64.zip`（同时按既有命名保留 `dist/CAD-0.0.2.exe` 等副本）。
