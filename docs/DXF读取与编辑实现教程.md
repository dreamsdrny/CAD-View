# DXF 读取与编辑实现教程

本文以本仓库的 `src/io/DxfAdapter.*`、`src/core/Entity.h`、`src/core/Document.*` 为教材，
讲清三件事：

1. DXF 文件到底是什么，为什么不能只用 `QTextStream` 随手 split。
2. 如何从零写一个可用的 DXF 读取器。
3. 如何"编辑"DXF：既改内存模型，又不破坏文件里没被支持的原始数据，最后安全写回。

阅读顺序建议：先看第 1 节建立格式直觉，再看第 2 节理解本项目读取链路，
然后照着第 3、4 节自己写，最后用第 5 节的现成 API 做练习。

---

## 0. 先看结论：三层结构

```text
字节流 bytes
   │  ① 解析组码（parseTags）
   ▼
QVector<Pair{code, value}>
   │  ② 按组码 0 切记录（records）
   ▼
Record{section, type, key, tags}
   │  ③ 按 type 转成 Entity（convert）
   ▼
Document{entities, layers, baseline, sourceDxf}
   │  ④ 用 commit() 编辑
   ▼
Document 新状态
   │  ⑤ 按源记录重建输出（serialize）
   ▼
新 DXF bytes ──⑥ QSaveFile 原子落盘（write）
```

对应代码：

| 阶段 | 位置 | 职责 |
| --- | --- | --- |
| 组码解析 | `src/io/DxfAdapter.cpp:139` `parseTags` | ASCII/二进制 → `Tags` |
| 二进制转换 | `src/io/DxfAdapter.cpp:85` `parseBinaryTags` | 二进制 DXF 转 ASCII 工作副本 |
| 切记录 | `src/io/DxfAdapter.cpp:162` `records` | 按 `code==0` 分组，合并 `POLYLINE/VERTEX/SEQEND` |
| 图元转换 | `src/io/DxfAdapter.cpp:274` `convert` | `LINE/CIRCLE/ARC/LWPOLYLINE/POLYLINE/TEXT/MTEXT/DIMENSION/HATCH/ELLIPSE/SPLINE` |
| 块展开 | `src/io/DxfAdapter.cpp:443` `transformInsert`、`:463` `expandInsert` | `INSERT` → 世界坐标图元 |
| 文件级组装 | `src/io/DxfAdapter.cpp:695` `parse` | 单位、图层、baseline、警告 |
| 序列化 | `src/io/DxfAdapter.cpp:785` `serialize` | 未改记录原样保留，改动记录就地更新 |
| 落盘 | `src/io/DxfAdapter.cpp:1043` `write` | 原子写 + 保护源文件 |

一句话记住本项目的核心设计：

> **内存里的 `Entity` 是"视图"，`Document::sourceDxf` + `baseline` 才是"事实"。**
> 保存时不是把所有对象重新生成一遍，而是逐条源记录判断"改没改"：
> 没改就原样吐回去，改了才更新几何字段，删了才移除记录。
> 这样 DXF 里那些本软件不支持的属性（线型、XDATA、OBJECTS、图纸空间……）才不会丢。

---

## 1. DXF 最小知识

### 1.1 文件是"组码 + 值"的成对文本

ASCII DXF 每一对由两行组成：第一行是组码（整数），第二行是值。

```text
0
SECTION
2
ENTITIES
0
LINE
5
2A
8
WIRES
10
0.0
20
0.0
30
0.0
11
100.0
21
50.0
31
0.0
0
ENDSEC
0
EOF
```

含义：

- `0/SECTION` + `2/ENTITIES`：进入实体段。
- `0/LINE`：一条直线记录开始。
- `5/2A`：句柄（十六进制，文件内唯一）。
- `8/WIRES`：图层名。
- `10/20/30`：起点 X/Y/Z；`11/21/31`：终点 X/Y/Z。
- `0/ENDSEC`：段结束；`0/EOF`：文件结束。

**组码决定值怎么解释**，不是靠字段名：

| 组码范围 | 类型 | 例子 |
| --- | --- | --- |
| 0–9 | 字符串 | 0=记录类型，1=文字，2=块名，8=图层 |
| 10–59 | 浮点 | 10/20/30 坐标，40 半径/字高，50 角度 |
| 60–79 | 16 位整数 | 62 颜色，70 标志位 |
| 90–99 | 32 位整数 | 90 顶点数 |
| 100–102 | 字符串 | 100 子类标记，102 应用组 |
| 210–239 | 浮点 | 210/220/230 挤出方向 |
| 280–289 | 8 位整数 | 280 版本 |
| 330–369 | 句柄字符串 | 330 属主，5 自身句柄 |
| 370–389 | 16 位整数 | 370 线宽 |
| 390–399 | 句柄字符串 | 390 打印样式 |
| 1000–1071 | XDATA | 1000 字符串，1040 实数，1070 整数 |

