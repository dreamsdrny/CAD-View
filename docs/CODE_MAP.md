# 代码功能分类（通用可编辑 CAD 方向）

## 1. 文档与实体模型 `src/core/`
- `Document.*`：实体表/图层表/撤销历史（Change 快照，100 步）/单位换算/源文档保真 `sourceDxf`。
- `Entity.*`：几何/文字/标注/填充/样条预览；`outline/bounds/snapPoints/properties/rotate/mirror`。
- `Geometry.*`：向量、交点、圆弧、bulge、投影、角度。
- `Editing.*`：移动/缩放/旋转/镜像由 Entity 完成；`offset/explode/join/trimExtend/fillet/chamfer`。
- `DimensionLayout.*`：对齐/水平/垂直/半径/直径/角度标注渲染与测量值。
- `ContourOperations.*`：自动外轮廓识别、偏置预览裁剪（拼版用）。
- `Styles.*`：线型名称映射、线宽换算、画笔构造。
- `SpatialIndex.*`：BVH 空间索引（拾取/捕捉/视口查询）。
- `TextLayout.*`：文字排版与字形路径。

## 2. 文件读写 `src/io/`
- `DxfAdapter.*`：ASCII DXF 解析/序列化（块展开、外部标注、只读预览保护、编辑就地回写）。
- `DwgAdapter.*`：DWG 读写（LibreDWG 读 / ODA 转换）。
- `StepAdapter.*` / `step/`：STEP 只读网格读取。
- `FileSafety.*`：源文件保护与哈希。

## 3. 画布与视图交互 `src/ui/CadCanvas.*`
- 视图：缩放/平移/适应/框选缩放/上一视图/缩放至选择/放大镜/方向键视图平移。
- 绘制：LINE/POLYLINE/RECTANGLE/CIRCLE/ARC/ELLIPSE/TEXT + 精确输入。
- 编辑交互：选择/框选、拖动文字、夹点拖拽（gripPoints/applyGrip）、正交/极轴/栅格/对象捕捉。
- 测量/标注工具：距离/水平/垂直/连续/角度/坐标/点距/间距/半径/线夹角/标注系列。
- 渲染：屏幕绘制、PDF 渲染（`renderDocument`，物理线宽、白底、浅色→黑）。

## 4. 主窗口与命令 `src/ui/MainWindow.*`
- 菜单/工具栏/状态栏/属性/图层/命令栏（`executeCommand`）。
- 编辑命令分发（`editSelected`）：旋转/缩放/偏移/圆角/倒角/阵列/修剪/延伸/分解/合并/清理。
- 属性编辑（`editProperties`）：图层/颜色/线型/线宽/点/半径/文字/字高/旋转/宽度因子/对齐。
- 文字编辑（`editText`）：普通/外部标注/只读预览；精确绘图输入条（`precision*`）。
- 文件操作：打开/保存/另存为/PDF 导出/拖放导入（DXF/DWG/STEP）。
- 工程分析、拼版入口、恢复管理。

## 5. 拼版与材料 `src/engineering/`
- `Panelization.*`：PCS→SET/ARRAY 生成、导轨/连接筋/融合/标注输出/偏置预览裁剪。
- `PanelAutoSet.*` / `PanelSizeEstimate.*`：按 Panel 反推 SET（双层搜索、赠送边、连接筋宽）。
- `PanelAutoPlanner/Nesting/OffsetPairs/AlternatingRows/ContactPlanner/ModePlanner/Reference`：多策略排布与比较。
- `FpcMaterialPlanner.*` / `WorkPanelPlanner.*`：SET→WPNL→大料、利用率、出货、阻抗条、中裁、A/B 混排。

## 6. 测试 `tests/native/`
- `CoreTests.cpp`（解析/几何/编辑/序列化）、`UiTests.cpp`（界面/交互/导入导出）、
  `PanelizationTests/FpcMaterialTests`、Python interop 审计脚本。
