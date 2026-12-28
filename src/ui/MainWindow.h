#pragma once
#include "CadCanvas.h"
#include "engineering/Analysis.h"
#include "plugin/CommandRegistry.h"
#include "plugin/PluginInterface.h"
#include <QMainWindow>
#include <QSettings>
#include <QPointer>
#include <QElapsedTimer>
#include <functional>

class QTabWidget;class QTableWidget;class QComboBox;class QListWidget;class QTextEdit;class QLineEdit;class QLabel;class QAction;class QPushButton;class QDoubleSpinBox;
namespace cad::ai {class AiAssistant;}
namespace cad::ui {
class MeasurePanel;
class RecoveryManager;
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(bool demo=false, QString recoveryDirectory={});
    CadCanvas* canvas() const;
    void addDocument(Document document, QString recoveredFrom={});
    void openPath(QString path);
    void executeCommand(QString text);
    void showStartupTutorial(bool startup=false);
    void showRecoveryDialog(bool startup=false);
signals:
    void fileOpened(QString path);
    void fileOpenFailed(QString message);
protected:
    void closeEvent(QCloseEvent*) override;
    // Drag-and-drop import: dropping .dxf / .dwg / .stp / .step files onto the
    // window opens them through the same path as the File > Open action.
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
private:
    QTabWidget* tabs_;
    QTableWidget *properties_,*layers_;
    QComboBox *currentLayer_,*scope_;
    QListWidget* results_;
    MeasurePanel* measurePanel_=nullptr;
    QTextEdit* console_;
    QLineEdit* command_;
    QLabel *coordinate_,*count_;
    QLabel* snapStatus_=nullptr;
    QLabel* textEditHint_=nullptr;
    QPushButton* textEditButton_=nullptr;
    QAction* editTextAction_=nullptr;
    // Keyboard-driven precise drawing: origin (default 0,0) plus per-tool sizes.
    QWidget* precisionBar_=nullptr;
    QDoubleSpinBox *precX_=nullptr,*precY_=nullptr,*precA_=nullptr,*precB_=nullptr,*precC_=nullptr;
    QLabel *precLabelA_=nullptr,*precLabelB_=nullptr,*precLabelC_=nullptr;
    void updatePrecisionBar();
    void applyPrecision();
    QAction *undo_,*redo_,*snap_,*ortho_,*polar_,*grid_;
    QMap<Tool,QAction*> tools_;
    QSettings settings_{"EngineeringTools","CADWorkbenchNative"};
    bool refreshing_=false;
    int activeJobs_=0;
    QHash<CadCanvas*,int> jobsByCanvas_;
    QHash<CadCanvas*,QByteArray> fileHashes_;
    QHash<CadCanvas*,QString> savingPaths_;
    QSet<QString> openingPaths_;
    RecoveryManager* recovery_=nullptr;
    QHash<CadCanvas*,QString> recoveryIds_;
    bool recoveryFailureWarned_=false;
    QElapsedTimer recoveryCleanTimer_;
    ai::AiAssistant* aiAssistant_=nullptr;
    plugin::CommandRegistry registry_;
    plugin::PluginManager plugins_;
    QMap<QString,bool> layerVisBackup_;
    bool layerIsolated_=false;
    void initExtensions();
    void runSelfTestUi();
    void runScriptUi();
    QAction* action(QString text,std::function<void()> callback,QString shortcut={});
    void buildUi();
    void refresh();
    void refreshProperties();
    void log(QString text);
    void error(QString text);
    void editProperties();
    void editText();
    void editSelected(QString operation);
    void initEditOps();
    bool trimExtendOp(QVector<Entity>& before,QVector<Entity>& after,bool extend);
    QHash<QString,std::function<bool(QVector<Entity>&,QVector<Entity>&,bool&)>> editOps_;
    void quickSelect();
    void applyStyle();
    void layerIsolate(bool isolate);
    void layerMatch();
    void blockDefine();
    void blockInsert();
    void styleManager();
    void xrefAttach();
    void xrefDetach();
    void runAnalysis(QString operation);
    QVector<Entity> scopeEntities() const;
    void changeLayer(int row,int column);
    void addLayer();
    void deleteLayer();
    void saveFile(bool saveAs=false,std::function<void(bool)> completion={});
    void exportPdf();
    void panelize();
    void closeTab(int index);
    bool confirmDiscard(CadCanvas* canvas,bool closingWindow=false);
    void beginJob(CadCanvas* canvas,QString message);
    void endJob(CadCanvas* canvas);
};
QString applicationStyle();
}
