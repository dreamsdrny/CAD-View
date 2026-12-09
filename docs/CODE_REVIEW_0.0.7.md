# 0.0.7 代码检查清单

本次重点：拼版界面、导航交互、预设回调和搜索结果一致性。不是全仓库的工艺或安全认证。

## 本版修复

| 问题 | 位置 | 修复 |
| --- | --- | --- |
| 上下键和菜单方向不一致 | `src/ui/CadCanvas.cpp::keyPressEvent` | 统一为方向键移动视图（↑ 查看上方、图纸下移），菜单同向；测试主画布、原图、拼版，四方向普通/Shift/Ctrl 步长 |
| 点击空白预览未获得焦点 | `PanelCanvas` / `MaterialPreviewCanvas` | 鼠标按下先获取焦点，避免方向键继续操作先前输入框 |
| 工艺参数、Panel、手动编辑、输出混在一个长表单 | `src/ui/PanelizationDialog.cpp` | 独立 `PanelParameterSections` 组织四个页；常用净距提前，长提示限制高度 |
| 保存预设回调悬空引用 | `saveExtra` | 显式值捕获控件指针与 this |
| 新增预设后自定义索引过期 | `markCustom` | 使用实时末项索引 |
| 切页/文档变化后缩放读数可能陈旧 | `bindViewNavigation` / `CadCanvas::synchronize` | 统一事件绑定；切页延迟至布局完成后更新 |
| 平移触发重复遍历图纸范围 | `updateZoomScale` | 使用 synchronize 失效的范围缓存，窗口大小仍实时参与比例计算 |
| 自动 SET 搜索输入变化未作废 | `scheduleRegenerate` / `regenerate` | 输入变化立即取消旧任务，完成时不应用旧方案 |
| SET 搜索入口之间互斥不足 | 各 start 搜索入口 | 检查 autoSetBusy / optimizing / 材料搜索状态 |
| 载入模板后高级开关与页面不一致 | `applyTemplateExtra` | 显式同步页签显示状态 |

## 后续建议，未在本版改变计算语义

1. **中裁槽面积交叉重复计数**：`FpcMaterialPlanner.cpp::calculate` 和 `WorkPanelPlanner.cpp::calculateScheme` 的 `breakArea` 按每条槽带面积直接累加，水平与垂直槽同时启用时，交叉区会重复计入。应改为槽带并集面积；这是辅助综合占料率问题，不影响 SET 面积主利用率。
2. **参考偏置仍为顶点裁剪**：`core/ContourOperations.cpp::clipOffsetByExclusion` 仅检测顶点，不能证明两个合法端点之间的整条线段均避开排除区。后续应使用完整线段裁剪并增加“端点在外、线段穿越”的用例；参考层不得作为刀路。
3. **WPNL/Panel 尺寸口径尚分两套**：`AutoSetOptions` 有厂商赠送边，材料规划 `Material` 没有统一的名义/有效尺寸字段。后续统一数据模型前，不能把两页面的百分比当作相同分母比较；不要在本版悄悄改变主公式。
4. **构造函数仍承担部分控制器工作**：本版先抽离参数分组和视图绑定，后续可继续拆分原图识别、预设模型、后台任务控制器；需保持控件名、模板与几何验证契约。
5. **独立实图测试为环境门控**：默认 CTest 不覆盖所有供应商图纸。投产前仍需使用实际 DXF 对照轮廓、净距、尺寸及方向。

以上待办不应被解释为本版已修复或已完成工艺校验。
