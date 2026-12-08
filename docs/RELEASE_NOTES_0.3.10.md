# CAD 0.3.10 发布说明

## 修复：互扣拼版中偏置参考线 crossing 被误读为 PCS 重叠

- 现象：180° 互扣 pair 的输出/预览中，橙色外偏置参考线（`PANEL_VISUAL_OFFSET_NOT_FOR_CUT` / `PANEL_OFFSET_PREVIEW` / `PAIR_OFFSET_PREVIEW`）伸入邻居 PCS 轮廓，视觉上像 PCS 重叠。**PCS 本体净距始终经 generate 真实轮廓校验**（重叠/相接会直接拒绝），问题仅在参考线。
- 修复：新增 `contour::dilateRegion` / `contour::clipOffsetByExclusion`；三处偏置参考线绘制（输出 drawing、SET 预览、pair 预览）统一按"**邻居 PCS 材料 + 要求净距**"膨胀区 ∪ 全部 PCS 材料区做**逐点裁剪**：侵入点被剔除、参考线在该处断开为开放线段（参考线仅视觉用途，允许开放）。逐点判定同时用原始材料路径兜底，规避 Qt 路径布尔在凹形自交环/坐标舍入下的漏判；凹形外偏置伸入本体材料的预存缺陷一并消除。
- 裁剪后无剩余线段时该 PCS 不画参考线（不画 crossing 线），不影响 PCS/融合/标注几何。
- 回归测试：阶梯互扣 180° pair（净距 1 mm）+ 3 mm 偏置 → 所有参考线顶点均不在任何 PCS 材料区内，且参考线存在。

## 提醒

- 最小净距设为 0 时允许 PCS 相接（工艺不建议）；参考线裁剪仍按该净距执行。
- 参考线层名称含 NOT_FOR_CUT / PREVIEW，均为视觉参考，非刀路。

## 验证

- CTest 16/16 通过（含新增回归与 905 门控）；打包冒烟启动通过。