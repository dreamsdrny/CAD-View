# CAD 0.0.33：参考/自动拼版输出含具体工艺边 + 连接筋；排版方案比较多种拼版方式

- **参考拼版反推（panelGridFromReference）现在生成具体工艺边与连接筋**：启用四边工艺边（默认宽 5.0 mm、PCS 到工艺边净距 2.0 mm），四边预留自动取 ≥ 工艺边宽+净距；连接筋宽 2.0 mm 自动布置。s-850-000844 反推结果 Array(SET) 214.4 × 204.65 mm，7×3=21 PCS，含 PANEL_RAIL 与 PANEL_BRIDGE 图元。
- 自动输出 `<原图名>-auto-panel.dxf` 同样带工艺边 / 连接筋。
- **排版方案比较显示多种拼版方式**：打开「排版方案比较」页自动计算，比较 正排/规则、倒扣交错、配对补位、多方向异形、自动多排 5 种方案，含 利用率 / SET/WPNL / 出货PCS；搜索预算受限（6 s / 3 万检查）保持响应，可取消。
- 参考自动应用流程保持快速（不阻塞等待重型比较）；比较在打开比较页时异步进行。
- 更新回归：`actual844ReferenceGridReproduction` / `actual844ReferenceGridAuto` 断言工艺边与连接筋非空、SET 214.4×204.65。
- CTest 16/16 通过。
- 交付：`dist/CAD-0.0.33.exe` / `-Setup.exe` / `-Windows-x64.zip`；沿用序列另存 **`dist/CAD-0.0.6.exe`**。