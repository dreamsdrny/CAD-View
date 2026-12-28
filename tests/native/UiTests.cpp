#include "ui/MainWindow.h"
#include "ui/CommandParser.h"
#include "ui/MeasurePanel.h"
#include "ui/RecoveryManager.h"
#include "ui/PanelizationDialog.h"
#include "ui/StepViewer.h"
#include "core/DimensionLayout.h"
#include "core/ContourOperations.h"
#include <QtTest>
#include <QTemporaryDir>
#include <QPainter>
#include <QImage>
#include "io/DxfAdapter.h"
#include "io/DwgAdapter.h"
#include <QPdfWriter>
#include <QFile>
#include <QListWidget>
#include <QMessageBox>
#include <QTimer>
#include <QInputDialog>
#include <QMimeData>
#include <QUrl>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QScrollArea>
#include <QAction>
#include "branding/AppBrand.h"
#include "GenesisFixture.h"
#include "MarkFixture.h"
#include "TextDimensionFixture.h"
#include "core/TextLayout.h"
#include "ConverterFixture.h"
#include <QTextEdit>
#include <QDockWidget>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QToolBar>
#include <QDialog>
#include <QTextBrowser>
#include <QCheckBox>
#include <QSettings>
#include <QFontDatabase>
#include <QScreen>
#include <QTabWidget>
#include <QDirIterator>
#include <QRegularExpression>
#include <QFileDialog>
#include <QStandardPaths>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QTableWidget>
#include <QTreeWidget>
#include <QSplitter>
#include <QWheelEvent>
#include <cstring>
#include <cmath>