> 注意：同一组码在不同记录里含义可能完全不同。例如 `70` 在 `LWPOLYLINE` 是闭合标志，
> 在 `LAYER` 是图层标志，在 `SPLINE` 是样条标志。**必须先判断记录类型再取值。**

### 1.2 段（SECTION）与记录

DXF 由若干 section 组成，本适配器关心的有：

```text
HEADER   全局变量：$ACADVER 版本、$INSUNITS 单位、$HANDSEED 下一个句柄
TABLES   符号表：LAYER、LTYPE、STYLE、APPID、BLOCK_RECORD……
BLOCKS   块定义：BLOCK ... 子对象 ... ENDBLK
ENTITIES 模型空间/图纸空间的图元
OBJECTS  字典、扩展字典、DIMASSOC 等非图形对象
```

本项目的判断函数（`DxfAdapter.cpp:221`）：

```cpp
bool model(const Record& r) {
    return r.section == "ENTITIES"
        && num(r.tags, 67) == 0                                  // 67=0 模型空间
        && (str(r.tags, 410).isEmpty() || str(r.tags, 410) == "Model");
}
```

图纸空间实体（`67=1` 或 `410=Layout`）当前不显示，但保存时原样保留。

### 1.3 多段线与"离散记录"

`LWPOLYLINE` 是一条记录，顶点以重复的 `10/20` 出现：

```text
0
LWPOLYLINE
8
0
90
3
70
1
10
0
20
0
42
0.5
10
10
20
0
10
10
20
10
```

`42` 是 bulge = `tan(圆心角/4)`，正数逆时针。它紧跟在某个顶点之后，
所以解析时必须"遇到 10 就新建顶点，后续 20/40/41/42 填到最后一个顶点"。

老式 `POLYLINE` 则是主记录 + 多个 `VERTEX` + 一个 `SEQEND` 的离散记录序列。
`records()` 会把它们合成一个 `Record`，并保留完整 `tags`，否则保存时会拆散原文件。

---

## 2. 读取实现：一步一步写

### 2.1 第一步：把字节切成 `Pair`

不要用 `QString::split('\n')`，原因：

- 文件可能是 CRLF，值末尾会带 `\r`。
- 最后一行可能没有换行符。
- 空文件、奇数行、BOM 都要处理。
- 二进制 DXF 完全是另一种编码。
- 需要资源上限，防止恶意文件把内存撑爆。

最小可用实现：

```cpp
struct Pair { int code; QByteArray raw; };
using Tags = QVector<Pair>;

Tags readTags(const QByteArray& bytes) {
    Tags out;
    qsizetype pos = bytes.startsWith("\xEF\xBB\xBF") ? 3 : 0;  // UTF-8 BOM
    auto line = [&]() -> QByteArray {
        qsizetype end = bytes.indexOf('\n', pos);
        if (end < 0) end = bytes.size();
        QByteArray v = bytes.mid(pos, end - pos);
        pos = (end < bytes.size()) ? end + 1 : end;
        if (v.endsWith('\r')) v.chop(1);
        return v;
    };
    while (pos < bytes.size()) {
        QByteArray codeLine = line();
        if (codeLine.trimmed().isEmpty()) break;               // 尾部空行
        if (pos >= bytes.size()) throw std::runtime_error("组码和值不成对");
        QByteArray valueLine = line();
        bool ok = false;
        int code = codeLine.trimmed().toInt(&ok);
        if (!ok || code < 0 || code > 1071)
            throw std::runtime_error("无效组码");
        out.append({code, valueLine});
    }
    return out;
}
```

工程上还要加：

- `maxBytes / maxTags / maxRecords` 上限（本项目在 `DxfReadOptions` 里定义）。
- 周期性调用 `cancelled()`，让 UI 能取消。
- 二进制头 `AutoCAD Binary DXF\r\n\x1a\0` 走另一条路径（`parseBinaryTags`）。
- 二进制里字符串含原始换行时转成 `\P`，否则 ASCII 工作副本会被破坏。

### 2.2 第二步：按 `code == 0` 切记录

```cpp
struct Record { QString section, type, key; Tags tags; };

QVector<Record> splitRecords(const Tags& tags) {
    QVector<Record> out;
    QString section;
    for (qsizetype i = 0; i < tags.size();) {
        qsizetype end = i + 1;
        while (end < tags.size() && tags[end].code != 0) ++end;

        // 老式 POLYLINE：把 VERTEX...SEQEND 并进同一条记录
        QString type = QString::fromUtf8(tags[i].raw).trimmed();
        if (type == "POLYLINE") {
            while (end < tags.size() && tags[end].code == 0
                   && QString::fromUtf8(tags[end].raw).trimmed() == "VERTEX") {
                ++end;
                while (end < tags.size() && tags[end].code != 0) ++end;
            }
            if (end >= tags.size()
                || QString::fromUtf8(tags[end].raw).trimmed() != "SEQEND")
                throw std::runtime_error("POLYLINE 缺少 SEQEND");
            ++end;
            while (end < tags.size() && tags[end].code != 0) ++end;
        }

        Tags t = tags.mid(i, end - i);
        type = QString::fromUtf8(t[0].raw).trimmed();
        if (type == "SECTION") section = QString::fromUtf8(t[1].raw); // 2/SECTION 名
        out.append({section, type, QString::number(out.size()), t});
        if (type == "ENDSEC") section.clear();
        i = end;
    }
    return out;
}
```

