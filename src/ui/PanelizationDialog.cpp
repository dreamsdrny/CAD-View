#include "PanelizationDialog.h"
#include "PanelParameterSections.h"
#include "CadCanvas.h"
#include "core/ContourOperations.h"
#include "engineering/PanelSizeEstimate.h"
#include "engineering/PanelArrayAnalysis.h"
#include "io/DwgAdapter.h"
#include "io/FileSafety.h"
#include <QtConcurrent>
#include <QFutureWatcher>
#include <QSignalBlocker>
#include <QTextDocument>
#include <QShortcut>
#include <QPageLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QButtonGroup>
#include <QSettings>
#include <QSplitter>
#include <QScrollArea>
#include <QTabWidget>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QTimer>
#include <QFileDialog>
#include <QMessageBox>
#include <QColorDialog>
#include <QFileInfo>
#include <QDir>
#include <QTemporaryDir>
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QPdfWriter>
#include <QProgressDialog>
#include <QHash>
#include <QPainter>
#include <QScreen>
#include <QGuiApplication>
#include <QResizeEvent>
#include <QShowEvent>
#include <functional>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <limits>

namespace cad::ui {
namespace {
class PanelCanvas : public CadCanvas {
public:
    using CadCanvas::CadCanvas;
    std::function<void(QPointF)> point;
    std::function<int(QPointF)> pickPlacement;
    std::function<void(int,QPointF)> movedPlacement;
    std::function<QPair<int,int>(QPointF)> pickBridge;
    std::function<void(int,int,QPointF)> movedBridge;
    // Rail inner-edge and dimension-line dragging (preview only).
    std::function<int(QPointF)> pickRail;
    std::function<void(int,QPointF)> movedRail;
    std::function<int(QPointF)> pickDimension;
    std::function<void(int,QPointF)> movedDimension;
    // Flush any debounced regeneration before hit-testing so handles always
    // match the current input values.
    std::function<void()> beforePick;
    QVector<engineering::panel::Bridge> bridgeHandles;
    int selectedBridge=-1,dragBridge=-1,dragHandle=-1;QPointF bridgeStart,bridgeDelta;
    int dragPlacement=-1;QPointF placementStart;
    int dragRail=-1,dragDim=-1;QPointF railStart,dimStart;
    bool previewOnly=false;
    bool autoFit=true;
    bool fitOnNextShow=false;
protected:
    void mousePressEvent(QMouseEvent* e) override {
        setFocus(Qt::MouseFocusReason);
        if(e->button()==Qt::LeftButton&&beforePick)beforePick();
        if(e->button()==Qt::MiddleButton)autoFit=false;
        if(point&&e->button()==Qt::LeftButton){point(modelAt(e->position()));return;}
        if(previewOnly&&e->button()==Qt::LeftButton&&pickBridge){auto hit=pickBridge(e->position());dragBridge=hit.first;dragHandle=hit.second;
            if(dragBridge>=0){selectedBridge=dragBridge;bridgeStart=modelAt(e->position());bridgeDelta={};autoFit=false;setFocus();update();return;}}
        if(previewOnly&&e->button()==Qt::LeftButton&&pickRail){int side=pickRail(e->position());if(side>=0){dragRail=side;railStart=modelAt(e->position());autoFit=false;setFocus();update();return;}}
        if(previewOnly&&e->button()==Qt::LeftButton&&pickDimension){int g=pickDimension(e->position());if(g>=0){dragDim=g;dimStart=modelAt(e->position());autoFit=false;setFocus();update();return;}}
        if(previewOnly&&e->button()==Qt::LeftButton&&pickPlacement){auto p=modelAt(e->position());dragPlacement=pickPlacement(p);placementStart=p;if(dragPlacement>=0){autoFit=false;setFocus();return;}}
        if(!previewOnly||e->button()==Qt::MiddleButton)CadCanvas::mousePressEvent(e);
    }
    void mouseDoubleClickEvent(QMouseEvent*) override {}
    void wheelEvent(QWheelEvent* e) override {autoFit=false;CadCanvas::wheelEvent(e);}
    void mouseMoveEvent(QMouseEvent* e) override {if(dragBridge>=0){bridgeDelta=modelAt(e->position())-bridgeStart;update();return;}if(dragRail>=0||dragDim>=0){update();return;}CadCanvas::mouseMoveEvent(e);}
    void mouseReleaseEvent(QMouseEvent* e) override {
        if(e->button()==Qt::LeftButton&&dragRail>=0){int side=dragRail;dragRail=-1;if(movedRail)movedRail(side,modelAt(e->position())-railStart);update();return;}
        if(e->button()==Qt::LeftButton&&dragDim>=0){int g=dragDim;dragDim=-1;if(movedDimension)movedDimension(g,modelAt(e->position())-dimStart);update();return;}
        if(e->button()==Qt::LeftButton&&dragBridge>=0){int index=dragBridge,handle=dragHandle;dragBridge=-1;bridgeDelta={};if(movedBridge)movedBridge(index,handle,modelAt(e->position())-bridgeStart);update();return;}
        if(e->button()==Qt::LeftButton&&dragPlacement>=0){int index=dragPlacement;dragPlacement=-1;if(movedPlacement)movedPlacement(index,modelAt(e->position())-placementStart);return;}
        if(!previewOnly||e->button()==Qt::MiddleButton)CadCanvas::mouseReleaseEvent(e);
    }
    void paintEvent(QPaintEvent* event) override {
        CadCanvas::paintEvent(event);if(selectedBridge<0||selectedBridge>=bridgeHandles.size())return;
        auto b=bridgeHandles[selectedBridge];if(dragBridge>=0){if(dragHandle!=1)b.a+=bridgeDelta;if(dragHandle!=0)b.b+=bridgeDelta;}
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setPen(QPen(QColor("#ffe07a"),2,Qt::DashLine));p.drawLine(screenAt(b.a),screenAt(b.b));
        p.setBrush(QColor("#ffe07a"));for(auto point:{b.a,b.b})p.drawEllipse(screenAt(point),5,5);
        p.setBrush(Qt::NoBrush);p.drawRect(QRectF(screenAt((b.a+b.b)/2)-QPointF(4,4),QSizeF(8,8)));
    }
    void resizeEvent(QResizeEvent* e) override {CadCanvas::resizeEvent(e);if(previewOnly&&autoFit)fitDrawing();}
    void showEvent(QShowEvent* e) override {CadCanvas::showEvent(e);if(fitOnNextShow){fitOnNextShow=false;fitDrawing();}else if(previewOnly&&autoFit)fitDrawing();}
    void keyPressEvent(QKeyEvent* e) override {if(e->key()==Qt::Key_Home)autoFit=true;else if(e->key()==Qt::Key_Plus||e->key()==Qt::Key_Equal||e->key()==Qt::Key_Minus||e->key()==Qt::Key_Left||e->key()==Qt::Key_Right||e->key()==Qt::Key_Up||e->key()==Qt::Key_Down)autoFit=false;if(!previewOnly||e->key()!=Qt::Key_Delete)CadCanvas::keyPressEvent(e);}
};
QDoubleSpinBox* number(QString name,double initial,double minimum=0) {
    auto* box=new QDoubleSpinBox;box->setObjectName(name);box->setDecimals(6);box->setRange(minimum,1e6);box->setValue(initial);return box;
}
QCheckBox* check(QString text,QString name,bool value=false) {
    auto* box=new QCheckBox(text);box->setObjectName(name);box->setChecked(value);return box;
}
QString errorText(const std::exception& e){return QString::fromUtf8(e.what());}
QDoubleSpinBox* materialNumber(QString name,double initial,double maximum=100000) {
    auto* box=new QDoubleSpinBox;box->setObjectName(name);box->setDecimals(6);box->setRange(0,maximum);box->setValue(initial);return box;
}
QSpinBox* materialCount(QString name,int initial,int maximum) {
    auto* box=new QSpinBox;box->setObjectName(name);box->setRange(0,maximum);box->setValue(initial);return box;
}
QString percentage(double n){return cad::value(n,2)+"%";}
QString signedNumber(qint64 n){return (n>0?"+":"")+QString::number(n);}
// Factory WPNL examples shared by the material picker and the dimension-driven
// auto Array / Panel utilization estimate page. Sizes are the EFFECTIVE working
// dimensions (the vendor's 0.4" gift allowance is already excluded), so packing
// and utilization use them directly with gift = 0.
struct WpnlExample { double widthInch,heightInch; };
const QVector<WpnlExample>& wpnlExamples() {
    static const QVector<WpnlExample> values{{18.4,24.4},{20.4,24.4},{21.0,24.0},{21.4,24.4},{24.0,24.0},{28.4,32.4},{36.0,48.0},{40.0,48.0}};
    return values;
}
QWidget* sizeEstimatePage(CadCanvas* source,QLabel* selectionSummary,std::function<double()> sourceScale) {
    auto* page=new QWidget;auto* layout=new QVBoxLayout(page);
    auto* hint=new QLabel("只测框选几何的 X/Y 外包长宽，不要求闭合，也不计算不规则 PCS 面积。请只选择单 PCS 外形线；文字、标注、填充、只读预览自动排除，但普通中心线 / 外部线仍需手动取消。此页独立于真实轮廓拼版，不生成加工图。");
    hint->setWordWrap(true);layout->addWidget(hint);
    auto* reread=new QPushButton("重新读取原图框选长宽");reread->setObjectName("panelEstimateMeasure");layout->addWidget(reread);
    auto* detectArray=new QPushButton("识别当前图已有拼版 Array（尺寸 / PCS 数）");detectArray->setObjectName("panelEstimateDetectArray");detectArray->setToolTip("直接分析当前图纸：从重复的 PCS 闭合轮廓统计 PCS 数，从阵列外框 / 工艺边测量 Array 尺寸，再按下方 Panel 尺寸表比较利用率与 Array / PCS 数量。");layout->addWidget(detectArray);
    auto* arrayDetectedInfo=new QLabel;arrayDetectedInfo->setObjectName("panelEstimateArrayInfo");arrayDetectedInfo->setWordWrap(true);arrayDetectedInfo->setTextFormat(Qt::PlainText);layout->addWidget(arrayDetectedInfo);
    auto* body=new QHBoxLayout;layout->addLayout(body,1);
    auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setMinimumWidth(270);auto* inputs=new QWidget;scroll->setWidget(inputs);auto* form=new QFormLayout(inputs);body->addWidget(scroll);
    auto count=[](QString name){auto* w=new QSpinBox;w->setObjectName(name);w->setRange(1,400);w->setValue(2);return w;};
    auto* rows=count("panelEstimateRows");auto* cols=count("panelEstimateColumns");form->addRow("行数",rows);form->addRow("列数",cols);
    auto* rotation=new QComboBox;rotation->setObjectName("panelEstimateRotation");rotation->addItems({"0°","90°","180°","270°"});form->addRow("整体旋转",rotation);
    auto mm=[&](QString label,QString name,double initial){auto* w=number(name,initial);w->setSuffix(" mm");form->addRow(label,w);return w;};
    auto* pcsX=mm("PCS X（0=用框选）","panelEstimatePcsX",0);auto* pcsY=mm("PCS Y（0=用框选）","panelEstimatePcsY",0);
    for(auto* w:{pcsX,pcsY})w->setToolTip("手动输入 PCS 外包长宽；两项都大于 0 时优先于框选结果。自动行列模式按此尺寸搜索 Array。");
    auto* gapX=mm("X 连接间距", "panelEstimateGapX",2);auto* gapY=mm("Y 连接间距", "panelEstimateGapY",2);
    for(auto* w:{gapX,gapY})w->setToolTip("相邻 PCS 外扩包络之间的空隙 / 连接跨度，只在相邻块之间计一次；不是连接筋条的宽度。此页不验证实际连接筋。");
    auto* expandX=mm("X 单边外扩", "panelEstimateExpandX",0);auto* expandY=mm("Y 单边外扩", "panelEstimateExpandY",0);
    for(auto* w:{expandX,expandY})w->setToolTip("每个 PCS 在当前旋转后的 X / Y 两侧分别外扩，宽 / 高各加两倍；仅作尺寸包络，不生成轮廓偏置或刀路。");
    auto* left=mm("左总预留", "panelEstimateLeft",5);auto* right=mm("右总预留", "panelEstimateRight",5);
    auto* bottom=mm("下总预留", "panelEstimateBottom",5);auto* top=mm("上总预留", "panelEstimateTop",5);
    for(auto* w:{left,right,bottom,top})w->setToolTip("已包含该边连接空隙及工艺边的总预留，不再重复叠加工艺边宽。");
    auto* autoMode=new QCheckBox("自动行列 + 多 Panel 利用率");autoMode->setObjectName("panelEstimateAuto");
    autoMode->setToolTip("按 PCS 尺寸自动搜索 Array 行列（≤20×20 且 ≤400 PCS），对下方每个 Panel 尺寸计算可放 Array 数量与面积利用率。");
    form->addRow(autoMode);
    auto* arrayMode=new QCheckBox("固定 Array + 多 Panel 利用率（已有拼版或手动）");arrayMode->setObjectName("panelEstimateArrayMode");
    arrayMode->setToolTip("使用同一个 Array 外框和 PCS/Array 数比较下方所有 Panel，不随 Panel 改变 Array；可点上方“识别当前图已有拼版 Array”自动填入。");
    form->addRow(arrayMode);
    auto* arrayW=mm("Array 宽 X (mm)","panelEstimateArrayW",276.12);
    auto* arrayH=mm("Array 高 Y (mm)","panelEstimateArrayH",219.0);
    auto* arrayPcs=new QSpinBox;arrayPcs->setObjectName("panelEstimateArrayPcs");arrayPcs->setRange(1,1000000);arrayPcs->setValue(36);
    form->addRow("PCS / Array",arrayPcs);
    auto* allowRotate=new QCheckBox("允许 PCS 90° 方向");allowRotate->setObjectName("panelEstimateAllowRotate");allowRotate->setChecked(true);form->addRow(allowRotate);
    auto* panelGapX=mm("Panel 内 Array X 间距","panelEstimatePanelGapX",2);auto* panelGapY=mm("Panel 内 Array Y 间距","panelEstimatePanelGapY",2);
    auto* panelLeft=mm("Panel 左预留","panelEstimatePanelLeft",10);auto* panelRight=mm("Panel 右预留","panelEstimatePanelRight",10);
    auto* panelBottom=mm("Panel 下预留","panelEstimatePanelBottom",10);auto* panelTop=mm("Panel 上预留","panelEstimatePanelTop",10);
    auto* panelGiftEst=mm("Panel 厂商赠送边 (mm/轴)","panelEstimateGift",0);
    panelGiftEst->setToolTip("预设尺寸为有效工作尺寸（已扣厂商 0.4″ 赠送边），默认 0 不再重复扣除。若输入的是含赠送边的名义尺寸，可填赠送边（如 10.668 mm），排布与利用率按有效尺寸 = 名义 − 赠送边计算。");
    auto* panels=new QTableWidget(0,3);panels->setObjectName("panelEstimatePanels");panels->setHorizontalHeaderLabels({"名称","宽 mm","高 mm"});
    panels->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);panels->setMinimumHeight(120);form->addRow("Panel 尺寸表",panels);
    auto* panelButtons=new QHBoxLayout;
    auto* loadExamples=new QPushButton("载入 WPNL 示例");loadExamples->setObjectName("panelEstimatePanelsLoad");
    auto* addPanel=new QPushButton("添加");addPanel->setObjectName("panelEstimatePanelAdd");
    auto* removePanel=new QPushButton("删除");removePanel->setObjectName("panelEstimatePanelRemove");
    panelButtons->addWidget(loadExamples);panelButtons->addWidget(addPanel);panelButtons->addWidget(removePanel);form->addRow(panelButtons);
    auto* results=new QTableWidget(0,8);results->setObjectName("panelEstimateResults");
    results->setHorizontalHeaderLabels({"Panel mm","SET(Array) mm","行×列","PCS/SET","SET 数","总 PCS","利用率","方向"});
    results->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);results->setEditTriggers(QAbstractItemView::NoEditTriggers);results->setMinimumHeight(120);
    auto* rightBody=new QVBoxLayout;rightBody->addWidget(results);
    auto* canvas=new PanelCanvas(std::make_shared<Document>());canvas->previewOnly=true;canvas->grid=false;canvas->setObjectName("panelEstimatePreview");rightBody->addWidget(canvas,1);
    body->addLayout(rightBody,1);
    auto* summary=new QLabel;summary->setObjectName("panelEstimateSummary");summary->setWordWrap(true);summary->setTextFormat(Qt::PlainText);summary->setTextInteractionFlags(Qt::TextSelectableByMouse);layout->addWidget(summary);
    auto measured=std::make_shared<std::optional<engineering::panel::SelectionSize>>();
    auto arrayGrid=std::make_shared<std::pair<int,int>>(0,0);
    auto readPanels=[=]{
        QVector<engineering::panel::PanelSize> list;
        for(int row=0;row<panels->rowCount();++row) {
            bool okW=false,okH=false;
            double w=panels->item(row,1)?panels->item(row,1)->text().toDouble(&okW):0;
            double h=panels->item(row,2)?panels->item(row,2)->text().toDouble(&okH):0;
            if(!okW||!okH)throw std::runtime_error(QString("Panel 尺寸表第 %1 行宽高无效。").arg(row+1).toUtf8().constData());
            list.append({panels->item(row,0)?panels->item(row,0)->text():QString("Panel %1").arg(row+1),w,h});
        }
        return list;
    };
    auto clear=[canvas]{*canvas->document=Document{};canvas->synchronize();};
    auto fillExamples=[panels,panelGiftEst]{
        QSignalBlocker block(panels),bg(panelGiftEst);panels->setRowCount(0);panelGiftEst->setValue(0);
        for(const auto& example:wpnlExamples()){
            int row=panels->rowCount();panels->insertRow(row);
            panels->setItem(row,0,new QTableWidgetItem(QString("WPNL %1×%2″").arg(value(example.widthInch,2),value(example.heightInch,2))));
            panels->setItem(row,1,new QTableWidgetItem(value(example.widthInch*25.4,3)));
            panels->setItem(row,2,new QTableWidgetItem(value(example.heightInch*25.4,3)));
        }
    };
    auto effectivePcs=[=]() -> std::optional<QSizeF> {
        if(pcsX->value()>0&&pcsY->value()>0)return QSizeF(pcsX->value(),pcsY->value());
        if(*measured)return (**measured).bounds.size();
        return std::nullopt;
    };
    auto recalculate=[=]{
        auto pcs=effectivePcs();
        bool automatic=autoMode->isChecked();
        bool fixedArray=arrayMode->isChecked();
        rows->setEnabled(!automatic&&!fixedArray);cols->setEnabled(!automatic&&!fixedArray);rotation->setEnabled(!automatic&&!fixedArray);
        if(fixedArray) {
            try {
                const QSizeF array(arrayW->value(),arrayH->value());
                const int pcsPerArray=arrayPcs->value();
                engineering::panel::AutoArrayOptions o;
                o.panelGapX=panelGapX->value();o.panelGapY=panelGapY->value();
                o.panelLeft=panelLeft->value();o.panelRight=panelRight->value();o.panelBottom=panelBottom->value();o.panelTop=panelTop->value();
                o.giftPerAxis=panelGiftEst->value();
                auto list=readPanels();
                auto fits=engineering::panel::fixedArrayPanelFits(array,pcsPerArray,list,o);
                QSignalBlocker block(results);results->setRowCount(0);
                for(const auto& f:fits) {
                    int row=results->rowCount();results->insertRow(row);
                    QString gridText=QString("—");
                    if(arrayGrid->first>0&&arrayGrid->second>0&&qint64(arrayGrid->first)*arrayGrid->second==pcsPerArray)
                        gridText=QString("%1×%2").arg(arrayGrid->second).arg(arrayGrid->first);
                    QStringList cells{QString("%1 × %2").arg(value(f.panel.width,2),value(f.panel.height,2)),
                        f.arrays?QString("%1 × %2").arg(value(array.width(),2),value(array.height(),2)):QString("放不下"),
                        f.arrays?gridText:QString("—"),
                        QString::number(pcsPerArray),
                        QString::number(f.arrays),QString::number(f.totalPcs),
                        percentage(f.arrayUtilization),
                        f.arrays?QString("Array %1° / 排布 %2×%3").arg(f.arrayRotation).arg(f.rows).arg(f.columns):QString("—")};
                    for(int c=0;c<cells.size();++c)results->setItem(row,c,new QTableWidgetItem(cells[c]));
                }
                const auto& best=fits.first();
                QString grid=arrayGrid->first>0&&arrayGrid->second>0&&qint64(arrayGrid->first)*arrayGrid->second==pcsPerArray
                    ?QString("%1 行 × %2 列").arg(arrayGrid->first).arg(arrayGrid->second):QString("行列未识别 / 手动值");
                QString text=QString("已有 / 固定 Array + 多 Panel 利用率（尺寸估算，非加工图）\nArray 尺寸：%1 × %2 mm ｜ PCS/Array：%3（%4）\n")
                    .arg(value(array.width(),2),value(array.height(),2)).arg(pcsPerArray).arg(grid);
                if(best.arrays>0) {
                    text+=QString("最优 Panel：%1 × %2 mm（有效 %3 × %4 mm）→ 可放 %5 个 Array（%6 行 × %7 列，Array %8°）= %9 PCS\n利用率 = Array 数量 × Array 面积 / Panel 有效面积 = %10\n")
                        .arg(value(best.panel.width,2),value(best.panel.height,2))
                        .arg(value(best.effective.width(),3),value(best.effective.height(),3))
                        .arg(best.arrays).arg(best.rows).arg(best.columns).arg(best.arrayRotation).arg(best.totalPcs)
                        .arg(percentage(best.arrayUtilization));
                } else text+="所有 Panel 尺寸都放不下一个 Array；请检查 Panel 四边预留、Array 尺寸与赠送边。\n";
                text+=QString("所有 Panel 行都使用同一个 Array 外框尺寸和 PCS/Array 数；赠送边 %1 mm/轴，利用率按 Panel 有效面积（名义−赠送边）计算。仅尺寸估算，不验证真实轮廓净距、连接筋、工艺边或制造规则；预览为示意图。")
                    .arg(value(o.giftPerAxis,3));
                summary->setText(text);
                Document d;d.units=4;
                for(auto [name,color]:QVector<QPair<QString,QString>>{{"SIZE_ESTIMATE_PANEL_NOT_FOR_CUT","#8fc8e8"},{"SIZE_ESTIMATE_SET_NOT_FOR_CUT","#ffce73"},{"SIZE_ESTIMATE_ENVELOPE_NOT_FOR_CUT","#ff9b52"},{"SIZE_ESTIMATE_PCS_NOT_FOR_CUT","#56d9bd"}})d.layers.insert(name,Layer{name,QColor(color)});
                auto rect=[&](QRectF b,QString layer){Entity e;e.kind=Kind::Polyline;e.closed=true;e.layer=layer;e.points={b.topLeft(),b.topRight(),b.bottomRight(),b.bottomLeft()};d.load(e);};
                rect({QPointF(0,0),best.effective},"SIZE_ESTIMATE_PANEL_NOT_FOR_CUT");
                if(best.arrays>0&&best.arrays<=400) {
                    const double drawW=best.arrayRotation?array.height():array.width();
                    const double drawH=best.arrayRotation?array.width():array.height();
                    for(qint64 gr=0;gr<best.rows;++gr)for(qint64 gc=0;gc<best.columns;++gc) {
                        QPointF origin(o.panelLeft+gc*(drawW+o.panelGapX),o.panelBottom+gr*(drawH+o.panelGapY));
                        rect({origin,QSizeF(drawW,drawH)},"SIZE_ESTIMATE_SET_NOT_FOR_CUT");
                    }
                } else if(best.arrays>400) {
                    rect({QPointF(o.panelLeft,o.panelBottom),QSizeF(std::max(0.,best.effective.width()-o.panelLeft-o.panelRight),
                        std::max(0.,best.effective.height()-o.panelBottom-o.panelTop))},"SIZE_ESTIMATE_SET_NOT_FOR_CUT");
                }
                *canvas->document=std::move(d);canvas->synchronize();if(canvas->autoFit)canvas->fitDrawing();
            }catch(const std::exception& e){clear();results->setRowCount(0);summary->setText("固定 Array / Panel 计算失败："+errorText(e));}
            return;
        }
        if(!pcs){clear();results->setRowCount(0);summary->setText("尚无有效 PCS 尺寸：请框选原图外形，或手动输入 PCS X / Y。");return;}
        if(automatic) {
            try {
                engineering::panel::AutoArrayOptions o;
                o.gapX=gapX->value();o.gapY=gapY->value();o.expandX=expandX->value();o.expandY=expandY->value();
                o.left=left->value();o.right=right->value();o.bottom=bottom->value();o.top=top->value();
                o.allowRotate=allowRotate->isChecked();
                o.panelGapX=panelGapX->value();o.panelGapY=panelGapY->value();
                o.panelLeft=panelLeft->value();o.panelRight=panelRight->value();o.panelBottom=panelBottom->value();o.panelTop=panelTop->value();
                o.giftPerAxis=panelGiftEst->value();
                auto list=readPanels();
                auto r=engineering::panel::autoArrayPanelFits(*pcs,o,list);
                QSignalBlocker block(results);results->setRowCount(0);
                for(const auto& f:r.fits) {
                    int row=results->rowCount();results->insertRow(row);
                    QStringList cells{QString("%1 × %2").arg(value(f.panel.width,2),value(f.panel.height,2)),
                        f.arrays?QString("%1 × %2").arg(value(f.array.width(),2),value(f.array.height(),2)):QString("放不下"),
                        f.arrays?QString("%1×%2").arg(f.rows).arg(f.columns):QString("—"),
                        f.arrays?QString::number(f.rows*f.columns):QString("—"),
                        QString::number(f.arrays),QString::number(f.totalPcs),
                        percentage(f.arrayUtilization),
                        f.arrays?QString("PCS %1° / SET %2°").arg(f.rotation).arg(f.arrayRotation):QString("—")};
                    for(int c=0;c<cells.size();++c)results->setItem(row,c,new QTableWidgetItem(cells[c]));
                }
                const auto& best=r.fits.first();
                QString text=QString("自动 Array / Panel 利用率（尺寸估算，非加工图）\nPCS X × Y：%1 × %2 mm（来源：%3）\n")
                    .arg(value(pcs->width(),3),value(pcs->height(),3),pcsX->value()>0&&pcsY->value()>0?"手动输入":"框选外包");
                if(best.arrays>0) {
                    text+=QString("最优 Panel：%1 × %2 mm → SET(Array) %3 × %4 mm（%5 行 × %6 列，PCS %7°）× %8 个 SET = %9 PCS\n利用率 = SET 数量 × SET 面积 / Panel 有效面积 = %10\n")
                        .arg(value(best.panel.width,2),value(best.panel.height,2),value(best.array.width(),2),value(best.array.height(),2))
                        .arg(best.rows).arg(best.columns).arg(best.rotation).arg(best.arrays).arg(best.totalPcs)
                        .arg(percentage(best.arrayUtilization));
                } else text+="所有 Panel 尺寸都放不下一个 Array；请检查 Panel 预留、Array 预留与 PCS 尺寸。\n";
                text+=QString("搜索预算：行≤%1、列≤%2 且 ≤400 PCS/Array；共评估 %3 个行列组合。赠送边 %4 mm/轴，利用率按 Panel 有效面积（名义−赠送边）计算。仅包络尺寸估算，不验证真实轮廓净距、连接筋或工艺；预览为示意图。")
                    .arg(o.maxRows).arg(o.maxColumns).arg(r.considered).arg(value(o.giftPerAxis,3));
                summary->setText(text);
                Document d;d.units=4;
                for(auto [name,color]:QVector<QPair<QString,QString>>{{"SIZE_ESTIMATE_PANEL_NOT_FOR_CUT","#8fc8e8"},{"SIZE_ESTIMATE_SET_NOT_FOR_CUT","#ffce73"},{"SIZE_ESTIMATE_ENVELOPE_NOT_FOR_CUT","#ff9b52"},{"SIZE_ESTIMATE_PCS_NOT_FOR_CUT","#56d9bd"}})d.layers.insert(name,Layer{name,QColor(color)});
                auto rect=[&](QRectF b,QString layer){Entity e;e.kind=Kind::Polyline;e.closed=true;e.layer=layer;e.points={b.topLeft(),b.topRight(),b.bottomRight(),b.bottomLeft()};d.load(e);};
                const QSizeF effective(best.panel.width-o.giftPerAxis,best.panel.height-o.giftPerAxis);
                rect({QPointF(0,0),effective},"SIZE_ESTIMATE_PANEL_NOT_FOR_CUT");
                if(best.arrays>0&&best.arrays<=400) {
                    double aw=best.array.width(),ah=best.array.height();
                    double drawW=best.arrayRotation?ah:aw,drawH=best.arrayRotation?aw:ah;
                    const auto grid=engineering::panel::fitSetGrid(
                        {effective.width()-o.panelLeft-o.panelRight,effective.height()-o.panelBottom-o.panelTop},
                        best.array,o.panelGapX,o.panelGapY);
                    bool detail=best.totalPcs<=2000;
                    QSizeF oriented=(best.rotation/90)%2?QSizeF(pcs->height(),pcs->width()):*pcs;
                    QSizeF expanded(oriented.width()+2*o.expandX,oriented.height()+2*o.expandY);
                    for(qint64 gr=0;gr<grid.rows;++gr)for(qint64 gc=0;gc<grid.columns;++gc) {
                        QPointF origin(o.panelLeft+gc*(drawW+o.panelGapX),o.panelBottom+gr*(drawH+o.panelGapY));
                        auto place=[&](QRectF local){QRectF b=best.arrayRotation==90?QRectF(ah-local.bottom(),local.left(),local.height(),local.width()):local;b.translate(origin);return b;};
                        rect(place(QRectF(0,0,aw,ah)),"SIZE_ESTIMATE_SET_NOT_FOR_CUT");
                        if(detail)for(int row=0;row<best.rows;++row)for(int col=0;col<best.columns;++col) {
                            QPointF p(o.left+col*(expanded.width()+o.gapX),o.bottom+row*(expanded.height()+o.gapY));
                            rect(place(QRectF(p,expanded)),"SIZE_ESTIMATE_ENVELOPE_NOT_FOR_CUT");
                            rect(place(QRectF(p+QPointF(o.expandX,o.expandY),oriented)),"SIZE_ESTIMATE_PCS_NOT_FOR_CUT");
                        }
                    }
                }
                *canvas->document=std::move(d);canvas->synchronize();if(canvas->autoFit)canvas->fitDrawing();
            }catch(const std::exception& e){clear();results->setRowCount(0);summary->setText("自动 Array / Panel 计算失败："+errorText(e));}
            return;
        }
        results->setRowCount(0);
        try {
            engineering::panel::SizeEstimateOptions o;o.rows=rows->value();o.columns=cols->value();o.rotation=rotation->currentIndex()*90;
            o.gapX=gapX->value();o.gapY=gapY->value();o.expandX=expandX->value();o.expandY=expandY->value();o.left=left->value();o.right=right->value();o.bottom=bottom->value();o.top=top->value();
            auto r=engineering::panel::estimateSize(*pcs,o);
            summary->setText(QString("尺寸估算（非加工图）\nPCS X × Y：%1 × %2 mm（长 %3 / 短 %4 mm）\n单 PCS 外扩包络：%5 × %6 mm\n阵列包络：%7 × %8 mm ｜ %9 行 × %10 列 = %11 PCS\n估算 SET：%12 × %13 mm\nSET X = 列数 × (PCS X + 2 × X单边外扩) + (列数−1) × X连接间距 + 左右总预留\nSET Y = 行数 × (PCS Y + 2 × Y单边外扩) + (行数−1) × Y连接间距 + 上下总预留\nPCS 面积 / PCS 面积利用率：未计算。连接筋宽度不另加到总长宽；不验证异形互嵌、净距或连接强度。")
                .arg(value(r.pcs.width(),6),value(r.pcs.height(),6),value(std::max(r.pcs.width(),r.pcs.height()),6),value(std::min(r.pcs.width(),r.pcs.height()),6))
                .arg(value(r.expanded.width(),6),value(r.expanded.height(),6),value(r.array.width(),6),value(r.array.height(),6)).arg(o.rows).arg(o.columns).arg(r.pieces).arg(value(r.set.width(),6),value(r.set.height(),6)));
            Document d;d.units=4;
            for(auto [name,color]:QVector<QPair<QString,QString>>{{"SIZE_ESTIMATE_PCS_NOT_FOR_CUT","#56d9bd"},{"SIZE_ESTIMATE_ENVELOPE_NOT_FOR_CUT","#ff9b52"},{"SIZE_ESTIMATE_SET_NOT_FOR_CUT","#ffce73"}})d.layers.insert(name,Layer{name,QColor(color)});
            auto rect=[&](QRectF b,QString layer){Entity e;e.kind=Kind::Polyline;e.closed=true;e.layer=layer;e.points={b.topLeft(),b.topRight(),b.bottomRight(),b.bottomLeft()};d.load(e);};
            rect({QPointF(0,0),r.set},"SIZE_ESTIMATE_SET_NOT_FOR_CUT");
            for(int row=0;row<o.rows;++row)for(int col=0;col<o.columns;++col){QPointF p(o.left+col*(r.expanded.width()+o.gapX),o.bottom+row*(r.expanded.height()+o.gapY));rect({p,r.expanded},"SIZE_ESTIMATE_ENVELOPE_NOT_FOR_CUT");rect({p+QPointF(o.expandX,o.expandY),r.pcs},"SIZE_ESTIMATE_PCS_NOT_FOR_CUT");}
            *canvas->document=std::move(d);canvas->synchronize();if(canvas->autoFit)canvas->fitDrawing();
        }catch(const std::exception& e){clear();summary->setText("无法估算 SET："+errorText(e));}
    };
    auto measure=[=]{
        measured->reset();
        try {
            *measured=engineering::panel::measureSelection(source->document->selected(source->selection),sourceScale());
            const auto& m=**measured;
            selectionSummary->setText(QString("框选外包 X × Y：%1 × %2 mm ｜ %3 个几何对象，排除 %4 个非测量对象。此结果不证明外形闭合 / 完整；不计算 PCS 面积。")
                .arg(value(m.bounds.width(),6),value(m.bounds.height(),6)).arg(m.measured).arg(m.ignored));
            recalculate();
        }catch(const std::exception& e){clear();selectionSummary->setText(errorText(e));summary->setText("尚无有效框选长宽："+errorText(e));}
    };
    QObject::connect(reread,&QPushButton::clicked,page,measure);QObject::connect(source,&CadCanvas::selectionChanged,page,measure);QObject::connect(source,&CadCanvas::documentChanged,page,measure);
    for(auto* w:inputs->findChildren<QDoubleSpinBox*>())QObject::connect(w,&QDoubleSpinBox::valueChanged,page,recalculate);
    for(auto* w:{rows,cols})QObject::connect(w,&QSpinBox::valueChanged,page,recalculate);
    QObject::connect(arrayPcs,&QSpinBox::valueChanged,page,recalculate);
    QObject::connect(rotation,&QComboBox::currentIndexChanged,page,recalculate);
    QObject::connect(autoMode,&QCheckBox::toggled,page,[=](bool on){
        if(on&&arrayMode->isChecked()){QSignalBlocker block(arrayMode);arrayMode->setChecked(false);}
        recalculate();
    });
    QObject::connect(arrayMode,&QCheckBox::toggled,page,[=](bool on){
        if(on&&autoMode->isChecked()){QSignalBlocker block(autoMode);autoMode->setChecked(false);}
        recalculate();
    });
    QObject::connect(allowRotate,&QCheckBox::toggled,page,recalculate);
    QObject::connect(detectArray,&QPushButton::clicked,page,[=]{
        try {
            auto info=engineering::panel::detectExistingArray(*source->document,sourceScale());
            arrayDetectedInfo->setText(info.message);
            if(!info.found)return;
            {
                QSignalBlocker b1(arrayW),b2(arrayH),b3(arrayPcs),b4(arrayMode),b5(autoMode);
                arrayW->setValue(info.arraySize.width());arrayH->setValue(info.arraySize.height());arrayPcs->setValue(info.pcsCount);
                arrayMode->setChecked(true);autoMode->setChecked(false);
            }
            *arrayGrid={info.rows,info.columns};
            recalculate();
        } catch(const std::exception& e){arrayDetectedInfo->setText("识别已有 Array 失败："+errorText(e));}
    });
    QObject::connect(panels,&QTableWidget::itemChanged,page,recalculate);
    QObject::connect(loadExamples,&QPushButton::clicked,page,[fillExamples,recalculate]{fillExamples();recalculate();});
    QObject::connect(addPanel,&QPushButton::clicked,page,[panels,recalculate]{QSignalBlocker block(panels);int row=panels->rowCount();panels->insertRow(row);panels->setItem(row,0,new QTableWidgetItem("自定义"));panels->setItem(row,1,new QTableWidgetItem("200"));panels->setItem(row,2,new QTableWidgetItem("150"));recalculate();});
    QObject::connect(removePanel,&QPushButton::clicked,page,[panels,recalculate]{int row=panels->currentRow();if(row>=0){QSignalBlocker block(panels);panels->removeRow(row);}recalculate();});
    fillExamples();measure();return page;
}
// Factory WPNL examples are specified in inches, the same unit the supplier
// drawings use. Selection only fills WPNL width / height; manual edits return
// the picker to “自定义”.
QString wpnlExampleLabel(const WpnlExample& example) {
    return QString("%1″ × %2″（%3 × %4 mm）").arg(value(example.widthInch,2),value(example.heightInch,2),
        value(example.widthInch*25.4,3),value(example.heightInch*25.4,3));
}
}
namespace fpc=engineering::fpc;
class MaterialPreviewCanvas : public CadCanvas {
public:
    using CadCanvas::CadCanvas;
    bool autoFit=true;
    std::function<QVector<QRectF>()> editableBoxes;
    std::function<void(int,QPointF)> moved;
    int dragIndex=-1;QPointF dragStart;
protected:
    void mousePressEvent(QMouseEvent* e) override {setFocus(Qt::MouseFocusReason);if(e->button()==Qt::LeftButton&&editableBoxes){auto boxes=editableBoxes();auto p=modelAt(e->position());for(int i=boxes.size()-1;i>=0;--i)if(boxes[i].contains(p)){dragIndex=i;dragStart=p;autoFit=false;return;}}if(e->button()==Qt::MiddleButton){autoFit=false;CadCanvas::mousePressEvent(e);}}
    void mouseReleaseEvent(QMouseEvent* e) override {if(e->button()==Qt::LeftButton&&dragIndex>=0){int index=dragIndex;dragIndex=-1;if(moved)moved(index,modelAt(e->position())-dragStart);return;}if(e->button()==Qt::MiddleButton)CadCanvas::mouseReleaseEvent(e);}
    void mouseDoubleClickEvent(QMouseEvent*) override {}
    void wheelEvent(QWheelEvent* e) override {autoFit=false;CadCanvas::wheelEvent(e);}
    void keyPressEvent(QKeyEvent* e) override {if(e->key()==Qt::Key_Home)autoFit=true;else if(e->key()==Qt::Key_Plus||e->key()==Qt::Key_Equal||e->key()==Qt::Key_Minus||e->key()==Qt::Key_Left||e->key()==Qt::Key_Right||e->key()==Qt::Key_Up||e->key()==Qt::Key_Down)autoFit=false;if(e->key()!=Qt::Key_Delete)CadCanvas::keyPressEvent(e);}
    void resizeEvent(QResizeEvent* e) override {CadCanvas::resizeEvent(e);if(autoFit)fitDrawing();}
    void showEvent(QShowEvent* e) override {CadCanvas::showEvent(e);if(autoFit)fitDrawing();}
};
// The material planner is intentionally a section of the one "拼版" dialog.
// It has no independent window/entry; the SET currently being edited is always
// the first comparison row and the source of automatic PCS->SET search.
class MaterialPlanSection : public QWidget {
public:
    explicit MaterialPlanSection(QString converter,QStringList protectedSources,QWidget* parent=nullptr);
    ~MaterialPlanSection() override;
    std::function<void(const fpc::SetSpec&)> onApply;
    // Flush the dialog's debounced regeneration so current_ reflects the latest
    // panel inputs before capture / compare / search reads it.
    std::function<void()> beforeRead;
    std::function<void(Document)> onDrawing;
    std::function<void()> onInputsChanged;
    fpc::Material snapshot() const {return material();}
    void setCurrentSet(std::optional<fpc::SetSpec> set);
    void activate();
    bool busy() const {return busy_;}
    void cancelAndWait();
    void protectSource(const QString& path){if(!protectedSources_.contains(path))protectedSources_.append(path);}
    void saveReport(QString path,bool pdf=false);
    CadCanvas* canvas() const {return materialTabs_->currentIndex()==2?cuttingPreview_:preview_;}
    void saveTemplate(QString path={});
    void loadTemplate(QString path={});
    // The dialog owns SET-page tables, so template state is exchanged through
    // these hooks instead of duplicating widget traversal in two classes.
    std::function<QJsonArray()> templateExtra;
    std::function<void(const QJsonArray&,bool)> applyTemplateExtra;
private:
    struct Job {fpc::SearchResult result;QString error;QString warning;quint64 generation=0;};
    QString converter_;
    QStringList protectedSources_;
    std::optional<fpc::SetSpec> current_;
    QDoubleSpinBox *width_,*height_,*left_,*right_,*bottom_,*top_,*gapX_,*gapY_,*yield_,*minSetWidth_,*minSetHeight_,*maxSetWidth_,*maxSetHeight_;
    QSpinBox *order_,*available_,*maxRows_,*maxCols_,*minPcs_,*maxPcs_;
    QCheckBox *rotate_,*mixed_,*nested_,*detail_,*pcsRotate_,*couponEnabled_,*couponRotate_,*whiteOil_;
    QDoubleSpinBox *couponWidth_,*couponHeight_,*couponClearance_,*stockWidth_,*stockHeight_,*stockKerf_;
    QSpinBox* couponCount_;
    QCheckBox *staggered_,*alternateSetRows_;
    QCheckBox *autoCounts_,*exchangeMargins_;
    QCheckBox *breakEnabled_=nullptr;
    QDoubleSpinBox *breakWidth_=nullptr;
    QSpinBox *breakHorizontal_=nullptr,*breakVertical_=nullptr;
    QTableWidget *wpnlSpecs_,*layoutTable_;
    CadCanvas* cuttingPreview_;
    CadCanvas *linkedSet_,*linkedWpnl_,*linkedCut_;
    QTabWidget* materialTabs_;
    std::optional<fpc::SetSpec> setA_,setB_;
    QPushButton *captureA_,*captureB_,*compareAB_;
    QComboBox *delivery_,*displayUnits_,*sort_,*format_;
    QComboBox *example_=nullptr;
    bool applyingExample_=false;
    QTableWidget *manual_,*results_;
    QLabel *currentLabel_,*summary_,*status_;
    QPushButton *search_,*compare_,*cancel_,*apply_,*generate_;
    CadCanvas* preview_;
    fpc::Material calculatedMaterial_;
    QVector<fpc::Scheme> schemes_;
    QVector<int> visibleOrder_;
    int baseline_=-1;
    // Cached per-row drawing generation: re-clicking the same scheme row (or
    // re-sorting) reuses the four drawings until an input actually changes.
    struct SchemeViewCache {int index=-1;bool detail=false;quint64 revision=0;double stockWidth=0,stockHeight=0,stockKerf=0;Document wpnl,linkedSet,cutting;QString wpnlError,linkedSetError,cuttingSuffix;};
    SchemeViewCache schemeView_;
    quint64 schemeRevision_=0;
    bool updating_=false,busy_=false,valid_=false;
    quint64 generation_=0;
    double previousScale_=1;
    std::shared_ptr<std::atomic_bool> cancelled_;
    QFutureWatcher<Job> watcher_;
    fpc::Material material() const;
    void addManual(fpc::SetSpec set);
    void compare();
    void search();
    void invalidate(QString reason={});
    void publish(QVector<fpc::Scheme> schemes);
    void rebuildTable();
    int selectedIndex() const;
    void selectScheme();
    void exportResults();
    void writePdf(const QString& path,bool report);
    void unitsChanged();
    void setBusy(bool busy);
    void rebuildLayoutEditor();
    void editLayout();
    void moveLayout(int index,QPointF delta);
    void syncWpnlExample();
    void compareSizes();
    fpc::Stock stock() const;
};
MaterialPlanSection::MaterialPlanSection(QString converter,QStringList protectedSources,QWidget* parent)
    :QWidget(parent),converter_(std::move(converter)),protectedSources_(std::move(protectedSources)) {
    setObjectName("panelMaterialSection");
    auto* layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);
    auto* splitter=new QSplitter;splitter->setChildrenCollapsible(false);layout->addWidget(splitter,1);
    auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setMinimumWidth(285);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);auto* inputs=new QWidget;scroll->setWidget(inputs);splitter->addWidget(scroll);
    auto* form=new QFormLayout(inputs);form->setRowWrapPolicy(QFormLayout::WrapLongRows);form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    displayUnits_=new QComboBox;displayUnits_->setObjectName("panelMaterialUnits");displayUnits_->addItems({"mm","inch（1 in = 25.4 mm）"});form->addRow("WPNL 输入单位",displayUnits_);
    width_=materialNumber("panelMaterialWidth",18.4*25.4);height_=materialNumber("panelMaterialHeight",24.4*25.4);form->addRow("WPNL X 宽",width_);form->addRow("WPNL Y 高",height_);
    example_=new QComboBox;example_->setObjectName("panelMaterialExample");example_->addItem("自定义（手动尺寸）");
    for(const auto& preset:wpnlExamples())example_->addItem(wpnlExampleLabel(preset));
    example_->setToolTip("选择工厂 WPNL 示例尺寸；宽 / 高按当前输入单位填入。手动修改后自动回到“自定义”。");
    form->addRow("WPNL 示例尺寸",example_);
    connect(example_,&QComboBox::currentIndexChanged,this,[this](int index){
        if(applyingExample_||busy_||index<=0)return;
        const auto& preset=wpnlExamples()[index-1];
        applyingExample_=true;
        width_->setValue(preset.widthInch*25.4/previousScale_);
        height_->setValue(preset.heightInch*25.4/previousScale_);
        applyingExample_=false;
        syncWpnlExample();
    });
    connect(width_,&QDoubleSpinBox::valueChanged,this,[this]{syncWpnlExample();});
    connect(height_,&QDoubleSpinBox::valueChanged,this,[this]{syncWpnlExample();});
    syncWpnlExample();
    left_=materialNumber("panelMaterialMarginLeft",10);right_=materialNumber("panelMaterialMarginRight",10);bottom_=materialNumber("panelMaterialMarginBottom",10);top_=materialNumber("panelMaterialMarginTop",10);
    form->addRow("左预留",left_);form->addRow("右预留",right_);form->addRow("下预留",bottom_);form->addRow("上预留",top_);
    gapX_=materialNumber("panelMaterialGapX",2);gapY_=materialNumber("panelMaterialGapY",2);form->addRow("WPNL 上 SET X 净距",gapX_);form->addRow("WPNL 上 SET Y 净距",gapY_);
    rotate_=new QCheckBox("允许 SET 旋转 90°（无方向限制）");rotate_->setObjectName("panelMaterialAllowRotate");rotate_->setChecked(true);mixed_=new QCheckBox("比较 0°/90° 分区混排");mixed_->setObjectName("panelMaterialMixed");mixed_->setChecked(true);form->addRow(rotate_);form->addRow(mixed_);
    staggered_=check("比较 SET 半步错位行排","wpnlStaggered");alternateSetRows_=check("比较 SET 横直交替行排","wpnlAlternateRows");form->addRow(staggered_);form->addRow(alternateSetRows_);
    order_=materialCount("panelMaterialOrder",1000,1000000000);available_=materialCount("panelMaterialAvailable",100,1000000000);form->addRow("订单 PCS 数量",order_);form->addRow("已有 WPNL 张数",available_);
    couponEnabled_=check("启用阻抗条占位（不生成电气结构）","wpnlCouponEnabled");couponRotate_=check("阻抗条可横直互换","wpnlCouponRotate",true);form->addRow(couponEnabled_);
    couponWidth_=materialNumber("wpnlCouponWidth",80);couponHeight_=materialNumber("wpnlCouponHeight",8);couponClearance_=materialNumber("wpnlCouponClearance",2);couponCount_=materialCount("wpnlCouponCount",1,100);couponCount_->setMinimum(1);
    form->addRow("阻抗条长 mm",couponWidth_);form->addRow("阻抗条宽 mm",couponHeight_);form->addRow("阻抗条数量",couponCount_);form->addRow("阻抗条净距 mm",couponClearance_);form->addRow(couponRotate_);
    breakEnabled_=check("启用 WPNL 中裁（贯通直线槽）","wpnlBreakEnabled");breakEnabled_->setToolTip("中裁线只走 SET / 阻抗条之间的间隙；槽宽大于 SET 间距时自动加宽该间隙。槽宽计入裁切损耗，不证明裁切顺序可行。");form->addRow(breakEnabled_);
    breakWidth_=materialNumber("wpnlBreakWidth",2);breakWidth_->setMinimum(0.000001);breakHorizontal_=materialCount("wpnlBreakHorizontal",0,8);breakVertical_=materialCount("wpnlBreakVertical",0,8);
    form->addRow("中裁槽宽 mm",breakWidth_);form->addRow("水平中裁线数",breakHorizontal_);form->addRow("垂直中裁线数",breakVertical_);
    whiteOil_=check("SET 工艺边白油块 4.5×4.5 mm","wpnlWhiteOil");whiteOil_->setToolTip("仅几何标识，不是光绘数据；SET 实际工艺边宽须至少 4.5 mm。");form->addRow(whiteOil_);
    wpnlSpecs_=new QTableWidget(2,2);wpnlSpecs_->setObjectName("wpnlSizeTable");wpnlSpecs_->setHorizontalHeaderLabels({"WPNL宽 mm","WPNL高 mm"});wpnlSpecs_->setMaximumHeight(100);wpnlSpecs_->setItem(0,0,new QTableWidgetItem("406"));wpnlSpecs_->setItem(0,1,new QTableWidgetItem("457"));wpnlSpecs_->setItem(1,0,new QTableWidgetItem("304"));wpnlSpecs_->setItem(1,1,new QTableWidgetItem("406"));form->addRow("工厂 WPNL 规格表",wpnlSpecs_);
    auto* sizeButtons=new QHBoxLayout;auto* addSize=new QPushButton("加规格");auto* removeSize=new QPushButton("删规格");auto* sizes=new QPushButton("比较规格表");sizes->setObjectName("wpnlCompareSizes");sizeButtons->addWidget(addSize);sizeButtons->addWidget(removeSize);sizeButtons->addWidget(sizes);form->addRow(sizeButtons);
    connect(addSize,&QPushButton::clicked,this,[this]{if(wpnlSpecs_->rowCount()<32){int row=wpnlSpecs_->rowCount();wpnlSpecs_->insertRow(row);wpnlSpecs_->setItem(row,0,new QTableWidgetItem("406"));wpnlSpecs_->setItem(row,1,new QTableWidgetItem("457"));}});connect(removeSize,&QPushButton::clicked,this,[this]{if(wpnlSpecs_->currentRow()>=0)wpnlSpecs_->removeRow(wpnlSpecs_->currentRow());});connect(sizes,&QPushButton::clicked,this,[this]{compareSizes();});
    stockWidth_=materialNumber("cutStockWidth",1220);stockHeight_=materialNumber("cutStockHeight",1020);stockKerf_=materialNumber("cutStockKerf",2);form->addRow("开料大料宽 mm",stockWidth_);form->addRow("开料大料高 mm",stockHeight_);form->addRow("裁切槽宽 mm",stockKerf_);
    auto* templateButtons=new QHBoxLayout;auto* saveTemplate=new QPushButton("保存参数模板");saveTemplate->setObjectName("panelTemplateSave");auto* loadTemplate=new QPushButton("载入参数模板");loadTemplate->setObjectName("panelTemplateLoad");templateButtons->addWidget(saveTemplate);templateButtons->addWidget(loadTemplate);form->addRow(templateButtons);connect(saveTemplate,&QPushButton::clicked,this,[this]{this->saveTemplate();});connect(loadTemplate,&QPushButton::clicked,this,[this]{this->loadTemplate();});
    yield_=materialNumber("panelMaterialYield",100);yield_->setMinimum(0.000001);form->addRow("预计良率 (%)",yield_);
    delivery_=new QComboBox;delivery_->setObjectName("panelMaterialDelivery");delivery_->addItems({"按 PCS 良率（零散 PCS 可出货）","按整 SET 良率（完整 SET 交货）"});form->addRow("出货规则",delivery_);
    maxRows_=materialCount("panelMaterialSearchRows",4,400);maxRows_->setMinimum(1);maxCols_=materialCount("panelMaterialSearchColumns",4,400);maxCols_->setMinimum(1);minPcs_=materialCount("panelMaterialSearchMinPcs",1,400);minPcs_->setMinimum(1);maxPcs_=materialCount("panelMaterialSearchMaxPcs",16,400);maxPcs_->setMinimum(1);
    autoCounts_=check("自动枚举行列（不使用手动行列上限）","wpnlAutoCounts");exchangeMargins_=check("比较横纵工艺边交换","wpnlExchangeMargins");form->addRow(autoCounts_);form->addRow(exchangeMargins_);connect(autoCounts_,&QCheckBox::toggled,this,[this](bool on){maxRows_->setEnabled(!on);maxCols_->setEnabled(!on);});
    form->addRow("搜索最大行数",maxRows_);form->addRow("搜索最大列数",maxCols_);form->addRow("每 SET 最少 PCS",minPcs_);form->addRow("每 SET 最多 PCS",maxPcs_);
    minSetWidth_=materialNumber("panelMaterialMinSetWidth",0);minSetHeight_=materialNumber("panelMaterialMinSetHeight",0);maxSetWidth_=materialNumber("panelMaterialMaxSetWidth",1000);maxSetHeight_=materialNumber("panelMaterialMaxSetHeight",1000);
    form->addRow("SET 最小 X (mm)",minSetWidth_);form->addRow("SET 最小 Y (mm)",minSetHeight_);form->addRow("SET 最大 X (mm)",maxSetWidth_);form->addRow("SET 最大 Y (mm)",maxSetHeight_);
    pcsRotate_=new QCheckBox("允许 PCS 在 SET 内转 90°");pcsRotate_->setObjectName("panelMaterialPcsRotate");pcsRotate_->setChecked(true);form->addRow(pcsRotate_);
    nested_=new QCheckBox("搜索行/列/棋盘交替 180° 紧排");nested_->setChecked(true);nested_->setObjectName("panelMaterialNested");form->addRow(nested_);
    search_=new QPushButton("搜索不同 PCS→SET 拼法（后台）");search_->setObjectName("panelMaterialSearch");form->addRow(search_);search_->setEnabled(false);
    search_->setToolTip("基于当前 SET 的真实 PCS 外形搜索不同行列、旋转与紧排；逐候选校验几何。");
    cancel_=new QPushButton("取消搜索");cancel_->setEnabled(false);cancel_->setObjectName("panelMaterialCancel");form->addRow(cancel_);
    sort_=new QComboBox;sort_->setObjectName("panelMaterialSort");sort_->addItems({"每大料 PCS 产出优先","所需材料张数优先","辅助PCS 占大料% 优先","拼版利用率(SET占料率)优先"});form->addRow("结果排序",sort_);
    auto* tabs=new QTabWidget;materialTabs_=tabs;tabs->setObjectName("panelMaterialTabs");splitter->addWidget(tabs);auto* comparison=new QWidget;auto* right=new QVBoxLayout(comparison);tabs->addTab(comparison,"方案与产出比较");
    currentLabel_=new QLabel;currentLabel_->setObjectName("panelMaterialCurrent");currentLabel_->setWordWrap(true);right->addWidget(currentLabel_);
    manual_=new QTableWidget(0,9);manual_->setObjectName("panelMaterialManualSets");manual_->setHorizontalHeaderLabels({"方案","SET X mm","SET Y mm","PCS/SET","PCS面积mm²","左边mm","右边mm","下边mm","上边mm"});manual_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);manual_->setMaximumHeight(160);manual_->setToolTip("当前拼版 SET 自动参与，无需重复填写。PCS 面积未知填 0；边距是 SET 工艺边，不是大料预留。");right->addWidget(manual_);
    auto* buttons=new QHBoxLayout;right->addLayout(buttons);auto* add=new QPushButton("增加比较 SET");auto* remove=new QPushButton("删除选中 SET");compare_=new QPushButton("计算 / 比较 SET 方案");compare_->setObjectName("panelMaterialCompare");buttons->addWidget(add);buttons->addWidget(remove);buttons->addWidget(compare_);
    results_=new QTableWidget(0,17);results_->setObjectName("panelMaterialSchemes");results_->setHorizontalHeaderLabels({"方案","SET尺寸mm","PCS/SET","WPNL排法","SET/WPNL","PCS/WPNL","拼版利用率SET占WPNL%","辅助SET占工作区%","辅助PCS占SET%","辅助PCS占去边SET%","辅助PCS占WPNL%","辅助PCS占工作区%","订单需WPNL","订单出货","超交","现有张可出","相对基准PCS/WPNL"});results_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);results_->setSelectionBehavior(QAbstractItemView::SelectRows);results_->setSelectionMode(QAbstractItemView::SingleSelection);results_->setEditTriggers(QAbstractItemView::NoEditTriggers);right->addWidget(results_,1);
    auto* abButtons=new QHBoxLayout;captureA_=new QPushButton("当前 SET 存为 A");captureB_=new QPushButton("当前 SET 存为 B");compareAB_=new QPushButton("同料号 A/B 大小拼");captureA_->setObjectName("wpnlCaptureA");captureB_->setObjectName("wpnlCaptureB");compareAB_->setObjectName("wpnlCompareAB");abButtons->addWidget(captureA_);abButtons->addWidget(captureB_);abButtons->addWidget(compareAB_);right->addLayout(abButtons);
    auto* abEdit=new QHBoxLayout;auto* editA=new QPushButton("回到 SET 编辑 A");auto* editB=new QPushButton("回到 SET 编辑 B");editA->setObjectName("wpnlEditA");editB->setObjectName("wpnlEditB");abEdit->addWidget(editA);abEdit->addWidget(editB);right->addLayout(abEdit);
    connect(editA,&QPushButton::clicked,this,[this]{if(!busy_&&setA_&&onApply){auto set=*setA_;onApply(set);}});connect(editB,&QPushButton::clicked,this,[this]{if(!busy_&&setB_&&onApply){auto set=*setB_;onApply(set);}});
    connect(captureA_,&QPushButton::clicked,this,[this]{if(beforeRead)beforeRead();if(current_&&current_->hasGeometry){setA_=current_;captureA_->setText("A: "+value(current_->width,1)+"×"+value(current_->height,1));invalidate("A 已更新，请重新比较。");}});connect(captureB_,&QPushButton::clicked,this,[this]{if(beforeRead)beforeRead();if(current_&&current_->hasGeometry){setB_=current_;captureB_->setText("B: "+value(current_->width,1)+"×"+value(current_->height,1));invalidate("B 已更新，请重新比较。");}});
    connect(compareAB_,&QPushButton::clicked,this,[this]{if(busy_)return;try{if(!setA_||!setB_)throw std::runtime_error("请先将两个同料号真实 SET 存为 A 和 B。");auto m=material();fpc::workArea(m);auto a=*setA_,b=*setB_;invalidate();calculatedMaterial_=m;quint64 generation=generation_;cancelled_=std::make_shared<std::atomic_bool>(false);auto token=cancelled_;setBusy(true);status_->setText("后台比较同料号 A/B SET…（有限分区切分，目标10秒；取消后不发布）");
        watcher_.setFuture(QtConcurrent::run([m,a,b,generation,token]{Job job;job.generation=generation;try{job.result.schemes=fpc::compare(m,{a,b});if(!token->load()){auto mixed=fpc::compareAB(m,a,b,[token]{return token->load();});job.result.schemes+=mixed;job.result.considered=job.result.schemes.size();}if(token->load())throw std::runtime_error("A/B 搜索已取消，未发布结果。");job.result.notes<<"同料号 A/B 有限分区组合，非全局最优。";}catch(const std::exception& e){job.error=errorText(e);}return job;}));
    }catch(const std::exception& e){invalidate(errorText(e));}});
    results_->horizontalHeaderItem(6)->setToolTip("SET 外框面积 / 整张大料面积");
    results_->horizontalHeaderItem(7)->setToolTip("SET 外框面积 / 扣除四边预留后的工作区面积");
    results_->horizontalHeaderItem(8)->setToolTip("PCS 外轮廓包围面积 / SET 外框面积；不扣孔槽");
    results_->horizontalHeaderItem(9)->setToolTip("PCS 外轮廓包围面积 / 去 SET 工艺边后的内区面积；不扣孔槽");
    results_->horizontalHeaderItem(10)->setToolTip("PCS 外轮廓包围面积 / 整张大料面积；不扣孔槽");
    results_->horizontalHeaderItem(11)->setToolTip("PCS 外轮廓包围面积 / 扣除四边预留后的工作区面积；不扣孔槽");
    results_->horizontalHeaderItem(12)->setToolTip("满足订单且按出货规则取整后所需的最少大料张数");
    results_->horizontalHeaderItem(13)->setToolTip("按最少大料张数、良率和出货规则预计可出的 PCS");
    results_->horizontalHeaderItem(14)->setToolTip("订单出货 − 订单数量");
    results_->horizontalHeaderItem(15)->setToolTip("已有大料张数按良率预计可出的 PCS");
    auto* baselineButton=new QPushButton("当前选中方案设为比较基准");baselineButton->setObjectName("panelMaterialBaseline");right->addWidget(baselineButton);
    auto* summaryScroll=new QScrollArea;summaryScroll->setWidgetResizable(true);summaryScroll->setMinimumHeight(105);summaryScroll->setMaximumHeight(185);summaryScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    summary_=new QLabel;summary_->setObjectName("panelMaterialMetrics");summary_->setTextFormat(Qt::PlainText);summary_->setWordWrap(true);summary_->setAlignment(Qt::AlignTop|Qt::AlignLeft);summaryScroll->setWidget(summary_);right->addWidget(summaryScroll);
    auto* previewWidget=new QWidget;auto* previewLayout=new QVBoxLayout(previewWidget);preview_=new MaterialPreviewCanvas(std::make_shared<Document>());preview_->setObjectName("panelMaterialPreview");preview_->grid=false;previewLayout->addWidget(preview_,1);detail_=new QCheckBox("显示真实 PCS 外形（仅几何来源方案，最多 2000 PCS）");detail_->setObjectName("panelMaterialDetailed");previewLayout->addWidget(detail_);tabs->addTab(previewWidget,"WPNL 拼版 / 阻抗条");
    layoutTable_=new QTableWidget(0,6);layoutTable_->setObjectName("wpnlLayoutEditor");layoutTable_->setHorizontalHeaderLabels({"单元","X mm","Y mm","宽 mm","高 mm","旋转°"});layoutTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);layoutTable_->setMaximumHeight(160);previewLayout->addWidget(layoutTable_);connect(layoutTable_,&QTableWidget::itemChanged,this,[this]{editLayout();});
    auto* editable=static_cast<MaterialPreviewCanvas*>(preview_);editable->editableBoxes=[this]{QVector<QRectF> boxes;int i=selectedIndex();if(!valid_||busy_||i<0)return boxes;for(const auto& p:schemes_[i].layout.placements)boxes.append(p.box);boxes+=schemes_[i].layout.coupons;return boxes;};editable->moved=[this](int i,QPointF delta){layoutTable_->selectRow(i);if(!delta.isNull())moveLayout(i,delta);};
    auto* rotateUnit=new QPushButton("选中 SET / 阻抗条转 90°");rotateUnit->setObjectName("wpnlRotateUnit");previewLayout->addWidget(rotateUnit);connect(rotateUnit,&QPushButton::clicked,this,[this]{if(!valid_||busy_)return;int row=layoutTable_->currentRow();if(row>=0)layoutTable_->item(row,5)->setText(QString::number((layoutTable_->item(row,5)->text().toInt()+90)%360));});
    auto* cuttingWidget=new QWidget;auto* cuttingLayout=new QVBoxLayout(cuttingWidget);cuttingPreview_=new MaterialPreviewCanvas(std::make_shared<Document>());cuttingPreview_->setObjectName("wpnlCuttingPreview");cuttingPreview_->grid=false;cuttingLayout->addWidget(cuttingPreview_,1);auto* cuttingButton=new QPushButton("生成大料开料图（WPNL→大料）");cuttingButton->setObjectName("wpnlGenerateCutting");cuttingLayout->addWidget(cuttingButton);tabs->addTab(cuttingWidget,"大料开料图");connect(cuttingButton,&QPushButton::clicked,this,[this]{try{int i=selectedIndex();if(!valid_||busy_||i<0)throw std::runtime_error("请先计算有效 WPNL 方案。");auto d=fpc::cuttingDrawing(stock(),calculatedMaterial_,schemes_[i]);d.protectedSourcePaths=protectedSources_;if(onDrawing)onDrawing(std::move(d));}catch(const std::exception& e){status_->setText(errorText(e));}});
    auto* linked=new QSplitter;linked->setChildrenCollapsible(false);linked->setObjectName("panelThreeViews");auto linkedCanvas=[&](QString caption,std::shared_ptr<Document> doc,QString name){auto* page=new QWidget;auto* v=new QVBoxLayout(page);v->addWidget(new QLabel(caption));auto* c=new MaterialPreviewCanvas(std::move(doc));c->setObjectName(name);c->grid=false;v->addWidget(c,1);linked->addWidget(page);return c;};
    linkedSet_=linkedCanvas("PCS → SET（A；B 可分别回到 SET 编辑）",std::make_shared<Document>(),"linkedSetPreview");linkedWpnl_=linkedCanvas("SET → WPNL",preview_->document,"linkedWpnlPreview");linkedCut_=linkedCanvas("WPNL → 大料",cuttingPreview_->document,"linkedCutPreview");tabs->addTab(linked,"三级联动预览");connect(tabs,&QTabWidget::currentChanged,this,[this](int i){if(i==3){linkedSet_->synchronize();linkedWpnl_->synchronize();linkedCut_->synchronize();linkedSet_->fitDrawing();linkedWpnl_->fitDrawing();linkedCut_->fitDrawing();}});
    status_=new QLabel;status_->setObjectName("panelMaterialStatus");status_->setWordWrap(true);layout->addWidget(status_);
    status_->setTextFormat(Qt::PlainText);
    auto* actions=new QHBoxLayout;layout->addLayout(actions);apply_=new QPushButton("应用到 SET 拼版");apply_->setToolTip("将已验证的行列、旋转及步距回填到拼版页，然后重新生成工艺边/连接筋。");apply_->setObjectName("panelMaterialApply");generate_=new QPushButton("生成 WPNL 拼版图");generate_->setObjectName("panelMaterialGenerate");format_=new QComboBox;format_->setObjectName("panelMaterialFormat");format_->addItems({"CSV WPNL 计算表","PDF WPNL 对比报告","DXF WPNL 拼版图","PDF WPNL 拼版图","DWG WPNL 拼版图（需ODA）"});auto* exportButton=new QPushButton("导出");exportButton->setObjectName("panelMaterialExport");actions->addWidget(apply_);actions->addWidget(generate_);actions->addWidget(format_);actions->addWidget(exportButton);
    for(auto* button:findChildren<QPushButton*>())button->setAutoDefault(false);
    connect(compare_,&QPushButton::clicked,this,[this]{compare();});connect(search_,&QPushButton::clicked,this,[this]{search();});connect(cancel_,&QPushButton::clicked,this,[this]{if(cancelled_)cancelled_->store(true);status_->setText("正在取消，等待当前候选校验结束…");});
    connect(add,&QPushButton::clicked,this,[this]{if(busy_)return;fpc::SetSpec s;s.name="比较 SET";s.width=100;s.height=150;s.units=1;addManual(s);invalidate();});
    connect(remove,&QPushButton::clicked,this,[this]{if(busy_)return;if(manual_->currentRow()>=0){manual_->removeRow(manual_->currentRow());invalidate();}});
    connect(baselineButton,&QPushButton::clicked,this,[this]{int index=selectedIndex();if(index>=0){baseline_=index;rebuildTable();}});
    connect(apply_,&QPushButton::clicked,this,[this]{int index=selectedIndex();if(!valid_||index<0||!schemes_[index].set.hasGeometry)return;auto selected=schemes_[index].set;if(onApply)onApply(selected);status_->setText("已应用；回到拼版页重新生成并核对工艺筋。");});
    connect(generate_,&QPushButton::clicked,this,[this]{try{int index=selectedIndex();if(!valid_||index<0)return;auto d=fpc::drawing(calculatedMaterial_,schemes_[index],detail_->isChecked());d.protectedSourcePaths=protectedSources_;if(onDrawing)onDrawing(std::move(d));status_->setText("大料图已在新标签打开，请另存。");}catch(const std::exception& e){QMessageBox::warning(this,"生成失败",errorText(e));}});
    connect(exportButton,&QPushButton::clicked,this,[this]{exportResults();});connect(results_,&QTableWidget::itemSelectionChanged,this,[this]{if(!updating_)selectScheme();});connect(sort_,&QComboBox::currentIndexChanged,this,[this]{rebuildTable();});connect(detail_,&QCheckBox::toggled,this,[this]{selectScheme();});
    connect(displayUnits_,&QComboBox::currentIndexChanged,this,[this]{unitsChanged();});
    for(auto* box:{width_,height_,left_,right_,bottom_,top_,gapX_,gapY_,yield_,minSetWidth_,minSetHeight_,maxSetWidth_,maxSetHeight_,couponWidth_,couponHeight_,couponClearance_,breakWidth_})connect(box,&QDoubleSpinBox::valueChanged,this,[this]{invalidate();});
    for(auto* box:{stockWidth_,stockHeight_,stockKerf_})connect(box,&QDoubleSpinBox::valueChanged,this,[this]{if(!updating_)selectScheme();});
    for(auto* box:{order_,available_,maxRows_,maxCols_,minPcs_,maxPcs_,couponCount_,breakHorizontal_,breakVertical_})connect(box,&QSpinBox::valueChanged,this,[this]{invalidate();});
    for(auto* box:{rotate_,mixed_,nested_,pcsRotate_,couponEnabled_,couponRotate_,whiteOil_,staggered_,alternateSetRows_,autoCounts_,exchangeMargins_,breakEnabled_})connect(box,&QCheckBox::toggled,this,[this]{invalidate();});
    connect(delivery_,&QComboBox::currentIndexChanged,this,[this]{invalidate();});connect(manual_,&QTableWidget::itemChanged,this,[this]{invalidate();});
    connect(&watcher_,&QFutureWatcher<Job>::finished,this,[this]{auto job=watcher_.result();setBusy(false);if(job.generation!=generation_){status_->setText("输入已变化，旧结果已丢弃。");return;}if(!job.error.isEmpty()){status_->setText(job.error);return;}publish(std::move(job.result.schemes));status_->setText(QString("校验 %1 个候选，拒绝 %2 个。%3").arg(job.result.considered).arg(job.result.rejectedGeometry).arg(job.result.truncated?" 已达到搜索预算，结果未穷举。":" 有限候选搜索，非全局最优。"));if(!job.warning.isEmpty())status_->setText(status_->text()+"\n"+job.warning);});
    calculatedMaterial_=material();apply_->setEnabled(false);generate_->setEnabled(false);
    splitter->setStretchFactor(0,1);splitter->setStretchFactor(1,4);splitter->setSizes({300,900});setCurrentSet(std::nullopt);
}
MaterialPlanSection::~MaterialPlanSection(){cancelAndWait();}
fpc::Stock MaterialPlanSection::stock() const {fpc::Stock s;s.width=stockWidth_->value();s.height=stockHeight_->value();s.kerf=stockKerf_->value();return s;}
void MaterialPlanSection::rebuildLayoutEditor(){
    bool was=updating_;updating_=true;layoutTable_->setRowCount(0);int index=selectedIndex();if(index>=0&&valid_){const auto& scheme=schemes_[index];
        auto add=[&](QString kind,QRectF box,int rotation){int row=layoutTable_->rowCount();layoutTable_->insertRow(row);QStringList cells{kind,value(box.x(),6),value(box.y(),6),value(box.width(),6),value(box.height(),6),QString::number(rotation)};for(int c=0;c<6;++c){auto* item=new QTableWidgetItem(cells[c]);if(c==0||c==3||c==4)item->setFlags(item->flags()&~Qt::ItemIsEditable);layoutTable_->setItem(row,c,item);}};
        for(const auto& p:scheme.layout.placements)add(p.variant?"SET B":"SET A",p.box,p.rotation);
        for(const auto& box:scheme.layout.coupons)add("阻抗条",box,box.width()==calculatedMaterial_.coupon.width?0:90);
    }updating_=was;
}
void MaterialPlanSection::editLayout(){
    if(updating_||busy_||!valid_)return;
    int index=selectedIndex();if(index<0)return;
    try{auto changed=schemes_[index];int sets=changed.layout.placements.size();
        for(int row=0;row<layoutTable_->rowCount();++row){double values[3];for(int c=0;c<3;++c){bool ok=false;values[c]=layoutTable_->item(row,c==2?5:c+1)->text().toDouble(&ok);if(!ok||!std::isfinite(values[c]))throw std::runtime_error("位置表请输入有效数值。");}if(values[2]!=std::floor(values[2])||values[2]<0||values[2]>270||int(values[2])%90)throw std::runtime_error("旋转只允许 0/90/180/270°，不镜像。");
            if(row<sets){auto& p=changed.layout.placements[row];const auto& set=p.variant?*changed.alternative:changed.set;p.rotation=int(values[2]);p.box={values[0],values[1],p.rotation%180?set.height:set.width,p.rotation%180?set.width:set.height};}
            else{int rotation=int(values[2]);auto& box=changed.layout.coupons[row-sets];box={values[0],values[1],rotation%180?calculatedMaterial_.coupon.height:calculatedMaterial_.coupon.width,rotation%180?calculatedMaterial_.coupon.width:calculatedMaterial_.coupon.height};}
        }changed.metrics=fpc::calculateScheme(calculatedMaterial_,changed);changed.layout.method="手动 WPNL 排布（已校验）";schemes_[index]=std::move(changed);++schemeRevision_;rebuildTable();status_->setText("位置已更新：SET / 阻抗条均通过边界与净距检查。");
    }catch(const std::exception& e){status_->setText(errorText(e));rebuildLayoutEditor();}
}
void MaterialPlanSection::moveLayout(int row,QPointF delta){
    if(!valid_||busy_||row<0||row>=layoutTable_->rowCount())return;
    bool was=updating_;updating_=true;layoutTable_->item(row,1)->setText(value(layoutTable_->item(row,1)->text().toDouble()+delta.x(),6));layoutTable_->item(row,2)->setText(value(layoutTable_->item(row,2)->text().toDouble()+delta.y(),6));updating_=was;editLayout();
}
void MaterialPlanSection::compareSizes(){
    if(busy_||!current_)return;
    try{if(wpnlSpecs_->rowCount()==0)throw std::runtime_error("请增加 WPNL 规格。");fpc::Material bestMaterial;QVector<fpc::Scheme> best;QStringList report;
        for(int row=0;row<wpnlSpecs_->rowCount();++row){bool okW=false,okH=false;auto* w=wpnlSpecs_->item(row,0);auto* h=wpnlSpecs_->item(row,1);double width=w?w->text().toDouble(&okW):0,height=h?h->text().toDouble(&okH):0;if(!okW||!okH||!std::isfinite(width)||!std::isfinite(height)||width<=0||height<=0)throw std::runtime_error("WPNL 规格表包含无效尺寸。");try{fpc::cutStock(stock(),width,height);}catch(const std::exception& e){report<<QString("%1×%2: 大料放不下：%3").arg(width).arg(height).arg(errorText(e));continue;}auto m=material();m.width=width;m.height=height;auto candidates=fpc::compare(m,{*current_});if(candidates.isEmpty()){report<<QString("%1×%2: 无可行 SET").arg(width).arg(height);continue;}const auto& first=candidates.first();report<<QString("%1×%2: %3 SET / %4 PCS / 利用率 %5").arg(width).arg(height).arg(first.metrics.setsPerPanel).arg(first.metrics.piecesPerPanel).arg(percentage(first.metrics.setPanelUtilization));
            // Headline metric is the single panelization utilization: SET area *
            // SET count / WPNL nominal area. PCS true-area rates are auxiliary only
            // and must not drive the "best WPNL" selection.
            double ratio=first.metrics.setPanelUtilization;double old=best.isEmpty()?-1:best.first().metrics.setPanelUtilization;if(ratio>old){best=std::move(candidates);bestMaterial=m;}
        }if(best.isEmpty())throw std::runtime_error("规格表中没有可行 WPNL。");updating_=true;width_->setValue(bestMaterial.width/previousScale_);height_->setValue(bestMaterial.height/previousScale_);updating_=false;calculatedMaterial_=bestMaterial;publish(std::move(best));status_->setText("按拼版利用率（SET 面积×SET 数÷WPNL 名义面积）选取已验证规格（仅比较当前 SET，不改变其 PCS 布局）：\n"+report.join("\n"));
    }catch(const std::exception& e){invalidate(errorText(e));}
}
namespace {
// Templates cover both dialog pages: the material section owns WPNL / cutting
// fields, while the panel page owns SET array, rail and break-edge fields.
QWidget* templateScope(QWidget* widget) {
    auto* owner=widget->window()?widget->window():widget->parentWidget();
    return owner?owner:widget;
}
template<typename Type>
QList<Type*> scopedChildren(QWidget* scope) {
    auto fields=scope->findChildren<Type*>();
    // The independent measurement worksheet is not a manufacturing template.
    fields.removeIf([](Type* field){return field->objectName().startsWith("panelEstimate")||field->objectName()=="panelSourceUnits";});
    return fields;
}
}
void MaterialPlanSection::saveTemplate(QString path){
    if(busy_)return;
    bool automation=!path.isEmpty();if(path.isEmpty())path=QFileDialog::getSaveFileName(this,"保存拼版参数模板","panel-template.json","模板 (*.json)");if(path.isEmpty())return;
    try{
        Document protection;protection.protectedSourcePaths=protectedSources_;io::protectSources(protection,path);
        auto* scope=templateScope(this);QJsonObject fields;
        for(auto* box:scopedChildren<QDoubleSpinBox>(scope))if(!box->objectName().isEmpty())fields[box->objectName()]=box->value();
        for(auto* box:scopedChildren<QSpinBox>(scope))if(!box->objectName().isEmpty())fields[box->objectName()]=box->value();
        for(auto* box:scopedChildren<QCheckBox>(scope))if(!box->objectName().isEmpty())fields[box->objectName()]=box->isChecked();
        for(auto* box:scopedChildren<QComboBox>(scope))if(!box->objectName().isEmpty())fields[box->objectName()]=box->currentIndex();
        QJsonArray sizes;for(int row=0;row<wpnlSpecs_->rowCount();++row){sizes.append(QJsonArray{wpnlSpecs_->item(row,0)?wpnlSpecs_->item(row,0)->text():"",wpnlSpecs_->item(row,1)?wpnlSpecs_->item(row,1)->text():""});}
        QJsonObject state{{"schema",2},{"scope","parameters, break edges and WPNL sizes; PCS geometry is not stored"},{"fields",fields},{"sizes",sizes}};
        if(templateExtra)state["extra"]=templateExtra();
        auto bytes=QJsonDocument(state).toJson();QSaveFile file(path);file.setDirectWriteFallback(false);
        if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit())throw std::runtime_error("模板原子保存失败。");
        status_->setText("已保存参数模板（SET / WPNL / 开料 / 折断边 / 规格表）；不保存 PCS 几何。");
    }catch(const std::exception& e){status_->setText(errorText(e));if(automation)throw;}
}
void MaterialPlanSection::loadTemplate(QString path){
    if(busy_)return;
    bool automation=!path.isEmpty();if(path.isEmpty())path=QFileDialog::getOpenFileName(this,"载入拼版参数模板",{},"模板 (*.json)");if(path.isEmpty())return;
    try{
        QFile file(path);if(!file.open(QIODevice::ReadOnly)||file.size()>1024*1024)throw std::runtime_error("模板不可读取或超过 1 MiB。");
        QJsonParseError error;auto json=QJsonDocument::fromJson(file.readAll(),&error);auto root=json.object();
        int schema=root.value("schema").toInt();
        if(error.error!=QJsonParseError::NoError||(schema!=1&&schema!=2)||!root.value("fields").isObject()||root.value("sizes").toArray().size()>32)throw std::runtime_error("模板格式无效。");
        auto fields=root.value("fields").toObject();auto* scope=templateScope(this);
        // Validate every value before mutating any widget, so a bad template is atomic.
        for(auto* box:scopedChildren<QDoubleSpinBox>(scope))if(fields.contains(box->objectName())){auto v=fields.value(box->objectName());if(!v.isDouble()||!std::isfinite(v.toDouble())||v.toDouble()<box->minimum()||v.toDouble()>box->maximum())throw std::runtime_error("模板数字超过参数范围。");}
        for(auto* box:scopedChildren<QSpinBox>(scope))if(fields.contains(box->objectName())){auto v=fields.value(box->objectName());if(!v.isDouble()||v.toDouble()!=std::floor(v.toDouble())||v.toDouble()<box->minimum()||v.toDouble()>box->maximum())throw std::runtime_error("模板整数超过参数范围。");}
        for(auto* box:scopedChildren<QComboBox>(scope))if(fields.contains(box->objectName())){auto v=fields.value(box->objectName());if(!v.isDouble()||v.toDouble()!=std::floor(v.toDouble())||v.toDouble()<0||v.toDouble()>=box->count())throw std::runtime_error("模板选项无效。");}
        for(auto* box:scopedChildren<QCheckBox>(scope))if(fields.contains(box->objectName())&&!fields.value(box->objectName()).isBool())throw std::runtime_error("模板开关无效。");
        for(const auto& entry:root.value("sizes").toArray()){if(!entry.isArray()||entry.toArray().size()!=2)throw std::runtime_error("模板规格表无效。");for(const auto& cell:entry.toArray()){bool ok=false;double size=cell.toString().toDouble(&ok);if(!ok||!std::isfinite(size)||size<=0||size>100000)throw std::runtime_error("模板规格尺寸无效。");}}
        if(schema==2&&templateExtra&&root.contains("extra")&&!root.value("extra").isArray())throw std::runtime_error("模板折断边数据无效。");
        if(schema==2&&applyTemplateExtra)applyTemplateExtra(root.value("extra").toArray(),true);
        updating_=true;
        for(auto* box:scopedChildren<QComboBox>(scope))if(fields.contains(box->objectName())){QSignalBlocker blocker(box);box->setCurrentIndex(fields.value(box->objectName()).toInt());}
        previousScale_=displayUnits_->currentIndex()?25.4:1;
        for(auto* box:scopedChildren<QDoubleSpinBox>(scope))if(fields.contains(box->objectName())){QSignalBlocker blocker(box);box->setValue(fields.value(box->objectName()).toDouble());}
        for(auto* box:scopedChildren<QSpinBox>(scope))if(fields.contains(box->objectName())){QSignalBlocker blocker(box);box->setValue(fields.value(box->objectName()).toInt());}
        for(auto* box:scopedChildren<QCheckBox>(scope))if(fields.contains(box->objectName())){QSignalBlocker blocker(box);box->setChecked(fields.value(box->objectName()).toBool());}
        auto sizes=root.value("sizes").toArray();wpnlSpecs_->setRowCount(sizes.size());
        for(int row=0;row<sizes.size();++row){auto pair=sizes[row].toArray();for(int c=0;c<2;++c)wpnlSpecs_->setItem(row,c,new QTableWidgetItem(pair[c].toString()));}
        updating_=false;
        // Tables belong to the panel page; the hook validates before mutating.
        if(schema==2&&applyTemplateExtra)applyTemplateExtra(root.value("extra").toArray(),false);
        invalidate("模板已载入，请重新计算 WPNL。");
    }catch(const std::exception& e){updating_=false;status_->setText(errorText(e));if(automation)throw;}
}
void MaterialPlanSection::setCurrentSet(std::optional<fpc::SetSpec> set) {
    auto same=[](const std::optional<fpc::SetSpec>& a,const std::optional<fpc::SetSpec>& b){
        if(a.has_value()!=b.has_value())return false;
        if(!a)return true;
        return a->name==b->name&&a->width==b->width&&a->height==b->height&&a->units==b->units&&a->unitArea==b->unitArea&&a->left==b->left&&a->right==b->right&&a->bottom==b->bottom&&a->top==b->top&&a->hasGeometry==b->hasGeometry&&a->source==b->source&&a->options==b->options;
    };
    bool changed=!same(current_,set);
    if(changed&&busy_&&cancelled_)cancelled_->store(true);
    if(changed)++generation_;
    current_=std::move(set);
    if(current_)currentLabel_->setText(QString("当前 SET：%1 × %2 mm ｜ %3 PCS/SET ｜ 单 PCS %4 mm² ｜ 工艺边 左/右/下/上 %5/%6/%7/%8 mm%9")
        .arg(value(current_->width,3),value(current_->height,3)).arg(current_->units).arg(value(current_->unitArea,3)).arg(value(current_->left,3),value(current_->right,3),value(current_->bottom,3),value(current_->top,3)).arg(current_->hasGeometry?"":"（无真实 PCS 几何）"));
    else currentLabel_->setText("当前拼版尚未确认 SET。");
    bool canSearch=current_&&current_->hasGeometry;
    search_->setEnabled(!busy_&&canSearch);
    search_->setToolTip(canSearch?"基于当前 PCS 外形搜索不同 SET；当前 SET 保留为比较基准。":"需要先在“拼版 SET”页确认真实 PCS 外形。");
    if(changed)invalidate("SET 已变化，请重新计算。");
}
void MaterialPlanSection::activate(){if(!busy_&&!valid_&&(current_||manual_->rowCount()>0))compare();}
void MaterialPlanSection::cancelAndWait(){if(cancelled_)cancelled_->store(true);if(watcher_.isRunning())watcher_.waitForFinished();busy_=false;}
void MaterialPlanSection::addManual(fpc::SetSpec s) {
    bool was=updating_;updating_=true;int row=manual_->rowCount();manual_->insertRow(row);
    QStringList values{s.name,value(s.width,6),value(s.height,6),QString::number(s.units),value(s.unitArea,6),value(s.left,6),value(s.right,6),value(s.bottom,6),value(s.top,6)};
    for(int col=0;col<values.size();++col)manual_->setItem(row,col,new QTableWidgetItem(values[col]));
    updating_=was;
}
void MaterialPlanSection::invalidate(QString reason){
    if(updating_)return;
    if(onInputsChanged)onInputsChanged();
    ++generation_;if(busy_&&cancelled_)cancelled_->store(true);
    valid_=false;apply_->setEnabled(false);generate_->setEnabled(false);
    updating_=true;results_->setRowCount(0);visibleOrder_.clear();schemes_.clear();baseline_=-1;++schemeRevision_;updating_=false;
    summary_->setText("结果已失效，请重新计算。");*preview_->document=Document{};preview_->synchronize();*cuttingPreview_->document=Document{};cuttingPreview_->synchronize();*linkedSet_->document=Document{};linkedSet_->synchronize();linkedWpnl_->synchronize();linkedCut_->synchronize();layoutTable_->setRowCount(0);detail_->setEnabled(false);
    status_->setText(reason.isEmpty()?"输入已变化，请重新计算。":reason);
}
fpc::Material MaterialPlanSection::material() const {
    fpc::Material m;double scale=previousScale_;m.width=width_->value()*scale;m.height=height_->value()*scale;m.left=left_->value()*scale;m.right=right_->value()*scale;m.bottom=bottom_->value()*scale;m.top=top_->value()*scale;m.gapX=gapX_->value()*scale;m.gapY=gapY_->value()*scale;m.allowRotate=rotate_->isChecked();m.mixedOrientations=mixed_->isChecked();m.order=order_->value();m.availablePanels=available_->value();m.yieldPercent=yield_->value();m.delivery=delivery_->currentIndex()?fpc::Delivery::CompleteSets:fpc::Delivery::Pieces;
    m.coupon={couponEnabled_->isChecked(),couponRotate_->isChecked(),couponWidth_->value(),couponHeight_->value(),couponClearance_->value(),couponCount_->value()};m.whiteOil=whiteOil_->isChecked();m.staggered=staggered_->isChecked();m.alternateRows=alternateSetRows_->isChecked();
    m.breaks={breakEnabled_->isChecked(),breakWidth_->value(),breakHorizontal_->value(),breakVertical_->value()};return m;
}
void MaterialPlanSection::unitsChanged() {
    double next=displayUnits_->currentIndex()?25.4:1;updating_=true;
    // Suppress example matching while the scale itself is being swapped.
    applyingExample_=true;
    for(auto* box:{width_,height_,left_,right_,bottom_,top_,gapX_,gapY_})box->setValue(box->value()*previousScale_/next);
    previousScale_=next;applyingExample_=false;updating_=false;syncWpnlExample();invalidate();
}
void MaterialPlanSection::syncWpnlExample(){
    if(applyingExample_||!example_)return;
    double w=width_->value()*previousScale_,h=height_->value()*previousScale_;
    int matched=0;const auto& presets=wpnlExamples();
    for(int i=0;i<presets.size();++i)if(std::abs(presets[i].widthInch*25.4-w)<5e-6&&std::abs(presets[i].heightInch*25.4-h)<5e-6){matched=i+1;break;}
    applyingExample_=true;example_->setCurrentIndex(matched);applyingExample_=false;
}
void MaterialPlanSection::compare() {
    if(busy_)return;
    if(beforeRead)beforeRead();
    try {
        auto m=material();QVector<fpc::SetSpec> list;
        if(current_)list.append(*current_);
        for(int row=0;row<manual_->rowCount();++row) {
            fpc::SetSpec s;s.name=manual_->item(row,0)?manual_->item(row,0)->text():QString("SET %1").arg(row+1);double values[8];
            for(int col=1;col<9;++col){bool ok=false;auto* item=manual_->item(row,col);values[col-1]=item?item->text().toDouble(&ok):0;if(!ok||!std::isfinite(values[col-1]))throw std::runtime_error("SET 表格请输入有效数值。");}
            if(values[2]!=std::floor(values[2])||values[2]<1||values[2]>100000)throw std::runtime_error("PCS/SET 必须是 1–100000 的整数。");
            s.width=values[0];s.height=values[1];s.units=int(values[2]);s.unitArea=values[3];s.left=values[4];s.right=values[5];s.bottom=values[6];s.top=values[7];
            list.append(s);
        }
        if(list.isEmpty())throw std::runtime_error("请先确认当前拼版 SET，或增加一个比较 SET。");
        calculatedMaterial_=m;publish(fpc::compare(m,list));status_->setText(QString("已计算 %1 个可行排布。").arg(schemes_.size()));
    }catch(const std::exception& e){valid_=false;apply_->setEnabled(false);generate_->setEnabled(false);status_->setText(errorText(e));}
}
void MaterialPlanSection::search() {
    if(beforeRead)beforeRead();
    if(busy_||!current_||!current_->hasGeometry)return;
    try {
        auto m=material();fpc::workArea(m);calculatedMaterial_=m;fpc::SearchOptions o;o.automaticCounts=autoCounts_->isChecked();o.exchangeMargins=exchangeMargins_->isChecked();o.maxRows=maxRows_->value();o.maxColumns=maxCols_->value();o.minPieces=minPcs_->value();o.maxPieces=maxPcs_->value();o.nested=nested_->isChecked();o.allowPcsQuarterTurn=pcsRotate_->isChecked();o.minSetWidth=minSetWidth_->value();o.minSetHeight=minSetHeight_->value();o.maxSetWidth=maxSetWidth_->value();o.maxSetHeight=maxSetHeight_->value();auto source=current_->source;auto process=current_->options;auto baseline=*current_;quint64 generation=generation_;
        valid_=false;cancelled_=std::make_shared<std::atomic_bool>(false);auto token=cancelled_;setBusy(true);status_->setText("后台搜索中…（45 秒 / 512 候选预算）");
        watcher_.setFuture(QtConcurrent::run([m,source,process,o,token,baseline,generation]{Job job;job.generation=generation;try{
            job.result=fpc::search(m,source,process,o,[token]{return token->load();});
            try{auto original=fpc::compare(m,{baseline});for(auto& s:original)job.result.schemes.append(std::move(s));}catch(const std::exception& e){job.warning="基准 SET 方案未能重新计算，结果中缺少当前 SET："+errorText(e);}
        }catch(const std::exception& e){job.error=errorText(e);}return job;}));
    }catch(const std::exception& e){status_->setText(errorText(e));}
}
void MaterialPlanSection::setBusy(bool busy) {
    busy_=busy;search_->setEnabled(!busy&&current_&&current_->hasGeometry);compare_->setEnabled(!busy);cancel_->setEnabled(busy);manual_->setEnabled(!busy);
    for(auto* box:findChildren<QDoubleSpinBox*>())box->setEnabled(!busy);
    for(auto* box:findChildren<QSpinBox*>())box->setEnabled(!busy);
    for(QWidget* box:QVector<QWidget*>{rotate_,mixed_,nested_,pcsRotate_,delivery_,displayUnits_,example_,couponEnabled_,couponRotate_,whiteOil_,staggered_,alternateSetRows_,autoCounts_,exchangeMargins_,breakEnabled_,breakHorizontal_,breakVertical_,captureA_,captureB_,compareAB_,wpnlSpecs_,layoutTable_})box->setEnabled(!busy);
    for(auto* button:findChildren<QPushButton*>())if(button->objectName()=="panelTemplateSave"||button->objectName()=="panelTemplateLoad"||button->objectName()=="wpnlCompareSizes")button->setEnabled(!busy);
    maxRows_->setEnabled(!busy&&!autoCounts_->isChecked());maxCols_->setEnabled(!busy&&!autoCounts_->isChecked());
    apply_->setEnabled(!busy&&valid_);generate_->setEnabled(!busy&&valid_);
}
void MaterialPlanSection::publish(QVector<fpc::Scheme> schemes){
    schemes_=std::move(schemes);++schemeRevision_;
    std::stable_sort(schemes_.begin(),schemes_.end(),[](const fpc::Scheme& a,const fpc::Scheme& b){if(a.metrics.piecesPerPanel!=b.metrics.piecesPerPanel)return a.metrics.piecesPerPanel>b.metrics.piecesPerPanel;return a.metrics.setPanelUtilization>b.metrics.setPanelUtilization;});
    valid_=!schemes_.isEmpty();baseline_=valid_?0:-1;
    if(current_)for(int i=0;i<schemes_.size();++i)if(schemes_[i].set.name==current_->name&&schemes_[i].set.hasGeometry){baseline_=i;break;}
    rebuildTable();
}
int MaterialPlanSection::selectedIndex() const {int row=results_->currentRow();return row>=0&&row<visibleOrder_.size()?visibleOrder_[row]:-1;}
void MaterialPlanSection::rebuildTable() {
    int selected=selectedIndex();updating_=true;visibleOrder_.clear();for(int i=0;i<schemes_.size();++i)visibleOrder_.append(i);
    std::stable_sort(visibleOrder_.begin(),visibleOrder_.end(),[this](int a,int b){const auto& x=schemes_[a].metrics;const auto& y=schemes_[b].metrics;
        if(sort_->currentIndex()==1&&x.panelsRequired!=y.panelsRequired)return x.panelsRequired<y.panelsRequired;
        if(sort_->currentIndex()==2&&x.trueAreaKnown!=y.trueAreaKnown)return x.trueAreaKnown;
        if(sort_->currentIndex()==2&&x.pcsPanelUtilization!=y.pcsPanelUtilization)return x.pcsPanelUtilization>y.pcsPanelUtilization;
        if(sort_->currentIndex()==3&&x.setPanelUtilization!=y.setPanelUtilization)return x.setPanelUtilization>y.setPanelUtilization;
        return x.piecesPerPanel>y.piecesPerPanel;});
    results_->setRowCount(schemes_.size());
    for(int row=0;row<visibleOrder_.size();++row){int index=visibleOrder_[row];const auto& s=schemes_[index];const auto& x=s.metrics;
        QStringList values{(index==baseline_?"[基准] ":"")+s.set.name,value(s.set.width,3)+" × "+value(s.set.height,3)+(s.alternative?" + B "+value(s.alternative->width,3)+"×"+value(s.alternative->height,3):""),QString::number(s.set.units)+(s.alternative?" / "+QString::number(s.alternative->units):""),s.layout.method,QString::number(x.setsPerPanel),QString::number(x.piecesPerPanel),percentage(x.setPanelUtilization),percentage(x.setWorkUtilization),x.trueAreaKnown?percentage(x.pcsSetUtilization):"未知",x.trueAreaKnown?percentage(x.pcsSetInnerUtilization):"未知",x.trueAreaKnown?percentage(x.pcsPanelUtilization):"未知",x.trueAreaKnown?percentage(x.pcsWorkUtilization):"未知",QString::number(x.panelsRequired),QString::number(x.expectedShipment),QString::number(x.excess),QString::number(x.availableShipment),baseline_>=0?signedNumber(x.piecesPerPanel-schemes_[baseline_].metrics.piecesPerPanel):"—"};
        for(int col=0;col<values.size();++col)results_->setItem(row,col,new QTableWidgetItem(values[col]));
    }
    if(valid_){int row=visibleOrder_.indexOf(selected);results_->selectRow(row>=0?row:0);}updating_=false;selectScheme();
}
void MaterialPlanSection::selectScheme() {
    int index=selectedIndex();apply_->setEnabled(valid_&&!busy_&&index>=0&&schemes_[index].set.hasGeometry&&!schemes_[index].alternative);generate_->setEnabled(valid_&&!busy_&&index>=0);
    if(index<0){summary_->setText("没有可放入 WPNL 的方案，请检查尺寸/边距/方向限制。");*preview_->document=Document{};preview_->synchronize();*cuttingPreview_->document=Document{};cuttingPreview_->synchronize();*linkedSet_->document=Document{};linkedSet_->synchronize();linkedWpnl_->synchronize();linkedCut_->synchronize();layoutTable_->setRowCount(0);detail_->setEnabled(false);return;}
    const auto& s=schemes_[index];const auto& x=s.metrics;
    summary_->setToolTip("CAD 来源按单 PCS 外轮廓包围面积计算，不扣内部孔槽；手动输入面积未经几何验证。预计出货不是保证。");
    detail_->setEnabled(s.set.hasGeometry&&(!s.alternative||s.alternative->hasGeometry));if(!detail_->isEnabled()){QSignalBlocker blocker(detail_);detail_->setChecked(false);}
    QString delta;if(baseline_>=0){const auto& b=schemes_[baseline_];delta=QString("相对基准：PCS/Panel %1；SET面积变化 %2%；SET占料率变化 %3 个百分点；所需大料 %4 张。")
        .arg(signedNumber(x.piecesPerPanel-b.metrics.piecesPerPanel),value(100*(x.setArea/b.metrics.setArea-1),2),value(x.setPanelUtilization-b.metrics.setPanelUtilization,2),signedNumber(x.panelsRequired-b.metrics.panelsRequired));}
    QString auxiliary=x.trueAreaKnown?QString("辅助占料率（%5，非拼版利用率）：PCS/WPNL %1 ｜ /工作区 %2 ｜ /SET %3 ｜ /去边SET %4")
        .arg(percentage(x.pcsPanelUtilization),percentage(x.pcsWorkUtilization),percentage(x.pcsSetUtilization),percentage(x.pcsSetInnerUtilization)):QString("辅助占料率：未知（无真实 PCS 闭合面积）");
    if(x.trueAreaKnown)auxiliary=auxiliary.arg(s.set.hasGeometry?"外轮廓面积，不扣孔槽":"手动面积，未经几何验证");
    QString delivery=calculatedMaterial_.delivery==fpc::Delivery::Pieces?"按 PCS 良率":"按整 SET 良率";
    QString breakNote;
    try{auto lines=fpc::findBreaks(calculatedMaterial_,s.layout);if(!lines.isEmpty()){int h=0,v=0;for(const auto& line:lines)line.horizontal?++h:++v;
        breakNote=QString("\n中裁：%1 横 + %2 纵，槽宽 %3 mm → %4 块；槽位已避开 SET / 阻抗条，裁切顺序未验证。").arg(h).arg(v).arg(value(calculatedMaterial_.breaks.width,2)).arg(fpc::breakPieceCount(calculatedMaterial_,s.layout));}}catch(const std::exception& e){breakNote="\n中裁信息不可用（计算失败）："+errorText(e);}
    summary_->setText(QString("%1\n拼版利用率 = SET 面积×SET 数÷WPNL 名义面积 = %2（辅助SET占工作区 %3）；%4 SET/WPNL × %5 PCS/SET = %6 PCS/WPNL\n订单 %7 PCS，良率 %8%，%9 → 需 %10 WPNL，预计出货 %11（超交 %12）；现有 %13 WPNL 可出 %14。\n综合占料率（SET+阻抗条+中裁槽，辅助）= %16（阻抗条 %17 mm²，中裁槽 %18 mm²）\n%15")
        .arg(auxiliary,percentage(x.setPanelUtilization),percentage(x.setWorkUtilization)).arg(x.setsPerPanel).arg(s.set.units).arg(x.piecesPerPanel)
        .arg(calculatedMaterial_.order).arg(value(calculatedMaterial_.yieldPercent,2),delivery).arg(x.panelsRequired).arg(x.expectedShipment).arg(x.excess).arg(calculatedMaterial_.availablePanels).arg(x.availableShipment).arg(delta+breakNote)
        .arg(percentage(x.occupiedPanelUtilization)).arg(value(x.couponArea,2)).arg(value(x.breakArea,2)));
    // Generate the four drawings only when the row / detail / stock / scheme
    // revision actually changed; re-clicking the same row (or re-sorting) reuses
    // them. Any input mutation bumps schemeRevision_ or changes the key.
    const auto stockNow=stock();const bool detail=detail_->isChecked();
    if(schemeView_.index!=index||schemeView_.detail!=detail||schemeView_.revision!=schemeRevision_||schemeView_.stockWidth!=stockNow.width||schemeView_.stockHeight!=stockNow.height||schemeView_.stockKerf!=stockNow.kerf){
        schemeView_=SchemeViewCache{};schemeView_.index=index;schemeView_.detail=detail;schemeView_.revision=schemeRevision_;schemeView_.stockWidth=stockNow.width;schemeView_.stockHeight=stockNow.height;schemeView_.stockKerf=stockNow.kerf;
        try{schemeView_.wpnl=fpc::drawing(calculatedMaterial_,s,detail);}catch(const std::exception& e){schemeView_.wpnlError=errorText(e);}
        if(s.set.hasGeometry){try{auto result=engineering::panel::generate(s.set.source,s.set.options);schemeView_.linkedSet=engineering::panel::drawing(result,s.set.options);}catch(const std::exception& e){schemeView_.linkedSetError=errorText(e);}}
        try{schemeView_.cutting=fpc::cuttingDrawing(stockNow,calculatedMaterial_,s);auto cut=fpc::cutStock(stockNow,calculatedMaterial_.width,calculatedMaterial_.height);schemeView_.cuttingSuffix=QString("\n开料：%1 WPNL/大料，%2 SET/大料，%3 PCS/大料；WPNL占料 %4。").arg(cut.panels.size()).arg(cut.panels.size()*x.setsPerPanel).arg(cut.panels.size()*x.piecesPerPanel).arg(percentage(cut.utilization));}catch(const std::exception& e){schemeView_.cuttingSuffix="\n开料不可用："+errorText(e);}
    }
    *preview_->document=schemeView_.wpnl;preview_->synchronize();if(static_cast<MaterialPreviewCanvas*>(preview_)->autoFit)preview_->fitDrawing();if(!schemeView_.wpnlError.isEmpty())status_->setText(schemeView_.wpnlError);
    if(s.alternative){qint64 a=0,b=0;for(const auto& p:s.layout.placements)(p.variant?b:a)++;summary_->setText(QString("同料号 A/B：%1 A SET × %2 PCS + %3 B SET × %4 PCS = %5 PCS/WPNL；需 %6 WPNL，预计出货 %7 PCS。\n阻抗条 %8 条；不含电气结构；非全局最优。").arg(a).arg(s.set.units).arg(b).arg(s.alternative->units).arg(x.piecesPerPanel).arg(x.panelsRequired).arg(x.expectedShipment).arg(s.layout.coupons.size()));}
    rebuildLayoutEditor();
    *linkedSet_->document=schemeView_.linkedSet;linkedSet_->synchronize();linkedSet_->fitDrawing();if(!schemeView_.linkedSetError.isEmpty())status_->setText(schemeView_.linkedSetError);
    *cuttingPreview_->document=schemeView_.cutting;cuttingPreview_->synchronize();cuttingPreview_->fitDrawing();summary_->setText(summary_->text()+schemeView_.cuttingSuffix);
    linkedWpnl_->synchronize();linkedCut_->synchronize();if(materialTabs_->currentIndex()==3){linkedWpnl_->fitDrawing();linkedCut_->fitDrawing();}
}
void MaterialPlanSection::writePdf(const QString& path,bool report) {
    QTemporaryDir temp;if(!temp.isValid())throw std::runtime_error("无法创建 PDF 临时目录。");auto temporary=temp.filePath("fpc.pdf");
    {QPdfWriter writer(temporary);writer.setPageSize(QPageSize(QPageSize::A4));writer.setPageOrientation(QPageLayout::Landscape);writer.setResolution(150);
        if(report){QString html="<h1>SET → WPNL 方案比较</h1><p>WPNL "+value(calculatedMaterial_.width,3)+" × "+value(calculatedMaterial_.height,3)+" mm；订单 "+QString::number(calculatedMaterial_.order)+" PCS；预计良率 "+value(calculatedMaterial_.yieldPercent,2)+"%。</p><p>WPNL预留 左/右/下/上："+value(calculatedMaterial_.left,3)+" / "+value(calculatedMaterial_.right,3)+" / "+value(calculatedMaterial_.bottom,3)+" / "+value(calculatedMaterial_.top,3)+" mm；SET间距 X/Y："+value(calculatedMaterial_.gapX,3)+" / "+value(calculatedMaterial_.gapY,3)+" mm；SET旋转："+(calculatedMaterial_.allowRotate?"允许":"禁止")+"；出货规则："+(calculatedMaterial_.delivery==fpc::Delivery::Pieces?"按PCS良率":"按完整SET良率")+"。</p><p>拼版利用率（ headline ）= SET 外框面积×SET 数÷WPNL 名义面积；PCS/工作区/去边各率为辅助占料率（外轮廓包围面积，不扣孔槽），非拼版利用率；A/B 按各自 PCS 数求和，完整 SET 良率按 A/B 分别取整。阻抗条仅尺寸占位，不生成电气结构。预计出货非保证。</p><table border='1' cellspacing='0' cellpadding='4'><tr><th>方案</th><th>SET mm (A/B)</th><th>PCS/SET (A/B)</th><th>排法</th><th>SET/WPNL</th><th>PCS/WPNL</th><th>拼版利用率SET占WPNL%</th><th>辅助PCS占WPNL%</th><th>辅助PCS占工作区%</th><th>需WPNL张数</th><th>预计出货PCS</th></tr>";
            for(int i:visibleOrder_){const auto& s=schemes_[i];const auto& x=s.metrics;html+=QString("<tr><td>")+(i==baseline_?"[基准] ":"")+s.set.name.toHtmlEscaped()+"</td><td>"+value(s.set.width,3)+"×"+value(s.set.height,3)+(s.alternative?" / "+value(s.alternative->width,3)+"×"+value(s.alternative->height,3):QString())+"</td><td>"+QString::number(s.set.units)+(s.alternative?" / "+QString::number(s.alternative->units):QString())+"</td><td>"+s.layout.method.toHtmlEscaped()+"</td><td>"+QString::number(x.setsPerPanel)+"</td><td>"+QString::number(x.piecesPerPanel)+"</td><td>"+percentage(x.setPanelUtilization)+"</td><td>"+(x.trueAreaKnown?percentage(x.pcsPanelUtilization):"未知")+"</td><td>"+(x.trueAreaKnown?percentage(x.pcsWorkUtilization):"未知")+"</td><td>"+QString::number(x.panelsRequired)+"</td><td>"+QString::number(x.expectedShipment)+"</td></tr>";}
            html+="</table><h2>变化量（相对选定基准）</h2><table border='1' cellspacing='0' cellpadding='4'><tr><th>方案</th><th>SET面积变化%</th><th>PCS/Panel变化</th><th>SET占料率百分点</th><th>材料张数变化</th></tr>";
            if(baseline_>=0)for(int i:visibleOrder_){const auto& s=schemes_[i];const auto& b=schemes_[baseline_];html+="<tr><td>"+s.set.name.toHtmlEscaped()+"</td><td>"+value(100*(s.metrics.setArea/b.metrics.setArea-1),2)+"</td><td>"+signedNumber(s.metrics.piecesPerPanel-b.metrics.piecesPerPanel)+"</td><td>"+value(s.metrics.setPanelUtilization-b.metrics.setPanelUtilization,2)+"</td><td>"+signedNumber(s.metrics.panelsRequired-b.metrics.panelsRequired)+"</td></tr>";}
            html+="</table>";QTextDocument document;document.setHtml(html);document.print(&writer);
        } else {int index=selectedIndex();if(index<0)throw std::runtime_error("未选择方案。");auto d=fpc::drawing(calculatedMaterial_,schemes_[index],detail_->isChecked());CadCanvas output(std::make_shared<Document>(std::move(d)));QPainter painter(&writer);if(!painter.isActive())throw std::runtime_error("PDF 绘制失败。");output.renderDocument(painter,{0,0,double(writer.width()),double(writer.height())});}
    }
    QFile input(temporary);QSaveFile output(path);output.setDirectWriteFallback(false);if(!input.open(QIODevice::ReadOnly)||!output.open(QIODevice::WriteOnly))throw std::runtime_error("PDF 文件无法写入。");auto bytes=input.readAll();if(output.write(bytes)!=bytes.size()||!output.commit())throw std::runtime_error("PDF 原子保存失败。");
}
void MaterialPlanSection::exportResults() {
    if(!valid_||busy_||selectedIndex()<0){QMessageBox::warning(this,"先计算","输入已改变或没有可行方案，请重新计算。");return;}
    int format=format_->currentIndex();QString extension=format==0?"csv":format==2?"dxf":format==4?"dwg":"pdf";
    if(format==4&&io::DwgAdapter::findConverter(converter_).isEmpty()){QMessageBox::warning(this,"DWG 需要 ODA","请先配置 ODA，或输出 DXF / PDF。");return;}
    QString path=QFileDialog::getSaveFileName(this,"导出拼版材料方案","FPC-material."+extension,extension.toUpper()+" (*."+extension+")");if(path.isEmpty())return;if(!path.endsWith("."+extension,Qt::CaseInsensitive))path+="."+extension;
    try {
        Document protection;protection.protectedSourcePaths=protectedSources_;io::protectSources(protection,path);
        if(format==0||format==1)saveReport(path,format==1);
        else if(format==3)writePdf(path,false);
        else io::DwgAdapter::save(fpc::drawing(calculatedMaterial_,schemes_[selectedIndex()],detail_->isChecked()),path,converter_);
        status_->setText("已导出："+path);
    }catch(const std::exception& e){QMessageBox::warning(this,"导出失败",errorText(e));}
}
void MaterialPlanSection::saveReport(QString path,bool pdf) {
    if(!valid_||busy_)throw std::runtime_error("结果无效或搜索未完成，请重新计算后导出。");
    Document protection;protection.protectedSourcePaths=protectedSources_;io::protectSources(protection,path);
    if(pdf){writePdf(path,true);return;}
    QSaveFile file(path);file.setDirectWriteFallback(false);auto bytes=fpc::csv(calculatedMaterial_,schemes_,baseline_).toUtf8();
    if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit())throw std::runtime_error("CSV 保存失败。");
}
PanelizationDialog::PanelizationDialog(const Document& source,const QSet<EntityId>& selection,QString converter,QWidget* parent)
    :QDialog(parent),original_(source),converter_(std::move(converter)) {
    setWindowTitle("拼版 · PCS → SET / ARRAY → WPNL → 大料");setObjectName("panelizationDialog");resize(1160,740);
    if(auto* screen=QGuiApplication::primaryScreen())resize(size().boundedTo(screen->availableGeometry().size()*0.92));
    auto* layout=new QVBoxLayout(this);layout->setContentsMargins(8,6,8,6);layout->setSpacing(6);
    auto* viewBar=new QHBoxLayout;layout->addLayout(viewBar);viewBar->setSpacing(6);
    // Zoom controls in the common CAD order: zoom in, zoom out, fit, live scale.
    zoomIn_=new QPushButton("放大");zoomIn_->setObjectName("panelZoomIn");zoomIn_->setAutoDefault(false);zoomIn_->setToolTip("放大当前预览（滚轮 / + 键也可缩放）");viewBar->addWidget(zoomIn_);
    zoomOut_=new QPushButton("缩小");zoomOut_->setObjectName("panelZoomOut");zoomOut_->setAutoDefault(false);zoomOut_->setToolTip("缩小当前预览（滚轮 / - 键也可缩放）");viewBar->addWidget(zoomOut_);
    zoomFit_=new QPushButton("适应窗口");zoomFit_->setObjectName("panelZoomFit");zoomFit_->setAutoDefault(false);zoomFit_->setToolTip("恢复自动适应（Home 键也可）");viewBar->addWidget(zoomFit_);
    zoomScale_=new QLabel;zoomScale_->setObjectName("panelZoomScale");zoomScale_->setMinimumWidth(72);zoomScale_->setAlignment(Qt::AlignRight|Qt::AlignVCenter);zoomScale_->setToolTip("当前预览的缩放比例，100% = 适应窗口");zoomScale_->setText("缩放 —");viewBar->addWidget(zoomScale_);
    auto* stretch=new QWidget;stretch->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);viewBar->addWidget(stretch);
    fullscreen_=new QPushButton("全屏 (F11)");fullscreen_->setObjectName("panelFullscreen");fullscreen_->setCheckable(true);fullscreen_->setAutoDefault(false);viewBar->addWidget(fullscreen_);
    auto* modes=new QTabWidget;modes->setObjectName("panelModeTabs");modes_=modes;layout->addWidget(modes,1);
    auto* panelPage=new QWidget;auto* panelPageLayout=new QVBoxLayout(panelPage);panelPageLayout->setContentsMargins(0,0,0,0);modes->addTab(panelPage,"拼版 SET");
    auto* splitter=new QSplitter;splitter->setObjectName("panelWorkspaceSplitter");splitter->setChildrenCollapsible(false);panelPageLayout->addWidget(splitter,1);
    auto* tabs=new QTabWidget;tabs->setObjectName("panelTabs");tabs->setUsesScrollButtons(true);tabs->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);tabs_=tabs;splitter->addWidget(tabs);
    auto* sourceWidget=new QWidget;auto* sourceLayout=new QVBoxLayout(sourceWidget);
    auto* copyCanvas=new PanelCanvas(std::make_shared<Document>(source));copyCanvas->grid=false;sourceCanvas_=copyCanvas;sourceCanvas_->setObjectName("panelSourceCanvas");sourceLayout->addWidget(sourceCanvas_,1);
    auto* unitRow=new QHBoxLayout;sourceLayout->addLayout(unitRow);
    unitRow->addWidget(new QLabel("原图坐标单位"));
    auto* sourceUnits=new QComboBox;sourceUnits->setObjectName("panelSourceUnits");
    sourceUnits->addItem(source.units==0?"按原文件（未声明，暂按 mm）":QString("按原文件（%1）").arg(source.unitName()),source.units);
    for(int code:{4,1,9,2,5,6,13}){
        Document unitName;unitName.units=code;
        sourceUnits->addItem(QString("按 %1 解释").arg(unitName.unitName()),code);
    }
    sourceUnits->setToolTip("修正 DXF 的单位标记与坐标不一致。例如坐标以英寸记录却标为 mm 时，选 inch；1 inch = 25.4 mm。只影响当前拼版副本，不缩放或覆盖原图。");
    unitRow->addWidget(sourceUnits,1);
    auto* sourceUnitNote=new QLabel("单位不符时可在此校正；SET / Panel 参数始终用 mm。");
    sourceUnitNote->setWordWrap(true);sourceUnitNote->setTextFormat(Qt::PlainText);sourceLayout->addWidget(sourceUnitNote);
    auto* selectionSize=new QLabel;selectionSize->setObjectName("panelSelectionSize");selectionSize->setWordWrap(true);selectionSize->setTextFormat(Qt::PlainText);sourceLayout->addWidget(selectionSize);
    auto* estimate=new QPushButton("只识别框选长宽 / 估算 SET（不算面积）");estimate->setObjectName("panelEstimateSize");sourceLayout->addWidget(estimate);
    auto* detectExistingArrayButton=new QPushButton("识别当前图已有拼版 Array（尺寸 / PCS / 多 Panel 利用率）");detectExistingArrayButton->setObjectName("panelDetectExistingArray");detectExistingArrayButton->setToolTip("针对供应商建议拼版 / 已有阵列图：统计重复 PCS 数量和 Array 外框尺寸，再按 Panel 尺寸表计算可放 Array 数、PCS 数和利用率。");sourceLayout->addWidget(detectExistingArrayButton);
    auto* confirm=new QPushButton("确认选中轮廓（支持分段直线 / 圆弧）");confirm->setObjectName("panelConfirmContour");sourceLayout->addWidget(confirm);connect(confirm,&QPushButton::clicked,this,[this]{confirmContour();});
    auto* splineApprox=check("样条自动参与外轮廓近似（需核对）","panelSplineApprox",true);splineApprox->setToolTip("默认开启：自动把未修改的顶层 DXF SPLINE 从原始记录转成受控误差折线并参与外轮廓闭合，仅用于拼版，不修改原图；生成前必须人工核对。误差取 0.0005 mm 与连接公差的较小值，间距须留余量。关闭后样条不参与识别；若因此只剩内部槽或局部外形，软件会判定外轮廓识别不完整并禁止拼版。块中样条与周期/不夹持样条不支持。");sourceLayout->addWidget(splineApprox);
    auto* cleanup=new QHBoxLayout;sourceLayout->addLayout(cleanup);
    auto* erase=new QPushButton("删除选中内容（仅此副本）");erase->setObjectName("panelDeleteSource");cleanup->addWidget(erase);connect(erase,&QPushButton::clicked,this,[this]{sourceCanvas_->deleteSelection();});
    auto* undo=new QPushButton("撤销清理（Ctrl+Z）");cleanup->addWidget(undo);connect(undo,&QPushButton::clicked,sourceCanvas_,&CadCanvas::undo);
    auto* undoCleanup=new QShortcut(QKeySequence::Undo,sourceWidget);undoCleanup->setContext(Qt::WidgetWithChildrenShortcut);connect(undoCleanup,&QShortcut::activated,sourceCanvas_,&CadCanvas::undo);
    auto* automatic=new QPushButton("识别所选区域 / 当前图轮廓");automatic->setObjectName("panelAutomatic");sourceLayout->addWidget(automatic);connect(automatic,&QPushButton::clicked,this,[this]{automaticPanel();});
    tabs->addTab(sourceWidget,"原图外轮廓选择");
    auto* panelWidget=new QWidget;auto* panelLayout=new QVBoxLayout(panelWidget);
    auto* quickActions=new QHBoxLayout;panelLayout->addLayout(quickActions);
    auto* quickSearch=new QHBoxLayout;panelLayout->addLayout(quickSearch);
    auto* openPanelSizing=new QPushButton("按 Panel 自动定尺寸");openPanelSizing->setObjectName("panelOpenAutoSizing");
    quickSearch->addWidget(openPanelSizing);
    connect(openPanelSizing,&QPushButton::clicked,this,[this]{
        if(auto* sections=findChild<QTabWidget*>("panelParameterTabs"))sections->setCurrentIndex(1);
        startAutoSetFromPanel();
    });
    auto* modeSelect=new QComboBox;modeSelect->setObjectName("panelAutoMode");modeSelect->addItems({"仅两块正反对拼","固定 SET 自动多排（推荐）","手动阵列 / 已有方案"});modeSelect->setCurrentIndex(1);quickActions->addWidget(modeSelect,1);
    auto* pairClearance=number("panelPrimaryGap",2.9);pairClearance->setSuffix(" mm");pairClearance->setToolTip("仅两块正反对拼的净距；固定 SET 使用右侧常显的 PCS 最小净距。");pairClearance->setEnabled(false);auto* pairClearanceLabel=new QLabel("双块净距");quickActions->addWidget(pairClearanceLabel);quickActions->addWidget(pairClearance);pairClearanceLabel->hide();pairClearance->hide();
    auto* targetPieces=new QSpinBox;targetPieces->setObjectName("panelTargetPieces");targetPieces->setRange(0,400);targetPieces->setSpecialValueText("自动");targetPieces->setToolTip("整张 SET 自动 / 正反错位拼版的 PCS 数量上限。0 为自动；例如 18 可限制为 9 对。仍须通过真实轮廓净距校验，不保证一定排满。");quickActions->addWidget(new QLabel("PCS 上限"));quickActions->addWidget(targetPieces);
    connect(targetPieces,&QSpinBox::valueChanged,this,[this]{if(optimizing_&&optimizeCancelled_)optimizeCancelled_->store(true);});
    auto* alternating=new QPushButton("正反错位整张拼版");alternating->setObjectName("panelAlternatingRows");alternating->setToolTip("固定 SET 内搜索相邻 180° 正反交错及纵向错位；数量相同时优先较大纵向错位，形成长条单板咬合图案。先填写 SET 实际尺寸、四边预留和最小净距。搜索有限，不保证与参考图坐标一致。");quickSearch->addWidget(alternating);connect(alternating,&QPushButton::clicked,this,[this]{startAlternatingRows();});
    auto* pairPage=new QWidget;auto* pairLayout=new QVBoxLayout(pairPage);auto* pairHint=new QLabel("选择一块 PCS，设置与另一块的间距，点击“生成正反对拼”；仅使用当前外形，双线和短线只做预览。");pairHint->setWordWrap(true);pairLayout->addWidget(pairHint);
    auto* pairControls=new QHBoxLayout;pairLayout->addLayout(pairControls);pairControls->addWidget(new QLabel("最小净距"));auto* pairGap=number("panelPairGap",2.9);pairGap->setSuffix(" mm");pairControls->addWidget(pairGap);
    auto* pairBuild=new QPushButton("生成正反对拼");pairBuild->setObjectName("panelPairBuild");pairControls->addWidget(pairBuild);auto* pairStatus=new QLabel("尚未生成对拼。");pairStatus->setObjectName("panelPairStatus");pairStatus->setWordWrap(true);pairLayout->addWidget(pairStatus);
    auto* pairCanvas=new PanelCanvas(std::make_shared<Document>());pairCanvas->previewOnly=true;pairCanvas->grid=false;pairCanvas->setObjectName("panelPairCanvas");pairLayout->addWidget(pairCanvas,1);
    auto* pairDisplay=new QHBoxLayout;pairLayout->addLayout(pairDisplay);auto* pairOffset=check("双轮廓（仅预览）","panelPairOffsetEnabled",true);auto* pairMarks=check("短线标记（仅预览）","panelPairMarkerEnabled",true);auto* pairOffsetDistance=number("panelPairOffsetDistance",1,0.001);pairOffsetDistance->setMaximum(10);pairOffsetDistance->setSuffix(" mm");pairDisplay->addWidget(pairOffset);pairDisplay->addWidget(pairMarks);pairDisplay->addWidget(pairOffsetDistance);pairDisplay->addStretch(1);
    struct PairState{QVector<Entity> pcs,inners;};auto pairState=std::make_shared<PairState>();
    auto clearPair=[this,pairCanvas,pairStatus,pairState]{pairState->pcs.clear();pairState->inners.clear();*pairCanvas->document=Document{};pairCanvas->synchronize();pairStatus->setText("单板或净距已变化，请重新生成对拼。");};
    connect(pairGap,&QDoubleSpinBox::valueChanged,this,[clearPair]{clearPair();});
    auto renderPair=[this,pairCanvas,pairOffset,pairMarks,pairOffsetDistance,pairStatus,pairState,pairGap]{
        if(pairState->pcs.size()!=2)return;
        Document doc;doc.units=4;doc.layers.insert("PAIR_PCS",Layer{"PAIR_PCS",QColor("#56d9bd")});doc.layers.insert("PAIR_SLOT",Layer{"PAIR_SLOT",QColor("#8196a6")});doc.layers.insert("PAIR_OFFSET_PREVIEW",Layer{"PAIR_OFFSET_PREVIEW",QColor("#ff9b52")});doc.layers.insert("PAIR_MARKER_PREVIEW",Layer{"PAIR_MARKER_PREVIEW",QColor("#ffce73")});
        for(auto e:pairState->pcs){e.id=0;e.layer="PAIR_PCS";doc.load(e);}for(auto e:pairState->inners){e.id=0;e.layer="PAIR_SLOT";doc.load(e);}
        if(pairOffset->isChecked())try{auto base=contour::previewOuterOffset(pairState->pcs.first(),pairOffsetDistance->value(),tolerance_->value()).first();auto markers=pairMarks->isChecked()?contour::previewOffsetMarkers(pairState->pcs.first(),base,pairOffsetDistance->value(),tolerance_->value()):QVector<Entity>{};
            QVector<QPainterPath> regs;for(const auto& p:pairState->pcs)regs.append(contour::region(p,tolerance_->value()));
            for(int i=0;i<2;++i){auto transform=[&](Entity e){if(i){e.rotate({},180);auto anchor=pairState->pcs.first();anchor.rotate({},180);e.translate(contour::bounds(pairState->pcs[i]).topLeft()-contour::bounds(anchor).topLeft());}e.id=0;e.readOnly=true;return e;};
                auto outline=transform(base);
                auto clipped=contour::clipOffsetByExclusion({outline},contour::dilateRegion(regs[1-i],pairGap->value()),regs,tolerance_->value());
                for(auto c:clipped){c.layer="PAIR_OFFSET_PREVIEW";doc.load(c);}
                for(auto mark:markers){mark=transform(mark);mark.layer="PAIR_MARKER_PREVIEW";doc.load(mark);}}
        }catch(const std::exception& e){pairStatus->setText("双轮廓预览失败："+errorText(e));}
        *pairCanvas->document=std::move(doc);pairCanvas->synchronize();pairCanvas->fitOnNextShow=true;if(pairCanvas->isVisible())pairCanvas->fitDrawing();
    };
    connect(pairOffset,&QCheckBox::toggled,this,[renderPair]{renderPair();});connect(pairMarks,&QCheckBox::toggled,this,[renderPair]{renderPair();});connect(pairOffsetDistance,&QDoubleSpinBox::valueChanged,this,[renderPair]{renderPair();});
    connect(pairBuild,&QPushButton::clicked,this,[this,pairGap,pairCanvas,pairStatus,pairState,renderPair]{
        flushRegenerate();
        if(optimizing_||autoSetBusy_||(material_&&material_->busy())){pairStatus->setText("请等待当前后台任务完成。");return;}int index=contours_->currentIndex();if(index<0||index>=candidates_.size()){pairStatus->setText("请先确认单 PCS 闭合外轮廓。");return;}if(contourIncomplete()){pairStatus->setText(incompleteContourMessage());return;}
        try{auto source=candidates_[index];auto current=options();
            engineering::panel::Options o;o.minimumGap=pairGap->value();o.rails=false;o.automaticBridges=false;o.innerContours=current.innerContours;o.rotation=current.rotation;o.tolerance=current.tolerance;
            engineering::panel::NestSettings s;s.quarterTurn=nestQuarter_->isChecked();s.maxPieces=2;s.maxChecks=20000;s.maxMilliseconds=5000;auto found=engineering::panel::autoPairPanel(source,o,s);if(found.pieces!=2)throw std::runtime_error(found.message.toUtf8().constData());auto generated=engineering::panel::generate(source,found.options,true);
            pairState->pcs=generated.pcs;pairState->inners.clear();for(const auto& group:generated.inners)pairState->inners+=group;pairStatus->setText(QString("已生成 2 PCS、%1 条内部槽；实际最小净距 %2 mm。双轮廓和短线仅预览，不是连接筋或刀路。").arg(pairState->inners.size()).arg(value(generated.minimumGap,4)));renderPair();if(pairCanvas->isVisible())pairCanvas->fitDrawing();
        }catch(const std::exception& e){pairState->pcs.clear();pairState->inners.clear();*pairCanvas->document=Document{};pairCanvas->synchronize();pairStatus->setText("对拼未生成："+errorText(e));}
    });
    connect(sourceCanvas_,&CadCanvas::documentChanged,this,[clearPair]{clearPair();});
    auto* quickNest=new QPushButton("一键密集套排（固定 SET）");quickNest->setObjectName("panelQuickNest");quickNest->hide();
    auto* autoPanel=new QPushButton("自动计算排版（数量优先）");autoPanel->setObjectName("panelAutoSearch");autoPanel->setToolTip("固定 SET 内自动搜索同向互扣、180°交替、错位和补位；不需要输入步距、行列。镜像仅按显式选择启用。");quickSearch->insertWidget(0,autoPanel,1);
    connect(quickNest,&QPushButton::clicked,this,[this]{startNest();});
    connect(autoPanel,&QPushButton::clicked,this,[this]{startAutoPanel();});
    auto* modeHint=new QLabel("只需确认 PCS 外形、SET 宽高和工艺净距 / 工艺边；程序自动计算步距、行列、180°交替及错位，数量优先。排好后可拖动连接筋中段整体移动，拖两端圆点调整端点；无效移动自动撤回。镜像不自动启用。");modeHint->setObjectName("panelAutoHint");modeHint->setWordWrap(true);panelLayout->addWidget(modeHint);
    auto* panelCanvas=new PanelCanvas(std::make_shared<Document>());panelCanvas->previewOnly=true;preview_=panelCanvas;preview_->grid=false;preview_->setObjectName("panelPreviewCanvas");panelLayout->addWidget(preview_,1);
    auto* displayOptions=new QGridLayout;panelLayout->addLayout(displayOptions);displayOptions->setColumnStretch(1,1);
    auto* showOffset=check("双轮廓预览","panelPreviewOffsetEnabled",false);displayOptions->addWidget(showOffset,0,0);
    auto* offsetDistance=number("panelPreviewOffsetDistance",1,0.001);offsetDistance->setMaximum(10);offsetDistance->setSuffix(" mm");offsetDistance->setToolTip("对真实 PCS 外形生成近似外偏置线，仅作视觉参考；可选择输出至独立非刀路图层，不用于加工。");displayOptions->addWidget(offsetDistance,0,1);
    auto* outputOffset=check("输出参考线（非刀路）","panelOutputVisualOffset",false);outputOffset->setToolTip("将上述偏置距离作为可选视觉参考输出到独立图层 PANEL_VISUAL_OFFSET_NOT_FOR_CUT。近似线不是加工刀路，不代替间距、铜层或工艺校验，须人工复核。");displayOptions->addWidget(outputOffset,1,0);
    auto* marker=check("短线标记预览","panelPreviewMarkerEnabled",false);marker->setToolTip("按较长直线段自动生成跨双轮廓短线，仅供视觉参考；不是连接筋或刀路，不检查铜层、内部槽或工艺，不导出。");displayOptions->addWidget(marker,1,1);
    auto* details=new QPushButton("对拼细节");details->setObjectName("panelPairDetail");details->setToolTip("放大当前拼版的前两块并显示双轮廓与短线；仅查看，不改变排版或输出。");displayOptions->addWidget(details,0,2,2,1);
    connect(showOffset,&QCheckBox::toggled,this,[this]{updatePreview();});connect(outputOffset,&QCheckBox::toggled,this,[this]{updatePreview();});connect(marker,&QCheckBox::toggled,this,[this]{updatePreview();});connect(offsetDistance,&QDoubleSpinBox::valueChanged,this,[this]{updatePreview();});
    connect(details,&QPushButton::clicked,this,[this,showOffset,marker,panelCanvas]{if(!result_||result_->pcs.size()<2){status_->setText("至少需要两个有效 PCS，才能查看对拼细节。");return;}showOffset->setChecked(true);marker->setChecked(true);updatePreview();
        auto box=contour::bounds(result_->pcs[0]).united(contour::bounds(result_->pcs[1]));panelCanvas->autoFit=false;preview_->fitRegion(box.adjusted(-3,-3,3,3));});
    auto* maskGrid=new QGridLayout;panelLayout->addLayout(maskGrid);
    auto* maskCaption=new QLabel("屏蔽 / 颜色（仅预览显示，不影响加工输出）");maskCaption->setWordWrap(true);maskGrid->addWidget(maskCaption,0,0,1,3);
    auto addMaskRow=[&](int row,const QString& label,const QString& boxName,const QString& colorName,const QString& color){
        auto* box=check(label,boxName,true);maskGrid->addWidget(box,row,0);
        auto* colorBtn=new QPushButton("颜色");colorBtn->setObjectName(colorName);colorBtn->setProperty("color",QColor(color));
        colorBtn->setStyleSheet(QString("background:%1;").arg(color));colorBtn->setToolTip("点击修改该组在预览中的显示颜色。");
        maskGrid->addWidget(colorBtn,row,1);
        connect(box,&QCheckBox::toggled,this,[this]{updatePreview();});
        connect(colorBtn,&QPushButton::clicked,this,[this,colorBtn]{QColor c=QColorDialog::getColor(colorBtn->property("color").value<QColor>(),this,"选择显示颜色");if(c.isValid()){colorBtn->setProperty("color",c);colorBtn->setStyleSheet(QString("background:%1;").arg(c.name()));updatePreview();}});
    };
    addMaskRow(1,"PCS 外轮廓","panelMaskPcs","panelColorPcs","#56d9bd");
    addMaskRow(2,"工艺边 / 外框","panelMaskRail","panelColorRail","#ffce73");
    addMaskRow(3,"凹槽 / 内部细节","panelMaskSlot","panelColorSlot","#8196a6");
    addMaskRow(4,"连接筋连接区","panelMaskBridge","panelColorBridge","#e59cff");
    auto* manualEdit=new QPushButton("手动添加 / 编辑 PCS·筋·尺寸");manualEdit->setObjectName("panelManualEdit");
    manualEdit->setToolTip("打开高级编辑：独立 PCS 位置（可增删/旋转/拖动）、手动连接筋、辅助孔与 SET 宽高调整。");
    maskGrid->addWidget(manualEdit,1,2,4,1);
    connect(manualEdit,&QPushButton::clicked,this,[this]{if(auto* a=findChild<QCheckBox*>("panelAdvancedOptions"))a->setChecked(true);fixed_->setChecked(true);if(auto* t=findChild<QTabWidget*>("panelTabs"))t->setCurrentIndex(1);status_->setText("已打开手动编辑：在右侧高级页增删 PCS / 连接筋、调整 SET 宽高；预览可拖动 PCS / 筋 / 工艺边 / 尺寸线。");});
    auto* bridgeButtons=new QHBoxLayout;panelLayout->addLayout(bridgeButtons);
    auto* pick=new QPushButton("手动筋：点两端");pick->setToolTip("在实际 PCS / 工艺边内点起点和终点，表格可精确调整。");pick->setCheckable(true);pick->setObjectName("panelPickBridge");bridgeButtons->addWidget(pick);
    auto start=std::make_shared<std::optional<QPointF>>();
    connect(pick,&QPushButton::toggled,this,[this,panelCanvas,start](bool active){start->reset();panelCanvas->point=active?std::function<void(QPointF)>([this,start](QPointF p){
        if(!*start){*start=p;status_->setText("已选起点，请点另一 PCS / 工艺边上的终点。");}
        else {addBridge({**start,p,bridgeWidth_->value()});start->reset();regenerate();}
    }):std::function<void(QPointF)>{};});
    auto* editable=new QPushButton("建议筋 → 手动编辑 / 拖动");editable->setObjectName("panelEditSuggestions");bridgeButtons->addWidget(editable);
    connect(editable,&QPushButton::clicked,this,[this]{editSuggestedBridges();});
    auto* undoBridge=new QPushButton("撤销筋移动");undoBridge->setObjectName("panelUndoBridgeMove");bridgeButtons->addWidget(undoBridge);
    connect(undoBridge,&QPushButton::clicked,this,[this]{if(bridgeUndo_.isEmpty()||optimizing_)return;auto previous=bridgeUndo_.takeLast();refreshing_=true;bridges_->setRowCount(0);for(const auto& b:previous)addBridge(b);autoBridges_->setChecked(false);refreshing_=false;regenerate();});
    panelCanvas->pickBridge=[this,panelCanvas](QPointF screen)->QPair<int,int>{
        if(!result_||optimizing_)return {-1,-1};
        auto list=result_->bridgeDefinitions;
        for(int i=0;i<list.size();++i){auto a=panelCanvas->screenAt(list[i].a),b=panelCanvas->screenAt(list[i].b);int handle=-1;
            double da=geo::length(screen,a),db=geo::length(screen,b),dc=geo::length(screen,(a+b)/2);
            // Choose the closest handle, so short tabs remain draggable by the
            // middle even when the endpoint hit circles overlap at fit-to-view.
            if(dc<=da&&dc<=db&&geo::length(screen,geo::project(screen,a,b))<=7)handle=2;
            else if(da<=8&&da<=db)handle=0;else if(db<=8)handle=1;
            else if(geo::length(screen,geo::project(screen,a,b))<=7)handle=2;
            if(handle>=0){editSuggestedBridges();bridges_->selectRow(i);return {i,handle};}}
        panelCanvas->selectedBridge=-1;panelCanvas->update();return {-1,-1};
    };
    panelCanvas->movedBridge=[this](int i,int handle,QPointF delta){moveBridge(i,handle,delta);};
    panelCanvas->pickRail=[this,panelCanvas](QPointF screen)->int{
        if(!result_||optimizing_||!rails_->isChecked())return -1;
        auto o=options();auto b=result_->panelBounds;double rw=o.railWidth;
        struct E{int side;QPointF a,b;};QVector<E> edges;
        if(o.railLeft)edges.append({0,{rw,b.top()},{rw,b.bottom()}});
        if(o.railRight)edges.append({1,{b.right()-rw,b.top()},{b.right()-rw,b.bottom()}});
        if(o.railBottom)edges.append({2,{b.left(),rw},{b.right(),rw}});
        if(o.railTop)edges.append({3,{b.left(),b.bottom()-rw},{b.right(),b.bottom()-rw}});
        for(const auto& e:edges){auto a=panelCanvas->screenAt(e.a),bb=panelCanvas->screenAt(e.b);
            if(geo::length(screen,geo::project(screen,a,bb))<=6)return e.side;}
        return -1;
    };
    panelCanvas->movedRail=[this](int side,QPointF delta){moveRail(side,delta);};
    panelCanvas->pickDimension=[this,panelCanvas](QPointF screen)->int{
        if(!result_||optimizing_||!dimensions_->isChecked()||result_->pcs.isEmpty())return -1;
        auto b=result_->panelBounds;double h=std::clamp(std::min(b.width(),b.height())/30,1.2,3.0);
        double po=dimOffsets_.pcs>0?dimOffsets_.pcs:h*3;
        double ao=dimOffsets_.array>0?dimOffsets_.array:h*6;
        double so=dimOffsets_.set>0?dimOffsets_.set:h*10;
        auto pcs=contour::bounds(result_->pcs.first());auto ar=result_->arrayBounds;
        struct Seg{int code;QPointF a,b;};QVector<Seg> segs;
        segs.append({0,{pcs.left(),pcs.top()-po},{pcs.right(),pcs.top()-po}});
        segs.append({1,{pcs.left()-po,pcs.top()},{pcs.left()-po,pcs.bottom()}});
        segs.append({2,{ar.left(),ar.top()-ao},{ar.right(),ar.top()-ao}});
        segs.append({3,{ar.right()+ao,ar.top()},{ar.right()+ao,ar.bottom()}});
        segs.append({4,{b.left(),b.top()-so},{b.right(),b.top()-so}});
        segs.append({5,{b.right()+so,b.top()},{b.right()+so,b.bottom()}});
        for(const auto& s:segs){auto a=panelCanvas->screenAt(s.a),bb=panelCanvas->screenAt(s.b);
            if(geo::length(screen,geo::project(screen,a,bb))<=6)return s.code;}
        return -1;
    };
    panelCanvas->movedDimension=[this](int code,QPointF delta){moveDimension(code,delta);};
    panelCanvas->beforePick=[this]{flushRegenerate();};
    tabs->addTab(panelWidget,"拼版预览 / 连接筋");
    auto* comparePage=new QWidget;auto* compareLayout=new QVBoxLayout(comparePage);
    auto* compareHint=new QLabel("固定 SET 的四种排版独立搜索；材料尺寸、四边预留、SET 间距、良率及订单数量使用“WPNL / 材料方案 / 开料”页当前输入。点击行预览，确认后应用。");compareHint->setWordWrap(true);compareLayout->addWidget(compareHint);
    auto* materialBar=new QHBoxLayout;compareLayout->addLayout(materialBar);auto* materialSummary=new QLabel;materialSummary->setObjectName("panelModeMaterialSummary");materialSummary->setWordWrap(true);materialBar->addWidget(materialSummary,1);
    auto* materialSettings=new QPushButton("设置材料尺寸 / 出货");materialSettings->setObjectName("panelModeMaterialSettings");materialSettings->setToolTip("切换到 WPNL 材料页，修改尺寸、边距、间距、订单、已有张数及良率后回到 SET 页重新搜索。");materialBar->addWidget(materialSettings);connect(materialSettings,&QPushButton::clicked,this,[this]{modes_->setCurrentIndex(1);});
    modeResults_=new QTableWidget(0,13);modeResults_->setObjectName("panelModeResults");modeResults_->setHorizontalHeaderLabels({"排版方式","SET 尺寸 mm","PCS/SET","最小净距 mm","辅助PCS占SET%","SET/WPNL","拼版利用率SET占WPNL%","辅助PCS占WPNL%","毛PCS/WPNL","已有材料预计出货","订单所需WPNL","订单预计出货","状态 / 失败原因"});
    modeResults_->setSelectionBehavior(QAbstractItemView::SelectRows);modeResults_->setSelectionMode(QAbstractItemView::SingleSelection);modeResults_->setEditTriggers(QAbstractItemView::NoEditTriggers);modeResults_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);compareLayout->addWidget(modeResults_);
    modeResults_->setToolTip("拼版利用率 = SET 面积×SET 数÷WPNL 名义面积（headline）；PCS占SET/PCS占WPNL 为辅助占料率，按单板外轮廓包围面积计算，不扣内部孔槽。WPNL 是工作板，不是原材料大料。出货按材料页良率和出货规则估算。");
    modeResults_->horizontalHeaderItem(4)->setToolTip("PCS 外轮廓面积 × PCS/SET ÷ SET 外框面积，不扣内部孔槽。");
    modeResults_->horizontalHeaderItem(6)->setToolTip("SET 数量 × SET 外框面积 ÷ WPNL 整张面积。");
    modeResults_->horizontalHeaderItem(7)->setToolTip("PCS 外轮廓面积 × PCS/WPNL ÷ WPNL 整张面积，不扣内部孔槽。");
    modeResults_->horizontalHeaderItem(9)->setToolTip("按材料页已有 WPNL 张数、预计良率和出货规则估算。");
    auto* modePreview=new PanelCanvas(std::make_shared<Document>());modePreview->previewOnly=true;modePreview->grid=false;modePreview->setObjectName("panelModePreview");compareLayout->addWidget(modePreview,1);
    auto* compareActions=new QHBoxLayout;compareLayout->addLayout(compareActions);applyMode_=new QPushButton("应用选中方案到 SET");applyMode_->setObjectName("panelApplyMode");applyMode_->setEnabled(false);compareActions->addWidget(applyMode_);
    compareActions->addWidget(new QLabel("预览为 SET 图；应用后可继续在材料页查看 WPNL 与出货明细。"));
    tabs->addTab(comparePage,"排版方案比较");
    tabs->addTab(pairPage,"单板对拼预览");
    auto* multiPage=new QWidget;auto* multiLayout=new QVBoxLayout(multiPage);
    auto* multiHint=new QLabel("单 PCS 一键自动拼版：对每个有效材料尺寸做真实轮廓异形嵌套（含工艺边 / 连接筋），按总 PCS 产出排序并自动应用最优方案；点击其他行可比较并应用。随后可在“拼版预览”拖动 PCS / 连接筋调整，输出拼版图与尺寸。");multiHint->setWordWrap(true);multiLayout->addWidget(multiHint);
    auto* multiBar=new QHBoxLayout;auto* multiRun=new QPushButton("多材料自动拼版（总 PCS 优先）");multiRun->setObjectName("panelMultiRun");auto* multiCancel=new QPushButton("取消");multiCancel->setObjectName("panelMultiCancel");multiCancel->setEnabled(false);multiBar->addWidget(multiRun,1);multiBar->addWidget(multiCancel);multiLayout->addLayout(multiBar);
    auto* multiRegular=check("规则阵列（行列整齐 + 工艺边 / 连接筋，同参考图形态）","panelMultiRegular",true);
    multiRegular->setToolTip("勾选：按整齐行列排布（不异形互扣），Array 尺寸 = 行×列步距 + 四边预留，接近供应商规则拼版。取消：允许异形互扣 / 交错以追求更多 PCS。");
    multiLayout->addWidget(multiRegular);
    multiResults_=new QTableWidget(0,8);multiResults_->setObjectName("panelMultiResults");multiResults_->setHorizontalHeaderLabels({"材料 mm","SET(Array) mm","PCS/SET","SET 数","总 PCS","利用率","镜像","状态 / 说明"});multiResults_->setSelectionBehavior(QAbstractItemView::SelectRows);multiResults_->setSelectionMode(QAbstractItemView::SingleSelection);multiResults_->setEditTriggers(QAbstractItemView::NoEditTriggers);multiResults_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);multiLayout->addWidget(multiResults_);
    auto* multiCanvas=new PanelCanvas(std::make_shared<Document>());multiCanvas->previewOnly=true;multiCanvas->grid=false;multiCanvas->setObjectName("panelMultiPreview");multiPreview_=multiCanvas;multiLayout->addWidget(multiPreview_,1);
    auto* multiActions=new QHBoxLayout;multiApply_=new QPushButton("应用选中材料方案到拼版");multiApply_->setObjectName("panelMultiApply");multiApply_->setEnabled(false);multiActions->addWidget(multiApply_);multiStatus_=new QLabel;multiStatus_->setObjectName("panelMultiStatus");multiStatus_->setWordWrap(true);multiStatus_->setTextFormat(Qt::PlainText);multiActions->addWidget(multiStatus_,1);multiLayout->addLayout(multiActions);
    tabs->addTab(multiPage,"多材料自动拼版");
    connect(multiRun,&QPushButton::clicked,this,[this]{startMultiMaterialAuto();});
    connect(multiCancel,&QPushButton::clicked,this,[this]{if(multiCancelled_)multiCancelled_->store(true);multiStatus_->setText("正在取消多材料拼版…");});
    connect(multiResults_,&QTableWidget::itemSelectionChanged,this,[this]{int row=multiResults_->currentRow();showMultiPreview(row);multiApply_->setEnabled(!multiBusy_&&row>=0&&row<multiData_.size()&&multiData_[row].totalPcs>0);});
    connect(multiApply_,&QPushButton::clicked,this,[this]{applyMultiMaterial(multiResults_->currentRow());});
    // Auto-populate the comparison tab so it is never empty when opened.
    connect(tabs_,&QTabWidget::currentChanged,this,[this](int idx){
        if(idx==2&&modeResults_&&modeResults_->rowCount()==0&&!optimizing_&&!autoSetBusy_&&contours_->currentIndex()>=0)
            startModeComparison();
    });
    connect(&multiWatcher_,&QFutureWatcher<engineering::panel::MultiPanelSetResult>::finished,this,[this]{
        auto r=multiWatcher_.result();multiBusy_=false;
        if(auto* b=findChild<QPushButton*>("panelMultiRun"))b->setEnabled(true);
        if(auto* c=findChild<QPushButton*>("panelMultiCancel"))c->setEnabled(false);
        if(r.cancelled||(multiCancelled_&&multiCancelled_->load())){multiStatus_->setText("多材料自动拼版已取消，未应用结果。");return;}
        multiData_=r.results;
        {QSignalBlocker block(multiResults_);multiResults_->setRowCount(0);
        for(const auto& a:multiData_){int row=multiResults_->rowCount();multiResults_->insertRow(row);
            QStringList cells{QString("%1 × %2").arg(value(a.panel.width(),2),value(a.panel.height(),2)),
                a.totalPcs?QString("%1 × %2").arg(value(a.setSize.width(),2),value(a.setSize.height(),2)):QString("放不下"),
                QString::number(a.pcsPerSet),QString::number(a.setsPerPanel),QString::number(a.totalPcs),
                percentage(a.setUtilization),a.mirrored?"是":"否",a.message};
            for(int c=0;c<cells.size();++c){auto* item=new QTableWidgetItem(cells[c]);item->setToolTip(a.message);multiResults_->setItem(row,c,item);}}}
        if(multiData_.isEmpty()||multiData_.first().totalPcs<=0){multiStatus_->setText(r.message);multiApply_->setEnabled(false);return;}
        multiResults_->selectRow(0);showMultiPreview(0);
        multiStatus_->setText(r.message);
        // Auto-apply the best material so the user immediately gets a draggable
        // panel drawing; the comparison list stays available for switching.
        applyMultiMaterial(0);
        autoSavePanel();
    });
    int estimateTab=tabs->addTab(sizeEstimatePage(sourceCanvas_,selectionSize,[this]{return original_.mmPerUnit();}),"框选长宽 / SET 估算");
    connect(estimate,&QPushButton::clicked,this,[this,estimateTab]{findChild<QPushButton*>("panelEstimateMeasure")->click();tabs_->setCurrentIndex(estimateTab);});
    connect(detectExistingArrayButton,&QPushButton::clicked,this,[this,estimateTab]{findChild<QPushButton*>("panelEstimateDetectArray")->click();tabs_->setCurrentIndex(estimateTab);});
    connect(modeResults_,&QTableWidget::itemSelectionChanged,this,[this]{previewModeCandidate();});
    connect(applyMode_,&QPushButton::clicked,this,[this]{applyModeCandidate();});
    auto addDiagram=[tabs](const QString& title,const QString& name,CadCanvas*& canvas,QLabel*& summary){
        auto* page=new QWidget;
        auto* layout=new QVBoxLayout(page);
        summary=new QLabel;summary->setObjectName(name+"Summary");summary->setWordWrap(true);
        summary->setTextFormat(Qt::PlainText);summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(summary);
        auto* view=new PanelCanvas(std::make_shared<Document>());
        view->previewOnly=true;view->grid=false;view->setObjectName(name);
        canvas=view;layout->addWidget(view,1);
        tabs->addTab(page,title);
    };
    addDiagram("Array 示意图","panelArrayDiagram",arrayDiagram_,arrayDiagramSummary_);
    addDiagram("Panel 排布图","panelLayoutDiagram",panelDiagram_,panelDiagramSummary_);
    connect(tabs,&QTabWidget::currentChanged,this,[this]{updateLayoutDiagram();});
    connect(sourceUnits,&QComboBox::currentIndexChanged,this,[this,sourceUnits,sourceUnitNote]{
        original_.units=sourceUnits->currentData().toInt();
        sourceUnitNote->setText(QString("当前按 %1 解释，1 原图坐标单位 = %2 mm；SET / Panel 参数始终用 mm。")
                                    .arg(original_.unitName(),value(original_.mmPerUnit(),6)));
        findChild<QPushButton*>("panelEstimateMeasure")->click();
        automaticPanel();
        // Recognition changes tabs on success; keep the source controls visible
        // so the user can confirm the corrected physical size before searching.
        tabs_->setCurrentIndex(0);
    });
    auto* scroll=new QScrollArea;scroll->setObjectName("panelParameterScroll");scroll->setWidgetResizable(true);scroll->setMinimumWidth(300);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);splitter->addWidget(scroll);
    auto* parameters=new QWidget;scroll->setWidget(parameters);auto* form=new QFormLayout(parameters);form->setRowWrapPolicy(QFormLayout::WrapLongRows);form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto* simpleHint=new QLabel("① 确认完整单板外形\n② 输入固定 SET 宽高与工艺要求\n③ 自动多排，无需计算步距 / 行列");simpleHint->setObjectName("panelSimpleHint");simpleHint->setWordWrap(true);form->addRow(simpleHint);
    contours_=new QComboBox;contours_->setObjectName("panelContourCandidates");form->addRow("外轮廓候选（自动识别，需核对）",contours_);
    innerSlots_=check("同选区内部闭合槽 / 窗口随 PCS 重复","panelInnerSlots",true);
    innerSlots_->setToolTip("把候选列表中完全位于所选外轮廓内的小闭合轮廓（例如 BG_OUTLINE 的内部槽）作为同一 PCS 的组成部分，随每个 PCS 位置重复，并在融合图中扣除。重叠与净距仍只按外轮廓计算。");
    form->addRow(innerSlots_);
    connect(innerSlots_,&QCheckBox::toggled,this,[this]{regenerate();});
    stitch_=number("panelStitchGap",0);stitch_->setMaximum(5);stitch_->setSuffix(" mm");
    stitch_->setToolTip("缝合断口：把外形线上小于该长度的开口用直线补上，用于原图缺一段线（例如 S-860-000905 左端缺 3.000 mm）。默认 0 表示关闭；关闭时若候选外形明显小于选区，软件会拒绝拼版而不是静默使用不完整轮廓。每条缝合线都会在状态行列出坐标与长度，生成前必须人工确认。超过该长度的开口视为真实凹口，不会被关闭。");
    form->addRow("缝合断口长度",stitch_);
    connect(stitch_,&QDoubleSpinBox::valueChanged,this,[this]{if(optimizing_&&optimizeCancelled_)optimizeCancelled_->store(true);confirmContour();});
    mirrorX_=check("PCS 左右镜像","panelMirrorX");mirrorX_->setToolTip("按确认外轮廓的左右镜像排布。镜像会反转制造方向（线路 / 覆盖层 / 补强面），仅在目标拼版本身就是镜像排布时启用，并需工程确认。");
    mirrorY_=check("PCS 上下镜像","panelMirrorY");mirrorY_->setToolTip("按确认外轮廓的上下镜像排布；同样会反转制造方向，需工程确认。两者同时开启等价于旋转 180°。");
    form->addRow(mirrorX_);form->addRow(mirrorY_);
    artwork_=check("阵列原图全部图形（参考层，非加工）","panelArrayArtwork");
    artwork_->setToolTip("把选区内除已确认外轮廓与内部槽之外的全部图元（线路、焊盘、连接器、补强填充线等）随每个 PCS 位置重复，输出到 PANEL_ARTWORK 只读参考层。用于复刻供应商整图阵列效果；不参与材料、净距与融合计算，也不能当作 Gerber / 加工数据。");
    form->addRow(artwork_);
    layoutMode_=new QComboBox;layoutMode_->setObjectName("panelLayoutMode");layoutMode_->addItems({"规则阵列","独立异形排布"});form->addRow("排布模式",layoutMode_);
    rotation_=new QComboBox;rotation_->setObjectName("panelRotation");rotation_->addItems({"0°（原图方向）","90°","180°","270°"});form->addRow("整体旋转",rotation_);
    rows_=new QSpinBox;rows_->setObjectName("panelRows");rows_->setRange(1,400);rows_->setValue(2);columns_=new QSpinBox;columns_->setObjectName("panelColumns");columns_->setRange(1,400);columns_->setValue(2);
    form->addRow("行数",rows_);form->addRow("列数",columns_);
    fixed_=check("固定 SET / 大板尺寸","panelFixed",true);fit_=check("自动计算数量（非最优排料）","panelFitCount");form->addRow(fixed_);form->addRow(fit_);
    width_=number("panelWidth",200);height_=number("panelHeight",150);form->addRow("SET 宽 X (mm)",width_);form->addRow("SET 高 Y (mm)",height_);
    // Panel-driven auto SET (Array): rigid / flex board preset buttons fill the
    // fixed Panel size (still manually editable); the SET size is derived from
    // the PCS outline + Panel by a background two-layer search, not 200x150.
    auto* panelW=number("panelSetPanelW",21.4*25.4);auto* panelH=number("panelSetPanelH",24.4*25.4);
    panelSetW_=panelW;panelSetH_=panelH;
    auto* panelMargin=number("panelSetPanelMargin",10);auto* panelGap=number("panelSetPanelGap",2);
    panelSetMargin_=panelMargin;panelSetGap_=panelGap;
    auto* panelGift=number("panelSetGift",0);
    panelGift->setToolTip("材料厂商赠送边（每轴 mm）。预设尺寸为有效工作尺寸（已扣 0.4″ 赠送边），默认 0。若输入含赠送边的名义尺寸（如 24.42 in），可填 10.668，排布与利用率按有效尺寸 = 名义 − 赠送边计算。");
    panelSetGift_=panelGift;
    // Board presets are drop-down selections (框选); a custom size pair on the
    // right of each row edits the same Panel width/height shown below.
    auto* rigidCombo=new QComboBox;rigidCombo->setObjectName("panelSetRigidCombo");
    auto* flexCombo=new QComboBox;flexCombo->setObjectName("panelSetFlexCombo");
    auto* rigidW=number("panelSetRigidW",panelW->value());auto* rigidH=number("panelSetRigidH",panelH->value());
    auto* flexW=number("panelSetFlexW",panelW->value());auto* flexH=number("panelSetFlexH",panelH->value());
    for(auto* b:{rigidW,rigidH,flexW,flexH}){b->setDecimals(2);b->setToolTip("自定义 Panel 尺寸（mm），与下方 Panel 长宽同步；修改即视为自定义。");}
    auto addPresetItem=[&](QComboBox* combo,const QString& text,double w,double h,double gift){combo->addItem(text,QVariantList{w,h,gift});};
    for(const auto& example:wpnlExamples())addPresetItem(rigidCombo,QString("%1×%2″(有效)").arg(value(example.widthInch,2),value(example.heightInch,2)),example.widthInch*25.4,example.heightInch*25.4,0);
    for(auto size:{QSizeF(250,350),QSizeF(300,400),QSizeF(350,450),QSizeF(400,500),QSizeF(450,600),QSizeF(500,600),QSizeF(200,300),QSizeF(250,400)})addPresetItem(flexCombo,QString("%1×%2 mm").arg(value(size.width(),0),value(size.height(),0)),size.width(),size.height(),0);
    // Supplemental presets persist per group; nominal size + gift are stored.
    auto loadExtra=[&](const QString& key,QComboBox* combo){
        QSettings settings("EngineeringTools","CADWorkbenchNative");
        const QStringList entries=settings.value(key).toStringList();
        for(const auto& entry:entries){
            auto parts=entry.split('|');if(parts.size()!=4)continue;
            bool okW=false;bool okH=false;bool okG=false;
            double w=parts[1].toDouble(&okW);
            double h=parts[2].toDouble(&okH);
            double g=parts[3].toDouble(&okG);
            if(okW&&okH&&okG&&w>0&&h>0)addPresetItem(combo,parts[0],w,h,g);
        }};
    loadExtra("panelSet/rigidExtra",rigidCombo);loadExtra("panelSet/flexExtra",flexCombo);
    addPresetItem(rigidCombo,"自定义",-1,-1,-1);addPresetItem(flexCombo,"自定义",-1,-1,-1);
    int flexCustom=flexCombo->count()-1;
    auto syncCustom=[panelW,panelH,rigidW,rigidH,flexW,flexH]{
        QSignalBlocker b1(rigidW),b2(rigidH),b3(flexW),b4(flexH);
        rigidW->setValue(panelW->value());rigidH->setValue(panelH->value());
        flexW->setValue(panelW->value());flexH->setValue(panelH->value());};
    auto markCustom=[rigidCombo,flexCombo]{
        QSignalBlocker b1(rigidCombo),b2(flexCombo);
        rigidCombo->setCurrentIndex(rigidCombo->count()-1);flexCombo->setCurrentIndex(flexCombo->count()-1);};
    auto applyCombo=[panelW,panelH,panelGift,syncCustom,this](QComboBox* combo){
        auto v=combo->currentData().toList();if(v.size()!=3)return;
        double w=v[0].toDouble(),h=v[1].toDouble(),g=v[2].toDouble();
        if(w>0&&h>0){QSignalBlocker bw(panelW),bh(panelH),bg(panelGift);panelW->setValue(w);panelH->setValue(h);panelGift->setValue(g);syncCustom();scheduleRegenerate();updatePanelUtilization();}};
    connect(rigidCombo,&QComboBox::currentIndexChanged,this,[applyCombo,rigidCombo]{applyCombo(rigidCombo);});
    connect(flexCombo,&QComboBox::currentIndexChanged,this,[applyCombo,flexCombo]{applyCombo(flexCombo);});
    for(auto* b:{rigidW,flexW})connect(b,&QDoubleSpinBox::valueChanged,this,[panelW](double v){panelW->setValue(v);});
    for(auto* b:{rigidH,flexH})connect(b,&QDoubleSpinBox::valueChanged,this,[panelH](double v){panelH->setValue(v);});
    {QSignalBlocker b1(rigidCombo),b2(flexCombo);rigidCombo->setCurrentIndex(3);flexCombo->setCurrentIndex(flexCustom);}
    syncCustom();
    auto* rigidRow=new QGridLayout;rigidRow->setContentsMargins(0,0,0,0);rigidRow->addWidget(rigidCombo,0,0,1,2);rigidRow->addWidget(new QLabel("宽 X (mm)"),1,0);rigidRow->addWidget(new QLabel("高 Y (mm)"),1,1);rigidRow->addWidget(rigidW,2,0);rigidRow->addWidget(rigidH,2,1);
    auto* flexRow=new QGridLayout;flexRow->setContentsMargins(0,0,0,0);flexRow->addWidget(flexCombo,0,0,1,2);flexRow->addWidget(new QLabel("宽 X (mm)"),1,0);flexRow->addWidget(new QLabel("高 Y (mm)"),1,1);flexRow->addWidget(flexW,2,0);flexRow->addWidget(flexH,2,1);
    auto* rigidWidget=new QWidget;rigidWidget->setObjectName("panelSetPresetsRigid");rigidWidget->setLayout(rigidRow);form->addRow("硬板 Panel",rigidWidget);
    auto* flexWidget=new QWidget;flexWidget->setObjectName("panelSetPresetsFlex");flexWidget->setLayout(flexRow);form->addRow("软板 Panel",flexWidget);
    auto* savePresetRow=new QHBoxLayout;
    auto* saveRigid=new QPushButton("当前存为硬板预设");saveRigid->setObjectName("panelSetSaveRigid");
    auto* saveFlex=new QPushButton("当前存为软板预设");saveFlex->setObjectName("panelSetSaveFlex");
    savePresetRow->addWidget(saveRigid);savePresetRow->addWidget(saveFlex);
    auto* savePresetWidget=new QWidget;savePresetWidget->setObjectName("panelSetSaveRow");savePresetWidget->setLayout(savePresetRow);form->addRow(savePresetWidget);
    auto saveExtra=[this,panelW,panelH,panelGift](const QString& key,QComboBox* combo){
        QSettings settings("EngineeringTools","CADWorkbenchNative");
        QString name=QString("%1×%2").arg(value(panelW->value(),2),value(panelH->value(),2));
        QString entry=name+"|"+QString::number(panelW->value(),'f',3)+"|"+QString::number(panelH->value(),'f',3)+"|"+QString::number(panelGift->value(),'f',3);
        QStringList list=settings.value(key).toStringList();list.append(entry);settings.setValue(key,list);
        combo->insertItem(combo->count()-1,name,QVariantList{panelW->value(),panelH->value(),panelGift->value()});
        combo->setCurrentIndex(combo->count()-2);
        status_->setText("已补充预设："+name+"（含赠送边 "+value(panelGift->value(),3)+" mm/轴）。");
    };
    connect(saveRigid,&QPushButton::clicked,this,[saveExtra,rigidCombo]{saveExtra("panelSet/rigidExtra",rigidCombo);});
    connect(saveFlex,&QPushButton::clicked,this,[saveExtra,flexCombo]{saveExtra("panelSet/flexExtra",flexCombo);});
    form->addRow("Panel 宽 X (mm)",panelW);form->addRow("Panel 高 Y (mm)",panelH);
    form->addRow("Panel 四边预留 (mm)",panelMargin);form->addRow("Panel 内 SET 间距 (mm)",panelGap);
    auto* panelRib=number("panelSetRibWidth",2);
    panelRib->setToolTip("连接筋 / 通道宽（mm）：自动多排按 原始 PCS 尺寸 + 连接筋宽 计算 SET 长宽，并保证相邻 PCS 净距不小于该值，避免 PCS 紧贴。0 = 仅按最小净距。");
    form->addRow("连接筋 / 通道宽 (mm)",panelRib);
    form->addRow("厂商赠送边 (mm/轴)",panelGift);
    auto* allowMirror=check("搜索允许镜像互扣（制造方向反转，须工程确认）","panelSetAllowMirror",true);form->addRow(allowMirror);
    connect(allowMirror,&QCheckBox::toggled,this,[this]{scheduleRegenerate();});
    auto* compareCurrent=check("同时比较当前 SET 宽高（参考规格）","panelSetCompareCurrent");
    compareCurrent->setToolTip("例如在 SET 参数填写 120 × 150 mm，再勾选此项。以该尺寸重新排布真实 PCS，报告其数量和利用率，并与自动尺寸竞争。");
    form->addRow(compareCurrent);
    connect(compareCurrent,&QCheckBox::toggled,this,[this]{scheduleRegenerate();});
    auto* autoSetRow=new QHBoxLayout;
    auto* autoSet=new QPushButton("按 Panel 自动计算 SET 尺寸");autoSet->setObjectName("panelSetAutoFromPanel");
    autoSet->setToolTip("SET 即 Array。包络候选 + 真实轮廓搜索（含镜像互扣）：在固定 Panel 内使 可放 SET 数 × 每 SET PCS 数 最多；SET 收缩到已验证阵列包络，结果写入 SET 宽高 / 行列 / 位置并重新校验。后台执行，可取消。");
    autoSetCancel_=new QPushButton("取消计算");autoSetCancel_->setObjectName("panelSetAutoCancel");autoSetCancel_->setEnabled(false);
    autoSetRow->addWidget(autoSet,1);autoSetRow->addWidget(autoSetCancel_);
    auto* autoSetWidget=new QWidget;autoSetWidget->setObjectName("panelSetAutoRow");autoSetWidget->setLayout(autoSetRow);form->addRow(autoSetWidget);
    panelUtilization_=new QLabel;panelUtilization_->setObjectName("panelSetUtilization");panelUtilization_->setWordWrap(true);panelUtilization_->setTextFormat(Qt::PlainText);form->addRow(panelUtilization_);
    for(auto* box:{panelW,panelH})connect(box,&QDoubleSpinBox::valueChanged,this,[markCustom,syncCustom]{markCustom();syncCustom();});
    for(auto* box:{panelW,panelH,panelMargin,panelGap,panelGift})connect(box,&QDoubleSpinBox::valueChanged,this,[this]{updatePanelUtilization();});
    connect(autoSet,&QPushButton::clicked,this,[this]{startAutoSetFromPanel();});
    connect(autoSetCancel_,&QPushButton::clicked,this,[this]{if(autoSetCancelled_)autoSetCancelled_->store(true);status_->setText("正在取消按 Panel 计算 SET…");});
    connect(&autoSetWatcher_,&QFutureWatcher<engineering::panel::AutoSetResult>::finished,this,[this]{
        engineering::panel::AutoSetResult r;
        try{r=autoSetWatcher_.result();}
        catch(const std::exception& e){
            autoSetBusy_=false;
            if(auto* b=findChild<QPushButton*>("panelSetAutoFromPanel"))b->setEnabled(true);
            autoSetCancel_->setEnabled(false);
            status_->setText("按 Panel 计算 SET 失败："+errorText(e));
            return;
        }
        autoSetBusy_=false;
        if(auto* b=findChild<QPushButton*>("panelSetAutoFromPanel"))b->setEnabled(true);
        autoSetCancel_->setEnabled(false);
        if(r.cancelled||(autoSetCancelled_&&autoSetCancelled_->load())){status_->setText("按 Panel 计算 SET 已取消，未应用结果。");return;}
        if(!r.totalPcs){status_->setText(r.message);return;}
        engineering::fpc::SetSpec set;set.options=r.options;
        applyMaterial(set);
        updatePanelUtilization();
        if(result_){tabs_->setCurrentWidget(panelDiagram_->parentWidget());status_->setText(r.message+"\n已按真实轮廓重新校验。\n"+status_->text());}
        else status_->setText(r.message+"应用后校验未通过："+status_->text());
    });
    auto* autoMargins=check("自动推导四边预留（工艺边宽 + 净距）","panelAutoMargins",true);form->addRow(autoMargins);
    auto* simpleRun=new QPushButton("自动多排：寻找更多 PCS");simpleRun->setObjectName("panelSimpleRun");form->addRow(simpleRun);
    simpleRun->setToolTip("一键多材料自动拼版：对每个有效材料尺寸自动计算一个最优 Array(SET)，按总 PCS 排序给出多个不同 Array 供对比，并自动应用最优；随后可拖动 PCS / 连接筋 / 工艺边 / 尺寸线微调。");
    connect(simpleRun,&QPushButton::clicked,this,[this]{
        // Always act on click: stop any in-flight search first, recognise the
        // outline if needed, and surface failures in a modal box (the status
        // label lives on another tab and is easy to miss).
        cancelOptimizeAndWait();cancelAutoSetAndWait();cancelMultiMaterialAndWait();
        if(material_)material_->cancelAndWait();
        if(contours_->count()==0)automaticPanel();
        if(contours_->currentIndex()<0||contours_->currentIndex()>=candidates_.size()){
            QMessageBox::warning(this,"自动拼版未完成",status_->text().isEmpty()?QString("未识别到闭合外轮廓。请先框选单 PCS 外形后点“确认选中轮廓”，或点“识别所选区域 / 当前图轮廓”。"):status_->text());
            return;
        }
        startReferenceAuto();
        if(!multiBusy_&&!optimizing_&&!result_)
            QMessageBox::warning(this,"自动拼版未完成",status_->text());
    });
    strategy_=new QComboBox;strategy_->setObjectName("panelStrategy");strategy_->addItems({"正排／规则阵列","倒扣对拼／交错排版","配对组合＋单块补位","多方向异形套排","自动比较全部方案","自动多排（无需步距，推荐）"});strategy_->setCurrentIndex(5);form->addRow("排版方式",strategy_);
    runModes_=new QPushButton("计算排版方案并比较利用率 / 出货");runModes_->setObjectName("panelRunModes");runModes_->setToolTip("使用步距时：单独保留当前行列方案，规则阵列按指定 X/Y 步距自动计算数量（不是将步距当净距）。其他算法搜索新排法。每项显示校验 / WPNL 失败原因；应用后保留镜像与工艺边所在边。");form->addRow(runModes_);connect(runModes_,&QPushButton::clicked,this,[this]{startModeComparison();});
    connect(strategy_,&QComboBox::currentIndexChanged,this,[this]{invalidateModeComparison();});
    optimize_=new QPushButton("自动优化 SET 排布（优先数量）");optimize_->setObjectName("panelOptimize");optimize_->setToolTip("与自动多排使用同一搜索引擎：自动推导步距、交替与错位；镜像仅按显式选择。有限搜索，不保证全局最优。");form->addRow(optimize_);
    cancelOptimize_=new QPushButton("取消 SET 优化");cancelOptimize_->setObjectName("panelOptimizeCancel");cancelOptimize_->setEnabled(false);form->addRow(cancelOptimize_);
    nestQuarter_=check("套排允许 90° / 270°","panelNestQuarter",true);nestFill_=check("用单块 PCS 填补剩余空间","panelNestFill",true);form->addRow(nestQuarter_);form->addRow(nestFill_);
    nest_=new QPushButton("异形配对嵌套 + 单块补位");nest_->setObjectName("panelNest");nest_->setToolTip("固定 SET 内搜索反向 180° 配对和组合间交错密排，再用单块填补余量；以真实轮廓校验净距，每块位置独立。不镜像。默认 200000 次几何检查 / 20 秒预算，达到预算会提示未穷举。");form->addRow(nest_);connect(nest_,&QPushButton::clicked,this,[this]{startNest();});
    placements_=new QTableWidget(0,4);placements_->setObjectName("panelPcsPlacements");placements_->setHorizontalHeaderLabels({"X mm","Y mm","角度°","组合"});placements_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);placements_->setMaximumHeight(190);placements_->setToolTip("每块 PCS 旋转后外接范围左下/model 原点位置。组合 0=单块补位，正数=配对；仅允许 0/90/180/270°。编辑后重新校验真实轮廓。");form->addRow("独立 PCS 位置",placements_);
    auto* placementButtons=new QHBoxLayout;auto* removePcs=new QPushButton("删除选中 PCS");removePcs->setObjectName("panelRemovePcs");placementButtons->addWidget(removePcs);auto* addPcs=new QPushButton("增加单块");addPcs->setObjectName("panelAddPcs");placementButtons->addWidget(addPcs);form->addRow(placementButtons);
    auto* rotatePcs=new QPushButton("选中 PCS 转 90°");rotatePcs->setObjectName("panelRotatePcs");placementButtons->addWidget(rotatePcs);connect(rotatePcs,&QPushButton::clicked,this,[this]{int row=placements_->currentRow();if(row>=0){auto* angle=placements_->item(row,2);angle->setText(QString::number((angle->text().toInt()+90)%360));}});
    panelCanvas->pickPlacement=[this](QPointF p){if(!result_||layoutMode_->currentIndex()!=1||optimizing_)return -1;for(int i=result_->pcs.size()-1;i>=0;--i)if(result_->regions[i].contains(p)){placements_->selectRow(i);return i;}return -1;};
    panelCanvas->movedPlacement=[this](int index,QPointF delta){if(index<0||index>=placements_->rowCount()||optimizing_)return;QString x=placements_->item(index,0)->text(),y=placements_->item(index,1)->text();refreshing_=true;placements_->item(index,0)->setText(value(x.toDouble()+delta.x(),6));placements_->item(index,1)->setText(value(y.toDouble()+delta.y(),6));refreshing_=false;regenerate();if(!result_){auto message=status_->text();refreshing_=true;placements_->item(index,0)->setText(x);placements_->item(index,1)->setText(y);refreshing_=false;regenerate();status_->setText("移动已撤销："+message);}};
    connect(removePcs,&QPushButton::clicked,this,[this]{int row=placements_->currentRow();if(row>=0){refreshing_=true;placements_->removeRow(row);refreshing_=false;regenerate();}});
    connect(addPcs,&QPushButton::clicked,this,[this]{if(placements_->rowCount()>=400)return;refreshing_=true;int row=placements_->rowCount();placements_->insertRow(row);QStringList values{value(left_->value(),6),value(bottom_->value(),6),"0","0"};for(int c=0;c<4;++c)placements_->setItem(row,c,new QTableWidgetItem(values[c]));layoutMode_->setCurrentIndex(1);fixed_->setChecked(true);refreshing_=false;regenerate();});
    connect(optimize_,&QPushButton::clicked,this,[this]{startOptimize();});connect(cancelOptimize_,&QPushButton::clicked,this,[this]{if(optimizeCancelled_)optimizeCancelled_->store(true);status_->setText("正在取消 SET 优化…");});
    connect(&optimizeWatcher_,&QFutureWatcher<engineering::panel::OptimizeResult>::finished,this,[this]{
        auto found=optimizeWatcher_.result();bool present=autoPairPresentation_,pair=pairSearch_;autoPairPresentation_=false;pairSearch_=false;optimizing_=false;optimize_->setEnabled(true);nest_->setEnabled(true);runModes_->setEnabled(true);cancelOptimize_->setEnabled(false);
        if(found.cancelled||(optimizeCancelled_&&optimizeCancelled_->load())){status_->setText("SET 优化已取消或输入已变化，未应用结果。");return;}
        runModes_->setEnabled(true);
        if(!found.pieces){status_->setText(found.message+"\n未应用新结果；原预览不是交错结果。");return;}
        engineering::fpc::SetSpec set;set.options=found.options;applyMaterial(set);tabs_->setCurrentIndex(1);
        if(!result_){status_->setText("自动排版结果未能应用："+status_->text());return;}
        pairResultReady_=pair;
        if(present){auto* display=findChild<QCheckBox*>("panelPreviewOffsetEnabled");auto* marker=findChild<QCheckBox*>("panelPreviewMarkerEnabled");display->setChecked(true);marker->setChecked(true);updatePreview();}
        status_->setText(found.message+"\n"+status_->text());
    });
    connect(&modeWatcher_,&QFutureWatcher<engineering::panel::ModeComparison>::finished,this,[this]{
        auto job=modeWatcher_.result();optimizing_=false;optimize_->setEnabled(true);nest_->setEnabled(true);runModes_->setEnabled(true);cancelOptimize_->setEnabled(false);
        if(job.cancelled||(optimizeCancelled_&&optimizeCancelled_->load())){status_->setText("方案搜索已取消或输入已变化，未应用结果。");return;}
        applyingMode_=true;modeCandidates_=std::move(job.candidates);modeResults_->setRowCount(modeCandidates_.size());
        int first=-1;
        for(int row=0;row<modeCandidates_.size();++row){const auto& c=modeCandidates_[row];
            if(c.valid&&(first<0||c.result.pcs.size()>modeCandidates_[first].result.pcs.size()))first=row;
            QStringList cells{c.name,c.valid?value(c.result.panelBounds.width(),3)+" × "+value(c.result.panelBounds.height(),3):"—",c.valid?QString::number(c.result.pcs.size()):"无可行方案",c.valid?value(c.result.minimumGap,3):"—",c.valid?percentage(c.result.utilization):"—"};
            if(c.material){const auto& x=c.material->metrics;cells<<QString::number(x.setsPerPanel)<<percentage(x.setPanelUtilization)<<percentage(x.pcsPanelUtilization)<<QString::number(x.piecesPerPanel)<<QString::number(x.availableShipment)<<QString::number(x.panelsRequired)<<QString::number(x.expectedShipment);}
            else cells<<"—"<<"—"<<"—"<<"—"<<"—"<<"—"<<"—";
            cells<<(c.valid?(c.material?"SET / WPNL 已计算：":"SET 有效，WPNL 未计算："):"不可应用：")+c.message;
            for(int col=0;col<cells.size();++col){auto* item=new QTableWidgetItem(cells[col]);item->setToolTip(c.message);modeResults_->setItem(row,col,item);}
            if(auto* nameItem=modeResults_->item(row,0))nameItem->setToolTip(c.name+"\n"+engineering::panel::methodNote(c.strategy)+"\n"+c.message);}
        if(first>=0)modeResults_->selectRow(first);
        else if(!modeCandidates_.isEmpty())modeResults_->selectRow(0);
        applyingMode_=false;tabs_->setCurrentIndex(2);previewModeCandidate();
        status_->setText(QString("方案比较完成：%1 项；%2有限搜索，非全局最优。\n%3").arg(modeCandidates_.size())
            .arg(first<0?"没有可应用的 SET 方案，请查看“状态 / 失败原因”列。":"已选中已验证 PCS 数量最多的方案；点击“应用选中方案到 SET”后生成图纸。")
            .arg(status_->text()));
    });
    pitch_=check("使用步距（交错紧排）","panelExplicitPitch");form->addRow(pitch_);
    gapX_=number("panelGapX",2);gapY_=number("panelGapY",2);form->addRow("X 外接框净距 / 步距",gapX_);form->addRow("Y 外接框净距 / 步距",gapY_);
    gapX_->setToolTip("规则阵列：外接框横向净距；自动交错：优先尝试的轮廓净距目标，实际仍受最小净距、SET 和搜索结果限制；步距模式：相邻列基点 ΔX。");gapY_->setToolTip("普通模式：外接矩形纵向净距；步距模式：相邻行基点 ΔY。可用于 180° 交错紧排，但不可重叠。");
    alternate_=check("隔行旋转 180°（非镜像）","panelAlternateRows");form->addRow(alternate_);
    alternateColumns_=check("隔列旋转 180°（非镜像）","panelAlternateColumns");form->addRow(alternateColumns_);
    offset_=number("panelRowOffset",0,-1e6);minimum_=number("panelMinimumGap",2);minimum_->setSuffix(" mm");minimum_->setToolTip("工艺要求的最小 PCS 净距，不是步距。默认 2 mm 保证相邻 PCS 有可见距离、不紧贴；算法据此自动寻找步距与错位。生产数值须确认。");form->addRow("隔行 X 偏移",offset_);form->addRow("PCS 最小净距（工艺要求）",minimum_);
    left_=number("panelLeft",7);right_=number("panelRight",7);bottom_=number("panelBottom",7);top_=number("panelTop",7);
    for(auto* box:{left_,right_,bottom_,top_})box->setToolTip("SET 四边总预留，默认 7.0 mm = 工艺边宽 5.0 + PCS 到工艺边净距 2.0；带工艺边的边必须满足 预留 ≥ 工艺边宽 + 净距。");
    form->addRow("左预留",left_);form->addRow("右预留",right_);form->addRow("下预留",bottom_);form->addRow("上预留",top_);
    rails_=check("整体四边工艺框架","panelRails",true);form->addRow(rails_);
    railWidth_=number("panelRailWidth",5,0.001);railClearance_=number("panelRailClearance",2);railWidth_->setToolTip("工艺边宽度，默认 5.0 mm；四边预留自动推导为工艺边宽 + PCS 到工艺边净距。");form->addRow("工艺边宽",railWidth_);form->addRow("PCS 到工艺边最小净距",railClearance_);
    // Supplier FPC SETs often carry material rails on two opposite sides only,
    // with the PCS edges forming the other two sides, so the four sides must be
    // selectable independently.
    railLeft_=check("左工艺边","panelRailLeft",true);railRight_=check("右工艺边","panelRailRight",true);
    railTop_=check("上工艺边","panelRailTop",true);railBottom_=check("下工艺边","panelRailBottom",true);
    auto* railSides=new QHBoxLayout;for(auto* box:{railLeft_,railRight_,railTop_,railBottom_})railSides->addWidget(box);
    auto* railSideWidget=new QWidget;railSideWidget->setObjectName("panelRailSides");railSideWidget->setLayout(railSides);form->addRow("工艺边所在边",railSideWidget);
    for(auto* box:{railLeft_,railRight_,railTop_,railBottom_})box->setToolTip("取消该边的工艺边后，该边不再要求“预留 ≥ 工艺边宽 + 净距”，工艺边矩形也只生成勾选的边。");
    autoBridges_=check("自动建议筋（需工程确认）","panelAutomaticBridges",true);form->addRow(autoBridges_);
    bridgeWidth_=number("panelBridgeWidth",2,0.001);bridgeWidth_->setToolTip("连接筋宽度，默认 2.0 mm；自动建议筋与手动筋均用此宽度，并校验与孔槽/辅助图形的净距。");form->addRow("新连接筋宽",bridgeWidth_);
    bridgeWaist_=check("连接筋收腰（哑铃 / 鼠咬形，需工程确认）","panelBridgeWaist");
    bridgeWaist_->setToolTip("把连接筋两条长边改为向内凹的圆弧，形成中间细两端的宽的哑铃形筋，接近供应商铣切拼板的连接筋外形。仅改变筋的几何外形，不校核连接强度、铜层禁布或加工可行性；与孔槽 / 辅助图形的净距仍按真实轮廓最小净距检查。");
    form->addRow(bridgeWaist_);
    bridges_=new QTableWidget(0,5);bridges_->setObjectName("panelBridgeTable");bridges_->setHorizontalHeaderLabels({"起X","起Y","终X","终Y","筋宽"});bridges_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);bridges_->setMinimumHeight(130);form->addRow("手动筋（SET 坐标 mm）",bridges_);
    connect(bridges_,&QTableWidget::itemSelectionChanged,this,[this,panelCanvas]{panelCanvas->selectedBridge=bridges_->currentRow();panelCanvas->update();});
    auto* manualButtons=new QHBoxLayout;auto* add=new QPushButton("增加");auto* remove=new QPushButton("删除选中筋");manualButtons->addWidget(add);manualButtons->addWidget(remove);form->addRow(manualButtons);
    connect(add,&QPushButton::clicked,this,[this]{addBridge({{0,0},{1,0},bridgeWidth_->value()});regenerate();});
    connect(remove,&QPushButton::clicked,this,[this]{int row=bridges_->currentRow();if(row>=0){refreshing_=true;bridges_->removeRow(row);refreshing_=false;regenerate();}});
    frameRadius_=number("panelFrameRadius",0);frameRadius_->setMaximum(10);frameRadius_->setToolTip("SET 外框四角圆角半径（0 为直角）。仅在关闭“整体四边工艺框架”时以外框形式显示。");form->addRow("SET 外框圆角 R",frameRadius_);
    aux_=new QTableWidget(0,4);aux_->setObjectName("panelAuxTable");aux_->setHorizontalHeaderLabels({"类型","中心 X","中心 Y","半径 / 边长"});
    aux_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);aux_->setMinimumHeight(130);
    aux_->setToolTip("面板级辅助图形，坐标为 SET mm。定位孔 / 标记孔填半径，白油方块填边长（以该点为中心）。每个图形都会与全部 PCS 外轮廓做真实净距检查，并须彼此保持同一净距。");
    form->addRow("辅助图形（SET 坐标 mm）",aux_);
    auto* auxButtons=new QHBoxLayout;auto* addAux=new QPushButton("增加");addAux->setObjectName("panelAuxAdd");auto* removeAux=new QPushButton("删除选中");removeAux->setObjectName("panelAuxRemove");
    auto* cornerAux=new QPushButton("四角定位孔");cornerAux->setObjectName("panelAuxCorners");cornerAux->setToolTip("按下方半径与边缘内缩，在 SET 四角各加一个定位孔。");
    auxButtons->addWidget(addAux);auxButtons->addWidget(removeAux);auxButtons->addWidget(cornerAux);form->addRow(auxButtons);
    auxRadius_=number("panelAuxToolingRadius",1,0.001);auxInset_=number("panelAuxInset",3);
    form->addRow("四角定位孔半径",auxRadius_);form->addRow("四角定位孔边缘内缩",auxInset_);
    auxAvoid_=check("辅助图形自动就近避让","panelAuxAvoid");auxAvoid_->setToolTip("冲突时不丢弃已验证的 PCS 排布，而是把该辅助图形沿同心圆搜索移到最近的合法位置（半径 0.25–1 mm 步进，最多 20 mm），并在状态行列出移动距离。关闭时净距不足直接报错。移动结果只保证几何净距，不改变孔的功能定义。");
    form->addRow(auxAvoid_);
    connect(addAux,&QPushButton::clicked,this,[this]{addAuxFeature({left_->value(),bottom_->value()},auxRadius_->value(),0);regenerate();});
    connect(removeAux,&QPushButton::clicked,this,[this]{int row=aux_->currentRow();if(row>=0){refreshing_=true;aux_->removeRow(row);refreshing_=false;regenerate();}});
    connect(cornerAux,&QPushButton::clicked,this,[this]{addCornerAuxFeatures();});
    tolerance_=number("panelTolerance",0.001,0.000001);tolerance_->setMaximum(0.1);form->addRow("连接 / 融合弦高公差",tolerance_);
    connect(contours_,&QComboBox::currentIndexChanged,this,[clearPair]{clearPair();});connect(innerSlots_,&QCheckBox::toggled,this,[clearPair]{clearPair();});connect(tolerance_,&QDoubleSpinBox::valueChanged,this,[clearPair]{clearPair();});
    connect(splineApprox,&QCheckBox::toggled,this,[this,clearPair]{clearPair();automaticPanel();});
    connect(tolerance_,&QDoubleSpinBox::valueChanged,this,[this,splineApprox]{if(!refreshing_&&splineApprox->isChecked())automaticPanel();});
    precision_=new QSpinBox;precision_->setObjectName("panelPrecision");precision_->setRange(0,6);precision_->setValue(3);form->addRow("尺寸小数位",precision_);
    content_=new QComboBox;content_->setObjectName("panelContent");content_->addItems({"PCS + 工艺边 + 连接筋（设计图）","融合边界（含内部加工槽）"});form->addRow("图纸内容",content_);
    auto* advanced=new QCheckBox("显示高级编辑");advanced->setObjectName("panelAdvancedOptions");advanced->setToolTip("显示手动阵列、独立位置、连接筋及辅助孔编辑页；不改变当前工艺参数。");form->insertRow(2,advanced);
    connect(modeSelect,&QComboBox::currentIndexChanged,this,[this,advanced,pairClearance,pairClearanceLabel,autoPanel](int index){pairResultReady_=false;pairClearance->setEnabled(index==0);pairClearance->setVisible(index==0);pairClearanceLabel->setVisible(index==0);autoPanel->setEnabled(index!=2);if(index==2)advanced->setChecked(true);});
    auto syncMargins=[this,autoMargins]{if(!autoMargins->isChecked()||refreshing_)return;refreshing_=true;
        left_->setValue(rails_->isChecked()&&railLeft_->isChecked()?railWidth_->value()+railClearance_->value():0);
        right_->setValue(rails_->isChecked()&&railRight_->isChecked()?railWidth_->value()+railClearance_->value():0);
        bottom_->setValue(rails_->isChecked()&&railBottom_->isChecked()?railWidth_->value()+railClearance_->value():0);
        top_->setValue(rails_->isChecked()&&railTop_->isChecked()?railWidth_->value()+railClearance_->value():0);
        refreshing_=false;scheduleRegenerate();};
    connect(autoMargins,&QCheckBox::toggled,this,[syncMargins]{syncMargins();});
    for(auto* box:{rails_,railLeft_,railRight_,railTop_,railBottom_})connect(box,&QCheckBox::toggled,this,[syncMargins]{syncMargins();});
    for(auto* box:{railWidth_,railClearance_})connect(box,&QDoubleSpinBox::valueChanged,this,[syncMargins]{syncMargins();});
    for(auto* box:{left_,right_,bottom_,top_})connect(box,&QDoubleSpinBox::valueChanged,this,[this,autoMargins]{if(!refreshing_){QSignalBlocker block(autoMargins);autoMargins->setChecked(false);}});
    connect(pairClearance,&QDoubleSpinBox::valueChanged,this,[this]{pairResultReady_=false;if(auto* button=findChild<QPushButton*>("panelGenerate"))button->setEnabled(false);if(auto* label=findChild<QLabel*>("panelStatus"))label->setText("对拼净距已变化，请重新点击“生成拼版图”。");});
    dimensions_=check("PCS / ARRAY / SET 长宽标注","panelDimensions",true);reference_=check("融合图附带 PCS 参考轮廓","panelReference");form->addRow(dimensions_);form->addRow(reference_);
    auto* formats=new QHBoxLayout;dxf_=check("DXF","panelExportDxf",true);pdf_=check("PDF","panelExportPdf",true);dwg_=check("DWG","panelExportDwg");formats->addWidget(dxf_);formats->addWidget(pdf_);formats->addWidget(dwg_);auto* formatWidget=new QWidget;formatWidget->setObjectName("panelExportFormats");formatWidget->setLayout(formats);form->addRow("导出格式",formatWidget);
    organizePanelParameters(form,advanced);
    if(io::DwgAdapter::findConverter(converter_).isEmpty()){dwg_->setEnabled(false);dwg_->setToolTip("DWG 写出需先在 文件 → 配置 DWG 转换器 中配置 ODA。");}
    status_=new QLabel;status_->setObjectName("panelStatus");status_->setWordWrap(true);status_->setTextFormat(Qt::PlainText);status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* statusScroll=new QScrollArea;statusScroll->setObjectName("panelStatusScroll");statusScroll->setWidgetResizable(true);statusScroll->setFrameShape(QFrame::NoFrame);statusScroll->setMinimumHeight(44);statusScroll->setMaximumHeight(88);statusScroll->setWidget(status_);panelPageLayout->addWidget(statusScroll);
    regenerateTimer_=new QTimer(this);regenerateTimer_->setSingleShot(true);regenerateTimer_->setInterval(200);connect(regenerateTimer_,&QTimer::timeout,this,[this]{regenerate();});
    auto* actions=new QHBoxLayout;panelPageLayout->addLayout(actions);generate_=new QPushButton("生成新拼版图纸");generate_->setObjectName("panelGenerate");generate_->setAutoDefault(false);generate_->setDefault(false);actions->addWidget(generate_);
    auto* exportButton=new QPushButton("导出所选格式 / 内容…");exportButton->setObjectName("panelExport");actions->addWidget(exportButton);auto* cancel=new QPushButton("关闭");actions->addWidget(cancel);
    for(auto* button:findChildren<QPushButton*>())button->setAutoDefault(false);
    connect(generate_,&QPushButton::clicked,this,&PanelizationDialog::accept);connect(cancel,&QPushButton::clicked,this,&QDialog::reject);connect(exportButton,&QPushButton::clicked,this,[this]{exportFiles();});
    connect(zoomOut_,&QPushButton::clicked,this,[this]{zoomActive(0.8);});
    connect(zoomIn_,&QPushButton::clicked,this,[this]{zoomActive(1.25);});
    connect(zoomFit_,&QPushButton::clicked,this,[this]{fitActive();});
    connect(fullscreen_,&QPushButton::toggled,this,[this,wasMaximized=std::make_shared<bool>(false)](bool on){fullscreen_->setText(on?"退出全屏 (F11)":"全屏 (F11)");if(on){*wasMaximized=isMaximized();showFullScreen();}else{if(*wasMaximized)showMaximized();else showNormal();}});
    auto* fullscreenShortcut=new QShortcut(QKeySequence(Qt::Key_F11),this);connect(fullscreenShortcut,&QShortcut::activated,this,[this]{fullscreen_->toggle();});
    for(auto* box:parameters->findChildren<QDoubleSpinBox*>())connect(box,&QDoubleSpinBox::valueChanged,this,[this]{if(!refreshing_)bridgeUndo_.clear();scheduleRegenerate();});
    for(auto* box:parameters->findChildren<QSpinBox*>())connect(box,&QSpinBox::valueChanged,this,[this]{if(!refreshing_)bridgeUndo_.clear();scheduleRegenerate();});
    for(auto* box:{fixed_,fit_,pitch_,alternate_,alternateColumns_,rails_,autoBridges_,auxAvoid_,mirrorX_,mirrorY_,railLeft_,railRight_,railTop_,railBottom_,artwork_,bridgeWaist_})connect(box,&QCheckBox::toggled,this,[this]{if(!refreshing_)bridgeUndo_.clear();scheduleRegenerate();});
    connect(aux_,&QTableWidget::itemChanged,this,[this]{scheduleRegenerate();});
    for(auto* box:{dimensions_,reference_})connect(box,&QCheckBox::toggled,this,[this]{updatePreview();});
    connect(content_,&QComboBox::currentIndexChanged,this,[this]{updatePreview();});connect(contours_,&QComboBox::currentIndexChanged,this,[this]{regenerate();});connect(rotation_,&QComboBox::currentIndexChanged,this,[this]{regenerate();});
    connect(bridges_,&QTableWidget::itemChanged,this,[this]{if(!refreshing_)bridgeUndo_.clear();scheduleRegenerate();});
    connect(placements_,&QTableWidget::itemChanged,this,[this]{scheduleRegenerate();});connect(layoutMode_,&QComboBox::currentIndexChanged,this,[this]{regenerate();});
    connect(nestQuarter_,&QCheckBox::toggled,this,[this]{invalidateModeComparison();if(optimizing_&&optimizeCancelled_)optimizeCancelled_->store(true);});connect(nestFill_,&QCheckBox::toggled,this,[this]{if(optimizing_&&optimizeCancelled_)optimizeCancelled_->store(true);});
    sourceCanvas_->selectIds(selection);
    QTimer::singleShot(0,this,[this]{sourceCanvas_->fitDrawing();if(!sourceCanvas_->selection.isEmpty())sourceCanvas_->centerOnSelection();automaticPanel();});
    splitter->setStretchFactor(0,3);splitter->setStretchFactor(1,2);splitter->setSizes({700,360});
    auto protectedSources=original_.protectedSourcePaths;if(!original_.path.isEmpty())protectedSources.append(original_.path);
    material_=new MaterialPlanSection(converter_,protectedSources,this);
    material_->onInputsChanged=[this]{invalidateModeComparison();};
    modes->addTab(material_,"WPNL / 材料方案 / 开料");
    material_->onApply=[this,modes](const fpc::SetSpec& set){applyMaterial(set);modes->setCurrentIndex(0);tabs_->setCurrentIndex(1);};
    material_->beforeRead=[this]{flushRegenerate();};
    material_->onDrawing=[this](Document d){if(ambiguousSlots_&&!confirmOutputContour())return;if(onDrawing)onDrawing(std::move(d));};
    bindViewNavigation();
    // The template stores parameter values only. Break edges and independent
    // PCS positions are geometry-agnostic placements, so they are included.
    material_->templateExtra=[this]{
        QJsonArray bridges;for(int row=0;row<bridges_->rowCount();++row){QJsonArray values;for(int col=0;col<5;++col)values.append(bridges_->item(row,col)?bridges_->item(row,col)->text():"");bridges.append(values);}
        QJsonArray placements;for(int row=0;row<placements_->rowCount();++row){QJsonArray values;for(int col=0;col<4;++col)values.append(placements_->item(row,col)?placements_->item(row,col)->text():"");placements.append(values);}
        QJsonArray aux;for(int row=0;row<aux_->rowCount();++row){auto* type=qobject_cast<QComboBox*>(aux_->cellWidget(row,0));QJsonArray values;
            values.append(type?QString::number(type->currentIndex()):QString("0"));
            for(int col=1;col<4;++col)values.append(aux_->item(row,col)?aux_->item(row,col)->text():"");
            aux.append(values);}
        return QJsonArray{bridges,placements,aux};
    };
    material_->applyTemplateExtra=[this](const QJsonArray& extra,bool validateOnly){
        if(extra.size()>3)throw std::runtime_error("模板表格数据格式无效。");
        // The auxiliary type column is a small enum, not a numeric field.
        auto rows=[&](int index,int columns,int enumColumn=-1){QVector<QStringList> parsed;if(index>=extra.size())return parsed;if(!extra[index].isArray())throw std::runtime_error("模板表格格式无效。");for(const auto& entry:extra[index].toArray()){auto values=entry.toArray();if(values.size()!=columns)throw std::runtime_error("模板表格行格式无效。");QStringList cells;
            for(int col=0;col<columns;++col){if(!values[col].isString())throw std::runtime_error("模板表格必须为文本数值。");
                if(col==enumColumn){bool ok=false;int kind=values[col].toString().toInt(&ok);if(!ok||kind<0||kind>2)throw std::runtime_error("模板辅助图形类型无效。");cells.append(QString::number(kind));continue;}
                bool ok=false;double number=values[col].toString().toDouble(&ok);if(!ok||!std::isfinite(number))throw std::runtime_error("模板表格包含无效数字。");cells.append(values[col].toString());}
            parsed.append(cells);}return parsed;};
        auto bridges=rows(0,5),placements=rows(1,4),auxRows=rows(2,4,0);
        if(bridges.size()>1000||placements.size()>400||auxRows.size()>200)throw std::runtime_error("模板折断边、PCS 位置或辅助图形超过数量上限。");
        for(const auto& cells:placements){int angle=cells[2].toDouble();if(angle%90||std::abs(angle)>36000)throw std::runtime_error("模板 PCS 角度仅允许直角旋转。");if(cells[3].toDouble()!=std::floor(cells[3].toDouble())||cells[3].toDouble()<0||cells[3].toDouble()>400)throw std::runtime_error("模板 PCS 组合编号无效。");}
        for(const auto& cells:auxRows)if(std::abs(cells[1].toDouble())>1e6||std::abs(cells[2].toDouble())>1e6||cells[3].toDouble()<=0||cells[3].toDouble()>1e4)throw std::runtime_error("模板辅助图形坐标 / 尺寸超过范围。");
        if(validateOnly)return;
        refreshing_=true;
        bridges_->setRowCount(0);for(const auto& cells:bridges){int row=bridges_->rowCount();bridges_->insertRow(row);for(int col=0;col<5;++col)bridges_->setItem(row,col,new QTableWidgetItem(cells[col]));}
        placements_->setRowCount(0);for(const auto& cells:placements){int row=placements_->rowCount();placements_->insertRow(row);for(int col=0;col<4;++col)placements_->setItem(row,col,new QTableWidgetItem(cells[col]));}
        aux_->setRowCount(0);
        for(const auto& cells:auxRows)addAuxFeature({cells[1].toDouble(),cells[2].toDouble()},cells[3].toDouble(),cells[0].toInt());
        if(!placements.isEmpty())layoutMode_->setCurrentIndex(1);
        // Template loading blocks control signals; explicitly restore presentation
        // state as well so a checked advanced switch never hides its own page.
        if(auto* sections=findChild<QTabWidget*>("panelParameterTabs")){
            bool visible=findChild<QCheckBox*>("panelAdvancedOptions")->isChecked();
            if(!visible&&sections->currentIndex()==2)sections->setCurrentIndex(0);
            sections->setTabVisible(2,visible);
        }
        refreshing_=false;regenerate();
    };
    connect(modes,&QTabWidget::currentChanged,this,[this](int index){if(index==1&&material_)material_->activate();});
    material_->setCurrentSet(std::nullopt);
}
CadCanvas* PanelizationDialog::activeCanvas() const {
    if(tabs_&&tabs_->currentIndex()==4&&modes_->currentIndex()==0)if(auto* c=findChild<CadCanvas*>("panelEstimatePreview"))return c;
    if(modes_&&modes_->currentIndex()==1&&material_)return material_->canvas();
    if(auto* page=tabs_->currentWidget()){
        if(arrayDiagram_&&page->isAncestorOf(arrayDiagram_))return arrayDiagram_;
        if(panelDiagram_&&page->isAncestorOf(panelDiagram_))return panelDiagram_;
    }
    if(tabs_&&tabs_->currentIndex()==2)if(auto* c=findChild<CadCanvas*>("panelModePreview"))return c;
    if(tabs_&&tabs_->currentIndex()==3)if(auto* c=findChild<CadCanvas*>("panelPairCanvas"))return c;
    return tabs_&&tabs_->currentIndex()==0?sourceCanvas_:preview_;
}
void PanelizationDialog::bindViewNavigation() {
    // One binding point for SET, source, pair, estimates and material previews.
    for(auto* canvas:findChildren<CadCanvas*>())
        connect(canvas,&CadCanvas::viewChanged,this,[this,canvas]{if(activeCanvas()==canvas)updateZoomScale();});
    for(auto* tabs:findChildren<QTabWidget*>())
        connect(tabs,&QTabWidget::currentChanged,this,[this]{QTimer::singleShot(0,this,[this]{updateZoomScale();});});
}
void PanelizationDialog::zoomActive(double factor) {
    auto* canvas=activeCanvas();if(!canvas)return;
    if(auto* p=dynamic_cast<PanelCanvas*>(canvas))p->autoFit=false;
    else if(auto* m=dynamic_cast<MaterialPreviewCanvas*>(canvas))m->autoFit=false;
    canvas->zoomBy(factor);
    canvas->setFocus(Qt::OtherFocusReason);
    updateZoomScale();
}
void PanelizationDialog::updateZoomScale() {
    if(!zoomScale_)return;
    auto* canvas=activeCanvas();
    if(!canvas||!canvas->document||canvas->document->entities.isEmpty()){zoomScale_->setText("缩放 —");return;}
    double fit=canvas->fittedZoomScale();
    if(!(fit>0)){zoomScale_->setText("缩放 —");return;}
    zoomScale_->setText(QString("缩放 %1%").arg(QString::number(100.*canvas->zoomScale()/fit,'f',0)));
}
void PanelizationDialog::fitActive() {
    auto* canvas=activeCanvas();if(!canvas)return;
    if(auto* p=dynamic_cast<PanelCanvas*>(canvas))p->autoFit=true;
    else if(auto* m=dynamic_cast<MaterialPreviewCanvas*>(canvas))m->autoFit=true;
    canvas->fitDrawing();
    canvas->setFocus(Qt::OtherFocusReason);
    updateZoomScale();
}

