# 代码架构与分类（可维护性）

按职责分层，模块独立成 CMake 静态库，便于人员分工与扩展：

| 目录 / 库 | 职责 | 关键文件 |
|---|---|---|
| `src/core` / cad_core | 几何内核、实体、文档(撤销/图层)、基础+高级编辑、轮廓/布尔、测量、自检几何部分 | Entity/Document/Editing/AdvancedEditing/ContourOperations/Geometry |
| `src/io` / cad_io | DXF(ASCII/二进制)/DWG/STEP 读写、文件安全 | DxfAdapter/DwgAdapter/StepAdapter/FileSafety |
| `src/engineering` / cad_engineering | 拼版/多材料/WPNL/开料/PCB 分析、策略注册表 | Panelization/PanelModePlanner/PanelAutoSet/FpcMaterialPlanner |
| `src/ai` / cad_ai | 多大模型 OpenAI-compatible 客户端、上下文摘要、助手 dock | AiProvider/AiClient/AiContext/AiAssistant |
| `src/plugin` / cad_plugin | 二次开发：命令注册表、脚本/宏、插件接口 | CommandRegistry/PluginInterface/SamplePlugin |
| `src/diagnostics` / cad_diag | 自检（几何/IO/AI/插件，离线） | SelfTest |
| `src/ui` / cad_ui | 主窗口、画布、拼版对话框、比较页 widget、预览控制 | MainWindow/CadCanvas/PanelizationDialog/ModeComparisonSection/PreviewController |

## 约定
- 引擎层为纯函数/值类型，可单测；UI 只做协调与展示。
- 异步搜索统一走 `ui/SearchController<T>`（token/busy/取消/回调）。
- 参数模型 `ui/PanelParams` 双向绑定控件，JSON 可序列化。
- 新增拼版方式：在 `PanelModePlanner.cpp` 注册表加一行 + 一个生成器函数。
- 新增编辑命令：`core/AdvancedEditing` 加算子 + `MainWindow::editSelected`/命令别名。
- 新增大模型：`ai/AiProvider.h` 加 preset（或界面手动填 Base URL/模型/Key）。
- 新增插件：实现 `plugin::IPlugin` 并在 `MainWindow::initExtensions` 注册。