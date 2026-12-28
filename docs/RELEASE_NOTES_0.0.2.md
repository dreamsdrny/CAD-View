# CAD 0.0.2：专业编辑 + 多大模型接入 + 自检 + 二次开发架构

## 专业 CAD 编辑（新增）
- **布尔运算**：并集/差集/交集（闭合轮廓），命令 `BOOL`。
- **打断** `BREAK`、**拉长** `LENGTHEN`、**对齐** `ALIGN`（平移+旋转+缩放映射）。
- 菜单「编辑」与命令行均已接入；算子位于 `core/AdvancedEditing`，独立单测。

## 接入其他大模型 API（新增 `src/ai`）
- 多服务商 OpenAI-compatible 客户端：Deepseek / OpenAI / Moonshot(Kimi) / Qwen / 智谱 / 本地 Ollama，可手动配置 Base URL/模型/Key。
- 「AI 助手」dock：对话、图纸上下文摘要、工具调用 `cad_command` → 主窗口执行（可撤销）。
- 请求/解析为纯函数，离线单测；Key 存 QSettings，本地模型可免 Key。

## 自检（新增 `src/diagnostics`）
- 菜单「AI / 扩展 → 自检」/ 命令 `SELFTEST`：几何内核、DXF 往返、AI 解析、插件注册表，离线 PASS/FAIL 报告。

## 二次开发 / 扩展（新增 `src/plugin`）
- `CommandRegistry` 命令注册表 + `runScript` 脚本/宏 + `IPlugin` 插件接口 + 示例插件。
- 文档 `docs/ARCHITECTURE.md`、`docs/EXTENDING.md` 说明分类与扩展方法。

## 验证
- CTest 17/17 通过（新增 ext 测试覆盖布尔/打断/拉长/对齐/AI/插件/自检）。
- 交付：**`dist/CAD-0.0.2.exe`** 与 **`dist/CAD-0.0.2-Setup.exe`**（另有 `-Windows-x64.zip`）。