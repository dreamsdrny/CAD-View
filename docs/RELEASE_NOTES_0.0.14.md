# CAD 0.0.14 发布说明

## 修复：导出的 PDF 线宽/文字过粗成黑块（无法辨认）
- 原因：`CadCanvas::renderDocument` 计算线宽时用 `mm × pixelsPerMm`（设备像素），但画笔处于已按模型→设备缩放的坐标系（非 cosmetic），宽度被**再次乘以缩放比例**，导致所有线条/标注/箭头膨胀成粗黑块；文字/填充路径又用同一粗笔描边，字形被糊成团。
- 修复：
  - 线宽改为**设备像素 ÷ 当前缩放比例**换算为模型单位，使渲染后线宽正好等于当前设置的物理线宽（按图层/对象线宽或 1.5px 恒定）。
  - 文字、填充（HATCH）、宽多段线改为**只填充不描边**（`NoPen` + 画笔颜色画刷），字形清晰不再糊边。
- 保留上一版的白底与浅色→黑色映射（丝印等白色图层在白纸上可见）。
- 回归：`pdfLightColorStaysVisibleOnWhite`（白线导出可见且线宽 ≤10px）、`scaledExportUsesPaperUnitsAndMonochrome`、`genesisPadsRender` 探针按真实线宽/填充范围校正后全部通过。

## 验证
- CTest 16/16 通过（Core 65、UI 98 通过 / 24 实图门控跳过）。
- 产物：`dist/CAD-0.0.14.exe` / `-Setup.exe` / `-Windows-x64.zip`。