`key` 是"源记录身份"，本仓库用 `QString::number(recordIndex)`。
它必须满足：

- 同一文件内唯一。
- 与 `EntityId` 完全独立（`EntityId` 是编辑期递增的，会撤销/重做）。
- 保存时能通过它找回原始 `Record`。

### 2.3 第三步：取值辅助函数

```cpp
QByteArray raw(const Tags& t, int code, QByteArray fallback = {}) {
    for (const auto& p : t) if (p.code == code) return p.raw.trimmed();
    return fallback;
}

QString str(const Tags& t, int code, QString fallback = {}) {
    return QString::fromUtf8(raw(t, code, fallback.toUtf8()));
}

double num(const Tags& t, int code, double fallback = 0) {
    auto v = raw(t, code);
    if (v.isEmpty()) return fallback;
    bool ok = false;
    double n = v.toDouble(&ok);
    if (!ok || !std::isfinite(n)) throw std::runtime_error("无效数值");
    return n;
}

int intNum(const Tags& t, int code, int fallback = 0) {
    double n = num(t, code, fallback);
    if (std::floor(n) != n) throw std::runtime_error("整数越界");
    return int(n);
}

QPointF point(const Tags& t, int code = 10) {
    return {num(t, code), num(t, code + 10)};
}
```

**为什么重复组码只取第一个是对的？**
对 `10/20` 这类"每顶点重复"的组码不能只取第一个，必须遍历 `Tags`；
对 `8` 图层、`40` 半径这类单值组码，取第一个就够了。

### 2.4 第四步：`convert(Record) -> optional<Entity>`

本仓库的实体模型（`src/core/Entity.h:11`）是"二维 + bulge"的：

```cpp
enum class Kind { Line, Polyline, Rectangle, Circle, Arc, Ellipse,
                  Text, Dimension, Hatch, SplinePreview };

struct Entity {
    EntityId id = 0;
    Kind kind = Kind::Line;
    QString layer = "0";
    QColor color;                    // invalid = BYLAYER
    QVector<QPointF> points;
    QVector<double> bulges;          // 与 points 等长，tan(圆心角/4)
    QVector<QPair<double,double>> widths; // 每个顶点的起/终宽
    QVector<qsizetype> hatchLoops;
    double constantWidth = 0;
    double radius = 0, start = 0, sweep = 90, ratio = 0.5;
    double height = 2.5, rotation = 0;
    QString text;
    bool closed = false;
    bool readOnly = false;           // 只有预览、不能安全替换源记录
    QString sourceKey;               // 源记录身份；新建对象为空
    QByteArray sourceAttributes;     // 非几何标签指纹，用于判断"只读对象有没有被改"
};
```

转换要点（对照 `DxfAdapter.cpp:274`）：

```cpp
std::optional<Entity> convert(const Record& r) {
    const auto& t = r.tags;
    Entity e;
    e.layer = str(t, 8, "0");
    e.color = color(t);          // 420 true color 优先，其次 62 ACI
    e.sourceKey = r.key;

    if (r.type == "LINE") {
        e.points = {point(t, 10), point(t, 11)};
        if (geo::length(e.points[0], e.points[1]) < geo::epsilon) return {};
    } else if (r.type == "CIRCLE" || r.type == "ARC") {
        e.kind = (r.type == "CIRCLE") ? Kind::Circle : Kind::Arc;
        e.points = {point(t, 10)};
        e.radius = num(t, 40);
        e.start = geo::normalizeAngle(num(t, 50));
        e.sweep = geo::normalizeAngle(num(t, 51) - e.start);
        if (e.radius <= 0) return {};
    } else if (r.type == "LWPOLYLINE") {
        e.kind = Kind::Polyline;
        e.closed = intNum(t, 70) & 1;
        e.constantWidth = num(t, 43);
        for (const auto& p : t) {
            bool ok = false;
            double n = p.raw.toDouble(&ok);
            if (p.code == 10) {
                e.points.append({n, 0});
                e.bulges.append(0);
                e.widths.append({0, 0});
            } else if (p.code == 20 && !e.points.isEmpty()) {
                e.points.last().setY(n);
            } else if (p.code == 42 && !e.bulges.isEmpty()) {
                e.bulges.last() = n;
            } else if (p.code == 40 && !e.widths.isEmpty()) {
                e.widths.last().first = n;
            } else if (p.code == 41 && !e.widths.isEmpty()) {
                e.widths.last().second = n;
            }
        }
        if (e.points.size() < 2) return {};
    } else {
        return {};   // 本适配器不支持：返回空，原记录仍保留
    }
    return e;
}
```

