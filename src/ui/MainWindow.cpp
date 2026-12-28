#include "MainWindow.h"
#include "CommandParser.h"
#include "MeasurePanel.h"
#include "RecoveryManager.h"
#include "PanelizationDialog.h"
#include "StepViewer.h"
#include "branding/AppBrand.h"
#include "core/Editing.h"
#include "core/AdvancedEditing.h"
#include "ai/AiAssistant.h"
#include "ai/AiContext.h"
#include "diagnostics/SelfTest.h"
#include "core/TextLayout.h"
#include "core/DimensionLayout.h"
#include "core/Styles.h"
#include "io/DwgAdapter.h"
#include "io/DxfAdapter.h"
#include "io/DrawingFormat.h"
#include "io/FileSafety.h"
#include <QtConcurrent>
#include <QFutureWatcher>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QDockWidget>
#include <QComboBox>
#include <QListWidget>
#include <QTextEdit>
#include <QTextDocument>
#include <QLineEdit>
#include <QLabel>
#include <QAction>
#include <QActionGroup>
#include <QMenuBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QInputDialog>
#include <QMessageBox>
#include <QFileDialog>
#include <QColorDialog>
#include <QFileInfo>
#include <QDir>
#include <QCloseEvent>
#include <QStatusBar>
#include <QGuiApplication>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <QProgressDialog>
#include <QPdfWriter>
#include <QPageSize>
#include <QPageLayout>
#include <QPainter>
#include <QSaveFile>
#include <QDialog>
#include <QTextBrowser>
#include <QCheckBox>
#include <cmath>
#include <stdexcept>
#include <QRegularExpression>
#include <QCryptographicHash>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QUrl>
#include <algorithm>
#include <atomic>

