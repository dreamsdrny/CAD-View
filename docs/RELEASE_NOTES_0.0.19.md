# CAD 0.0.19：已有拼版 Array 识别与多 Panel 利用率

- 拼版窗口「原图外轮廓选择」与「框选长宽 / SET 估算」页新增 **识别当前图已有拼版 Array**。直接打开供应商建议拼版 DXF（如 `tdt-4039-20.dxf`）即可从重复的 PCS 闭合轮廓统计 PCS 数，并从阵列外框 / 工艺边测量 Array 尺寸，不需要先框选单 PCS。
  - 实例 `tdt-4039-20.dxf` 实测识别：Array **276.12 × 219.00 mm**，**36 PCS**（6 行 × 6 列）；几何实测 276.100 × 219.000 mm，与图面尺寸标注接近时按标注显示。
- 估算页新增 **固定 Array + 多 Panel 利用率** 模式：所有 Panel 行共用同一个 Array 外框尺寸与 PCS/Array 数，逐行计算可放 Array 数（含 0°/90° 排布方向与 Panel 内行列）、总 PCS 和利用率。
  - 利用率口径保持单一公式：`Array 数量 × Array 面积 ÷ Panel 有效面积 × 100%`；Panel 名义尺寸先扣除厂商赠送边，再扣除四边预留与 Array 间距。
  - Panel 尺寸表可继续增删、修改和载入 WPNL 示例；结果按利用率降序，最优 Panel 同时显示在右侧示意图。
- 新增工程测试 `detectExistingPanelisedArrayAndFitFixedArray`、界面测试 `detectExistingArrayAndFixedPanelUtilizationUi`；实际附件 `tdt-4039-20.dxf` 人工识别验证通过（36 PCS / 6×6 / 276.12×219.00 mm）。
- 交付文件名：`dist/CAD-0.0.2.exe`、`dist/CAD-0.0.2-Setup.exe`（同时保留版本化便携包 `dist/CAD-0.0.19-Windows-x64.zip` 等）。

仅做二维几何与数量估算，不验证连接筋强度、工艺边、孔槽功能或制造规则；识别结果与利用率须工程复核。