值得单独记住的细节：

- **角度**：DXF 圆弧角度是度，逆时针从 +X 起。`sweep` 用 `normalizeAngle(51-50)`，
  保证 `[0,360)`；椭圆 `42` 是参数区间，不是角度。
- **挤出方向**：`210/220/230` 不是 `(0,0,1)` 或 `30/31/38` 不为 0 时，是真正的 3D/高程对象。
  本适配器直接跳过，避免把 3D 投影成错误的二维图。
- **颜色**：`62=256` 是 BYLAYER，`62=0` 是 BYBLOCK；`420` 是 24 位真彩。
  兼容旧版写回时还要把真彩映射回 ACI。
- **SOLID/TRACE**：四个角在 DXF 里是"交叉顺序"（10,11,13,12），画成填充轮廓时要注意。
- **HATCH**：只画"闭合边界"预览，并标 `readOnly=true`；图案填充线不重画，避免误导。
- **SPLINE**：只做离散预览，标 `readOnly`，不参与长度/间距计算。
- **TEXT/MTEXT**：MTEXT 的 `\P`、`\U+XXXX`、`\M+` 编码要处理；复杂格式无法无损编辑，
  所以预览默认只读。
- **DIMENSION**：不要按 `10` 定义点直接画。外部标注的几何在匿名块里，
  应该通过块引用展开（见 `dimensionReference`）。本软件创建的标注在 CADWB XDATA
  中用 `1071` 记录类型（0 对齐、1 水平、2 垂直、3 半径、4 直径、5 角度），
  各类型的点布局与尺寸线/箭头生成集中在 `src/core/DimensionLayout.cpp`。

转换完成后必须做**几何合理性检查**（`DxfAdapter.cpp:76`）：

```cpp
bool saneGeometry(const Entity& e, double limit) {
    for (auto p : e.points) if (!geo::finite(p) || std::abs(p.x()) > limit) return false;
    for (double v : {e.radius, e.height, e.constantWidth, e.textBoxWidth})
        if (!std::isfinite(v) || std::abs(v) > limit) return false;
    return true;
}
```

因为 DXF 里出现 `1e300` 或 `nan` 并不罕见，直接进画布会导致索引/包围盒全部污染。

### 2.5 第五步：块展开（INSERT）

`INSERT` 不是图元，是"把一个块定义按基点和变换实例化"。

正确顺序（`transformInsert`）：

```text
1. 平移到块基点：p -= block.base
2. 缩放：p *= (sx, sy)
3. 阵列偏移：p += (col * 44, row * 45)
4. 旋转：绕原点旋转 INSERT 的 50 角度
5. 平移到插入点：p += INSERT 的 10/20
```

工程限制：

- **非等比缩放**不能安全作用于圆、圆弧、椭圆、带宽度/bulge 的多段线，应放弃该实例并警告。
- 块必须检测循环引用（`active` 集合）和最大深度。
- `62=0`（BYBLOCK）的颜色要由父 INSERT 继承；图层为 `0` 的子对象继承 INSERT 图层。
- `66=1` 表示后面还有 `ATTRIB`，展开时可能不完整，标 `complete=false`。
- 展开出来的子对象 `sourceKey = INSERT 的 key + "/" + 序号`。
  这样删除任意一个子对象都能追溯到整条 INSERT。

### 2.6 第六步：组装 Document

`parse()` 最后要做的事：

```cpp
Document d;
d.sourceDxf = bytes;                  // 保留原始字节，保存时作为模板
d.units = ...;                        // 从 HEADER 的 $INSUNITS 读
for (每个图元) {
    d.load(e);                        // 分配 EntityId，插入 entities
    d.baseline.insert(e.sourceKey, e);// 保存时的"原始版本"
    if (!d.layers.contains(e.layer)) d.layers.insert(e.layer, Layer{e.layer});
}
d.sourceLayers = d.layers;            // 图层原始状态，用于只写回真正改过的字段
d.markSaved();
```

`baseline` 是保存逻辑的关键：

- `baseline[sourceKey]` = 刚读进来时的 `Entity`。
- `entities[id]` = 当前编辑后的 `Entity`。
- 两者相等 → 这条源记录没改，保存时原样输出。
- 两者不等 → 用 `updated(record, entity)` 就地更新几何字段。
- 只读预览被删 → 记录进 `deletedSources`。

---

## 3. 编辑实现：不要直接改 `entities`

### 3.1 唯一正确的入口是 `commit`

`Document::commit`（`src/core/Document.cpp:35`）签名：

```cpp
QVector<EntityId> commit(QString label,
                         QVector<Entity> before,
                         QVector<Entity> after);
```

规则：

- `before` 为空、`after` 非空 → 新增；`after` 里的 `id == 0` 会自动分配。
- `before` 非空、`after` 为空 → 删除。
- 都有 → 修改（通常 `before` 和 `after` 的 `id` 一一对应）。
- `before == after` → 空操作，不产生撤销记录。
- 返回 `after` 最终使用的 id，方便选中新对象。

