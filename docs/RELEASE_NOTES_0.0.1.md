# CAD 0.0.1（重构版，序列重新开始）：拼版架构六项重构

本版本在 0.0.35 功能基础上完成拼版模块架构重构，版本序列重新从 0.0.1 起。

## 六项重构
1. **控制器 + 页面 widget**：新增 `ModeComparisonSection`（排版方案比较页独立 widget），搬出 `populateModeTable/launchHeavyModes/modeCandidates_` 与比较表/应用按钮；对话框只留协调（预检查、预览渲染、应用到 SET）。
2. **统一异步搜索调度**：新增 `SearchController<T>`，统一 token/busy/取消/等待/结果回调；比较的 fast/heavy 两阶段改由它调度，修复此前 `optimizing_`/`applyMode_` 时序 bug；取消按钮真正取消比较任务。
3. **参数模型化**：新增 `PanelParams` 结构（含 JSON 序列化），`readPanelParams/writePanelParams` 双向绑定 ~40 个输入控件；`options()/applyMaterial` 经由模型，复用模板序列化。
4. **预览/输出分离**：新增 `PreviewController::applyDisplay`，屏蔽/颜色只作用于预览图层，`drawing()` 保持纯函数、加工输出不受影响。
5. **策略注册化**：`PanelModePlanner` 改为策略注册表（name/note/fast-heavy 分级/生成器函数），新增拼版方式只改注册表+生成器，不改 UI。
6. **主窗口集成**：拼版为非模态窗口（0.0.35 起），结果实时送入主窗口标签，主窗口不阻塞。

## 验证
- CTest 16/16 通过（含比较/取消/失效、参考反推、多材料、WPNL 等回归）。
- 交付：**`dist/CAD-0.0.1.exe`** 与 **`dist/CAD-0.0.1-Setup.exe`**（另有 `-Windows-x64.zip`）。