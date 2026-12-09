# CAD 0.0.2 发布说明

## 利用率口径统一：单一 headline + 辅助标注

- **拼版利用率（headline）统一为 `SET(Array) 面积 × SET 数量 ÷ 大料(WPNL) 名义面积 × 100%`**，即 `setPanelUtilization`，与拼版页单一指标同口径。
- **功能性纠正**：WPNL 规格表自动选取（"比较规格表"）原先优先按 PCS 真实面积率（`pcsPanelUtilization`）选"最佳大料"，现改为始终按拼版利用率选取；状态栏注明口径。
- **排序**：利用率主排序为"拼版利用率(SET占料率)优先"；原"PCS 占大料% 优先"降级为"辅助PCS 占大料% 优先"。
- **辅助标注**：`setWorkUtilization / setInnerPanelUtilization / pcs*` 保留但明确标注"辅助·…（非拼版利用率）"，涉及方案表头、模式表头、明细文本、HTML 报告与 DXF 信息行。
- **CSV 表头保持不变**（`SET面积占大料%` 为 headline，`PCS实际面积占…%` 天然为辅），以兼容 `FpcMaterialInterop.py` 按名读取。
- 拼版页 / 估算页原本已是单一公式，未改动。

## 验证
- 新增回归 `headlineUtilizationIsSetAreaOnly`（headline 不随 PCS 真实面积变化）；UI 规格比较断言状态栏含"拼版利用率"。
- CTest 16/16 通过；打包冒烟启动通过。

## PCS 间距默认保证（同版一并发布）

- 「PCS 最小净距」默认值由 0.2 mm 提升为 **2 mm**，手动 / 互扣 / 套排 / 交错 / 自动 SET 全路径默认保证相邻 PCS 有可见距离、不紧贴。
- 「连接筋 / 通道宽」默认 2 mm，自动 SET 包络 = 原始 PCS + 通道宽；二者共同保证间距与 SET 尺寸正确。
- 依赖旧 0.2 默认值的测试已显式设 0.2 保留历史手推期望；新增 `defaultPcsClearanceIsTwoMillimetres` 锁定默认值。

## 提醒
- 辅助占料率（PCS 外轮廓包围面积，不扣孔槽）仅供工程参考，不作 headline、不驱动最佳大料选取。
- 预计出货仍为估算非保证；良率 / 出货规则 / 取整护栏不变。