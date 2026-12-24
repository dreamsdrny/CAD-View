# CAD 0.0.23：「自动多排」一键给出多个不同 Array

- 「自动多排：寻找更多 PCS」按钮改为**一键多材料自动拼版**：未确认轮廓时先自动识别；随后对每个有效材料尺寸自动计算一个最优 Array(SET)，按**总 PCS** 排序，在「多材料自动拼版」页列出多个不同 Array（材料 / SET 尺寸 / PCS/SET / SET 数 / 总 PCS / 利用率）供对比，并**自动应用最优**生成可拖拽拼版图。
- 默认规则阵列（行列整齐 + 工艺边 / 连接筋，同参考图形态）；可取消勾选改用异形互扣追求更多 PCS。
- 应用后状态行给出 Array(SET) 宽×高、PCS/SET、SET 数、总 PCS；图纸带 PCS / ARRAY / SET 三级 mm 标注。
- 新增回归 `simpleRunButtonComputesMultipleArrays`：点击按钮后得到 >1 个不同 Array，最优自动应用且 PCS 数与表格一致。
- CTest 16/16 通过。
- 交付：`dist/CAD-0.0.23.exe` / `-Setup.exe` / `-Windows-x64.zip`；按需求另存单文件为 **`dist/CAD-0.0.1.exe`**。
