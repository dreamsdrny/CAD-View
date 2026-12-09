# CAD 0.0.6 发布说明

## 拖放导入：拖文件到窗口自动打开

- 主窗口支持**拖放** `.dxf` / `.dwg` / `.stp` / `.step` 文件：松手即按"文件 → 打开"同一路径后台导入（DXF 原生读取、DWG 走 LibreDWG/ODA、STEP 弹独立三维预览窗口），已打开的文件自动切换到现有标签。
- 多文件一次拖入依次打开；不支持的类型提示忽略（仅接受上述四种扩展名）。
- 拖入仅接受真实本地文件；拖动时高亮接受（复制动作）。
- 帮助 / 教程 / 快捷键说明同步补充"拖放打开"。

## 验证
- 新增回归 `dragDropOpensDrawingFile`：模拟 QDragEnterEvent/QDropEvent 拖入 DXF → `fileOpened` 触发、当前文档路径即拖入文件；再拖不支持类型 → 不新增打开。已通过。
- CTest 16/16 通过；打包冒烟启动通过。
- 产物：`dist/CAD-0.0.6.exe` / `-Setup.exe` / `-Windows-x64.zip`。

## 提醒
- DWG 仍依赖转换器（未配置时走内置 LibreDWG 读取）；STEP 仍为只读三维预览，二维画布不显示模型。