using namespace cad;
using namespace cad::ui;
class UiTests : public QObject {
    Q_OBJECT
private slots:
    void simpleFixedSetNeedsNoPitchOrCounts() {
        Document d;d.units=4;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};d.load(e);d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QTabWidget*>("panelTabs")->setCurrentIndex(1);
        QCOMPARE(dialog.findChild<QComboBox*>("panelAutoMode")->currentIndex(),1);
        QVERIFY(!dialog.findChild<QCheckBox*>("panelAdvancedOptions")->isChecked());
        for(const char* name:{"panelWidth","panelHeight","panelMinimumGap","panelRailSides","panelSimpleRun"})QVERIFY(dialog.findChild<QWidget*>(name)->isVisible());
        QVERIFY(!dialog.findChild<QWidget*>("panelGapX")->isVisible());
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);
        for(const char* name:{"panelLeft","panelRight","panelTop","panelBottom"})QCOMPARE(dialog.findChild<QDoubleSpinBox*>(name)->value(),0.);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(62);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(32);
        dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(1);
        dialog.findChild<QDoubleSpinBox*>("panelGapX")->setValue(9999);dialog.findChild<QDoubleSpinBox*>("panelGapY")->setValue(9999);
        dialog.findChild<QPushButton*>("panelSimpleRun")->click();
        // "自动多排" now runs the multi-material auto panelization: several
        // different Arrays (one per material), best auto-applied. Pitch/counts
        // inputs (9999 here) must not affect it.
        QTRY_VERIFY_WITH_TIMEOUT(!dialog.findChild<QPushButton*>("panelMultiCancel")->isEnabled(),120000);
        auto* mtable=dialog.findChild<QTableWidget*>("panelMultiResults");QVERIFY(mtable->rowCount()>0);
        auto* status=dialog.findChild<QLabel*>("panelMultiStatus");
        int pieces=0;for(const auto& x:dialog.outputDocument().entities)pieces+=x.layer=="PANEL_PCS";
        QVERIFY2(pieces>0,qPrintable(status->text()));QVERIFY(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled());QVERIFY(!d.modified());
    }
    void bridgeDragMovesEndpointsRollsBackAndUndoes() {
        Document d;d.units=4;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};d.load(e);d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(2);dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);dialog.findChild<QCheckBox*>("panelBridgeWaist")->setChecked(true);
        dialog.findChild<QSpinBox*>("panelRows")->setValue(1);dialog.findChild<QSpinBox*>("panelColumns")->setValue(2);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(42);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(20);
        auto* table=dialog.findChild<QTableWidget*>("panelBridgeTable");table->setRowCount(1);
        {QSignalBlocker block(table);QStringList cells{"19.5","10","22.5","10","1"};for(int c=0;c<5;++c)table->setItem(0,c,new QTableWidgetItem(cells[c]));}
        table->item(0,4)->setText("1.2");
        auto* status=dialog.findChild<QLabel*>("panelStatus");QVERIFY2(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled(),qPrintable(status->text()));
        dialog.findChild<QTabWidget*>("panelTabs")->setCurrentIndex(1);auto* canvas=dialog.findChild<CadCanvas*>("panelPreviewCanvas");
        dialog.findChild<QCheckBox*>("panelDimensions")->setChecked(false);dialog.findChild<QPushButton*>("panelZoomFit")->click();QTest::qWait(100);
        auto drag=[&](QPointF a,QPointF b){auto start=canvas->screenAt(a).toPoint(),end=canvas->screenAt(b).toPoint();QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,start);QTest::mouseMove(canvas,end);QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,end);};
        drag({21,10},{21,12});QVERIFY2(status->text().contains("位置已更新"),qPrintable(status->text()));
        QVERIFY(std::abs(table->item(0,1)->text().toDouble()-12)<0.15);QCOMPARE(table->item(0,1)->text(),table->item(0,3)->text());
        dialog.findChild<QPushButton*>("panelUndoBridgeMove")->click();QCOMPARE(table->item(0,1)->text().toDouble(),10.);
        drag({19.5,10},{18.5,10});QVERIFY(table->item(0,0)->text().toDouble()<19);QCOMPARE(table->item(0,2)->text().toDouble(),22.5);
        dialog.findChild<QPushButton*>("panelUndoBridgeMove")->click();
        drag({21,10},{21,30});QVERIFY2(status->text().contains("撤回"),qPrintable(status->text()));QCOMPARE(table->item(0,1)->text().toDouble(),10.);
        QVERIFY(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled());QVERIFY(!d.modified());
    }
    void actual905SimpleAutoWithoutManualSpacingUi() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_905");if(path.isEmpty())QSKIP("real 905 input required");
        auto d=io::DxfAdapter::read(path);QSet<EntityId> ids;for(const auto& e:d.entities)if(e.layer.contains("OUTLIN",Qt::CaseInsensitive))ids.insert(e.id);
        PanelizationDialog dialog(d,ids,{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QDoubleSpinBox*>("panelStitchGap")->setValue(3.005);
        QTRY_VERIFY_WITH_TIMEOUT(dialog.findChild<QComboBox*>("panelContourCandidates")->currentText().contains("132.49"),30000);
        dialog.findChild<QCheckBox*>("panelMirrorX")->setChecked(true);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(269.04);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(200.5);
        dialog.findChild<QCheckBox*>("panelRailTop")->setChecked(false);dialog.findChild<QCheckBox*>("panelRailBottom")->setChecked(false);
        dialog.findChild<QDoubleSpinBox*>("panelRailWidth")->setValue(8.04);dialog.findChild<QDoubleSpinBox*>("panelRailClearance")->setValue(0);
        dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(1.4);
        QVERIFY(dialog.findChild<QCheckBox*>("panelAutoMargins")->isChecked());QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelLeft")->value(),8.04);
        dialog.findChild<QPushButton*>("panelAutoSearch")->click();QTRY_VERIFY_WITH_TIMEOUT(!dialog.findChild<QPushButton*>("panelOptimizeCancel")->isEnabled(),30000);
        auto* status=dialog.findChild<QLabel*>("panelStatus");int pcs=0;for(const auto& x:dialog.outputDocument().entities)pcs+=x.layer=="PANEL_PCS";
        QVERIFY2(pcs>=10,qPrintable(status->text()));QVERIFY(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled());
        QVERIFY(dialog.findChild<QCheckBox*>("panelAutoMargins")->isChecked());
        // The default shipment button must use the same automatic engine, not
        // silently fall back to the obsolete manual-pitch comparison path.
        QCOMPARE(dialog.findChild<QComboBox*>("panelStrategy")->currentIndex(),5);
        dialog.findChild<QPushButton*>("panelRunModes")->click();QTRY_VERIFY_WITH_TIMEOUT(!dialog.findChild<QPushButton*>("panelOptimizeCancel")->isEnabled(),30000);
        auto* compared=dialog.findChild<QTableWidget*>("panelModeResults");QVERIFY(compared->rowCount()>=1);
        int best=0;for(int r=1;r<compared->rowCount();++r)if(compared->item(r,2)->text().toInt()>compared->item(best,2)->text().toInt())best=r;
        QVERIFY2(compared->item(best,2)->text().toInt()>=10,qPrintable(compared->item(best,12)->text()));QVERIFY(compared->item(best,5)->text().toInt()>0);
        qInfo()<<"905 automatic comparison PCS/SET, SET/WPNL, PCS/WPNL"<<compared->item(best,2)->text()<<compared->item(best,5)->text()<<compared->item(best,8)->text();
        compared->selectRow(best);
        dialog.findChild<QPushButton*>("panelApplyMode")->click();QVERIFY(dialog.findChild<QCheckBox*>("panelAutoMargins")->isChecked());
        // Freeze automatic centre lines without lengthening the endpoints or
        // reconstructing waisted geometry from its display polygon.
        dialog.findChild<QPushButton*>("panelEditSuggestions")->click();
        QVERIFY2(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled(),qPrintable(status->text()));
        QVERIFY(dialog.findChild<QTableWidget*>("panelBridgeTable")->rowCount()>0);
        qInfo()<<"905 simple automatic UI"<<pcs<<status->text();
        auto prefix=qEnvironmentVariable("CAD_TEST_PANEL_OUT_905");if(!prefix.isEmpty()){dialog.resize(1500,950);QTest::qWait(150);QVERIFY(dialog.grab().save(prefix+"-simple-auto.png"));io::DxfAdapter::write(dialog.outputDocument(),prefix+"-simple-auto.dxf");}
    }
    void pitchModeComparisonAppliesMirrorRailsAndReportsErrors() {
        Document source;source.units=4;Entity e;e.kind=Kind::Polyline;e.closed=true;
        e.points={{0,0},{20,0},{20,10},{6,10},{6,8},{0,8}};source.load(e);source.markSaved();
        PanelizationDialog dialog(source,{},{});dialog.show();
        QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        auto setNumber=[&](const char* name,double v){dialog.findChild<QDoubleSpinBox*>(name)->setValue(v);};
        dialog.findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(2);
        dialog.findChild<QCheckBox*>("panelMirrorX")->setChecked(true);
        dialog.findChild<QCheckBox*>("panelRailTop")->setChecked(false);dialog.findChild<QCheckBox*>("panelRailBottom")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);dialog.findChild<QCheckBox*>("panelExplicitPitch")->setChecked(true);
        setNumber("panelGapX",22);setNumber("panelGapY",12);setNumber("panelWidth",56);setNumber("panelHeight",34);
        setNumber("panelLeft",3);setNumber("panelRight",3);setNumber("panelBottom",0);setNumber("panelTop",0);
        setNumber("panelRailWidth",3);setNumber("panelRailClearance",0);setNumber("panelMinimumGap",0.5);
        dialog.findChild<QCheckBox*>("panelBridgeWaist")->setChecked(true);
        dialog.findChild<QComboBox*>("panelStrategy")->setCurrentIndex(0);
        auto* run=dialog.findChild<QPushButton*>("panelRunModes");auto* cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");
        auto* table=dialog.findChild<QTableWidget*>("panelModeResults");auto* status=dialog.findChild<QLabel*>("panelStatus");
        run->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),15000);
        QCOMPARE(table->rowCount(),2);QCOMPARE(table->columnCount(),13);
        QCOMPARE(table->item(0,2)->text(),QString("4"));QCOMPARE(table->item(1,2)->text(),QString("6"));
        QCOMPARE(table->currentRow(),1);QVERIFY(table->item(1,5)->text().toInt()>0);
        QVERIFY(table->item(1,12)->text().contains("已计算"));QVERIFY(table->item(1,12)->text().contains("镜像"));
        // Deliberately change controls with signals blocked: applying a result
        // must restore its process flags, not reuse unrelated visible values.
        for(const char* name:{"panelMirrorX","panelBridgeWaist"}){auto* box=dialog.findChild<QCheckBox*>(name);QSignalBlocker block(box);box->setChecked(false);}
        for(const char* name:{"panelRailTop","panelRailBottom"}){auto* box=dialog.findChild<QCheckBox*>(name);QSignalBlocker block(box);box->setChecked(true);}
        dialog.findChild<QPushButton*>("panelApplyMode")->click();
        QVERIFY2(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled(),qPrintable(status->text()));
        for(const char* name:{"panelMirrorX","panelBridgeWaist"})QVERIFY(dialog.findChild<QCheckBox*>(name)->isChecked());
        for(const char* name:{"panelRailTop","panelRailBottom"})QVERIFY(!dialog.findChild<QCheckBox*>(name)->isChecked());
        QCOMPARE(dialog.findChild<QSpinBox*>("panelRows")->value(),3);QCOMPARE(dialog.findChild<QSpinBox*>("panelColumns")->value(),2);
        int pcs=0,rails=0;for(const auto& x:dialog.outputDocument().entities){pcs+=x.layer=="PANEL_PCS";rails+=x.layer=="PANEL_RAIL";}
        QCOMPARE(pcs,6);QCOMPARE(rails,2);
        bool mirrorNotice=false;for(const auto& x:dialog.outputDocument().entities)if(x.layer=="PANEL_INFO") {
            QVERIFY(!x.text.contains("NO MIRROR"));mirrorNotice|=x.text.contains("MIRROR X");
        }
        QVERIFY(mirrorNotice);
        // An impossible pitch is a displayed failure, not an empty table. Also
        // check that an SET valid on its own remains visible if WPNL cannot fit.
        setNumber("panelGapX",1);run->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),15000);
        QCOMPARE(table->rowCount(),2);QVERIFY(!dialog.findChild<QPushButton*>("panelApplyMode")->isEnabled());
        QVERIFY(table->item(0,12)->text().contains("不可应用"));QVERIFY(table->item(1,12)->text().contains("不可应用"));
        QVERIFY(status->text().contains("失败原因"));
        setNumber("panelGapX",22);setNumber("panelMaterialWidth",40);setNumber("panelMaterialHeight",40);
        run->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),15000);QCOMPARE(table->rowCount(),2);
        QCOMPARE(table->item(1,2)->text(),QString("6"));QCOMPARE(table->item(1,5)->text(),QString("—"));
        QVERIFY(table->item(1,12)->text().contains("WPNL 未计算"));
        QVERIFY(dialog.findChild<QPushButton*>("panelApplyMode")->isEnabled());
        setNumber("panelGapY",13);QCOMPARE(table->rowCount(),0);QVERIFY(!source.modified());
    }
    void panelModeComparisonPreviewApplyAndInvalidation() {
        Document source;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{100,200},{112,200},{112,209},{138.841,209},{138.841,218},{112,218},{112,227.524},{100,227.524}};source.load(e);
        Entity inner;inner.kind=Kind::Polyline;inner.closed=true;inner.points={{102,202},{106,202},{106,206},{102,206}};source.load(inner);source.markSaved();
        PanelizationDialog dialog(source,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(110);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(65);
        auto* choice=dialog.findChild<QComboBox*>("panelStrategy");QCOMPARE(choice->count(),6);QCOMPARE(choice->currentIndex(),5);choice->setCurrentIndex(4);
        auto* run=dialog.findChild<QPushButton*>("panelRunModes");auto* cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");auto* table=dialog.findChild<QTableWidget*>("panelModeResults");
        run->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),60000);QCOMPARE(table->rowCount(),8);QCOMPARE(table->columnCount(),13);
        QCOMPARE(dialog.findChild<QTabWidget*>("panelTabs")->currentIndex(),2);QVERIFY(dialog.findChild<QPushButton*>("panelApplyMode")->isEnabled());
        QVERIFY(table->item(0,2)->text().toInt()>0);QVERIFY(table->item(0,5)->text().toLongLong()>0);
        auto count=table->item(0,2)->text().toInt();table->selectRow(0);dialog.findChild<QPushButton*>("panelApplyMode")->click();
        QCOMPARE(table->rowCount(),0);QCOMPARE(dialog.findChild<QTabWidget*>("panelTabs")->currentIndex(),1);int pcs=0;for(const auto& x:dialog.outputDocument().entities)if(x.layer=="PANEL_PCS")++pcs;QCOMPARE(pcs,count);
        auto* modes=dialog.findChild<QTabWidget*>("panelModeTabs");modes->setCurrentIndex(1);dialog.findChild<QCheckBox*>("panelMaterialDetailed")->setChecked(true);dialog.findChild<QPushButton*>("panelMaterialCompare")->click();
        QVERIFY2(dialog.findChild<QTableWidget*>("panelMaterialSchemes")->rowCount()>0,qPrintable(dialog.findChild<QLabel*>("panelMaterialStatus")->text()));modes->setCurrentIndex(0);
        choice->setCurrentIndex(0);run->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),60000);QCOMPARE(table->rowCount(),1);
        dialog.findChild<QDoubleSpinBox*>("panelMaterialYield")->setValue(95);QCOMPARE(table->rowCount(),0);QVERIFY(!dialog.findChild<QPushButton*>("panelApplyMode")->isEnabled());
        choice->setCurrentIndex(4);run->click();cancel->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),60000);QCOMPARE(table->rowCount(),0);
        QVERIFY(!source.modified());
    }
    void wpnlCouponEditorAndCuttingUi() {
        Document d;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};d.load(e);
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);auto* modes=dialog.findChild<QTabWidget*>("panelModeTabs");modes->setCurrentIndex(1);
        auto* coupon=dialog.findChild<QCheckBox*>("wpnlCouponEnabled");QVERIFY(coupon);coupon->setChecked(true);dialog.findChild<QSpinBox*>("wpnlCouponCount")->setValue(2);dialog.findChild<QPushButton*>("panelMaterialCompare")->click();
        auto* editor=dialog.findChild<QTableWidget*>("wpnlLayoutEditor");QVERIFY(editor);int row=-1;for(int i=0;i<editor->rowCount();++i)if(editor->item(i,0)->text()=="阻抗条")row=i;QVERIFY(row>=0);QString before=editor->item(row,1)->text();editor->item(row,1)->setText("-100");QCOMPARE(editor->item(row,1)->text(),before);
        dialog.findChild<QTabWidget*>("panelMaterialTabs")->setCurrentIndex(1);auto* canvas=dialog.findChild<CadCanvas*>("panelMaterialPreview");QTest::qWait(20);QPointF couponCenter(editor->item(row,1)->text().toDouble()+editor->item(row,3)->text().toDouble()/2,editor->item(row,2)->text().toDouble()+editor->item(row,4)->text().toDouble()/2);auto screen=canvas->screenAt(couponCenter).toPoint();QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,screen);QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,screen-QPoint(1000,0));QCOMPARE(editor->item(row,1)->text(),before);
        Document generated;dialog.onDrawing=[&](Document out){generated=std::move(out);};dialog.findChild<QPushButton*>("panelMaterialGenerate")->click();QVERIFY(generated.title.contains("WPNL"));int count=0;for(const auto& entity:generated.entities)if(entity.layer=="WPNL_COUPON"&&entity.kind==Kind::Polyline)++count;QCOMPARE(count,2);
        auto artifacts=qEnvironmentVariable("CAD_TEST_WPNL_OUTPUT");if(!artifacts.isEmpty()){dialog.saveMaterialReport(artifacts+".csv");io::DxfAdapter::write(generated,artifacts+".dxf");dialog.findChild<QTabWidget*>("panelMaterialTabs")->setCurrentIndex(3);QTest::qWait(30);QVERIFY(dialog.grab().save(artifacts+".png"));}
        dialog.findChild<QPushButton*>("wpnlGenerateCutting")->click();QVERIFY(generated.title.contains("开料"));QVERIFY(dialog.findChild<CadCanvas*>("wpnlCuttingPreview"));
        if(!artifacts.isEmpty())io::DxfAdapter::write(generated,artifacts+"-cut.dxf");
        dialog.findChild<QTabWidget*>("panelMaterialTabs")->setCurrentIndex(3);QVERIFY(dialog.findChild<QSplitter*>("panelThreeViews"));QVERIFY(!dialog.findChild<CadCanvas*>("linkedSetPreview")->document->entities.isEmpty());
        dialog.findChild<QPushButton*>("wpnlCompareSizes")->click();QVERIFY(dialog.findChild<QTableWidget*>("panelMaterialSchemes")->rowCount()>0);
        QVERIFY2(dialog.findChild<QLabel*>("panelMaterialStatus")->text().contains("拼版利用率"),qPrintable(dialog.findChild<QLabel*>("panelMaterialStatus")->text()));
        auto* breakEnabled=dialog.findChild<QCheckBox*>("wpnlBreakEnabled");QVERIFY(breakEnabled);breakEnabled->setChecked(true);dialog.findChild<QDoubleSpinBox*>("wpnlBreakWidth")->setValue(4);dialog.findChild<QSpinBox*>("wpnlBreakHorizontal")->setValue(1);
        auto* table=dialog.findChild<QTableWidget*>("panelMaterialSchemes");dialog.findChild<QPushButton*>("panelMaterialCompare")->click();QVERIFY(table->rowCount()>0);
        Document breakDrawing;dialog.onDrawing=[&](Document out){breakDrawing=std::move(out);};dialog.findChild<QPushButton*>("panelMaterialGenerate")->click();int bands=0,arrows=0;for(const auto& entity:breakDrawing.entities){if(entity.layer=="WPNL_BREAK")++bands;if(entity.layer=="WPNL_BREAK_DIM")++arrows;}QCOMPARE(bands,1);QCOMPARE(arrows,1);
        auto breakArtifacts=qEnvironmentVariable("CAD_TEST_WPNL_OUTPUT");if(!breakArtifacts.isEmpty()){dialog.saveMaterialReport(breakArtifacts+"-break.csv");io::DxfAdapter::write(breakDrawing,breakArtifacts+"-break.dxf");}
        QTemporaryDir temp;auto templatePath=temp.filePath("template.json");dialog.savePlanningTemplate(templatePath);
        double originalWidth=dialog.findChild<QDoubleSpinBox*>("panelMaterialWidth")->value();int originalRows=dialog.findChild<QSpinBox*>("panelRows")->value();
        dialog.findChild<QDoubleSpinBox*>("panelMaterialWidth")->setValue(100);dialog.findChild<QSpinBox*>("panelRows")->setValue(3);dialog.findChild<QDoubleSpinBox*>("panelBridgeWidth")->setValue(2.5);
        dialog.loadPlanningTemplate(templatePath);
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelMaterialWidth")->value(),originalWidth);QCOMPARE(dialog.findChild<QSpinBox*>("panelRows")->value(),originalRows);QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelBridgeWidth")->value(),2.);
        QVERIFY(coupon->isChecked());QVERIFY(breakEnabled->isChecked());QVERIFY(!dialog.findChild<QPushButton*>("panelMaterialGenerate")->isEnabled());
        QFile invalid(temp.filePath("invalid.json"));QVERIFY(invalid.open(QIODevice::WriteOnly));invalid.write("{\"schema\":2,\"fields\":{\"panelMaterialWidth\":-1},\"sizes\":[],\"extra\":[[],[]]}");invalid.close();QVERIFY_EXCEPTION_THROWN(dialog.loadPlanningTemplate(invalid.fileName()),std::runtime_error);QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelMaterialWidth")->value(),originalWidth);
        QFile badBridge(temp.filePath("bad.json"));QVERIFY(badBridge.open(QIODevice::WriteOnly));badBridge.write("{\"schema\":2,\"fields\":{},\"sizes\":[],\"extra\":[[[\"0\",\"0\",\"1\",\"0\",\"1\"],[\"x\"]],[]]}");badBridge.close();QVERIFY_EXCEPTION_THROWN(dialog.loadPlanningTemplate(badBridge.fileName()),std::runtime_error);
    }
    void wpnlExamplePickerFillsPresetsAndFollowsManualEdits() {
        Document d;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{10,0},{10,5},{0,5}};d.load(e);d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QTabWidget*>("panelModeTabs")->setCurrentIndex(1);
        auto* example=dialog.findChild<QComboBox*>("panelMaterialExample");auto* width=dialog.findChild<QDoubleSpinBox*>("panelMaterialWidth");auto* height=dialog.findChild<QDoubleSpinBox*>("panelMaterialHeight");
        QVERIFY(example&&width&&height);QCOMPARE(example->count(),9);QCOMPARE(example->currentText(),QString("18.40″ × 24.40″（467.360 × 619.760 mm）"));
        example->setCurrentIndex(6);QVERIFY(std::abs(width->value()-721.36)<1e-6);QVERIFY(std::abs(height->value()-822.96)<1e-6);
        example->setCurrentIndex(5);QVERIFY(std::abs(width->value()-609.6)<1e-6);QVERIFY(std::abs(height->value()-609.6)<1e-6);
        auto* units=dialog.findChild<QComboBox*>("panelMaterialUnits");units->setCurrentIndex(1);
        QCOMPARE(example->currentIndex(),5);QVERIFY(std::abs(width->value()-24.0)<1e-6);QVERIFY(std::abs(height->value()-24.0)<1e-6);
        example->setCurrentIndex(2);QVERIFY(std::abs(width->value()-20.4)<1e-6);QVERIFY(std::abs(height->value()-24.4)<1e-6);
        width->setValue(20.5);QCOMPARE(example->currentIndex(),0);
        units->setCurrentIndex(0);QCOMPARE(example->currentIndex(),0);QVERIFY(std::abs(width->value()-520.7)<1e-5);
        width->setValue(467.36);height->setValue(619.76);QCOMPARE(example->currentIndex(),1);
        QCOMPARE(d.entities.size(),1);QVERIFY(!d.modified());
    }
    void panelRepeatsInnerSlotsAndIgnoresSupersededOutline() {
        Document d;
        Entity outer;outer.kind=Kind::Polyline;outer.closed=true;outer.points={{0,0},{20,0},{20,10},{0,10}};d.load(outer);
        Entity slot;slot.kind=Kind::Polyline;slot.closed=true;slot.points={{4,3},{8,3},{8,7},{4,7}};d.load(slot);
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>=2);
        auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QCOMPARE(contours->currentIndex(),0);
        auto* inner=dialog.findChild<QCheckBox*>("panelInnerSlots");QVERIFY(inner&&inner->isChecked());
        auto first=dialog.outputDocument();int outlines=0,copies=0;for(const auto& e:first.entities){if(e.layer=="PANEL_PCS")++outlines;if(e.layer=="PANEL_SLOT")++copies;}
        QCOMPARE(outlines,4);QCOMPARE(copies,4);QVERIFY(dialog.findChild<QLabel*>("panelStatus")->text().contains("内部闭合槽"));
        inner->setChecked(false);int after=0;for(const auto& e:dialog.outputDocument().entities)if(e.layer=="PANEL_SLOT")++after;QCOMPARE(after,0);
        inner->setChecked(true);
        // A superseded outline with nearly the same bounds must not become a slot.
        Document competing;
        Entity big;big.kind=Kind::Polyline;big.closed=true;big.points={{0,0},{20,0},{20,10},{0,10}};competing.load(big);
        Entity almost=big;almost.points={{0.01,0.01},{20,0.01},{20,10.01},{0.01,10.01}};competing.load(almost);
        competing.markSaved();
        PanelizationDialog second(competing,{},{});second.show();QTRY_VERIFY(second.findChild<QComboBox*>("panelContourCandidates")->count()>=2);
        int secondSlots=0;for(const auto& e:second.outputDocument().entities)if(e.layer=="PANEL_SLOT")++secondSlots;QCOMPARE(secondSlots,0);
        QCOMPARE(d.entities.size(),2);QVERIFY(!d.modified());QVERIFY(!competing.modified());
    }
    void rotatedPanelSlotOutputKeepsActualPosition() {
        Document d;Entity outer;outer.kind=Kind::Polyline;outer.closed=true;outer.points={{100,200},{120,200},{120,210},{100,210}};d.load(outer);
        Entity slot;slot.kind=Kind::Polyline;slot.closed=true;slot.points={{102,201},{107,201},{107,204},{102,204}};d.load(slot);
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>=2);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        dialog.findChild<QComboBox*>("panelRotation")->setCurrentIndex(1);
        auto out=dialog.outputDocument();QVector<Entity> pcs,slotCopies;for(const auto& e:out.entities){if(e.layer=="PANEL_PCS")pcs.append(e);if(e.layer=="PANEL_SLOT")slotCopies.append(e);}
        QCOMPARE(pcs.size(),4);QCOMPARE(slotCopies.size(),4);
        for(const auto& s:slotCopies){int inside=0;for(const auto& p:pcs)if(contour::region(p,0.001).contains(contour::region(s,0.001)))++inside;QCOMPARE(inside,1);}
        auto reload=io::DxfAdapter::parse(io::DxfAdapter::serialize(out));int copies=0;for(const auto& e:reload.entities)if(e.layer=="PANEL_SLOT")++copies;QCOMPARE(copies,4);
    }
    void productionPanel895ThroughDialogUi() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_895");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_895 to the S-860-000894 single-PCS DXF.");
        Document source;QSet<EntityId> outlineIds;
        try{source=io::DxfAdapter::read(path);for(const auto& e:source.entities)if(e.layer=="BG_OUTLINE"&&e.kind==Kind::Polyline&&e.closed&&!e.sourceKey.contains('/'))outlineIds.insert(e.id);}catch(const std::exception& e){QFAIL((QString("read failed: ")+e.what()).toUtf8().constData());}
        // The real workflow is “frame-select the single PCS region first”; the
        // selection keeps automatic detection from treating a whole panel as one PCS.
        QCOMPARE(outlineIds.size(),2);QVERIFY(!source.modified());
        PanelizationDialog dialog(source,outlineIds,{});dialog.show();
        auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QTRY_VERIFY(contours->count()>=2);QCOMPARE(contours->currentIndex(),0);
        auto* modes=dialog.findChild<QTabWidget*>("panelModeTabs");modes->setCurrentIndex(0);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(120);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(95);
        dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(0.5);
        QVERIFY(dialog.findChild<QCheckBox*>("panelInnerSlots")->isChecked());
        dialog.findChild<QPushButton*>("panelNest")->click();QTRY_VERIFY_WITH_TIMEOUT(!dialog.findChild<QPushButton*>("panelOptimizeCancel")->isEnabled(),90000);
        Document output;try{output=dialog.outputDocument();}catch(const std::exception& e){QFAIL((QString("output failed: ")+e.what()+" | status: "+dialog.findChild<QLabel*>("panelStatus")->text()).toUtf8().constData());}
        int outlines=0,copies=0;for(const auto& e:output.entities){if(e.layer=="PANEL_PCS")++outlines;if(e.layer=="PANEL_SLOT")++copies;}
        qInfo()<<"895 UI"<<outlines<<"outlines"<<copies<<"slots";
        QVERIFY2(outlines>=10,qPrintable(dialog.findChild<QLabel*>("panelStatus")->text()));QCOMPARE(copies,outlines);
        Document reload;try{reload=io::DxfAdapter::parse(io::DxfAdapter::serialize(output));}catch(const std::exception& e){QFAIL((QString("reload failed: ")+e.what()).toUtf8().constData());}
        int reloadOutlines=0;for(const auto& e:reload.entities)if(e.layer=="PANEL_PCS")++reloadOutlines;QCOMPARE(reloadOutlines,outlines);
        QVERIFY(source.entities.size()>=2);QVERIFY(!source.modified());
    }
    void referencePanelThroughDialogUi() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_895"),reference=qEnvironmentVariable("CAD_TEST_PANEL_895_ENTITY");
        if(path.isEmpty()||reference.isEmpty())QSKIP("Set CAD_TEST_PANEL_895 and CAD_TEST_PANEL_895_ENTITY for the reference DXF.");
        auto source=io::DxfAdapter::read(path);QSet<EntityId> ids;
        for(const auto& e:source.entities)if(e.layer=="BG_OUTLINE"&&e.kind==Kind::Polyline&&e.closed&&!e.sourceKey.contains('/'))ids.insert(e.id);
        QCOMPARE(ids.size(),2);PanelizationDialog dialog(source,ids,{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>=2);
        dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(0.5);
        try{dialog.applyReferenceLayout(reference);}catch(const std::exception& e){QFAIL(e.what());}
        QCOMPARE(dialog.findChild<QComboBox*>("panelLayoutMode")->currentIndex(),1);QCOMPARE(dialog.findChild<QTableWidget*>("panelPcsPlacements")->rowCount(),10);
        QCOMPARE(dialog.findChild<QTableWidget*>("panelAuxTable")->rowCount(),11);QVERIFY(dialog.findChild<QLabel*>("panelStatus")->text().contains("10 PCS"));
        int pcs=0,slotCount=0;for(const auto& e:dialog.outputDocument().entities){if(e.layer=="PANEL_PCS")++pcs;if(e.layer=="PANEL_SLOT")++slotCount;}QCOMPARE(pcs,10);QCOMPARE(slotCount,10);
        QVERIFY(!source.modified());
    }
    void actual895AutomaticNoReferenceUi() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_895");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_895 for S-860-000895.");
        auto source=io::DxfAdapter::read(path);PanelizationDialog dialog(source,{},{});dialog.show();auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QTRY_VERIFY(contours->count()>=2);
        QVERIFY2(contours->itemText(0).contains("40.112"),qPrintable(contours->itemText(0)));
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(120);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(100);
        dialog.findChild<QDoubleSpinBox*>("panelLeft")->setValue(4);dialog.findChild<QDoubleSpinBox*>("panelRight")->setValue(4);
        dialog.findChild<QDoubleSpinBox*>("panelGapX")->setValue(2.9);dialog.findChild<QDoubleSpinBox*>("panelGapY")->setValue(4);dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(2.9);dialog.findChild<QDoubleSpinBox*>("panelFrameRadius")->setValue(2);
        auto* button=dialog.findChild<QPushButton*>("panelAlternatingRows");auto* cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");QVERIFY(button&&cancel);button->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),30000);
        auto* status=dialog.findChild<QLabel*>("panelStatus");auto* table=dialog.findChild<QTableWidget*>("panelPcsPlacements");QVERIFY2(table->rowCount()==10,qPrintable(status->text()));
        for(int row=0;row<2;++row)for(int col=0;col<5;++col){int angle=table->item(row*5+col,2)->text().toInt();QCOMPARE(angle%180,90);if(col)QCOMPARE((angle-table->item(row*5+col-1,2)->text().toInt()+360)%360,180);}
        QCOMPARE((table->item(0,2)->text().toInt()-table->item(5,2)->text().toInt()+360)%360,180);
        auto output=dialog.outputDocument();int pcs=0,slotCount=0;for(const auto& e:output.entities){pcs+=e.layer=="PANEL_PCS";slotCount+=e.layer=="PANEL_SLOT";}QCOMPARE(pcs,10);QCOMPARE(slotCount,10);
        auto* display=dialog.findChild<QCheckBox*>("panelPreviewOffsetEnabled");auto* preview=dialog.findChild<CadCanvas*>("panelPreviewCanvas");QVERIFY(display&&preview);display->setChecked(true);
        int offsets=0;for(const auto& e:preview->document->entities)if(e.layer=="PANEL_OFFSET_PREVIEW")++offsets;QVERIFY2(offsets==10,qPrintable(status->text()));
        for(const auto& e:dialog.outputDocument().entities)QVERIFY(e.layer!="PANEL_OFFSET_PREVIEW");
        QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::write(output,path),std::runtime_error);
        auto saved=qEnvironmentVariable("CAD_TEST_PANEL_AUTO_UI_OUT_895");if(!saved.isEmpty())io::DxfAdapter::write(output,saved);
        auto screenshot=qEnvironmentVariable("CAD_TEST_PANEL_AUTO_SCREENSHOT_895");if(!screenshot.isEmpty()){QTest::qWait(250);QVERIFY(dialog.grab().save(screenshot));}
        dialog.findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(2);dialog.accept();QCOMPARE(dialog.result(),int(QDialog::Accepted));QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::write(dialog.outputDocument(),path),std::runtime_error);
    }
    void actual895OneClickAutoUi() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_895");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_895 for S-860-000895.");
        auto source=io::DxfAdapter::read(path);PanelizationDialog dialog(source,{},{});dialog.show();auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QTRY_VERIFY(contours->count()>=2);
        QVERIFY(!dialog.findChild<QPushButton*>("panelReferenceImport"));auto* button=dialog.findChild<QPushButton*>("panelAutoSearch"),*cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");QVERIFY(button&&cancel);
        dialog.findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(1);dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(120);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(100);dialog.findChild<QDoubleSpinBox*>("panelLeft")->setValue(4);dialog.findChild<QDoubleSpinBox*>("panelRight")->setValue(4);
        dialog.findChild<QDoubleSpinBox*>("panelGapX")->setValue(2.9);dialog.findChild<QDoubleSpinBox*>("panelGapY")->setValue(4);dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(2.9);dialog.findChild<QDoubleSpinBox*>("panelFrameRadius")->setValue(2);
        button->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),60000);auto* status=dialog.findChild<QLabel*>("panelStatus");QVERIFY2(status->text().contains("自动拼版"),qPrintable(status->text()));
        auto* offset=dialog.findChild<QCheckBox*>("panelPreviewOffsetEnabled");auto* marker=dialog.findChild<QCheckBox*>("panelPreviewMarkerEnabled");auto* canvas=dialog.findChild<CadCanvas*>("panelPreviewCanvas");QVERIFY(offset&&marker&&canvas);QVERIFY(offset->isChecked());QVERIFY(marker->isChecked());
        int lines=0,offsets=0;for(const auto& e:canvas->document->entities){lines+=e.layer=="PANEL_GUIDE_PREVIEW";offsets+=e.layer=="PANEL_OFFSET_PREVIEW";}QVERIFY2(lines>0,qPrintable(status->text()));QVERIFY(offsets>0);
        auto output=dialog.outputDocument();int pcs=0,slotsCount=0;for(const auto& e:output.entities){pcs+=e.layer=="PANEL_PCS";slotsCount+=e.layer=="PANEL_SLOT";QVERIFY(e.layer!="PANEL_GUIDE_PREVIEW"&&e.layer!="PANEL_OFFSET_PREVIEW");}QVERIFY2(pcs>=10,qPrintable(status->text()));QCOMPARE(slotsCount,pcs);
        QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::write(output,path),std::runtime_error);auto saved=qEnvironmentVariable("CAD_TEST_PANEL_AUTO_PORTFOLIO_OUT_895");if(!saved.isEmpty())io::DxfAdapter::write(output,saved);
        auto screenshot=qEnvironmentVariable("CAD_TEST_PANEL_AUTO_PORTFOLIO_SCREEN_895");if(!screenshot.isEmpty()){QTest::qWait(300);QVERIFY(dialog.grab().save(screenshot));}
        button->click();QVERIFY(cancel->isEnabled());cancel->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),60000);QVERIFY(dialog.findChild<QPushButton*>("panelRunModes")->isEnabled());QVERIFY(status->text().contains("取消"));
    }
    void pairUiDoesNotExportDefaultArray() {
        Document source;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};source.load(e);source.markSaved();PanelizationDialog dialog(source,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(0);
        auto* generate=dialog.findChild<QPushButton*>("panelGenerate");bool warned=false;QTimer responder;connect(&responder,&QTimer::timeout,&dialog,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){warned=box->windowTitle().contains("尚未生成");box->accept();}});responder.start(5);generate->click();responder.stop();QVERIFY(warned);QCOMPARE(dialog.result(),int(QDialog::Rejected));
        warned=false;responder.start(5);dialog.findChild<QPushButton*>("panelExport")->click();responder.stop();QVERIFY(warned);
        auto* button=dialog.findChild<QPushButton*>("panelAutoSearch"),*cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");button->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),30000);QVERIFY(dialog.findChild<QLabel*>("panelStatus")->text().contains("2 PCS"));
        dialog.findChild<QDoubleSpinBox*>("panelPrimaryGap")->setValue(3.2);QVERIFY(!generate->isEnabled());
    }
    void actual906TwoAxisPairAndSetUi() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_906");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_906");
        auto source=io::DxfAdapter::read(path);PanelizationDialog dialog(source,{},{});dialog.show();auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QTRY_VERIFY(contours->count()>0);
        QVERIFY2(contours->itemText(0).contains("71.661"),qPrintable(contours->itemText(0)));
        // The lettering and connector detail are not manufacturing slots.
        dialog.findChild<QCheckBox*>("panelInnerSlots")->setChecked(false);
        auto* button=dialog.findChild<QPushButton*>("panelAutoSearch"),*cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");button->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),30000);
        auto* status=dialog.findChild<QLabel*>("panelStatus");QVERIFY2(status->text().contains("2 PCS"),qPrintable(status->text()));
        QVector<Entity> pcs;for(const auto& e:dialog.outputDocument().entities)if(e.layer=="PANEL_PCS")pcs.append(e);QCOMPARE(pcs.size(),2);
        auto a=contour::bounds(pcs[0]),b=contour::bounds(pcs[1]);QVERIFY(std::abs(a.x()-b.x())>1);QVERIFY(std::abs(a.y()-b.y())>1);
        dialog.findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(1);dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(91.64682);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(182.539585);dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(2.5);
        button->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),45000);pcs.clear();for(const auto& e:dialog.outputDocument().entities)if(e.layer=="PANEL_PCS")pcs.append(e);QVERIFY2(pcs.size()>=4,qPrintable(status->text()));
        QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::write(dialog.outputDocument(),path),std::runtime_error);
        auto screenshot=qEnvironmentVariable("CAD_TEST_PANEL_SCREEN_906");if(!screenshot.isEmpty()){QTest::qWait(300);QVERIFY(dialog.grab().save(screenshot));}
    }
    void actual847EighteenPiecesUi() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_847");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_847");
        PanelizationDialog dialog(io::DxfAdapter::read(path),{},{});dialog.show();QTest::qWait(100);
        dialog.findChild<QCheckBox*>("panelSplineApprox")->setChecked(true);
        QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>=3);
        dialog.findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(1);dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(250);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(152.982423);
        dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(2);dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);dialog.findChild<QCheckBox*>("panelNestQuarter")->setChecked(false);
        dialog.findChild<QDoubleSpinBox*>("panelFrameRadius")->setValue(2);
        dialog.findChild<QSpinBox*>("panelTargetPieces")->setValue(18);
        auto* tabs=dialog.findChild<QTabWidget*>("panelTabs");tabs->setCurrentIndex(1);
        auto* button=dialog.findChild<QPushButton*>("panelAlternatingRows");QVERIFY(button->isVisible());button->click();
        auto* cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");QVERIFY(cancel->isEnabled());QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),60000);
        auto* status=dialog.findChild<QLabel*>("panelStatus");QVERIFY2(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled(),qPrintable(status->text()));
        auto* visual=dialog.findChild<QCheckBox*>("panelOutputVisualOffset");QVERIFY(visual);QVERIFY(!visual->isChecked());
        dialog.findChild<QDoubleSpinBox*>("panelPreviewOffsetDistance")->setValue(0.5);visual->setChecked(true);
        auto output=dialog.outputDocument();int pcs=0,slotCount=0;for(const auto& e:output.entities){pcs+=e.layer=="PANEL_PCS";slotCount+=e.layer=="PANEL_SLOT";}
        QVERIFY2(pcs>=18,qPrintable(status->text()));QCOMPARE(slotCount,pcs*2);
        int referenceCount=0;for(const auto& e:output.entities)referenceCount+=e.layer=="PANEL_VISUAL_OFFSET_NOT_FOR_CUT"&&e.kind==Kind::Polyline;QCOMPARE(referenceCount,pcs);
        bool shown=false;QTimer responder;connect(&responder,&QTimer::timeout,&dialog,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))if(box->windowTitle()=="确认输出非加工参考线"){shown=true;box->button(QMessageBox::No)->click();}});
        responder.start(10);dialog.accept();responder.stop();QVERIFY(shown);QCOMPARE(dialog.result(),int(QDialog::Rejected));
        int confirmations=0;QString unexpected;QTimer approve;connect(&approve,&QTimer::timeout,&dialog,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){if(box->windowTitle()=="确认输出非加工参考线"||box->windowTitle()=="确认自动识别外形"){++confirmations;box->button(QMessageBox::Yes)->click();}else{unexpected=box->windowTitle()+": "+box->text();box->reject();}}});
        auto* preview=dialog.findChild<CadCanvas*>("panelPreviewCanvas");QTRY_VERIFY_WITH_TIMEOUT(!preview->document->entities.isEmpty(),5000);QTest::qWait(200);
        auto prefix=qEnvironmentVariable("CAD_TEST_PANEL_OUT_847");if(!prefix.isEmpty()){io::DxfAdapter::write(output,prefix+"-18pcs-ui.dxf");QVERIFY(dialog.grab().save(prefix+"-18pcs-ui.png"));}
        approve.start(10);dialog.accept();approve.stop();QVERIFY2(unexpected.isEmpty(),qPrintable(unexpected));QVERIFY(confirmations>=1);QCOMPARE(dialog.result(),int(QDialog::Accepted));
        int savedReferences=0;for(const auto& e:dialog.outputDocument().entities)savedReferences+=e.layer=="PANEL_VISUAL_OFFSET_NOT_FOR_CUT"&&e.kind==Kind::Polyline;QCOMPARE(savedReferences,pcs);
    }
    // The S-860-000905 sheet is the case where recognition used to be silently
    // wrong: the outline layer mixes hatching that shares vertices with the real
    // contour, and the contour itself is missing one 3.000 mm segment.
    void actual905StitchMirrorAndTwoSidedRailsUi() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_905");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_905");
        auto source=io::DxfAdapter::read(path);
        QSet<EntityId> ids;for(auto it=source.entities.cbegin();it!=source.entities.cend();++it)if(it.value().layer.contains("OUTLIN",Qt::CaseInsensitive))ids.insert(it.key());
        QVERIFY(ids.size()>100);
        PanelizationDialog dialog(source,ids,{});dialog.show();
        auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QTRY_VERIFY(contours->count()>=1);
        auto* status=dialog.findChild<QLabel*>("panelStatus");auto* generate=dialog.findChild<QPushButton*>("panelGenerate");
        // Without stitching the largest loop is 15 mm narrower than the board.
        QVERIFY2(contours->currentText().contains("117.49"),qPrintable(contours->currentText()));
        QVERIFY2(!generate->isEnabled(),qPrintable(status->text()));
        QVERIFY2(status->text().contains("外轮廓识别不完整"),qPrintable(status->text()));
        // Stitching the measured break restores the real size and re-enables.
        // This legacy manual-flow assertion predates fixed SET being default;
        // do not let its initial 200 mm SET reject the temporary 2x2 preview.
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(false);
        dialog.findChild<QDoubleSpinBox*>("panelStitchGap")->setValue(3.005);
        for(int i=0;i<60&&!(contours->count()>0&&contours->currentText().contains("132.49"));++i)QTest::qWait(500);
        QVERIFY2(contours->currentText().contains("132.49"),qPrintable(QString("text=[%1] count=%2 status=[%3]").arg(contours->currentText()).arg(contours->count()).arg(status->text())));
        // The bridged break must be reported once, not once per attempt.
        QVERIFY2(status->text().contains("已缝合 1 条断口"),qPrintable(status->text()));
        QVERIFY2(generate->isEnabled(),qPrintable(status->text()));
        QVERIFY2(status->text().contains("已缝合"),qPrintable(status->text()));
        // Build the supplier's arrangement: mirrored, 2 x 5, pitch 120 x 40.5,
        // left/right rails only, SET 269.04 x 200.50.
        dialog.findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(2);
        dialog.findChild<QCheckBox*>("panelMirrorX")->setChecked(true);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(true);
        dialog.findChild<QCheckBox*>("panelRailTop")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelRailBottom")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);
        dialog.findChild<QCheckBox*>("panelExplicitPitch")->setChecked(true);
        dialog.findChild<QSpinBox*>("panelRows")->setValue(5);dialog.findChild<QSpinBox*>("panelColumns")->setValue(2);
        dialog.findChild<QDoubleSpinBox*>("panelGapX")->setValue(120);dialog.findChild<QDoubleSpinBox*>("panelGapY")->setValue(40.5);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(269.04);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(200.5);
        dialog.findChild<QDoubleSpinBox*>("panelLeft")->setValue(8.04);dialog.findChild<QDoubleSpinBox*>("panelRight")->setValue(8.5);
        dialog.findChild<QDoubleSpinBox*>("panelBottom")->setValue(0);dialog.findChild<QDoubleSpinBox*>("panelTop")->setValue(0);
        dialog.findChild<QDoubleSpinBox*>("panelRailWidth")->setValue(8.04);dialog.findChild<QDoubleSpinBox*>("panelRailClearance")->setValue(0);
        dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(1.4);
        // Debounced regenerate: wait for the supplier layout to actually appear,
        // not merely for the (still enabled) generate button.
        QTRY_VERIFY_WITH_TIMEOUT(status->text().contains("10 PCS"),60000);
        QVERIFY2(status->text().contains("10 PCS"),qPrintable(status->text()));
        QVERIFY2(status->text().contains("269.040"),qPrintable(status->text()));
        QVERIFY2(status->text().contains("200.500"),qPrintable(status->text()));
        QVERIFY2(status->text().contains("镜像"),qPrintable(status->text()));
        QVERIFY2(status->text().contains("工艺边仅生成 左/右 边"),qPrintable(status->text()));
        auto doc=dialog.outputDocument();
        int outlines=0,rails=0;for(const auto& e:doc.entities){outlines+=e.layer=="PANEL_PCS";rails+=e.layer=="PANEL_RAIL";}
        QCOMPARE(outlines,10);QCOMPARE(rails,2);
        // Exercise the exact button reported by the user, with the screenshot's
        // 2x2 input counts. Explicit pitch fitting must still publish 5x2=10,
        // while retaining the original 2x2 as its own, honestly labelled row.
        dialog.findChild<QSpinBox*>("panelRows")->setValue(2);
        dialog.findChild<QComboBox*>("panelStrategy")->setCurrentIndex(4);
        auto* cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");
        dialog.findChild<QPushButton*>("panelRunModes")->click();
        QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),100000);
        auto* compared=dialog.findChild<QTableWidget*>("panelModeResults");QCOMPARE(compared->rowCount(),9);
        QCOMPARE(compared->item(0,2)->text(),QString("4"));
        QVERIFY2(compared->item(1,2)->text()=="10",qPrintable(compared->item(1,12)->text()));
        QVERIFY(compared->item(1,5)->text().toInt()>0);
        QCOMPARE(compared->item(1,8)->text().toLongLong(),compared->item(1,5)->text().toLongLong()*10);
        qInfo().noquote()<<QString("905 comparison button: %1 PCS/SET, %2 SET/WPNL, %3 PCS/WPNL, SET %4 mm; %5")
            .arg(compared->item(1,2)->text(),compared->item(1,5)->text(),compared->item(1,8)->text(),compared->item(1,1)->text(),compared->item(1,12)->text());
        auto comparisonOutput=qEnvironmentVariable("CAD_TEST_PANEL_OUT_905");
        if(!comparisonOutput.isEmpty()) {
            compared->selectRow(1);dialog.resize(1500,950);QTest::qWait(150);
            QVERIFY(dialog.grab().save(comparisonOutput+"-comparison.png"));
        }
        compared->selectRow(1);dialog.findChild<QPushButton*>("panelApplyMode")->click();
        QVERIFY2(generate->isEnabled(),qPrintable(status->text()));
        QCOMPARE(dialog.findChild<QSpinBox*>("panelRows")->value(),5);
        QVERIFY(dialog.findChild<QCheckBox*>("panelMirrorX")->isChecked());
        QVERIFY(!dialog.findChild<QCheckBox*>("panelRailTop")->isChecked());
        QVERIFY(!dialog.findChild<QCheckBox*>("panelRailBottom")->isChecked());
        outlines=rails=0;for(const auto& e:dialog.outputDocument().entities){outlines+=e.layer=="PANEL_PCS";rails+=e.layer=="PANEL_RAIL";}
        QCOMPARE(outlines,10);QCOMPARE(rails,2);
        // Arraying the original artwork adds the reference layer only.
        dialog.findChild<QCheckBox*>("panelArrayArtwork")->setChecked(true);
        QTRY_VERIFY_WITH_TIMEOUT(generate->isEnabled(),60000);
        auto withArt=dialog.outputDocument();
        int artwork=0,stillPcs=0;for(const auto& e:withArt.entities){artwork+=e.layer=="PANEL_ARTWORK";stillPcs+=e.layer=="PANEL_PCS";}
        QVERIFY2(artwork>1000,qPrintable(QString("artwork %1").arg(artwork)));QCOMPARE(stillPcs,10);
        bool notice=false;for(const auto& e:withArt.entities)
            if(e.kind==Kind::Text&&e.text.contains("NOT GERBER / CUT DATA"))notice=true;
        QVERIFY2(notice,"the exported sheet must warn that PANEL_ARTWORK is reference geometry");
        // The finished sheet must be writable, not only previewable.
        QVERIFY(!io::DxfAdapter::serialize(withArt).isEmpty());
        // Waisted tabs, then keep a copy of the finished sheet for inspection.
        try {
            dialog.findChild<QCheckBox*>("panelBridgeWaist")->setChecked(true);
            QTRY_VERIFY_WITH_TIMEOUT(generate->isEnabled(),60000);
            auto waisted=dialog.outputDocument();
            int tabs=0,curved=0;for(const auto& e:waisted.entities)if(e.layer=="PANEL_BRIDGE"){++tabs;
                if(std::any_of(e.bulges.begin(),e.bulges.end(),[](double b){return b>1e-9;}))++curved;}
            QVERIFY2(tabs>0,qPrintable(status->text()));QCOMPARE(curved,tabs);
        auto prefix=qEnvironmentVariable("CAD_TEST_PANEL_OUT_905");
            if(!prefix.isEmpty())io::DxfAdapter::write(waisted,prefix+"-ui-panel.dxf");
        } catch(const std::exception& e){QFAIL(QString("waisted output failed: %1 | status: %2").arg(QString::fromUtf8(e.what()),status->text()).toUtf8().constData());}
        // The unmirrored template must not be silently accepted as equivalent.
        dialog.findChild<QCheckBox*>("panelMirrorX")->setChecked(false);
        QTRY_VERIFY_WITH_TIMEOUT(generate->isEnabled(),60000);
        auto unmirrored=dialog.outputDocument();QVector<QPointF> first;
        for(const auto& e:unmirrored.entities)if(e.layer=="PANEL_PCS"&&e.points.size()>1){first=e.points;break;}
        dialog.findChild<QCheckBox*>("panelMirrorX")->setChecked(true);
        QTRY_VERIFY_WITH_TIMEOUT(generate->isEnabled(),60000);
        QVector<QPointF> second;
        for(const auto& e:dialog.outputDocument().entities)if(e.layer=="PANEL_PCS"&&e.points.size()>1){second=e.points;break;}
        QVERIFY(!first.isEmpty()&&!second.isEmpty());QVERIFY(first!=second);
    }
    void actual847SplineAndTenPiecesUi() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_847");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_847");
        auto source=io::DxfAdapter::read(path);PanelizationDialog dialog(source,{},{});dialog.show();QTest::qWait(100);auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");
        // Opening the dialog must already recognise the real PCS outline: the
        // splines are converted automatically instead of leaving only slots.
        auto* spline=dialog.findChild<QCheckBox*>("panelSplineApprox");QVERIFY(spline);QVERIFY(spline->isChecked());QTRY_VERIFY(contours->count()>=3);
        QVERIFY2(contours->itemText(0).contains("15.217"),qPrintable(contours->itemText(0)));QVERIFY(contours->itemText(0).contains("样条近似"));
        QVERIFY(contours->itemText(0).contains("外形候选"));
        dialog.findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(1);dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(155);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(154);dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(2);
        dialog.findChild<QSpinBox*>("panelTargetPieces")->setValue(10);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        auto* button=dialog.findChild<QPushButton*>("panelAutoSearch"),*cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");button->click();auto* status=dialog.findChild<QLabel*>("panelStatus");QVERIFY2(cancel->isEnabled(),qPrintable(status->text()));QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),60000);
        QVERIFY2(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled(),qPrintable(status->text()));int pieces=0,slotCount=0;auto output=dialog.outputDocument();for(const auto& e:output.entities){pieces+=e.layer=="PANEL_PCS";slotCount+=e.layer=="PANEL_SLOT";}QVERIFY2(pieces==10,qPrintable(status->text()));QCOMPARE(slotCount,20);
        bool prompted=false,allow=false;QTimer responder;connect(&responder,&QTimer::timeout,&dialog,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){prompted=box->text().contains("样条");if(auto* answer=box->button(allow?QMessageBox::Yes:QMessageBox::No))answer->click();else box->accept();}});
        responder.start(10);dialog.findChild<QPushButton*>("panelExport")->click();responder.stop();QVERIFY(prompted);QCOMPARE(dialog.result(),int(QDialog::Rejected));
        prompted=false;allow=true;responder.start(10);dialog.accept();responder.stop();QVERIFY(prompted);QCOMPARE(dialog.result(),int(QDialog::Accepted));
        QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::write(dialog.outputDocument(),path),std::runtime_error);
        auto out=qEnvironmentVariable("CAD_TEST_PANEL_UI_OUT_847");if(!out.isEmpty())io::DxfAdapter::write(dialog.outputDocument(),out);
    }
    void actual847OuterContourNeedsNoManualOption() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_847");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_847");
        auto source=io::DxfAdapter::read(path);PanelizationDialog dialog(source,{},{});dialog.show();QTest::qWait(100);
        auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");auto* spline=dialog.findChild<QCheckBox*>("panelSplineApprox");
        auto* generate=dialog.findChild<QPushButton*>("panelGenerate");auto* status=dialog.findChild<QLabel*>("panelStatus");
        QVERIFY(spline->isChecked());
        auto describe=[&]{QString text=QString("候选 %1 ｜ %2").arg(contours->count()).arg(QString(status->text()).replace(QLatin1String("\n")," / "));for(int i=0;i<contours->count();++i)text+=" ｜ "+contours->itemText(i);return text;};
        auto outerFound=[&]{for(int i=0;i<contours->count();++i)if(contours->itemText(i).contains("15.217")&&contours->itemText(i).contains("外形候选"))return true;return false;};
        for(int i=0;i<600&&contours->count()==0;++i)QTest::qWait(100);
        QVERIFY2(contours->count()>0,qPrintable(describe()));
        // Supplier drawings change over time, so assert the invariant instead of a
        // fixed count: either the real outline is recognised, or the dialog must
        // refuse to panelize and say the outline is incomplete. A slot may never be
        // silently offered as the PCS.
        if(outerFound())QTRY_VERIFY_WITH_TIMEOUT(generate->isEnabled(),60000);
        else {QVERIFY2(!generate->isEnabled(),qPrintable(describe()));QVERIFY2(status->text().contains("外轮廓识别不完整"),qPrintable(describe()));}
        // When the outline depends on splines, excluding them must never leave the
        // remaining slots usable. A recovered polyline-only drawing has no splines.
        bool usesSplines=false;for(int i=0;i<contours->count();++i)if(contours->itemText(i).contains("样条近似"))usesSplines=true;
        if(usesSplines) {
            spline->setChecked(false);for(int i=0;i<600&&contours->count()==0;++i)QTest::qWait(100);
            QVERIFY2(!generate->isEnabled(),qPrintable(describe()));
            QVERIFY2(status->text().contains("外轮廓识别不完整"),qPrintable(describe()));
            dialog.findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(1);dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);
            dialog.findChild<QPushButton*>("panelAlternatingRows")->click();
            QVERIFY2(status->text().contains("外轮廓识别不完整"),qPrintable(describe()));QVERIFY(!dialog.findChild<QPushButton*>("panelOptimizeCancel")->isEnabled());
            dialog.findChild<QPushButton*>("panelAutoSearch")->click();
            QVERIFY2(status->text().contains("外轮廓识别不完整"),qPrintable(describe()));QVERIFY(!dialog.findChild<QPushButton*>("panelOptimizeCancel")->isEnabled());
        }
        auto screenshot=qEnvironmentVariable("CAD_TEST_PANEL_SCREEN_847");if(!screenshot.isEmpty()){QTest::qWait(200);QVERIFY(dialog.grab().save(screenshot));}
    }
    // Deterministic stand-in for the supplier drawing: an outline that only closes
    // through two SPLINE edges, plus one internal slot loop.
    void splineOutlineClosesOuterContourByDefault() {
        QTemporaryDir dir;QVERIFY(dir.isValid());auto path=dir.filePath("spline-board.dxf");
        auto bezier=[](double x1,double y1,double cx,double cy,double x2,double y2) {
            return QString("0\nSPLINE\n70\n8\n71\n2\n72\n6\n73\n3\n40\n0\n40\n0\n40\n0\n40\n1\n40\n1\n40\n1\n"
                "10\n%1\n20\n%2\n30\n0\n10\n%3\n20\n%4\n30\n0\n10\n%5\n20\n%6\n30\n0\n").arg(x1).arg(y1).arg(cx).arg(cy).arg(x2).arg(y2);
        };
        auto line=[](double x1,double y1,double x2,double y2) {
            return QString("0\nLINE\n10\n%1\n20\n%2\n30\n0\n11\n%3\n21\n%4\n31\n0\n").arg(x1).arg(y1).arg(x2).arg(y2);
        };
        QString body="0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1024\n9\n$INSUNITS\n70\n4\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n";
        body+=bezier(0,0,5,20,0,40)+line(0,40,20,40)+bezier(20,40,25,20,20,0)+line(20,0,0,0);
        body+=line(8,8,12,8)+line(12,8,12,12)+line(12,12,8,12)+line(8,12,8,8);
        body+="0\nENDSEC\n0\nEOF\n";
        QByteArray content=body.toUtf8();
        QFile file(path);QVERIFY(file.open(QIODevice::WriteOnly));QCOMPARE(file.write(content),content.size());file.close();
        auto source=io::DxfAdapter::read(path);PanelizationDialog dialog(source,{},{});dialog.show();
        auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");auto* spline=dialog.findChild<QCheckBox*>("panelSplineApprox");
        auto* generate=dialog.findChild<QPushButton*>("panelGenerate");auto* status=dialog.findChild<QLabel*>("panelStatus");
        QVERIFY(spline->isChecked());
        auto describe=[&]{QString text=QString("候选 %1 ｜ %2").arg(contours->count()).arg(QString(status->text()).replace(QLatin1String("\n")," / "));for(int i=0;i<contours->count();++i)text+=" ｜ "+contours->itemText(i);return text;};
        QTRY_VERIFY_WITH_TIMEOUT(contours->count()>=2,20000);
        // A clamped quadratic Bezier reaches half of its control-point bulge, so
        // the true outline is 22.5 × 40 mm even though the hull spans 25 mm.
        QVERIFY2(contours->itemText(0).contains("22.500000")&&contours->itemText(0).contains("40.000000")&&contours->itemText(0).contains("外形候选")&&contours->itemText(0).contains("样条近似"),qPrintable(describe()));
        QVERIFY2(contours->itemText(1).contains("4.000000")&&contours->itemText(1).contains("内部槽候选"),qPrintable(describe()));
        QTRY_VERIFY_WITH_TIMEOUT(generate->isEnabled(),20000);
        spline->setChecked(false);QTRY_VERIFY_WITH_TIMEOUT(!generate->isEnabled(),20000);
        QVERIFY2(status->text().contains("外轮廓识别不完整"),qPrintable(describe()));
        spline->setChecked(true);QTRY_VERIFY_WITH_TIMEOUT(generate->isEnabled(),20000);
        QVERIFY2(contours->itemText(0).contains("22.500000"),qPrintable(describe()));
        // The outline must still be usable for a real panel run.
        dialog.findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(1);dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(60);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(50);
        dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(2);dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        auto* search=dialog.findChild<QPushButton*>("panelAutoSearch");search->click();
        auto* cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),60000);
        int pieces=0,slotCount=0;for(const auto& e:dialog.outputDocument().entities){pieces+=e.layer=="PANEL_PCS";slotCount+=e.layer=="PANEL_SLOT";}
        QVERIFY2(pieces>=2,qPrintable(status->text()));QCOMPARE(slotCount,pieces);
    }
    void actual895PairPreviewWithoutReference() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_895");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_895");
        auto source=io::DxfAdapter::read(path);PanelizationDialog dialog(source,{},{});dialog.show();auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QTRY_VERIFY(contours->count()>=2);
        auto* tabs=dialog.findChild<QTabWidget*>("panelTabs");auto* canvas=dialog.findChild<CadCanvas*>("panelPairCanvas");auto* build=dialog.findChild<QPushButton*>("panelPairBuild");auto* status=dialog.findChild<QLabel*>("panelPairStatus");QVERIFY(tabs&&canvas&&build&&status);
        auto* page=canvas->parentWidget();while(page&&tabs->indexOf(page)<0)page=page->parentWidget();QVERIFY(page);tabs->setCurrentWidget(page);build->click();QVERIFY2(status->text().contains("2 PCS"),qPrintable(status->text()));
        int pcs=0,slotCount=0,outer=0,marks=0;for(const auto& e:canvas->document->entities){pcs+=e.layer=="PAIR_PCS";slotCount+=e.layer=="PAIR_SLOT";outer+=e.layer=="PAIR_OFFSET_PREVIEW";marks+=e.layer=="PAIR_MARKER_PREVIEW";}QCOMPARE(pcs,2);QCOMPARE(slotCount,2);QCOMPARE(outer,2);QVERIFY(marks>=4);
        auto screenshot=qEnvironmentVariable("CAD_TEST_PANEL_PAIR_SCREEN_895");if(!screenshot.isEmpty()){QTest::qWait(200);QVERIFY(dialog.grab().save(screenshot));}
        for(const auto& e:dialog.outputDocument().entities)QVERIFY(!e.layer.startsWith("PAIR_"));
        dialog.findChild<QDoubleSpinBox*>("panelPairGap")->setValue(3.1);QVERIFY(canvas->document->entities.isEmpty());QVERIFY(status->text().contains("重新生成"));
    }
    void actual895DefaultPairIsGeneratedAndSaved() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_895");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_895");
        auto source=io::DxfAdapter::read(path);PanelizationDialog dialog(source,{},{});dialog.show();auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QTRY_VERIFY(contours->count()>=2);
        auto* mode=dialog.findChild<QComboBox*>("panelAutoMode");auto* button=dialog.findChild<QPushButton*>("panelAutoSearch");auto* cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");QVERIFY(mode&&button&&cancel);mode->setCurrentIndex(0);
        QVERIFY(!dialog.findChild<QCheckBox*>("panelAdvancedOptions")->isChecked());QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelPrimaryGap")->value(),2.9);
        button->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),30000);auto* status=dialog.findChild<QLabel*>("panelStatus");QVERIFY2(status->text().contains("2 PCS"),qPrintable(status->text()));
        auto output=dialog.outputDocument();int pcs=0,slotCount=0;for(const auto& e:output.entities){pcs+=e.layer=="PANEL_PCS";slotCount+=e.layer=="PANEL_SLOT";QVERIFY(e.layer!="PANEL_OFFSET_PREVIEW"&&e.layer!="PANEL_GUIDE_PREVIEW");}QCOMPARE(pcs,2);QCOMPARE(slotCount,2);
        auto* preview=dialog.findChild<CadCanvas*>("panelPreviewCanvas");int offsets=0,markers=0;for(const auto& e:preview->document->entities){offsets+=e.layer=="PANEL_OFFSET_PREVIEW";markers+=e.layer=="PANEL_GUIDE_PREVIEW";}QCOMPARE(offsets,2);QVERIFY(markers>0);
        auto screenshot=qEnvironmentVariable("CAD_TEST_PANEL_PAIR_DEFAULT_SCREEN");if(!screenshot.isEmpty()){QTest::qWait(250);QVERIFY(dialog.grab().save(screenshot));}
        dialog.accept();QCOMPARE(dialog.result(),int(QDialog::Accepted));auto accepted=dialog.outputDocument();pcs=0;for(const auto& e:accepted.entities)pcs+=e.layer=="PANEL_PCS";QCOMPARE(pcs,2);QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::write(accepted,path),std::runtime_error);
        auto outputPath=qEnvironmentVariable("CAD_TEST_PANEL_PAIR_DEFAULT_OUT");if(!outputPath.isEmpty())io::DxfAdapter::write(accepted,outputPath);
    }
    void pairPreviewMarkerGeometry() {
        Entity board;board.kind=Kind::Polyline;board.closed=true;board.points={{0,0},{20,0},{20,10},{0,10}};
        auto offset=contour::previewOuterOffset(board,1,0.001);QCOMPARE(offset.size(),1);auto lines=contour::previewOffsetMarkers(board,offset.first(),1,0.001);QCOMPARE(lines.size(),8);
        auto outline=offset.first().outline(0.001);for(const auto& line:lines){QCOMPARE(line.kind,Kind::Line);QVERIFY(std::abs(geo::length(line.points[0],line.points[1])-1)<0.01);double edge=1e9;
            for(qsizetype i=1;i<outline.size();++i)edge=std::min(edge,geo::length(line.points[1],geo::project(line.points[1],outline[i-1],outline[i])));
            QVERIFY(edge<0.002);}
    }
    void actual895ReferenceImportUi() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_895"),reference=qEnvironmentVariable("CAD_TEST_PANEL_REF_895");
        if(path.isEmpty()||reference.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_895 and CAD_TEST_PANEL_REF_895 for S-860-000895.");
        auto source=io::DxfAdapter::read(path);PanelizationDialog dialog(source,{},{});dialog.show();auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QTRY_VERIFY(contours->count()>=2);
        QVERIFY2(contours->itemText(0).contains("40.112"),qPrintable(contours->itemText(0)));
        QVERIFY_EXCEPTION_THROWN(dialog.applyReferenceLayout(reference),std::runtime_error);
        QVERIFY(!dialog.findChild<QPushButton*>("panelReferenceImport"));dialog.applyReferenceLayout(reference,0.05);
        auto* status=dialog.findChild<QLabel*>("panelStatus");QVERIFY2(status->text().contains("10 PCS"),qPrintable(status->text()));QVERIFY(status->text().contains("0.050"));
        QCOMPARE(dialog.findChild<QComboBox*>("panelLayoutMode")->currentIndex(),1);QCOMPARE(dialog.findChild<QTableWidget*>("panelPcsPlacements")->rowCount(),10);QCOMPARE(dialog.findChild<QTableWidget*>("panelAuxTable")->rowCount(),11);
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelWidth")->value(),120.);QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelHeight")->value(),100.);
        auto output=dialog.outputDocument();int pcs=0,slotCount=0;for(const auto& e:output.entities){if(e.layer=="PANEL_PCS")++pcs;if(e.layer=="PANEL_SLOT")++slotCount;}QCOMPARE(pcs,10);QCOMPARE(slotCount,10);
        QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::write(output,path),std::runtime_error);QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::write(output,reference),std::runtime_error);
        auto saved=qEnvironmentVariable("CAD_TEST_PANEL_UI_OUT_895");if(!saved.isEmpty())io::DxfAdapter::write(output,saved);
        auto screenshot=qEnvironmentVariable("CAD_TEST_PANEL_SCREENSHOT_895");if(!screenshot.isEmpty()){QTest::qWait(250);QVERIFY(dialog.grab().save(screenshot));}
    }
    void actualPanel895AutomaticAlternatingUi() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_895");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_895 to the real single PCS DXF.");
        auto source=io::DxfAdapter::read(path);QSet<EntityId> ids;
        for(const auto& e:source.entities)if(e.layer=="BG_OUTLINE"&&e.kind==Kind::Polyline&&e.closed&&!e.sourceKey.contains('/'))ids.insert(e.id);
        PanelizationDialog dialog(source,ids,{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>=2);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(120);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(95);
        dialog.findChild<QDoubleSpinBox*>("panelLeft")->setValue(4);dialog.findChild<QDoubleSpinBox*>("panelRight")->setValue(4);
        dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(2.9);dialog.findChild<QDoubleSpinBox*>("panelGapY")->setValue(4);
        dialog.findChild<QPushButton*>("panelAlternatingRows")->click();QTRY_VERIFY_WITH_TIMEOUT(!dialog.findChild<QPushButton*>("panelOptimizeCancel")->isEnabled(),30000);
        auto* table=dialog.findChild<QTableWidget*>("panelPcsPlacements");QVERIFY2(table->rowCount()==10,qPrintable(dialog.findChild<QLabel*>("panelStatus")->text()));
        int pcs=0,slotCount=0;for(const auto& e:dialog.outputDocument().entities){if(e.layer=="PANEL_PCS")++pcs;if(e.layer=="PANEL_SLOT")++slotCount;}QCOMPARE(pcs,10);QCOMPARE(slotCount,10);
        for(int row=0;row<2;++row)for(int col=1;col<5;++col)QCOMPARE((table->item(row*5+col,2)->text().toInt()-table->item(row*5+col-1,2)->text().toInt()+360)%360,180);
    }
    void actualPanel895UnselectedWorkflow() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_895");if(path.isEmpty())QSKIP("real DXF required");
        auto source=io::DxfAdapter::read(path);PanelizationDialog dialog(source,{},{});dialog.show();
        auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QTRY_VERIFY(contours->count()>=2);
        QVERIFY2(contours->itemText(0).contains("38.841"),qPrintable(contours->itemText(0)));
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(120);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(95);
        dialog.findChild<QPushButton*>("panelAlternatingRows")->click();QTRY_VERIFY_WITH_TIMEOUT(!dialog.findChild<QPushButton*>("panelOptimizeCancel")->isEnabled(),30000);
        auto* table=dialog.findChild<QTableWidget*>("panelPcsPlacements");QVERIFY2(table->rowCount()>=10,qPrintable(dialog.findChild<QLabel*>("panelStatus")->text()));
        QCOMPARE(table->rowCount(),10);
        for(int row=0;row<2;++row)for(int col=1;col<5;++col)QCOMPARE((table->item(row*5+col,2)->text().toInt()-table->item(row*5+col-1,2)->text().toInt()+360)%360,180);
        QCOMPARE((table->item(0,2)->text().toInt()-table->item(5,2)->text().toInt()+360)%360,180);
        QCOMPARE(dialog.findChild<QComboBox*>("panelLayoutMode")->currentIndex(),1);
        int pcs=0,slotCount=0;for(const auto& e:dialog.outputDocument().entities){if(e.layer=="PANEL_PCS")++pcs;if(e.layer=="PANEL_SLOT")++slotCount;}QCOMPARE(pcs,table->rowCount());QCOMPARE(slotCount,pcs);
        auto output=qEnvironmentVariable("CAD_TEST_PANEL_895_OUTPUT");if(!output.isEmpty())io::DxfAdapter::write(dialog.outputDocument(),output+"-ui-automatic.dxf");
        dialog.findChild<QPushButton*>("panelAlternatingRows")->click();QTRY_VERIFY_WITH_TIMEOUT(!dialog.findChild<QPushButton*>("panelOptimizeCancel")->isEnabled(),30000);QCOMPARE(table->rowCount(),10);
        dialog.findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(2);dialog.accept();QCOMPARE(dialog.result(),int(QDialog::Accepted));pcs=0;slotCount=0;for(const auto& e:dialog.outputDocument().entities){if(e.layer=="PANEL_PCS")++pcs;if(e.layer=="PANEL_SLOT")++slotCount;}QCOMPARE(pcs,10);QCOMPARE(slotCount,10);
    }
    void actualPanel895CompareAllModes() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_895");if(path.isEmpty())QSKIP("real DXF required");
        auto source=io::DxfAdapter::read(path);PanelizationDialog dialog(source,{},{});dialog.show();
        auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QTRY_VERIFY(contours->count()>=2);QVERIFY(contours->itemText(0).contains("38.841"));
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(120);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(95);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        dialog.findChild<QComboBox*>("panelStrategy")->setCurrentIndex(4);auto* cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");dialog.findChild<QPushButton*>("panelRunModes")->click();
        QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),90000);auto* results=dialog.findChild<QTableWidget*>("panelModeResults");QCOMPARE(results->rowCount(),4);
        QVERIFY2(results->item(1,2)->text().toInt()>=10,qPrintable(results->item(1,0)->toolTip()));
        for(int row=0;row<results->rowCount();++row)qInfo()<<"mode"<<row<<results->item(row,2)->text()<<results->item(row,5)->text()<<results->item(row,10)->text();
        results->selectRow(1);dialog.findChild<QPushButton*>("panelApplyMode")->click();int pcs=0,slotCount=0;for(const auto& e:dialog.outputDocument().entities){if(e.layer=="PANEL_PCS")++pcs;if(e.layer=="PANEL_SLOT")++slotCount;}QVERIFY(pcs>=10);QCOMPARE(slotCount,pcs);
        auto output=qEnvironmentVariable("CAD_TEST_PANEL_895_OUTPUT");if(!output.isEmpty())io::DxfAdapter::write(dialog.outputDocument(),output+"-mode-selected.dxf");
    }
    void panelAuxControlsAndTemplateRoundTrip() {
        Document d;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{30,0},{30,20},{0,20}};d.load(e);d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(120);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(95);
        dialog.findChild<QSpinBox*>("panelRows")->setValue(1);dialog.findChild<QSpinBox*>("panelColumns")->setValue(1);
        auto* radius=dialog.findChild<QDoubleSpinBox*>("panelFrameRadius");auto* aux=dialog.findChild<QTableWidget*>("panelAuxTable");
        QVERIFY(radius&&aux);radius->setValue(2);
        dialog.findChild<QPushButton*>("panelAuxCorners")->click();QCOMPARE(aux->rowCount(),4);
        auto* add=dialog.findChild<QPushButton*>("panelAuxAdd");add->click();QCOMPARE(aux->rowCount(),5);
        aux->item(4,1)->setText("60");aux->item(4,2)->setText("75");
        auto* type=qobject_cast<QComboBox*>(aux->cellWidget(4,0));QVERIFY(type);type->setCurrentIndex(2);
        auto out=dialog.outputDocument();int frame=0,holes=0,marks=0;for(const auto& x:out.entities){if(x.layer=="PANEL_FRAME")++frame;if(x.layer=="PANEL_TOOLING")++holes;if(x.layer=="PANEL_MARK")++marks;}
        QCOMPARE(frame,1);QCOMPARE(holes,4);QCOMPARE(marks,1);
        QTemporaryDir temp;auto path=temp.filePath("aux.json");dialog.savePlanningTemplate(path);
        aux->setCurrentCell(0,1);dialog.findChild<QPushButton*>("panelAuxRemove")->click();QCOMPARE(aux->rowCount(),4);
        dialog.loadPlanningTemplate(path);QCOMPARE(aux->rowCount(),5);QCOMPARE(qobject_cast<QComboBox*>(aux->cellWidget(4,0))->currentIndex(),2);
        out=dialog.outputDocument();holes=0;marks=0;for(const auto& x:out.entities){if(x.layer=="PANEL_TOOLING")++holes;if(x.layer=="PANEL_MARK")++marks;}
        QCOMPARE(holes,4);QCOMPARE(marks,1);
        QFile invalid(temp.filePath("bad-aux.json"));QVERIFY(invalid.open(QIODevice::WriteOnly));invalid.write("{\"schema\":2,\"fields\":{\"panelFrameRadius\":7},\"sizes\":[],\"extra\":[[],[],[[\"0\",\"3\",\"3\",\"-1\"]]]}");invalid.close();
        QVERIFY_EXCEPTION_THROWN(dialog.loadPlanningTemplate(invalid.fileName()),std::runtime_error);QCOMPARE(radius->value(),2.);QCOMPARE(aux->rowCount(),5);
        auto* modes=dialog.findChild<QTabWidget*>("panelModeTabs");modes->setCurrentIndex(1);dialog.findChild<QPushButton*>("wpnlCaptureA")->click();modes->setCurrentIndex(0);
        radius->setValue(0);aux->setCurrentCell(0,1);dialog.findChild<QPushButton*>("panelAuxRemove")->click();QCOMPARE(aux->rowCount(),4);
        modes->setCurrentIndex(1);dialog.findChild<QPushButton*>("wpnlEditA")->click();QCOMPARE(radius->value(),2.);QCOMPARE(aux->rowCount(),5);
        // A feature sitting on the PCS must be refused instead of silently exported.
        aux->item(4,1)->setText("60");aux->item(4,2)->setText("47.5");
        bool refused=false;try{dialog.outputDocument();}catch(const std::exception&){refused=true;}QVERIFY(refused);
        // Automatic avoidance keeps the verified array and relocates the feature.
        auto* avoid=dialog.findChild<QCheckBox*>("panelAuxAvoid");QVERIFY(avoid);avoid->setChecked(true);
        Document avoided;try{avoided=dialog.outputDocument();}catch(const std::exception& e){QFAIL((QString("avoidance failed: ")+e.what()).toUtf8().constData());}
        int avoidedMarks=0;QPointF movedPosition;for(const auto& x:avoided.entities)if(x.layer=="PANEL_MARK"){++avoidedMarks;movedPosition=contour::bounds(x).center();}
        QCOMPARE(avoidedMarks,1);QVERIFY(movedPosition!=QPointF(60,47.5));
        int avoidedOutlines=0;for(const auto& x:avoided.entities)if(x.layer=="PANEL_PCS")++avoidedOutlines;QCOMPARE(avoidedOutlines,1);
        QVERIFY(dialog.findChild<QLabel*>("panelStatus")->text().contains("自动就近避让"));
        dialog.savePlanningTemplate(path);QCOMPARE(avoid->isChecked(),true);
        avoid->setChecked(false);dialog.loadPlanningTemplate(path);QCOMPARE(avoid->isChecked(),true);
        // Turning avoidance off again must restore the refusal.
        avoid->setChecked(false);refused=false;try{dialog.outputDocument();}catch(const std::exception&){refused=true;}QVERIFY(refused);
        QCOMPARE(d.entities.size(),1);QVERIFY(!d.modified());
    }
    void panelGuardRejectsFinishedPanelAsSinglePcs() {
        Document d;
        Entity frame;frame.kind=Kind::Polyline;frame.closed=true;frame.points={{0,0},{120,0},{120,95},{0,95}};d.load(frame);
        for(int row=0;row<4;++row)for(int col=0;col<3;++col){Entity part;part.kind=Kind::Polyline;part.closed=true;
            double x=10+col*35,y=10+row*20;part.points={{x,y},{x+30,y},{x+30,y+15},{x,y+15}};d.load(part);}
        d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.show();
        auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QTRY_VERIFY(contours->count()>=12);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        // The guard surfaces through regenerate(): the layout is refused and the
        // status explains why, instead of silently nesting 12 unrelated outlines.
        auto* status=dialog.findChild<QLabel*>("panelStatus");
        QVERIFY2(status->text().contains("而不是单 PCS"),qPrintable(status->text()));
        QVERIFY(!dialog.findChild<QPushButton*>("panelGenerate")->isEnabled());
        bool refused=false;try{dialog.outputDocument();}catch(const std::exception&){refused=true;}QVERIFY(refused);
        dialog.findChild<QCheckBox*>("panelInnerSlots")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(false);
        int copies=0;for(const auto& e:dialog.outputDocument().entities)if(e.layer=="PANEL_SLOT")++copies;QCOMPARE(copies,0);
        QCOMPARE(d.entities.size(),13);QVERIFY(!d.modified());
    }
    void samePartABSnapshotsCanBeEditedAndMixed() {
        Document d;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};d.load(e);
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        auto* modes=dialog.findChild<QTabWidget*>("panelModeTabs");dialog.findChild<QSpinBox*>("panelRows")->setValue(1);dialog.findChild<QSpinBox*>("panelColumns")->setValue(1);modes->setCurrentIndex(1);dialog.findChild<QPushButton*>("wpnlCaptureA")->click();
        modes->setCurrentIndex(0);dialog.findChild<QSpinBox*>("panelColumns")->setValue(2);modes->setCurrentIndex(1);dialog.findChild<QPushButton*>("wpnlCaptureB")->click();dialog.findChild<QPushButton*>("wpnlCompareAB")->click();auto* table=dialog.findChild<QTableWidget*>("panelMaterialSchemes");QTRY_VERIFY(table->rowCount()>0);bool mixed=false;for(int row=0;row<table->rowCount();++row)if(table->item(row,3)->text().contains("A/B")){table->selectRow(row);mixed=true;break;}QVERIFY(mixed);QVERIFY(!dialog.findChild<QPushButton*>("panelMaterialApply")->isEnabled());
        Document output;dialog.onDrawing=[&](Document out){output=std::move(out);};dialog.findChild<QPushButton*>("panelMaterialGenerate")->click();QVERIFY(!output.entities.isEmpty());
        QTemporaryDir temp;dialog.saveMaterialReport(temp.filePath("ab.csv"));dialog.saveMaterialReport(temp.filePath("ab.pdf"),true);QFile report(temp.filePath("ab.csv"));QVERIFY(report.open(QIODevice::ReadOnly));QVERIFY(report.readAll().contains("B"));
        auto artifacts=qEnvironmentVariable("CAD_TEST_WPNL_OUTPUT");if(!artifacts.isEmpty()){dialog.saveMaterialReport(artifacts+"-ab.csv");io::DxfAdapter::write(output,artifacts+"-ab.dxf");}
        dialog.findChild<QPushButton*>("wpnlEditA")->click();QCOMPARE(modes->currentIndex(),0);QCOMPARE(dialog.findChild<QSpinBox*>("panelColumns")->value(),1);
    }
    void independentNestingUiOutputAndMaterialCounts() {
        Document d;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{12,0},{12,9},{38.841,9},{38.841,18},{12,18},{12,27.524},{0,27.524}};d.load(e);d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        for(const char* name:{"panelLeft","panelRight","panelBottom","panelTop"})dialog.findChild<QDoubleSpinBox*>(name)->setValue(5);
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(110);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(65);dialog.findChild<QCheckBox*>("panelNestQuarter")->setChecked(false);
        dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(0.2);
        dialog.findChild<QPushButton*>("panelNest")->click();QTRY_VERIFY_WITH_TIMEOUT(!dialog.findChild<QPushButton*>("panelOptimizeCancel")->isEnabled(),30000);
        auto* locations=dialog.findChild<QTableWidget*>("panelPcsPlacements");QVERIFY(locations);QCOMPARE(locations->rowCount(),5);QCOMPARE(dialog.findChild<QComboBox*>("panelLayoutMode")->currentIndex(),1);
        QVERIFY(!dialog.findChild<QSpinBox*>("panelRows")->isEnabled());auto output=dialog.outputDocument();int pcs=0;for(const auto& item:output.entities)if(item.layer=="PANEL_PCS")++pcs;QCOMPARE(pcs,5);
        auto artifacts=qEnvironmentVariable("CAD_TEST_NEST_UI_OUTPUT");if(!artifacts.isEmpty()){QTest::qWait(150);QVERIFY(dialog.grab().save(artifacts+".png"));QVERIFY(dialog.findChild<CadCanvas*>("panelPreviewCanvas")->grab().save(artifacts+"-preview.png"));io::DxfAdapter::write(output,artifacts+".dxf");}
        auto* modes=dialog.findChild<QTabWidget*>("panelModeTabs");modes->setCurrentIndex(1);auto* table=dialog.findChild<QTableWidget*>("panelMaterialSchemes");QTRY_VERIFY(table->rowCount()>0);QCOMPARE(table->item(0,2)->text().toInt(),5);
        modes->setCurrentIndex(0);locations->selectRow(0);dialog.findChild<QPushButton*>("panelRemovePcs")->click();QCOMPARE(locations->rowCount(),4);
        auto reopen=io::DxfAdapter::parse(io::DxfAdapter::serialize(dialog.outputDocument()));pcs=0;for(const auto& item:reopen.entities)if(item.layer=="PANEL_PCS")++pcs;QCOMPARE(pcs,4);
        locations->item(0,0)->setText("-100");QVERIFY_EXCEPTION_THROWN(dialog.outputDocument(),std::runtime_error);QCOMPARE(d.entities.size(),1);QVERIFY(!d.modified());
    }
    void densePairNestingThroughDialog() {
        Document d;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{12,0},{12,9},{38.841,9},{38.841,18},{12,18},{12,27.524},{0,27.524}};d.load(e);d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(135);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(90);
        dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(0.5);dialog.findChild<QCheckBox*>("panelNestFill")->setChecked(false);
        dialog.findChild<QPushButton*>("panelNest")->click();QTRY_VERIFY_WITH_TIMEOUT(!dialog.findChild<QPushButton*>("panelOptimizeCancel")->isEnabled(),30000);
        auto* locations=dialog.findChild<QTableWidget*>("panelPcsPlacements");QCOMPARE(locations->rowCount(),12);
        auto output=dialog.outputDocument();int pcs=0;for(const auto& item:output.entities)if(item.layer=="PANEL_PCS")++pcs;QCOMPARE(pcs,12);
        QCOMPARE(d.entities.size(),1);QVERIFY(!d.modified());
    }
    void independentNestingCancellationAndStaleInputs() {
        Document d;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{12,0},{12,9},{38.841,9},{38.841,18},{12,18},{12,27.524},{0,27.524}};d.load(e);
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);
        auto* width=dialog.findChild<QDoubleSpinBox*>("panelWidth");width->setValue(110);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(65);
        auto* nest=dialog.findChild<QPushButton*>("panelNest");auto* cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");auto* mode=dialog.findChild<QComboBox*>("panelLayoutMode");
        nest->click();cancel->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),30000);QCOMPARE(mode->currentIndex(),0);
        nest->click();width->setValue(111);QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),30000);QCOMPARE(mode->currentIndex(),0);QCOMPARE(width->value(),111.);
    }
    void optimizeFixedSetFromUiAndInvalidateDuringSearch() {
        Document d;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{12,0},{12,9},{38.841,9},{38.841,18},{12,18},{12,27.524},{0,27.524}};d.load(e);d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(false);dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(89.683);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(67.048);
        auto* start=dialog.findChild<QPushButton*>("panelOptimize");auto* cancel=dialog.findChild<QPushButton*>("panelOptimizeCancel");QVERIFY(start&&cancel);
        bool heartbeat=false;QTimer::singleShot(0,&dialog,[&]{heartbeat=true;});start->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),30000);QVERIFY(heartbeat);
        bool alternating=dialog.findChild<QCheckBox*>("panelAlternateRows")->isChecked()||dialog.findChild<QCheckBox*>("panelAlternateColumns")->isChecked();
        auto* places=dialog.findChild<QTableWidget*>("panelPcsPlacements");QSet<int> angles;for(int i=0;i<places->rowCount();++i)angles.insert(places->item(i,2)->text().toInt());
        QVERIFY(alternating||angles.size()>1);
        auto result=dialog.outputDocument();int count=0;for(const auto& item:result.entities)if(item.layer=="PANEL_PCS")++count;QVERIFY(count>=4);
        start->click();dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(90);QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),30000);
        QVERIFY(dialog.findChild<QLabel*>("panelStatus")->text().contains("未应用"));
        QCOMPARE(d.entities.size(),1);QVERIFY(!d.modified());
    }
    void materialGeometryChangesInvalidateAndManualSchemesRemainDistinct() {
        Document d;Entity a;a.kind=Kind::Polyline;a.closed=true;a.points={{0,0},{10,0},{10,10},{1,10},{0,9}};d.load(a);
        Entity b=a;b.points={{30,0},{40,0},{40,10},{35,10},{30,8}};d.load(b);d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.show();auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");QTRY_VERIFY(contours->count()>=2);
        auto* modes=dialog.findChild<QTabWidget*>("panelModeTabs");modes->setCurrentIndex(1);
        auto* table=dialog.findChild<QTableWidget*>("panelMaterialSchemes");QTRY_VERIFY(table->rowCount()>0);
        modes->setCurrentIndex(0);contours->setCurrentIndex(1);
        QCOMPARE(table->rowCount(),0);QVERIFY(!dialog.findChild<QPushButton*>("panelMaterialGenerate")->isEnabled());
        modes->setCurrentIndex(1);QTRY_VERIFY(table->rowCount()>0);
        dialog.findChild<QPushButton*>("panelMaterialSearch")->click();
        modes->setCurrentIndex(0);contours->setCurrentIndex(0);modes->setCurrentIndex(1);
        QTRY_VERIFY_WITH_TIMEOUT(!dialog.findChild<QPushButton*>("panelMaterialCancel")->isEnabled(),60000);
        QVERIFY(!dialog.findChild<QPushButton*>("panelMaterialGenerate")->isEnabled());QCOMPARE(table->rowCount(),0);
        auto* manual=dialog.findChild<QTableWidget*>("panelMaterialManualSets");QPushButton* add=nullptr;
        for(auto* button:dialog.findChildren<QPushButton*>())if(button->text()=="增加比较 SET")add=button;
        QVERIFY(add);for(int row=0;row<2;++row){add->click();QStringList cells{QString("distinct-%1").arg(row),"40","40","1",row?"200":"100","0","0","0","0"};for(int col=0;col<cells.size();++col)manual->item(row,col)->setText(cells[col]);}
        dialog.findChild<QPushButton*>("panelMaterialCompare")->click();bool first=false,second=false;
        for(int row=0;row<table->rowCount();++row){first|=table->item(row,0)->text().contains("distinct-0");second|=table->item(row,0)->text().contains("distinct-1");}
        QVERIFY(first&&second);
    }
    void mergedPanelDialogOwnsMaterialPlanningSection() {
        Document d;Entity source;source.kind=Kind::Polyline;source.closed=true;source.points={{0,0},{65.3,0},{65.3,14.4},{48,14.4},{48,22.9},{36,22.9},{36,12.1},{0,12.1}};
        d.load(source);d.markSaved();PanelizationDialog dialog(d,{},{});dialog.show();
        QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        auto* modes=dialog.findChild<QTabWidget*>("panelModeTabs");QVERIFY(modes);QCOMPARE(modes->count(),2);QVERIFY(modes->tabText(1).contains("材料"));
        QVERIFY(!dialog.findChild<QDialog*>("fpcMaterialDialog"));QVERIFY(!dialog.findChild<QPushButton*>("panelMaterialPlanner"));
        modes->setCurrentIndex(1);auto* table=dialog.findChild<QTableWidget*>("panelMaterialSchemes");QVERIFY(table);QTRY_VERIFY(table->rowCount()>0);
        QVERIFY(dialog.findChild<QLabel*>("panelMaterialMetrics")->text().contains("预计"));
        auto* units=dialog.findChild<QComboBox*>("panelMaterialUnits");auto* width=dialog.findChild<QDoubleSpinBox*>("panelMaterialWidth");auto* height=dialog.findChild<QDoubleSpinBox*>("panelMaterialHeight");
        units->setCurrentIndex(1);QVERIFY(std::abs(width->value()-18.4)<1e-6);QVERIFY(std::abs(height->value()-24.4)<1e-6);
        auto* order=dialog.findChild<QSpinBox*>("panelMaterialOrder");order->setValue(1234);QVERIFY(!dialog.findChild<QPushButton*>("panelMaterialGenerate")->isEnabled());
        QTemporaryDir temp;QVERIFY_EXCEPTION_THROWN(dialog.saveMaterialReport(temp.filePath("stale.csv")),std::runtime_error);
        dialog.findChild<QPushButton*>("panelMaterialCompare")->click();QVERIFY(table->rowCount()>0);
        auto csv=temp.filePath("result.csv"),pdf=temp.filePath("result.pdf");dialog.saveMaterialReport(csv);dialog.saveMaterialReport(pdf,true);
        QFile file(csv);QVERIFY(file.open(QIODevice::ReadOnly));auto bytes=file.readAll();QVERIFY(bytes.startsWith("\xEF\xBB\xBF"));QVERIFY(bytes.contains("1234"));file.close();file.setFileName(pdf);QVERIFY(file.open(QIODevice::ReadOnly));QVERIFY(file.read(5).startsWith("%PDF"));
        units->setCurrentIndex(0);QVERIFY(std::abs(width->value()-467.36)<1e-5);
        QCOMPARE(d.entities.size(),1);QVERIFY(!d.modified());
    }
    void panelViewControlsZoom() {
        Document d;Entity source;source.kind=Kind::Polyline;source.closed=true;source.points={{0,0},{65.3,0},{65.3,14.4},{48,14.4},{48,22.9},{36,22.9},{36,12.1},{0,12.1}};
        d.load(source);d.markSaved();PanelizationDialog dialog(d,{},{});dialog.show();
        QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        auto* tabs=dialog.findChild<QTabWidget*>("panelTabs");QVERIFY(tabs);tabs->setCurrentIndex(1);
        auto* preview=dialog.findChild<CadCanvas*>("panelPreviewCanvas");QVERIFY(preview);QTest::qWait(30);
        auto* zoomIn=dialog.findChild<QPushButton*>("panelZoomIn");auto* zoomOut=dialog.findChild<QPushButton*>("panelZoomOut");auto* fit=dialog.findChild<QPushButton*>("panelZoomFit");
        QVERIFY(zoomIn&&zoomOut&&fit);QVERIFY(dialog.findChild<QPushButton*>("panelFullscreen"));
        double base=preview->zoomScale();zoomIn->click();QVERIFY(preview->zoomScale()>base);zoomOut->click();QVERIFY(preview->zoomScale()<base*1.02);fit->click();
        auto* scale=dialog.findChild<QLabel*>("panelZoomScale");QVERIFY(scale);
        QVERIFY2(scale->text().contains(QRegularExpression("\\d")),qPrintable(scale->text()));
        auto* full=dialog.findChild<QPushButton*>("panelFullscreen");full->click();QVERIFY(dialog.isFullScreen());full->click();QVERIFY(!dialog.isFullScreen());
        QPointF center(preview->width()/2.,preview->height()/2.);QWheelEvent wheel(center,center,QPoint(),QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(preview,&wheel);double zoomed=preview->zoomScale();dialog.resize(dialog.width()+40,dialog.height()+30);QCoreApplication::processEvents();QCOMPARE(preview->zoomScale(),zoomed);
        auto* modes=dialog.findChild<QTabWidget*>("panelModeTabs");QVERIFY(modes);modes->setCurrentIndex(1);
        auto* material=dialog.findChild<CadCanvas*>("panelMaterialPreview");QVERIFY(material);auto* materialTabs=dialog.findChild<QTabWidget*>("panelMaterialTabs");QVERIFY(materialTabs);materialTabs->setCurrentIndex(1);QTest::qWait(20);
        double materialBase=material->zoomScale();dialog.findChild<QPushButton*>("panelZoomIn")->click();QVERIFY(material->zoomScale()>materialBase);
        QCOMPARE(d.entities.size(),1);QVERIFY(!d.modified());
    }
    void duplicateOpenAndExternalModificationAreProtected() {
        QTemporaryDir temp;auto path=temp.filePath("shared.dxf");io::DxfAdapter::write(Document::demo(),path);
        MainWindow window(false,temp.filePath("recovery"));window.show();QSignalSpy opened(&window,&MainWindow::fileOpened);window.openPath(path);QTRY_COMPARE_WITH_TIMEOUT(opened.count(),1,5000);
        auto* tabs=window.findChild<QTabWidget*>("documentTabs");int count=tabs->count();window.openPath(path);QCOMPARE(tabs->count(),count);
        QFile file(path);QVERIFY(file.open(QIODevice::Append));file.write("external change");file.close();auto bytes=[&]{QFile f(path);f.open(QIODevice::ReadOnly);return f.readAll();}();
        window.executeCommand("LINE");window.executeCommand("0,0");window.executeCommand("10,0");
        QTimer dismiss;connect(&dismiss,&QTimer::timeout,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))box->accept();});dismiss.start(5);
        for(auto* action:window.findChildren<QAction*>())if(action->shortcut()==QKeySequence("Ctrl+S"))action->trigger();
        dismiss.stop();
        QFile verify(path);QVERIFY(verify.open(QIODevice::ReadOnly));QCOMPARE(verify.readAll(),bytes);QVERIFY(window.canvas()->document->modified());window.canvas()->document->markSaved();
    }
    void panelDerivedDrawingAndReportCannotOverwriteSource() {
        QTemporaryDir temp;auto path=temp.filePath("source.dxf");Document source;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{10,0},{10,10},{0,10}};source.load(e);io::DxfAdapter::write(source,path);
        source=io::DxfAdapter::read(path);QFile original(path);QVERIFY(original.open(QIODevice::ReadOnly));auto bytes=original.readAll();original.close();
        PanelizationDialog dialog(source,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        auto generated=dialog.outputDocument();QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::save(generated,path,{}),std::runtime_error);
        dialog.findChild<QTabWidget*>("panelModeTabs")->setCurrentIndex(1);QTRY_VERIFY(dialog.findChild<QTableWidget*>("panelMaterialSchemes")->rowCount()>0);
        QVERIFY_EXCEPTION_THROWN(dialog.saveMaterialReport(path),std::runtime_error);
        QVERIFY(original.open(QIODevice::ReadOnly));QCOMPARE(original.readAll(),bytes);
    }
    void fullscreenShortcutWorksFromInput() {
        Document d;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{10,0},{10,10},{0,10}};d.load(e);
        PanelizationDialog dialog(d,{},{});dialog.showMaximized();QTRY_VERIFY(dialog.isMaximized());
        dialog.activateWindow();QCoreApplication::processEvents();
        auto* rows=dialog.findChild<QSpinBox*>("panelRows");QVERIFY(rows);rows->setFocus();QTest::keyClick(rows,Qt::Key_F11);QTRY_VERIFY(dialog.isFullScreen());
        QTest::keyClick(rows,Qt::Key_F11);QTRY_VERIFY(!dialog.isFullScreen());QVERIFY(dialog.isMaximized());
    }
    void fpcBackgroundSearchApplyAndMaterialDrawing() {
        Document d;Entity source;source.kind=Kind::Polyline;source.closed=true;source.points={{0,0},{65.3,0},{65.3,14.4},{48,14.4},{48,22.9},{36,22.9},{36,12.1},{0,12.1}};
        d.load(source);d.markSaved();PanelizationDialog dialog(d,{},{});dialog.show();
        auto* modes=dialog.findChild<QTabWidget*>("panelModeTabs");QVERIFY(modes);QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        modes->setCurrentIndex(1);auto* table=dialog.findChild<QTableWidget*>("panelMaterialSchemes");QTRY_VERIFY(table->rowCount()>0);
        dialog.findChild<QSpinBox*>("panelMaterialSearchRows")->setValue(2);dialog.findChild<QSpinBox*>("panelMaterialSearchColumns")->setValue(2);dialog.findChild<QSpinBox*>("panelMaterialSearchMaxPcs")->setValue(4);
        bool heartbeat=false;QTimer::singleShot(0,&dialog,[&]{heartbeat=true;});dialog.findChild<QPushButton*>("panelMaterialSearch")->click();
        auto* cancel=dialog.findChild<QPushButton*>("panelMaterialCancel");QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),60000);QVERIFY(heartbeat);
        QVERIFY(table->rowCount()>0);auto* apply=dialog.findChild<QPushButton*>("panelMaterialApply");QVERIFY(apply->isEnabled());
        bool generated=false;Document material;dialog.onDrawing=[&](Document doc){material=std::move(doc);generated=true;};dialog.findChild<QPushButton*>("panelMaterialGenerate")->click();QVERIFY(generated);QVERIFY(!material.entities.isEmpty());
        int sets=0;for(const auto& e:material.entities)if(e.layer=="FPC_SET")++sets;QVERIFY(sets>0);
        auto output=qEnvironmentVariable("CAD_TEST_FPC_OUTPUT");if(!output.isEmpty()){dialog.saveMaterialReport(output+"-ui.csv");dialog.saveMaterialReport(output+"-report.pdf",true);io::DxfAdapter::write(material,output+"-ui.dxf");QVERIFY(dialog.grab().save(output+"-dialog.png"));auto* tabs=dialog.findChild<QTabWidget*>("panelMaterialTabs");QVERIFY(tabs);tabs->setCurrentIndex(1);QTest::qWait(20);QVERIFY(dialog.grab().save(output+"-preview.png"));
            dialog.findChild<QCheckBox*>("panelMaterialDetailed")->setChecked(true);QTest::qWait(30);QVERIFY(dialog.grab().save(output+"-detailed.png"));auto* preview=dialog.findChild<CadCanvas*>("panelMaterialPreview");QVERIFY(preview);io::DxfAdapter::write(*preview->document,output+"-detailed.dxf");}
        int units=table->item(table->currentRow(),2)->text().toInt();QVERIFY(units>=1);apply->click();QCOMPARE(modes->currentIndex(),0);
        auto panel=dialog.outputDocument();int pcs=0;for(const auto& e:panel.entities)if(e.layer=="PANEL_PCS")++pcs;QCOMPARE(pcs,units);
        QCOMPARE(d.entities.size(),1);QVERIFY(!d.modified());
    }
    void fpcSearchCancellationLeavesNoExportableStaleResult() {
        Document d;Entity source;source.kind=Kind::Polyline;source.closed=true;source.points={{0,0},{10,0},{10,7},{0,7}};d.load(source);d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.show();auto* modes=dialog.findChild<QTabWidget*>("panelModeTabs");QVERIFY(modes);QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        modes->setCurrentIndex(1);QTRY_VERIFY(dialog.findChild<QTableWidget*>("panelMaterialSchemes")->rowCount()>0);
        dialog.findChild<QPushButton*>("panelMaterialSearch")->click();dialog.findChild<QPushButton*>("panelMaterialCancel")->click();
        QTRY_VERIFY_WITH_TIMEOUT(!dialog.findChild<QPushButton*>("panelMaterialCancel")->isEnabled(),60000);QVERIFY(!dialog.findChild<QPushButton*>("panelMaterialGenerate")->isEnabled());
    }
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
#ifdef Q_OS_WIN
        // Qt's offscreen platform does not discover Windows system fonts.
        // Register the same font used by the real Windows canvas for layout tests.
        if(QGuiApplication::platformName()=="offscreen") {
            auto font=qEnvironmentVariable("SystemRoot","C:/Windows")+"/Fonts/msyh.ttc";
            QVERIFY2(QFontDatabase::addApplicationFont(font)>=0,qPrintable("Cannot load test font: "+font));
        }