**不要**直接 `document.entities[id] = e;`，否则：

- 撤销栈没有记录。
- `modified()` 不会变化。
- 画布/空间索引收不到 change log。
- 保存时 `baseline` 对比仍然认为"没改"。

### 3.2 修改一批对象（示例：所有直线右移 10）

```cpp
QVector<cad::Entity> before, after;
for (auto it = doc.entities.cbegin(); it != doc.entities.cend(); ++it) {
    const cad::Entity& e = it.value();
    if (e.kind != cad::Kind::Line) continue;
    if (!doc.editable(e.id)) continue;        // 只读预览、锁定/隐藏层不能动
    before.append(e);
    cad::Entity moved = e;
    moved.translate({10, 0});
    after.append(moved);
}
doc.commit("直线右移", before, after);
```

`Entity::translate/rotate/mirror` 已经处理好圆、弧、椭圆、bulge、文字旋转。

### 3.3 新增一个圆

```cpp
cad::Entity circle;
circle.kind = cad::Kind::Circle;
circle.layer = doc.currentLayer;
circle.points = {{50, 50}};
circle.radius = 10;
circle.color = QColor("#ff0000");   // 无效颜色 = BYLAYER

auto ids = doc.commit("添加圆", {}, {circle});
```

注意：新建对象的 `sourceKey` 必须为空。`sourceKey` 是"来源于哪条 DXF 记录"的身份，
手工填会导致保存逻辑找不到记录而报错。

### 3.4 删除

```cpp
QSet<cad::EntityId> ids = ...;
doc.deleteEntities(ids);
```

删除只读预览（例如外部 DIMENSION 展开出的一堆子图元）时，
`deletionTargets()` 会把整组 `sourceKey` 根记录一起删掉，并把根记录 key 放进
`deletedSources`。保存时 `serialize()` 会跳过这条记录，并级联删除 `OBJECTS` 里的
扩展字典/DIMASSOC，避免独立 CAD 软件打开时"自动修复悬空属主"。

### 3.5 图层与单位

```cpp
auto next = doc.layers;
next["WIRES"].visible = false;
next["WIRES"].locked = true;
next["WIRES"].color = QColor("#00ff00");
doc.changeLayers("图层设置", next);

doc.setUnits(4);   // 4 = mm
```

保存时只改动真正变化的字段（`70`、`62`、`420`、`370`），
未改的线型、打印样式等保持源文件原样。

### 3.6 只读预览的边界

导入的 MTEXT、图案 HATCH、SPLINE、外部标注块等，会带 `readOnly=true`。
含义不是"绝对不能碰"，而是：

- **不能改几何**：`editable()` 返回 false，`moveEntities()` 会跳过。
- **不能删除单个预览子对象**：删除会升级为删除整条源记录。
- **文字可以改**：`editText()` 专门允许改 TEXT/MTEXT 内容和字高/位置，
  保存时通过 `textEditByRecord` 就地替换原记录的 `1/3` 组码，不新增对象。
- **标注只能改文字**：`dimensionTextKey` 非空时，`<>` 保留自动实测值，
  且新建匿名块 `*DCADTEXT...` 承载新文字，旧块保留，避免影响其他实例。

判断一个对象能不能编辑：

```cpp
if (!doc.editable(id)) { /* 只读预览或图层锁定/隐藏 */ }
if (doc.textEditable(id)) { doc.editText(id, "NEW"); }
```

---

## 4. 保存实现：这是最容易写错的部分

### 4.1 两种策略

| 策略 | 做法 | 优点 | 缺点 |
| --- | --- | --- | --- |
| A. 对象模型重写 | 遍历所有 `Entity`，生成全新 ENTITIES | 简单 | 丢失线型、XDATA、OBJECTS、图纸空间、块定义…… |
| B. 源记录增量更新 | 以 `sourceDxf` 为模板，逐条记录判断改没改 | 最大程度保真 | 实现复杂，必须处理句柄/属主/表计数 |

本项目选 **B**。学习时建议先写 A 跑通闭环，再按第 4.2 节升级到 B。

### 4.2 B 策略的骨架

```cpp
QByteArray serialize(const Document& d) {
    // 1) 当前对象分成两类
    QHash<QString, Entity> current;    // 有 sourceKey：来自源记录
    QVector<Entity> additions;         // sourceKey 为空：新对象
    for (const auto& e : d.entities) {
        if (e.sourceKey.isEmpty()) additions.append(e);
        else current.insert(e.sourceKey, e);
    }

    // 2) 以源文件为模板解析出记录
    auto sourceTags = parseTags(d.sourceDxf);
    auto recs = records(sourceTags);

    // 3) 逐条输出
    Tags out;
    for (auto r : recs) {
        if (model(r) && d.deletedSources.contains(r.key)) continue;   // 删除
        if (r.section == "ENTITIES" && r.type == "ENDSEC")
            for (const auto& e : additions) out += fresh(e);          // 新增
        if (model(r) && d.importedKeys.contains(r.key)) {
            auto it = current.find(r.key);
            if (it == current.end()) continue;
            if (*it != d.baseline.value(r.key))
                r.tags = updated(r, *it);                            // 修改
        }
        out += r.tags;                                               // 未改：原样
    }
    return encode(out);
}
```

