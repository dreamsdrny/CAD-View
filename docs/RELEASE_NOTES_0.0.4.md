# CAD 0.0.4：块库 + 样式管理（专业编辑继续）

## 块（Block）
- **创建块 BLOCK/BMAKE**：把选中对象定义为命名块（存于文档块库）。
- **插入块 INSERT/DDINSERT**：选择块+插入点， stamp 独立副本（可撤销、可选中编辑）。
- **DXF 往返**：序列化输出 BLOCK/BLOCK_RECORD 定义，解析保留；`EXPLODE` 可分解插入结果。
- 菜单「编辑→块」、命令行 BLOCK/INSERT。

## 样式管理
- **样式管理 STYLEMAN**：命名文字/标注样式（文字高/标注高）持久化（QSettings），可添加/删除/应用到选中。
- 与 0.0.3 的 STYLE（批量字高）互补。

## 验证
- 新增 `blockDefineInsertAndDxf` 单测（定义/插入/位移/DXF 含 BLOCK/往返）。
- CTest 17/17 通过。
- 交付：**`dist/CAD-0.0.4.exe`** 与 **`dist/CAD-0.0.4-Setup.exe`**（另有 `-Windows-x64.zip`）。