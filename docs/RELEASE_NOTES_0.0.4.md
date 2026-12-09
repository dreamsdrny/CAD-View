# CAD 0.0.4 发布说明

## WPNL 利用率补全：新增「综合占料率（辅助）」

- 原 headline（`SET面积×SET数÷WPNL名义面积`）未计入**阻抗条**与**中裁槽带**占用的 WPNL 材料，方案比较会低估实际用材。
- 新增 `Metrics::couponArea / breakArea / occupiedArea / occupiedPanelUtilization`：**综合占料率 = (SET数×SET面积 + 阻抗条面积 + 中裁槽带面积) ÷ WPNL 名义面积 ×100%**（辅助口径，headline 不变）。
- 普通 SET 路径与 A/B 混排路径（`WorkPanelPlanner::calculateScheme`）均计算；A/B 按各自 SET 实际尺寸求和后再加阻抗条/中裁。
- 展示：方案明细新增"综合占料率（SET+阻抗条+中裁槽，辅助）= X%（阻抗条 Y mm²，中裁槽 Z mm²）"；CSV 末尾新增 3 列（阻抗条面积mm2 / 中裁槽面积mm2 / 综合占料率%），既有列名不变，interop 按名读取不受影响。
- 回归 `comprehensiveOccupancyCoversCouponsAndBreaks`：阻抗条面积=数量×宽×高、无中裁时 breakArea=0、综合>拼版利用率且 ≤100%、占用恒等式成立；开中裁时 breakArea>0。

## 验证
- CTest 16/16 通过；打包冒烟启动通过。
- 产物：`dist/CAD-0.0.4.exe` / `-Setup.exe` / `-Windows-x64.zip`。

## 提醒
- 综合占料率为辅助口径，不作 headline、不改变 WPNL 自动选取（仍按拼版利用率）。
- 中裁槽带按已验证的中裁线位置 × 槽宽 × 工作区跨度计算；阻抗条按实际放置框面积求和。