`updated()` 的原则：

- 保留所有原有组码和顺序：句柄 `5`、子类标记 `100`、线型 `6`、XDATA `1001+`。
- 只替换几何相关组码。
- 对 `LWPOLYLINE` 是"重建顶点块"，但对 `POLYLINE/VERTEX` 是逐个顶点改。
- 修改颜色时先删 `62/420`，再插入 `62=256` 和（可选）`420`。
  插入位置要在 `AcDbEntity` 子类标记之后，否则 AutoCAD 会报结构错误。

`fresh()` 生成新对象：

```cpp
Tags fresh(const Entity& e) {
    Tags t{tag(0, type(e.kind)), tag(100, "AcDbEntity"), tag(8, e.layer)};
    if (e.color.isValid()) t.append(tag(420, double(e.color.rgb() & 0xffffff)));
    if (e.kind == Kind::Line) {
        t.append(tag(100, "AcDbLine"));
        addPoint(t, 10, e.points[0]);
        addPoint(t, 11, e.points[1]);
    } else if (e.kind == Kind::Circle || e.kind == Kind::Arc) {
        t.append(tag(100, "AcDbCircle"));
        addPoint(t, 10, e.points[0]);
        t.append(tag(40, e.radius));
        if (e.kind == Kind::Arc) {
            t.append(tag(100, "AcDbArc"));
            t.append(tag(50, e.start));
            t.append(tag(51, e.start + e.sweep));
        }
    } else if (e.kind == Kind::Polyline || e.kind == Kind::Rectangle) {
        t += {tag(100, "AcDbPolyline"),
              tag(90, double(e.points.size())),
              tag(70, e.closed ? 1. : 0.),
              tag(43, e.constantWidth)};
        for (qsizetype i = 0; i < e.points.size(); ++i) {
            addPoint(t, 10, e.points[i]);
            t += {tag(40, e.widths.value(i).first),
                  tag(41, e.widths.value(i).second),
                  tag(42, e.bulges.value(i))};
        }
    }
    // ...
    return t;
}
```

### 4.3 保存时必须补的"文件级卫生"

这是很多自研 DXF 写出来在 AutoCAD 里打不开的原因：

1. **句柄唯一**：新记录必须分配 `5`，从 `$HANDSEED` 之后继续，且更新 `$HANDSEED`。
   `BLOCK_RECORD`、`TABLE`、`LAYER` 也都要句柄。
2. **属主 `330`**：表记录属于 TABLE，块内对象属于 BLOCK_RECORD。
3. **表计数 `70`**：`ENDTAB` 前的记录数要对，否则读者会"修复"。
4. **注册应用**：写 CADWB 自定义 XDATA 前，`APPID` 表里必须有 `CADWB`。
5. **子类标记 `100`**：`AcDbEntity → AcDbLine` 等顺序不能乱。
6. **旧版本兼容**：`AC1015` 以前不支持真彩 `420`、椭圆、复杂标注；
   要么降级为 ACI + `POLYLINE`，要么明确拒绝新增这些对象。
7. **匿名块**：标注需要 `*D...` 块定义 + `BLOCK_RECORD` + `DIMENSION` 的 `2` 组码。

本项目的这些逻辑集中在 `serialize()` 后半段（`DxfAdapter.cpp:975-1041`）。
初学时可以先不写全，但要记住：**只生成 ENTITIES 段，很多 CAD 软件仍能打开，
但一编辑/一审计就会出问题。**

### 4.4 原子落盘与源文件保护

```cpp
void DxfAdapter::write(const Document& d, const QString& path,
                       const std::function<void()>& beforeCommit) {
    protectSources(d, path);              // 派生图纸不能覆盖源 DXF/DWG
    auto data = serialize(d);
    QSaveFile file(path);
    file.setDirectWriteFallback(false);   // 失败时不要偷偷直写
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
        throw std::runtime_error("DXF 保存失败：" + file.errorString().toStdString());
    protectSources(d, path);              // 防止写临时文件期间被替换/软链接
    if (beforeCommit) beforeCommit();     // 让调用方再检查一次"目标没被别人改"
    if (!file.commit()) throw std::runtime_error("DXF 保存失败：" + file.errorString().toStdString());
}
```

`QSaveFile` 的价值：先写临时文件，`commit()` 时才原子替换。
如果序列化中途抛异常，目标文件保持原样，不会变成半截文件。

---

## 5. 用本仓库的 API 做练习

### 5.1 最小完整程序

