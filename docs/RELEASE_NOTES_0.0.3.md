# CAD 0.0.3：专业编辑/选择/图层/样式增强

## 新增编辑命令（core/AdvancedEditing + 菜单 + 命令行）
- **拉伸 STRETCH/S**：交叉窗内顶点随 Δ 移动，窗外保持（直线/多段线/矩形）。
- **特性匹配 MATCHPROP/MA**：把源对象的图层/颜色/线型/线宽复制到目标。

## 选择与图层
- **快速选择 QSELECT/QS**：按类型+图层过滤选择。
- **图层隔离 LAYISO / 取消 LAYUNISO**：仅显示选中对象所在图层，可恢复（撤销友好）。
- **图层匹配 LAYMCH**：把选中对象改到当前图层。

## 样式
- **应用文字/标注样式 STYLE**：批量设置选中文字/标注字高。

## 验证
- 新增 `stretchWindowAndMatchProp` 单测；CTest 17/17 通过。
- 交付：**`dist/CAD-0.0.3.exe`** 与 **`dist/CAD-0.0.3-Setup.exe`**（另有 `-Windows-x64.zip`）。