void PanelizationDialog::reject(){cancelOptimizeAndWait();cancelAutoSetAndWait();cancelMultiMaterialAndWait();cancelExportAndWait();if(material_)material_->cancelAndWait();QDialog::reject();}
PanelizationDialog::~PanelizationDialog(){cancelOptimizeAndWait();cancelAutoSetAndWait();cancelMultiMaterialAndWait();cancelExportAndWait();if(material_)material_->cancelAndWait();}
void PanelizationDialog::cancelOptimizeAndWait(){if(!optimizing_)return;if(optimizeCancelled_)optimizeCancelled_->store(true);optimizeWatcher_.waitForFinished();modeWatcher_.waitForFinished();optimizing_=false;}
void PanelizationDialog::invalidateModeComparison(){
    if(refreshing_||applyingMode_||!modeResults_)return;
    if(optimizing_&&optimizeCancelled_)optimizeCancelled_->store(true);
    applyingMode_=true;modeCandidates_.clear();modeResults_->setRowCount(0);applyMode_->setEnabled(false);
    if(auto* canvas=findChild<CadCanvas*>("panelModePreview")){*canvas->document=Document{};canvas->synchronize();}
    if(auto* summary=findChild<QLabel*>("panelModeMaterialSummary"))summary->clear();
    applyingMode_=false;
}
void PanelizationDialog::previewModeCandidate(){
    if(applyingMode_)return;
    int row=modeResults_->currentRow();bool valid=row>=0&&row<modeCandidates_.size()&&modeCandidates_[row].valid;
    applyMode_->setEnabled(valid&&!optimizing_);
    auto* canvas=findChild<CadCanvas*>("panelModePreview");if(!canvas)return;
    if(valid){const auto& c=modeCandidates_[row];*canvas->document=engineering::panel::drawing(c.result,c.options,false,true,false,0,artwork_->isChecked());canvas->synchronize();canvas->fitDrawing();status_->setText(c.name+"："+c.message);}
    else{*canvas->document=Document{};canvas->synchronize();if(row>=0&&row<modeCandidates_.size())status_->setText(modeCandidates_[row].name+"："+modeCandidates_[row].message);}
}
void PanelizationDialog::applyModeCandidate(){
    int row=modeResults_->currentRow();if(optimizing_||row<0||row>=modeCandidates_.size()||!modeCandidates_[row].valid)return;
    auto candidate=modeCandidates_[row];invalidateModeComparison();applyingMode_=true;engineering::fpc::SetSpec set;set.options=candidate.options;applyMaterial(set);applyingMode_=false;
    if(!result_){status_->setText("方案应用失败："+status_->text());return;}
    tabs_->setCurrentIndex(1);status_->setText("已应用 "+candidate.name+"。"+candidate.message+"\n"+status_->text());
}
void PanelizationDialog::startModeComparison(){
    if(optimizing_||autoSetBusy_)return;
    flushRegenerate();
    if(material_&&material_->busy()){status_->setText("材料方案搜索进行中，请先取消或等待完成。");return;}
    int index=contours_->currentIndex();if(index<0||index>=candidates_.size()){status_->setText("请先确认单 PCS 闭合外轮廓。");return;}
    if(contourIncomplete()){status_->setText(incompleteContourMessage());return;}
    if(!fixed_->isChecked()){
        // Auto-derive a 2x2 SET so the comparison always has a boundary to fill.
        auto b=contour::bounds(candidates_[index]);double gap=minimum_->value()+0.001;
        fixed_->setChecked(true);
        width_->setValue(2*b.width()+gap+left_->value()+right_->value());
        height_->setValue(2*b.height()+gap+bottom_->value()+top_->value());
        flushRegenerate();
    }
    try{
        auto process=options();if(!process.bridges.isEmpty())throw std::runtime_error("请先清空手动连接筋；应用方案后重新确认。");
        auto m=material_->snapshot();fpc::workArea(m);auto source=candidates_[index];auto selected=strategy_->currentIndex()==5?engineering::panel::LayoutStrategy::Automatic:static_cast<engineering::panel::LayoutStrategy>(strategy_->currentIndex());
        engineering::panel::NestSettings settings;settings.quarterTurn=nestQuarter_->isChecked();settings.fillSingles=true;
        settings.maxMilliseconds=6000;settings.maxChecks=30000; // keep the multi-method comparison responsive
        invalidateModeComparison();optimizeCancelled_=std::make_shared<std::atomic_bool>(false);auto token=optimizeCancelled_;optimizing_=true;runModes_->setEnabled(false);optimize_->setEnabled(false);nest_->setEnabled(false);cancelOptimize_->setEnabled(true);
        findChild<QLabel*>("panelModeMaterialSummary")->setText(QString("WPNL %1 × %2 mm ｜ 四边 左/右/下/上 %3/%4/%5/%6 mm ｜ SET 间距 %7 × %8 mm ｜ 订单 %9 PCS ｜ 已有 %10 张 ｜ 良率 %11% ｜ %12")
            .arg(value(m.width,3),value(m.height,3),value(m.left,3),value(m.right,3),value(m.bottom,3),value(m.top,3),value(m.gapX,3),value(m.gapY,3))
            .arg(m.order).arg(m.availablePanels).arg(value(m.yieldPercent,2)).arg(m.delivery==fpc::Delivery::Pieces?"按 PCS 良率":"按整 SET 良率"));
        status_->setText(QString("正在后台计算排版及 WPNL 利用率 / 出货；每个模式均进行真实轮廓校验，可取消。\n%1各异形模式最多 20 秒，复杂几何可能更久。")
            .arg(process.explicitPitch?"保留当前方案；规则阵列按指定步距自动计算行列。想快速计算该步距方案，可只选择“正排／规则阵列”。\n":""));
        modeWatcher_.setFuture(QtConcurrent::run([source,process,m,selected,settings,token]{try{return engineering::panel::compareModes(source,process,m,selected,settings,[token]{return token->load();});}
            catch(const std::exception& e){engineering::panel::ModeComparison r;engineering::panel::ModeCandidate c;c.name="搜索失败";c.message=errorText(e);r.candidates.append(c);return r;}}));
    }catch(const std::exception& e){status_->setText(errorText(e));}
}
void PanelizationDialog::startAutoPanel(){
    if(optimizing_||autoSetBusy_)return;
    flushRegenerate();
    if(material_&&material_->busy()){status_->setText("材料方案搜索进行中，请先取消或等待完成。");return;}
    auto* mode=findChild<QComboBox*>("panelAutoMode");bool pair=mode&&mode->currentIndex()==0;
    if(!pair&&!fixed_->isChecked()){status_->setText("整张 SET 模式请先勾选固定 SET，输入实际宽高、四边预留和净距。");return;}
    int index=contours_->currentIndex();if(index<0||index>=candidates_.size()){status_->setText("请先确认单 PCS 闭合外轮廓。");return;}
    if(contourIncomplete()){status_->setText(incompleteContourMessage());return;}
    try{auto o=options();if(pair)o.minimumGap=findChild<QDoubleSpinBox*>("panelPrimaryGap")->value();if(!o.bridges.isEmpty()){status_->setText("已有手动连接筋。重新排版会改变 PCS 位置，请先删除筋表中的连接筋后再搜索；当前方案未改变。");return;}
        auto source=candidates_[index];engineering::panel::NestSettings settings;settings.quarterTurn=nestQuarter_->isChecked();settings.fillSingles=nestFill_->isChecked();
        if(int target=findChild<QSpinBox*>("panelTargetPieces")->value();!pair&&target)settings.maxPieces=target;
        optimizeCancelled_=std::make_shared<std::atomic_bool>(false);auto token=optimizeCancelled_;autoPairPresentation_=true;pairSearch_=pair;optimizing_=true;optimize_->setEnabled(false);nest_->setEnabled(false);runModes_->setEnabled(false);cancelOptimize_->setEnabled(true);
        status_->setText(pair?"正在根据当前单板生成两块正反对拼；请等待或取消。":"正在后台比较规则阵列、交错和异形套排；只使用当前单板，搜索可取消。有限预算内只应用已验证方案。");
        optimizeWatcher_.setFuture(QtConcurrent::run([source,o,settings,token,pair]{try{return pair?engineering::panel::autoPairPanel(source,o,settings,[token]{return token->load();}):engineering::panel::autoPanelize(source,o,settings,[token]{return token->load();});}catch(const std::exception& e){engineering::panel::OptimizeResult r;r.message=errorText(e);return r;}}));
    }catch(const std::exception& e){status_->setText(errorText(e));}
}
void PanelizationDialog::startOptimize(){
    findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(1);
    startAutoPanel();
}
void PanelizationDialog::startNest(){
    if(optimizing_||autoSetBusy_)return;
    flushRegenerate();
    if(material_&&material_->busy()){status_->setText("材料方案搜索进行中，请先取消或等待完成。");return;}
    if(!fixed_->isChecked()){status_->setText("请启用固定 SET 并填写宽高；例如参考图 120 × 95 mm，预留和净距须按实际工艺设置。");return;}
    int index=contours_->currentIndex();if(index<0||index>=candidates_.size()){status_->setText("请先确认 PCS 外轮廓。");return;}
    if(contourIncomplete()){status_->setText(incompleteContourMessage());return;}
    try{auto o=options();if(!o.bridges.isEmpty()){status_->setText("请先清空手动连接筋，异形套排后重新确认。");return;}auto source=candidates_[index];engineering::panel::NestSettings settings;settings.quarterTurn=nestQuarter_->isChecked();settings.fillSingles=nestFill_->isChecked();
        optimizeCancelled_=std::make_shared<std::atomic_bool>(false);auto token=optimizeCancelled_;optimizing_=true;optimize_->setEnabled(false);nest_->setEnabled(false);cancelOptimize_->setEnabled(true);
        status_->setText(QString("正在异形套排：180°配对、组合间交错密排及单块补位…（%1 次几何检查 / %2 秒）").arg(settings.maxChecks).arg(settings.maxMilliseconds/1000));
        optimizeWatcher_.setFuture(QtConcurrent::run([source,o,settings,token]{try{return engineering::panel::nest(source,o,settings,[token]{return token->load();});}catch(const std::exception& e){engineering::panel::OptimizeResult r;r.message=errorText(e);return r;}}));
    }catch(const std::exception& e){status_->setText(errorText(e));}
}
void PanelizationDialog::startAlternatingRows(){
    if(optimizing_||autoSetBusy_)return;
    flushRegenerate();
    if(material_&&material_->busy()){status_->setText("材料方案搜索进行中，请先取消或等待完成。");return;}
    if(!fixed_->isChecked()){status_->setText("请先在右侧勾选“固定 SET / 大板尺寸”，输入实际宽高、四边预留和净距，再点击自动交错异形排版；不需要参考 DXF。");return;}
    int index=contours_->currentIndex();if(index<0||index>=candidates_.size()){status_->setText("请先确认单 PCS 闭合外轮廓。");return;}
    if(contourIncomplete()){status_->setText(incompleteContourMessage());return;}
    try{auto o=options();if(o.explicitPitch){status_->setText("自动交错排版请关闭“使用步距”，Y 参数用于初始行间距。");return;}if(!o.bridges.isEmpty()){status_->setText("请先清空手动连接筋，交错排版后重新确认。");return;}
        auto source=candidates_[index];engineering::panel::NestSettings settings;settings.quarterTurn=nestQuarter_->isChecked();settings.preferLongitudinalStagger=true;
        if(int target=findChild<QSpinBox*>("panelTargetPieces")->value();target)settings.maxPieces=target;
        optimizeCancelled_=std::make_shared<std::atomic_bool>(false);auto token=optimizeCancelled_;optimizing_=true;optimize_->setEnabled(false);nest_->setEnabled(false);cancelOptimize_->setEnabled(true);
        status_->setText("正在按真实轮廓搜索相邻正反交错、隔行反向排版；请等待或取消…");
        optimizeWatcher_.setFuture(QtConcurrent::run([source,o,settings,token]{try{return engineering::panel::alternatingRows(source,o,settings,[token]{return token->load();});}catch(const std::exception& e){engineering::panel::OptimizeResult r;r.message=errorText(e);return r;}}));
    }catch(const std::exception& e){status_->setText(errorText(e));}
}
void PanelizationDialog::saveMaterialReport(QString path,bool pdf){if(!material_)throw std::runtime_error("材料方案页尚未初始化。");material_->saveReport(std::move(path),pdf);}
void PanelizationDialog::savePlanningTemplate(QString path){material_->saveTemplate(std::move(path));}
void PanelizationDialog::loadPlanningTemplate(QString path){material_->loadTemplate(std::move(path));}
void PanelizationDialog::applyReferenceLayout(QString path,double maxShapeDeviation){
    if(optimizing_||(material_&&material_->busy()))throw std::runtime_error("搜索进行中，请先取消或等待完成。");
    flushRegenerate();
    int index=contours_->currentIndex();if(index<0||index>=candidates_.size())throw std::runtime_error("请先确认单 PCS 外轮廓。");
    if(contourIncomplete())throw std::runtime_error(incompleteContourMessage().toUtf8().constData());
    auto source=candidates_[index];auto o=engineering::panel::referenceLayout(source,options(),io::DxfAdapter::read(path),maxShapeDeviation);
    engineering::fpc::SetSpec set;set.options=o;applyMaterial(set);
    if(!result_)throw std::runtime_error((QString("参考排布回填失败：")+status_->text()).toUtf8().constData());
    auto absolute=QFileInfo(path).absoluteFilePath();if(!referenceSources_.contains(absolute))referenceSources_.append(absolute);if(material_)material_->protectSource(absolute);
    tabs_->setCurrentIndex(1);
    status_->setText(QString("已按参考 DXF 匹配并校验 %1 PCS，导入 %2 个面板辅助图形；%3未复制参考偏置线、连接筋和填充，请复核孔位与工艺。\n").arg(result_->pcs.size()).arg(result_->aux.size()).arg(maxShapeDeviation>0?QString("允许轮廓偏差 %1 mm；请核对版本。 ").arg(value(maxShapeDeviation,3)):QString())+status_->text());
}
void PanelizationDialog::applyMaterial(const engineering::fpc::SetSpec& set) {
    if(set.hasGeometry){int matched=-1;for(int i=0;i<candidates_.size();++i){auto candidate=candidates_[i];candidate.translate(-contour::bounds(candidate).topLeft());if(candidate.kind==set.source.kind&&candidate.points==set.source.points&&candidate.bulges==set.source.bulges&&candidate.radius==set.source.radius){matched=i;break;}}
        if(matched<0){status_->setText("当前外形候选与保存的 SET 来源不一致，禁止应用旧 SET。");return;}
        refreshing_=true;contours_->setCurrentIndex(matched);refreshing_=false;
    }
    auto o=set.options;refreshing_=true;bridgeUndo_.clear();
    if(auto* automatic=findChild<QCheckBox*>("panelAutoMargins")){
        auto matches=[&](double margin,bool side){return std::abs(margin-(o.rails&&side?o.railWidth+o.railClearance:0))<1e-6;};
        bool derived=automatic->isChecked()&&matches(o.left,o.railLeft)&&matches(o.right,o.railRight)&&matches(o.bottom,o.railBottom)&&matches(o.top,o.railTop);
        QSignalBlocker block(automatic);automatic->setChecked(derived);
    }
    layoutMode_->setCurrentIndex(o.independent?1:0);placements_->setRowCount(0);
    for(const auto& p:o.placements){int row=placements_->rowCount();placements_->insertRow(row);QStringList cells{value(p.offset.x(),6),value(p.offset.y(),6),QString::number(p.rotation),QString::number(p.group)};for(int c=0;c<4;++c)placements_->setItem(row,c,new QTableWidgetItem(cells[c]));}
    rows_->setValue(std::max(1,o.rows));columns_->setValue(std::max(1,o.columns));rotation_->setCurrentIndex(geo::normalizeAngle(o.rotation)/90);
    fixed_->setChecked(o.fixedPanel);fit_->setChecked(o.fitCount);
    left_->setValue(o.left);right_->setValue(o.right);bottom_->setValue(o.bottom);top_->setValue(o.top);minimum_->setValue(o.minimumGap);
    rails_->setChecked(o.rails);railWidth_->setValue(o.railWidth);railClearance_->setValue(o.railClearance);autoBridges_->setChecked(o.automaticBridges);bridgeWidth_->setValue(o.bridgeWidth);tolerance_->setValue(o.tolerance);
    mirrorX_->setChecked(o.mirrorX);mirrorY_->setChecked(o.mirrorY);
    railLeft_->setChecked(o.railLeft);railRight_->setChecked(o.railRight);railBottom_->setChecked(o.railBottom);railTop_->setChecked(o.railTop);
    bridgeWaist_->setChecked(o.bridgeWaist);
    if(o.fixedPanel){width_->setValue(o.panelWidth);height_->setValue(o.panelHeight);}
    pitch_->setChecked(o.explicitPitch);gapX_->setValue(o.explicitPitch?o.pitchX:o.gapX);gapY_->setValue(o.explicitPitch?o.pitchY:o.gapY);
    alternate_->setChecked(o.alternateRows);alternateColumns_->setChecked(o.alternateColumns);offset_->setValue(o.rowOffset);
    bridges_->setRowCount(0);for(const auto& b:o.bridges)addBridge(b);
    frameRadius_->setValue(o.frameRadius);auxAvoid_->setChecked(o.auxAutoAvoid);aux_->setRowCount(0);for(const auto& f:o.aux)addAuxFeature(f.position,f.size,static_cast<int>(f.kind));
    refreshing_=false;regenerate();
}
void PanelizationDialog::confirmContour() {
    if(optimizing_&&optimizeCancelled_)optimizeCancelled_->store(true);
    if(autoSetBusy_&&autoSetCancelled_)autoSetCancelled_->store(true);
    try {
        if(!std::isfinite(original_.mmPerUnit()))throw std::runtime_error("图纸单位不受支持，请先在文件菜单确认实际单位。");
        automaticCandidates_=false;
        recognitionNote_.clear();stitchedGaps_.clear();
        captureSelectionGeometry(sourceCanvas_->document->selected(sourceCanvas_->selection));
        auto selected=sourceCanvas_->document->selected(sourceCanvas_->selection);
        approximateSourceSplines(selected);
        double join=tolerance_->value()/original_.mmPerUnit(),stitch=stitch_->value()/original_.mmPerUnit();
        contour::Repair repair;QVector<Entity> candidates;
        QString exactFailure;
        try {
            candidates=contour::assemble(selected,join,stitch,&repair);
        } catch(const std::exception& branch) {
            // An exact 2-regular join is impossible when detail strokes share
            // vertices with the real outline (the stiffener hatching on
            // S-860-000905). Falling back to the outer face keeps the arcs and
            // still refuses to invent a shape; the coverage guard below then
            // decides whether that face is complete.
            exactFailure=QString::fromUtf8(branch.what());
            // A fresh report: the failed exact join already recorded its own
            // stitches, and reusing it would list every bridged break twice.
            repair=contour::Repair{};
            QString detectFailure;double usedStitch=stitch_->value();
            try{candidates=detectWithStitchEscalation(selected,tolerance_->value(),stitch_->value(),repair,usedStitch);}catch(const std::exception& detectError){candidates.clear();detectFailure=QString::fromUtf8(detectError.what());}
            if(usedStitch>stitch_->value()+1e-9)recognitionNote_+=QString(" 原图缺边较大，自动把缝合长度提升到 %1 mm。").arg(value(usedStitch,3));
            if(candidates.isEmpty()){
                // Keep BOTH failure reasons: rethrowing only the assemble error
                // hid why the outer-face fallback could not recover a contour.
                if(!detectFailure.isEmpty())throw std::runtime_error((exactFailure+"\n最外圈闭合面提取也失败："+detectFailure).toUtf8().constData());
                throw;
            }
            recognitionNote_=QString("选区图形无法按“每条边两端各接两条线”精确装配（%1），已改按最外圈闭合面提取轮廓（保留真实圆弧）。").arg(exactFailure);
        }
        if(!recognitionNote_.isEmpty()&&repair.stitches.size())recognitionNote_+=QString(" 已缝合断口 %1 条。").arg(repair.stitches.size());
        if(repair.rejected>0)recognitionNote_+=QString(" 另有 %1 个候选轮廓未通过校验：%2").arg(repair.rejected).arg(repair.rejectionReasons.join("；"));
        if(splineApproxApplied_)for(auto& e:candidates)e.sourceAttributes="panel-spline-approx";
        stitchedGaps_=repair.stitches;double scale=original_.mmPerUnit();
        for(auto& gap:stitchedGaps_){gap.first*=scale;gap.second*=scale;}
        setCandidates(candidates);
    } catch(const std::exception& e){result_.reset();refreshing_=true;candidates_.clear();contours_->clear();refreshing_=false;*preview_->document=Document{};preview_->synchronize();generate_->setEnabled(false);status_->setText(errorText(e));if(material_)material_->setCurrentSet(std::nullopt);updatePanelUtilization();}
}
void PanelizationDialog::setCandidates(QVector<Entity> candidates) {
    double scale=original_.mmPerUnit();if(!std::isfinite(scale)||scale<=0)scale=1;
    for(auto& e:candidates){for(auto& p:e.points)p*=scale;e.radius*=scale;e.height*=scale;e.textBoxWidth*=scale;e.constantWidth=0;e.widths.clear();e.id=0;e.color={};}
    refreshing_=true;candidates_=std::move(candidates);contours_->clear();placements_->setRowCount(0);layoutMode_->setCurrentIndex(0);
    for(int i=0;i<candidates_.size();++i){auto b=contour::bounds(candidates_[i]);auto description=QString("轮廓 %1 · %2 · %3 × %4 mm · 面积 %5%6").arg(i+1).arg(candidateRole(i)).arg(value(b.width(),6)).arg(value(b.height(),6)).arg(value(candidates_[i].area(),3)).arg(candidates_[i].sourceAttributes=="panel-auto-approx"?" · 折线近似":candidates_[i].sourceAttributes=="panel-spline-approx"?" · 样条近似":"");contours_->addItem(description);contours_->setItemData(i,description,Qt::ToolTipRole);}
    refreshing_=false;regenerate();if(result_)tabs_->setCurrentIndex(1);
}
void PanelizationDialog::automaticPanel() {
    if(optimizing_&&optimizeCancelled_)optimizeCancelled_->store(true);
    if(autoSetBusy_&&autoSetCancelled_)autoSetCancelled_->store(true);
    try {
        if(!std::isfinite(original_.mmPerUnit()))throw std::runtime_error("图纸单位不受支持，请先在文件菜单确认实际单位。");
        automaticCandidates_=true;
        // A new recognition replaces the previous repair report entirely, so a
        // stale "already stitched" note can never describe a different outline.
        recognitionNote_.clear();stitchedGaps_.clear();
        auto input=sourceCanvas_->document->selected(sourceCanvas_->selection);
        if(input.isEmpty()){
            // A supplied engineering DXF may contain both a single PCS on
            // BG_OUTLINE and an entire old panel made of expanded INSERTs. If
            // the top-level layer unambiguously contains one outer loop and its
            // internal loops, use those rather than promoting the panel frame.
            QVector<Entity> outlines;
            for(const auto& e:sourceCanvas_->document->entities)
                if(sourceCanvas_->document->layers.value(e.layer).visible&&e.layer.compare("BG_OUTLINE",Qt::CaseInsensitive)==0&&!e.readOnly&&!e.sourceKey.contains('/')&&e.isClosed()&&e.area()>0)outlines.append(e);
            if(!outlines.isEmpty()){
                std::sort(outlines.begin(),outlines.end(),[](const Entity& a,const Entity& b){return a.area()>b.area();});
                auto box=contour::bounds(outlines.first());bool unique=true;
                for(qsizetype i=1;i<outlines.size();++i)if(outlines[i].area()>outlines.first().area()*0.25||!box.contains(contour::bounds(outlines[i]))){unique=false;break;}
                if(unique)input=outlines;
            }
            if(input.isEmpty())for(const auto& e:sourceCanvas_->document->entities)if(sourceCanvas_->document->layers.value(e.layer).visible)input.append(e);
        }
        // Capture after the fallback resolves: with no selection the guard must
        // still compare the candidate against the whole visible sheet, which is
        // exactly where an internal slot could pass as the board.
        captureSelectionGeometry(input);
        // Deterministic input order is essential for repeated near-coincident DXF projections.
        std::sort(input.begin(),input.end(),[](const Entity& a,const Entity& b){return a.id<b.id;});
        approximateSourceSplines(input);
        contour::Repair repair;double usedStitch=stitch_->value();
        auto candidates=detectWithStitchEscalation(input,tolerance_->value(),stitch_->value(),repair,usedStitch);
        if(splineApproxApplied_)for(auto& e:candidates)e.sourceAttributes="panel-spline-approx";
        stitchedGaps_=repair.stitches;double scale=original_.mmPerUnit();
        for(auto& gap:stitchedGaps_){gap.first*=scale;gap.second*=scale;}
        recognitionNote_=stitchedGaps_.isEmpty()?QString():QString("已按“缝合断口长度 %1 mm”补上 %2 条原图缺失的直线段，请核对坐标后确认外形。")
            .arg(value(usedStitch,3)).arg(stitchedGaps_.size());
        if(usedStitch>stitch_->value()+1e-9)recognitionNote_+=QString(" 原图缺边较大，自动把缝合长度提升到 %1 mm。").arg(value(usedStitch,3));
        setCandidates(candidates);
        if(splinesConsidered_>0&&!contourIncomplete())status_->setText(status_->text()+"\n"+splineNote_+"\n样条按受控误差近似为折线；请核对外形并为加工净距留余量。");
        if(result_&&candidates_.size()>1)status_->setText(status_->text()+"\n自动发现多个闭合轮廓，当前候选仅供预览；请选择与原单板一致的版本，不能按颜色认定最终版本。");
    } catch(const std::exception& e){result_.reset();candidates_.clear();refreshing_=true;contours_->clear();refreshing_=false;*preview_->document=Document{};preview_->synchronize();generate_->setEnabled(false);status_->setText(errorText(e));tabs_->setCurrentIndex(0);if(material_)material_->setCurrentSet(std::nullopt);updatePanelUtilization();
        if(auto* l=findChild<QLabel*>("panelSelectionSize"))l->setText("外轮廓识别失败："+errorText(e));
    }
}
bool PanelizationDialog::confirmOutputContour() {
    if(contours_->currentIndex()<0||contours_->currentIndex()>=candidates_.size())return false;
    if(ambiguousSlots_&&QMessageBox::question(this,"确认内部槽",
        QString("自动识别发现 %1 个相接或重叠的闭环候选，未把这些冲突候选作为加工槽。请核对原图与预览，确认保留的内部槽后再输出。").arg(ambiguousSlots_),
        QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return false;
    if(auto* visual=findChild<QCheckBox*>("panelOutputVisualOffset");visual&&visual->isChecked()) {
        auto* distance=findChild<QDoubleSpinBox*>("panelPreviewOffsetDistance");
        QString question=QString("将输出 %1 mm 近似外偏置线到独立图层 PANEL_VISUAL_OFFSET_NOT_FOR_CUT。\n"
                                 "这些线仅作视觉参考，不是连接筋或加工刀路；未验证铜层、孔槽或偏置线间距。若用于加工图，请先隐藏或删除该参考图层，避免误将参考线加工。\n是否继续？")
                             .arg(value(distance?distance->value():0,3));
        if(QMessageBox::question(this,"确认输出非加工参考线",question,QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return false;
    }
    // Mirroring and stitched breaks both change what the outline physically is,
    // so they must be confirmed at output time, not only shown in the status.
    if(mirrorX_->isChecked()||mirrorY_->isChecked()) {
        QString question=QString("当前按 %1 镜像排布 PCS。\n镜像会反转制造方向（线路面 / 覆盖层 / 补强面随之相反）；只有目标拼版本身就是镜像排布时才应继续，且需工程确认。\n是否按镜像输出？")
                             .arg(mirrorX_->isChecked()&&mirrorY_->isChecked()?"左右 + 上下":mirrorX_->isChecked()?"左右":"上下");
        if(QMessageBox::question(this,"确认镜像排布",question,QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return false;
    }
    if(!stitchedGaps_.isEmpty()) {
        QString list;for(int i=0;i<std::min<qsizetype>(6,stitchedGaps_.size());++i)
            list+=QString("\n  %1. (%2, %3) → (%4, %5)　长 %6 mm").arg(i+1)
                 .arg(value(stitchedGaps_[i].first.x(),3),value(stitchedGaps_[i].first.y(),3),value(stitchedGaps_[i].second.x(),3))
                 .arg(value(stitchedGaps_[i].second.y(),3)).arg(value(geo::length(stitchedGaps_[i].first,stitchedGaps_[i].second),3));
        QString question=QString("外轮廓包含 %1 条软件补上的直线段（原图缺线段）：%2\n这些线不是原图数据；若对应位置本来就有凹口或断开，加工结果会不同。\n确认这些补线正确并继续输出？")
                             .arg(stitchedGaps_.size()).arg(list);
        if(QMessageBox::question(this,"确认缝合断口",question,QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return false;
    }
    const auto& selected=candidates_[contours_->currentIndex()];auto box=contour::bounds(selected);bool ambiguous=false;
    if(automaticCandidates_)for(int i=0;i<candidates_.size();++i)if(i!=contours_->currentIndex()) {
        auto other=contour::bounds(candidates_[i]);
        if(geo::length(other.topLeft(),box.topLeft())<tolerance_->value()*4&&geo::length(other.bottomRight(),box.bottomRight())<tolerance_->value()*4
           &&std::abs(selected.area()-candidates_[i].area())>tolerance_->value()*(selected.length()+candidates_[i].length()))ambiguous=true;
    }
    if(!ambiguous&&selected.sourceAttributes!="panel-auto-approx"&&selected.sourceAttributes!="panel-spline-approx")return true;
    QString warning=selected.sourceAttributes=="panel-spline-approx"?"当前轮廓含样条折线近似（最大误差 0.0005 mm），不保留原始 SPLINE。":"原图存在相近候选，或当前轮廓经过折线区域合并。";
    return QMessageBox::question(this,"确认自动识别外形",warning+QString("\n当前 %1 × %2 mm，面积 %3 mm²。请核对凹口、修改版、内部槽及原图方向；为加工净距留余量。\n确定使用当前外形生成或导出拼版？").arg(value(box.width(),6),value(box.height(),6),value(selected.area(),3)),QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes;
}
QVector<Entity> PanelizationDialog::detectWithStitchEscalation(const QVector<Entity>& input,double joinMm,double baseStitchMm,contour::Repair& repair,double& usedStitchMm) {
    const double scale=original_.mmPerUnit();
    QRectF target;bool has=false;
    for(const auto& e:input) {
        if(e.readOnly||!(e.kind==Kind::Line||e.kind==Kind::Arc||e.kind==Kind::Circle||e.kind==Kind::Polyline||e.kind==Kind::Rectangle||e.kind==Kind::Ellipse))continue;
        auto b=contour::bounds(e);target=has?target.united(b):b;has=true;
    }
    const double join=joinMm/scale;
    QVector<Entity> best;contour::Repair bestRepair;double bestStitch=baseStitchMm,bestArea=0;
    for(double s:QVector<double>{baseStitchMm,0.5,2.,5.,10.,20.,50.}) {
        contour::Repair rep;QVector<Entity> c;
        try{c=contour::detect(input,join,s/scale,&rep);}catch(const std::exception&){continue;}
        if(c.isEmpty())continue;
        double area=0;QRectF box;
        for(const auto& e:c)if(e.area()>area){area=e.area();box=contour::bounds(e);}
        if(!has||(box.width()>=target.width()*0.9&&box.height()>=target.height()*0.9)){
            repair=rep;usedStitchMm=s;return c;
        }
        if(area>bestArea){best=c;bestRepair=rep;bestStitch=s;bestArea=area;}
    }
    repair=bestRepair;usedStitchMm=bestStitch;return best;
}
bool PanelizationDialog::approximateSourceSplines(QVector<Entity>& input) {
    splineApproxApplied_=false;splinesConsidered_=0;unresolvedSplineExtent_=QRectF();splineNote_.clear();
    QVector<Entity> previews;for(const auto& e:input)if(e.kind==Kind::SplinePreview)previews.append(e);
    if(previews.isEmpty())return true;
    splinesConsidered_=previews.size();
    double minX=std::numeric_limits<double>::infinity(),minY=minX,maxX=-minX,maxY=-minX;
    for(const auto& e:previews)for(const auto& p:e.points) {
        if(!std::isfinite(p.x())||!std::isfinite(p.y()))continue;
        minX=std::min(minX,p.x());minY=std::min(minY,p.y());maxX=std::max(maxX,p.x());maxY=std::max(maxY,p.y());
    }
    QRectF extent;
    if(std::isfinite(minX))extent=QRectF(QPointF(minX,minY),QPointF(maxX,maxY)).normalized().adjusted(-0.0005/original_.mmPerUnit(),-0.0005/original_.mmPerUnit(),0.0005/original_.mmPerUnit(),0.0005/original_.mmPerUnit());
    auto scaled=[&](QRectF r){return QRectF(r.topLeft()*original_.mmPerUnit(),r.bottomRight()*original_.mmPerUnit());};
    if(!extent.isEmpty())unresolvedSplineExtent_=scaled(extent);
    auto* box=findChild<QCheckBox*>("panelSplineApprox");
    if(!box||!box->isChecked()) {splineNote_=QString("样条近似已关闭：%1 条 SPLINE 未参与轮廓识别。").arg(previews.size());return false;}
    try {
        auto source=*sourceCanvas_->document;
        source.units=original_.units;
        auto edges=io::DxfAdapter::panelSplineEdges(source,input,std::min(0.0005,tolerance_->value()));
        if(edges.isEmpty()) {splineNote_="未能从原始 DXF 记录取得样条数据，显示预览不会代替精度控制。";return false;}
        input.erase(std::remove_if(input.begin(),input.end(),[](const Entity& e){return e.kind==Kind::SplinePreview;}),input.end());
        input+=edges;splineApproxApplied_=true;
        splineNote_=QString("已把 %1 条顶层样条按受控误差转成折线并参与外轮廓闭合。").arg(edges.size());
        return true;
    } catch(const std::exception& e) {
        splineNote_=QString("样条近似失败：%1 这些样条未参与轮廓识别。").arg(errorText(e));
        return false;
    }
}
bool PanelizationDialog::contourIncomplete() const {
    if(contours_->currentIndex()<0||contours_->currentIndex()>=candidates_.size())return false;
    // An uncovered outline is checked first: it is the silent wrong-size case.
    if(contourCoverageMissing())return true;
    if(splinesConsidered_<=0||unresolvedSplineExtent_.isEmpty())return false;
    auto box=contour::bounds(candidates_[contours_->currentIndex()]);
    double margin=std::max(tolerance_->value()*4,0.001);
    return !box.adjusted(-margin,-margin,margin,margin).contains(unresolvedSplineExtent_);
}
// Keep the measurable input in millimetres so the dialog can tell whether the
// chosen candidate really covers the outline the user selected.
void PanelizationDialog::captureSelectionGeometry(const QVector<Entity>& input) {
    selectionGeometry_.clear();
    double scale=original_.mmPerUnit();if(!std::isfinite(scale)||scale<=0)scale=1;
    for(const auto& e:input) {
        if(e.readOnly||!(e.kind==Kind::Line||e.kind==Kind::Arc||e.kind==Kind::Circle||e.kind==Kind::Polyline
                         ||e.kind==Kind::Rectangle||e.kind==Kind::Ellipse))continue;
        if(selectionGeometry_.size()>=40000)return;   // artwork offering stops; recognition itself is unaffected
        auto copy=e;for(auto& p:copy.points)p*=scale;copy.radius*=scale;copy.id=0;copy.sourceKey.clear();copy.sourceAttributes.clear();
        selectionGeometry_.append(copy);
    }
}
// A candidate that leaves outline geometry sharing its own vertices uncovered
// is an incomplete contour, not a smaller board: panelizing it would silently
// produce the wrong PCS size, exactly the failure seen on S-860-000905 where
// the recognised outline was 15 mm narrower than the real board.
bool PanelizationDialog::contourCoverageMissing() const {
    if(contours_->currentIndex()<0||contours_->currentIndex()>=candidates_.size())return false;
    const auto& chosen=candidates_[contours_->currentIndex()];auto box=contour::bounds(chosen);
    if(box.width()<=0||box.height()<=0||selectionGeometry_.isEmpty())return false;
    double reach=std::max({4*tolerance_->value(),0.02*std::max(box.width(),box.height()),2.0});
    auto inflated=box.adjusted(-reach,-reach,reach,reach);
    auto shares=[&](const Entity& e){constexpr double eps=0.002;
        for(const auto& p:e.points)for(const auto& q:chosen.points)if(std::abs(p.x()-q.x())<eps&&std::abs(p.y()-q.y())<eps)return true;
        return false;};
    QRectF missing;bool any=false;
    for(const auto& e:selectionGeometry_) {
        if(e.points.isEmpty())continue;
        auto b=contour::bounds(e);
        if(inflated.contains(b)||!shares(e))continue;
        missing=any?missing.united(b):b;any=true;
    }
    if(!any)return false;
    auto combined=missing.united(box);
    double slack=std::max(3.0,0.02*std::max(box.width(),box.height()));
    return combined.width()>box.width()+slack||combined.height()>box.height()+slack;
}
QString PanelizationDialog::coverageMessage() const {
    const auto& chosen=candidates_[contours_->currentIndex()];auto box=contour::bounds(chosen);
    double reach=std::max({4*tolerance_->value(),0.02*std::max(box.width(),box.height()),2.0});
    auto inflated=box.adjusted(-reach,-reach,reach,reach);
    auto shares=[&](const Entity& e){constexpr double eps=0.002;
        for(const auto& p:e.points)for(const auto& q:chosen.points)if(std::abs(p.x()-q.x())<eps&&std::abs(p.y()-q.y())<eps)return true;
        return false;};
    QRectF missing;bool any=false;int pieces=0;
    for(const auto& e:selectionGeometry_) {
        if(e.points.isEmpty())continue;
        auto b=contour::bounds(e);
        if(inflated.contains(b)||!shares(e))continue;
        missing=any?missing.united(b):b;any=true;++pieces;
    }
    QString gaps;
    for(int i=0;i<std::min<qsizetype>(4,stitchedGaps_.size());++i)
        gaps+=QString("  (%1, %2)→(%3, %4) 长 %5 mm\n").arg(value(stitchedGaps_[i].first.x(),3)).arg(value(stitchedGaps_[i].first.y(),3))
              .arg(value(stitchedGaps_[i].second.x(),3)).arg(value(stitchedGaps_[i].second.y(),3))
              .arg(value(geo::length(stitchedGaps_[i].first,stitchedGaps_[i].second),3));
    return QString("外轮廓识别不完整：选区中有 %1 段与当前候选共用端点的外形线没有被覆盖，范围 %2 × %3 mm，而候选只有 %4 × %5 mm。\n%6这通常表示外形上还有未连接的断口，直接拼版会得到偏小的 PCS 尺寸。\n处理办法：把“缝合断口长度”设为不小于缺口长度（本例可先试 %7 mm），或在 CAD 补齐缺线段后重新确认。软件不会用不完整轮廓静默拼版。")
        .arg(pieces).arg(value(missing.width(),3),value(missing.height(),3)).arg(value(box.width(),6),value(box.height(),6))
        .arg(gaps.isEmpty()?QString():QString("已缝合 %1 条：\n%2").arg(stitchedGaps_.size()).arg(gaps))
        .arg(value(std::max(3.0,geo::length(missing.topLeft(),missing.bottomRight())/2),3));
}
QString PanelizationDialog::incompleteContourMessage() const {
    if(contourCoverageMissing())return coverageMessage();
    auto box=contour::bounds(candidates_[contours_->currentIndex()]);
    QString reason=splineApproxApplied_
        ?"样条已近似，但仍有图段没有连成闭合外形：外形上存在断口或缺少线段。"
        :"样条没有参与轮廓识别，弯曲边无法闭合。";
    return QString("外轮廓识别不完整：%1 条样条覆盖 %2 × %3 mm，超出当前候选 %4 × %5 mm，当前很可能只是内部槽或局部外形，不是整块 PCS。\n%6\n%7\n处理办法：勾选“样条自动参与外轮廓近似”；在画布框选单 PCS 区域后用“确认选中轮廓”（它会给出断口坐标）；适当加大连接公差以合并微小缝隙；或恢复未被删改的原图。不能以此识别结果拼版。")
        .arg(splinesConsidered_).arg(value(unresolvedSplineExtent_.width(),6),value(unresolvedSplineExtent_.height(),6))
        .arg(value(box.width(),6),value(box.height(),6)).arg(splineNote_).arg(reason);
}
QString PanelizationDialog::candidateRole(int index) const {
    if(index<0||index>=candidates_.size())return QString();
    const auto& e=candidates_[index];auto b=contour::bounds(e);
    for(int i=0;i<candidates_.size();++i) {
        if(i==index)continue;
        const auto& other=candidates_[i];if(other.area()<=e.area()*2)continue;
        double margin=std::max(tolerance_->value()*4,0.001);
        if(contour::bounds(other).adjusted(-margin,-margin,margin,margin).contains(b))return "内部槽候选";
    }
    return "外形候选";
}
void PanelizationDialog::accept() {
    try {
        if(auto* mode=findChild<QComboBox*>("panelAutoMode");mode&&mode->currentIndex()==0&&!pairResultReady_){QMessageBox::warning(this,"尚未生成对拼","请先在拼版预览点击“生成拼版图”，等待两块正反对拼完成；默认阵列不会作为对拼输出。");return;}
        if(!result_)automaticPanel();
        if(!result_){QMessageBox::warning(this,"无法生成拼版",status_->text());return;}
        const bool pairWasReady=pairResultReady_;regenerate();if(!result_){QMessageBox::warning(this,"无法生成拼版",status_->text());return;}pairResultReady_=pairWasReady;
        if(!confirmOutputContour())return;
        generated_=outputDocument();
        generated_->protectedSourcePaths=original_.protectedSourcePaths;if(!original_.path.isEmpty())generated_->protectedSourcePaths.append(original_.path);generated_->protectedSourcePaths+=referenceSources_;
        QDialog::accept();
    } catch(const std::exception& e){QMessageBox::warning(this,"生成失败",errorText(e));}
}
engineering::panel::Options PanelizationDialog::options() const {
    // Parsed once per interaction: regenerate / fromPanel / outputDocument in the
    // same pass share this cache; every input mutation resets it.
    if(optionsCache_)return *optionsCache_;
    ambiguousSlots_=0;
    engineering::panel::Options o;o.rows=rows_->value();o.columns=columns_->value();o.rotation=rotation_->currentIndex()*90;
    o.independent=layoutMode_->currentIndex()==1;
    if(o.independent)for(int row=0;row<placements_->rowCount();++row){double v[4];for(int col=0;col<4;++col){bool ok=false;auto* cell=placements_->item(row,col);v[col]=cell?cell->text().toDouble(&ok):0;if(!ok||!std::isfinite(v[col]))throw std::runtime_error("PCS 位置表请输入有限数字。");}if(v[2]!=std::floor(v[2])||std::abs(v[2])>36000||v[3]!=std::floor(v[3])||v[3]<0||v[3]>400)throw std::runtime_error("PCS 角度或组合编号无效。");o.placements.append({{v[0],v[1]},int(v[2]),int(v[3])});}
    o.fixedPanel=fixed_->isChecked();o.fitCount=fit_->isChecked();o.panelWidth=width_->value();o.panelHeight=height_->value();
    o.explicitPitch=pitch_->isChecked();o.gapX=o.pitchX=gapX_->value();o.gapY=o.pitchY=gapY_->value();o.rowOffset=offset_->value();o.alternateRows=alternate_->isChecked();o.alternateColumns=alternateColumns_->isChecked();o.minimumGap=minimum_->value();
    o.left=left_->value();o.right=right_->value();o.bottom=bottom_->value();o.top=top_->value();o.rails=rails_->isChecked();o.railWidth=railWidth_->value();o.railClearance=railClearance_->value();
    o.railLeft=railLeft_->isChecked();o.railRight=railRight_->isChecked();o.railTop=railTop_->isChecked();o.railBottom=railBottom_->isChecked();
    o.mirrorX=mirrorX_->isChecked();o.mirrorY=mirrorY_->isChecked();
    o.automaticBridges=autoBridges_->isChecked();o.bridgeWidth=bridgeWidth_->value();o.tolerance=tolerance_->value();o.precision=precision_->value();
    o.bridgeWaist=bridgeWaist_->isChecked();
    o.frameRadius=frameRadius_->value();
    o.auxAutoAvoid=auxAvoid_->isChecked();
    for(int row=0;row<aux_->rowCount();++row) {
        auto* type=qobject_cast<QComboBox*>(aux_->cellWidget(row,0));int kind=type?type->currentIndex():0;
        double values[3];for(int col=0;col<3;++col){bool ok=false;auto* item=aux_->item(row,col+1);values[col]=item?item->text().toDouble(&ok):0;
            if(!ok||!std::isfinite(values[col]))throw std::runtime_error("辅助图形坐标 / 尺寸请输入有效数字。");}
        if(values[2]<=0)throw std::runtime_error("辅助图形半径 / 方块边长必须大于 0。");
        o.aux.append({static_cast<engineering::panel::AuxFeature::Kind>(kind),{values[0],values[1]},values[2]});
    }
    // Internal slots are the *other* confirmed loops fully inside the chosen
    // outer contour. They belong to the same PCS and repeat with every placement.
    if(innerSlots_->isChecked()&&contours_->currentIndex()>=0&&contours_->currentIndex()<candidates_.size()) {
        const auto& outer=candidates_[contours_->currentIndex()];auto outerBox=contour::bounds(outer);
        QVector<Entity> accepted;int contained=0;QVector<QRectF> candBoxes;
        QVector<QPainterPath> regions;
        const auto outerRegion=contour::region(outer,o.tolerance);
        for(int i=0;i<candidates_.size();++i) {
            if(i==contours_->currentIndex())continue;
            const auto& other=candidates_[i];if(other.readOnly||other.area()>=outer.area())continue;
            auto box=contour::bounds(other);
            // A same-position superseded outline is not a slot: require a real
            // inset on every side and a clearly smaller enclosed area.
            constexpr double inset=0.05;
            if(box.left()>=outerBox.left()+inset&&box.right()<=outerBox.right()-inset
               &&box.top()>=outerBox.top()+inset&&box.bottom()<=outerBox.bottom()-inset
               &&other.area()<=outer.area()*0.25&&box.width()>0&&box.height()>0) {
                const auto region=contour::region(other,o.tolerance);
                // Graph recognition can report faces inside another candidate
                // (e.g. a slot and its subdivided faces). Retain one physical loop.
                if(!outerRegion.contains(region))continue;
                bool redundant=false;
                for(qsizetype j=0;j<regions.size();++j){
                    if(regions[j].contains(region)){redundant=true;break;}
                    if(!automaticCandidates_)continue;
                    if(geo::boxGap(box,contour::bounds(accepted[j]))>2*o.tolerance)continue;
                    const auto separation=measure::gap(accepted[j],other);
                    if(regions[j].intersects(region)||(separation&&separation->edgeDistance<=2*o.tolerance)){
                        // Automatic face detection can return adjacent faces from
                        // overlapping front/back projections. Keep the first face
                        // for planning and require review before manufacturing output.
                        ++ambiguousSlots_;redundant=true;break;
                    }
                }
                if(redundant)continue;
                ++contained;candBoxes.append(box);
                if(accepted.size()<24){accepted.append(other);regions.append(region);}
            }
        }
        // A finished panel / drawing frame contains MANY mutually congruent
        // PCS-sized loops; a single PCS merely has varied-size holes / slots.
        // Only refuse when the contained loops repeat congruently (panel) or
        // exceed the per-PCS slot budget.
        int maxCongruent=0;
        for(int a=0;a<candBoxes.size();++a){int c=0;
            for(int b=0;b<candBoxes.size();++b)
                if(std::abs(candBoxes[a].width()-candBoxes[b].width())<=0.05&&std::abs(candBoxes[a].height()-candBoxes[b].height())<=0.05)++c;
            maxCongruent=std::max(maxCongruent,c);}
        if(maxCongruent>=12)throw std::runtime_error(QString("所选外形内部有 %1 个全等重复单元，更像拼版图或图框而不是单 PCS。请在画布框选单 PCS 区域后重新确认外轮廓，或关闭内部槽选项。").arg(maxCongruent).toUtf8().constData());
        if(contained>24)throw std::runtime_error(QString("所选外形内部闭合轮廓过多（%1 个，上限 24）。请框选单 PCS 区域或关闭内部槽选项。").arg(contained).toUtf8().constData());
        o.innerContours=accepted;
    }
    for(int row=0;row<bridges_->rowCount();++row){double values[5];for(int col=0;col<5;++col){bool ok=false;auto* item=bridges_->item(row,col);values[col]=item?item->text().toDouble(&ok):0;if(!ok||!std::isfinite(values[col]))throw std::runtime_error("连接筋表格请输入有效数字。");}o.bridges.append({{values[0],values[1]},{values[2],values[3]},values[4]});}
    // Remaining original geometry for the reference layer. A stroke whose every
    // vertex already sits on the confirmed outline or on an accepted slot is
    // that outline, not artwork, so the cutting contour is never duplicated.
    if(artwork_->isChecked()&&contours_->currentIndex()>=0&&contours_->currentIndex()<candidates_.size()&&!selectionGeometry_.isEmpty()) {
        const auto& outer=candidates_[contours_->currentIndex()];auto outerBox=contour::bounds(outer);
        constexpr double eps=0.002;
        // Quantised bucket hash instead of scanning every outline vertex for each
        // artwork point (was O(artwork x outline points) per spin-box interaction).
        // |q-p|<eps on both axes implies bucket indices differ by at most 1, so the
        // 3x3 neighbourhood is exactly equivalent to the old linear scan.
        QHash<QPair<qint64,qint64>,QVector<QPointF>> sharedBuckets;
        auto remember=[&](QPointF q){sharedBuckets[qMakePair(qint64(std::floor(q.x()/eps)),qint64(std::floor(q.y()/eps)))].append(q);};
        for(const auto& q:outer.points)remember(q);
        for(const auto& s:o.innerContours)for(const auto& q:s.points)remember(q);
        auto shared=[&](QPointF p){
            auto x=qint64(std::floor(p.x()/eps)),y=qint64(std::floor(p.y()/eps));
            for(int dx=-1;dx<=1;++dx)for(int dy=-1;dy<=1;++dy)for(const auto& q:sharedBuckets.value(qMakePair(x+dx,y+dy)))
                if(std::abs(q.x()-p.x())<eps&&std::abs(q.y()-p.y())<eps)return true;
            return false;};
        auto sameLoop=[&](const Entity& e){for(const auto& s:o.innerContours) {
            auto a=contour::bounds(e),b=contour::bounds(s);
            if(a.topLeft()==b.topLeft()&&a.bottomRight()==b.bottomRight()&&e.points.size()==s.points.size()
               &&std::abs(e.area()-s.area())<eps*std::max(1.,a.width()*a.height()))return true;}
            return false;};
        for(const auto& e:selectionGeometry_) {
            if(e.points.isEmpty()||!std::isfinite(e.area()))continue;
            // Entity::bounds covers ellipse and arc extrema that the contour
            // helper deliberately refuses, because artwork is reference only.
            auto b=e.bounds();
            if(!outerBox.adjusted(-0.01,-0.01,0.01,0.01).contains(b))continue;
            if(sameLoop(e))continue;
            bool allShared=true;for(const auto& p:e.points)if(!shared(p)){allShared=false;break;}
            if(allShared)continue;
            Entity copy=e;copy.id=0;copy.sourceKey.clear();copy.sourceAttributes.clear();copy.color={};copy.widths.clear();copy.constantWidth=0;
            o.sourceArtwork.append(copy);
            if(o.sourceArtwork.size()>20000)throw std::runtime_error("阵列原图图形超过 20000 个，请关闭“阵列原图全部图形”或缩小选区。");
        }
    }
    optionsCache_=o;
    return o;
}
void PanelizationDialog::scheduleRegenerate() {
    optionsCache_.reset();
    if(refreshing_)return;
    if(autoSetBusy_&&autoSetCancelled_)autoSetCancelled_->store(true);
    // Cheap invalidation is immediate (stale comparison results must disappear
    // on the first input change); only the heavy geometry generation is debounced.
    pairResultReady_=false;
    invalidateModeComparison();
    regenerateTimer_->start();
}
void PanelizationDialog::flushRegenerate() {
    if(regenerateTimer_&&regenerateTimer_->isActive()){regenerateTimer_->stop();regenerate();}
}
void PanelizationDialog::regenerate() {
    if(refreshing_)return;
    if(autoSetBusy_&&autoSetCancelled_)autoSetCancelled_->store(true);
    if(regenerateTimer_)regenerateTimer_->stop();
    optionsCache_.reset();
    pairResultReady_=false;
    invalidateModeComparison();
    if(optimizing_&&optimizeCancelled_)optimizeCancelled_->store(true);
    result_.reset();generated_.reset();
    if(contours_->currentIndex()<0||contours_->currentIndex()>=candidates_.size()){generate_->setEnabled(false);if(material_)material_->setCurrentSet(std::nullopt);updatePanelUtilization();return;}
    // Splines that could not join the recognition are a hard stop when their own
    // extent lies outside the chosen loop: that candidate is a slot or a partial
    // outline, and panelizing it would silently produce the wrong drawing.
    if(contourIncomplete()) {
        generate_->setEnabled(false);*preview_->document=Document{};preview_->synchronize();status_->setText(incompleteContourMessage());if(material_)material_->setCurrentSet(std::nullopt);updatePanelUtilization();return;
    }
    try {
        auto o=options();rows_->setEnabled(!o.fitCount&&!o.independent);columns_->setEnabled(!o.fitCount&&!o.independent);fit_->setEnabled(!o.independent);pitch_->setEnabled(!o.independent);rotation_->setEnabled(!o.independent);alternate_->setEnabled(!o.independent);alternateColumns_->setEnabled(!o.independent);gapX_->setEnabled(!o.independent);gapY_->setEnabled(!o.independent);offset_->setEnabled(!o.independent);placements_->setEnabled(o.independent);width_->setEnabled(o.fixedPanel);height_->setEnabled(o.fixedPanel);
        result_=engineering::panel::generate(candidates_[contours_->currentIndex()],o);generate_->setEnabled(true);
        // regenerate() itself is debounced for input edits; explicit actions run it
        // immediately, so the preview document is built right here.
        updatePreview();
        auto& r=*result_;status_->setText(QString("PCS %1 × %2 mm ｜ ARRAY %3 × %4 mm ｜ SET %5 × %6 mm ｜ %7 行 × %8 列 = %9 PCS ｜ 最小净距 %10 mm ｜ PCS面积/SET外形 %11%%12")
            .arg(value(r.pcsBounds.width(),6),value(r.pcsBounds.height(),6),value(r.arrayBounds.width(),6),value(r.arrayBounds.height(),6),value(r.panelBounds.width(),6),value(r.panelBounds.height(),6))
            .arg(r.rows).arg(r.columns).arg(r.pcs.size()).arg(value(r.minimumGap,6),value(r.utilization,2),r.warnings.isEmpty()?QString():QString("\n%1").arg(r.warnings.join("\n"))));
        if(!o.innerContours.isEmpty())status_->setText(status_->text()+QString("\n已带入 %1 条内部闭合槽 / 窗口，随每个 PCS 重复并在融合图中扣除。").arg(o.innerContours.size()));
        if(!o.aux.isEmpty())status_->setText(status_->text()+QString("\n已校验 %1 个辅助图形（定位孔 / 标记孔 / 白油方块），实测最小净距 %2 mm%3。").arg(result_->aux.size()).arg(value(result_->auxMinimumGap,3))
            .arg(result_->auxMoved.isEmpty()?QString(""):QString("，其中 %1 个已自动就近避让").arg(result_->auxMoved.size())));
        if(o.frameRadius>0&&!o.rails)status_->setText(status_->text()+QString(" SET 外框圆角 R%1。").arg(value(o.frameRadius,3)));
        if(!stitchedGaps_.isEmpty()) {
            QString list;for(int i=0;i<std::min<qsizetype>(4,stitchedGaps_.size());++i)
                list+=QString("  (%1, %2)→(%3, %4) %5 mm").arg(value(stitchedGaps_[i].first.x(),3)).arg(value(stitchedGaps_[i].first.y(),3))
                     .arg(value(stitchedGaps_[i].second.x(),3)).arg(value(stitchedGaps_[i].second.y(),3))
                     .arg(value(geo::length(stitchedGaps_[i].first,stitchedGaps_[i].second),3));
            status_->setText(status_->text()+QString("\n已缝合 %1 条断口（原图缺线段，坐标 %2%3），请核对凹口是否为真实外形。")
                .arg(stitchedGaps_.size()).arg(list).arg(stitchedGaps_.size()>4?QString(" 等 %1 条").arg(stitchedGaps_.size()):QString()));
        }
        if(o.mirrorX||o.mirrorY)status_->setText(status_->text()+QString("\n已按 %1 镜像排布：镜像会反转制造方向，必须经工程确认后才能投产。")
            .arg(o.mirrorX&&o.mirrorY?"左右 + 上下":o.mirrorX?"左右":"上下"));
        if(!recognitionNote_.isEmpty())status_->setText(status_->text()+"\n"+recognitionNote_);
        if(o.rails&&!(o.railLeft&&o.railRight&&o.railTop&&o.railBottom)) {
            QStringList sides;
            if(o.railLeft)sides<<"左";
            if(o.railRight)sides<<"右";
            if(o.railBottom)sides<<"下";
            if(o.railTop)sides<<"上";
            status_->setText(status_->text()+QString("\n工艺边仅生成 %1 边；未勾选的边不再要求预留覆盖工艺边宽 + 净距。").arg(sides.join('/')));
        }
        if(o.independent)status_->setText(QString("独立异形排布：%1 PCS ｜ SET %2 × %3 mm ｜ 最小净距 %4 mm ｜ 外轮廓面积利用率 %5%\n%6").arg(r.pcs.size()).arg(value(r.panelBounds.width(),6),value(r.panelBounds.height(),6),value(r.minimumGap,6),value(r.utilization,2),r.warnings.join("\n")));
        if(ambiguousSlots_)status_->setText(status_->text()+QString("\n已排除 %1 个相接或重叠的内部槽候选；输出前请核对原图。").arg(ambiguousSlots_));
        if(material_)material_->setCurrentSet(fpc::fromPanel("当前 SET",r,options()));
    } catch(const std::exception& e){result_.reset();generate_->setEnabled(false);*preview_->document=Document{};preview_->synchronize();status_->setText(errorText(e));if(material_)material_->setCurrentSet(std::nullopt);}
    updatePanelUtilization();
}
Document PanelizationDialog::outputDocument() {
    flushRegenerate();
    if(generated_)return *generated_;
    if(!result_)throw std::runtime_error("没有有效拼版。");
    auto* visual=findChild<QCheckBox*>("panelOutputVisualOffset");auto* distance=findChild<QDoubleSpinBox*>("panelPreviewOffsetDistance");
    double offset=visual&&visual->isChecked()&&distance?distance->value():0;
    bool arrayArtwork=artwork_&&artwork_->isChecked();
    auto output=engineering::panel::drawing(*result_,options(),content_->currentIndex()==1,dimensions_->isChecked(),reference_->isChecked(),offset,arrayArtwork,dimOffsets_);
    if(arrayArtwork&&output.entities.size()>200000)throw std::runtime_error("阵列原图后输出实体过多，请关闭“阵列原图全部图形”或减少 PCS 数量。");
    output.protectedSourcePaths=original_.protectedSourcePaths;if(!original_.path.isEmpty())output.protectedSourcePaths.append(original_.path);output.protectedSourcePaths+=referenceSources_;return output;
}
void PanelizationDialog::updatePreview() {
    if(!result_)return;
    Document document;
    try{document=outputDocument();}catch(const std::exception& e){status_->setText(status_->text()+"\n输出参考线无法生成："+errorText(e));return;}
    auto* enabled=findChild<QCheckBox*>("panelPreviewOffsetEnabled");auto* exported=findChild<QCheckBox*>("panelOutputVisualOffset");auto* distance=findChild<QDoubleSpinBox*>("panelPreviewOffsetDistance");
    auto* markerEnabled=findChild<QCheckBox*>("panelPreviewMarkerEnabled");
    if(((enabled&&enabled->isChecked())||(markerEnabled&&markerEnabled->isChecked()))&&distance){try{
        constexpr qint64 maxVertices=200000; qint64 total=0;
        auto base=contour::previewOuterOffset(result_->source,distance->value(),tolerance_->value());
        QVector<Entity> markers;if(markerEnabled&&markerEnabled->isChecked())markers=contour::previewOffsetMarkers(result_->source,base.first(),distance->value(),tolerance_->value());
        document.layers.insert("PANEL_OFFSET_PREVIEW",Layer{"PANEL_OFFSET_PREVIEW",QColor("#ff9b52")});
        document.layers.insert("PANEL_GUIDE_PREVIEW",Layer{"PANEL_GUIDE_PREVIEW",QColor("#ffce73")});
        auto current=options();
        // Clip the offset preview against neighbouring PCS material + clearance
        // so interlocked pairs never show crossing reference lines.
        QPainterPath all;for(const auto& reg:result_->regions)all=all.united(reg);
        auto dilatedAll=contour::dilateRegion(all,minimum_->value());
        for(int i=0;i<result_->pcs.size();++i){const auto& pcs=result_->pcs[i];auto original=result_->source;int angle=current.rotation;
            if(current.independent)angle=current.placements[i].rotation;
            else {int row=i/result_->columns,col=i%result_->columns;if((current.alternateRows&&(row%2))!=(current.alternateColumns&&(col%2)))angle+=180;}
            auto rotated=original;rotated.rotate({},angle);auto delta=contour::bounds(pcs).topLeft()-contour::bounds(rotated).topLeft();
            if(enabled&&enabled->isChecked()&&(!exported||!exported->isChecked())){
                QVector<Entity> placed;for(auto outline:base){outline.rotate({},angle);outline.translate(delta);placed.append(outline);}
                auto exclusion=dilatedAll.subtracted(contour::dilateRegion(result_->regions[i],minimum_->value()));
                auto clipped=contour::clipOffsetByExclusion(placed,exclusion,result_->regions,tolerance_->value());
                for(auto outline:clipped){outline.id=0;outline.layer="PANEL_OFFSET_PREVIEW";outline.readOnly=true;total+=outline.points.size();if(total>maxVertices)throw std::runtime_error("外偏置预览超过顶点预算。");document.load(outline);}
            }
            for(auto line:markers){line.rotate({},angle);line.translate(delta);line.id=0;line.layer="PANEL_GUIDE_PREVIEW";line.readOnly=true;total+=line.points.size();if(total>maxVertices)throw std::runtime_error("预览短线超过顶点预算。");document.load(line);}
        }
    }catch(const std::exception& e){status_->setText(status_->text()+"\n外偏置参考线未显示："+errorText(e));}}
    auto* panelCanvas=static_cast<PanelCanvas*>(preview_);panelCanvas->bridgeHandles=result_->bridgeDefinitions;
    *preview_->document=std::move(document);applyPreviewDisplay();if(panelCanvas->autoFit)preview_->fitDrawing();
}
void PanelizationDialog::applyPreviewDisplay() {
    if(!preview_||!preview_->document)return;
    const QVector<QPair<QString,QStringList>> groups={
        {"panelMaskPcs",{"PANEL_PCS","PANEL_FUSED"}},
        {"panelMaskRail",{"PANEL_RAIL","PANEL_FRAME"}},
        {"panelMaskSlot",{"PANEL_SLOT"}},
        {"panelMaskBridge",{"PANEL_BRIDGE"}}};
    for(const auto& g:groups){
        auto* box=findChild<QCheckBox*>(g.first);
        QString colorName=g.first;colorName.replace("Mask","Color");
        auto* btn=findChild<QPushButton*>(colorName);
        bool show=!box||box->isChecked();
        QColor c=btn?btn->property("color").value<QColor>():QColor();
        for(const auto& layer:g.second)if(preview_->document->layers.contains(layer)){
            auto& l=preview_->document->layers[layer];l.visible=show;if(c.isValid())l.color=c;
        }
    }
    preview_->synchronize();preview_->update();
}
void PanelizationDialog::editSuggestedBridges() {
    if(!result_||optimizing_||!autoBridges_->isChecked())return;
    auto list=result_->bridgeDefinitions;refreshing_=true;bridges_->setRowCount(0);
    for(const auto& b:list)addBridge(b);
    autoBridges_->setChecked(false);refreshing_=false;regenerate();
}
void PanelizationDialog::moveBridge(int index,int handle,QPointF delta) {
    if(optimizing_||!geo::finite(delta)||geo::length({},delta)<1e-9)return;
    flushRegenerate();
    auto before=options().bridges;if(index<0||index>=before.size())return;
    auto after=before;if(handle!=1)after[index].a+=delta;if(handle!=0)after[index].b+=delta;
    auto replace=[this](const QVector<engineering::panel::Bridge>& list){refreshing_=true;bridges_->setRowCount(0);for(const auto& b:list)addBridge(b);refreshing_=false;regenerate();};
    replace(after);
    if(!result_){auto error=status_->text();replace(before);status_->setText("筋移动已撤回："+error);return;}
    bridgeUndo_.append(before);if(bridgeUndo_.size()>50)bridgeUndo_.removeFirst();
    status_->setText("连接筋位置已更新，已复核 SET 边界、实际材料端点及孔槽 / 辅助图形净距。连接强度与铜层须工程确认。\n"+status_->text());
}
void PanelizationDialog::moveRail(int side,QPointF delta) {
    if(optimizing_||!result_)return;
    flushRegenerate();
    double old=railWidth_->value();double next=old;
    if(side==0)next=old+delta.x();else if(side==1)next=old-delta.x();else if(side==2)next=old+delta.y();else next=old-delta.y();
    next=std::max(0.001,next);
    if(std::abs(next-old)<1e-9)return;
    railWidth_->setValue(next);
    flushRegenerate();
    if(!result_){railWidth_->setValue(old);flushRegenerate();status_->setText("工艺边调整已撤回："+status_->text());return;}
    status_->setText(QString("工艺边宽已调整为 %1 mm；PCS 到工艺边净距与四边预留已重新校验。连接强度须工程确认。").arg(value(next,3)));
}
void PanelizationDialog::moveDimension(int code,QPointF delta) {
    if(optimizing_||!result_)return;
    int group=code/2;bool vertical=code%2;
    auto b=result_->panelBounds;double h=std::clamp(std::min(b.width(),b.height())/30,1.2,3.0);
    double base=group==0?h*3:group==1?h*6:h*10;
    double current=group==0?dimOffsets_.pcs:group==1?dimOffsets_.array:dimOffsets_.set;
    if(current<=0)current=base;
    double contribution=!vertical?-delta.y():(group==0?-delta.x():delta.x());
    double next=std::max(0.5,current+contribution);
    setDimensionOffset(group,next);
    status_->setText("尺寸标注线位置已调整（仅标注摆放，不改变测量值）。");
}
void PanelizationDialog::setDimensionOffset(int group,double mm) {
    if(group<0||group>2)return;
    mm=std::max(0.5,mm);
    if(group==0)dimOffsets_.pcs=mm;else if(group==1)dimOffsets_.array=mm;else dimOffsets_.set=mm;
    updatePreview();
}
void PanelizationDialog::addBridge(engineering::panel::Bridge b) {
    bool previous=refreshing_;refreshing_=true;int row=bridges_->rowCount();bridges_->insertRow(row);double values[]{b.a.x(),b.a.y(),b.b.x(),b.b.y(),b.width};
    for(int col=0;col<5;++col)bridges_->setItem(row,col,new QTableWidgetItem(value(values[col],6)));
    refreshing_=previous;
}
void PanelizationDialog::addAuxFeature(QPointF position,double size,int kind) {
    bool previous=refreshing_;refreshing_=true;int row=aux_->rowCount();aux_->insertRow(row);
    auto* type=new QComboBox;type->addItems({"定位孔","标记孔","白油方块"});type->setCurrentIndex(kind);
    connect(type,&QComboBox::currentIndexChanged,this,[this]{scheduleRegenerate();});
    aux_->setCellWidget(row,0,type);
    QStringList values{value(position.x(),6),value(position.y(),6),value(size,6)};
    for(int col=1;col<=3;++col)aux_->setItem(row,col,new QTableWidgetItem(values[col-1]));
    refreshing_=previous;
}
void PanelizationDialog::addCornerAuxFeatures() {
    double w=fixed_->isChecked()?width_->value():0,h=fixed_->isChecked()?height_->value():0;
    if(w<=0||h<=0){status_->setText("四角定位孔需要启用固定 SET 并输入宽、高。");return;}
    double inset=auxInset_->value(),radius=auxRadius_->value();
    if(inset+radius>w/2||inset+radius>h/2){status_->setText("四角定位孔的内缩加半径超过 SET 短边的一半，请调整参数。");return;}
    refreshing_=true;
    addAuxFeature({inset,inset},radius,0);addAuxFeature({w-inset,inset},radius,0);
    addAuxFeature({inset,h-inset},radius,0);addAuxFeature({w-inset,h-inset},radius,0);
    refreshing_=false;
    regenerate();
}
void PanelizationDialog::exportFiles() {
    if(auto* mode=findChild<QComboBox*>("panelAutoMode");mode&&mode->currentIndex()==0&&!pairResultReady_){QMessageBox::warning(this,"尚未生成对拼","请先点击“生成拼版图”，等待两块正反对拼完成；默认阵列不能作为对拼导出。");return;}
    flushRegenerate();
    if(!result_){QMessageBox::warning(this,"没有有效拼版","请先确认正确外轮廓并修正参数。");return;}
    if(exportWatcher_.isRunning()){QMessageBox::warning(this,"导出进行中","请等待当前导出完成或取消后再试。");return;}
    if(!confirmOutputContour())return;
    QStringList formats;if(dxf_->isChecked())formats<<"dxf";if(pdf_->isChecked())formats<<"pdf";if(dwg_->isChecked())formats<<"dwg";
    if(formats.isEmpty()){QMessageBox::warning(this,"选择格式","请至少选择一种输出格式。");return;}
    auto file=QFileDialog::getSaveFileName(this,"选择输出文件基名（各格式共用）",original_.title+"-panel.dxf","拼版文件 (*.dxf *.pdf *.dwg)");if(file.isEmpty())return;
    QFileInfo info(file);QString base=info.dir().filePath(info.completeBaseName());QStringList destinations;
    Document protectedDocument;protectedDocument.protectedSourcePaths=original_.protectedSourcePaths;if(!original_.path.isEmpty())protectedDocument.protectedSourcePaths.append(original_.path);protectedDocument.protectedSourcePaths+=referenceSources_;
    for(const auto& format:formats){QString path=base+"."+format;try{io::protectSources(protectedDocument,path);}catch(const std::exception& e){QMessageBox::warning(this,"保护原图",errorText(e));return;}destinations.append(path);}
    QStringList existing;for(const auto& path:destinations)if(QFileInfo::exists(path))existing<<path;
    if(!existing.isEmpty()&&QMessageBox::question(this,"确认覆盖输出文件",existing.join("\n"),QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
    try {
        auto document=outputDocument();
        for(const auto& destination:destinations)io::protectSources(document,destination);
        // PDF rendering needs a QWidget surface, so it stays on the GUI thread
        // (fast vector drawing); the slow part — DXF serialization and the ODA
        // subprocess — runs in the worker below with progress and cancellation.
        QByteArray pdfBytes;QStringList renderWarnings;
        if(formats.contains("pdf")) {
            QTemporaryDir temp;if(!temp.isValid())throw std::runtime_error("无法创建 PDF 临时目录。");
            auto temporary=temp.filePath("panel.pdf");
            {QPdfWriter writer(temporary);writer.setPageSize(QPageSize(QPageSize::A4));writer.setResolution(300);CadCanvas output(std::make_shared<Document>(document));QPainter painter(&writer);if(!painter.isActive())throw std::runtime_error("无法绘制 PDF。");output.renderDocument(painter,{0,0,double(writer.width()),double(writer.height())},false,&renderWarnings);painter.end();}
            QFile input(temporary);if(!input.open(QIODevice::ReadOnly))throw std::runtime_error("无法读取 PDF 临时文件。");
            pdfBytes=input.readAll();
        }
        exportCancelled_=std::make_shared<std::atomic_bool>(false);auto token=exportCancelled_;
        exportProgress_=new QProgressDialog("正在导出拼版文件…（DWG 转换期间取消将在当前文件完成后生效）","取消",0,formats.size(),this);
        exportProgress_->setWindowModality(Qt::WindowModal);exportProgress_->setMinimumDuration(0);exportProgress_->show();
        connect(exportProgress_,&QProgressDialog::canceled,this,[token]{token->store(true);});
        connect(&exportWatcher_,&QFutureWatcher<ExportJob>::finished,this,[this,renderWarnings]{
            auto job=exportWatcher_.result();
            if(exportProgress_){exportProgress_->deleteLater();exportProgress_=nullptr;}
            for(const auto& warning:renderWarnings)status_->setText(status_->text()+"\n"+warning);
            if(job.cancelled)QMessageBox::information(this,"导出已取消",(job.written.isEmpty()?"没有文件写出。":"已完成：\n"+job.written.join("\n"))+"\n其余格式已取消。");
            else if(!job.error.isEmpty())QMessageBox::warning(this,"输出失败",job.error+(job.written.isEmpty()?"":"\n已完成：\n"+job.written.join("\n")));
            else QMessageBox::information(this,"已导出",job.written.join("\n")+"\nPDF 为适合页面输出，非 1:1。请在供应商 CAD 中复核几何与工艺要求。");
        });
        auto converter=converter_;
        exportWatcher_.setFuture(QtConcurrent::run([document,formats,destinations,pdfBytes,converter,token]{
            ExportJob job;
            try{
                for(int i=0;i<formats.size();++i){
                    if(token->load()){job.cancelled=true;break;}
                    if(formats[i]=="pdf"){
                        QSaveFile output(destinations[i]);output.setDirectWriteFallback(false);
                        if(!output.open(QIODevice::WriteOnly)||output.write(pdfBytes)!=pdfBytes.size()||!output.commit())throw std::runtime_error("PDF 原子保存失败。");
                    } else io::DwgAdapter::save(document,destinations[i],converter);
                    job.written.append(destinations[i]);
                }
            }catch(const std::exception& e){job.error=QString::fromUtf8(e.what());}
            return job;
        }));
    } catch(const std::exception& e){QMessageBox::warning(this,"输出失败",errorText(e));}
}
void PanelizationDialog::cancelExportAndWait() {
    if(!exportWatcher_.isRunning())return;
    if(exportCancelled_)exportCancelled_->store(true);
    // Suppress the completion dialog while the window is closing; the worker
    // still finishes its current file so QSaveFile never leaves a partial output.
    disconnect(&exportWatcher_,nullptr,this,nullptr);
    exportWatcher_.waitForFinished();
    if(exportProgress_){exportProgress_->deleteLater();exportProgress_=nullptr;}
}
void PanelizationDialog::startAutoSetFromPanel() {
    if(optimizing_||autoSetBusy_){status_->setText("搜索进行中，请先取消或等待完成。");return;}
    if(material_&&material_->busy()){status_->setText("材料方案搜索进行中，请先取消或等待完成。");return;}
    int index=contours_->currentIndex();
    if(index<0||index>=candidates_.size()){status_->setText("请先确认单 PCS 闭合外轮廓，再按 Panel 自动计算 SET。");return;}
    if(contourIncomplete()){status_->setText(incompleteContourMessage());return;}
    flushRegenerate();
    engineering::panel::AutoSetOptions o;
    o.panel=QSizeF(panelSetW_->value(),panelSetH_->value());
    o.giftPerAxis=panelSetGift_->value();
    o.panelMargin=panelSetMargin_->value();o.panelGap=panelSetGap_->value();
    o.minimumGap=minimum_->value();o.tolerance=tolerance_->value();
    if(auto* rib=findChild<QDoubleSpinBox*>("panelSetRibWidth"))o.ribWidth=rib->value();
    o.left=left_->value();o.right=right_->value();o.bottom=bottom_->value();o.top=top_->value();
    if(auto* mirror=findChild<QCheckBox*>("panelSetAllowMirror"))o.allowMirror=mirror->isChecked();
    try{o.process=options();}
    catch(const std::exception& e){status_->setText("无法计算 SET："+errorText(e));return;}
    if(!o.process.bridges.isEmpty()){status_->setText("自动计算会改变 PCS 位置，请先清空手动连接筋。");return;}
    o.useProcess=true;
    if(findChild<QCheckBox*>("panelSetCompareCurrent")->isChecked())o.referenceSet={width_->value(),height_->value()};
    auto source=candidates_[index];
    autoSetCancelled_=std::make_shared<std::atomic_bool>(false);auto token=autoSetCancelled_;
    autoSetBusy_=true;
    if(auto* b=findChild<QPushButton*>("panelSetAutoFromPanel"))b->setEnabled(false);
    autoSetCancel_->setEnabled(true);
    status_->setText(QString("按 Panel 自动计算 SET：包络候选 + 真实轮廓搜索（%1）；预算 %2 秒，可取消…")
        .arg(o.allowMirror?"含镜像互扣":"不镜像").arg(o.maxMilliseconds/1000));
    autoSetWatcher_.setFuture(QtConcurrent::run([source,o,token]{return engineering::panel::autoSetFromPanel(source,o,[token]{return token->load();});}));
}
void PanelizationDialog::cancelAutoSetAndWait() {
    if(!autoSetWatcher_.isRunning())return;
    if(autoSetCancelled_)autoSetCancelled_->store(true);
    disconnect(&autoSetWatcher_,nullptr,this,nullptr);
    autoSetWatcher_.waitForFinished();
    autoSetBusy_=false;
    if(auto* b=findChild<QPushButton*>("panelSetAutoFromPanel"))b->setEnabled(true);
    if(autoSetCancel_)autoSetCancel_->setEnabled(false);
}
QString PanelizationDialog::locateReferencePanel() const {
    if(original_.path.isEmpty())return {};
    QFileInfo info(original_.path);
    const QString dir=info.absolutePath();
    QString base=info.completeBaseName();
    QStringList names;
    if(base.endsWith("-origin",Qt::CaseInsensitive))names<<base.left(base.size()-7)+"-panel";
    names<<base+"-panel"<<base+"_panel";
    for(const auto& n:names)for(const auto& ext:{QString(".dxf"),QString(".DXF")}){
        QString p=dir+"/"+n+ext;
        if(QFileInfo::exists(p))return p;
    }
    return {};
}
void PanelizationDialog::startReferenceAuto() {
    if(optimizing_||autoSetBusy_||multiBusy_){status_->setText("搜索进行中，请先取消或等待完成。");return;}
    if(material_&&material_->busy()){status_->setText("材料方案搜索进行中，请先取消或等待完成。");return;}
    flushRegenerate();
    int index=contours_->currentIndex();
    if(index<0||index>=candidates_.size()){status_->setText("请先确认单 PCS 闭合外轮廓。");return;}
    if(contourIncomplete()){status_->setText(incompleteContourMessage());return;}
    const QString ref=locateReferencePanel();
    if(ref.isEmpty()){
        if(auto* t=findChild<QTabWidget*>("panelTabs"))for(int i=0;i<t->count();++i)if(t->tabText(i).contains("多材料")){t->setCurrentIndex(i);break;}
        startMultiMaterialAuto();return;
    }
    try{
        QString msg;
        auto o=engineering::panel::panelGridFromReference(candidates_[index],io::DxfAdapter::read(ref),&msg);
        const QString abs=QFileInfo(ref).absoluteFilePath();
        if(!referenceSources_.contains(abs))referenceSources_.append(abs);
        if(material_)material_->protectSource(abs);
        engineering::fpc::SetSpec set;set.options=o;applyMaterial(set);
        if(auto* t=findChild<QTabWidget*>("panelTabs"))t->setCurrentIndex(1);
        if(result_){status_->setText(msg+"\n已按参考拼版 "+QFileInfo(ref).fileName()+" 自动应用（含工艺边 / 连接筋）；可拖动 PCS / 连接筋 / 工艺边 / 尺寸线微调。打开“排版方案比较”可见多种拼版方式。");autoSavePanel();}
        else status_->setText(msg+"\n应用后校验未通过："+status_->text());
    }catch(const std::exception& e){
        status_->setText("按参考拼版不可用（"+errorText(e)+"），改用多材料自动拼版。");
        if(auto* t=findChild<QTabWidget*>("panelTabs"))for(int i=0;i<t->count();++i)if(t->tabText(i).contains("多材料")){t->setCurrentIndex(i);break;}
        startMultiMaterialAuto();
    }
}
void PanelizationDialog::autoSavePanel() {
    if(!result_||original_.path.isEmpty())return;
    QFileInfo info(original_.path);
    const QString out=info.absolutePath()+"/"+info.completeBaseName()+"-auto-panel.dxf";
    try{
        auto doc=outputDocument();
        io::protectSources(doc,out);
        io::DxfAdapter::write(doc,out);
        status_->setText(status_->text()+"\n已自动输出拼版文件："+out);
    }catch(const std::exception& e){status_->setText(status_->text()+"\n自动输出拼版文件失败："+errorText(e));}
}
void PanelizationDialog::startMultiMaterialAuto() {
    if(multiBusy_||optimizing_||autoSetBusy_){multiStatus_->setText("搜索进行中，请先取消或等待完成。");return;}
    if(material_&&material_->busy()){multiStatus_->setText("材料方案搜索进行中，请先取消或等待完成。");return;}
    flushRegenerate();
    int index=contours_->currentIndex();
    if(index<0||index>=candidates_.size()){multiStatus_->setText("请先确认单 PCS 闭合外轮廓。");return;}
    if(contourIncomplete()){multiStatus_->setText(incompleteContourMessage());return;}
    engineering::panel::AutoSetOptions o;
    o.giftPerAxis=panelSetGift_->value();o.panelMargin=panelSetMargin_->value();o.panelGap=panelSetGap_->value();
    o.minimumGap=minimum_->value();o.tolerance=tolerance_->value();
    if(auto* rib=findChild<QDoubleSpinBox*>("panelSetRibWidth"))o.ribWidth=rib->value();
    o.left=left_->value();o.right=right_->value();o.bottom=bottom_->value();o.top=top_->value();
    if(auto* mirror=findChild<QCheckBox*>("panelSetAllowMirror"))o.allowMirror=mirror->isChecked();
    o.allowRotate=nestQuarter_->isChecked();
    if(auto* reg=findChild<QCheckBox*>("panelMultiRegular"))o.regularOnly=reg->isChecked();
    try{o.process=options();}catch(const std::exception& e){multiStatus_->setText("无法计算："+errorText(e));return;}
    if(!o.process.bridges.isEmpty()){multiStatus_->setText("自动拼版会改变 PCS 位置，请先清空手动连接筋。");return;}
    o.useProcess=true;
    QVector<QSizeF> panels;for(const auto& e:wpnlExamples())panels.append(QSizeF(e.widthInch*25.4,e.heightInch*25.4));
    multiSource_=candidates_[index];
    multiCancelled_=std::make_shared<std::atomic_bool>(false);auto token=multiCancelled_;
    multiBusy_=true;multiApply_->setEnabled(false);
    if(auto* b=findChild<QPushButton*>("panelMultiRun"))b->setEnabled(false);
    if(auto* c=findChild<QPushButton*>("panelMultiCancel"))c->setEnabled(true);
    multiStatus_->setText(QString("正在对 %1 个有效材料尺寸做真实轮廓异形嵌套（总 PCS 优先）；可取消…").arg(panels.size()));
    auto source=multiSource_;
    multiWatcher_.setFuture(QtConcurrent::run([source,o,panels,token]{return engineering::panel::autoSetAcrossPanels(source,o,panels,[token]{return token->load();});}));
}
void PanelizationDialog::cancelMultiMaterialAndWait() {
    if(!multiWatcher_.isRunning())return;
    if(multiCancelled_)multiCancelled_->store(true);
    disconnect(&multiWatcher_,nullptr,this,nullptr);
    multiWatcher_.waitForFinished();multiBusy_=false;
    if(auto* b=findChild<QPushButton*>("panelMultiRun"))b->setEnabled(true);
    if(auto* c=findChild<QPushButton*>("panelMultiCancel"))c->setEnabled(false);
}
void PanelizationDialog::showMultiPreview(int row) {
    if(!multiPreview_)return;
    if(row<0||row>=multiData_.size()||multiData_[row].totalPcs<=0){*multiPreview_->document=Document{};multiPreview_->synchronize();return;}
    try{auto r=engineering::panel::generate(multiSource_,multiData_[row].options);
        *multiPreview_->document=engineering::panel::drawing(r,multiData_[row].options,false,true,false,0,false);
        multiPreview_->synchronize();static_cast<PanelCanvas*>(multiPreview_)->autoFit=true;multiPreview_->fitDrawing();
    }catch(const std::exception& e){*multiPreview_->document=Document{};multiPreview_->synchronize();multiStatus_->setText("预览失败："+errorText(e));}
}
void PanelizationDialog::applyMultiMaterial(int row) {
    if(row<0||row>=multiData_.size()||multiData_[row].totalPcs<=0)return;
    engineering::fpc::SetSpec set;set.options=multiData_[row].options;
    applyMaterial(set);
    tabs_->setCurrentIndex(1);
    if(result_)multiStatus_->setText(QString("已应用材料 %1 × %2 mm：Array(SET) %3 × %4 mm，%5 PCS/SET × %6 SET = %7 PCS。可在预览中拖动 PCS / 连接筋 / 工艺边 / 尺寸线调整。")
        .arg(value(multiData_[row].panel.width(),2),value(multiData_[row].panel.height(),2))
        .arg(value(multiData_[row].setSize.width(),3),value(multiData_[row].setSize.height(),3))
        .arg(multiData_[row].pcsPerSet).arg(multiData_[row].setsPerPanel).arg(multiData_[row].totalPcs));
    else multiStatus_->setText("应用后校验未通过："+status_->text());
}
void PanelizationDialog::updatePanelUtilization() {
    if(!panelUtilization_||!panelSetW_||!panelSetH_)return;
    diagramsDirty_=true;
    updateLayoutDiagram();
    double gift=panelSetGift_?panelSetGift_->value():0;
    double panelW=panelSetW_->value()-gift,panelH=panelSetH_->value()-gift;
    double margin=panelSetMargin_->value(),gap=panelSetGap_->value();
    double workW=panelW-2*margin,workH=panelH-2*margin;
    if(!result_||workW<=0||workH<=0){panelUtilization_->setText("Panel 利用率：尚无有效 SET 或 Panel 有效工作区为空。");return;}
    const auto size=result_->panelBounds.size();
    const auto fit=engineering::panel::panelSetFit({panelSetW_->value(),panelSetH_->value()},gift,margin,gap,size);
    panelUtilization_->setText(QString("Panel 名义 %1 × %2 mm，赠送边 %3 mm/轴 → 有效 %4 × %5 mm：可放 %6 个 SET，合计 %7 PCS/Panel，SET 面积 %8 mm²\n利用率 = SET 数量 × SET 面积 / Panel 有效面积 = %9")
        .arg(value(panelSetW_->value(),2),value(panelSetH_->value(),2),value(gift,3))
        .arg(value(panelW,3),value(panelH,3)).arg(fit.count).arg(fit.count*result_->pcs.size())
        .arg(value(size.width()*size.height(),2))
        .arg(percentage(fit.utilization)));
}

void PanelizationDialog::updateLayoutDiagram() {
    if(!arrayDiagram_||!panelDiagram_)return;
    auto* page=tabs_->currentWidget();
    if(!page||(!page->isAncestorOf(arrayDiagram_)&&!page->isAncestorOf(panelDiagram_)))return;
    // If switching to a diagram while an edit is pending, regeneration will
    // publish it again using the current parameters.
    if(regenerateTimer_&&regenerateTimer_->isActive())flushRegenerate();
    if(!diagramsDirty_)return;
    diagramsDirty_=false;

    auto rectangle=[](Document& drawing,QRectF box,const QString& layer){
        Entity outline;outline.kind=Kind::Rectangle;outline.closed=true;outline.readOnly=true;
        outline.layer=layer;outline.points={box.topLeft(),box.topRight(),box.bottomRight(),box.bottomLeft()};
        drawing.load(std::move(outline));
    };
    auto display=[](CadCanvas* canvas,Document drawing){
        *canvas->document=std::move(drawing);
        canvas->synchronize();
        if(static_cast<PanelCanvas*>(canvas)->autoFit)canvas->fitDrawing();
    };
    auto sizeText=[](QSizeF size){return QString("%1 × %2 mm").arg(value(size.width(),3),value(size.height(),3));};

    Document array,panel;
    array.units=panel.units=4;
    array.layers.insert("ARRAY_SET_FRAME",Layer{"ARRAY_SET_FRAME",QColor("#ffce73")});
    array.layers.insert("ARRAY_PCS_BOUNDS",Layer{"ARRAY_PCS_BOUNDS",QColor("#8196a6")});
    array.layers.insert("ARRAY_PCS",Layer{"ARRAY_PCS",QColor("#56d9bd")});
    array.layers.insert("ARRAY_SLOT",Layer{"ARRAY_SLOT",QColor("#a78bfa")});
    panel.layers.insert("PANEL_EFFECTIVE",Layer{"PANEL_EFFECTIVE",QColor("#8fc8e8")});
    panel.layers.insert("PANEL_WORK_AREA",Layer{"PANEL_WORK_AREA",QColor("#8196a6")});
    panel.layers.insert("PANEL_SET_CELL",Layer{"PANEL_SET_CELL",QColor("#ffce73")});
    panel.layers.insert("PANEL_DIAGRAM_PCS",Layer{"PANEL_DIAGRAM_PCS",QColor("#56d9bd")});

    if(!result_){
        arrayDiagramSummary_->setText("暂无有效 Array。请先确认单 PCS 闭合外轮廓与原图单位，再计算 SET。");
        panelDiagramSummary_->setText("暂无有效 SET，无法绘制 Panel 排布。");
        display(arrayDiagram_,std::move(array));display(panelDiagram_,std::move(panel));
        return;
    }

    const auto& result=*result_;
    const auto setSize=result.panelBounds.size();
    auto arrayFrame=result.frame;arrayFrame.layer="ARRAY_SET_FRAME";arrayFrame.readOnly=true;
    array.load(std::move(arrayFrame));
    rectangle(array,result.arrayBounds,"ARRAY_PCS_BOUNDS");
    for(auto piece:result.pcs){piece.layer="ARRAY_PCS";piece.readOnly=true;array.load(std::move(piece));}
    for(const auto& group:result.inners)for(auto slot:group){slot.layer="ARRAY_SLOT";slot.readOnly=true;array.load(std::move(slot));}
    arrayDiagramSummary_->setText(QString("Array 示意（非加工图）｜SET 外框 %1｜PCS 阵列外包 %2｜%3 PCS / SET\n单 PCS %4（原图按 %5 解释）")
        .arg(sizeText(setSize),sizeText(result.arrayBounds.size())).arg(result.pcs.size())
        .arg(sizeText(result.pcsBounds.size()),original_.unitName()));

    const QSizeF nominal(panelSetW_->value(),panelSetH_->value());
    const double gift=panelSetGift_->value(),margin=panelSetMargin_->value(),gap=panelSetGap_->value();
    const QSizeF effective(nominal.width()-gift,nominal.height()-gift);
    const QSizeF work(effective.width()-2*margin,effective.height()-2*margin);
    if(effective.width()>0&&effective.height()>0)rectangle(panel,{{0,0},effective},"PANEL_EFFECTIVE");
    if(work.width()>0&&work.height()>0)rectangle(panel,{{margin,margin},work},"PANEL_WORK_AREA");
    const auto fit=engineering::panel::panelSetFit(nominal,gift,margin,gap,setSize);
    if(fit.count==0){
        panelDiagramSummary_->setText("当前 Panel 有效工作区放不下一个 Array。请核对 Panel 尺寸、赠送边、预留或 SET 宽高。");
    }else{
        auto oriented=setSize;if(fit.rotation)oriented.transpose();
        const double pitchX=oriented.width()+gap,pitchY=oriented.height()+gap;
        constexpr qint64 maxCells=400;
        qsizetype pcsVertices=0;
        for(const auto& piece:result.pcs)pcsVertices+=piece.points.size();
        const bool showPieces=fit.count<=maxCells&&fit.count*result.pcs.size()<=2000&&fit.count*pcsVertices<=200000;
        if(fit.count<=maxCells){
            QVector<Entity> pieces;
            if(showPieces)for(auto piece:result.pcs){
                if(fit.rotation){piece.rotate({},90);piece.translate({setSize.height(),0});}
                piece.layer="PANEL_DIAGRAM_PCS";piece.readOnly=true;pieces.append(std::move(piece));
            }
            for(qint64 row=0;row<fit.rows;++row)for(qint64 col=0;col<fit.columns;++col){
                const QPointF origin(margin+col*pitchX,margin+row*pitchY);
                rectangle(panel,{origin,oriented},"PANEL_SET_CELL");
                for(auto piece:pieces){piece.translate(origin);panel.load(std::move(piece));}
            }
        }else{
            rectangle(panel,QRectF(margin,margin,fit.columns*pitchX-gap,fit.rows*pitchY-gap),"PANEL_SET_CELL");
        }
        QString summary=QString("Panel 排布示意（非加工图）｜有效尺寸 %1｜单个 SET %8\n%2 行 × %3 列 = %4 个 Array｜Array 方向 %5°｜%6 PCS / Panel｜利用率 %7")
            .arg(sizeText(effective)).arg(fit.rows).arg(fit.columns).arg(fit.count).arg(fit.rotation)
            .arg(fit.count*result.pcs.size()).arg(percentage(fit.utilization),sizeText(setSize));
        if(fit.count>maxCells)summary+="\n数量较多，仅绘制全部 Array 的阵列包络。";
        else if(!showPieces)summary+="\n仅绘制各 Array 外框。";
        panelDiagramSummary_->setText(summary);
    }
    display(arrayDiagram_,std::move(array));
    display(panelDiagram_,std::move(panel));
}
}