```cpp
#include "io/DxfAdapter.h"
#include "core/Document.h"
#include <QColor>

int main() {
    try {
        // 读
        cad::Document doc = cad::io::DxfAdapter::read("input.dxf");

        // 看警告：不支持的对象、只读预览、单位问题都在这里
        for (const auto& w : doc.warnings)
            qWarning().noquote() << w;

        // 列出所有直线
        for (auto it = doc.entities.cbegin(); it != doc.entities.cend(); ++it) {
            const cad::Entity& e = it.value();
            if (e.kind == cad::Kind::Line)
                qInfo() << e.id << e.layer << e.points[0] << e.points[1];
        }

        // 改：所有直线右移 5
        QVector<cad::Entity> before, after;
        for (auto it = doc.entities.cbegin(); it != doc.entities.cend(); ++it) {
            const cad::Entity& e = it.value();
            if (e.kind != cad::Kind::Line || !doc.editable(e.id)) continue;
            before.append(e);
            cad::Entity moved = e;
            moved.translate({5, 0});
            after.append(moved);
        }
        doc.commit("整体右移", before, after);

        // 增：一个红色圆
        cad::Entity circle;
        circle.kind = cad::Kind::Circle;
        circle.layer = doc.currentLayer;
        circle.points = {{100, 100}};
        circle.radius = 20;
        circle.color = QColor("#ff0000");
        doc.commit("添加圆", {}, {circle});

        // 存
        cad::io::DxfAdapter::write(doc, "output.dxf");
        return 0;
    } catch (const std::exception& e) {
        qCritical() << "失败：" << e.what();
        return 1;
    }
}
```

### 5.2 加入构建

在 `tests/native/CMakeLists.txt` 末尾加：

```cmake
add_executable(dxf_demo dxf_demo.cpp)
target_link_libraries(dxf_demo PRIVATE cad_core cad_io)
```

然后：

```powershell
cmake --build build --target dxf_demo
.\build\bin\dxf_demo.exe
```

> 注意 `cad_io` 依赖 `cad_core` 和 `Qt6::Core`，`cad_core` 只依赖 Core/Gui 数值类型，
> 不需要 Widgets。写批处理工具时不要链接 `cad_ui`。

### 5.3 读取时不落盘、直接解析字节

```cpp
QByteArray bytes = ...;                       // 来自网络/数据库/内存
cad::Document doc = cad::io::DxfAdapter::parse(bytes);
```

`parse()` 不设置 `path/title`；二进制 DXF 会转成 ASCII 工作副本并加警告，
保存时必须另存为新文件（`Document::protectedSourcePaths` 会拦住覆盖原文件）。

### 5.4 带取消和资源上限

```cpp
cad::io::DxfReadOptions opt;
opt.maxBytes = 64LL * 1024 * 1024;
opt.maxRecords = 500000;
opt.cancelled = [&] { return userPressedCancel; };
auto doc = cad::io::DxfAdapter::read(path, opt);
```

超限会抛 `std::runtime_error`（内部 `ReadBudgetExceeded` 也继承它），
调用方统一捕获即可。UI 里应放到 `QtConcurrent` 后台线程，工作线程只拿 `Document` 值快照，
不碰任何 `QWidget`。

---

## 6. 常见坑清单

### 读取

- [ ] CRLF：值末尾的 `\r` 必须去掉。
- [ ] BOM：`\xEF\xBB\xBF` 不能当成组码。
- [ ] 空行：只允许出现在文件末尾，中间空行要明确报错还是跳过。
- [ ] 组码范围：`0..1071`，二进制 R12 还有 `255` 扩展码。
- [ ] 重复组码：`10/20/40/41/42` 必须按顶点遍历，不能只取第一个。
- [ ] `POLYLINE + VERTEX + SEQEND`：不能拆开写回。
- [ ] `bulge`：`tan(θ/4)`，不是角度；正数逆时针。
- [ ] 圆弧扫角：`51 < 50` 时要 `+360`，否则变成负扫角。
- [ ] 椭圆：`40` 是短轴/长轴比，`41/42` 是参数区间。
- [ ] 3D/高程：`210/220/230`、`30/31/38` 不为 0 时不要硬投影。
- [ ] `INSERT` 非等比缩放：圆、弧、文字、带宽多段线不能简单乘。
- [ ] 块循环引用：`A 引用 B，B 引用 A` 必须检测。
- [ ] 图纸空间：`67=1` / `410=Layout` 不是模型空间。
- [ ] 编码：`\U+XXXX`、`\M+1xxxx`（Shift_JIS/GBK/Big5 等）要解码；
      写回时非 ASCII 字符应转义，避免编码错乱。
- [ ] MTEXT：`\P` 段落、`{}` 分组、`\S` 堆叠、`^J` 换行；显示近似不等于可无损编辑。
- [ ] 单位：`$INSUNITS=0` 表示未声明，不要擅自当 mm；工程计算前必须确认。
- [ ] 数值合法性：`nan/inf/1e300` 直接跳过并警告，不要进空间索引。

### 编辑