namespace cad::ui {
QString applicationStyle() {return branding::AppBrand::styleSheet();}
namespace {
struct OpenResult {Document document;QString error;QByteArray sourceHash;};
struct SaveResult {QString error;QByteArray fileHash;bool writtenButUnverified=false;};
struct RestoreResult {Document document;QString error;};
struct AnalysisResult {QVector<engineering::Finding> findings;QString error;double maxCurveError=0;bool precisionReported=false;};
QByteArray fileHash(const QString& path) {
    QFile file(path);if(!file.open(QIODevice::ReadOnly))return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);if(!hash.addData(&file))return {};return hash.result();
}
QString exceptionText(const std::exception& e){return QString::fromUtf8(e.what());}
QDoubleSpinBox* number(double value,double min=-1e9,double max=1e9){auto* w=new QDoubleSpinBox;w->setRange(min,max);w->setDecimals(6);w->setValue(value);return w;}
bool dialogButtons(QDialog& dialog,QFormLayout& layout) {
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);layout.addRow(buttons);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    return dialog.exec()==QDialog::Accepted;
}
// Keep the initial workspace compact and usable on 1366x768-class displays.
QSize compactWindowSize() {
    QSize preferred(1180,760);
    if(auto* screen=QGuiApplication::primaryScreen()) {
        auto available=screen->availableGeometry().size();
        preferred.setWidth(std::min(preferred.width(),std::max(760,int(available.width()*0.92))));
        preferred.setHeight(std::min(preferred.height(),std::max(520,int(available.height()*0.88))));
        preferred=preferred.boundedTo(available);
    }
    return preferred;
}
void keepWindowOnScreen(QWidget* window) {
    if(window->isMaximized()||window->isFullScreen())return;
    auto* screen=window->screen()?window->screen():QGuiApplication::primaryScreen();
    if(!screen)return;
    auto available=screen->availableGeometry();
    auto size=window->size().boundedTo(available.size());
    if(size!=window->size())window->resize(size);
    auto frame=window->frameGeometry();
    auto visible=frame.intersected(available.adjusted(24,24,-24,-24));
    // A frame that merely touches the screen edge is effectively unusable;
    // require a meaningful visible area before keeping the restored position.
    if(visible.width()<120||visible.height()<80) {
        frame.moveCenter(available.center());
        window->move(frame.topLeft());
    }
}
}
MainWindow::MainWindow(bool demo,QString recoveryDirectory) {
    recoveryCleanTimer_.start();
    recovery_=new RecoveryManager(std::move(recoveryDirectory),this);recovery_->setObjectName("recoveryManager");
    setWindowIcon(branding::AppBrand::icon());setMinimumSize(640,480);resize(compactWindowSize());buildUi();
    initExtensions();
    initEditOps();
    setAcceptDrops(true);
    if(!QStandardPaths::isTestModeEnabled()) {
        auto saved=settings_.value("ui/windowGeometry").toByteArray();
        if(!saved.isEmpty())restoreGeometry(saved);
        keepWindowOnScreen(this);
    }
    connect(recovery_,&RecoveryManager::failure,this,[this](QString text){log(text);
        // A failed snapshot means auto-recovery is silently impaired; tell the user
        // once per session instead of burying it in the console.
        if(!recoveryFailureWarned_){recoveryFailureWarned_=true;QMessageBox::warning(this,"自动恢复可能失效","恢复快照写入失败：\n"+text+"\n\n自动恢复可能无法保护未保存的修改，请及时手动保存（Ctrl+S）。后续失败仅记录到控制台。");}});
    addDocument(demo?Document::demo():Document{});
    log("CAD · Qiao / C++ / Qt 6 · 滚轮缩放 / 中键平移 / F3 捕捉 / F8 正交");
    log("视图：方向键移动视图（Shift 加速 / Ctrl 微调），+ / - 缩放，Home 显示全部；命令栏输入时方向键仍用于移动光标。");
    if(demo)log("已打开 PCB 演示板。");
    else log("已新建空白图纸；可从 文件 → 打开演示板 查看 PCB 示例。");
    log("命令：LINE → 0,0 → @20,0；距离<角度：20<45。后台文件读取与工程分析已启用。");
    log("每 60 秒自动生成未保存修改的恢复快照，不覆盖原图；文件 → 恢复未保存图纸 可查看异常退出前的快照。");
}
CadCanvas* MainWindow::canvas() const {return qobject_cast<CadCanvas*>(tabs_->currentWidget());}
QAction* MainWindow::action(QString text,std::function<void()> callback,QString shortcut) {
    auto* a=new QAction(text,this);if(!shortcut.isEmpty())a->setShortcut(QKeySequence(shortcut));connect(a,&QAction::triggered,this,[callback]{callback();});return a;
}
void MainWindow::buildUi() {
    setDockOptions(QMainWindow::AllowTabbedDocks|QMainWindow::AnimatedDocks);
    tabs_=new QTabWidget;tabs_->setObjectName("documentTabs");tabs_->setTabsClosable(true);tabs_->setMovable(true);setCentralWidget(tabs_);
    auto* file=menuBar()->addMenu("文件");
    auto* newAction=action("新建",[this]{addDocument(Document{});},"Ctrl+N");file->addAction(newAction);
    auto* open=action("打开 DXF / DWG / STEP",[this]{auto p=QFileDialog::getOpenFileName(this,"打开图纸",{},"CAD (*.dxf *.dwg *.stp *.step)");if(!p.isEmpty())openPath(p);},"Ctrl+O");file->addAction(open);
    auto* save=action("保存",[this]{saveFile();},"Ctrl+S");file->addAction(save);file->addAction(action("另存为",[this]{saveFile(true);},"Ctrl+Shift+S"));
    file->addAction(action("导出 PDF",[this]{exportPdf();}));
    auto* xrefMenu=file->addMenu("外部参照");
    xrefMenu->addAction(action("附着外部参照 (XATTACH)",[this]{xrefAttach();}));
    xrefMenu->addAction(action("拆离外部参照 (XDETACH)",[this]{xrefDetach();}));
    auto* recover=action("恢复未保存图纸…",[this]{showRecoveryDialog();});recover->setObjectName("recoverDocumentsAction");file->addAction(recover);
    auto* snapshot=action("立即创建恢复快照",[this]{recovery_->captureNow();log("已请求后台恢复快照，仅记录未保存修改，不替代手动保存。");});snapshot->setObjectName("captureRecoveryAction");file->addAction(snapshot);
    file->addAction(action("设置单位",[this]{QStringList names{"图形单位","inch","ft","mm","cm","m","mil","µm"};QVector<int> codes{0,1,2,4,5,6,9,13};bool ok=false;
        auto name=QInputDialog::getItem(this,"设置单位","仅声明单位，不缩放坐标；测量 / 标注按该单位换算 mm 与 mil",names,std::max(0,int(codes.indexOf(canvas()->document->units))),false,&ok);
        if(ok){canvas()->document->setUnits(codes[names.indexOf(name)]);results_->clear();refresh();}}));
    file->addAction(action("配置 DWG 转换器",[this]{auto p=QFileDialog::getOpenFileName(this,"选择 ODAFileConverter.exe",io::DwgAdapter::findConverter(settings_.value("converter").toString()),"ODA 转换器 (ODAFileConverter.exe)");if(!p.isEmpty()){settings_.setValue("converter",p);log("已配置 DWG 转换器："+p);}}));
    auto* inspectDwg=action("检查当前 DWG 文件及读取引擎",[this]{
        auto path=canvas()->document->path;
        try{auto report=io::DwgAdapter::inspect(path,settings_.value("converter").toString());log(report);QMessageBox::information(this,"DWG 文件检查",report);}
        catch(const std::exception& e){error(exceptionText(e));}
    });inspectDwg->setObjectName("inspectDwgAction");file->addAction(inspectDwg);
    file->addAction(action("打开演示板",[this]{addDocument(Document::demo());}));file->addSeparator();file->addAction(action("退出",[this]{close();},"Alt+F4"));
    auto* edit=menuBar()->addMenu("编辑");
    undo_=action("撤销",[this]{canvas()->setTool(Tool::Select);if(canvas()->document->undo()){results_->clear();canvas()->synchronize();refresh();}},"Ctrl+Z");
    redo_=action("恢复",[this]{canvas()->setTool(Tool::Select);if(canvas()->document->redo()){results_->clear();canvas()->synchronize();refresh();}},"Ctrl+Y");edit->addActions({undo_,redo_});
    edit->addAction(action("全选可见对象",[this]{QSet<EntityId> ids;for(const auto& e:canvas()->document->entities)if(canvas()->document->layers.value(e.layer).visible)ids.insert(e.id);canvas()->selectIds(ids);},"Ctrl+A"));
    auto* erase=action("删除选中",[this]{canvas()->deleteSelection();},"Delete");erase->setObjectName("deleteSelectionAction");edit->addAction(erase);
    for(auto op:QStringList{"旋转","缩放","阵列","偏移","圆角","倒角","修剪","延伸","分解","合并","布尔","打断","拉长","对齐","拉伸","特性匹配"})edit->addAction(action(op,[this,op]{editSelected(op);}));
    edit->addAction(action("编辑 / 批量属性",[this]{editProperties();}));
    editTextAction_=action("编辑文字 / 标注",[this]{editText();},"Ctrl+E");editTextAction_->setObjectName("editTextAction");
    editTextAction_->setToolTip("选择文字或尺寸标注后点击编辑；也可在画布上直接双击文字（Ctrl+E）");edit->addAction(editTextAction_);
    edit->addSeparator();
    edit->addAction(action("快速选择 (QSELECT)",[this]{quickSelect();}));
    edit->addAction(action("应用文字/标注样式",[this]{applyStyle();}));
    auto* layerMenu=edit->addMenu("图层");
    layerMenu->addAction(action("图层隔离 (LAYISO)",[this]{layerIsolate(true);}));
    layerMenu->addAction(action("取消图层隔离 (LAYUNISO)",[this]{layerIsolate(false);}));
    layerMenu->addAction(action("图层匹配 (LAYMCH)",[this]{layerMatch();}));
    auto* blockMenu=edit->addMenu("块");
    blockMenu->addAction(action("创建块 (BLOCK)",[this]{blockDefine();}));
    blockMenu->addAction(action("插入块 (INSERT)",[this]{blockInsert();}));
    edit->addAction(action("样式管理 (STYLEMAN)",[this]{styleManager();}));
    auto* draw=menuBar()->addMenu("绘图");auto* measure=menuBar()->addMenu("测量");auto* view=menuBar()->addMenu("视图");
    auto* fit=action("显示全部",[this]{canvas()->fitDrawing();},"Home");view->addAction(fit);
    auto* showStep=action("显示已打开的 STEP 三维预览",[this]{
        auto children=findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly);int count=0;
        for(auto* child:children)if(auto* viewer=dynamic_cast<StepViewer*>(child);viewer&&viewer->isWindow()&&viewer->isVisible()){if(viewer->isMinimized())viewer->showNormal();viewer->raise();viewer->activateWindow();++count;}
        log(count?QString("已请求显示 %1 个 STEP 三维预览窗口；二维画布不会显示 STEP 模型。").arg(count):QString("没有已打开的 STEP 预览窗口，请重新打开 .stp / .step 文件。"));
    });showStep->setObjectName("showStepPreviewsAction");view->addAction(showStep);
    view->addAction(action("居中选中对象",[this]{canvas()->centerOnSelection();canvas()->setFocus();}));
    view->addAction(action("缩放至选中对象",[this]{canvas()->zoomToSelection();canvas()->setFocus();}));
    view->addAction(action("回到上一视图",[this]{canvas()->zoomPrevious();canvas()->setFocus();},"Ctrl+Shift+Z"));
    auto* loupeAction=new QAction("放大镜（画布按住 M）",this);loupeAction->setCheckable(true);loupeAction->setObjectName("loupeAction");
    connect(loupeAction,&QAction::toggled,this,[this](bool on){canvas()->setLoupe(on);canvas()->setFocus();if(on)log("放大镜已开启（3×）；移动鼠标查看局部，关闭本菜单项或松开 M 退出。");});
    view->addAction(loupeAction);
    view->addAction(action("框选缩放",[this]{canvas()->setTool(Tool::Zoom);}));
    auto* navigation=view->addMenu("平移与缩放");
    auto panAction=[&](QString text,QPointF delta){navigation->addAction(action(text,[this,delta]{canvas()->panByPixels(delta);canvas()->setFocus();}));};
    // Same convention as the arrow keys: move the view, so the drawing moves the
    // opposite way on screen.
    panAction("视图左移（←）",{48,0});panAction("视图右移（→）",{-48,0});
    panAction("视图上移（↑）",{0,48});panAction("视图下移（↓）",{0,-48});
    navigation->addSeparator();
    navigation->addAction(action("放大（+）",[this]{canvas()->zoomBy(1.2);canvas()->setFocus();}));
    navigation->addAction(action("缩小（-）",[this]{canvas()->zoomBy(1/1.2);canvas()->setFocus();}));
    view->addAction(action("设置坐标原点",[this]{canvas()->setCoordinateOrigin(canvas()->cursorPoint());log("坐标原点已设为当前光标位置；状态栏与坐标命令按此原点显示 mm / mil。");}));
    view->addAction(action("重置坐标原点",[this]{canvas()->setCoordinateOrigin({0,0});log("坐标原点已重置为图纸原点 (0,0)。");}));
    auto mode=[&](QString name,QString shortcut,bool CadCanvas::*member){auto* a=new QAction(name,this);a->setCheckable(true);a->setShortcut(QKeySequence(shortcut));connect(a,&QAction::triggered,this,[this,member](bool v){canvas()->*member=v;
        if(member==&CadCanvas::ortho&&v){canvas()->polar=false;polar_->setChecked(false);}if(member==&CadCanvas::polar&&v){canvas()->ortho=false;ortho_->setChecked(false);}canvas()->update();});view->addAction(a);return a;};
    snap_=mode("对象捕捉","F3",&CadCanvas::snap);ortho_=mode("正交","F8",&CadCanvas::ortho);polar_=mode("45° 极轴","F10",&CadCanvas::polar);grid_=mode("网格","F7",&CadCanvas::grid);
    mode("栅格捕捉","F9",&CadCanvas::gridSnap);
    auto* engineering=menuBar()->addMenu("工程分析");for(auto op:QStringList{"板框","孔径","间距","焊盘","工艺边","重复"})engineering->addAction(action(op,[this,op]{runAnalysis(op);}));
    auto* panelAction=action("拼版",[this]{panelize();});panelAction->setObjectName("panelizationAction");engineering->addAction(panelAction);
    engineering->addAction(action("清理重复对象",[this]{editSelected("清理");}));
    auto* aiMenu=menuBar()->addMenu("AI / 扩展");
    auto* aiToggle=action("AI 助手",[this]{if(aiAssistant_){aiAssistant_->parentWidget()->setVisible(!aiAssistant_->parentWidget()->isVisible());}});
    aiMenu->addAction(aiToggle);
    aiMenu->addAction(action("自检（几何/IO/AI/插件）",[this]{runSelfTestUi();}));
    aiMenu->addAction(action("运行脚本 / 宏…",[this]{runScriptUi();}));
    aiMenu->addAction(action("已注册扩展命令",[this]{log("扩展命令: "+registry_.names().join(", "));}));
    auto* help=menuBar()->addMenu("帮助");help->addAction(action("操作教程 / 快速上手",[this]{showStartupTutorial(false);}));help->addAction(action("关于 CAD / 支持范围",[this]{QMessageBox::information(this,branding::AppBrand::name()+" "+branding::AppBrand::version(),"Qiao · Qt 6 + C++20 / CMake\n支持 ASCII / 二进制 DXF，DWG 通过 LibreDWG 或可选 ODA 读取；保存 DWG 需要 ODA。\nSTEP（.stp / .step）为只读三维网格预览；Z 高度为整体包围盒高度，不是局部板厚。\n支持基础二维绘图、编辑、测量、图层和 PCB 分析；工程结果不代表工艺合格。\n未支持对象和原 DWG 不保证完整显示或无损转换。\nLibreDWG GPLv3 许可证及对应源码位于 tools/libredwg。详见使用说明。");}));
    auto* toolbar=addToolBar("文件与视图");toolbar->setObjectName("mainToolbar");toolbar->setMovable(false);
    auto* brandIcon=new QLabel;brandIcon->setObjectName("brandIcon");brandIcon->setPixmap(branding::AppBrand::icon().pixmap(28,28));brandIcon->setToolTip("Qiao");toolbar->addWidget(brandIcon);
    auto* brand=new QLabel(branding::AppBrand::name()+" · "+branding::AppBrand::iconLabel());brand->setObjectName("brand");toolbar->addWidget(brand);toolbar->addActions({newAction,open,save,undo_,redo_,fit,snap_,ortho_,polar_,grid_});
    addToolBarBreak();auto* drawing=addToolBar("绘图与测量");drawing->setObjectName("drawingToolbar");drawing->setMovable(false);auto* group=new QActionGroup(this);
    for(auto t:{Tool::Select,Tool::Line,Tool::Polyline,Tool::Rectangle,Tool::Circle,Tool::Arc,Tool::Ellipse,Tool::Text,Tool::Move,Tool::Copy,Tool::Mirror,Tool::Distance,Tool::Gap,Tool::Angle,Tool::Dimension,Tool::DimensionLinear,Tool::DimensionRadius,Tool::DimensionDiameter,Tool::DimensionAngular}) {
        auto* a=action(CadCanvas::toolName(t),[this,t]{canvas()->setTool(t);canvas()->setFocus();});a->setCheckable(true);group->addAction(a);tools_.insert(t,a);drawing->addAction(a);
        if(t>=Tool::Line&&t<=Tool::Text)draw->addAction(a);
        const bool annotation=t==Tool::DimensionLinear||t==Tool::DimensionRadius||t==Tool::DimensionDiameter||t==Tool::DimensionAngular;
        if(annotation)draw->addAction(a);
        else if(t>=Tool::Distance)measure->addAction(a);
    }
    auto* dimH=action("水平标注 (DIMH)",[this]{canvas()->setTool(Tool::DimensionLinear);canvas()->setLinearDimMode(1);canvas()->setFocus();});drawing->addAction(dimH);draw->addAction(dimH);
    auto* dimV=action("垂直标注 (DIMV)",[this]{canvas()->setTool(Tool::DimensionLinear);canvas()->setLinearDimMode(2);canvas()->setFocus();});drawing->addAction(dimV);draw->addAction(dimV);
    drawing->addSeparator();drawing->addAction(editTextAction_);
    drawing->addAction(erase);
    drawing->addAction(panelAction);
    for(auto t:{Tool::Horizontal,Tool::Vertical,Tool::Continuous,Tool::Coordinate,Tool::PointGap,Tool::Radius,Tool::LineAngle})measure->addAction(action(CadCanvas::toolName(t),[this,t]{canvas()->setTool(t);canvas()->setFocus();}));
    measure->addAction(action("对象面积 / 半径 / 周长",[this]{for(const auto& e:canvas()->document->selected(canvas()->selection)){QStringList text;for(auto [k,v]:e.properties(*canvas()->document))text.append(k+": "+v);log(text.join(" · "));}}));
    auto dock=[&](QString title,QWidget* widget,Qt::DockWidgetArea area){auto* d=new QDockWidget(title,this);d->setObjectName(title);d->setWidget(widget);addDockWidget(area,d);view->addAction(d->toggleViewAction());return d;};
    auto* propsWidget=new QWidget;auto* propsLayout=new QVBoxLayout(propsWidget);properties_=new QTableWidget(0,2);properties_->setHorizontalHeaderLabels({"属性","数值"});properties_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);properties_->verticalHeader()->hide();properties_->setEditTriggers(QAbstractItemView::NoEditTriggers);propsLayout->addWidget(properties_);
    textEditHint_=new QLabel("双击画布上的文字 / 标注即可编辑，也可先选中再点击下方按钮。");textEditHint_->setObjectName("textEditHint");textEditHint_->setWordWrap(true);textEditHint_->setTextFormat(Qt::PlainText);propsLayout->addWidget(textEditHint_);
    textEditButton_=new QPushButton("编辑文字 / 标注（双击可编辑）");textEditButton_->setObjectName("editTextButton");textEditButton_->setToolTip(editTextAction_->toolTip());connect(textEditButton_,&QPushButton::clicked,this,&MainWindow::editText);propsLayout->addWidget(textEditButton_);
    auto* propertyButton=new QPushButton("编辑 / 批量修改属性");connect(propertyButton,&QPushButton::clicked,this,&MainWindow::editProperties);propsLayout->addWidget(propertyButton);connect(properties_,&QTableWidget::cellDoubleClicked,this,[this](int row,int){
        auto selected=canvas()->document->selected(canvas()->selection);auto key=properties_->item(row,0)->text();
        if(selected.size()==1&&canvas()->document->textEditable(selected.first().id)&&(key=="文字"||key=="标注文字"||key=="标注文字覆盖"))editText();else editProperties();
    });auto* propertiesDock=dock("对象属性",propsWidget,Qt::RightDockWidgetArea);propertiesDock->setMinimumWidth(240);
    auto* layerWidget=new QWidget;auto* layerLayout=new QVBoxLayout(layerWidget);layerLayout->addWidget(new QLabel("当前绘图图层"));currentLayer_=new QComboBox;layerLayout->addWidget(currentLayer_);
    layers_=new QTableWidget(0,6);layers_->setHorizontalHeaderLabels({"图层","可见","锁定","颜色","线宽","线型"});layers_->verticalHeader()->hide();layers_->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);for(int i=1;i<5;++i)layers_->setColumnWidth(i,45);layers_->setColumnWidth(5,80);layers_->setEditTriggers(QAbstractItemView::NoEditTriggers);layerLayout->addWidget(layers_);
    auto* buttons=new QHBoxLayout;for(auto name:QStringList{"新增","删除"}){auto* b=new QPushButton(name);buttons->addWidget(b);connect(b,&QPushButton::clicked,this,[this,name]{name=="新增"?addLayer():deleteLayer();});}layerLayout->addLayout(buttons);auto* layersDock=dock("图层管理",layerWidget,Qt::RightDockWidgetArea);tabifyDockWidget(layersDock,propertiesDock);layersDock->raise();
    connect(currentLayer_,&QComboBox::currentTextChanged,this,[this](QString name){if(!refreshing_&&canvas()&&canvas()->document->layers.contains(name))canvas()->document->currentLayer=name;});
    connect(layers_,&QTableWidget::itemChanged,this,[this](QTableWidgetItem* item){if(!refreshing_)changeLayer(item->row(),item->column());});
    connect(layers_,&QTableWidget::cellDoubleClicked,this,[this](int row,int col){if(col>=3)changeLayer(row,col);});
    auto* analysisWidget=new QWidget;auto* analysisLayout=new QVBoxLayout(analysisWidget);auto* hint=new QLabel("选区优先；未选择时按以下图层检查。\n钻孔/焊盘用途由工程师指定。");hint->setWordWrap(true);analysisLayout->addWidget(hint);scope_=new QComboBox;analysisLayout->addWidget(scope_);
    for(auto op:QStringList{"板框","孔径","间距","焊盘","工艺边","重复"}){auto* b=new QPushButton(op+"分析");connect(b,&QPushButton::clicked,this,[this,op]{runAnalysis(op);});analysisLayout->addWidget(b);}
    results_=new QListWidget;results_->setObjectName("analysisResults");analysisLayout->addWidget(results_);auto* analysisDock=dock("PCB / FPC 工程分析",analysisWidget,Qt::LeftDockWidgetArea);analysisDock->setMinimumWidth(230);analysisDock->hide();
    connect(results_,&QListWidget::itemClicked,this,[this](QListWidgetItem* item){QSet<EntityId> ids;for(const auto& v:item->data(Qt::UserRole).toList())ids.insert(v.toULongLong());canvas()->selectIds(ids);canvas()->centerOnSelection();});
    measurePanel_=new MeasurePanel;auto* measureDock=dock("标注测量",measurePanel_,Qt::LeftDockWidgetArea);measureDock->setMinimumWidth(210);
    tabifyDockWidget(analysisDock,measureDock);
    // A blank drawing starts with the canvas maximised. The panel appears when a
    // measurement tool is selected and remains available from the View menu.
    measureDock->hide();
    connect(measurePanel_,&MeasurePanel::recordActivated,this,[this](const QVector<EntityId>& ids){if(ids.isEmpty())return;canvas()->selectIds(QSet<EntityId>(ids.begin(),ids.end()));canvas()->centerOnSelection();});
    auto* consoleWidget=new QWidget;auto* consoleLayout=new QVBoxLayout(consoleWidget);console_=new QTextEdit;console_->setReadOnly(true);console_->setMaximumHeight(64);console_->document()->setMaximumBlockCount(5000);consoleLayout->addWidget(console_);
    precisionBar_=new QWidget;precisionBar_->setObjectName("precisionDrawBar");
    auto* precLayout=new QHBoxLayout(precisionBar_);precLayout->setContentsMargins(0,0,0,0);precLayout->setSpacing(4);
    precLayout->addWidget(new QLabel("精确绘图"));
    auto* xLabel=new QLabel("X");precLayout->addWidget(xLabel);
    precX_=new QDoubleSpinBox;precX_->setObjectName("precisionX");precX_->setRange(-1e6,1e6);precX_->setDecimals(3);precX_->setValue(0);precX_->setSuffix(" mm");precLayout->addWidget(precX_);
    auto* yLabel=new QLabel("Y");precLayout->addWidget(yLabel);
    precY_=new QDoubleSpinBox;precY_->setObjectName("precisionY");precY_->setRange(-1e6,1e6);precY_->setDecimals(3);precY_->setValue(0);precY_->setSuffix(" mm");precLayout->addWidget(precY_);
    precLabelA_=new QLabel;precLayout->addWidget(precLabelA_);
    precA_=new QDoubleSpinBox;precA_->setObjectName("precisionA");precA_->setRange(-1e6,1e6);precA_->setDecimals(3);precLayout->addWidget(precA_);
    precLabelB_=new QLabel;precLayout->addWidget(precLabelB_);
    precB_=new QDoubleSpinBox;precB_->setObjectName("precisionB");precB_->setRange(-1e6,1e6);precB_->setDecimals(3);precLayout->addWidget(precB_);
    precLabelC_=new QLabel;precLayout->addWidget(precLabelC_);
    precC_=new QDoubleSpinBox;precC_->setObjectName("precisionC");precC_->setRange(-1e6,1e6);precC_->setDecimals(3);precLayout->addWidget(precC_);
    auto* precisionApply=new QPushButton("按输入绘制");precisionApply->setObjectName("precisionApply");precLayout->addWidget(precisionApply);
    precLayout->addStretch(1);
    consoleLayout->addWidget(precisionBar_);precisionBar_->hide();
    connect(precisionApply,&QPushButton::clicked,this,&MainWindow::applyPrecision);
    command_=new QLineEdit;command_->setObjectName("commandInput");command_->setPlaceholderText("命令 > LINE / CIRCLE / DIST · X,Y · @ΔX,ΔY · 距离<角度");consoleLayout->addWidget(command_);auto* consoleDock=dock("命令与测量记录",consoleWidget,Qt::BottomDockWidgetArea);
    resizeDocks({consoleDock},{104},Qt::Vertical);resizeDocks({layersDock},{230},Qt::Horizontal);
    connect(command_,&QLineEdit::returnPressed,this,[this]{auto text=command_->text();command_->clear();executeCommand(text);});
    coordinate_=new QLabel;count_=new QLabel;snapStatus_=new QLabel;snapStatus_->setObjectName("snapStatus");snapStatus_->setText("吸附：—");statusBar()->addPermanentWidget(snapStatus_);statusBar()->addPermanentWidget(count_);statusBar()->addPermanentWidget(coordinate_);
    connect(tabs_,&QTabWidget::currentChanged,this,[this]{if(canvas()){results_->clear();refresh();}});connect(tabs_,&QTabWidget::tabCloseRequested,this,&MainWindow::closeTab);
}
void MainWindow::addDocument(Document document,QString recoveredFrom) {
    auto* c=new CadCanvas(std::make_shared<Document>(std::move(document)));connect(c,&CadCanvas::documentChanged,this,[this]{results_->clear();refresh();});
    recoveryIds_.insert(c,recovery_->track(c->document,std::move(recoveredFrom)));
    // No GUI-thread hashing here: openPath already computed sourceHash in its
    // worker and inserts it right after addDocument; other callers have no path.
    connect(c,&CadCanvas::selectionChanged,this,[this,c]{if(c!=canvas())return;refreshProperties();
        if(c->selection.size()==1&&c->document->textEditable(*c->selection.begin()))
            if(auto* propertiesDock=findChild<QDockWidget*>("对象属性"))propertiesDock->raise();
    });connect(c,&CadCanvas::message,this,&MainWindow::log);
    connect(c,&CadCanvas::textEditRequested,this,&MainWindow::editText);
    connect(c,&CadCanvas::coordinates,this,[this,c](QPointF p){if(c==canvas()){coordinate_->setText("X "+c->document->dualLength(p.x())+" · Y "+c->document->dualLength(p.y())+(c->coordinateOrigin().isNull()?QString():QString(" · 相对原点 (%1, %2)").arg(value(p.x()-c->coordinateOrigin().x())).arg(value(p.y()-c->coordinateOrigin().y()))));}});
    connect(c,&CadCanvas::toolChanged,this,[this]{if(!canvas())return;for(auto it=tools_.begin();it!=tools_.end();++it)it.value()->setChecked(it.key()==canvas()->tool());measurePanel_->setLive("—");
        auto tool=canvas()->tool();if(tool==Tool::Distance||tool==Tool::Gap||tool==Tool::Horizontal||tool==Tool::Vertical||tool==Tool::Continuous||tool==Tool::Angle||tool==Tool::Coordinate)
            if(auto* dock=findChild<QDockWidget*>("标注测量")){dock->show();dock->raise();}
        updatePrecisionBar();});
    connect(c,&CadCanvas::liveMeasure,this,[this,c](QString text){if(c==canvas())measurePanel_->setLive(text);});
    connect(c,&CadCanvas::measured,this,[this,c](QString text,const QVector<EntityId>& ids){if(c==canvas())measurePanel_->addRecord(text,ids);});
    connect(c,&CadCanvas::snapChanged,this,[this,c](QString type){if(c==canvas()&&snapStatus_)snapStatus_->setText(type.isEmpty()?"吸附：—":"吸附："+type);});
    tabs_->setCurrentIndex(tabs_->addTab(c,c->document->title));refresh();QTimer::singleShot(0,c,[c]{c->fitDrawing();c->setFocus();});
}
void MainWindow::refreshProperties() {
    if(!canvas())return;
    auto entities=canvas()->document->selected(canvas()->selection);QVector<QPair<QString,QString>> props;
    if(entities.size()==1)props=entities[0].properties(*canvas()->document);else props={{"已选对象",QString::number(entities.size())}};
    properties_->setRowCount(props.size());for(qsizetype i=0;i<props.size();++i){properties_->setItem(i,0,new QTableWidgetItem(props[i].first));properties_->setItem(i,1,new QTableWidgetItem(props[i].second));}
    bool canEdit=entities.size()==1&&canvas()->document->textEditable(entities.first().id);
    editTextAction_->setEnabled(canEdit);textEditButton_->setEnabled(canEdit);
    if(canEdit)textEditHint_->setText("当前文字："+text::display(entities.first().text)+"\n双击可修改内容 / 字高 / 位置；选中文字后拖动可移动，Ctrl+Z 撤销。%%P / ± 表示正负公差。");
    else if(entities.size()==1&&(entities.first().kind==Kind::Text||entities.first().kind==Kind::Dimension))
        textEditHint_->setText("此文字所在图层已锁定，或当前对象不支持文字编辑。");
    else textEditHint_->setText("双击画布上的文字 / 标注即可编辑，也可先选中再点击下方按钮。");
}
void MainWindow::refresh() {
    if(!canvas())return;
    // Disk IO throttled: cleaning snapshots on every refresh (each edit / job /
    // tab switch) scanned the recovery directory constantly. Saves clean explicitly.
    if(recoveryCleanTimer_.elapsed()>5000){recoveryCleanTimer_.restart();recovery_->cleanSavedDocuments();}
    auto& d=*canvas()->document;refreshing_=true;
    for(int i=0;i<tabs_->count();++i){auto* c=qobject_cast<CadCanvas*>(tabs_->widget(i));tabs_->setTabText(i,c->document->title+(c->document->modified()?" *":""));}
    setWindowTitle(branding::AppBrand::name()+" — "+d.title+(d.modified()?" *":""));count_->setText(QString("模型空间 | %1 对象 | %2 | 后台任务 %3    ").arg(d.entities.size()).arg(d.unitName()).arg(activeJobs_));
    undo_->setEnabled(d.canUndo());redo_->setEnabled(d.canRedo());
    snap_->setChecked(canvas()->snap);ortho_->setChecked(canvas()->ortho);polar_->setChecked(canvas()->polar);grid_->setChecked(canvas()->grid);
    for(auto it=tools_.begin();it!=tools_.end();++it)it.value()->setChecked(it.key()==canvas()->tool());
    QString scope=scope_->currentText();scope_->clear();scope_->addItem("全部可见图层");currentLayer_->clear();layers_->setRowCount(d.layers.size());int row=0;
    for(const auto& l:d.layers){scope_->addItem(l.name);currentLayer_->addItem(l.name);layers_->setItem(row,0,new QTableWidgetItem(l.name));
        for(int col:{1,2}){auto* item=new QTableWidgetItem;item->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable|Qt::ItemIsUserCheckable);item->setCheckState((col==1?l.visible:l.locked)?Qt::Checked:Qt::Unchecked);layers_->setItem(row,col,item);}
        auto* color=new QTableWidgetItem("●");color->setForeground(l.color);layers_->setItem(row,3,color);layers_->setItem(row,4,new QTableWidgetItem(value(l.lineweight,2)));layers_->setItem(row,5,new QTableWidgetItem(l.lineType.isEmpty()?"CONTINUOUS":l.lineType));++row;}
    currentLayer_->setCurrentText(d.currentLayer);scope_->setCurrentText(d.layers.contains(scope)?scope:"全部可见图层");refreshing_=false;refreshProperties();
    measurePanel_->setUnitNote(d.units==0?"图纸未声明单位：mm / mil 换算按 1 图形单位 = 1 mm。":QString());
}
void MainWindow::log(QString text){
    if(text.startsWith("DWG 引擎诊断：")&&text.size()>4000)text=text.left(4000)+"\n…诊断较长，界面仅显示前 4000 字符；完整诊断可用 --check-open 输出 JSON。";
    console_->append(text.toHtmlEscaped());statusBar()->showMessage(text.section('\n',0,0).left(300),10000);
}
void MainWindow::error(QString text){log(text);QMessageBox::warning(this,"操作未完成",text);}
void MainWindow::beginJob(CadCanvas* c,QString text){++activeJobs_;if(c)++jobsByCanvas_[c];log(text);refresh();}
void MainWindow::endJob(CadCanvas* c){--activeJobs_;if(c){auto it=jobsByCanvas_.find(c);if(it!=jobsByCanvas_.end()&&--it.value()<=0)jobsByCanvas_.erase(it);}refresh();}
void MainWindow::openPath(QString path) {
    io::FormatInfo format;
    try{format=io::detectDrawingFormat(path);}
    catch(const std::exception& e){auto message=exceptionText(e);log(message);emit fileOpenFailed(message);if(!property("checkOpen").toBool())QMessageBox::warning(this,"图纸格式识别失败",message);return;}
    log("已识别文件格式："+format.description+"；文件头识别不代表内容完整。 "+path);
    if(format.format==io::DrawingFormat::Step){
        auto openKey=QFileInfo(path).canonicalFilePath();if(openKey.isEmpty())openKey=QFileInfo(path).absoluteFilePath();
#ifdef Q_OS_WIN
        openKey=openKey.toCaseFolded();
#endif
        if(openingPaths_.contains(openKey)){log("该 STEP 模型正在读取，请等待完成。");return;}
        openingPaths_.insert(openKey);
        beginJob(nullptr,"后台读取 STEP 三维模型："+path);auto* watcher=new QFutureWatcher<QPair<io::StepModel,QString>>(this);auto cancelled=std::make_shared<std::atomic_bool>(false);
        auto* progress=new QProgressDialog("正在读取 STEP 模型…","取消",0,0,this);progress->setWindowModality(Qt::NonModal);progress->setMinimumDuration(0);progress->show();connect(progress,&QProgressDialog::canceled,this,[cancelled]{cancelled->store(true);});
        connect(watcher,&QFutureWatcher<QPair<io::StepModel,QString>>::finished,this,[this,watcher,progress,cancelled,path,openKey]{auto result=watcher->result();openingPaths_.remove(openKey);progress->deleteLater();endJob(nullptr);
            if(cancelled->load()||!result.second.isEmpty()){auto message=cancelled->load()?QString("STEP 读取已取消。"):result.second;log(message);emit fileOpenFailed(message);if(!property("checkOpen").toBool()&&!cancelled->load())QMessageBox::warning(this,"STEP 打开失败",message);}
            else{auto* viewer=new StepViewer(std::move(result.first),this);viewer->setWindowFlag(Qt::Window,true);viewer->setAttribute(Qt::WA_DeleteOnClose);viewer->show();viewer->raise();viewer->activateWindow();log("STEP 已打开独立三维预览窗口；若被遮挡，请选择“视图 → 显示已打开的 STEP 三维预览”。二维画布不会显示模型，模型只读。");emit fileOpened(path);}
            watcher->deleteLater();});
        watcher->setFuture(QtConcurrent::run([path,cancelled]{QPair<io::StepModel,QString> result;try{result.first=io::StepAdapter::read(path,[cancelled]{return cancelled->load();});}catch(const std::exception& e){result.second=exceptionText(e);}return result;}));return;
    }
    auto openKey=QFileInfo(path).canonicalFilePath();if(openKey.isEmpty())openKey=QFileInfo(path).absoluteFilePath();
#ifdef Q_OS_WIN
    openKey=openKey.toCaseFolded();
#endif
    if(openingPaths_.contains(openKey)){log("该图纸正在读取，请等待完成。");return;}
    for(const auto& saving:savingPaths_)if(io::sameFile(saving,path)){auto message=QString("该文件正在保存，请等待完成后再打开。");log(message);emit fileOpenFailed(message);return;}
    for(int i=0;i<tabs_->count();++i){auto* existing=qobject_cast<CadCanvas*>(tabs_->widget(i));if(existing&&io::sameFile(existing->document->path,path)){tabs_->setCurrentIndex(i);log("该图纸已在当前窗口打开；已切换到现有标签。");emit fileOpened(existing->document->path);return;}}
    openingPaths_.insert(openKey);
    beginJob(nullptr,"后台读取："+path);auto converter=settings_.value("converter").toString();auto* watcher=new QFutureWatcher<OpenResult>(this);
    auto cancelled=std::make_shared<std::atomic_bool>(false);auto* progress=new QProgressDialog("正在读取图纸…","取消",0,0,this);progress->setWindowModality(Qt::NonModal);progress->setMinimumDuration(0);progress->setAutoClose(false);
    connect(progress,&QProgressDialog::canceled,this,[cancelled]{cancelled->store(true);});progress->show();
    connect(watcher,&QFutureWatcher<OpenResult>::finished,this,[this,watcher,progress,cancelled,openKey]{
        auto result=watcher->result();openingPaths_.remove(openKey);progress->deleteLater();endJob(nullptr);
        if(cancelled->load()){log("图纸读取已取消。");emit fileOpenFailed("图纸读取已取消。");}
        else if(!result.error.isEmpty()){
            log(result.error);emit fileOpenFailed(result.error);
            if(!property("checkOpen").toBool())QMessageBox::warning(this,"操作未完成",result.error);
        } else {
            for(int i=0;i<tabs_->count();++i){auto* existing=qobject_cast<CadCanvas*>(tabs_->widget(i));if(existing&&io::sameFile(existing->document->path,result.document.path)){tabs_->setCurrentIndex(i);log("该图纸已在当前窗口打开；已切换到现有标签。");emit fileOpened(existing->document->path);watcher->deleteLater();return;}}
            addDocument(std::move(result.document));fileHashes_.insert(canvas(),result.sourceHash);const auto& d=*canvas()->document;
            for(const auto& warning:d.warnings)log(warning);
            bool visible=false;for(const auto& e:d.entities)visible|=d.layers.value(e.layer).visible;
            if(visible)log("图纸已载入："+d.path);
            else if(d.entities.isEmpty())log("文件已解析，但没有可显示的模型对象；请查看兼容性提示。");
            else log("文件已解析，但所有对象所在图层均隐藏/冻结；请在图层管理中开启显示。");
            emit fileOpened(d.path);
        }
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([path,converter,cancelled]{OpenResult r;try{auto before=fileHash(path);io::DxfReadOptions options;options.cancelled=[cancelled]{return cancelled->load();};r.document=io::DwgAdapter::open(path,converter,options);r.sourceHash=fileHash(path);if(before.isEmpty()||before!=r.sourceHash)throw std::runtime_error("文件在读取期间发生变化，请重新打开。");}catch(const std::exception& e){r.error=exceptionText(e);}return r;}));
}
namespace {
bool dropSupportedFile(const QUrl& url) {
    auto path=url.toLocalFile();
    if(path.isEmpty())return false;
    auto info=QFileInfo(path);
    if(!info.isFile())return false;
    auto suffix=info.suffix().toLower();
    return suffix=="dxf"||suffix=="dwg"||suffix=="stp"||suffix=="step";
}
}
void MainWindow::dragEnterEvent(QDragEnterEvent* e) {
    if(!e->mimeData()->hasUrls())return;
    for(const auto& url:e->mimeData()->urls())if(dropSupportedFile(url)){e->acceptProposedAction();return;}
}
void MainWindow::dropEvent(QDropEvent* e) {
    if(!e->mimeData()->hasUrls())return;
    bool opened=false;QStringList skipped;
    for(const auto& url:e->mimeData()->urls()) {
        auto path=url.toLocalFile();
        if(path.isEmpty()||!QFileInfo(path).isFile())continue;
        auto suffix=QFileInfo(path).suffix().toLower();
        if(suffix=="dxf"||suffix=="dwg"||suffix=="stp"||suffix=="step"){
            log("拖入文件："+path);openPath(path);opened=true;
        } else skipped.append(QFileInfo(path).fileName());
    }
    if(opened)e->acceptProposedAction();
    if(!skipped.isEmpty())log("已忽略不支持的文件（仅支持 .dxf / .dwg / .stp / .step 拖入）："+skipped.join("、"));
}
void MainWindow::saveFile(bool saveAs,std::function<void(bool)> completion) {
    auto* c=canvas();if(jobsByCanvas_.value(c)>0){log("当前文档仍有后台任务，请等待完成。");if(completion)completion(false);return;}
    QString path=c->document->path;
    if(!saveAs&&!path.isEmpty())for(const auto& source:c->document->protectedSourcePaths)if(io::sameFile(path,source)){
        auto info=QFileInfo(path);path=info.dir().filePath(info.completeBaseName()+"-转换副本.dxf");saveAs=true;
        log("当前图纸来自受保护的源文件；请另存为新 DXF，原文件不会被覆盖。");break;
    }
    if(QFileInfo(path).suffix().compare("dwg",Qt::CaseInsensitive)==0&&io::DwgAdapter::findConverter(settings_.value("converter").toString()).isEmpty()) {
        path=QFileInfo(path).dir().filePath(QFileInfo(path).completeBaseName()+".dxf");saveAs=true;
        log("内置引擎仅用于 DWG 读取；请选择 DXF 保存位置，原 DWG 不会被覆盖。");
    }
    if(saveAs||path.isEmpty()){QString filter;path=QFileDialog::getSaveFileName(this,"保存图纸",path.isEmpty()?c->document->title+".dxf":path,"DXF (*.dxf);;DWG (*.dwg)",&filter);if(path.isEmpty()){if(completion)completion(false);return;}if(QFileInfo(path).suffix().isEmpty())path+=filter.startsWith("DWG")?".dwg":".dxf";}
    auto suffix=QFileInfo(path).suffix().toLower();if(suffix!="dxf"&&suffix!="dwg"){error("请使用 .dxf 或 .dwg 扩展名。");if(completion)completion(false);return;}
    try{io::protectSources(*c->document,path);}catch(const std::exception& e){error(exceptionText(e));if(completion)completion(false);return;}
    for(int i=0;i<tabs_->count();++i){auto* other=qobject_cast<CadCanvas*>(tabs_->widget(i));if(other&&other!=c&&io::sameFile(other->document->path,path)){error("该文件已在另一个标签打开，禁止覆盖；请选择新文件名。");if(completion)completion(false);return;}}
    for(const auto& saving:savingPaths_)if(io::sameFile(saving,path)){error("该文件正在由另一个标签保存，请等待完成。");if(completion)completion(false);return;}
    {
        // Symmetric with openPath's savingPaths_ guard: never write a file that a
        // background open is still reading (two workers on the same path).
        auto targetKey=QFileInfo(path).canonicalFilePath();if(targetKey.isEmpty())targetKey=QFileInfo(path).absoluteFilePath();
#ifdef Q_OS_WIN
        targetKey=targetKey.toCaseFolded();
#endif
        if(openingPaths_.contains(targetKey)){error("该文件正在后台打开，请等待读取完成后再保存。");if(completion)completion(false);return;}
    }
    QByteArray expectedSourceHash;
    if(io::sameFile(c->document->path,path)&&QFileInfo::exists(path)){
        auto expected=fileHashes_.value(c);
        // The disk hash is verified inside the save worker (before write and before
        // commit); hashing here too blocked the GUI thread on large files.
        if(expected.isEmpty()){error("缺少原始校验值；为保护外部修改，请另存为新文件。");if(completion)completion(false);return;}
        expectedSourceHash=expected;
    }
    // Value snapshot is implicitly shared by Qt; GUI remains editable during save.
    Document snapshot=*c->document;auto converter=settings_.value("converter").toString();QPointer<CadCanvas> guarded(c);savingPaths_.insert(c,path);beginJob(c,"后台保存："+path);
    // revision() is O(1) and bumps on every documented edit (commit/push, undo/redo,
    // load()). Direct public-field writes remain possible via the developer API, so
    // a matching revision still triggers a defensive deep comparison below.
    quint64 savedRevision=snapshot.revision();
    auto* watcher=new QFutureWatcher<SaveResult>(this);connect(watcher,&QFutureWatcher<SaveResult>::finished,this,[this,watcher,guarded,path,snapshot,savedRevision,completion]{
        auto r=watcher->result();savingPaths_.remove(guarded);endJob(guarded);bool ok=r.error.isEmpty();if(!ok){if(r.writtenButUnverified&&guarded){guarded->document->path=path;fileHashes_.insert(guarded,{});refresh();}error(r.error);}else if(guarded){guarded->document->path=path;guarded->document->title=QFileInfo(path).completeBaseName();
            fileHashes_.insert(guarded,r.fileHash);const auto& current=*guarded->document;
            // revision() detects every commit/undo/load edit in O(1); when it differs,
            // the deep comparison is skipped entirely. When it still matches, a defensive
            // deep comparison catches direct public-field writes (developer API contract:
            // content may change outside commit(); see backgroundSaveDetectsDirectModelChange).
            bool unchanged=current.revision()==savedRevision;
            if(unchanged)unchanged=current.entities==snapshot.entities&&current.layers==snapshot.layers&&current.units==snapshot.units&&current.deletedSources==snapshot.deletedSources&&current.sourceDxf==snapshot.sourceDxf&&current.sourceLayers==snapshot.sourceLayers&&current.baseline==snapshot.baseline&&current.importedKeys==snapshot.importedKeys&&current.insertEdits==snapshot.insertEdits;
            if(unchanged){guarded->document->markSaved();recovery_->cleanSavedDocuments();}
            refresh();log("已保存："+path);}if(completion)completion(ok);watcher->deleteLater();});
    watcher->setFuture(QtConcurrent::run([snapshot,path,converter,expectedSourceHash]{SaveResult r;try{auto check=[&]{if(!expectedSourceHash.isEmpty()&&fileHash(path)!=expectedSourceHash)throw std::runtime_error("磁盘文件在保存期间发生变化，请另存为新文件。");};check();io::DwgAdapter::save(snapshot,path,converter,check);r.fileHash=fileHash(path);if(r.fileHash.isEmpty()){r.writtenButUnverified=true;r.error="文件已写入，但无法读取保存后的校验值；文档保持未保存，请核对后另存。";}}catch(const std::exception& e){r.error=exceptionText(e);}return r;}));
}
bool MainWindow::confirmDiscard(CadCanvas* c,bool closingWindow) {
    if(!c->document->modified())return true;
    tabs_->setCurrentWidget(c);
    auto answer=QMessageBox::question(this,"保存修改","是否保存“"+c->document->title+"”？",QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel);
    if(answer==QMessageBox::Save){QPointer<CadCanvas> guarded(c);saveFile(false,[this,guarded,closingWindow](bool saved){
        if(!saved||!guarded)return;
        if(!guarded->document->modified()){if(closingWindow)QTimer::singleShot(0,this,&QWidget::close);else closeTab(tabs_->indexOf(guarded));}
        else{
            // Editing continued during the background save: the window must not
            // silently stay open with no explanation (the old missing else branch).
            log("保存完成，但保存期间文档又有新修改；窗口保持打开，请再次保存后关闭。");
            QMessageBox::information(this,"窗口保持打开","保存完成，但保存期间文档又有新修改。\n窗口保持打开；请再次保存后关闭。");
        }
        });return false;}return answer==QMessageBox::Discard;
}
void MainWindow::closeTab(int index){auto* c=qobject_cast<CadCanvas*>(tabs_->widget(index));if(!c)return;if(jobsByCanvas_.value(c)>0){log("请等待该文档的后台任务完成再关闭。");return;}if(!confirmDiscard(c))return;recovery_->forget(recoveryIds_.take(c));fileHashes_.remove(c);tabs_->removeTab(index);c->deleteLater();if(tabs_->count()==0)addDocument(Document{});}
void MainWindow::closeEvent(QCloseEvent* e){if(activeJobs_){log("请等待后台任务完成再退出。");e->ignore();return;}for(int i=0;i<tabs_->count();++i)if(!confirmDiscard(qobject_cast<CadCanvas*>(tabs_->widget(i)),true)){e->ignore();return;}for(const auto& id:recoveryIds_)recovery_->forget(id);recoveryIds_.clear();
    if(!QStandardPaths::isTestModeEnabled())settings_.setValue("ui/windowGeometry",saveGeometry());
    e->accept();}
void MainWindow::changeLayer(int row,int col) {
    if(col<1||row<0)return;
    auto name=layers_->item(row,0)->text();auto next=canvas()->document->layers;auto& l=next[name];
    if(col==1)l.visible=layers_->item(row,col)->checkState()==Qt::Checked;
    else if(col==2)l.locked=layers_->item(row,col)->checkState()==Qt::Checked;
    else if(col==3){auto color=QColorDialog::getColor(l.color,this,"图层颜色");if(!color.isValid())return;l.color=color;}
    else if(col==4){bool ok=false;auto width=QInputDialog::getDouble(this,"线宽","线宽 (mm)",l.lineweight,0.05,2.11,2,&ok);if(!ok)return;l.lineweight=width;}
    else if(col==5){bool ok=false;auto names=style::lineTypeNames();names.removeAll("BYLAYER");auto current=names.indexOf(l.lineType.isEmpty()?"CONTINUOUS":l.lineType);if(current<0)current=1;auto chosen=QInputDialog::getItem(this,"图层线型","线型",names,current,false,&ok);if(!ok)return;l.lineType=chosen;}
    canvas()->document->changeLayers("图层修改",next);canvas()->synchronize();results_->clear();refresh();
}
void MainWindow::addLayer(){bool ok=false;auto name=QInputDialog::getText(this,"新增图层","名称",QLineEdit::Normal,{},&ok).trimmed();if(!ok)return;
    if(name.isEmpty()||canvas()->document->layers.contains(name)||name.contains(QRegularExpression(R"([<>/\\":;?*|=,])"))){error("图层名为空、重复或包含无效字符。");return;}
    auto layers=canvas()->document->layers;layers.insert(name,Layer{name});canvas()->document->changeLayers("新增图层",layers);canvas()->document->currentLayer=name;refresh();}
void MainWindow::deleteLayer(){int row=layers_->currentRow();if(row<0)return;auto name=layers_->item(row,0)->text();if(name=="0"){error("默认图层不能删除。");return;}
    for(const auto& e:canvas()->document->entities)if(e.layer==name){error("图层仍含对象，请先移走或删除对象。");return;}
    if(io::DxfAdapter::sourceLayerInUse(*canvas()->document,name)){error("源文件块、布局或未支持对象仍引用此图层。");return;}
    auto next=canvas()->document->layers;next.remove(name);canvas()->document->changeLayers("删除图层",next);refresh();}
void MainWindow::exportPdf(){
    auto* c=canvas();
    QDialog dialog(this);dialog.setWindowTitle("导出工程 PDF");QFormLayout form(&dialog);
    auto* page=new QComboBox;page->addItem("A4",int(QPageSize::A4));page->addItem("A3",int(QPageSize::A3));page->addItem("A2",int(QPageSize::A2));page->addItem("Letter",int(QPageSize::Letter));page->addItem("Legal",int(QPageSize::Legal));form.addRow("纸张",page);
    auto* orientation=new QComboBox;orientation->addItem("纵向",int(QPageLayout::Portrait));orientation->addItem("横向",int(QPageLayout::Landscape));form.addRow("方向",orientation);
    auto* scale=new QComboBox;scale->addItems({"适合页面","1:1","1:2","1:5","2:1","5:1","自定义"});form.addRow("比例（纸面 : 图纸）",scale);
    auto* custom=number(1,0.000001,1e6);custom->setSuffix(" mm / 图纸单位");custom->setEnabled(false);form.addRow("自定义比例",custom);
    auto* margin=number(10,0,100);margin->setSuffix(" mm");form.addRow("页边距",margin);
    auto* color=new QCheckBox("彩色打印（取消则黑白）");color->setChecked(true);form.addRow(color);
    auto* lineWeight=new QCheckBox("按图层 / 对象线宽打印");lineWeight->setChecked(true);form.addRow(lineWeight);
    auto* hint=new QLabel("1:1 表示图纸单位按声明单位换算到纸面毫米；未声明单位时按 1 图形单位 = 1 mm。\n适合页面会自动缩放到页边距内；线宽为真实毫米宽度。");hint->setWordWrap(true);form.addRow(hint);
    connect(scale,&QComboBox::currentIndexChanged,&dialog,[=](int index){custom->setEnabled(index==6);});
    if(!dialogButtons(dialog,form))return;

    auto path=QFileDialog::getSaveFileName(this,"导出 PDF",c->document->title+".pdf","PDF (*.pdf)");if(path.isEmpty())return;if(!path.endsWith(".pdf",Qt::CaseInsensitive))path+=".pdf";
    try{for(int i=0;i<tabs_->count();++i){auto* open=qobject_cast<CadCanvas*>(tabs_->widget(i));if(!open)continue;io::protectSources(*open->document,path);if(io::sameFile(open->document->path,path))throw std::runtime_error("禁止将 PDF 覆盖已打开的源图纸。");}}catch(const std::exception& e){error(exceptionText(e));return;}
    QSaveFile file(path);file.setDirectWriteFallback(false);if(!file.open(QIODevice::WriteOnly)){error("无法创建 PDF："+file.errorString());return;}
    QStringList renderWarnings;
    try {
        QPdfWriter writer(&file);
        writer.setPageSize(QPageSize(QPageSize::PageSizeId(page->currentData().toInt())));
        writer.setPageOrientation(QPageLayout::Orientation(orientation->currentData().toInt()));
        writer.setResolution(300);
        QPainter painter(&writer);
        if(!painter.isActive()){file.cancelWriting();error("无法创建 PDF。");return;}
        const double pixelsPerMm=writer.resolution()/25.4;
        QRectF target(0,0,writer.width(),writer.height());
        const double marginPixels=margin->value()*pixelsPerMm;
        target.adjust(marginPixels,marginPixels,-marginPixels,-marginPixels);
        if(target.width()<=1||target.height()<=1){file.cancelWriting();error("页边距过大，页面没有可打印区域。");return;}
        CadCanvas::RenderOptions options;
        options.monochrome=!color->isChecked();
        options.color=true;
        options.useLineWeight=lineWeight->isChecked();
        options.pixelsPerMm=pixelsPerMm;
        options.center=c->document->bounds().center();
        options.fit=scale->currentIndex()==0;
        double mmPerUnit=c->document->mmPerUnit();
        if(!std::isfinite(mmPerUnit)||mmPerUnit<=0)mmPerUnit=1;
        static const double ratios[]={1,1,0.5,0.2,2,5};
        options.paperMmPerUnit=options.fit?1:(scale->currentIndex()==6?custom->value():ratios[scale->currentIndex()]*mmPerUnit);
        c->renderDocument(painter,target,options,&renderWarnings);painter.end();
        for(const auto& warning:renderWarnings)log(warning);
        if(options.fit)log("已导出 PDF：适合页面，线宽"+QString(lineWeight->isChecked()?"按实际毫米":"恒定") + "，路径："+path);
        else log(QString("已导出 PDF：比例 %1，线宽%2，路径：%3").arg(scale->currentText(),lineWeight->isChecked()?"按实际毫米":"恒定",path));
    }catch(const std::exception& e){file.cancelWriting();error(exceptionText(e));return;}
    if(!file.commit())error("PDF 原子保存失败："+file.errorString());
}
void MainWindow::initExtensions() {
    plugins_.add(std::make_unique<plugin::SamplePlugin>());
    plugins_.initializeAll(registry_);
    registry_.add("SELFTEST",{"CHECK"},[this](const QString&){runSelfTestUi();return true;});
    registry_.add("SCRIPT",{"MACRO"},[this](const QString&){runScriptUi();return true;});
    aiAssistant_=new ai::AiAssistant(this);
    aiAssistant_->setContextProvider([this]{return ai::summarize(*canvas()->document);});
    aiAssistant_->setCommandExecutor([this](const QString& cmd){executeCommand(cmd);});
    auto* dock=new QDockWidget("AI 助手",this);dock->setObjectName("aiAssistantDock");dock->setWidget(aiAssistant_);
    addDockWidget(Qt::RightDockWidgetArea,dock);dock->hide();
}
void MainWindow::runSelfTestUi() {
    auto r=diag::runSelfTest();
    log("自检结果:\n"+r.report);
    if(r.ok)QMessageBox::information(this,"自检","全部通过。\n"+r.report);
    else QMessageBox::warning(this,"自检","存在失败项:\n"+r.report);
}
void MainWindow::runScriptUi() {
    auto path=QFileDialog::getOpenFileName(this,"运行脚本 / 宏",{},"CAD 脚本 (*.cadscript *.txt);;所有文件 (*)");
    QString script;
    if(!path.isEmpty()){QFile f(path);if(f.open(QIODevice::ReadOnly))script=QString::fromUtf8(f.readAll());}
    else{bool ok=false;script=QInputDialog::getMultiLineText(this,"运行脚本 / 宏","每行一条命令，# 为注释:",{},&ok);if(!ok)return;}
    auto logText=plugin::runScript(script,[this](const QString& line){executeCommand(line);return true;});
    log("脚本执行:\n"+logText);
}
void MainWindow::panelize() {
    auto* c=canvas();
    if(jobsByCanvas_.value(c)>0){log("当前文档有后台任务，请稍后拼版。");return;}
    if(c->document->units==0&&QMessageBox::question(this,"确认未声明的图纸单位","该图纸未声明单位。打开拼版后，请在“原图外轮廓选择 → 原图坐标单位”核对或选择实际单位。初始预览暂按毫米显示。\n继续打开拼版？",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
    auto* dialog=new PanelizationDialog(*c->document,c->selection,settings_.value("converter").toString(),this);
    dialog->setModal(false); // modeless: main window stays interactive (no blocking second-level dialog)
    dialog->setWindowState(dialog->windowState()|Qt::WindowMaximized);
    dialog->onDrawing=[this](Document d){addDocument(std::move(d));canvas()->fitDrawing();canvas()->setFocus();log("材料排布图已在新标签打开；不自动保存，请 Ctrl+S。");};
    connect(dialog,&QDialog::finished,this,[this,dialog](int r){
        if(r==QDialog::Accepted){try{addDocument(dialog->outputDocument());canvas()->fitDrawing();canvas()->setFocus();log("拼版完成：结果已在新标签“PCB-FPC 拼版”打开。原图未修改，请 Ctrl+S 保存；尺寸来自实际外形。");}catch(const std::exception& e){log(QString("拼版输出失败：")+e.what());}}
        dialog->deleteLater();
    });
    dialog->show();dialog->raise();dialog->activateWindow();
}
void MainWindow::editProperties() {
    auto selected=canvas()->document->selected(canvas()->selection);
    if(selected.size()==1&&!selected[0].dimensionTextKey.isEmpty()){editText();return;}
    auto before=canvas()->document->selected(canvas()->selection,true);if(before.isEmpty()){log("请先选择可编辑对象。");return;}
    QDialog dialog(this);dialog.setWindowTitle("对象 / 批量属性");QFormLayout form(&dialog);auto* layer=new QComboBox;layer->addItem("保持原图层");for(const auto& l:canvas()->document->layers)if(l.visible&&!l.locked)layer->addItem(l.name);form.addRow("图层",layer);
    auto* color=new QComboBox;color->addItems({"保持原颜色","随图层","自定义"});form.addRow("颜色",color);
    auto* lineType=new QComboBox;lineType->addItem("保持原线型");lineType->addItem("随图层");for(const auto& name:style::lineTypeNames())if(name!="BYLAYER")lineType->addItem(name);form.addRow("线型",lineType);
    auto* lineWeight=new QComboBox;lineWeight->addItem("保持原线宽");lineWeight->addItem("随图层");
    for(double mm:{0.05,0.09,0.13,0.15,0.18,0.20,0.25,0.30,0.35,0.40,0.50,0.60,0.70,0.80,1.00,1.20,1.40,1.58,2.00})lineWeight->addItem(value(mm,2)+" mm",mm);
    form.addRow("线宽",lineWeight);
    QVector<QPair<QDoubleSpinBox*,QDoubleSpinBox*>> points;QDoubleSpinBox *radius=nullptr,*height=nullptr,*lineTypeScale=nullptr,*textRotation=nullptr,*textWidth=nullptr;QLineEdit* text=nullptr;QComboBox *textH=nullptr,*textV=nullptr;
    auto original=before[0];if(before.size()==1){if(original.kind!=Kind::Ellipse)for(qsizetype i=0;i<original.points.size();++i){auto* x=number(original.points[i].x());auto* y=number(original.points[i].y());points.append(qMakePair(x,y));form.addRow(QString("点 %1 X").arg(i+1),x);form.addRow(QString("点 %1 Y").arg(i+1),y);}
        if(original.kind==Kind::Circle||original.kind==Kind::Arc){radius=number(original.radius,0.000001);form.addRow("半径",radius);}
        if(original.kind==Kind::Text||original.kind==Kind::Dimension){text=new QLineEdit(original.text);form.addRow("文字 / 标注 <> = 实测值",text);}
        if(original.kind==Kind::Text||original.kind==Kind::Dimension){height=number(original.height>geo::epsilon?original.height:2,0.000001);form.addRow(original.kind==Kind::Text?"文字高度":"标注字高",height);}
        if(original.kind==Kind::Text){
            textRotation=number(original.rotation);form.addRow("文字旋转角 (°)",textRotation);
            textWidth=number(original.textWidthFactor,0.000001,100);form.addRow("文字宽度因子",textWidth);
            textH=new QComboBox;textH->addItems({"左对齐","居中","右对齐"});textH->setCurrentIndex(std::clamp(original.textHorizontal,0,2));form.addRow("水平对齐",textH);
            textV=new QComboBox;textV->addItems({"基线","底部","居中","顶部"});textV->setCurrentIndex(std::clamp(original.textVertical,0,3));form.addRow("垂直对齐",textV);
        }
        lineTypeScale=number(original.lineTypeScale,0.000001,1e6);form.addRow("线型比例",lineTypeScale);
        if(original.lineType.isEmpty())lineType->setCurrentIndex(1);
        else {int index=lineType->findText(original.lineType,Qt::MatchFixedString);if(index>0)lineType->setCurrentIndex(index);}
        if(original.lineWeight<0)lineWeight->setCurrentIndex(1);
        else {int index=lineWeight->findData(original.lineWeight);if(index>0)lineWeight->setCurrentIndex(index);}
    }
    if(!dialogButtons(dialog,form))return;
    QColor chosen;if(color->currentIndex()==2){chosen=QColorDialog::getColor(Qt::white,this,"对象颜色");if(!chosen.isValid())return;}
    auto after=before;if(after.size()==1){for(qsizetype i=0;i<points.size();++i)after[0].points[i]={points[i].first->value(),points[i].second->value()};
        if(radius)after[0].radius=radius->value();
        if(text)after[0].text=text->text();
        if(height)after[0].height=height->value();
        if(lineTypeScale)after[0].lineTypeScale=lineTypeScale->value();
        if(textRotation)after[0].rotation=textRotation->value();
        if(textWidth)after[0].textWidthFactor=textWidth->value();
        if(textH)after[0].textHorizontal=textH->currentIndex();
        if(textV)after[0].textVertical=textV->currentIndex();
        if(after[0].kind==Kind::Line&&geo::length(after[0].points[0],after[0].points[1])<geo::epsilon){error("不能生成零长度直线。");return;}
        if(after[0].kind==Kind::Rectangle&&after[0].points!=original.points)after[0].kind=Kind::Polyline;}
    for(auto& e:after){if(layer->currentIndex()>0)e.layer=layer->currentText();if(color->currentIndex()==1)e.color={};else if(chosen.isValid())e.color=chosen;
        if(lineType->currentIndex()==1)e.lineType.clear();else if(lineType->currentIndex()>1)e.lineType=lineType->currentText();
        if(lineWeight->currentIndex()==1)e.lineWeight=-1;else if(lineWeight->currentIndex()>1)e.lineWeight=lineWeight->currentData().toDouble();}
    canvas()->document->commit("修改属性",before,after);canvas()->synchronize();results_->clear();refresh();
}
void MainWindow::editText() {
    auto* c=canvas();auto selected=c->document->selected(c->selection);
    if(selected.size()!=1){log("请先选择一个文字或标注文字对象。");return;}
    auto original=selected.first();
    if(!c->document->textEditable(original.id)){log("此对象不能编辑文字：图层已锁定，或该预览不支持安全文字编辑。");return;}
    bool external=!original.dimensionTextKey.isEmpty();
    QDialog dialog(this);dialog.setObjectName("textEditDialog");dialog.setWindowTitle(external?"编辑标注文字 / 公差":"编辑文字 / 标注");QFormLayout form(&dialog);
    auto* input=new QLineEdit(external?original.dimensionTextOverride:original.text);input->setObjectName("textOverrideInput");input->setMinimumWidth(360);form.addRow("文字内容",input);
    auto* height=number(original.height,0.000001,1e6);height->setObjectName("textHeightInput");form.addRow("文字高度（图纸单位）",height);double initialHeight=height->value();
    QPointF position=original.points.value(0);
    if(original.kind==Kind::Dimension){auto parts=dimension::graphics(original,c->document->units);if(parts.isEmpty()){error("标注数据不完整，无法编辑文字位置。");return;}position=parts.last().points.first();}
    auto* x=number(position.x());x->setObjectName("textPositionX");auto* y=number(position.y());y->setObjectName("textPositionY");
    double initialX=x->value(),initialY=y->value();
    form.addRow("文字位置 X",x);form.addRow("文字位置 Y",y);
    auto* hint=new QLabel(external?"<> = 原实测值；%%P 或 ± = 正负公差。\n可修改文字、字高和位置，不改变板框、尺寸线或箭头。":"<> = 标注实测值；%%P 或 ± = 正负公差。\n可调整字高 / 文字位置；选中文字后也可直接拖动。");form.addRow(hint);
    auto* preview=new QLabel;preview->setObjectName("textOverridePreview");preview->setTextFormat(Qt::PlainText);form.addRow("显示预览",preview);
    auto updatePreview=[=]{auto text=input->text();if(external)text.replace("<>",original.dimensionAutoText);
        else if(original.kind==Kind::Dimension){auto label=original;label.text=text;text=dimension::label(label,c->document->units);}
        preview->setText(text::display(text));};
    connect(input,&QLineEdit::textChanged,&dialog,[=]{updatePreview();});updatePreview();input->selectAll();
    if(!dialogButtons(dialog,form))return;
    auto nextPosition=QPointF(x->value()==initialX?position.x():x->value(),y->value()==initialY?position.y():y->value());
    if(!c->document->editText(original.id,input->text(),height->value()==initialHeight?original.height:height->value(),nextPosition)){error("请输入有效字高、位置和单行文字。外部标注仅支持普通文字、一个 <> 占位符和 %%P / ± 公差，不支持 MTEXT 格式命令。");return;}
    c->synchronize();results_->clear();refresh();
}
static QString startupTutorialHtml() {
    return QStringLiteral(
    "<h2 style='margin-bottom:4px;'>欢迎使用 CAD · Qiao</h2>"
    "<p style='color:#555;'>PCB / FPC 二维绘图与测量工具。以下是快速上手操作教程。</p>"
    "<h3>视图导航</h3><ul>"
    "<li><b>滚轮</b> 缩放；<b>中键拖动</b> 平移；<b>方向键</b> 移动视图（Shift 加速、Ctrl 微调）；<b>+ / -</b> 缩放；<b>Home</b> 显示全部。</li>"
    "<li><b>拖放打开</b>：把 .dxf / .dwg / .stp / .step 文件直接拖到窗口即可自动导入打开（与 文件 → 打开 相同，DWG 仍需转换器）。</li>"
    "<li>方向键在画布获得焦点时移动视图；光标在命令栏时仍正常移动文字光标。单击画布即可重新聚焦。</li>"
    "<li>视图 → 框选缩放：拖一个矩形放大该区域；视图 → 居中选中对象可快速定位。</li></ul>"
    "<h3>选择对象</h3><ul>"
    "<li>单击选择；<b>Shift</b> 加选 / 减选。</li>"
    "<li>左→右拖动 = 窗口选择（完全包含）；右→左 = 交叉选择（触碰即选）。</li>"
    "<li>单击对象后右侧显示属性；双击属性或点“编辑 / 批量修改属性”可修改。</li>"
    "<li>双击文字 / 标注文字，或选中后按 Ctrl+E 可编辑内容和公差；外部标注仅修改显示文字，不改变几何尺寸。%%P 显示为 ±。</li></ul>"
    "<h3>绘图</h3><ul>"
    "<li>工具栏或命令：<b>LINE</b> 直线、<b>CIRCLE</b> 圆、<b>ARC</b> 圆弧、<b>PL</b> 多段线、<b>REC</b> 矩形、<b>TEXT</b> 文字。</li>"
    "<li>精确输入：<b>10,20</b> 绝对坐标；<b>@5,0</b> 相对坐标；<b>20&lt;45</b> 距离&lt;角度。</li>"
    "<li><b>Esc</b> 返回选择；多段线 <b>Enter</b> 完成、<b>C</b> 闭合。</li>"
    "<li><b>F3</b> 对象捕捉、<b>F8</b> 正交、<b>F10</b> 极轴、<b>F7</b> 网格。</li></ul>"
    "<h3>测量与标注（mm / mil 双单位）</h3><ul>"
    "<li><b>对象间距</b>（命令 <b>GAP</b> / <b>MEASURE</b>）：依次单击两个对象。直线按中心到中心、圆 / 弧按边到边，线宽自动计入；结果同时显示 mm 与 mil，并在图纸上生成一条标注。</li>"
    "<li>标注：<b>DIM</b> 对齐、<b>DIMLINEAR</b> 水平/垂直、<b>DIMRADIUS</b> 半径、<b>DIMDIAMETER</b> 直径、<b>DIMANGULAR</b> 角度；双击标注文字可修改内容和公差。</li>"
    "<li><b>DI</b> 距离、<b>ID</b> 坐标；左侧“标注测量”面板实时显示并记录，单击记录可定位对象。</li>"
    "<li>状态栏坐标为 mm / mil 双单位；视图 → <b>设置坐标原点</b> 以当前光标为原点，<b>重置坐标原点</b> 回到 (0,0)。</li></ul>"
    "<h3>图层与工程分析</h3><ul>"
    "<li>右侧“图层管理”：新增 / 删除 / 可见 / 锁定 / 颜色 / 线宽。</li>"
    "<li>工程分析：板框、孔径、间距、焊盘、工艺边、重复；选区优先，单击结果定位图形。</li></ul>"
    "<h3>文件与编辑</h3><ul>"
    "<li><b>Ctrl+N</b> 新建、<b>Ctrl+O</b> 打开、<b>Ctrl+S</b> 保存、<b>Ctrl+Shift+S</b> 另存为。</li>"
    "<li>原生读写 ASCII DXF；DWG 可直接读取（保存 DWG 需 ODA）；可导出 PDF。</li>"
    "<li>每 60 秒后台生成恢复快照，不覆盖原图；异常退出后从“文件 → 恢复未保存图纸”恢复副本，并另存为。快照不替代手动保存。</li>"
    "<li><b>Ctrl+Z</b> 撤销、<b>Ctrl+Y</b> 恢复、<b>Delete</b> 删除未锁定对象。</li>"
    "<li>编辑命令：OFFSET 偏移、ROTATE 旋转、SCALE 缩放、FILLET 圆角、CHAMFER 倒角、ARRAY 阵列、TRIM 修剪、EXTEND 延伸、EXPLODE 分解、JOIN 合并。</li></ul>"
    "<p style='color:#555;'>完整说明见“帮助 → 关于”与 docs/USER_GUIDE.md。点击“开始使用”进入绘图界面。</p>");
}
void MainWindow::showStartupTutorial(bool startup) {
    const QString key="ui/showStartupTutorial";
    if(startup&&!settings_.value(key,true).toBool())return;
    QDialog dialog(this);dialog.setWindowTitle("操作教程 · 快速上手");dialog.resize(760,600);
    auto* layout=new QVBoxLayout(&dialog);
    auto* browser=new QTextBrowser;browser->setHtml(startupTutorialHtml());layout->addWidget(browser,1);
    auto* check=new QCheckBox("启动时显示本教程");check->setChecked(settings_.value(key,true).toBool());layout->addWidget(check);
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok);buttons->button(QDialogButtonBox::Ok)->setText("开始使用");layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    dialog.exec();
    settings_.setValue(key,check->isChecked());
    if(canvas())canvas()->setFocus();
}
void MainWindow::showRecoveryDialog(bool startup) {
    auto entries=recovery_->available();
    // Do not offer snapshots that are already open in this window.
    for(auto it=entries.begin();it!=entries.end();) {
        bool open=false;for(int i=0;i<tabs_->count();++i)open|=tabs_->widget(i)->property("recoveredFrom").toString()==it->filePath;
        if(open)it=entries.erase(it);else ++it;
    }
    if(entries.isEmpty()){if(!startup)log("没有待恢复的快照。自动恢复目录："+recovery_->directory());return;}
    QDialog dialog(this);dialog.setObjectName("recoveryDialog");dialog.setWindowTitle("恢复未保存图纸");dialog.resize(800,460);
    QVBoxLayout layout(&dialog);auto* hint=new QLabel("发现上次退出后保留的恢复快照。恢复只打开副本，原 DXF / DWG 不会被覆盖。\n每 60 秒检查并排队生成快照；恢复后请另存为。损坏快照可保留或明确丢弃。");hint->setWordWrap(true);layout.addWidget(hint);
    auto* list=new QListWidget;list->setObjectName("recoveryEntries");list->setSelectionMode(QAbstractItemView::ExtendedSelection);layout.addWidget(list,1);
    for(const auto& entry:entries) {
        auto label=entry.title+" · "+(entry.savedAt.isValid()?entry.savedAt.toLocalTime().toString("yyyy-MM-dd HH:mm:ss"):"时间未知");
        label+="\n"+(entry.originalPath.isEmpty()?"未命名图纸":entry.originalPath);
        if(!entry.error.isEmpty())label+="\n无法读取："+entry.error;
        auto* item=new QListWidgetItem(label,list);item->setData(Qt::UserRole,entry.filePath);item->setToolTip(entry.filePath);
    }
    auto* buttons=new QDialogButtonBox;auto* restore=buttons->addButton("恢复选中",QDialogButtonBox::ActionRole);restore->setObjectName("restoreRecoveryButton");
    auto* discard=buttons->addButton("丢弃选中…",QDialogButtonBox::ActionRole);discard->setObjectName("discardRecoveryButton");
    auto* later=buttons->addButton("稍后处理",QDialogButtonBox::RejectRole);layout.addWidget(buttons);
    auto update=[=]{bool selected=!list->selectedItems().isEmpty();restore->setEnabled(selected);discard->setEnabled(selected);};
    connect(list,&QListWidget::itemSelectionChanged,&dialog,update);update();connect(later,&QPushButton::clicked,&dialog,&QDialog::reject);
    connect(restore,&QPushButton::clicked,&dialog,[&]{
        // Heavy read / SHA-256 / parse runs in a worker: a 256 MiB snapshot must
        // not freeze the GUI. Path + session-lock validation stays here (fast).
        auto pending=std::make_shared<int>(0);
        for(auto* item:list->selectedItems()) {
            auto path=item->data(Qt::UserRole).toString();auto it=std::find_if(entries.cbegin(),entries.cend(),[&](const auto& entry){return entry.filePath==path;});
            if(it==entries.cend())continue;
            QString canonical;
            try{canonical=recovery_->prepareRestore(*it);}catch(const std::exception& e){log(exceptionText(e));QMessageBox::warning(&dialog,"恢复未完成",exceptionText(e));continue;}
            auto original=it->originalPath;auto title=it->title;
            item->setFlags(Qt::NoItemFlags); // prevent a second restore of the same entry
            ++(*pending);
            auto cancelled=std::make_shared<std::atomic_bool>(false);
            auto* progress=new QProgressDialog("正在恢复快照…","取消",0,0,&dialog);progress->setWindowModality(Qt::WindowModal);progress->setMinimumDuration(0);progress->show();
            connect(progress,&QProgressDialog::canceled,&dialog,[cancelled]{cancelled->store(true);});
            auto* watcher=new QFutureWatcher<RestoreResult>(&dialog);
            connect(watcher,&QFutureWatcher<RestoreResult>::finished,&dialog,[this,watcher,progress,cancelled,item,path,original,title,pending,list,&dialog]{
                progress->deleteLater();auto r=watcher->result();watcher->deleteLater();--(*pending);
                if(cancelled->load()){log("恢复已取消；快照保留。");item->setFlags(Qt::ItemIsSelectable|Qt::ItemIsEnabled);}
                else if(!r.error.isEmpty()){log(r.error);QMessageBox::warning(&dialog,"恢复未完成",r.error);item->setFlags(Qt::ItemIsSelectable|Qt::ItemIsEnabled);}
                else{
                    addDocument(std::move(r.document),path);canvas()->setProperty("recoveredFrom",path);
                    // The restored copy must get its own durable snapshot before the
                    // old one is discarded; trigger it now that tracking exists.
                    recovery_->captureNow();
                    log("已恢复副本："+title+"；原文件："+(original.isEmpty()?"未命名":original)+"。请另存为，恢复前的撤销历史不保留。");
                    delete list->takeItem(list->row(item));
                }
                if(*pending==0&&list->count()==0)dialog.accept();
            });
            watcher->setFuture(QtConcurrent::run([canonical,cancelled]{RestoreResult r;try{r.document=RecoveryManager::readSnapshot(canonical);}catch(const std::exception& e){r.error=QString::fromUtf8(e.what());}return r;}));
        }
        recovery_->captureNow();if(*pending==0&&list->count()==0)dialog.accept();
    });
    connect(discard,&QPushButton::clicked,&dialog,[&]{
        if(QMessageBox::question(&dialog,"丢弃恢复快照","确定永久删除选中的恢复快照？原图不会被删除。",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        for(auto* item:list->selectedItems()) {
            RecoveryEntry entry;entry.filePath=item->data(Qt::UserRole).toString();QString error;
            if(recovery_->discard(entry,&error))delete item;else {log(error);QMessageBox::warning(&dialog,"无法丢弃",error);}
        }
        if(list->count()==0)dialog.accept();
    });
    dialog.exec();
    if(canvas())canvas()->setFocus();
}
void MainWindow::editSelected(QString op) {
    auto before=canvas()->document->selected(canvas()->selection,true);if(before.isEmpty()&&op!="清理"){log("请先选择可编辑对象。");return;}
    auto it=editOps_.find(op);
    if(it==editOps_.end()){log("未知编辑命令: "+op);return;}
    try{QVector<Entity> after;bool replace=true;
        if(!it.value()(before,after,replace))return;
        for(auto& e:after)if(!e.id)e.id=canvas()->document->allocateId();
        canvas()->document->commit(op,replace?before:QVector<Entity>{},after);QSet<EntityId> ids;for(const auto& e:after)ids.insert(e.id);canvas()->selectIds(ids);canvas()->synchronize();results_->clear();refresh();log(op+"完成。");
    }catch(const std::exception& e){error(exceptionText(e));}
}
void MainWindow::initEditOps() {
    using H=std::function<bool(QVector<Entity>&,QVector<Entity>&,bool&)>;
    auto add=[this](const QString& name,H h){editOps_.insert(name,h);};
    add("旋转",[this](QVector<Entity>& before,QVector<Entity>& after,bool&){QDialog dialog(this);dialog.setWindowTitle("旋转");QFormLayout form(&dialog);QVector<QPointF> extrema;for(const auto& e:before){auto b=e.bounds();extrema+={b.topLeft(),b.bottomRight()};}auto center=geo::bounds(extrema).center();auto* x=number(center.x());auto* y=number(center.y());auto* degrees=number(90);form.addRow("中心 X",x);form.addRow("中心 Y",y);form.addRow("角度 (°，逆时针)",degrees);if(!dialogButtons(dialog,form))return false;after=before;for(auto& e:after)e.rotate({x->value(),y->value()},degrees->value());return true;});
    add("偏移",[this](QVector<Entity>& before,QVector<Entity>& after,bool& replace){bool ok=false;double amount=QInputDialog::getDouble(this,"偏移","正值：圆/闭合轮廓外扩，直线向左",1,-1e6,1e6,4,&ok);if(!ok)return false;for(const auto& e:before)after.append(edit::offset(e,amount));replace=false;return true;});
    add("缩放",[this](QVector<Entity>& before,QVector<Entity>& after,bool&){QDialog dialog(this);dialog.setWindowTitle("缩放");QFormLayout form(&dialog);QVector<QPointF> extrema;for(const auto& e:before){auto b=e.bounds();extrema+={b.topLeft(),b.bottomRight()};}auto center=geo::bounds(extrema).center();auto* x=number(center.x());auto* y=number(center.y());auto* factor=number(2,0.000001,1e12);form.addRow("中心 X",x);form.addRow("中心 Y",y);form.addRow("比例（>1 放大）",factor);if(!dialogButtons(dialog,form))return false;after=before;for(auto& e:after)e=edit::scale(e,{x->value(),y->value()},factor->value());return true;});
    add("圆角",[this](QVector<Entity>& before,QVector<Entity>& after,bool&){if(before.size()!=2)throw std::runtime_error("圆角需要选择两条直线。");bool ok=false;double radius=QInputDialog::getDouble(this,"圆角","圆角半径",1,0.000001,1e6,6,&ok);if(!ok)return false;auto r=edit::fillet(before[0],before[1],radius);after={r.first,r.second,r.arc};return true;});
    add("倒角",[this](QVector<Entity>& before,QVector<Entity>& after,bool&){if(before.size()!=2)throw std::runtime_error("倒角需要选择两条直线。");QDialog dialog(this);dialog.setWindowTitle("倒角");QFormLayout form(&dialog);auto* first=number(1,0.000001,1e6);auto* second=number(1,0.000001,1e6);form.addRow("第一条直线倒角距离",first);form.addRow("第二条直线倒角距离",second);if(!dialogButtons(dialog,form))return false;auto r=edit::chamfer(before[0],before[1],first->value(),second->value());after={r.first,r.second,r.connector};return true;});
    add("分解",[](QVector<Entity>& before,QVector<Entity>& after,bool&){for(const auto& e:before)after+=edit::explode(e);return true;});
    add("合并",[](QVector<Entity>& before,QVector<Entity>& after,bool&){after={edit::join(before)};return true;});
    add("修剪",[this](QVector<Entity>& before,QVector<Entity>& after,bool&){return trimExtendOp(before,after,false);});
    add("延伸",[this](QVector<Entity>& before,QVector<Entity>& after,bool&){return trimExtendOp(before,after,true);});
    add("阵列",[this](QVector<Entity>& before,QVector<Entity>& after,bool& replace){bool ok=false;int rows=QInputDialog::getInt(this,"阵列","行数（含原对象）",2,1,100,1,&ok);if(!ok)return false;int columns=QInputDialog::getInt(this,"阵列","列数（含原对象）",2,1,100,1,&ok);if(!ok)return false;
        double dx=QInputDialog::getDouble(this,"阵列","列距 ΔX",10,-1e6,1e6,4,&ok);if(!ok)return false;double dy=QInputDialog::getDouble(this,"阵列","行距 ΔY",10,-1e6,1e6,4,&ok);if(!ok)return false;
        if(rows*columns*before.size()>10000)throw std::runtime_error("单次阵列最多 10000 个对象。");
        for(int i=0;i<rows;++i)for(int j=0;j<columns;++j)if(i||j)for(const auto& e:before){auto copy=edit::clone(e);copy.readOnly=false;copy.translate({j*dx,i*dy});after.append(copy);}
        replace=false;return true;});
    add("清理",[this](QVector<Entity>& before,QVector<Entity>&,bool&){auto findings=engineering::duplicates(scopeEntities());QSet<EntityId> remove;for(const auto& f:findings){QList<EntityId> ids=f.ids.values();std::sort(ids.begin(),ids.end());for(qsizetype i=1;i<ids.size();++i)if(canvas()->document->editable(ids[i]))remove.insert(ids[i]);}before=canvas()->document->selected(remove,true);if(before.isEmpty()){log("没有可清理的重复对象。");return false;}
        QStringList candidates;for(const auto& e:before)candidates.append(QString("ID %1 · %2 · 图层 %3").arg(e.id).arg(e.typeName(),e.layer));
        QDialog confirm(this);confirm.setWindowTitle("确认清理重复对象");QVBoxLayout layout(&confirm);layout.addWidget(new QLabel(QString("将删除以下 %1 个对象，保留每组中 ID 最小的对象：").arg(before.size())));auto* list=new QListWidget;list->addItems(candidates);layout.addWidget(list);QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);layout.addWidget(&buttons);connect(&buttons,&QDialogButtonBox::accepted,&confirm,&QDialog::accept);connect(&buttons,&QDialogButtonBox::rejected,&confirm,&QDialog::reject);return confirm.exec()==QDialog::Accepted;});
    add("布尔",[this](QVector<Entity>& before,QVector<Entity>& after,bool&){if(before.size()!=2)throw std::runtime_error("布尔运算需要选择两个闭合轮廓。");bool ok=false;
        auto choice=QInputDialog::getItem(this,"布尔","运算",{"并集","差集","交集"},0,false,&ok);if(!ok)return false;
        auto o=choice=="并集"?edit::BoolOp::Union:choice=="差集"?edit::BoolOp::Difference:edit::BoolOp::Intersection;
        after=edit::booleanOp(before[0],before[1],o);return true;});
    add("打断",[this](QVector<Entity>& before,QVector<Entity>& after,bool&){if(before.size()!=1)throw std::runtime_error("打断需要选择一个直线/开放多段线。");
        QDialog d(this);d.setWindowTitle("打断");QFormLayout f(&d);auto* x=number(canvas()->cursorPoint().x());auto* y=number(canvas()->cursorPoint().y());f.addRow("断点 X",x);f.addRow("断点 Y",y);if(!dialogButtons(d,f))return false;
        after=edit::breakAt(before[0],{x->value(),y->value()});return true;});
    add("拉长",[this](QVector<Entity>& before,QVector<Entity>& after,bool&){if(before.size()!=1)throw std::runtime_error("拉长需要选择一条直线。");bool ok=false;
        double delta=QInputDialog::getDouble(this,"拉长","增量（正=加长）",1,-1e6,1e6,4,&ok);if(!ok)return false;
        auto ep=QInputDialog::getItem(this,"拉长","端点",{"起点","终点"},1,false,&ok);if(!ok)return false;
        after={edit::lengthen(before[0],delta,ep=="起点"?0:1)};return true;});
    add("对齐",[this](QVector<Entity>& before,QVector<Entity>& after,bool&){if(before.isEmpty())throw std::runtime_error("对齐需要选择对象。");
        QDialog d(this);d.setWindowTitle("对齐");QFormLayout f(&d);
        auto* s1x=number(0);auto* s1y=number(0);auto* s2x=number(1);auto* s2y=number(0);auto* d1x=number(0);auto* d1y=number(0);auto* d2x=number(0);auto* d2y=number(2);
        f.addRow("源1 X",s1x);f.addRow("源1 Y",s1y);f.addRow("源2 X",s2x);f.addRow("源2 Y",s2y);f.addRow("目标1 X",d1x);f.addRow("目标1 Y",d1y);f.addRow("目标2 X",d2x);f.addRow("目标2 Y",d2y);
        if(!dialogButtons(d,f))return false;
        after=edit::align(before,{s1x->value(),s1y->value()},{s2x->value(),s2y->value()},{d1x->value(),d1y->value()},{d2x->value(),d2y->value()});return true;});
    add("拉伸",[this](QVector<Entity>& before,QVector<Entity>& after,bool&){if(before.isEmpty())throw std::runtime_error("拉伸需要选择对象。");
        QDialog d(this);d.setWindowTitle("拉伸");QFormLayout f(&d);
        auto* x1=number(0);auto* y1=number(0);auto* x2=number(10);auto* y2=number(10);auto* dx=number(5);auto* dy=number(0);
        f.addRow("窗 X1",x1);f.addRow("窗 Y1",y1);f.addRow("窗 X2",x2);f.addRow("窗 Y2",y2);f.addRow("ΔX",dx);f.addRow("ΔY",dy);
        if(!dialogButtons(d,f))return false;
        QRectF w(QPointF(x1->value(),y1->value()),QPointF(x2->value(),y2->value()));
        after=edit::stretchWindow(before,w.normalized(),{dx->value(),dy->value()});return true;});
    add("特性匹配",[](QVector<Entity>& before,QVector<Entity>& after,bool&){if(before.size()<2)throw std::runtime_error("特性匹配需先选源对象再选目标（≥2）。");
        after=edit::matchProperties(before[0],before.mid(1));before=before.mid(1);return true;});
}
bool MainWindow::trimExtendOp(QVector<Entity>& before,QVector<Entity>& after,bool extend) {
    bool ok=false;const QString op=extend?"延伸":"修剪";
    if(before.size()!=2)throw std::runtime_error("请选择一条目标直线和一个边界（直线/圆/圆弧/多段线）。");
    auto isLine=[](const Entity& e){return e.kind==Kind::Line&&e.points.size()==2;};
    if(!isLine(before[0])&&!isLine(before[1]))throw std::runtime_error("修剪/延伸需要至少一条有效直线目标。");
    int i=0;
    if(isLine(before[0])&&isLine(before[1])){
        QStringList labels;for(const auto& e:before)labels.append(QString("%1: %2,%3 → %4,%5").arg(e.id).arg(value(e.points[0].x()),value(e.points[0].y()),value(e.points[1].x()),value(e.points[1].y())));
        auto target=QInputDialog::getItem(this,op,"要修改的直线（另一条作为边界）",labels,0,false,&ok);if(!ok)return false;i=labels.indexOf(target);
    } else i=isLine(before[0])?0:1;
    const auto& boundary=before[1-i];
    if(boundary.kind!=Kind::Line&&boundary.kind!=Kind::Circle&&boundary.kind!=Kind::Arc&&boundary.kind!=Kind::Polyline&&boundary.kind!=Kind::Rectangle)
        throw std::runtime_error("边界支持直线、圆、圆弧或多段线。");
    auto endpoint=QInputDialog::getItem(this,op,"修改端点",{"起点","终点"},1,false,&ok);if(!ok)return false;
    after={edit::trimExtend(before[i],boundary,endpoint=="起点"?0:1,extend)};before={before[i]};
    return true;
}
void MainWindow::quickSelect() {
    QDialog d(this);d.setWindowTitle("快速选择");QFormLayout f(&d);
    auto* kind=new QComboBox;kind->addItems({"全部","直线","多段线","矩形","圆","圆弧","椭圆","文字","标注"});
    auto* layer=new QComboBox;layer->addItem("全部图层");for(auto it=canvas()->document->layers.cbegin();it!=canvas()->document->layers.cend();++it)layer->addItem(it.key());
    f.addRow("类型",kind);f.addRow("图层",layer);
    if(!dialogButtons(d,f))return;
    QMap<QString,Kind> km{{"直线",Kind::Line},{"多段线",Kind::Polyline},{"矩形",Kind::Rectangle},{"圆",Kind::Circle},{"圆弧",Kind::Arc},{"椭圆",Kind::Ellipse},{"文字",Kind::Text},{"标注",Kind::Dimension}};
    QSet<EntityId> ids;
    for(const auto& e:canvas()->document->entities){
        if(kind->currentText()!="全部"&&e.kind!=km[kind->currentText()])continue;
        if(layer->currentText()!="全部图层"&&e.layer!=layer->currentText())continue;
        ids.insert(e.id);
    }
    canvas()->selectIds(ids);refresh();log(QString("快速选择: %1 个对象。").arg(ids.size()));
}
void MainWindow::applyStyle() {
    auto sel=canvas()->document->selected(canvas()->selection,true);
    QDialog d(this);d.setWindowTitle("应用文字/标注样式");QFormLayout f(&d);
    auto* th=number(2.5,0.1,100);auto* dh=number(2.5,0.1,100);
    f.addRow("文字高度",th);f.addRow("标注字高",dh);
    if(!dialogButtons(d,f))return;
    QVector<Entity> after;
    for(auto e:sel){if(e.kind==Kind::Text)e.height=th->value();else if(e.kind==Kind::Dimension)e.height=dh->value();else continue;after.append(e);}
    if(after.isEmpty()){log("没有可应用样式的文字/标注。");return;}
    canvas()->document->commit("应用样式",sel,after);canvas()->synchronize();refresh();log("样式已应用。");
}
void MainWindow::layerIsolate(bool isolate) {
    auto doc=canvas()->document;
    if(isolate){
        QSet<QString> keep;
        auto sel=doc->selected(canvas()->selection);
        if(sel.isEmpty())keep.insert(doc->currentLayer);else for(const auto& e:sel)keep.insert(e.layer);
        layerVisBackup_.clear();
        auto next=doc->layers;
        for(auto it=next.begin();it!=next.end();++it){layerVisBackup_[it.key()]=it.value().visible;it.value().visible=keep.contains(it.key());}
        doc->changeLayers("图层隔离",next);layerIsolated_=true;
    }else{
        if(!layerIsolated_){log("当前未隔离图层。");return;}
        auto next=doc->layers;
        for(auto it=next.begin();it!=next.end();++it)if(layerVisBackup_.contains(it.key()))it.value().visible=layerVisBackup_[it.key()];
        doc->changeLayers("取消图层隔离",next);layerIsolated_=false;
    }
    canvas()->synchronize();refresh();
}
void MainWindow::layerMatch() {
    auto sel=canvas()->document->selected(canvas()->selection,true);
    if(sel.isEmpty()){log("请先选择要匹配图层的对象。");return;}
    QVector<Entity> after;for(auto e:sel){e.layer=canvas()->document->currentLayer;after.append(e);}
    canvas()->document->commit("图层匹配",sel,after);canvas()->synchronize();refresh();log("已匹配到当前图层。");
}
void MainWindow::blockDefine() {
    auto sel=canvas()->document->selected(canvas()->selection,true);
    if(sel.isEmpty()){log("请先选择要定义为块的对象。");return;}
    bool ok=false;auto name=QInputDialog::getText(this,"创建块","块名称:",QLineEdit::Normal,"BLOCK1",&ok);
    if(!ok||name.trimmed().isEmpty())return;
    canvas()->document->defineBlock(name.trimmed(),sel);
    log(QString("块「%1」已定义（%2 个对象）。可用 INSERT 插入。").arg(name).arg(sel.size()));
}
void MainWindow::blockInsert() {
    auto doc=canvas()->document;
    if(doc->blocks.isEmpty()){log("没有已定义的块。先用 BLOCK 创建。");return;}
    bool ok=false;auto name=QInputDialog::getItem(this,"插入块","选择块:",doc->blocks.keys(),0,false,&ok);
    if(!ok)return;
    QDialog d(this);d.setWindowTitle("插入点");QFormLayout f(&d);
    auto* x=number(canvas()->cursorPoint().x());auto* y=number(canvas()->cursorPoint().y());
    f.addRow("X",x);f.addRow("Y",y);
    if(!dialogButtons(d,f))return;
    auto ids=doc->insertBlock(name,{x->value(),y->value()});
    canvas()->selectIds(QSet<EntityId>(ids.begin(),ids.end()));canvas()->synchronize();refresh();
    log(QString("已插入块「%1」(%2 个对象)。").arg(name).arg(ids.size()));
}
void MainWindow::styleManager() {
    QDialog d(this);d.setWindowTitle("文字/标注样式管理");QVBoxLayout lay(&d);
    auto* table=new QTableWidget(0,3);table->setHorizontalHeaderLabels({"名称","文字高","标注高"});lay.addWidget(table);
    auto load=[&]{table->setRowCount(0);QSettings s;int n=s.beginReadArray("styles");
        for(int i=0;i<n;++i){s.setArrayIndex(i);int r=table->rowCount();table->insertRow(r);
            table->setItem(r,0,new QTableWidgetItem(s.value("name").toString()));
            table->setItem(r,1,new QTableWidgetItem(s.value("text").toString()));
            table->setItem(r,2,new QTableWidgetItem(s.value("dim").toString()));}
        s.endArray();};
    load();
    auto* row=new QHBoxLayout;auto* add=new QPushButton("保存当前为样式");auto* del=new QPushButton("删除");auto* apply=new QPushButton("应用到选中");
    row->addWidget(add);row->addWidget(del);row->addWidget(apply);lay.addLayout(row);
    connect(add,&QPushButton::clicked,&d,[&]{bool ok=false;auto name=QInputDialog::getText(&d,"样式名称","名称:",QLineEdit::Normal,"STYLE1",&ok);if(!ok||name.isEmpty())return;
        double th=QInputDialog::getDouble(&d,"文字高","文字高度",2.5,0.1,100,2,&ok);if(!ok)return;
        double dh=QInputDialog::getDouble(&d,"标注高","标注字高",2.5,0.1,100,2,&ok);if(!ok)return;
        QSettings s;int n=s.beginReadArray("styles");QVector<QVariantMap> all;
        for(int i=0;i<n;++i){s.setArrayIndex(i);all.append({{"name",s.value("name")},{"text",s.value("text")},{"dim",s.value("dim")}});}
        s.endArray();all.append({{"name",name},{"text",th},{"dim",dh}});
        s.beginWriteArray("styles");for(int i=0;i<all.size();++i){s.setArrayIndex(i);s.setValue("name",all[i]["name"]);s.setValue("text",all[i]["text"]);s.setValue("dim",all[i]["dim"]);}s.endArray();load();});
    connect(del,&QPushButton::clicked,&d,[&]{int r=table->currentRow();if(r<0)return;QString name=table->item(r,0)->text();
        QSettings s;int n=s.beginReadArray("styles");QVector<QVariantMap> all;
        for(int i=0;i<n;++i){s.setArrayIndex(i);if(s.value("name").toString()!=name)all.append({{"name",s.value("name")},{"text",s.value("text")},{"dim",s.value("dim")}});}
        s.endArray();s.beginWriteArray("styles");for(int i=0;i<all.size();++i){s.setArrayIndex(i);s.setValue("name",all[i]["name"]);s.setValue("text",all[i]["text"]);s.setValue("dim",all[i]["dim"]);}s.endArray();load();});
    connect(apply,&QPushButton::clicked,&d,[&]{int r=table->currentRow();if(r<0)return;
        double th=table->item(r,1)->text().toDouble(),dh=table->item(r,2)->text().toDouble();
        auto sel=canvas()->document->selected(canvas()->selection,true);QVector<Entity> after;
        for(auto e:sel){if(e.kind==Kind::Text)e.height=th;else if(e.kind==Kind::Dimension)e.height=dh;else continue;after.append(e);}
        if(after.isEmpty())return;
        canvas()->document->commit("应用样式",sel,after);canvas()->synchronize();refresh();});
    auto* close=new QPushButton("关闭");connect(close,&QPushButton::clicked,&d,&QDialog::accept);lay.addWidget(close);
    d.exec();
}
void MainWindow::xrefAttach() {
    auto path=QFileDialog::getOpenFileName(this,"附着外部参照",{},"DXF (*.dxf)");if(path.isEmpty())return;
    Document ref;
    try{ref=io::DxfAdapter::read(path);}catch(const std::exception& e){error(exceptionText(e));return;}
    QFileInfo fi(path);const QString layer="XREF:"+fi.completeBaseName();
    QDialog d(this);d.setWindowTitle("插入点");QFormLayout f(&d);
    auto* x=number(0);auto* y=number(0);f.addRow("X",x);f.addRow("Y",y);
    if(!dialogButtons(d,f))return;
    auto layers=canvas()->document->layers;
    Layer l;l.name=layer;l.locked=true;l.color=QColor("#8196a6");layers.insert(layer,l);
    canvas()->document->changeLayers("附着参照图层",layers);
    QVector<Entity> add;
    for(auto e:ref.entities){e.id=0;e.sourceKey.clear();e.sourceAttributes.clear();e.readOnly=true;e.layer=layer;e.translate({x->value(),y->value()});add.append(e);}
    canvas()->document->commit("附着外部参照",{},add);
    canvas()->synchronize();refresh();
    log(QString("已附着参照「%1」(%2 个对象, 图层 %3, 锁定)。").arg(fi.fileName()).arg(add.size()).arg(layer));
}
void MainWindow::xrefDetach() {
    QStringList names;for(auto it=canvas()->document->layers.cbegin();it!=canvas()->document->layers.cend();++it)if(it.key().startsWith("XREF:"))names<<it.key();
    if(names.isEmpty()){log("没有外部参照图层。");return;}
    bool ok=false;auto layer=QInputDialog::getItem(this,"拆离外部参照","选择参照图层:",names,0,false,&ok);if(!ok)return;
    QVector<Entity> before;for(const auto& e:canvas()->document->entities)if(e.layer==layer)before.append(e);
    canvas()->document->commit("拆离外部参照",before,{});
    auto layers=canvas()->document->layers;layers.remove(layer);
    canvas()->document->changeLayers("拆离参照图层",layers);
    canvas()->synchronize();refresh();log("已拆离 "+layer);
}
QVector<Entity> MainWindow::scopeEntities() const {
    auto* c=canvas();if(!c->selection.isEmpty())return c->document->selected(c->selection);QVector<Entity> result;for(const auto& e:c->document->entities)if(c->document->layers.value(e.layer).visible&&(scope_->currentIndex()==0||e.layer==scope_->currentText()))result.append(e);return result;
}
void MainWindow::runAnalysis(QString op) {
    if(auto* dock=findChild<QDockWidget*>("PCB / FPC 工程分析")){dock->show();dock->raise();}
    auto* c=canvas();if(jobsByCanvas_.value(c)>0){log("当前文档的后台任务尚未完成。");return;}auto scope=scopeEntities();if(scope.isEmpty()){log("范围内没有对象。");return;}
    if(c->document->units==0&&QMessageBox::question(this,"确认未声明的图纸单位","该图纸未声明单位，分析数值按图形单位计算；mm / mil 换算假设 1 单位 = 1 mm。确认继续？",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
    double first=0,second=0;bool ok=false;std::optional<Entity> board;
    if(op=="板框"||op=="工艺边"){QVector<Entity> closed;for(const auto& e:scope)if(e.isClosed()&&e.kind!=Kind::SplinePreview)closed.append(e);if(closed.size()!=1){error("请只选择一个闭合板框，或选择只包含一个板框的图层。");return;}board=closed[0];}
    if(op=="间距"||op=="工艺边"){first=QInputDialog::getDouble(this,op,"最小要求 ("+c->document->unitName()+")",op=="间距"?0.2:3,0.000001,1e6,4,&ok);if(!ok)return;}
    if(op=="焊盘"){first=QInputDialog::getDouble(this,op,"最小宽度",1,0.000001,1e6,4,&ok);if(!ok)return;second=QInputDialog::getDouble(this,op,"最小高度",1,0.000001,1e6,4,&ok);if(!ok)return;}
    if(op=="工艺边"){scope.clear();for(const auto& e:c->document->entities)if(c->document->layers.value(e.layer).visible&&e.id!=board->id)scope.append(e);}
    Document snapshot=*c->document;QString unit=snapshot.unitName();quint64 snapshotRevision=snapshot.revision();QPointer<CadCanvas> guarded(c);beginJob(c,"后台执行 "+op+"分析…");auto* watcher=new QFutureWatcher<AnalysisResult>(this);
    connect(watcher,&QFutureWatcher<AnalysisResult>::finished,this,[this,watcher,guarded,snapshot,snapshotRevision]{auto r=watcher->result();endJob(guarded);
        bool unchanged=guarded==canvas()&&guarded->document->revision()==snapshotRevision;
        if(unchanged)unchanged=guarded->document->entities==snapshot.entities&&guarded->document->layers==snapshot.layers&&guarded->document->units==snapshot.units;
        if(!r.error.isEmpty()){results_->clear();error(r.error);}else if(unchanged){results_->clear();for(const auto& f:r.findings){auto* item=new QListWidgetItem(f.description,results_);QVariantList ids;for(auto id:f.ids)ids.append(QVariant::fromValue<qulonglong>(id));item->setData(Qt::UserRole,ids);}if(r.findings.isEmpty())results_->addItem("未发现违反当前规则的对象 / 无匹配对象");QString message=QString("检查完成：%1 条结果。").arg(r.findings.size());if(r.precisionReported)message+=QString(" 曲线离散最大误差上界 %1 图形单位。").arg(value(r.maxCurveError,9));log(message+"单击结果定位。");}
        else log("检查期间文档或当前标签已变化，结果已忽略；请重新检查。");
        watcher->deleteLater();});
    watcher->setFuture(QtConcurrent::run([op,scope,board,first,second,unit]{AnalysisResult r;try{if(op=="板框"||op=="间距"||op=="焊盘"||op=="工艺边"){r.precisionReported=true;auto inspect=[&](const Entity& e){geo::TessellationStatus status;e.outline(0.005,&status);r.maxCurveError=std::max(r.maxCurveError,status.maxError);if(status.budgetExceeded)throw std::runtime_error(("曲线离散超过预算，实际误差上界："+value(status.maxError,9)).toUtf8().constData());};for(const auto& e:scope)inspect(e);if(board)inspect(*board);}
        if(op=="板框")r.findings=engineering::board(*board,unit);else if(op=="孔径")r.findings=engineering::holes(scope);else if(op=="间距")r.findings=engineering::clearances(scope,first);else if(op=="焊盘")r.findings=engineering::pads(scope,first,second);else if(op=="工艺边")r.findings=engineering::edges(*board,scope,first);else r.findings=engineering::duplicates(scope);}catch(const std::exception& e){r.error=exceptionText(e);}return r;}));
    log("分析按图形单位；曲线间距离散公差 0.005。不包含线宽、网络与叠层规则。");
}
void MainWindow::updatePrecisionBar() {
    if(!precisionBar_)return;
    if(!canvas()){precisionBar_->hide();return;}
    const auto t=canvas()->tool();
    auto showABC=[&](bool b,bool c){precLabelB_->setVisible(b);precB_->setVisible(b);precLabelC_->setVisible(c);precC_->setVisible(c);};
    if(t==Tool::Line||t==Tool::Rectangle){precLabelA_->setText("宽/ΔX");precLabelB_->setText("高/ΔY");precA_->setValue(10);precB_->setValue(10);showABC(true,false);}
    else if(t==Tool::Circle){precLabelA_->setText("半径");precA_->setValue(5);showABC(false,false);}
    else if(t==Tool::Arc){precLabelA_->setText("半径");precLabelB_->setText("起始角°");precLabelC_->setText("扫掠角°");precA_->setValue(5);precB_->setValue(0);precC_->setValue(90);showABC(true,true);}
    else if(t==Tool::Ellipse){precLabelA_->setText("长半轴");precLabelB_->setText("短/长比");precLabelC_->setText("旋转°");precA_->setValue(5);precB_->setValue(0.5);precC_->setValue(0);showABC(true,true);}
    else {precisionBar_->hide();return;}
    precLabelA_->show();precA_->show();
    precisionBar_->show();
}
void MainWindow::applyPrecision() {
    auto* c=canvas();if(!c||!precisionBar_||!precisionBar_->isVisible())return;
    const auto t=c->tool();
    const QPointF origin(precX_->value(),precY_->value());
    const double a=precA_->value(),b=precB_->value(),cc=precC_->value();
    auto rad=[](double deg){return deg*geo::pi/180.;};
    if(t==Tool::Line||t==Tool::Rectangle){
        if(std::abs(a)<=geo::epsilon||std::abs(b)<=geo::epsilon){log("宽/高需大于 0。");return;}
        c->acceptPoint(origin);c->acceptPoint(origin+QPointF(a,b));
    } else if(t==Tool::Circle){
        if(a<=geo::epsilon){log("半径需大于 0。");return;}
        c->acceptPoint(origin);c->acceptPoint(origin+QPointF(a,0));
    } else if(t==Tool::Arc){
        if(a<=geo::epsilon||cc<=geo::epsilon){log("半径与扫掠角需大于 0。");return;}
        c->acceptPoint(origin);
        c->acceptPoint(origin+QPointF(a*std::cos(rad(b)),a*std::sin(rad(b))));
        c->acceptPoint(origin+QPointF(a*std::cos(rad(b+cc)),a*std::sin(rad(b+cc))));
    } else if(t==Tool::Ellipse){
        if(a<=geo::epsilon||b<=0||b>1){log("长半轴需大于 0，短/长比需在 (0,1]。");return;}
        const QPointF major(a*std::cos(rad(cc)),a*std::sin(rad(cc)));
        const QPointF perp(-major.y(),major.x());
        c->acceptPoint(origin);c->acceptPoint(origin+major);c->acceptPoint(origin+perp*b);
    } else return;
    log(QString("已按输入绘制：原点 (%1, %2) mm。").arg(origin.x()).arg(origin.y()));
    c->setFocus(Qt::OtherFocusReason);
}
void MainWindow::executeCommand(QString text) {
    text=text.trimmed();if(text.isEmpty()){canvas()->finish();return;}log("> "+text);auto cmd=text.toUpper();
    if(registry_.execute(text))return; // extension / plugin commands first
    if(cmd=="PANEL"||cmd=="PANELARRAY"){panelize();return;}
    if(cmd=="FPCPLAN"||cmd=="MATERIAL"){panelize();return;}
    if(cmd=="DDEDIT"||cmd=="TEXTEDIT"||cmd=="DIMEDIT"){editText();return;}
    QMap<QString,Tool> aliases{{"L",Tool::Line},{"LINE",Tool::Line},{"PL",Tool::Polyline},{"PLINE",Tool::Polyline},{"REC",Tool::Rectangle},{"RECT",Tool::Rectangle},{"RECTANG",Tool::Rectangle},{"C",Tool::Circle},{"CIRCLE",Tool::Circle},{"ARC",Tool::Arc},{"ELLIPSE",Tool::Ellipse},{"TEXT",Tool::Text},{"M",Tool::Move},{"MOVE",Tool::Move},{"CO",Tool::Copy},{"COPY",Tool::Copy},{"MI",Tool::Mirror},{"MIRROR",Tool::Mirror},{"DI",Tool::Distance},{"DIST",Tool::Distance},{"GAP",Tool::Gap},{"MEASURE",Tool::Gap},{"PTGAP",Tool::PointGap},{"POINTGAP",Tool::PointGap},{"RAD",Tool::Radius},{"RADIUS",Tool::Radius},{"ANG2",Tool::LineAngle},{"LINEANGLE",Tool::LineAngle},{"ANGLE",Tool::Angle},{"ID",Tool::Coordinate},{"DIM",Tool::Dimension},{"DIMALIGNED",Tool::Dimension},{"DIMLINEAR",Tool::DimensionLinear},{"DIMRADIUS",Tool::DimensionRadius},{"DIMDIA",Tool::DimensionDiameter},{"DIMDIAMETER",Tool::DimensionDiameter},{"DIMANGULAR",Tool::DimensionAngular},{"SELECT",Tool::Select}};
    if(cmd=="ZP"||cmd=="VIEWPREV"){canvas()->zoomPrevious();return;}
    if(cmd=="ZS"||cmd=="ZOOMS"){canvas()->zoomToSelection();return;}
    if(cmd=="LOUPE"){canvas()->setLoupe(!canvas()->loupeActive());log(canvas()->loupeActive()?"放大镜已开启（3×）；移动鼠标查看局部，再次输入 LOUPE 关闭。":"放大镜已关闭。");return;}
    if(cmd=="DIMV"||cmd=="DIMVERTICAL"){canvas()->setTool(Tool::DimensionLinear);canvas()->setLinearDimMode(2);canvas()->setFocus();return;}
    if(cmd=="DIMH"||cmd=="DIMHORIZONTAL"){canvas()->setTool(Tool::DimensionLinear);canvas()->setLinearDimMode(1);canvas()->setFocus();return;}
    if(cmd=="C"&&canvas()->tool()==Tool::Polyline){canvas()->finish(true);return;}if(aliases.contains(cmd)){canvas()->setTool(aliases[cmd]);return;}
    if(cmd=="UNDO"||cmd=="U"){undo_->trigger();return;}if(cmd=="REDO"){redo_->trigger();return;}if(cmd=="ERASE"||cmd=="E"){canvas()->deleteSelection();return;}
    if(cmd=="ZOOM"||cmd=="Z"||cmd=="EXTENTS"){canvas()->fitDrawing();return;}
    if(cmd=="QSELECT"||cmd=="QS"){quickSelect();return;}
    if(cmd=="STYLE"||cmd=="DDSTYLE"){applyStyle();return;}
    if(cmd=="STYLEMAN"){styleManager();return;}
    if(cmd=="BLOCK"||cmd=="BMAKE"){blockDefine();return;}
    if(cmd=="INSERT"||cmd=="DDINSERT"){blockInsert();return;}
    if(cmd=="PLOT"||cmd=="PRINT"){exportPdf();return;}
    if(cmd=="XATTACH"){xrefAttach();return;}
    if(cmd=="XDETACH"){xrefDetach();return;}
    if(cmd=="LAYISO"){layerIsolate(true);return;}
    if(cmd=="LAYUNISO"){layerIsolate(false);return;}
    if(cmd=="LAYMCH"){layerMatch();return;}
    QMap<QString,QString> edits{{"OFFSET","偏移"},{"O","偏移"},{"ROTATE","旋转"},{"RO","旋转"},{"SCALE","缩放"},{"SC","缩放"},{"FILLET","圆角"},{"F","圆角"},{"CHAMFER","倒角"},{"CHA","倒角"},{"ARRAY","阵列"},{"TRIM","修剪"},{"TR","修剪"},{"EXTEND","延伸"},{"EX","延伸"},{"EXPLODE","分解"},{"X","分解"},{"JOIN","合并"},{"J","合并"},{"BOOL","布尔"},{"BOOLEAN","布尔"},{"BREAK","打断"},{"BR","打断"},{"LENGTHEN","拉长"},{"LEN","拉长"},{"ALIGN","对齐"},{"AL","对齐"},{"STRETCH","拉伸"},{"S","拉伸"},{"MATCHPROP","特性匹配"},{"MA","特性匹配"}};
    if(edits.contains(cmd)){editSelected(edits[cmd]);return;}if(cmd=="AREA"){for(const auto& e:canvas()->document->selected(canvas()->selection)){if(e.kind==Kind::SplinePreview||e.kind==Kind::Hatch){log("只读预览填充或样条不支持面积/长度测量。");continue;}log("面积 "+value(e.area())+" · 周长/长度 "+value(e.length()));}return;}
    if(canvas()->tool()==Tool::Select||canvas()->tool()==Tool::Zoom){log("请先输入绘图或测量命令。");return;}
    auto base=canvas()->inputPoints().isEmpty()?QPointF{}:canvas()->inputPoints().last();
    auto point=parseCommandPoint(text,base,canvas()->cursorPoint());
    if(point)canvas()->acceptPoint(*point);else log("命令无效：支持 X,Y、@ΔX,ΔY、距离<角度。");
}
}
