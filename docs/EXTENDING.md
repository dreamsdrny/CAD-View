# 二次开发与扩展指南

## 1. 新增命令 / 插件（C++）
实现 `cad::plugin::IPlugin`：
```cpp
class MyPlugin : public cad::plugin::IPlugin {
  QString name()const override{return "my";}
  QString version()const override{return "1.0";}
  void initialize(cad::plugin::CommandRegistry& r)override{
    r.add("MYCMD",{"MC"},[](const QString& args){ /*...*/ return true; });
  }
};
```
在 `MainWindow::initExtensions()` 中 `plugins_.add(std::make_unique<MyPlugin>());`。
命令行输入 `MYCMD ...` 即触发（`executeCommand` 先查注册表）。

## 2. 脚本 / 宏（无需编译）
菜单「AI / 扩展 → 运行脚本 / 宏」或命令 `SCRIPT`。每行一条现有命令，`#` 注释：
```
# 示例
ARRAY
ZOOM
```
由 `plugin::runScript` 逐行交给 `executeCommand`。

## 3. 接入新的大模型
`ai/AiProvider.h` 的 `defaultProviders()` 增加 preset（OpenAI-compatible `/chat/completions`），
或在「AI 助手」dock 手动填 Base URL / 模型 / Key。本地 Ollama 无需 Key。
工具调用 `cad_command` 会把模型建议的命令交给主窗口执行（可撤销）。

## 4. 新增拼版方式
`engineering/PanelModePlanner.cpp` 的 `registry()` 增加 `{strategy,name,note,heavy,generator}`，
并实现生成器函数（返回 `ModeCandidate`）。UI 自动显示，无需改界面。

## 5. 新增专业编辑算子
`core/AdvancedEditing.*` 增加纯函数算子 + 单测；`MainWindow::editSelected` 增加分支与命令别名。

## 6. 自检
菜单「AI / 扩展 → 自检」或命令 `SELFTEST`，离线校验几何/IO/AI/插件，输出 PASS/FAIL 报告。