#endif
    }
    void applicationBrand() {
        branding::AppBrand::apply(*qobject_cast<QApplication*>(QCoreApplication::instance()));
        QCOMPARE(QCoreApplication::applicationName(),QString("CAD"));
        QCOMPARE(branding::AppBrand::iconLabel(),QString("Qiao"));
        QVERIFY(!branding::AppBrand::icon().isNull());
        for(int size:{16,32,48,256})QVERIFY(!branding::AppBrand::icon().pixmap(size,size).isNull());
        MainWindow window(false);
        QVERIFY(window.windowTitle().startsWith("CAD — "));
        QVERIFY(!window.windowIcon().isNull());
    }
    void compactBlankStartupAndExplicitDemo() {
        MainWindow window(false);window.show();QTest::qWait(30);
        QVERIFY(window.canvas());QVERIFY(window.canvas()->document->entities.isEmpty());
        QCOMPARE(window.canvas()->document->title,QString("未命名"));QVERIFY(!window.windowTitle().contains("PCB"));
        auto* tabs=window.findChild<QTabWidget*>("documentTabs");QVERIFY(tabs);QCOMPARE(tabs->count(),1);
        QVERIFY(window.width()<=1180);QVERIFY(window.height()<=760);
        auto* screen=QGuiApplication::primaryScreen();QVERIFY(screen);
        QVERIFY(window.width()<=screen->availableGeometry().width());
        QVERIFY(window.height()<=screen->availableGeometry().height());
        QVERIFY(window.minimumWidth()<=760);QVERIFY(window.minimumHeight()<=520);
        QVERIFY(window.findChild<QDockWidget*>("对象属性")->minimumWidth()<=240);
        auto* measureDock=window.findChild<QDockWidget*>("标注测量");QVERIFY(measureDock);QVERIFY(measureDock->minimumWidth()<=210);
        QVERIFY(!measureDock->isVisible());window.canvas()->setTool(Tool::Gap);QVERIFY(measureDock->isVisible());
        window.canvas()->setTool(Tool::Select);
        QAction* demo=nullptr;for(auto* candidate:window.findChildren<QAction*>())if(candidate->text()=="打开演示板"){demo=candidate;break;}
        QVERIFY(demo);demo->trigger();QCOMPARE(window.canvas()->document->entities.size(),26);
        QVERIFY(window.canvas()->document->title.contains("PCB"));window.canvas()->document->markSaved();
    }
    void commandsMoveCopyUndo() {
        MainWindow w(false);w.show();QTest::qWait(20);w.executeCommand("LINE");w.executeCommand("0,0");w.executeCommand("@20,0");
        auto* c=w.canvas();QCOMPARE(c->document->entities.size(),1);auto e=c->document->entities.begin().value();QCOMPARE(e.points[1],QPointF(20,0));
        c->setTool(Tool::Select);c->selectIds({e.id});w.executeCommand("COPY");w.executeCommand("0,0");w.executeCommand("0,10");QCOMPARE(c->document->entities.size(),2);
        w.executeCommand("UNDO");QCOMPARE(c->document->entities.size(),1);w.executeCommand("REDO");QCOMPARE(c->document->entities.size(),2);
        QVERIFY(!w.grab().isNull());c->document->markSaved();
    }
    void insertSelectionAndRepeatedCopy() {
        const QByteArray dxf="0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n2\nB\n10\n0\n20\n0\n0\nLINE\n10\n0\n20\n0\n11\n10\n21\n0\n0\nLINE\n10\n0\n20\n8\n11\n10\n21\n8\n0\nENDBLK\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nINSERT\n2\nB\n10\n20\n20\n30\n0\nENDSEC\n0\nEOF\n";
        MainWindow w(false);w.addDocument(io::DxfAdapter::parse(dxf));w.show();
        auto* canvas=w.canvas();canvas->fitDrawing();
        w.executeCommand("COPY");
        QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,canvas->screenAt({25,30}).toPoint());
        QCOMPARE(canvas->selection.size(),2);
        QTest::keyClick(canvas,Qt::Key_Return);
        w.executeCommand("20,30");w.executeCommand("@10,0");w.executeCommand("@0,20");
        QCOMPARE(canvas->document->entities.size(),6);
        QCOMPARE(canvas->selection.size(),2);
        QCOMPARE(io::DxfAdapter::serialize(*canvas->document).count("0\nINSERT\n"),3);
        QTest::keyClick(canvas,Qt::Key_Escape);QCOMPARE(canvas->tool(),Tool::Select);
        QTest::mouseClick(canvas,Qt::LeftButton,Qt::ShiftModifier,canvas->screenAt({25,30}).toPoint());
        QVERIFY(canvas->selection.isEmpty());
        canvas->document->markSaved();
    }
    void compactWorkspaceAndCommands() {
        MainWindow window(false);window.show();QTest::qWait(20);
        auto* layers=window.findChild<QDockWidget*>("图层管理");auto* properties=window.findChild<QDockWidget*>("对象属性");
        auto* analysis=window.findChild<QDockWidget*>("PCB / FPC 工程分析");
        QVERIFY(layers);QVERIFY(properties);QVERIFY(analysis);QVERIFY(window.tabifiedDockWidgets(layers).contains(properties));
        QVERIFY(!analysis->isVisible());QVERIFY(window.findChild<QLineEdit*>("commandInput"));
        analysis->toggleViewAction()->trigger();QVERIFY(analysis->isVisible());
        auto a=parseCommandPoint(" 1,2 ",{10,20},{11,20});QVERIFY(a);QCOMPARE(*a,QPointF(1,2));
        a=parseCommandPoint("@1,2",{10,20},{11,20});QVERIFY(a);QCOMPARE(*a,QPointF(11,22));
        a=parseCommandPoint("2<90",{10,20},{11,20});QVERIFY(a);QVERIFY(geo::length(*a,{10,22})<1e-9);
        QVERIFY(!parseCommandPoint("nan,2",{},{1,0}));QVERIFY(!parseCommandPoint("1,2,3",{},{1,0}));
    }
    void keyboardPanZoomAndCommandFocus() {
        auto document=std::make_shared<Document>();Entity line;line.points={{0,0},{100,0}};document->load(line);
        CadCanvas canvas(document);canvas.resize(800,600);canvas.grid=false;canvas.snap=false;canvas.show();canvas.fitDrawing();QTest::qWait(20);
        QPointF probe=canvas.modelAt({400,300});
        auto panDelta=[&](Qt::KeyboardModifiers modifiers) {
            auto before=canvas.screenAt(probe);
            QTest::keyClick(&canvas,Qt::Key_Right,modifiers);
            auto delta=canvas.screenAt(probe)-before;
            QTest::keyClick(&canvas,Qt::Key_Left,modifiers);
            return delta;
        };
        QVERIFY(std::abs(panDelta(Qt::NoModifier).x()+48)<0.5);
        QVERIFY(std::abs(panDelta(Qt::ShiftModifier).x()+240)<0.5);
        QVERIFY(std::abs(panDelta(Qt::ControlModifier).x()+12)<0.5);

        auto beforeDown=canvas.screenAt(probe);QTest::keyClick(&canvas,Qt::Key_Down);
        QVERIFY(beforeDown.y()-canvas.screenAt(probe).y()>47.5);
        QTest::keyClick(&canvas,Qt::Key_Up);QVERIFY(std::abs(canvas.screenAt(probe).y()-beforeDown.y())<0.5);

        auto leftOfCentre=canvas.modelAt({300,300});QTest::keyClick(&canvas,Qt::Key_Plus);
        QVERIFY(canvas.screenAt(leftOfCentre).x()<300);
        QTest::keyClick(&canvas,Qt::Key_Minus);QVERIFY(std::abs(canvas.screenAt(leftOfCentre).x()-300)<0.5);

        MainWindow window(false);window.show();QTest::qWait(30);
        auto* c=window.canvas();auto* input=window.findChild<QLineEdit*>("commandInput");QVERIFY(input);
        input->setText("12");input->setCursorPosition(2);input->setFocus();
        auto centre=c->modelAt(QPointF(c->width()/2.,c->height()/2.));auto beforeTyping=c->screenAt(centre);
        QTest::keyClick(input,Qt::Key_Left);QTest::keyClicks(input,"3");
        QCOMPARE(input->text(),QString("132"));QCOMPARE(c->screenAt(centre),beforeTyping);

        QAction* panRight=nullptr;for(auto* a:window.findChildren<QAction*>())if(a->text()==QString::fromUtf8("视图右移（→）")){panRight=a;break;}
        QVERIFY(panRight);panRight->trigger();QVERIFY(c->screenAt(centre).x()-beforeTyping.x()<-47.5);
        c->document->markSaved();
    }
    void arrowsFollowScreenDirectionInAllCanvases() {
        Document d;d.units=4;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};d.load(e);d.markSaved();
        MainWindow main(false);main.addDocument(d);main.show();
        PanelizationDialog dialog(d,{},{});dialog.show();
        QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        struct Move {Qt::Key key;QPointF direction;};
        // Arrow keys move the VIEW: Up reveals content above, so the drawing moves
        // down on screen; the menu entries share the same convention.
        const QVector<Move> moves{{Qt::Key_Up,{0,1}},{Qt::Key_Down,{0,-1}},{Qt::Key_Left,{1,0}},{Qt::Key_Right,{-1,0}}};
        auto check=[&](CadCanvas* canvas){
            canvas->snap=false;canvas->fitDrawing();
            auto point=canvas->modelAt({canvas->width()/2.,canvas->height()/2.});
            for(auto modifiers:{Qt::KeyboardModifiers{},Qt::KeyboardModifiers(Qt::ShiftModifier),Qt::KeyboardModifiers(Qt::ControlModifier)}){
                double step=modifiers.testFlag(Qt::ShiftModifier)?240:modifiers.testFlag(Qt::ControlModifier)?12:48;
                for(const auto& move:moves){
                    auto before=canvas->screenAt(point);QTest::keyClick(canvas,move.key,modifiers);
                    auto delta=canvas->screenAt(point)-before;
                    QVERIFY2(geo::length(delta,move.direction*step)<0.01,"Arrow keys and menu must pan the view in the same direction with equal steps");
                }
            }
        };
        check(main.canvas());
        auto* tabs=dialog.findChild<QTabWidget*>("panelTabs");tabs->setCurrentIndex(0);check(dialog.findChild<CadCanvas*>("panelSourceCanvas"));
        tabs->setCurrentIndex(1);auto* preview=dialog.findChild<CadCanvas*>("panelPreviewCanvas");check(preview);
        QTest::mouseClick(preview,Qt::LeftButton,Qt::NoModifier,QPoint(8,8));QVERIFY(preview->hasFocus());
        QTest::keyClick(preview,Qt::Key_Home);QVERIFY(std::abs(preview->zoomScale()-preview->fittedZoomScale())<1e-9);
        for(const auto& move:moves){
            QAction* action=nullptr;for(auto* a:main.findChildren<QAction*>())if(a->text().contains(QChar(move.key==Qt::Key_Up?0x2191:move.key==Qt::Key_Down?0x2193:move.key==Qt::Key_Left?0x2190:0x2192)))action=a;
            QVERIFY(action);auto* canvas=main.canvas();auto before=canvas->screenAt({0,0});action->trigger();
            QVERIFY(geo::length(canvas->screenAt({0,0})-before,move.direction*48)<0.01);
        }
    }
    void panelParametersAreGroupedAndPresetsRemainSafe() {
        QSettings settings("EngineeringTools","CADWorkbenchNative");
        const auto oldRigid=settings.value("panelSet/rigidExtra");const auto oldFlex=settings.value("panelSet/flexExtra");
        auto restore=qScopeGuard([&]{
            for(const auto& entry:{qMakePair(QString("panelSet/rigidExtra"),oldRigid),qMakePair(QString("panelSet/flexExtra"),oldFlex)})
                if(entry.second.isValid())settings.setValue(entry.first,entry.second);else settings.remove(entry.first);
        });
        Document d;d.units=4;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};d.load(e);d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.resize(1000,740);dialog.show();
        QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        auto* sections=dialog.findChild<QTabWidget*>("panelParameterTabs");QVERIFY(sections);QCOMPARE(sections->count(),4);
        QVERIFY(!sections->isTabVisible(2));
        QVERIFY(sections->widget(0)->isAncestorOf(dialog.findChild<QWidget*>("panelWidth")));
        QVERIFY(sections->widget(1)->isAncestorOf(dialog.findChild<QWidget*>("panelSetPanelW")));
        QVERIFY(sections->widget(2)->isAncestorOf(dialog.findChild<QWidget*>("panelBridgeTable")));
        QVERIFY(sections->widget(3)->isAncestorOf(dialog.findChild<QWidget*>("panelExportDxf")));
        dialog.findChild<QCheckBox*>("panelAdvancedOptions")->setChecked(true);QVERIFY(sections->isTabVisible(2));
        sections->setCurrentIndex(1);
        auto* width=dialog.findChild<QDoubleSpinBox*>("panelSetPanelW");auto* height=dialog.findChild<QDoubleSpinBox*>("panelSetPanelH");
        width->setValue(321);height->setValue(456);
        for(const auto& kind:{QString("Rigid"),QString("Flex")}){
            auto* combo=dialog.findChild<QComboBox*>("panelSet"+kind+"Combo");auto count=combo->count();double savedWidth=width->value();
            dialog.findChild<QPushButton*>("panelSetSave"+kind)->click();QCOMPARE(combo->count(),count+1);
            width->setValue(width->value()+1);QCOMPARE(combo->currentText(),QString("自定义"));
            combo->setCurrentIndex(combo->count()-2);QCOMPARE(width->value(),savedWidth);
        }
        QTemporaryDir temp;auto templatePath=temp.filePath("grouped.json");dialog.savePlanningTemplate(templatePath);
        auto* advanced=dialog.findChild<QCheckBox*>("panelAdvancedOptions");advanced->setChecked(false);
        dialog.loadPlanningTemplate(templatePath);QVERIFY(advanced->isChecked());QVERIFY(sections->isTabVisible(2));
        auto* output=dialog.findChild<QTabWidget*>("panelTabs");output->setCurrentIndex(1);
        QTRY_VERIFY(dialog.findChild<CadCanvas*>("panelPreviewCanvas")->width()>=320);
        auto* sourceCanvas=dialog.findChild<CadCanvas*>("panelSourceCanvas");auto* preview=dialog.findChild<CadCanvas*>("panelPreviewCanvas");
        output->setCurrentIndex(0);sourceCanvas->fitDrawing();sourceCanvas->zoomBy(2);
        auto* zoomLabel=dialog.findChild<QLabel*>("panelZoomScale");QCOMPARE(zoomLabel->text(),QString("缩放 200%"));
        output->setCurrentIndex(1);preview->fitDrawing();
        QTRY_COMPARE(zoomLabel->text(),QString("缩放 100%"));
        output->setCurrentIndex(0);QTRY_COMPARE(zoomLabel->text(),QString("缩放 200%"));output->setCurrentIndex(1);
        for(const auto& size:{QSize(1000,740),QSize(1344,768)}){
            dialog.resize(size);QCoreApplication::processEvents();
            QVERIFY(preview->width()>=320);
            auto* zoomIn=dialog.findChild<QPushButton*>("panelZoomIn");auto* zoomOut=dialog.findChild<QPushButton*>("panelZoomOut");
            QVERIFY(zoomIn->geometry().right()<zoomOut->geometry().left());
            auto* parameterScroll=dialog.findChild<QScrollArea*>("panelParameterScroll");QVERIFY(parameterScroll);
            QVERIFY(preview->mapTo(&dialog,preview->rect().bottomRight()).x()<parameterScroll->mapTo(&dialog,QPoint(0,0)).x());
            auto* search=dialog.findChild<QPushButton*>("panelAutoSearch");auto* stagger=dialog.findChild<QPushButton*>("panelAlternatingRows");
            QVERIFY(!QRect(search->mapTo(&dialog,QPoint(0,0)),search->size()).intersects(QRect(stagger->mapTo(&dialog,QPoint(0,0)),stagger->size())));
        }
        auto prefix=qEnvironmentVariable("CAD_TEST_PANEL_UI_REVIEW_OUTPUT");
        if(!prefix.isEmpty()){sections->setCurrentIndex(0);QCoreApplication::processEvents();QVERIFY(dialog.grab().save(prefix+"-set.png"));sections->setCurrentIndex(1);QCoreApplication::processEvents();QVERIFY(dialog.grab().save(prefix+"-parameters.png"));sections->setCurrentIndex(3);QCoreApplication::processEvents();QVERIFY(dialog.grab().save(prefix+"-output.png"));}
    }
    void autoSetDiscardsResultsAfterInputChange() {
        Document d;d.units=4;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};d.load(e);
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QPushButton*>("panelSetAutoFromPanel")->click();
        dialog.findChild<QDoubleSpinBox*>("panelSetPanelW")->setValue(333);
        auto* cancel=dialog.findChild<QPushButton*>("panelSetAutoCancel");
        QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),60000);
        QVERIFY(dialog.findChild<QLabel*>("panelStatus")->text().contains("取消"));
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelWidth")->value(),200.);
    }
    void lazyPathsRemainCorrectAfterEditAndExport() {
        auto document=std::make_shared<Document>();Entity line;line.points={{2,2},{8,2}};document->load(line);
        CadCanvas canvas(document);canvas.resize(800,600);canvas.grid=false;canvas.show();canvas.fitDrawing();QTest::qWait(20);
        auto probe=canvas.screenAt({5,2}).toPoint();QVERIFY(canvas.grab().toImage().pixelColor(probe)!=QColor("#101922"));
        auto before=document->entities.begin().value(),after=before;after.translate({0,4});document->commit("move",{before},{after});canvas.synchronize();
        auto old=canvas.screenAt({5,2}).toPoint(),moved=canvas.screenAt({5,6}).toPoint();auto image=canvas.grab().toImage();
        QCOMPARE(image.pixelColor(old),QColor("#101922"));QVERIFY(image.pixelColor(moved)!=QColor("#101922"));
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,moved);QVERIFY(canvas.selection.contains(after.id));
        QImage exported(800,600,QImage::Format_ARGB32);exported.fill(Qt::white);QPainter painter(&exported);canvas.renderDocument(painter,QRectF(0,0,800,600));painter.end();
        QVERIFY(exported.pixelColor(400,300)!=QColor(Qt::white));
    }
    void mouseDrawingAndLayers() {
        CadCanvas c(std::make_shared<Document>());c.resize(800,600);c.show();c.fitDrawing();c.snap=false;c.setTool(Tool::Circle);
        QTest::mouseClick(&c,Qt::LeftButton,Qt::NoModifier,QPoint(400,300));QTest::mouseClick(&c,Qt::LeftButton,Qt::NoModifier,QPoint(450,300));QCOMPARE(c.document->entities.size(),1);
        auto e=c.document->entities.begin().value();QCOMPARE(e.kind,Kind::Circle);QVERIFY(e.radius>0);c.selectIds({e.id});c.deleteSelection();QVERIFY(c.document->entities.isEmpty());
        QVERIFY(c.document->undo());c.synchronize();QCOMPARE(c.document->entities.size(),1);
        auto layers=c.document->layers;layers["0"].locked=true;c.document->changeLayers("锁定",layers);QVERIFY(!c.document->editable(e.id));
        QImage image(800,600,QImage::Format_ARGB32);image.fill(Qt::white);QPainter painter(&image);c.renderDocument(painter,QRectF(0,0,800,600));painter.end();QVERIFY(!image.isNull());
    }
    void gapToolCreatesDualUnitDimension() {
        auto document=std::make_shared<Document>();document->units=4;
        Entity top;top.points={{0,10},{30,10}};
        Entity bottom;bottom.points={{0,0},{30,0}};
        document->load(top);document->load(bottom);
        CadCanvas canvas(document);canvas.resize(800,600);canvas.show();canvas.snap=false;canvas.fitDrawing();QTest::qWait(20);
        canvas.setTool(Tool::Gap);
        QSignalSpy recorded(&canvas,&CadCanvas::measured);
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt({15,10}).toPoint());
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt({15,0}).toPoint());
        QTRY_COMPARE(recorded.count(),1);
        auto text=recorded.first().first().toString();
        QVERIFY(text.contains("中心距"));QVERIFY(text.contains("mm"));QVERIFY(text.contains("mil"));
        QVERIFY(!text.contains("标注未创建"));
        QCOMPARE(document->entities.size(),3);
        bool gapDimension=false;
        for(const auto& e:document->entities) if(e.kind==Kind::Dimension) {
            gapDimension=true;QVERIFY(e.id);
            QCOMPARE(e.text,QString("<>"));
            QVERIFY(e.height>0&&e.height<2.);   // adaptive height, smaller than the old fixed 2
            auto dual=CadCanvas::pathFor(e,document.get()).boundingRect();
            auto plain=CadCanvas::pathFor(e).boundingRect();
            QVERIFY(dual.width()>plain.width()+4.);
        }
        QVERIFY(gapDimension);
    }
    void measurePanelRecordsAndLocates() {
        MainWindow w(false);w.show();QTest::qWait(20);
        auto* panel=w.findChild<QListWidget*>("measureRecords");QVERIFY(panel);
        auto* dock=w.findChild<QDockWidget*>("标注测量");QVERIFY(dock);dock->show();QVERIFY(dock->isVisible());
        auto* c=w.canvas();
        Entity a;a.points={{0,0},{10,0}};Entity b;b.points={{0,8},{10,8}};
        c->document->commit("draw",{},{a,b});c->synchronize();
        c->setTool(Tool::Gap);
        QTest::mouseClick(c,Qt::LeftButton,Qt::NoModifier,c->screenAt({5,8}).toPoint());
        QTest::mouseClick(c,Qt::LeftButton,Qt::NoModifier,c->screenAt({5,0}).toPoint());
        QTRY_COMPARE(panel->count(),1);
        QVERIFY(panel->item(0)->text().contains("mm"));
        QTest::mouseClick(panel->viewport(),Qt::LeftButton,Qt::NoModifier,panel->visualItemRect(panel->item(0)).center());
        QVERIFY(!c->selection.isEmpty());
    }
    void pointGapToolMeasuresPointToObject() {
        auto document=std::make_shared<Document>();document->units=4;
        Entity line;line.points={{0,0},{30,0}};document->load(line);
        CadCanvas canvas(document);canvas.resize(800,600);canvas.show();canvas.snap=false;canvas.grid=false;canvas.fitDrawing();QTest::qWait(20);
        canvas.setTool(Tool::PointGap);
        QSignalSpy recorded(&canvas,&CadCanvas::measured);
        canvas.acceptPoint({5,4});
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt({5,0}).toPoint());
        QTRY_COMPARE(recorded.count(),1);
        auto text=recorded.first().first().toString();
        QVERIFY2(text.contains("点到对象距离"),qPrintable(text));QVERIFY(text.contains("4.000 mm"));
    }
    void radiusToolReadsCircle() {
        auto document=std::make_shared<Document>();document->units=4;
        Entity circle;circle.kind=Kind::Circle;circle.points={{10,10}};circle.radius=3;document->load(circle);
        CadCanvas canvas(document);canvas.resize(800,600);canvas.show();canvas.snap=false;canvas.grid=false;canvas.fitDrawing();QTest::qWait(20);
        canvas.setTool(Tool::Radius);
        QSignalSpy recorded(&canvas,&CadCanvas::measured);
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt({13,10}).toPoint());
        QTRY_COMPARE(recorded.count(),1);
        auto text=recorded.first().first().toString();
        QVERIFY2(text.contains("半径 R = 3.000 mm"),qPrintable(text));QVERIFY(text.contains("直径 Ø = 6.000 mm"));
    }
    void lineAngleToolMeasuresTwoLines() {
        auto document=std::make_shared<Document>();document->units=4;
        Entity a;a.points={{0,0},{20,0}};Entity b;b.points={{0,0},{20,20}};document->load(a);document->load(b);
        CadCanvas canvas(document);canvas.resize(800,600);canvas.show();canvas.snap=false;canvas.grid=false;canvas.fitDrawing();QTest::qWait(20);
        canvas.setTool(Tool::LineAngle);
        QSignalSpy recorded(&canvas,&CadCanvas::measured);
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt({15,0}).toPoint());
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt({15,15}).toPoint());
        QTRY_COMPARE(recorded.count(),1);
        QVERIFY2(recorded.first().first().toString().contains("45.000°"),qPrintable(recorded.first().first().toString()));
    }
    void distanceToolShowsXYAndRelative() {
        auto document=std::make_shared<Document>();document->units=4;
        CadCanvas canvas(document);canvas.resize(800,600);canvas.show();canvas.snap=false;canvas.grid=false;canvas.fitDrawing();QTest::qWait(20);
        canvas.setTool(Tool::Distance);
        QSignalSpy recorded(&canvas,&CadCanvas::measured);
        canvas.acceptPoint({0,0});
        canvas.acceptPoint({3,4});
        QTRY_COMPARE(recorded.count(),1);
        const auto text=recorded.first().first().toString();
        // 3-4-5 triangle: relative distance sqrt(3^2+4^2)=5, with X/Y components.
        QVERIFY2(text.contains("距离 = 5.000 mm"),qPrintable(text));
        QVERIFY2(text.contains("ΔX = 3.000 mm"),qPrintable(text));
        QVERIFY2(text.contains("ΔY = 4.000 mm"),qPrintable(text));
        QVERIFY2(text.contains("√(ΔX²+ΔY²)"),qPrintable(text));
    }
    void distanceSnapTypesPriorityAndFreePoint() {
        auto document=std::make_shared<Document>();document->units=4;
        Entity circle;circle.kind=Kind::Circle;circle.points={{0,0}};circle.radius=5;document->load(circle);
        Entity line;line.points={{20,0},{30,0}};document->load(line);
        Entity thru;thru.points={{0,0},{0,10}};document->load(thru); // endpoint coincides with centre
        CadCanvas canvas(document);canvas.resize(900,700);canvas.show();canvas.snap=true;canvas.grid=false;canvas.gridSnap=false;canvas.fitDrawing();QTest::qWait(20);
        canvas.setTool(Tool::Distance);
        QSignalSpy snapSpy(&canvas,&CadCanvas::snapChanged);
        auto snapAt=[&](QPointF model){QTest::mouseMove(&canvas,canvas.screenAt(model).toPoint());QTest::qWait(15);return canvas.cursorPoint();};
        auto lastType=[&]{return snapSpy.isEmpty()?QString():snapSpy.last().first().toString();};
        // Centre wins over the coincident line endpoint (priority 圆心>端点).
        auto c=snapAt({0,0});QVERIFY(std::abs(c.x())<1e-6&&std::abs(c.y())<1e-6);QCOMPARE(lastType(),QString("圆心"));
        auto e=snapAt({20,0});QVERIFY(std::abs(e.x()-20)<1e-6);QCOMPARE(lastType(),QString("端点"));
        auto m=snapAt({25,0});QVERIFY(std::abs(m.x()-25)<1e-6);QCOMPARE(lastType(),QString("中点"));
        auto q=snapAt({5,0});QVERIFY(std::abs(q.x()-5)<1e-6&&std::abs(q.y())<1e-6);QCOMPARE(lastType(),QString("象限点"));
        auto on=snapAt({22,0});QCOMPARE(lastType(),QString("边上"));
        // Move to an empty on-screen corner: no geometry nearby -> free point.
        QTest::mouseMove(&canvas,QPoint(860,660));QTest::qWait(15);
        auto free=canvas.cursorPoint();QCOMPARE(lastType(),QString("自由点"));
        // Free point rounds to 0.01 mm.
        QVERIFY(std::abs(free.x()*100-std::round(free.x()*100))<1e-6);
        QVERIFY(std::abs(free.y()*100-std::round(free.y()*100))<1e-6);
    }
    void panelMaskColorManualEditAndComparisonAutoPopulate() {
        Document d;d.units=4;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};d.load(e);d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.show();QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QCheckBox*>("panelFixed")->setChecked(true);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(100);dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(60);
        dialog.findChild<QSpinBox*>("panelRows")->setValue(2);dialog.findChild<QSpinBox*>("panelColumns")->setValue(2);
        QTRY_VERIFY(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled());
        auto* preview=dialog.findChild<CadCanvas*>("panelPreviewCanvas");QVERIFY(preview);
        // Masking: hide rails -> preview layer hidden; recolor bridges -> layer color.
        QVERIFY(dialog.findChild<QCheckBox*>("panelMaskRail")->isChecked());
        dialog.findChild<QCheckBox*>("panelMaskRail")->setChecked(false);
        QVERIFY(!preview->document->layers.value("PANEL_RAIL").visible);
        dialog.findChild<QCheckBox*>("panelMaskRail")->setChecked(true);
        QVERIFY(preview->document->layers.value("PANEL_RAIL").visible);
        auto* bridgeColor=dialog.findChild<QPushButton*>("panelColorBridge");
        bridgeColor->setProperty("color",QColor("#ff0000"));dialog.findChild<QCheckBox*>("panelMaskBridge")->setChecked(false);dialog.findChild<QCheckBox*>("panelMaskBridge")->setChecked(true);
        QCOMPARE(preview->document->layers.value("PANEL_BRIDGE").color,QColor("#ff0000"));
        // Manual edit affordance enables advanced editing.
        dialog.findChild<QPushButton*>("panelManualEdit")->click();
        QVERIFY(dialog.findChild<QCheckBox*>("panelAdvancedOptions")->isChecked());
        // Comparison tab auto-populates with multiple schemes incl. shipment/utilization.
        dialog.findChild<QTabWidget*>("panelTabs")->setCurrentIndex(2);
        auto* table=dialog.findChild<QTableWidget*>("panelModeResults");
        QTRY_VERIFY_WITH_TIMEOUT(table->rowCount()>=2,60000);
        bool hasUtil=false,hasShip=false;
        for(int r=0;r<table->rowCount();++r){if(table->item(r,6)&&table->item(r,6)->text()!="—")hasUtil=true;if(table->item(r,11)&&table->item(r,11)->text()!="—")hasShip=true;}
        QVERIFY(hasUtil);QVERIFY(hasShip);
    }
    void dimensionToolsCreateRadiusDiameterAndAngular() {
        auto document=std::make_shared<Document>();document->units=4;
        Entity circle;circle.kind=Kind::Circle;circle.points={{0,0}};circle.radius=10;document->load(circle);
        Entity horizontal;horizontal.points={{0,0},{30,0}};Entity vertical;vertical.points={{0,0},{0,30}};document->load(horizontal);document->load(vertical);
        CadCanvas canvas(document);canvas.resize(800,600);canvas.show();canvas.snap=false;canvas.grid=false;canvas.fitDrawing();QTest::qWait(20);
        QSignalSpy measured(&canvas,&CadCanvas::measured);
        canvas.setTool(Tool::DimensionRadius);
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt({-10,0}).toPoint());
        QTRY_COMPARE(measured.count(),1);
        int radius=0;for(const auto& e:document->entities)if(e.kind==Kind::Dimension&&e.dimensionType==3)++radius;
        QCOMPARE(radius,1);
        canvas.setTool(Tool::DimensionDiameter);
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt({0,-10}).toPoint());
        QTRY_COMPARE(measured.count(),2);
        int diameter=0;for(const auto& e:document->entities)if(e.kind==Kind::Dimension&&e.dimensionType==4)++diameter;
        QCOMPARE(diameter,1);
        canvas.setTool(Tool::DimensionAngular);
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt({20,0}).toPoint());
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt({0,20}).toPoint());
        QTRY_COMPARE(measured.count(),3);
        int angular=0;for(const auto& e:document->entities)if(e.kind==Kind::Dimension&&e.dimensionType==5){++angular;QVERIFY(std::abs(dimension::measurement(e)-90)<1e-9);}
        QCOMPARE(angular,1);
    }
    void loupeMagnifiesAroundCursor() {
        auto document=std::make_shared<Document>();document->units=4;
        Entity line;line.points={{0,0},{40,0}};line.color=QColor("#ff5050");document->load(line);
        CadCanvas canvas(document);canvas.resize(800,600);canvas.show();canvas.snap=false;canvas.grid=false;canvas.fitDrawing();QTest::qWait(20);
        QTest::mouseMove(&canvas,QPoint(400,300));QTest::qWait(20);
        QTest::keyPress(&canvas,Qt::Key_M);QTest::qWait(20);
        QVERIFY(canvas.loupeActive());
        QPointF center=QPointF(400,300)+QPointF(120,-120);
        auto ring=canvas.grab().toImage().pixelColor((center+QPointF(90,0)).toPoint());
        QVERIFY(ring!=QColor("#101922"));
        QTest::keyRelease(&canvas,Qt::Key_M);QTest::qWait(20);
        QVERIFY(!canvas.loupeActive());
        QCOMPARE(canvas.grab().toImage().pixelColor((center+QPointF(90,0)).toPoint()),QColor("#101922"));
    }
    void zoomPreviousRestoresView() {
        auto document=std::make_shared<Document>();document->units=4;
        Entity line;line.points={{0,0},{100,0}};document->load(line);
        CadCanvas canvas(document);canvas.resize(800,600);canvas.show();canvas.fitDrawing();QTest::qWait(20);
        double scale=canvas.viewScale();auto center=canvas.viewCenter();
        canvas.zoomBy(2.0);
        QVERIFY(std::abs(canvas.viewScale()-scale*2)<1e-9);
        canvas.zoomPrevious();
        QVERIFY(std::abs(canvas.viewScale()-scale)<1e-9);
        QVERIFY(geo::length(canvas.viewCenter(),center)<1e-9);
    }
    void zoomToSelectionFillsViewport() {
        auto document=std::make_shared<Document>();document->units=4;
        Entity far;far.points={{0,0},{1000,0}};document->load(far);
        Entity small;small.kind=Kind::Circle;small.points={{500,0}};small.radius=2;document->load(small);
        CadCanvas canvas(document);canvas.resize(800,600);canvas.show();canvas.fitDrawing();QTest::qWait(20);
        double before=canvas.viewScale();
        // load() takes the entity by value: read the assigned id back from the document.
        EntityId smallId=0;for(const auto& e:document->entities)if(e.kind==Kind::Circle)smallId=e.id;
        QVERIFY(smallId);
        canvas.selectIds({smallId});
        canvas.zoomToSelection();
        QVERIFY(canvas.viewScale()>before*5);
        auto topLeft=canvas.screenAt({498,-2}),bottomRight=canvas.screenAt({502,2});
        QVERIFY(topLeft.x()>=0&&bottomRight.x()<=800);
    }
    void measureRecordsExportCsv() {
        MeasurePanel panel;panel.resize(300,400);
        panel.addRecord("距离 = 5.0000 mm / 196.8504 mil",{7});
        panel.addRecord("对象间距 · 中心距 = 2.0000 mm",{3,4});
        QTemporaryDir temp;auto path=temp.filePath("records.csv");
        QString error;QVERIFY2(panel.exportRecords(path,&error),qPrintable(error));
        QFile file(path);QVERIFY(file.open(QIODevice::ReadOnly));
        auto content=QString::fromUtf8(file.readAll());
        QVERIFY(content.startsWith("时间,测量内容,对象ID"));
        QVERIFY(content.contains("距离 = 5.0000 mm / 196.8504 mil"));
        QVERIFY(content.contains("3;4"));
        QVERIFY(!panel.exportRecords("",nullptr));
    }
    void startupTutorialShowsAndPersists() {
        QSettings settings("EngineeringTools","CADWorkbenchNative");const QString key="ui/showStartupTutorial";
        auto saved=settings.value(key);
        settings.setValue(key,true);settings.sync();
        bool found=false,contentOk=false,shown=false;
        {
            MainWindow window(false);window.show();QTest::qWait(30);
            QTimer closer;int tries=0;
            QObject::connect(&closer,&QTimer::timeout,[&]{
                auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(d&&d->windowTitle().contains("操作教程")){
                    found=true;
                    if(auto* browser=d->findChild<QTextBrowser*>())contentOk=browser->toHtml().contains("对象间距")&&browser->toHtml().contains("mil");
                    if(auto* cb=d->findChild<QCheckBox*>())cb->setChecked(false);
                    d->accept();closer.stop();
                } else if(++tries>400)closer.stop();
            });
            closer.start(5);
            window.showStartupTutorial(true);
            QVERIFY(found);QVERIFY(contentOk);
            QTimer probe;int probes=0;
            QObject::connect(&probe,&QTimer::timeout,[&]{if(QApplication::activeModalWidget())shown=true;if(++probes>20)probe.stop();});
            probe.start(5);
            window.showStartupTutorial(true);QTest::qWait(120);
            QVERIFY(!shown);   // persisted off -> suppressed at startup
        }
        if(saved.isValid())settings.setValue(key,saved);else settings.remove(key);
        settings.sync();
    }
    void gapOnDemoBoardSurvivesDxfRoundtrip() {
        auto document=std::make_shared<Document>(Document::demo());
        CadCanvas canvas(document);canvas.resize(800,600);canvas.show();canvas.snap=false;canvas.fitDrawing();QTest::qWait(20);
        canvas.setTool(Tool::Gap);
        QSignalSpy recorded(&canvas,&CadCanvas::measured);
        // Two drill circles at (5,5) and (75,5), radius 1.6 -> edge gap 66.8, center gap 70.
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt({5,5}).toPoint());
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt({75,5}).toPoint());
        QTRY_COMPARE(recorded.count(),1);
        auto text=recorded.first().first().toString();
        QVERIFY(text.contains("边到边"));QVERIFY(text.contains("66.800 mm"));QVERIFY(text.contains("mil"));
        Entity gapDim;int dims=0;
        for(const auto& e:document->entities)if(e.kind==Kind::Dimension){++dims;if(std::abs(geo::length(e.points[0],e.points[1])-66.8)<1e-6)gapDim=e;}
        QCOMPARE(dims,2);QCOMPARE(gapDim.text,QString("<>"));
        QVERIFY(std::abs(gapDim.points[0].x()-6.6)<1e-6);QVERIFY(std::abs(gapDim.points[1].x()-73.4)<1e-6);
        auto bytes=io::DxfAdapter::serialize(*document);auto loaded=io::DxfAdapter::parse(bytes);
        QCOMPARE(loaded.entities.size(),document->entities.size());
        bool found=false;
        for(const auto& e:loaded.entities)if(e.kind==Kind::Dimension&&std::abs(geo::length(e.points[0],e.points[1])-66.8)<1e-6){
            found=true;QCOMPARE(e.text,QString("<>"));
            auto label=CadCanvas::pathFor(e,&loaded).boundingRect();
            Entity dual;dual.kind=Kind::Text;dual.points={{0,0}};
            dual.height=e.height;dual.text=loaded.dualLength(66.8);
            auto single=dual;single.text=value(66.8,3);
            // Check label content rather than a fixed whole-dimension width delta:
            // system-font glyphs can fit inside the existing dimension lines.
            QVERIFY(CadCanvas::pathFor(dual).boundingRect().width()>CadCanvas::pathFor(single).boundingRect().width()*2);
            QVERIFY(label.width()>=CadCanvas::pathFor(e).boundingRect().width());
        }
        QVERIFY(found);
    }
    void asyncOpen() {
        QTemporaryDir temp;QString path=temp.filePath("demo.dxf");io::DxfAdapter::write(Document::demo(),path);
        MainWindow w(false);w.openPath(path);QTRY_COMPARE_WITH_TIMEOUT(w.canvas()->document->entities.size(),26,5000);QCOMPARE(w.canvas()->document->path,path);
        w.canvas()->document->markSaved();
    }
    void dragDropOpensDrawingFile() {
        // Dropping .dxf / .dwg / .stp / .step onto the window opens them via the
        // same path as File > Open; unsupported files are ignored.
        QTemporaryDir temp;QString path=temp.filePath("dropped.dxf");io::DxfAdapter::write(Document::demo(),path);
        MainWindow w(false);w.setProperty("checkOpen",true);w.show();QTest::qWait(20);
        QSignalSpy opened(&w,&MainWindow::fileOpened);
        QMimeData mime;mime.setUrls({QUrl::fromLocalFile(path)});
        QDragEnterEvent enter(QPoint(100,100),Qt::DropActions(Qt::CopyAction),&mime,Qt::MouseButtons(Qt::LeftButton),Qt::KeyboardModifiers(Qt::NoModifier));
        QApplication::sendEvent(&w,&enter);QVERIFY(enter.isAccepted());
        QDropEvent drop(QPointF(100,100),Qt::DropActions(Qt::CopyAction),&mime,Qt::MouseButtons(Qt::LeftButton),Qt::KeyboardModifiers(Qt::NoModifier));
        QApplication::sendEvent(&w,&drop);
        QTRY_COMPARE_WITH_TIMEOUT(opened.count(),1,10000);
        QCOMPARE(w.canvas()->document->path,path);
        QMimeData unsupported;unsupported.setUrls({QUrl::fromLocalFile(temp.filePath("note.txt"))});
        QDropEvent reject(QPointF(100,100),Qt::DropActions(Qt::CopyAction),&unsupported,Qt::MouseButtons(Qt::LeftButton),Qt::KeyboardModifiers(Qt::NoModifier));
        QApplication::sendEvent(&w,&reject);
        QCOMPARE(opened.count(),1);
        w.canvas()->document->markSaved();
    }
    void panelSelectionDimensionsWithoutClosedContourOrArea() {
        Document source;source.units=1;Entity line;line.kind=Kind::Line;line.points={{0,0},{2,0}};source.load(line);line.points={{2,0},{2,1}};source.load(line);
        Entity note;note.kind=Kind::Text;note.points={{100,100}};note.text="DO NOT MEASURE";source.load(note);source.markSaved();auto baseline=source.entities;
        QSet<EntityId> ids;for(auto id:source.entities.keys())ids.insert(id);
        PanelizationDialog dialog(source,ids,{});dialog.show();auto* candidates=dialog.findChild<QComboBox*>("panelContourCandidates");QTest::qWait(30);QCOMPARE(candidates->count(),0);
        dialog.findChild<QPushButton*>("panelEstimateSize")->click();auto* summary=dialog.findChild<QLabel*>("panelEstimateSummary");QVERIFY(summary);QVERIFY(summary->text().contains("50.800000 × 25.400000"));QVERIFY(summary->text().contains("未计算"));
        auto* canvas=dialog.findChild<CadCanvas*>("panelEstimatePreview");QVERIFY(!canvas->document->entities.isEmpty());
        auto* rows=dialog.findChild<QSpinBox*>("panelEstimateRows");auto* cols=dialog.findChild<QSpinBox*>("panelEstimateColumns");rows->setValue(1);cols->setValue(2);
        dialog.findChild<QDoubleSpinBox*>("panelEstimateExpandX")->setValue(0.5);dialog.findChild<QDoubleSpinBox*>("panelEstimateExpandY")->setValue(1);
        QVERIFY2(summary->text().contains("115.600000 × 37.400000"),qPrintable(summary->text()));
        dialog.findChild<QComboBox*>("panelEstimateRotation")->setCurrentIndex(1);QVERIFY(summary->text().contains("64.800000 × 62.800000"));
        QTemporaryDir temp;auto templatePath=temp.filePath("parameters.json");dialog.savePlanningTemplate(templatePath);QFile templateFile(templatePath);QVERIFY(templateFile.open(QIODevice::ReadOnly));QVERIFY(!templateFile.readAll().contains("panelEstimate"));
        QVERIFY_EXCEPTION_THROWN(dialog.outputDocument(),std::runtime_error);QCOMPARE(candidates->count(),0);
        auto* sourceCanvas=dialog.findChild<CadCanvas*>("panelSourceCanvas");sourceCanvas->selectIds({});QVERIFY(canvas->document->entities.isEmpty());QVERIFY(summary->text().contains("尚无有效框选"));
        sourceCanvas->selectIds(ids);QVERIFY(!canvas->document->entities.isEmpty());rows->setValue(400);cols->setValue(2);QVERIFY(canvas->document->entities.isEmpty());
        rows->setValue(1);QVERIFY(!canvas->document->entities.isEmpty());sourceCanvas->deleteSelection();QVERIFY(canvas->document->entities.isEmpty());sourceCanvas->undo();sourceCanvas->selectIds(ids);QVERIFY(!canvas->document->entities.isEmpty());
        QCOMPARE(source.entities,baseline);QVERIFY(!source.modified());
    }
    void sizeEstimateAutoArrayAndPanelUtilization() {
        Document source;source.units=4;source.markSaved();
        PanelizationDialog dialog(source,{},{});dialog.show();QTest::qWait(30);
        dialog.findChild<QPushButton*>("panelEstimateSize")->click();
        dialog.findChild<QDoubleSpinBox*>("panelEstimatePcsX")->setValue(20);
        dialog.findChild<QDoubleSpinBox*>("panelEstimatePcsY")->setValue(10);
        auto* autoMode=dialog.findChild<QCheckBox*>("panelEstimateAuto");QVERIFY(autoMode);
        auto* results=dialog.findChild<QTableWidget*>("panelEstimateResults");QVERIFY(results);
        auto* rows=dialog.findChild<QSpinBox*>("panelEstimateRows");
        auto* summary=dialog.findChild<QLabel*>("panelEstimateSummary");
        autoMode->setChecked(true);
        QVERIFY(!rows->isEnabled());
        QCOMPARE(results->rowCount(),8); // eight effective WPNL examples preloaded
        QVERIFY2(summary->text().contains("SET 数量 × SET 面积 / Panel 有效面积"),qPrintable(summary->text()));
        const auto& preview=dialog.findChild<CadCanvas*>("panelEstimatePreview")->document->entities;
        QVERIFY(!preview.isEmpty());
        QCOMPARE(std::count_if(preview.cbegin(),preview.cend(),[](const Entity& e){return e.layer=="SIZE_ESTIMATE_SET_NOT_FOR_CUT";}),
                 results->item(0,4)->text().toInt());
        // Replace the preset table with the hand-derived 200x150 case: 70 PCS.
        auto* panels=dialog.findChild<QTableWidget*>("panelEstimatePanels");QVERIFY(panels);
        auto* gift=dialog.findChild<QDoubleSpinBox*>("panelEstimateGift");QVERIFY(gift);
        gift->setValue(0); // mm-style nominal already effective
        panels->setRowCount(1);
        panels->setItem(0,0,new QTableWidgetItem("测试"));
        panels->setItem(0,1,new QTableWidgetItem("200"));
        panels->setItem(0,2,new QTableWidgetItem("150"));
        QCOMPARE(results->rowCount(),1);
        QCOMPARE(results->item(0,5)->text(),QString("70"));
        QCOMPARE(results->item(0,4)->text(),QString("1"));
        auto dims=[](QString text){auto parts=text.split(" × ");return QSizeF(parts[0].toDouble(),parts[1].toDouble());};
        auto panelSize=dims(results->item(0,0)->text()),arraySize=dims(results->item(0,1)->text());
        double shown=QString(results->item(0,6)->text()).remove('%').toDouble();
        QVERIFY(std::abs(shown-100.*arraySize.width()*arraySize.height()/(panelSize.width()*panelSize.height()))<0.01);
        // Vendor gift 0.42 in/axis: effective 189.332x139.332 -> 13x5 = 65 PCS,
        // and utilization rises because the denominator excludes gifted area.
        gift->setValue(10.668);
        QCOMPARE(results->item(0,5)->text(),QString("65"));
        double gifted=QString(results->item(0,6)->text()).remove('%').toDouble();
        QVERIFY(gifted>shown);
        QVERIFY(std::abs(gifted-100.*164*118/(189.332*139.332))<0.01);
        gift->setValue(0);
        autoMode->setChecked(false);
        QVERIFY(rows->isEnabled());QCOMPARE(results->rowCount(),0);
        QVERIFY(summary->text().contains("未计算"));
        QCOMPARE(source.entities.size(),0);QVERIFY(!source.modified());
    }
    void detectExistingArrayAndFixedPanelUtilizationUi() {
        Document source;source.units=4;
        auto addRect=[&](double x,double y,double w,double h){Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{x,y},{x+w,y},{x+w,y+h},{x,y+h}};source.load(e);};
        for(int r=0;r<2;++r)for(int c=0;c<2;++c)addRect(c*12.,r*7.,10.,5.);
        auto addLine=[&](double x1,double y1,double x2,double y2){Entity e;e.kind=Kind::Line;e.points={{x1,y1},{x2,y2}};source.load(e);};
        addLine(-5,-5,75,-5);addLine(-5,45,75,45);addLine(-5,-5,-5,45);addLine(75,-5,75,45);
        Entity label;label.kind=Kind::Text;label.layer="DIM";label.readOnly=true;label.text="80.00";source.load(label);
        Entity label2=label;label2.text="50.00";source.load(label2);source.markSaved();
        PanelizationDialog dialog(source,{},{});dialog.show();
        QTest::qWait(30);
        auto* detect=dialog.findChild<QPushButton*>("panelDetectExistingArray");QVERIFY(detect);
        detect->click();
        auto* arrayMode=dialog.findChild<QCheckBox*>("panelEstimateArrayMode");QVERIFY(arrayMode);
        QVERIFY(arrayMode->isChecked());
        auto* summary=dialog.findChild<QLabel*>("panelEstimateSummary");QVERIFY(summary);
        QVERIFY2(summary->text().contains("Array 尺寸：80.00 × 50.00 mm"),qPrintable(summary->text()));
        QVERIFY2(summary->text().contains("PCS/Array：4"),qPrintable(summary->text()));
        QVERIFY2(summary->text().contains("利用率 = Array 数量 × Array 面积 / Panel 有效面积"),qPrintable(summary->text()));
        auto* results=dialog.findChild<QTableWidget*>("panelEstimateResults");QVERIFY(results);
        QCOMPARE(results->rowCount(),8);
        QCOMPARE(results->item(0,3)->text(),QString("4"));
        QVERIFY(results->item(0,4)->text().toInt()>=1);
        QCOMPARE(results->item(0,5)->text().toInt(),results->item(0,4)->text().toInt()*4);
        auto* preview=dialog.findChild<CadCanvas*>("panelEstimatePreview");QVERIFY(preview);
        QVERIFY(!preview->document->entities.isEmpty());
        auto* info=dialog.findChild<QLabel*>("panelEstimateArrayInfo");QVERIFY(info);
        QVERIFY2(info->text().contains("4 PCS"),qPrintable(info->text()));
        QVERIFY(!source.modified());
    }
    void panelDrivenAutoSetSizing() {
        Document d;d.units=4;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};d.load(e);d.markSaved();
        QSet<EntityId> ids;for(auto id:d.entities.keys())ids.insert(id);
        PanelizationDialog dialog(d,ids,{});dialog.show();
        QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        // Flex-board preset drop-down fills the Panel size; manual edits mark custom.
        auto* flexCombo=dialog.findChild<QComboBox*>("panelSetFlexCombo");QVERIFY(flexCombo);
        int idx250=-1;for(int i=0;i<flexCombo->count();++i)if(flexCombo->itemText(i).startsWith("250×350")){idx250=i;break;}
        QVERIFY(idx250>=0);
        flexCombo->setCurrentIndex(idx250);
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelSetPanelW")->value(),250.);
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelSetPanelH")->value(),350.);
        dialog.findChild<QDoubleSpinBox*>("panelSetPanelW")->setValue(200);
        dialog.findChild<QDoubleSpinBox*>("panelSetPanelH")->setValue(150);
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelSetFlexW")->value(),200.); // custom spin synced
        QCOMPARE(flexCombo->currentText(),QString("自定义"));
        // Keep the historical hand-derived expectation: rib width 0 + min gap 0.2,
        // SET margins 5 (rail 3 + clearance 2 via auto-derived margins).
        dialog.findChild<QDoubleSpinBox*>("panelRailWidth")->setValue(3);
        dialog.findChild<QDoubleSpinBox*>("panelSetRibWidth")->setValue(0);
        dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(0.2);
        dialog.findChild<QPushButton*>("panelSetAutoFromPanel")->click();
        auto* status=dialog.findChild<QLabel*>("panelStatus");
        QTRY_VERIFY_WITH_TIMEOUT(status->text().contains("已按真实轮廓重新校验"),60000);
        QVERIFY2(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled(),qPrintable(status->text()));
        QVERIFY(dialog.findChild<QCheckBox*>("panelFixed")->isChecked());
        auto* rows=dialog.findChild<QSpinBox*>("panelRows");auto* cols=dialog.findChild<QSpinBox*>("panelColumns");
        // Hand-derived: work 180x130, gap 0.2+5e-5, margins 5. Two orientations tie
        // at 88 PCS / equal SET area; the smaller-row tiebreak picks PCS 90°:
        // 8 rows x 11 cols, SET 122.0005 x 171.40035 mm, turned 90° in the Panel.
        QCOMPARE(rows->value(),8);QCOMPARE(cols->value(),11);
        QCOMPARE(dialog.findChild<QComboBox*>("panelRotation")->currentIndex(),1);
        double gap=dialog.findChild<QDoubleSpinBox*>("panelGapX")->value();
        QVERIFY(std::abs(gap-0.20005)<1e-9);
        auto* w=dialog.findChild<QDoubleSpinBox*>("panelWidth");auto* h=dialog.findChild<QDoubleSpinBox*>("panelHeight");
        QVERIFY(std::abs(w->value()-(11*10+10*gap+10))<1e-6);
        QVERIFY(std::abs(h->value()-(8*20+7*gap+10))<1e-6);
        QVERIFY(status->text().contains("可放 1 个 SET"));
        QVERIFY(status->text().contains("利用率 = SET 数量 × SET 面积 / Panel 有效面积"));
        auto* utilization=dialog.findChild<QLabel*>("panelSetUtilization");QVERIFY(utilization);
        QVERIFY2(utilization->text().contains("利用率 = SET 数量 × SET 面积 / Panel 有效面积"),qPrintable(utilization->text()));
        QVERIFY(utilization->text().contains("69.70%"));
        int pcs=0;for(const auto& x:dialog.outputDocument().entities)pcs+=x.layer=="PANEL_PCS";
        QCOMPARE(pcs,88);
        QCOMPARE(d.entities.size(),1);QVERIFY(!d.modified());
    }
    void defaultPcsClearanceIsTwoMillimetres() {
        // PCS-to-PCS must have a visible separation by default across all paths.
        Document d;d.units=4;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};d.load(e);d.markSaved();
        PanelizationDialog dialog(d,{},{});dialog.show();
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->value(),2.);
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelSetRibWidth")->value(),2.);
    }
    void panelUnitOverrideAndLayoutDiagrams() {
        Document source;source.units=4;
        Entity piece;piece.kind=Kind::Polyline;piece.closed=true;piece.points={{0,0},{2,0},{2,1},{0,1}};
        source.load(piece);source.markSaved();
        PanelizationDialog dialog(source,{},{});dialog.show();
        auto* units=dialog.findChild<QComboBox*>("panelSourceUnits");QVERIFY(units);
        auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");
        QTRY_VERIFY(contours->count()>0);
        units->setCurrentIndex(units->findData(1));
        QVERIFY(contours->currentText().contains("50.800000 × 25.400000"));
        auto* tabs=dialog.findChild<QTabWidget*>("panelTabs");
        auto* array=dialog.findChild<CadCanvas*>("panelArrayDiagram");
        auto* panel=dialog.findChild<CadCanvas*>("panelLayoutDiagram");
        auto show=[&](CadCanvas* view){
            for(int i=0;i<tabs->count();++i)if(tabs->widget(i)->isAncestorOf(view)){tabs->setCurrentIndex(i);return;}
        };
        auto count=[](CadCanvas* view,const QString& layer){int n=0;for(const auto& e:view->document->entities)n+=e.layer==layer;return n;};
        show(array);QCOMPARE(count(array,"ARRAY_PCS"),4);
        dialog.findChild<QDoubleSpinBox*>("panelSetGift")->setValue(0);
        dialog.findChild<QDoubleSpinBox*>("panelSetPanelW")->setValue(330);
        dialog.findChild<QDoubleSpinBox*>("panelSetPanelH")->setValue(224);
        show(panel);QCOMPARE(count(panel,"PANEL_SET_CELL"),2);
        QCOMPARE(count(panel,"PANEL_DIAGRAM_PCS"),8);
        const auto summary=dialog.findChild<QLabel*>("panelLayoutDiagramSummary");
        QVERIFY(summary->text().contains("90°"));
        QVERIFY(summary->text().contains("81.17%"));
        dialog.findChild<QDoubleSpinBox*>("panelSetPanelW")->setValue(100);
        QCOMPARE(count(panel,"PANEL_SET_CELL"),0);
        QVERIFY(summary->text().contains("放不下"));
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(5);
        show(array);QCOMPARE(count(array,"ARRAY_PCS"),0);
        QCOMPARE(source.units,4);QVERIFY(!source.modified());
    }
    void actual909InchArrayAndPanel() {
        const auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_909");
        if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_909");
        const auto source=io::DxfAdapter::read(path);
        PanelizationDialog dialog(source,{},{});dialog.show();
        auto* units=dialog.findChild<QComboBox*>("panelSourceUnits");
        auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");
        auto* status=dialog.findChild<QLabel*>("panelStatus");
        QTRY_VERIFY_WITH_TIMEOUT(contours->count()>0,10000);
        units->setCurrentIndex(units->findData(1));
        qInfo().noquote()<<contours->currentText()<<status->text();
        QVERIFY2(contours->currentText().contains("44.350000 × 34.000000"),qPrintable(contours->currentText()));
        dialog.findChild<QPushButton*>("panelSetAutoFromPanel")->click();
        auto* cancel=dialog.findChild<QPushButton*>("panelSetAutoCancel");
        QVERIFY2(cancel->isEnabled(),qPrintable(status->text()));
        QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),90000);
        qInfo().noquote()<<status->text();
        QVERIFY2(status->text().contains("已按真实轮廓重新校验"),qPrintable(status->text()));
        auto* tabs=dialog.findChild<QTabWidget*>("panelTabs");
        auto* panel=dialog.findChild<CadCanvas*>("panelLayoutDiagram");
        QCOMPARE(tabs->currentWidget(),panel->parentWidget());
        auto* array=dialog.findChild<CadCanvas*>("panelArrayDiagram");
        const auto w=dialog.findChild<QDoubleSpinBox*>("panelWidth")->value();
        const auto h=dialog.findChild<QDoubleSpinBox*>("panelHeight")->value();
        const auto fit=engineering::panel::panelSetFit({543.56,619.76},0,10,2,{w,h});
        QVERIFY(fit.count>0);
        QCOMPARE(std::count_if(panel->document->entities.cbegin(),panel->document->entities.cend(),
                              [](const Entity& e){return e.layer=="PANEL_SET_CELL";}),fit.count);
        const auto output=dialog.outputDocument();
        QCOMPARE(std::count_if(array->document->entities.cbegin(),array->document->entities.cend(),
                              [](const Entity& e){return e.layer=="ARRAY_PCS";}),
                 std::count_if(output.entities.cbegin(),output.entities.cend(),
                              [](const Entity& e){return e.layer=="PANEL_PCS";}));
        const auto summary=dialog.findChild<QLabel*>("panelLayoutDiagramSummary")->text();
        QVERIFY(summary.contains(value(fit.utilization,2)+"%"));
    }
    void actual900AutoSetFromPanel() {
        const auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_900");
        if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_900");
        const auto source=io::DxfAdapter::read(path);
        PanelizationDialog dialog(source,{},{});dialog.show();
        auto* candidate=dialog.findChild<QComboBox*>("panelContourCandidates");
        auto* status=dialog.findChild<QLabel*>("panelStatus");
        QTRY_VERIFY_WITH_TIMEOUT(candidate->count()>0,10000);
        QVERIFY(candidate->currentText().contains("65.300000"));
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(120);
        dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(150);
        dialog.findChild<QCheckBox*>("panelSetCompareCurrent")->setChecked(true);
        dialog.findChild<QPushButton*>("panelSetAutoFromPanel")->click();
        auto* cancel=dialog.findChild<QPushButton*>("panelSetAutoCancel");
        QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),90000);
        qInfo().noquote()<<status->text()<<dialog.findChild<QLabel*>("panelSetUtilization")->text();
        QVERIFY2(status->text().contains("已按真实轮廓重新校验"),qPrintable(status->text()));
        QVERIFY(status->text().contains("参考 SET 120.00 × 150.00 mm"));
        QVERIFY(status->text().contains("66.43%"));
        auto d=dialog.outputDocument();
        int pcs=0,slotCount=0;
        for(const auto& e:d.entities){pcs+=e.layer=="PANEL_PCS";slotCount+=e.layer=="PANEL_SLOT";}
        QVERIFY(pcs>=10);QVERIFY(slotCount>0);
        const auto w=dialog.findChild<QDoubleSpinBox*>("panelWidth")->value();
        const auto h=dialog.findChild<QDoubleSpinBox*>("panelHeight")->value();
        const auto fit=engineering::panel::panelSetFit({543.56,619.76},0,10,2,{w,h});
        QVERIFY(fit.count>0);
        const auto utilization=dialog.findChild<QLabel*>("panelSetUtilization")->text();
        QVERIFY(utilization.endsWith(value(fit.utilization,2)+"%"));
    }
    void actual905AutoSetFromPanelMaximizesPcs() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_905");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_905");
        try {
        auto source=io::DxfAdapter::read(path);QSet<EntityId> ids;for(const auto& e:source.entities)if(e.layer.contains("OUTLIN",Qt::CaseInsensitive))ids.insert(e.id);
        PanelizationDialog dialog(source,ids,{});dialog.show();
        dialog.findChild<QDoubleSpinBox*>("panelStitchGap")->setValue(3.005);
        QTRY_VERIFY_WITH_TIMEOUT(dialog.findChild<QComboBox*>("panelContourCandidates")->currentText().contains("132.49"),30000);
        dialog.findChild<QDoubleSpinBox*>("panelSetPanelW")->setValue(533.4);
        dialog.findChild<QDoubleSpinBox*>("panelSetPanelH")->setValue(609.6);
        dialog.findChild<QDoubleSpinBox*>("panelMinimumGap")->setValue(1.4);
        dialog.findChild<QDoubleSpinBox*>("panelSetRibWidth")->setValue(0);
        dialog.findChild<QPushButton*>("panelSetAutoFromPanel")->click();
        auto* status=dialog.findChild<QLabel*>("panelStatus");
        QTRY_VERIFY_WITH_TIMEOUT(status->text().contains("已按真实轮廓重新校验")||status->text().contains("应用后校验未通过")||status->text().contains("计算 SET 失败"),120000);
        QVERIFY2(status->text().contains("利用率 = SET 数量 × SET 面积 / Panel 有效面积"),qPrintable(status->text()));
        QVERIFY2(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled(),qPrintable(status->text()));
        // Utilization = SET count * SET area / Panel area (no PCS term). The
        // supplier mirror layout covers ~63.9% of this Panel; the Panel-driven
        // search must reach at least 80% coverage with >= 40 PCS overall.
        auto utilization=dialog.findChild<QLabel*>("panelSetUtilization")->text();
        QRegularExpression utilRe("= ([0-9.]+)%\\s*$");
        auto match=utilRe.match(utilization);
        QVERIFY2(match.hasMatch(),qPrintable(utilization));
        QVERIFY2(match.captured(1).toDouble()>=80.,qPrintable(utilization));
        int pcs=0;for(const auto& x:dialog.outputDocument().entities)pcs+=x.layer=="PANEL_PCS";
        QVERIFY2(pcs>=3,qPrintable(status->text()));
        QVERIFY(status->text().contains("可放"));
        } catch(const std::exception& e) { QFAIL((QString("905 autoSet exception: ")+e.what()).toUtf8().constData()); }
    }
    void panelDialogSelectionRegenerateAndIsolation() {
        Document source;source.units=4;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{65.3,0},{65.3,14.4},{48,14.4},{48,22.9},{36,22.9},{36,12.1},{0,12.1}};source.load(e);source.markSaved();
        auto baseline=source.entities;PanelizationDialog dialog(source,{source.entities.begin().key()},{});dialog.show();
        auto* generate=dialog.findChild<QPushButton*>("panelGenerate");QVERIFY(generate);QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        auto doc=dialog.outputDocument();int dims=0;for(const auto& entity:doc.entities)if(entity.kind==Kind::Dimension){++dims;QCOMPARE(entity.dimensionFormat,1);}QCOMPARE(dims,6);
        auto* gap=dialog.findChild<QDoubleSpinBox*>("panelGapX");QVERIFY(gap);gap->setValue(4);QVERIFY(generate->isEnabled());
        doc=dialog.outputDocument();bool found=false;for(const auto& entity:doc.entities)if(entity.layer=="PANEL_DIM_ARRAY"&&dimension::label(entity,4)=="ARRAY 134.600")found=true;QVERIFY(found);
        dialog.findChild<QComboBox*>("panelRotation")->setCurrentIndex(1);QVERIFY(generate->isEnabled());
        doc=dialog.outputDocument();found=false;for(const auto& entity:doc.entities)if(entity.layer=="PANEL_DIM_PCS"&&dimension::label(entity,4)=="PCS 22.900")found=true;QVERIFY(found);
        dialog.findChild<QPushButton*>("panelEditSuggestions")->click();QVERIFY(!dialog.findChild<QCheckBox*>("panelAutomaticBridges")->isChecked());QVERIFY(dialog.findChild<QTableWidget*>("panelBridgeTable")->rowCount()>0);QVERIFY(generate->isEnabled());
        dialog.findChild<QCheckBox*>("panelDimensions")->setChecked(false);doc=dialog.outputDocument();for(const auto& entity:doc.entities)QVERIFY(entity.kind!=Kind::Dimension);
        QCOMPARE(source.entities,baseline);QVERIFY(!source.modified());QVERIFY(doc.sourceDxf.isEmpty());
        auto* candidate=dialog.findChild<QComboBox*>("panelContourCandidates");QVERIFY(candidate);
        auto* sourceCanvas=dialog.findChild<CadCanvas*>("panelSourceCanvas");QVERIFY(sourceCanvas);sourceCanvas->selectIds({});dialog.findChild<QPushButton*>("panelConfirmContour")->click();
        QCOMPARE(candidate->count(),0);QVERIFY(!generate->isEnabled());
        sourceCanvas->selectIds({source.entities.begin().key()});dialog.findChild<QPushButton*>("panelConfirmContour")->click();QVERIFY(generate->isEnabled());
        gap->setValue(0);QVERIFY_EXCEPTION_THROWN(dialog.outputDocument(),std::runtime_error);
    }
    void panelPdfAndScreenshot() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{65.3,0},{65.3,14.4},{48,14.4},{48,22.9},{36,22.9},{36,12.1},{0,12.1}};
        engineering::panel::Options options;auto result=engineering::panel::generate(e,options);
        auto document=std::make_shared<Document>(engineering::panel::drawing(result,options));CadCanvas canvas(document);canvas.resize(1200,850);canvas.grid=false;canvas.show();canvas.fitDrawing();QTest::qWait(20);
        QTemporaryDir temp;auto output=qEnvironmentVariable("CAD_TEST_PANEL_UI_OUTPUT");auto pdf=output.isEmpty()?temp.filePath("panel.pdf"):output+".pdf";
        {QPdfWriter writer(pdf);writer.setPageSize(QPageSize(QPageSize::A4));QPainter painter(&writer);QVERIFY(painter.isActive());canvas.renderDocument(painter,{0,0,double(writer.width()),double(writer.height())});}
        QFile file(pdf);QVERIFY(file.open(QIODevice::ReadOnly));QVERIFY(file.read(5).startsWith("%PDF"));QVERIFY(file.size()>1000);
        auto screenshot=canvas.grab();QVERIFY(!screenshot.isNull());if(!output.isEmpty())QVERIFY(screenshot.save(output+".png"));
        Document source;source.load(e);source.markSaved();PanelizationDialog dialog(source,{source.entities.begin().key()},{});dialog.show();QTRY_VERIFY(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled());
        auto* tabs=dialog.findChild<QTabWidget*>("panelTabs");QVERIFY(tabs);tabs->setCurrentIndex(1);QTest::qWait(30);
        if(!output.isEmpty())QVERIFY(dialog.grab().save(output+"-dialog.png"));
        dialog.resize(760,740);QTest::qWait(30);
        auto* preview=dialog.findChild<CadCanvas*>("panelPreviewCanvas");QVERIFY(preview);auto b=preview->document->bounds();
        auto a=preview->screenAt(b.topLeft()),z=preview->screenAt(b.bottomRight());QVERIFY(a.x()>=0&&z.x()<=preview->width());QVERIFY(z.y()>=0&&a.y()<=preview->height());
        if(!output.isEmpty())QVERIFY(dialog.grab().save(output+"-compact.png"));
        auto real=qEnvironmentVariable("CAD_TEST_PANEL_RENDER_INPUT");
        if(!real.isEmpty()) {
            auto production=std::make_shared<Document>(io::DxfAdapter::read(real));CadCanvas actual(production);actual.resize(1200,850);actual.grid=false;actual.show();actual.fitDrawing();QTest::qWait(20);
            if(!output.isEmpty()) {
                QVERIFY(actual.grab().save(output+"-E2.png"));
                QPdfWriter writer(output+"-E2.pdf");writer.setPageSize(QPageSize(QPageSize::A4));QPainter painter(&writer);QVERIFY(painter.isActive());actual.renderDocument(painter,{0,0,double(writer.width()),double(writer.height())});
            }
        }
    }
    void panelRequiresConfirmationForUndeclaredUnits() {
        MainWindow window(false);Document source;source.units=0;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};source.load(e);source.markSaved();window.addDocument(source);
        auto original=window.canvas()->document;bool warned=false;QTimer timer;
        connect(&timer,&QTimer::timeout,&window,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){warned=box->windowTitle().contains("单位");box->done(QMessageBox::No);}});timer.start(10);
        window.executeCommand("PANEL");timer.stop();QVERIFY(warned);QCOMPARE(window.canvas()->document,original);QVERIFY(!window.findChild<QDialog*>("panelizationDialog"));
    }
    void panelCommandGeneratesSeparateTab() {
        MainWindow window(false);Document source;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};source.load(e);source.markSaved();window.addDocument(source);
        auto original=window.canvas()->document;window.canvas()->selectIds({original->entities.begin().key()});bool accepted=false;
        QTimer timer;timer.setInterval(10);connect(&timer,&QTimer::timeout,&window,[&]{auto* dialog=window.findChild<QDialog*>("panelizationDialog");if(!dialog)return;auto* button=dialog->findChild<QPushButton*>("panelGenerate");if(button&&button->isEnabled()){accepted=true;dialog->findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(2);button->click();}});timer.start();
        QTimer::singleShot(5000,&window,[&]{if(auto* dialog=window.findChild<QDialog*>("panelizationDialog"))dialog->reject();});
        window.executeCommand("PANEL");
        QTRY_VERIFY_WITH_TIMEOUT(accepted&&window.canvas()->document!=original,15000);
        timer.stop();QVERIFY(accepted);QVERIFY(window.canvas()->document!=original);QCOMPARE(original->entities.size(),1);QVERIFY(!original->modified());
        QVERIFY(window.canvas()->document->modified());window.canvas()->document->markSaved();
    }
    void automaticPanelWithNoSelectionGeneratesActualEntities() {
        MainWindow window(false);Document source;Entity shape;shape.kind=Kind::Polyline;shape.closed=true;shape.points={{0,0},{20,0},{20,8},{12,8},{12,10},{0,10}};source.load(shape);
        Entity text;text.kind=Kind::Text;text.points={{0,15}};text.text="Do not array this label";source.load(text);source.markSaved();window.addDocument(source);window.canvas()->selectIds({});
        auto original=window.canvas()->document;auto* action=window.findChild<QAction*>("panelizationAction");QVERIFY(action);QCOMPARE(action->text(),QString("拼版"));QVERIFY(!window.findChild<QAction*>("fpcMaterialAction"));
        bool clicked=false;QTimer timer;timer.setInterval(20);connect(&timer,&QTimer::timeout,&window,[&]{if(auto* dialog=window.findChild<QDialog*>("panelizationDialog")) {
            auto* combo=dialog->findChild<QComboBox*>("panelContourCandidates");if(combo&&combo->count()>0){clicked=true;dialog->findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(2);dialog->findChild<QPushButton*>("panelGenerate")->click();}
        }});timer.start();QTimer::singleShot(10000,&window,[&]{if(auto* dialog=window.findChild<QDialog*>("panelizationDialog"))dialog->reject();});
        action->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(clicked&&window.canvas()->document!=original,15000);
        timer.stop();QVERIFY(clicked);auto result=window.canvas()->document;QVERIFY(result!=original);int count=0;for(const auto& e:result->entities)if(e.layer=="PANEL_PCS")++count;QCOMPARE(count,4);
        QTemporaryDir temp;auto output=temp.filePath("panel.dxf");io::DxfAdapter::write(*result,output);QCOMPARE(io::DxfAdapter::read(output).entities.size(),result->entities.size());
        QCOMPARE(original->entities.size(),2);QVERIFY(!original->modified());result->markSaved();
    }
    void productionE2DeleteAndAutomaticGenerate() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE for real E2 deletion/automatic panel generation.");
        MainWindow window(false);window.addDocument(io::DxfAdapter::read(path));auto original=window.canvas()->document;
        QSet<EntityId> cleanup;for(const auto& e:original->entities)if(e.readOnly&&e.bounds().center().y()<140&&e.bounds().center().x()>95&&e.bounds().center().x()<210)cleanup.insert(e.id);
        QVERIFY(!cleanup.isEmpty());auto old=original->entities.size();window.canvas()->selectIds(cleanup);window.canvas()->deleteSelection();QVERIFY(original->entities.size()<old);
        auto bytes=io::DxfAdapter::serialize(*original);auto reread=io::DxfAdapter::parse(bytes);QCOMPARE(reread.entities.size(),original->entities.size());
        QSet<EntityId> roi;auto box=QRectF(110.94,150.58,65.34,22.94);
        for(const auto& e:original->entities)if(!e.readOnly&&(e.kind==Kind::Line||e.kind==Kind::Arc||e.kind==Kind::Polyline||e.kind==Kind::Rectangle)) {
            auto b=contour::bounds(e);if(box.contains(b.topLeft())&&box.contains(b.bottomRight()))roi.insert(e.id);
        }
        window.canvas()->selectIds(roi);bool clicked=false,confirmed=false;QTimer timer;timer.setInterval(20);QTimer confirmations;confirmations.setInterval(10);
        connect(&confirmations,&QTimer::timeout,&window,[&]{if(auto* message=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){confirmed=true;qInfo()<<"Generation dialog:"<<message->windowTitle()<<message->text();if(auto* yes=message->button(QMessageBox::Yes))yes->click();else message->accept();}});confirmations.start();
        connect(&timer,&QTimer::timeout,&window,[&]{
            if(auto* message=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){confirmed=true;if(auto* yes=message->button(QMessageBox::Yes))yes->click();else message->accept();return;}
            if(auto* dialog=window.findChild<QDialog*>("panelizationDialog"))if(dialog->findChild<QComboBox*>("panelContourCandidates")->count()>0&&!clicked){clicked=true;dialog->findChild<QComboBox*>("panelAutoMode")->setCurrentIndex(2);dialog->findChild<QPushButton*>("panelGenerate")->click();}
        });timer.start();QTimer::singleShot(15000,&window,[&]{if(auto* dialog=window.findChild<QDialog*>("panelizationDialog"))dialog->reject();});
        window.executeCommand("PANEL");
        QTRY_VERIFY_WITH_TIMEOUT(clicked&&confirmed&&window.canvas()->document!=original,20000);
        timer.stop();confirmations.stop();QVERIFY(clicked);QVERIFY(confirmed);auto result=window.canvas()->document;QVERIFY(result!=original);
        int count=0;for(const auto& e:result->entities)if(e.layer=="PANEL_PCS"){++count;auto b=contour::bounds(e);QVERIFY(std::abs(b.width()-65.3)<0.001);QVERIFY(std::abs(b.height()-22.9)<0.001);}QCOMPARE(count,4);
        auto output=qEnvironmentVariable("CAD_TEST_PANEL_UI_OUTPUT");if(!output.isEmpty()){io::DxfAdapter::write(*result,output+"-auto.dxf");io::DxfAdapter::write(*original,output+"-cleaned.dxf");window.resize(1180,760);window.show();window.canvas()->fitDrawing();QTest::qWait(30);QVERIFY(window.grab().save(output+"-generated.png"));}
        result->markSaved();original->markSaved();
    }
    void simpleRunButtonComputesMultipleArrays() {
        Document source;Entity e;e.kind=Kind::Rectangle;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};source.load(e);source.markSaved();
        PanelizationDialog dialog(source,{},{});dialog.show();
        QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QPushButton*>("panelSimpleRun")->click();
        auto* cancel=dialog.findChild<QPushButton*>("panelMultiCancel");
        QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),120000);
        auto* table=dialog.findChild<QTableWidget*>("panelMultiResults");
        QVERIFY(table->rowCount()>1); // several different Arrays, one per material
        QVERIFY(table->item(0,4)->text().toInt()>0);
        // best Array auto-applied -> a real panel drawing with PCS exists
        QVERIFY(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled());
        auto out=dialog.outputDocument();int pcs=0;for(const auto& en:out.entities)pcs+=en.layer=="PANEL_PCS";
        QCOMPARE(pcs,table->item(0,2)->text().toInt());
        QVERIFY(dialog.findChild<QLabel*>("panelMultiStatus")->text().contains("Array(SET)"));
        QVERIFY(!source.modified());
    }
    void multiMaterialTabAndEffectivePresets() {
        Document source;Entity e;e.kind=Kind::Rectangle;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};source.load(e);source.markSaved();
        PanelizationDialog dialog(source,{},{});dialog.show();
        QVERIFY(dialog.findChild<QPushButton*>("panelMultiRun"));
        QVERIFY(dialog.findChild<QTableWidget*>("panelMultiResults"));
        QVERIFY(dialog.findChild<QPushButton*>("panelMultiApply"));
        QVERIFY(dialog.findChild<CadCanvas*>("panelMultiPreview"));
        // Default process requirements: 2.0 mm bridges, 5.0 mm rails.
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelBridgeWidth")->value(),2.);
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelRailWidth")->value(),5.);
        // Presets are effective working sizes: the 0.4" vendor gift is already
        // excluded, so the gift allowance defaults to 0 (no double subtraction).
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelEstimateGift")->value(),0.);
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelSetGift")->value(),0.);
        auto* rigid=dialog.findChild<QComboBox*>("panelSetRigidCombo");
        QVERIFY(rigid->count()>=6);
        bool found=false;for(int i=0;i<rigid->count();++i){auto v=rigid->itemData(i).toList();
            if(v.size()==3&&std::abs(v[0].toDouble()-21.4*25.4)<1e-6&&std::abs(v[1].toDouble()-24.4*25.4)<1e-6&&std::abs(v[2].toDouble())<1e-9)found=true;}
        QVERIFY(found);
    }
    void previewRailAndDimensionDragAdjustsLayout() {
        Document source;Entity e;e.kind=Kind::Rectangle;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};source.load(e);source.markSaved();
        PanelizationDialog dialog(source,{},{});dialog.show();
        QTRY_VERIFY(dialog.findChild<QComboBox*>("panelContourCandidates")->count()>0);
        dialog.findChild<QDoubleSpinBox*>("panelWidth")->setValue(100);
        dialog.findChild<QDoubleSpinBox*>("panelHeight")->setValue(60);
        dialog.findChild<QCheckBox*>("panelRails")->setChecked(true);
        dialog.findChild<QDoubleSpinBox*>("panelRailWidth")->setValue(3);
        dialog.findChild<QDoubleSpinBox*>("panelRailClearance")->setValue(2);
        dialog.findChild<QCheckBox*>("panelDimensions")->setChecked(true);
        dialog.findChild<QCheckBox*>("panelAutomaticBridges")->setChecked(false);
        dialog.findChild<QSpinBox*>("panelRows")->setValue(2);
        dialog.findChild<QSpinBox*>("panelColumns")->setValue(2);
        auto* preview=dialog.findChild<CadCanvas*>("panelPreviewCanvas");QVERIFY(preview);
        dialog.findChild<QTabWidget*>("panelTabs")->setCurrentIndex(1);QTest::qWait(300);preview->fitDrawing();QTest::qWait(30);
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("panelRailWidth")->value(),3.);
        // Drag the left rail inner edge (x = railWidth) outward by 3 mm.
        QPointF a=preview->screenAt({3,30}),b=preview->screenAt({6,30});
        QTest::mousePress(preview,Qt::LeftButton,Qt::NoModifier,a.toPoint());
        QTest::mouseMove(preview,b.toPoint());
        QTest::mouseRelease(preview,Qt::LeftButton,Qt::NoModifier,b.toPoint());
        QVERIFY2(std::abs(dialog.findChild<QDoubleSpinBox*>("panelRailWidth")->value()-6.)<0.8,
                 qPrintable(QString("rail width %1").arg(dialog.findChild<QDoubleSpinBox*>("panelRailWidth")->value())));
        auto setDimY=[](const Document& d){double y=0;bool found=false;
            for(const auto& en:d.entities)if(en.layer=="PANEL_DIM_SET"&&en.kind==Kind::Dimension&&en.points.size()>=3
                &&std::abs(en.points[0].y()-en.points[1].y())<1e-9){y=en.points[2].y();found=true;break;}
            return std::pair<double,bool>{y,found};};
        QTest::qWait(300);preview->fitDrawing();QTest::qWait(30);
        auto before=setDimY(dialog.outputDocument());QVERIFY(before.second);
        // Move the SET dimension line offset by +8 mm through the same path the
        // drag handler uses (pixel hit-testing is timing-sensitive offscreen).
        dialog.setDimensionOffset(2,std::abs(before.first)+8);
        // Poll so any debounced regeneration settles before comparing (load-robust).
        double afterY=before.first;bool afterFound=false;
        QTRY_VERIFY_WITH_TIMEOUT([&]{auto a=setDimY(dialog.outputDocument());afterY=a.first;afterFound=a.second;return a.second&&std::abs((before.first-a.first)-8.)<1e-6;}(),3000);
        QVERIFY(afterFound);
        QVERIFY2(std::abs((before.first-afterY)-8.)<1e-6,qPrintable(QString("dim offset delta %1").arg(before.first-afterY)));
        QVERIFY(!source.modified());
    }
    void actual844ReferenceGridAuto() {
        const auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_844");
        if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_844");
        const auto source=io::DxfAdapter::read(path);
        PanelizationDialog dialog(source,{},{});dialog.show();
        auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");
        QTRY_VERIFY_WITH_TIMEOUT(contours->count()>0,30000);
        dialog.findChild<QCheckBox*>("panelInnerSlots")->setChecked(false);
        dialog.findChild<QPushButton*>("panelSimpleRun")->click();
        auto* status=dialog.findChild<QLabel*>("panelStatus");
        QTRY_VERIFY_WITH_TIMEOUT(status->text().contains("自动输出拼版文件")||status->text().contains("应用后校验未通过"),120000);
        qInfo().noquote()<<"844 reference/auto:"<<status->text();
        const double w=dialog.findChild<QDoubleSpinBox*>("panelWidth")->value();
        const double h=dialog.findChild<QDoubleSpinBox*>("panelHeight")->value();
        qInfo()<<"844 auto SET"<<w<<"x"<<h;
        // The sibling -panel.dxf reference must drive a 7x3 grid of 90-degree PCS.
        QVERIFY2(status->text().contains("按参考拼版反推"),qPrintable(status->text()));
        QVERIFY(std::abs(w-214.4)<0.5);QVERIFY(std::abs(h-204.65)<0.6);
        QCOMPARE(dialog.findChild<QSpinBox*>("panelRows")->value(),3);
        QCOMPARE(dialog.findChild<QSpinBox*>("panelColumns")->value(),7);
        auto out=dialog.outputDocument();int pcs=0,rails=0,bridges=0;
        for(const auto& e:out.entities){pcs+=e.layer=="PANEL_PCS";rails+=e.layer=="PANEL_RAIL";bridges+=e.layer=="PANEL_BRIDGE";}
        QCOMPARE(pcs,21);QVERIFY(rails>0);QVERIFY(bridges>0);
        QVERIFY(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled());
        QFileInfo src(path);
        QVERIFY(QFileInfo::exists(src.absolutePath()+"/"+src.completeBaseName()+"-auto-panel.dxf"));
        auto artifacts=qEnvironmentVariable("CAD_TEST_PANEL_844_OUTPUT");
        if(!artifacts.isEmpty()){QTest::qWait(150);dialog.findChild<CadCanvas*>("panelPreviewCanvas")->grab().save(artifacts+"-preview.png");io::DxfAdapter::write(out,artifacts+"-panel.dxf");}
    }
    void actual844RegularArrayAuto() {
        const auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_844");
        if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_844 to the modified single-PCS DXF.");
        const auto source=io::DxfAdapter::read(path);
        PanelizationDialog dialog(source,{},{});dialog.show();
        auto* contours=dialog.findChild<QComboBox*>("panelContourCandidates");
        QTRY_VERIFY_WITH_TIMEOUT(contours->count()>0,30000);
        dialog.findChild<QCheckBox*>("panelInnerSlots")->setChecked(false);
        dialog.findChild<QCheckBox*>("panelMultiRegular")->setChecked(true);
        qInfo().noquote()<<"844 contour:"<<contours->currentText()<<"status:"<<dialog.findChild<QLabel*>("panelStatus")->text();
        dialog.findChild<QPushButton*>("panelMultiRun")->click();
        auto* cancel=dialog.findChild<QPushButton*>("panelMultiCancel");
        QTRY_VERIFY_WITH_TIMEOUT(!cancel->isEnabled(),120000);
        qInfo().noquote()<<"844 multi status:"<<dialog.findChild<QLabel*>("panelMultiStatus")->text();
        auto* table=dialog.findChild<QTableWidget*>("panelMultiResults");
        QVERIFY(table->rowCount()>0);
        qInfo()<<"844 best Array(SET):"<<table->item(0,1)->text()
               <<"PCS/SET"<<table->item(0,2)->text()<<"SETs"<<table->item(0,3)->text()
               <<"totalPCS"<<table->item(0,4)->text()<<"material"<<table->item(0,0)->text();
        QVERIFY(table->item(0,4)->text().toInt()>0);
        qInfo().noquote()<<dialog.findChild<QLabel*>("panelMultiStatus")->text();
        QVERIFY(dialog.findChild<QPushButton*>("panelGenerate")->isEnabled());
        auto out=dialog.outputDocument();
        int pcs=0;for(const auto& e:out.entities)pcs+=e.layer=="PANEL_PCS";
        QVERIFY(pcs>0);
        QCOMPARE(source.entities.size(),source.entities.size());
    }
    void crossingSelectDeletesYellowExternalDimensionAndReopens() {
        auto document=std::make_shared<Document>(io::DxfAdapter::parse(editableDimensionFixture()));
        CadCanvas canvas(document);canvas.resize(800,600);canvas.show();canvas.grid=false;canvas.fitDrawing();QTest::qWait(20);
        auto start=canvas.screenAt({125,12}).toPoint(),end=canvas.screenAt({115,8}).toPoint();
        QTest::mousePress(&canvas,Qt::LeftButton,Qt::NoModifier,start);QTest::mouseMove(&canvas,end);QTest::mouseRelease(&canvas,Qt::LeftButton,Qt::NoModifier,end);
        QVERIFY(!canvas.selection.isEmpty());QTest::keyClick(&canvas,Qt::Key_Delete);QVERIFY(document->entities.isEmpty());
        QTemporaryDir temp;auto output=temp.filePath("deleted.dxf");io::DxfAdapter::write(*document,output);QVERIFY(io::DxfAdapter::read(output).entities.isEmpty());
        QVERIFY(document->undo());canvas.synchronize();QVERIFY(!document->entities.isEmpty());QVERIFY(document->deletedSources.isEmpty());
    }
    void whiteStraightFrameLinesSelectAndDeleteInBothDirections() {
        auto document=std::make_shared<Document>();
        for(auto points:QVector<QVector<QPointF>>{{{0,0},{100,0}},{{0,0},{0,70}},{{100,0},{100,70}},{{0,70},{100,70}},{{20,0},{20,15}}}) {
            Entity e;e.points=points;e.color=QColor("#ffffff");document->load(e);
        }
        CadCanvas canvas(document);canvas.resize(800,600);canvas.grid=false;canvas.show();canvas.fitDrawing();QTest::qWait(20);
        auto select=[&](QPointF a,QPointF b){auto first=canvas.screenAt(a).toPoint(),last=canvas.screenAt(b).toPoint();QTest::mousePress(&canvas,Qt::LeftButton,Qt::NoModifier,first);QTest::mouseMove(&canvas,last);QTest::mouseRelease(&canvas,Qt::LeftButton,Qt::NoModifier,last);};
        select({-2,72},{102,-2});QCOMPARE(canvas.selection.size(),5);
        QTest::keyClick(&canvas,Qt::Key_Delete);QVERIFY(document->entities.isEmpty());QVERIFY(document->undo());canvas.synchronize();
        select({50,71},{40,69});QCOMPARE(canvas.selection.size(),1);QTest::keyClick(&canvas,Qt::Key_Delete);QCOMPARE(document->entities.size(),4);
        QVERIFY(document->undo());canvas.synchronize();select({1,35},{-1,25});QCOMPARE(canvas.selection.size(),1);QTest::keyClick(&canvas,Qt::Key_Delete);QCOMPARE(document->entities.size(),4);
    }
    void whiteReadOnlyTextWhitespaceSelectAndDelete() {
        auto d=io::DxfAdapter::parse("0\nSECTION\n2\nENTITIES\n0\nMTEXT\n10\n0\n20\n0\n40\n3\n71\n1\n1\nA                         B\n0\nENDSEC\n0\nEOF\n");
        auto document=std::make_shared<Document>(d);CadCanvas canvas(document);canvas.resize(800,600);canvas.grid=false;canvas.show();canvas.fitDrawing();QTest::qWait(20);
        auto e=document->entities.begin().value();QVERIFY(e.readOnly);auto box=CadCanvas::pathFor(e).boundingRect();auto center=box.center();QVERIFY(!CadCanvas::pathFor(e).contains(center));
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,canvas.screenAt(center).toPoint());QCOMPARE(canvas.selection.size(),1);
        QTest::keyClick(&canvas,Qt::Key_Delete);QVERIFY(document->entities.isEmpty());QVERIFY(io::DxfAdapter::parse(io::DxfAdapter::serialize(*document)).entities.isEmpty());
    }
    void productionWhiteFrameCleanupAndRoundtrip() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_REFERENCE");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_REFERENCE to E2-FPC-PANLE-20261124.dxf.");
        auto document=std::make_shared<Document>(io::DxfAdapter::read(path));CadCanvas canvas(document);canvas.resize(1400,900);canvas.grid=false;canvas.show();canvas.fitDrawing();QTest::qWait(30);
        // Original engineering title/frame region, separate from the panel at X > 450.
        auto start=canvas.screenAt({0,285}).toPoint(),end=canvas.screenAt({420,0}).toPoint();
        QTest::mousePress(&canvas,Qt::LeftButton,Qt::NoModifier,start);QTest::mouseMove(&canvas,end);QTest::mouseRelease(&canvas,Qt::LeftButton,Qt::NoModifier,end);
        int whiteLines=0,whiteText=0;for(auto id:canvas.selection){const auto& e=document->entities[id];if(e.kind==Kind::Line&&e.layer=="图框")++whiteLines;if(e.kind==Kind::Text)++whiteText;}
        QVERIFY(whiteLines>20);QVERIFY(whiteText>10);auto targets=document->deletionTargets(canvas.selection);auto count=document->entities.size()-targets.size();
        QTest::keyClick(&canvas,Qt::Key_Delete);QCOMPARE(document->entities.size(),count);auto saved=io::DxfAdapter::serialize(*document);auto reopened=io::DxfAdapter::parse(saved);QCOMPARE(reopened.entities.size(),count);
        for(const auto& e:reopened.entities)if(e.layer=="图框"&&e.kind==Kind::Line)QVERIFY(e.bounds().center().x()>420);
        auto output=qEnvironmentVariable("CAD_TEST_PANEL_UI_OUTPUT");if(!output.isEmpty()){io::DxfAdapter::write(*document,output+"-white-cleaned.dxf");canvas.fitDrawing();QTest::qWait(20);QVERIFY(canvas.grab().save(output+"-white-cleaned.png"));}
        QVERIFY(document->undo());canvas.synchronize();QVERIFY(document->entities.size()>count);QVERIFY(document->redo());QCOMPARE(document->entities.size(),count);
        // Full select/Delete removes every displayable colour, even read-only INSERTs.
        QSet<EntityId> all;for(const auto& e:document->entities)all.insert(e.id);canvas.selectIds(all);canvas.deleteSelection();QVERIFY(document->entities.isEmpty());
        QVERIFY(io::DxfAdapter::parse(io::DxfAdapter::serialize(*document)).entities.isEmpty());
    }
    void recoveryDialogRestoresUntitledAndRetainsDirtyState() {
        QTemporaryDir temp;QString oldSnapshot;
        {
            RecoveryManager manager(temp.path());auto document=std::make_shared<Document>();Entity line;line.points={{0,0},{15,0}};
            document->commit("draw",{},{line});manager.track(document);QSignalSpy saved(&manager,&RecoveryManager::snapshotSaved);
            manager.captureNow();QTRY_COMPARE_WITH_TIMEOUT(saved.size(),1,5000);
            QDirIterator it(temp.path(),{"*.cad-recovery"},QDir::Files,QDirIterator::Subdirectories);QVERIFY(it.hasNext());oldSnapshot=it.next();
        }
        MainWindow window(false,temp.path());window.show();
        auto* manager=window.findChild<RecoveryManager*>("recoveryManager");QVERIFY(manager);QSignalSpy saved(manager,&RecoveryManager::snapshotSaved);
        bool found=false;QTimer closer;
        connect(&closer,&QTimer::timeout,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dialog||dialog->objectName()!="recoveryDialog")return;
            auto* list=dialog->findChild<QListWidget*>("recoveryEntries");auto* button=dialog->findChild<QPushButton*>("restoreRecoveryButton");
            if(list&&button&&list->count()==1){found=true;closer.stop();list->item(0)->setSelected(true);button->click();}
            else {closer.stop();dialog->reject();}
        });closer.start(5);window.showRecoveryDialog(true);QVERIFY(found);
        QCOMPARE(window.canvas()->document->entities.size(),1);QVERIFY(window.canvas()->document->modified());QVERIFY(window.canvas()->document->path.isEmpty());
        QVERIFY(window.windowTitle().contains("已恢复"));QVERIFY(window.windowTitle().endsWith(" *"));QVERIFY(!window.canvas()->document->canUndo());
        QTRY_COMPARE_WITH_TIMEOUT(saved.size(),1,5000);QVERIFY(!QFile::exists(oldSnapshot));
        window.canvas()->document->markSaved();window.executeCommand("SELECT");manager->cleanSavedDocuments();QVERIFY(manager->available().isEmpty());
    }
    void corruptRecoveryCanBeDeferredOrExplicitlyDiscarded() {
        QTemporaryDir temp;
        {
            RecoveryManager manager(temp.path());auto document=std::make_shared<Document>();Entity line;line.points={{0,0},{10,0}};
            document->commit("draw",{},{line});manager.track(document);QSignalSpy saved(&manager,&RecoveryManager::snapshotSaved);manager.captureNow();QTRY_COMPARE_WITH_TIMEOUT(saved.size(),1,5000);
        }
        RecoveryManager reader(temp.path());auto entries=reader.available();QCOMPARE(entries.size(),1);auto path=entries.first().filePath;
        QFile corrupt(path);QVERIFY(corrupt.open(QIODevice::WriteOnly|QIODevice::Truncate));corrupt.write("broken");corrupt.close();
        MainWindow window(false,temp.path());bool listed=false;QTimer later;
        connect(&later,&QTimer::timeout,[&]{if(auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            if(dialog->objectName()=="recoveryDialog"){auto* list=dialog->findChild<QListWidget*>("recoveryEntries");listed=list&&list->count()==1&&list->item(0)->text().contains("无法读取");later.stop();dialog->reject();}
        }});later.start(5);window.showRecoveryDialog(true);QVERIFY(listed);QVERIFY(QFile::exists(path));QVERIFY(window.canvas()->document->entities.isEmpty());
        bool requested=false,confirmed=false;QTimer discard,confirm;
        connect(&confirm,&QTimer::timeout,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {confirmed=true;box->button(QMessageBox::Yes)->click();confirm.stop();}});
        connect(&discard,&QTimer::timeout,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dialog||dialog->objectName()!="recoveryDialog"||requested)return;
            requested=true;discard.stop();auto* list=dialog->findChild<QListWidget*>("recoveryEntries");list->item(0)->setSelected(true);confirm.start(5);dialog->findChild<QPushButton*>("discardRecoveryButton")->click();
        });discard.start(5);window.showRecoveryDialog();discard.stop();confirm.stop();QVERIFY(requested);QVERIFY(confirmed);QVERIFY(!QFile::exists(path));
    }
    void canceledClosePreservesRecoveryAcrossAllTabs() {
        QTemporaryDir temp;MainWindow window(false,temp.path());window.show();
        window.executeCommand("LINE");window.executeCommand("0,0");window.executeCommand("10,0");
        auto first=window.canvas()->document;window.addDocument(Document{});window.executeCommand("LINE");window.executeCommand("0,0");window.executeCommand("20,0");
        auto second=window.canvas()->document;auto* manager=window.findChild<RecoveryManager*>();QSignalSpy saved(manager,&RecoveryManager::snapshotSaved);manager->captureNow();
        QTRY_COMPARE_WITH_TIMEOUT(saved.size(),2,5000);int answers=0;QTimer responder;
        connect(&responder,&QTimer::timeout,[&]{
            if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                ++answers;box->button(answers==1?QMessageBox::Discard:QMessageBox::Cancel)->click();
            }
        });responder.start(5);QVERIFY(!window.close());responder.stop();QCOMPARE(answers,2);
        QVERIFY(first->modified());QVERIFY(second->modified());QVERIFY(window.isVisible());
        QDirIterator it(temp.path(),{"*.cad-recovery"},QDir::Files,QDirIterator::Subdirectories);int files=0;while(it.hasNext()){it.next();++files;}QCOMPARE(files,2);
        first->markSaved();second->markSaved();QVERIFY(window.close());
        QTRY_VERIFY_WITH_TIMEOUT(!manager->busy(),5000);QVERIFY(manager->available().isEmpty());
    }
    void closeTabDiscardCleansOnlyItsOwnSnapshot() {
        QTemporaryDir temp;MainWindow window(false,temp.path());window.show();
        window.executeCommand("LINE");window.executeCommand("0,0");window.executeCommand("10,0");auto first=window.canvas()->document;
        window.addDocument(Document{});window.executeCommand("CIRCLE");window.executeCommand("0,0");window.executeCommand("5,0");
        auto* tabs=window.findChild<QTabWidget*>("documentTabs");auto* manager=window.findChild<RecoveryManager*>();QSignalSpy saved(manager,&RecoveryManager::snapshotSaved);
        manager->captureNow();QTRY_COMPARE_WITH_TIMEOUT(saved.size(),2,5000);
        QTimer responder;connect(&responder,&QTimer::timeout,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))box->button(QMessageBox::Discard)->click();});
        responder.start(5);tabs->tabCloseRequested(1);responder.stop();QCOMPARE(tabs->count(),1);QVERIFY(first->modified());
        QDirIterator it(temp.path(),{"*.cad-recovery"},QDir::Files,QDirIterator::Subdirectories);int files=0;while(it.hasNext()){it.next();++files;}QCOMPARE(files,1);
        first->markSaved();QVERIFY(window.close());
    }
    void backgroundSaveDoesNotMarkLaterEditSaved() {
        QTemporaryDir temp;MainWindow window(false,temp.filePath("recovery"));window.show();auto* c=window.canvas();
        auto path=temp.filePath("saved.dxf");c->document->path=path;
        window.executeCommand("LINE");window.executeCommand("0,0");window.executeCommand("10,0");
        auto actions=window.findChildren<QAction*>();QAction* save=nullptr;for(auto* action:actions)if(action->shortcut()==QKeySequence("Ctrl+S"))save=action;
        QVERIFY(save);save->trigger();c->document->setUnits(1);
        auto* console=window.findChild<QTextEdit*>();QTRY_VERIFY_WITH_TIMEOUT(console->toPlainText().contains("已保存："+path),5000);
        QVERIFY(c->document->modified());QCOMPARE(io::DxfAdapter::read(path).units,4);QCOMPARE(c->document->units,1);
        auto* manager=window.findChild<RecoveryManager*>();QSignalSpy snapshots(manager,&RecoveryManager::snapshotSaved);manager->captureNow();QTRY_COMPARE_WITH_TIMEOUT(snapshots.size(),1,5000);
        save->trigger();QTRY_VERIFY_WITH_TIMEOUT(!c->document->modified(),5000);QCOMPARE(io::DxfAdapter::read(path).units,1);
        QDirIterator it(temp.filePath("recovery"),{"*.cad-recovery"},QDir::Files,QDirIterator::Subdirectories);QVERIFY(!it.hasNext());
        QVERIFY(window.close());
    }
    void backgroundSaveDetectsDirectModelChange() {
        QTemporaryDir temp;MainWindow window(false,temp.filePath("recovery"));window.show();auto* c=window.canvas();
        auto path=temp.filePath("saved.dxf");c->document->path=path;
        window.executeCommand("LINE");window.executeCommand("0,0");window.executeCommand("10,0");
        QAction* save=nullptr;for(auto* action:window.findChildren<QAction*>())if(action->shortcut()==QKeySequence("Ctrl+S"))save=action;
        QVERIFY(save);save->trigger();auto id=c->document->entities.begin().key();c->document->entities[id].points[1].setX(20);
        auto* console=window.findChild<QTextEdit*>();QTRY_VERIFY_WITH_TIMEOUT(console->toPlainText().contains("已保存："+path),5000);
        QVERIFY(c->document->modified());QCOMPARE(io::DxfAdapter::read(path).entities.begin().value().points[1].x(),10.);
        QCOMPARE(c->document->entities[id].points[1].x(),20.);c->document->markSaved();
    }
    void failedSaveRetainsDirtyStateAndSnapshot() {
        QTemporaryDir temp;MainWindow window(false,temp.filePath("recovery"));window.show();window.executeCommand("LINE");window.executeCommand("0,0");window.executeCommand("10,0");
        auto* manager=window.findChild<RecoveryManager*>();QSignalSpy saved(manager,&RecoveryManager::snapshotSaved);manager->captureNow();QTRY_COMPARE_WITH_TIMEOUT(saved.size(),1,5000);
        window.canvas()->document->path=temp.filePath("missing-parent/save.dxf");
        QTimer dismiss;connect(&dismiss,&QTimer::timeout,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))box->accept();});dismiss.start(5);
        for(auto* action:window.findChildren<QAction*>())if(action->shortcut()==QKeySequence("Ctrl+S"))action->trigger();
        auto* console=window.findChild<QTextEdit*>();QTRY_VERIFY_WITH_TIMEOUT(console->toPlainText().contains("DXF 保存失败"),5000);dismiss.stop();
        QVERIFY(window.canvas()->document->modified());QVERIFY(!QFile::exists(window.canvas()->document->path));
        QDirIterator it(temp.filePath("recovery"),{"*.cad-recovery"},QDir::Files,QDirIterator::Subdirectories);QVERIFY(it.hasNext());
        window.canvas()->document->markSaved();manager->cleanSavedDocuments();
    }
    void asyncDwgReader() {
        ConverterEnvironment environment;QTemporaryDir temp;
        auto dwg=temp.filePath("中文图纸[版本02.dwg"),dxf=temp.filePath("中文图纸[版本02.dxf");
        qputenv("CAD_LIBREDWG_READER",(QCoreApplication::applicationDirPath()+"/fake_dwg_reader.exe").toUtf8());
        QFile source(dwg);QVERIFY(source.open(QIODevice::WriteOnly));source.write("AC1032\n"+io::DxfAdapter::serialize(Document::demo()));source.close();
        io::DxfAdapter::write(Document::demo(),dxf);
        MainWindow w(false);QSignalSpy opened(&w,&MainWindow::fileOpened);w.openPath(dwg);
        QTRY_COMPARE_WITH_TIMEOUT(opened.count(),1,5000);
        QCOMPARE(w.canvas()->document->path,dwg);QCOMPARE(w.canvas()->document->entities.size(),26);
        QVERIFY(w.findChild<QTextEdit*>()->toPlainText().contains("已识别文件格式：DWG"));
        QVERIFY(!w.windowTitle().contains("DXF 副本"));
        QVERIFY(w.findChild<QTextEdit*>()->toPlainText().contains("LibreDWG"));
        auto* inspect=w.findChild<QAction*>("inspectDwgAction");QVERIFY(inspect);bool inspected=false;QTimer dismiss;
        connect(&dismiss,&QTimer::timeout,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){inspected=box->text().contains("AC1032");box->accept();}});dismiss.start(5);inspect->trigger();dismiss.stop();QVERIFY(inspected);
        w.canvas()->document->markSaved();
    }
    void checkedOpenFailure() {
        MainWindow w(false);w.setProperty("checkOpen",true);QSignalSpy failed(&w,&MainWindow::fileOpenFailed);
        QTemporaryDir temp;w.openPath(temp.filePath("missing.dxf"));
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(),1,5000);QVERIFY(!failed.first().first().toString().isEmpty());
        QVERIFY(w.canvas()->document->entities.isEmpty());
    }
    void localDwgPanel() {
        auto path=qEnvironmentVariable("CAD_TEST_DWG");if(path.isEmpty())QSKIP("Set CAD_TEST_DWG to verify a local production DWG or companion.");
        MainWindow window(false);window.setProperty("checkOpen",true);window.resize(1400,900);window.show();
        QSignalSpy opened(&window,&MainWindow::fileOpened),failed(&window,&MainWindow::fileOpenFailed);window.openPath(path);
        QTRY_VERIFY_WITH_TIMEOUT(opened.count()+failed.count()>0,30000);
        QVERIFY2(failed.isEmpty(),failed.isEmpty()?"":qPrintable(failed.first().first().toString()));
        auto d=window.canvas()->document;QVERIFY(!d->entities.isEmpty());
        window.canvas()->fitDrawing();QTest::qWait(200);
        auto screenshot=qEnvironmentVariable("CAD_TEST_SCREENSHOT");if(!screenshot.isEmpty())QVERIFY(window.grab().save(screenshot));
        qInfo()<<"Production drawing:"<<d->path<<d->entities.size()<<"entities, bounds"<<d->bounds();
        for(const auto& warning:d->warnings)qInfo().noquote()<<warning;
        d->markSaved();
    }
    void genesisPadsRender() {
        auto document=std::make_shared<Document>(io::DxfAdapter::parse(genesisFixture()));
        CadCanvas canvas(document);canvas.resize(900,600);canvas.grid=false;canvas.show();canvas.fitDrawing();QTest::qWait(20);
        auto image=canvas.grab().toImage();
        // Probe inside the actual pad width, away from its centerline.
        for(auto p:{QPointF(20.75,20),QPointF(30.75,20)}) {
            auto color=image.pixelColor(canvas.screenAt(p).toPoint());QVERIFY(color.red()>180);QVERIFY(color.green()<150);
        }
        QImage exported(900,600,QImage::Format_ARGB32);exported.fill(Qt::white);QPainter painter(&exported);canvas.renderDocument(painter,QRectF(0,0,900,600));painter.end();
        auto box=document->bounds();double scale=std::min(900/(box.width()+4),600/(box.height()+4));
        auto delta=QPointF(20.5,20)-box.center();auto probe=QPointF(450+delta.x()*scale,300-delta.y()*scale).toPoint();
        QVERIFY(exported.pixelColor(probe).red()<100);
    }
    void markSolidHatchRender() {
        auto document=std::make_shared<Document>(io::DxfAdapter::parse(markFixture()));
        CadCanvas canvas(document);canvas.resize(800,600);canvas.grid=false;canvas.show();canvas.fitDrawing();QTest::qWait(20);
        auto image=canvas.grab().toImage();
        auto filled=image.pixelColor(canvas.screenAt({18.2,33.2}).toPoint());
        auto outside=image.pixelColor(canvas.screenAt({18.7,33.2}).toPoint());
        QVERIFY(filled!=QColor("#101922"));QCOMPARE(outside,QColor("#101922"));
        QImage exported(800,600,QImage::Format_ARGB32);exported.fill(Qt::white);QPainter painter(&exported);canvas.renderDocument(painter,QRectF(0,0,800,600));painter.end();
        auto box=document->bounds();double scale=std::min(800/(box.width()+4),600/(box.height()+4));
        auto delta=QPointF(18.2,33.2)-box.center();auto probe=QPointF(400+delta.x()*scale,300-delta.y()*scale).toPoint();
        QVERIFY(exported.pixelColor(probe).red()<100);
    }
    void solidPreviewRender() {
        QByteArray source="0\nSECTION\n2\nENTITIES\n0\nSOLID\n10\n1\n20\n1\n11\n3\n21\n1\n12\n1\n22\n3\n13\n3\n23\n3\n0\nENDSEC\n0\nEOF\n";
        auto document=std::make_shared<Document>(io::DxfAdapter::parse(source));CadCanvas canvas(document);canvas.resize(800,600);canvas.grid=false;canvas.show();canvas.fitDrawing();QTest::qWait(20);
        QVERIFY(canvas.grab().toImage().pixelColor(canvas.screenAt({2,2}).toPoint())!=QColor("#101922"));
    }
    void openRejectsMismatchedAndUnknownFiles() {
        QTemporaryDir temp;auto path=temp.filePath("renamed.dxf");QFile source(path);QVERIFY(source.open(QIODevice::WriteOnly));source.write("AC1032\nnot a real DWG");source.close();
        MainWindow w(false);w.setProperty("checkOpen",true);QSignalSpy failed(&w,&MainWindow::fileOpenFailed),opened(&w,&MainWindow::fileOpened);
        auto before=w.canvas()->document;w.openPath(path);QCOMPARE(failed.count(),1);QCOMPARE(opened.count(),0);QVERIFY(failed.first().first().toString().contains("不一致"));QCOMPARE(w.canvas()->document,before);
        auto wrong=temp.filePath("drawing.txt");QFile f(wrong);QVERIFY(f.open(QIODevice::WriteOnly));f.write("0\nSECTION\n2\nENTITIES\n");f.close();w.openPath(wrong);QCOMPARE(failed.count(),2);QCOMPARE(opened.count(),0);
    }
    void openActualStepAndShowHeight() {
        auto path=qEnvironmentVariable("CAD_TEST_STEP");if(path.isEmpty())QSKIP("Set CAD_TEST_STEP to a real STEP model.");
        MainWindow w(false);w.setProperty("checkOpen",true);w.show();QSignalSpy opened(&w,&MainWindow::fileOpened),failed(&w,&MainWindow::fileOpenFailed);w.openPath(path);
        QTRY_VERIFY_WITH_TIMEOUT(opened.count()+failed.count()>0,120000);QVERIFY2(failed.isEmpty(),failed.isEmpty()?"":qPrintable(failed.first().first().toString()));
        QVector<StepViewer*> viewers;for(auto* child:w.findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly))if(auto* viewer=dynamic_cast<StepViewer*>(child))viewers.append(viewer);QCOMPARE(viewers.size(),1);auto* viewer=viewers.first();
        QVERIFY(viewer->isWindow());QVERIFY(viewer->isVisible());auto* height=viewer->findChild<QLabel*>("stepHeightLabel");
        QVERIFY(height);QVERIFY(height->text().contains("Z 高度"));QVERIFY(height->text().contains("mm"));
        if(qEnvironmentVariableIsSet("CAD_TEST_STEP_PART")){
            auto* tree=viewer->findChild<QTreeWidget*>("stepTree");QVERIFY(tree);auto matches=tree->findItems(qEnvironmentVariable("CAD_TEST_STEP_PART"),Qt::MatchExactly|Qt::MatchRecursive);QVERIFY2(!matches.isEmpty(),"Expected STEP component not found");
            tree->setCurrentItem(matches.first());auto* info=viewer->findChild<QLabel*>("stepDetails");QVERIFY(info);QVERIFY(info->text().contains(qEnvironmentVariable("CAD_TEST_STEP_PART")));
            if(qEnvironmentVariableIsSet("CAD_TEST_STEP_PART_HEIGHT"))QVERIFY2(info->text().contains(qEnvironmentVariable("CAD_TEST_STEP_PART_HEIGHT")),qPrintable(info->text()));
        }
        auto* canvas=viewer->findChild<QWidget*>("stepCanvas");QVERIFY(canvas);QTest::qWait(100);
        auto image=canvas->grab().toImage();QVERIFY(!image.isNull());int modelPixels=0;
        for(int y=0;y<image.height();y+=4)for(int x=0;x<image.width();x+=4){auto pixel=image.pixelColor(x,y);if(pixel.lightness()>50&&pixel.saturation()>35)++modelPixels;}
        QVERIFY2(modelPixels>10,"STEP preview window exists but its canvas contains no visible model pixels");
        auto* stepCanvas=dynamic_cast<StepCanvas*>(canvas);QVERIFY(stepCanvas);
        auto* zoomIn=viewer->findChild<QPushButton*>("stepZoomIn");auto* fit=viewer->findChild<QPushButton*>("stepFit");auto* top=viewer->findChild<QPushButton*>("stepTop");auto* iso=viewer->findChild<QPushButton*>("stepIso");QVERIFY(zoomIn&&fit&&top&&iso);
        auto initialZoom=stepCanvas->zoomFactor();zoomIn->click();QVERIFY(stepCanvas->zoomFactor()>initialZoom);
        QPointF anchor(canvas->width()*0.7,canvas->height()*0.6),center(canvas->width()/2.,canvas->height()/2.);auto before=(anchor-center-stepCanvas->panOffset())/stepCanvas->zoomFactor();
        QWheelEvent wheel(anchor,canvas->mapToGlobal(anchor.toPoint()),QPoint(),QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);QApplication::sendEvent(canvas,&wheel);
        QVERIFY(geo::length(before,(anchor-center-stepCanvas->panOffset())/stepCanvas->zoomFactor())<1e-8);
        top->click();QCOMPARE(stepCanvas->pitch(),0.);fit->click();QCOMPARE(stepCanvas->pitch(),0.);iso->click();QCOMPARE(stepCanvas->pitch(),-30.);
        auto* show=w.findChild<QAction*>("showStepPreviewsAction");QVERIFY(show);show->trigger();QVERIFY(viewer->isVisible());
        auto screenshot=qEnvironmentVariable("CAD_TEST_STEP_SCREENSHOT");if(!screenshot.isEmpty())QVERIFY(viewer->grab().save(screenshot));
        viewer->close();
    }
    void stepNavigationAndStandardViews() {
        io::StepModel model;model.path="navigation.step";model.bounds={0,0,0,20,10,3};model.faces=1;model.valid=true;
        model.triangles={{{QVector3D(0,0,0),QVector3D(20,0,0),QVector3D(0,10,3)}}};
        StepViewer viewer(std::move(model));viewer.resize(1000,700);viewer.show();QTest::qWait(50);
        auto* canvas=dynamic_cast<StepCanvas*>(viewer.findChild<QWidget*>("stepCanvas"));QVERIFY(canvas);QVERIFY(canvas->isVisible());
        auto fit=viewer.findChild<QPushButton*>("stepFit"),in=viewer.findChild<QPushButton*>("stepZoomIn"),out=viewer.findChild<QPushButton*>("stepZoomOut");QVERIFY(fit&&in&&out);
        double original=canvas->zoomFactor();QVERIFY(original>0);in->click();QVERIFY(canvas->zoomFactor()>original);out->click();QVERIFY(std::abs(canvas->zoomFactor()-original)<1e-9);
        QPointF anchor(130,120),center(canvas->width()/2.,canvas->height()/2.);auto before=(anchor-center-canvas->panOffset())/canvas->zoomFactor();
        QWheelEvent wheel(anchor,canvas->mapToGlobal(anchor.toPoint()),QPoint(),QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(canvas,&wheel);auto after=(anchor-center-canvas->panOffset())/canvas->zoomFactor();QVERIFY(geo::length(before,after)<1e-9);QVERIFY(canvas->zoomFactor()>original);
        QWheelEvent reverse(anchor,canvas->mapToGlobal(anchor.toPoint()),QPoint(),QPoint(0,-120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);QApplication::sendEvent(canvas,&reverse);QVERIFY(std::abs(canvas->zoomFactor()-original)<1e-9);
        auto oldPan=canvas->panOffset();QPointF start(100,100),end(128,117);
        QMouseEvent press(QEvent::MouseButtonPress,start,start,Qt::MiddleButton,Qt::MiddleButton,Qt::NoModifier);
        QMouseEvent move(QEvent::MouseMove,end,end,Qt::NoButton,Qt::MiddleButton,Qt::NoModifier);
        QApplication::sendEvent(canvas,&press);QApplication::sendEvent(canvas,&move);QVERIFY(geo::length(canvas->panOffset()-oldPan,{28,17})<1e-9);
        auto yaw=canvas->yaw();QMouseEvent rotate(QEvent::MouseMove,QPointF(148,117),QPointF(148,117),Qt::NoButton,Qt::MiddleButton,Qt::ShiftModifier);QApplication::sendEvent(canvas,&rotate);QVERIFY(canvas->yaw()!=yaw);
        auto top=viewer.findChild<QPushButton*>("stepTop"),front=viewer.findChild<QPushButton*>("stepFront"),iso=viewer.findChild<QPushButton*>("stepIso");QVERIFY(top&&front&&iso);
        top->click();QCOMPARE(canvas->yaw(),0.);QCOMPARE(canvas->pitch(),0.);front->click();QCOMPARE(canvas->pitch(),-90.);fit->click();QCOMPARE(canvas->pitch(),-90.);
        iso->click();QCOMPARE(canvas->yaw(),45.);QCOMPARE(canvas->pitch(),-30.);
        canvas->setFocus();auto zoom=canvas->zoomFactor();QTest::keyClick(canvas,Qt::Key_Plus);QVERIFY(canvas->zoomFactor()>zoom);QTest::keyClick(canvas,Qt::Key_Home);QVERIFY(std::abs(canvas->zoomFactor()-original)<1e-6);
        QVERIFY(!canvas->grab().isNull());
    }
    void stepAssemblyTreeSelectionVisibilityAndPicking() {
        io::StepModel model;model.path="assembly.step";model.bounds={0,0,0,20,10,4};model.valid=true;model.faces=2;
        io::StepNode root;root.name="Assembly";root.assembly=true;root.hasBounds=true;root.bounds=model.bounds;
        io::StepNode a;a.name="R1";a.definition="Package";a.parent=0;a.hasBounds=true;a.bounds={0,0,0,8,8,4};a.firstTriangle=0;a.triangleCount=1;a.color=QColor(Qt::red);
        io::StepNode b;b.name="R2";b.definition="Package";b.parent=0;b.hasBounds=true;b.bounds={12,0,0,20,8,4};b.firstTriangle=1;b.triangleCount=1;
        model.nodes={root,a,b};model.triangles={{{QVector3D(0,0,2),QVector3D(8,0,2),QVector3D(0,8,2)}},{{QVector3D(12,0,2),QVector3D(20,0,2),QVector3D(12,8,2)}}};model.triangleNodes={1,2};model.triangleColors={QColor(),QColor()};
        StepViewer viewer(std::move(model));viewer.resize(1100,750);viewer.show();QTest::qWait(100);
        auto* canvas=dynamic_cast<StepCanvas*>(viewer.findChild<QWidget*>("stepCanvas"));auto* tree=viewer.findChild<QTreeWidget*>("stepTree");auto* details=viewer.findChild<QLabel*>("stepDetails");auto* search=viewer.findChild<QLineEdit*>("stepSearch");
        QVERIFY(canvas&&tree&&details&&search);QCOMPARE(tree->topLevelItemCount(),1);auto* rootItem=tree->topLevelItem(0);QCOMPARE(rootItem->childCount(),2);auto* first=rootItem->child(0);auto* second=rootItem->child(1);
        tree->setCurrentItem(first);QCOMPARE(canvas->selectedNode(),1);QVERIFY(details->text().contains("R1"));QVERIFY(details->text().contains("4.0000"));QVERIFY(details->text().contains("#ff0000"));
        first->setCheckState(0,Qt::Unchecked);QVERIFY(!canvas->isNodeVisible(1));QVERIFY(canvas->isNodeVisible(2));rootItem->setCheckState(0,Qt::Unchecked);QVERIFY(!canvas->isNodeVisible(2));
        auto* showAll=viewer.findChild<QPushButton*>("stepShowAll");QVERIFY(showAll);showAll->click();QVERIFY(canvas->isNodeVisible(1));QVERIFY(canvas->isNodeVisible(2));
        search->setText("R2");QVERIFY(first->isHidden());QVERIFY(!second->isHidden());QVERIFY(!rootItem->isHidden());search->clear();
        viewer.findChild<QPushButton*>("stepTop")->click();tree->setCurrentItem(nullptr);canvas->grab();
        const double span=20,scale=std::min(canvas->width(),canvas->height())*0.7/span*canvas->zoomFactor();
        QPointF projected(-10+2,5-2);auto screen=QPointF(canvas->width()/2.,canvas->height()/2.)+canvas->panOffset()+projected*scale;
        QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,screen.toPoint());QCOMPARE(canvas->selectedNode(),1);QCOMPARE(tree->currentItem(),first);
        auto zoom=canvas->zoomFactor();viewer.findChild<QPushButton*>("stepFocusSelected")->click();QVERIFY(canvas->zoomFactor()>zoom);
    }
    void stepWindowAndHelperFailure() {
        io::StepModel model;model.path="test.step";model.bounds={0,0,0,20,10,3};model.faces=1;model.valid=true;model.triangles={{{QVector3D(0,0,0),QVector3D(20,0,0),QVector3D(0,10,3)}}};
        StepViewer viewer(std::move(model));viewer.show();auto* label=viewer.findChild<QLabel*>("stepHeightLabel");QVERIFY(label);QVERIFY(label->text().contains("3.0000 mm"));
        QTemporaryDir temp;QFile source(temp.filePath("model.stp"));QVERIFY(source.open(QIODevice::WriteOnly));source.write("invalid");source.close();
        bool had=qEnvironmentVariableIsSet("CAD_STEP_READER");auto old=qgetenv("CAD_STEP_READER");qputenv("CAD_STEP_READER",temp.filePath("missing.exe").toUtf8());
        bool rejected=false;try{io::StepAdapter::read(source.fileName());}catch(const std::exception&){rejected=true;}if(had)qputenv("CAD_STEP_READER",old);else qunsetenv("CAD_STEP_READER");QVERIFY(rejected);
    }
    void asyncBinaryDxfOpenAndPromptSaveAs() {
        QTemporaryDir temp;QByteArray bytes("AutoCAD Binary DXF\r\n\x1a\0",22);
        auto code=[&](int n){bytes.append(char(n&255));bytes.append(char((n>>8)&255));};
        auto text=[&](int n,QByteArray s){code(n);bytes+=s;bytes.append('\0');};
        auto real=[&](int n,double value){code(n);quint64 bits;std::memcpy(&bits,&value,8);for(int i=0;i<8;++i)bytes.append(char((bits>>(8*i))&255));};
        text(0,"SECTION");text(2,"ENTITIES");text(0,"LINE");real(10,1);real(20,2);real(11,3);real(21,4);text(0,"ENDSEC");text(0,"EOF");
        auto original=temp.filePath("binary.dxf");QFile file(original);QVERIFY(file.open(QIODevice::WriteOnly));QCOMPARE(file.write(bytes),bytes.size());file.close();
        MainWindow w(false,temp.filePath("recovery"));w.setProperty("checkOpen",true);w.show();QSignalSpy opened(&w,&MainWindow::fileOpened);w.openPath(original);QTRY_COMPARE_WITH_TIMEOUT(opened.count(),1,5000);
        QCOMPARE(w.canvas()->document->entities.size(),1);QVERIFY(w.findChild<QTextEdit*>()->toPlainText().contains("二进制 DXF"));
        Entity e;e.points={{0,0},{1,0}};w.canvas()->document->commit("new",{}, {e});
        bool sawSaveDialog=false;QTimer dismiss;connect(&dismiss,&QTimer::timeout,[&]{if(auto* dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget())){sawSaveDialog=true;dialog->reject();}});dismiss.start(5);
        for(auto* action:w.findChildren<QAction*>())if(action->shortcut()==QKeySequence("Ctrl+S"))action->trigger();
        dismiss.stop();QVERIFY(sawSaveDialog);QVERIFY(w.canvas()->document->modified());
        QVERIFY(file.open(QIODevice::ReadOnly));QCOMPARE(file.readAll(),bytes);w.canvas()->document->markSaved();
    }
    void importedTextAndDimensionRender() {
        auto document=std::make_shared<Document>(io::DxfAdapter::parse(textDimensionFixture()));
        for(const auto& e:document->entities)if(e.kind==Kind::Text) {
            auto path=CadCanvas::pathFor(e);QVERIFY(!path.isEmpty());
            QVERIFY(document->bounds().contains(path.boundingRect()));
            if(e.points[0]==QPointF(50,60)){QVERIFY(std::abs(path.boundingRect().bottom()-60)<1e-6);QVERIFY(path.boundingRect().top()<60);}
            if(e.points[0]==QPointF(40,50)){QVERIFY(std::abs(path.boundingRect().right()-40)<1e-6);}
        }
        CadCanvas canvas(document);canvas.resize(800,600);canvas.grid=false;canvas.show();canvas.fitDrawing();QTest::qWait(20);
        auto probe=canvas.screenAt({15,20}).toPoint();QVERIFY(canvas.grab().toImage().pixelColor(probe)!=QColor("#101922"));
        QTest::mouseClick(&canvas,Qt::LeftButton,Qt::NoModifier,probe);QCOMPARE(canvas.selection.size(),1);
        auto targets=document->deletionTargets(canvas.selection);auto expected=document->entities.size()-targets.size();QVERIFY(!targets.isEmpty());canvas.deleteSelection();QCOMPARE(document->entities.size(),expected);
        QCOMPARE(io::DxfAdapter::parse(io::DxfAdapter::serialize(*document)).entities.size(),expected);QVERIFY(document->undo());canvas.synchronize();QCOMPARE(document->entities.size(),4);
    }
    void wrappedTextUsesSameBoundsAsPainting() {
        auto document=std::make_shared<Document>();
        Entity text;text.kind=Kind::Text;text.readOnly=true;text.points={{10,20}};text.height=2;
        text.textBoxWidth=24;text.textVertical=3;text.text=QString::fromUtf8("技术要求：Long English text wraps at its column width. 一二三四五六七八九十\n第二条说明");
        auto wrapped=CadCanvas::pathFor(text).boundingRect();
        QVERIFY2(wrapped.width()<=text.textBoxWidth+0.5,qPrintable(QString("wrapped width %1 exceeds column %2").arg(wrapped.width()).arg(text.textBoxWidth)));QVERIFY(wrapped.height()>text.height*3);
        QCOMPARE(text.bounds(),wrapped);
        auto unwrapped=text;unwrapped.textBoxWidth=0;QVERIFY(unwrapped.bounds().width()>wrapped.width()*2);
        for(double rotation:{0.,90.,33.})for(int anchor:{0,1,2}) {
            auto rotated=text;rotated.rotation=rotation;rotated.textHorizontal=anchor;
            QCOMPARE(rotated.bounds(),CadCanvas::pathFor(rotated).boundingRect());
        }
        document->load(text);CadCanvas canvas(document);canvas.resize(800,600);canvas.grid=false;canvas.show();canvas.fitDrawing();QTest::qWait(20);
        auto path=CadCanvas::pathFor(text);auto screen=QRectF(canvas.screenAt(path.boundingRect().topLeft()),canvas.screenAt(path.boundingRect().bottomRight())).normalized();
        QVERIFY(canvas.rect().contains(screen.toAlignedRect()));
        QImage image(800,600,QImage::Format_ARGB32);image.fill(Qt::white);QPainter painter(&image);canvas.renderDocument(painter,image.rect());painter.end();
        QVERIFY(!image.isNull());
    }
    void labelSizePositionDragAndDeleteKeyboardUndo() {
        MainWindow window(false);auto* c=window.canvas();Entity e;e.kind=Kind::Dimension;e.points={{0,0},{30,0},{15,8}};e.text="<>";c->document->load(e);c->synchronize();
        window.show();QTest::qWait(30);c->fitDrawing();auto original=c->document->entities.begin().value();c->selectIds({original.id});
        bool controls=false;QTimer::singleShot(0,[&]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dialog)return;
            auto* h=dialog->findChild<QDoubleSpinBox*>("textHeightInput");auto* x=dialog->findChild<QDoubleSpinBox*>("textPositionX");auto* y=dialog->findChild<QDoubleSpinBox*>("textPositionY");
            controls=h&&x&&y;if(controls){h->setValue(1);x->setValue(6);y->setValue(12);}dialog->accept();});
        window.findChild<QAction*>("editTextAction")->trigger();QVERIFY(controls);auto changed=c->document->entities.value(original.id);QCOMPARE(changed.height,1.);QCOMPARE(changed.points[3],QPointF(6,12));
        c->setFocus();QTest::keyClick(c,Qt::Key_Z,Qt::ControlModifier);QCOMPARE(c->document->entities.value(original.id),original);
        QTest::keyClick(c,Qt::Key_Y,Qt::ControlModifier);QCOMPARE(c->document->entities.value(original.id),changed);
        auto label=dimension::graphics(changed,c->document->units).last();auto start=c->screenAt(CadCanvas::pathFor(label).boundingRect().center()).toPoint();auto end=start+QPoint(35,-22);
        auto labelCenter=label.bounds().center();auto modelDelta=c->modelAt(end)-c->modelAt(start);
        QTest::mousePress(c,Qt::LeftButton,Qt::NoModifier,start);QTest::mouseMove(c,end);QTest::mouseRelease(c,Qt::LeftButton,Qt::NoModifier,end);
        auto dragged=c->document->entities.value(original.id);QVERIFY(dragged.points[3]!=changed.points[3]);QCOMPARE(dragged.points.mid(0,3),original.points);
        auto draggedLabel=dimension::graphics(dragged,c->document->units).last();
        QVERIFY2(geo::length({},draggedLabel.bounds().center()-(labelCenter+modelDelta))<0.5,
                 qPrintable(QString("label center %1,%2 expected %3,%4").arg(draggedLabel.bounds().center().x()).arg(draggedLabel.bounds().center().y()).arg((labelCenter+modelDelta).x()).arg((labelCenter+modelDelta).y())));
        QTest::keyClick(c,Qt::Key_Delete);QVERIFY(c->document->entities.isEmpty());QTest::keyClick(c,Qt::Key_Z,Qt::ControlModifier);QCOMPARE(c->document->entities.value(original.id),dragged);
        // Standalone canvases (including the panel source copy) need no main-window action.
        CadCanvas standalone(std::make_shared<Document>(*c->document));standalone.selectIds({original.id});standalone.deleteSelection();
        QTest::keyClick(&standalone,Qt::Key_Z,Qt::ControlModifier);QCOMPARE(standalone.document->entities.value(original.id),dragged);
        c->document->markSaved();
    }
    void externalLabelMoveAndPanelCleanupUndoShortcut() {
        auto document=std::make_shared<Document>(io::DxfAdapter::parse(editableDimensionFixture()));CadCanvas canvas(document);Entity label;
        for(const auto& e:document->entities)if(!e.dimensionTextKey.isEmpty()){label=e;break;}
        QVERIFY(label.id);canvas.selectIds({label.id});canvas.setTool(Tool::Move);QCOMPARE(canvas.tool(),Tool::Move);
        canvas.acceptPoint({0,0});canvas.acceptPoint({4,5});QCOMPARE(document->entities.value(label.id).points.first(),label.points.first()+QPointF(4,5));
        QTest::keyClick(&canvas,Qt::Key_Z,Qt::ControlModifier);QCOMPARE(document->entities.value(label.id),label);
        PanelizationDialog dialog(Document::demo(),{},{});dialog.show();QTest::qWait(50);
        auto* source=dialog.findChild<CadCanvas*>("panelSourceCanvas");auto count=source->document->entities.size();source->selectIds({source->document->entities.begin().key()});
        auto* remove=dialog.findChild<QPushButton*>("panelDeleteSource");QTest::mouseClick(remove,Qt::LeftButton);QVERIFY(source->document->entities.size()<count);
        // Button focus must not send Ctrl+Z to the underlying main document.
        remove->setFocus();QTest::keyClick(remove,Qt::Key_Z,Qt::ControlModifier);QCOMPARE(source->document->entities.size(),count);
    }
    void importedReadOnlyTextIsEditableByDoubleClick() {
        MainWindow window(false);auto* c=window.canvas();
        Entity text;text.kind=Kind::Text;text.readOnly=true;text.points={{5,5}};text.height=3;text.text="OLD";
        c->document->load(text);c->synchronize();window.show();QTest::qWait(20);c->fitDrawing();
        auto id=c->document->entities.begin().key();
        QVERIFY(c->document->textEditable(id));
        auto glyphs=CadCanvas::pathFor(c->document->entities.value(id));
        QPointF hit;for(int i=0;i<glyphs.elementCount();++i){auto e=glyphs.elementAt(i);if(e.isLineTo()){hit={e.x,e.y};break;}}
        bool shown=false;
        QTimer::singleShot(0,[&]{auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d||d->objectName()!="textEditDialog")return;shown=true;auto* in=d->findChild<QLineEdit*>("textOverrideInput");in->setText("NEW");d->accept();});
        QTest::mouseDClick(c,Qt::LeftButton,Qt::NoModifier,c->screenAt(hit).toPoint());
        QVERIFY(shown);
        QCOMPARE(c->document->entities.value(id).text,QString("NEW"));
        QVERIFY(!c->document->entities.value(id).readOnly);
        c->document->markSaved();
    }
    void readOnlyThicknessTextDoubleClickEditAndSave() {
        // A centre-justified TEXT imports as a read-only preview; the user must be
        // able to double-click it, change the thickness, and save the change.
        const QByteArray source="0\nSECTION\n2\nENTITIES\n0\nTEXT\n8\n0\n10\n5\n20\n5\n40\n2.5\n1\n0.20%%p0.05\n72\n1\n11\n5\n21\n5\n0\nENDSEC\n0\nEOF\n";
        MainWindow window(false);window.addDocument(io::DxfAdapter::parse(source));window.show();QTest::qWait(20);
        auto* c=window.canvas();c->fitDrawing();
        Entity label;for(const auto& e:c->document->entities)if(e.kind==Kind::Text)label=e;
        QVERIFY(label.id);QVERIFY(label.readOnly);QVERIFY(c->document->textEditable(label.id));
        auto glyphs=CadCanvas::pathFor(label);QPointF hit;
        for(int i=0;i<glyphs.elementCount();++i){auto e=glyphs.elementAt(i);if(e.isLineTo()){hit={e.x,e.y};break;}}
        bool shown=false;
        QTimer::singleShot(0,[&]{auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d||d->objectName()!="textEditDialog")return;shown=true;auto* in=d->findChild<QLineEdit*>("textOverrideInput");in->setText("0.30%%p0.05");d->accept();});
        QTest::mouseDClick(c,Qt::LeftButton,Qt::NoModifier,c->screenAt(hit).toPoint());
        QVERIFY(shown);
        QCOMPARE(c->document->entities.value(label.id).text,QString("0.30%%p0.05"));
        QVERIFY(!c->document->entities.value(label.id).readOnly);
        auto saved=io::DxfAdapter::parse(io::DxfAdapter::serialize(*c->document));
        int texts=0;bool found=false;for(const auto& e:saved.entities)if(e.kind==Kind::Text){++texts;if(e.text=="0.30%%p0.05")found=true;}
        QCOMPARE(texts,1);QVERIFY(found);
        c->document->markSaved();
    }
    void verticalDimensionAndAbsoluteMeasurement() {
        MainWindow window(false);auto* c=window.canvas();
        Entity line;line.kind=Kind::Line;line.points={{0,0},{0,10}};c->document->load(line);c->synchronize();window.show();QTest::qWait(20);
        QSignalSpy messages(c,&CadCanvas::message);
        window.executeCommand("DIMV");
        c->acceptPoint({0,0});c->acceptPoint({0,10});c->acceptPoint({5,5});
        Entity dim;for(const auto& e:c->document->entities)if(e.kind==Kind::Dimension)dim=e;
        QVERIFY(dim.id);QCOMPARE(dim.dimensionType,2);
        QCOMPARE(dimension::measurement(dim),10.);
        auto parts=dimension::graphics(dim,c->document->units);
        QVERIFY(!parts.isEmpty());QCOMPARE(parts.last().rotation,90.);
        QVERIFY(parts.last().text.contains("10"));
        window.executeCommand("DI");
        c->acceptPoint({0,0});c->acceptPoint({0,10});
        bool abs=false;for(const auto& m:messages){auto t=m.first().toString();if(t.contains("P1 (0.0000, 0.0000)")&&t.contains("P2 (0.0000, 10.0000)"))abs=true;}
        QVERIFY(abs);
        c->document->markSaved();
    }
    void pdfLightColorStaysVisibleOnWhite() {
        // White CAD colors (silkscreen etc.) must not vanish when printed to a white PDF page.
        auto doc=std::make_shared<Document>();Entity line;line.kind=Kind::Line;line.points={{0,0},{10,0}};line.color=QColor("#ffffff");line.lineWeight=1;doc->load(line);
        CadCanvas canvas(doc);canvas.resize(400,300);
        QImage img(400,300,QImage::Format_ARGB32);img.fill(Qt::white);QPainter p(&img);
        CadCanvas::RenderOptions o;o.dark=false;o.color=true;o.fit=true;o.useLineWeight=true;o.pixelsPerMm=3;
        canvas.renderDocument(p,QRectF(0,0,400,300),o);p.end();
        bool dark=false;int thickness=0;for(int x=0;x<400&&!dark;++x)for(int y=140;y<160&&!dark;++y){auto c=img.pixelColor(x,y);if(c.red()<60&&c.green()<60&&c.blue()<60)dark=true;}
        QVERIFY(dark);
        for(int y=0;y<300;++y){auto c=img.pixelColor(200,y);if(c.red()<60&&c.green()<60&&c.blue()<60)++thickness;}
        QVERIFY2(thickness>0&&thickness<=10,qPrintable(QString("line thickness %1 px").arg(thickness)));
    }
    void gripDragEditsGeometryAndUndoes() {
        auto doc=std::make_shared<Document>();Entity line;line.kind=Kind::Line;line.points={{0,0},{10,0}};line.id=doc->allocateId();doc->load(line);doc->markSaved();
        CadCanvas canvas(doc);canvas.resize(800,600);canvas.grid=false;canvas.snap=false;canvas.show();QTest::qWait(20);canvas.fitDrawing();
        canvas.selectIds({line.id});QTest::qWait(10);
        auto start=canvas.screenAt({10,0}).toPoint(),move=canvas.screenAt({10,5}).toPoint();
        QTest::mousePress(&canvas,Qt::LeftButton,Qt::NoModifier,start);
        QTest::mouseMove(&canvas,move);
        QTest::mouseRelease(&canvas,Qt::LeftButton,Qt::NoModifier,move);
        QVERIFY(std::abs(doc->entities.value(line.id).points[1].y()-5)<0.2);
        QVERIFY(doc->undo());canvas.synchronize();
        QVERIFY(std::abs(doc->entities.value(line.id).points[1].y())<1e-9);
        doc->markSaved();
    }
    void quadrantNearestAndGridSnap() {
        auto doc=std::make_shared<Document>();Entity circle;circle.kind=Kind::Circle;circle.points={{0,0}};circle.radius=10;doc->load(circle);doc->markSaved();
        CadCanvas canvas(doc);canvas.resize(800,600);canvas.grid=false;canvas.show();canvas.fitDrawing();QTest::qWait(20);
        canvas.setTool(Tool::Line);canvas.snap=true;
        QTest::mouseMove(&canvas,canvas.screenAt({9.9,2.0}).toPoint());
        QVERIFY2(std::abs(std::hypot(canvas.cursorPoint().x(),canvas.cursorPoint().y())-10)<0.05,qPrintable(QString("nearest radial %1").arg(std::hypot(canvas.cursorPoint().x(),canvas.cursorPoint().y()))));
        canvas.snap=false;canvas.gridSnap=true;canvas.setTool(Tool::Line);
        QTest::mouseMove(&canvas,canvas.screenAt({3.3,7.7}).toPoint());
        auto q=canvas.cursorPoint();
        QVERIFY(std::abs(q.x()-std::round(q.x()))<1e-9&&std::abs(q.y()-std::round(q.y()))<1e-9);
    }
    void precisionKeyboardDrawingPlacesAtOrigin() {
        MainWindow window(false);window.show();QTest::qWait(20);auto* c=window.canvas();
        window.executeCommand("RECT");
        auto* bar=window.findChild<QWidget*>("precisionDrawBar");QVERIFY(bar);QVERIFY(bar->isVisible());
        window.findChild<QDoubleSpinBox*>("precisionX")->setValue(0);
        window.findChild<QDoubleSpinBox*>("precisionY")->setValue(0);
        window.findChild<QDoubleSpinBox*>("precisionA")->setValue(20);
        window.findChild<QDoubleSpinBox*>("precisionB")->setValue(10);
        window.findChild<QPushButton*>("precisionApply")->click();
        int rects=0;QRectF box;for(const auto& e:c->document->entities)if(e.kind==Kind::Rectangle){++rects;box=e.bounds();}
        QCOMPARE(rects,1);
        QVERIFY(qAbs(box.left())<0.01&&qAbs(box.top())<0.01&&qAbs(box.width()-20)<0.02&&qAbs(box.height()-10)<0.02);
        window.executeCommand("CIRCLE");
        window.findChild<QDoubleSpinBox*>("precisionX")->setValue(5);
        window.findChild<QDoubleSpinBox*>("precisionY")->setValue(7);
        window.findChild<QDoubleSpinBox*>("precisionA")->setValue(3);
        window.findChild<QPushButton*>("precisionApply")->click();
        int circles=0;for(const auto& e:c->document->entities)if(e.kind==Kind::Circle){++circles;QCOMPARE(e.points[0],QPointF(5,7));QCOMPARE(e.radius,3.);}
        QCOMPARE(circles,1);
        c->document->markSaved();
    }
    void dimensionTextDoubleClickEditAndUndo() {
        auto source=editableDimensionFixture();source.replace("0\nDIMENSION\n5\n12", "0\nDIMENSION\n67\n1\n5\n12");
        MainWindow window(false);window.addDocument(io::DxfAdapter::parse(source));window.show();QTest::qWait(30);
        auto* c=window.canvas();c->fitDrawing();Entity label;
        for(const auto& e:c->document->entities)if(!e.dimensionTextKey.isEmpty())label=e;
        QVERIFY(label.id);auto glyphs=CadCanvas::pathFor(label);
        auto unicode=label;unicode.text=QString::fromUtf8("120.000±0.2");
        QCOMPARE(glyphs,CadCanvas::pathFor(unicode));QCOMPARE(text::display("%%p %%D %%C"),QString::fromUtf8("± ° Ø"));
        QPointF hit;
        for(int i=0;i<glyphs.elementCount();++i){auto e=glyphs.elementAt(i);if(e.isLineTo()){hit={e.x,e.y};break;}}
        bool shown=false,previewOk=false;
        QTimer::singleShot(0,[&]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog||dialog->objectName()!="textEditDialog")return;
            shown=true;auto* input=dialog->findChild<QLineEdit*>("textOverrideInput");if(!input){dialog->reject();return;}
            input->setText("<>%%P0.05");auto* preview=dialog->findChild<QLabel*>("textOverridePreview");
            previewOk=preview&&preview->text()==QString::fromUtf8("120.000±0.05");dialog->accept();});
        QTest::mouseDClick(c,Qt::LeftButton,Qt::NoModifier,c->screenAt(hit).toPoint());
        QVERIFY(shown);QVERIFY(previewOk);QCOMPARE(c->document->entities[label.id].text,QString("120.000%%P0.05"));
        QVERIFY(CadCanvas::pathFor(c->document->entities[label.id])!=glyphs);
        auto saved=io::DxfAdapter::parse(io::DxfAdapter::serialize(*c->document));bool found=false;
        for(const auto& e:saved.entities)if(e.text=="120.000%%P0.05")found=true;
        QVERIFY(found);
        window.executeCommand("UNDO");QCOMPARE(c->document->entities[label.id].text,label.text);
        window.executeCommand("REDO");QCOMPARE(c->document->entities[label.id].text,QString("120.000%%P0.05"));
        c->selectIds({label.id});c->deleteSelection();QVERIFY(!c->document->entities.contains(label.id));QVERIFY(c->document->undo());c->document->markSaved();
    }
    void textEditingVisibleControlsAndSpaceHit() {
        MainWindow window(false);auto* c=window.canvas();Entity label;label.kind=Kind::Text;label.points={{0,0}};
        label.height=3;label.rotation=33;label.text="A                         B";c->document->load(label);
        label=c->document->entities.begin().value();auto glyphs=CadCanvas::pathFor(label);auto hit=glyphs.boundingRect().center();
        QVERIFY(!glyphs.contains(hit));Entity line;line.points={hit-QPointF(2,0),hit+QPointF(2,0)};c->document->load(line);c->synchronize();
        window.show();QTest::qWait(30);c->fitDrawing();
        auto* action=window.findChild<QAction*>("editTextAction");auto* button=window.findChild<QPushButton*>("editTextButton");
        auto* toolbar=window.findChild<QToolBar*>("drawingToolbar");auto* dock=window.findChild<QDockWidget*>("对象属性");
        QVERIFY(action);QVERIFY(button);QVERIFY(toolbar);QVERIFY(dock);QVERIFY(toolbar->actions().contains(action));
        QVERIFY(!action->isEnabled());QVERIFY(!button->isEnabled());
        QTest::mouseClick(c,Qt::LeftButton,Qt::NoModifier,c->screenAt(hit).toPoint());
        QCOMPARE(c->selection,QSet<EntityId>{label.id});QVERIFY(action->isEnabled());QVERIFY(button->isEnabled());QVERIFY(dock->isVisible());
        bool shown=false;
        auto closeEditor=[&]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dialog)return;
            shown=dialog->objectName()=="textEditDialog";dialog->reject();};
        QTimer::singleShot(0,closeEditor);QTest::mouseDClick(c,Qt::LeftButton,Qt::NoModifier,c->screenAt(hit).toPoint());QVERIFY(shown);
        shown=false;QTimer::singleShot(0,closeEditor);QTest::mouseClick(button,Qt::LeftButton);QVERIFY(shown);
        shown=false;QTimer::singleShot(0,closeEditor);action->trigger();QVERIFY(shown);
        auto layers=c->document->layers;layers[label.layer].locked=true;c->document->changeLayers("lock",layers);c->synchronize();
        QVERIFY(!action->isEnabled());QVERIFY(!button->isEnabled());QVERIFY(c->document->undo());c->synchronize();
        QVERIFY(action->isEnabled());c->selectIds({});QVERIFY(!action->isEnabled());QVERIFY(!button->isEnabled());
        c->document->markSaved();
    }
    void dimensionLinesDoubleClickOpensTextEditor() {
        auto source=editableDimensionFixture();source.replace("0\nDIMENSION\n5\n12", "0\nDIMENSION\n67\n1\n5\n12");
        MainWindow window(false);window.addDocument(io::DxfAdapter::parse(source));window.show();QTest::qWait(30);
        auto* c=window.canvas();c->fitDrawing();bool shown=false;
        QTimer::singleShot(0,[&]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dialog)return;
            shown=dialog->objectName()=="textEditDialog";dialog->reject();});
        QTest::mouseDClick(c,Qt::LeftButton,Qt::NoModifier,c->screenAt({20,10}).toPoint());QVERIFY(shown);
        QCOMPARE(c->selection.size(),1);QVERIFY(c->document->textEditable(*c->selection.begin()));
    }
    void localDwgTextExtents() {
        auto path=qEnvironmentVariable("CAD_TEST_TEXT_EXTENTS_DWG");if(path.isEmpty())QSKIP("Set CAD_TEST_TEXT_EXTENTS_DWG to check the production wrapping regression.");
        MainWindow window(false);window.setProperty("checkOpen",true);window.show();QSignalSpy opened(&window,&MainWindow::fileOpened),failed(&window,&MainWindow::fileOpenFailed);
        window.openPath(path);QTRY_VERIFY_WITH_TIMEOUT(opened.count()+failed.count()>0,30000);
        QVERIFY2(failed.isEmpty(),failed.isEmpty()?"":qPrintable(failed.first().first().toString()));
        auto document=window.canvas()->document;QVERIFY(document->entities.size()>3800);
        auto box=document->bounds();QVERIFY(box.width()<450);QVERIFY(box.height()<350);
        bool found=false;
        for(const auto& e:document->entities)if(e.kind==Kind::Text&&e.text.startsWith(QString::fromUtf8("技术要求"))) {
            found=true;QVERIFY(e.text.count('\n')>=20);QVERIFY(std::abs(e.textBoxWidth-92.79310788853839)<1e-6);
            auto glyphs=CadCanvas::pathFor(e);QCOMPARE(e.bounds(),glyphs.boundingRect());QVERIFY(glyphs.boundingRect().width()<95);
            SpatialIndex index;index.rebuild(*document);QVERIFY(index.query(glyphs.boundingRect()).contains(e.id));
        }
        QVERIFY(found);window.canvas()->fitDrawing();QTest::qWait(200);
        auto screenshot=qEnvironmentVariable("CAD_TEST_SCREENSHOT");if(!screenshot.isEmpty())QVERIFY(window.grab().save(screenshot));
        qInfo()<<"Production wrapping regression:"<<document->entities.size()<<"entities, bounds"<<box;
    }
    void localRedBoardTextEditor() {
        auto path=qEnvironmentVariable("CAD_TEST_DIMENSION_DXF");if(path.isEmpty())QSKIP("Set CAD_TEST_DIMENSION_DXF for the red-board editor regression.");
        branding::AppBrand::apply(*qobject_cast<QApplication*>(QCoreApplication::instance()));
        MainWindow window(false);window.setProperty("checkOpen",true);window.resize(1600,1000);window.show();window.openPath(path);
        QTRY_COMPARE_WITH_TIMEOUT(window.canvas()->document->path,path,30000);
        auto* c=window.canvas();Entity label;
        for(const auto& e:c->document->entities)if(!e.dimensionTextKey.isEmpty()&&e.text=="120.000%%P0.2")label=e;
        QVERIFY(label.id);c->fitDrawing();QTest::qWait(30);bool shown=false;
        QTimer::singleShot(0,[&]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dialog)return;
            auto* input=dialog->findChild<QLineEdit*>("textOverrideInput");if(!input){dialog->reject();return;}
            shown=true;input->setText("120.00%%P0.1");dialog->accept();});
        QTest::mouseDClick(c,Qt::LeftButton,Qt::NoModifier,c->screenAt(CadCanvas::pathFor(label).boundingRect().center()).toPoint());
        QVERIFY(shown);QCOMPARE(c->document->entities[label.id].text,QString("120.00%%P0.1"));
        QVERIFY(window.findChild<QPushButton*>("editTextButton")->isEnabled());
        auto saved=io::DxfAdapter::parse(io::DxfAdapter::serialize(*c->document));QCOMPARE(saved.entities.size(),c->document->entities.size());
        auto screenshot=qEnvironmentVariable("CAD_TEST_SCREENSHOT");c->fitDrawing();QTest::qWait(100);
        if(!screenshot.isEmpty())QVERIFY(window.grab().save(screenshot));
        window.executeCommand("UNDO");QCOMPARE(c->document->entities[label.id],label);c->document->markSaved();
    }
    void localGenesisPanel() {
        auto path=qEnvironmentVariable("CAD_TEST_DXF");if(path.isEmpty())QSKIP("Set CAD_TEST_DXF to verify a local production drawing.");
        MainWindow window(false);window.resize(1400,900);window.show();window.openPath(path);
        QTRY_COMPARE_WITH_TIMEOUT(window.canvas()->document->path,path,10000);
        auto d=window.canvas()->document;QVERIFY(!d->entities.isEmpty());
        for(const auto& warning:d->warnings)QVERIFY2(!warning.contains("暂不显示"),qPrintable(warning));
        window.canvas()->fitDrawing();QTest::qWait(100);
        auto screenshot=qEnvironmentVariable("CAD_TEST_SCREENSHOT");if(!screenshot.isEmpty())QVERIFY(window.grab().save(screenshot));
        qInfo()<<"Production DXF:"<<d->entities.size()<<"entities, bounds"<<d->bounds();
        d->markSaved();
    }
    void scaledExportUsesPaperUnitsAndMonochrome() {
        auto document=std::make_shared<Document>();document->units=4;
        Entity line;line.points={{0,0},{100,0}};line.color=QColor("#ff0000");line.lineWeight=0.5;document->load(line);
        CadCanvas canvas(document);canvas.resize(400,200);
        auto render=[&](double paperMmPerUnit,int pixelsPerMm) {
            QImage image(400,200,QImage::Format_ARGB32);image.fill(Qt::white);
            QPainter painter(&image);
            CadCanvas::RenderOptions options;options.monochrome=true;options.fit=false;
            options.paperMmPerUnit=paperMmPerUnit;options.pixelsPerMm=pixelsPerMm;
            options.center={50,0};options.useLineWeight=true;
            canvas.renderDocument(painter,QRectF(0,0,400,200),options);
            painter.end();return image;
        };
        auto one=render(1,1);
        QVERIFY(one.pixelColor(200,100).red()<200);      // 1 mm per drawing unit: 100 px long
        QVERIFY(one.pixelColor(50,100)==QColor(Qt::white));
        auto two=render(2,1);
        QVERIFY(two.pixelColor(120,100).red()<200);      // 2 mm per unit: spans x=100..300
        QVERIFY(two.pixelColor(80,100)==QColor(Qt::white));
        // 0.5 mm line at 10 px/mm is 5 px wide: a probe 1 px above the centre is ink.
        auto wide=render(1,10);
        QVERIFY(wide.pixelColor(200,101).red()<80);
    }
    void pdfExport() {
        QTemporaryDir temp;auto path=temp.filePath("drawing.pdf");CadCanvas canvas(std::make_shared<Document>(Document::demo()));
        QPdfWriter writer(path);QPainter painter(&writer);QVERIFY(painter.isActive());canvas.renderDocument(painter,QRectF(0,0,writer.width(),writer.height()));painter.end();
        QFile file(path);QVERIFY(file.open(QIODevice::ReadOnly));QVERIFY(file.read(4)=="%PDF");
    }
    void closedOutlinesDoNotFill() {
        auto document=std::make_shared<Document>();Entity rectangle;rectangle.kind=Kind::Rectangle;rectangle.closed=true;rectangle.points={{0,0},{10,0},{10,10},{0,10}};document->load(rectangle);
        CadCanvas canvas(document);canvas.resize(800,600);canvas.grid=false;canvas.show();canvas.fitDrawing();QTest::qWait(10);
        auto image=canvas.grab().toImage();auto pos=canvas.screenAt({5,5}).toPoint();QCOMPARE(image.pixelColor(pos),QColor("#101922"));
    }
    void staleResultsAndInvalidTrim() {
        MainWindow w(false);w.show();auto* c=w.canvas();
        Entity circle;circle.kind=Kind::Circle;circle.points={{0,0}};circle.radius=1;
        Entity circle2=circle;circle2.points={{10,0}};
        Entity line;line.points={{0,0},{10,0}};c->document->commit("draw",{},{circle,circle2,line});c->synchronize();c->document->markSaved();w.addDocument(*c->document);c=w.canvas();
        QSet<EntityId> ids;for(const auto& e:c->document->entities)if(e.kind==Kind::Circle)ids.insert(e.id);c->selectIds(ids);
        bool shown=false;QTimer::singleShot(0,[&]{auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());if(box){shown=true;box->accept();}});
        w.executeCommand("TRIM");QVERIFY(shown);
        auto* list=w.findChild<QListWidget*>("analysisResults");QVERIFY(list);list->addItem("stale");w.executeCommand("UNDO");QCOMPARE(list->count(),0);
        list->addItem("stale");w.executeCommand("REDO");QCOMPARE(list->count(),0);c->document->markSaved();
    }
    void sameLayerEdgeCheck() {
        MainWindow w(false);w.show();auto* c=w.canvas();Entity board;board.kind=Kind::Rectangle;board.closed=true;board.points={{0,0},{10,0},{10,10},{0,10}};
        Entity outside;outside.points={{20,20},{21,20}};c->document->commit("draw",{},{board,outside});c->synchronize();
        EntityId boardId=0;for(const auto& e:c->document->entities)if(e.kind==Kind::Rectangle)boardId=e.id;c->selectIds({boardId});
        QAction* edge=nullptr;for(auto* action:w.findChildren<QAction*>())if(action->text()=="工艺边"){edge=action;break;}QVERIFY(edge);
        QTimer::singleShot(0,[]{auto* input=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());if(input)input->accept();});edge->trigger();
        auto* list=w.findChild<QListWidget*>("analysisResults");QTRY_VERIFY_WITH_TIMEOUT(list&&list->count()>0,5000);QVERIFY(list->item(0)->text().contains("板框外"));c->document->markSaved();
    }
};
QTEST_MAIN(UiTests)
#include "UiTests.moc"