- [ ] 只改 `entities[id]` 不调用 `commit()`，撤销和保存都会错。
- [ ] 手工给新对象填 `sourceKey`，保存时找不到源记录。
- [ ] 修改 `readOnly` 预览的几何，保存时被 `serialize()` 拒绝。
- [ ] 删除只读预览的单个子对象，实际应删除整条 INSERT/DIMENSION 实例。
- [ ] 锁定/隐藏图层上的对象仍被程序修改。
- [ ] `id` 跨撤销/重做复用：持久化时不要依赖 `EntityId`，用 `sourceKey`。

### 保存

- [ ] 新记录没有 `5` 句柄，或 `$HANDSEED` 没更新。
- [ ] 表记录计数 `70` 没更新。
- [ ] 写 XDATA 前没注册 `APPID`。
- [ ] 删除实体后没清理 `OBJECTS` 里的扩展字典/DIMASSOC，导致悬空 `330`。
- [ ] 修改颜色时 `62/420` 位置插错，破坏 `AcDbEntity` 子类结构。
- [ ] 旧版 DXF 写入新版对象（椭圆、真彩、标注）。
- [ ] 用 `QFile` 直接覆盖源文件；应该用 `QSaveFile` + 源路径保护。
- [ ] 保存前后没有校验"目标文件是否被外部修改"。

---

## 7. 如何验证你写对了

本仓库的测试模式值得直接照搬：

1. **往返幂等**（最强的一条）：
   ```cpp
   auto bytes = DxfAdapter::serialize(Document::demo());
   for (int i = 0; i < 3; ++i) {
       auto next = DxfAdapter::serialize(DxfAdapter::parse(bytes));
       QCOMPARE(next, bytes);   // 第一次之后必须逐字节稳定
       bytes = next;
   }
   ```
   位置：`tests/native/CoreTests.cpp:470`。

2. **改完再读回**：
   ```cpp
   auto d = DxfAdapter::parse(source);
   auto before = d.entities.values().toVector();
   auto after = before;
   after[0].translate({2, 3});
   d.commit("移动", before, after);
   auto reread = DxfAdapter::parse(DxfAdapter::serialize(d));
   QCOMPARE(reread.entities.begin()->points[0], QPointF(2, 3));
   ```
   位置：`tests/native/CoreTests.cpp:523`。

3. **未知数据必须保留**：
   源文件里放 `DASHED` 线型、`CUSTOM` XDATA、图纸空间 `TEXT`、`HATCH`，
   改一条线后保存，断言这些字符串还在。

4. **互操作**：
   用 Python `ezdxf` 打开输出文件并 `audit()`；`tests/native/DxfInterop.py`
   就是这种思路。自己写的话，`pip install ezdxf` 后：
   ```python
   import ezdxf
   doc = ezdxf.readfile("output.dxf")
   auditor = doc.audit()
   assert not auditor.has_errors
   ```

5. **恶意输入**：
   截断文件、缺少 `EOF`、巨大顶点数、二进制头损坏、循环块引用，
   都应抛异常而不是崩溃或吃光内存。

---

## 8. 建议的学习路径

1. **第一天**：用第 2.1–2.4 节代码读一个只有 `LINE/CIRCLE/ARC/LWPOLYLINE` 的 DXF，
   打印每个实体的类型、图层、坐标。
2. **第二天**：写最小 writer，把内存实体重新生成 `ENTITIES` 段（策略 A）。
   用 `ezdxf` 打开验证。
3. **第三天**：升级为策略 B：保留源 `sourceDxf`，只替换改动的记录；
   跑通"移动一条线 + 保存 + 再读回"。
4. **第四天**：加入 `INSERT` 展开和图层表读写。
5. **第五天**：加入 `QSaveFile`、取消、资源上限、警告汇总。
6. **进阶**：块展开的非等比缩放、MTEXT 格式、DIMENSION 匿名块、二进制 DXF、
   `ezdxf` 互操作矩阵、性能基准。

---

## 9. 一页速查

```text
读取：
  readTags(bytes) -> splitRecords(tags) -> convert(record) -> Document
  保留 sourceDxf；baseline[sourceKey] = 原始 Entity

编辑：
  Document::commit(label, before, after)
  Document::moveEntities(ids, delta)
  Document::editText(id, text, height, position)
  Document::deleteEntities(ids)
  Document::changeLayers(label, nextLayers)
  Document::setUnits(code)

保存：
  serialize(doc)  // 未改原样、改了 updated()、删了跳过、新增 fresh()
  write(doc, path) // QSaveFile 原子提交 + protectSources

判断：
  editable(id)      -> 可改几何
  textEditable(id)  -> 可改文字
  readOnly == true  -> 只读预览，不能改几何
  sourceKey.isEmpty() -> 新对象
```

把这三句话记牢，DXF 读写就不会走偏：

1. **组码先看类型，再看含义。**
2. **源文件是模板，不是草稿。**
3. **所有修改走 `commit()`，所有保存走 `write()`。**
