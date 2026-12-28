#pragma once
#include "engineering/FpcMaterialPlanner.h"
#include "engineering/Panelization.h"
#include "engineering/PanelAutoSet.h"
#include "engineering/PanelModePlanner.h"
#include "PanelParams.h"
#include <QDialog>
#include <functional>
#include <optional>
#include <atomic>
#include <memory>
#include <QRectF>
#include <QFutureWatcher>

class QTabWidget;class QTimer;class QPushButton;class QLabel;class QTableWidget;class QComboBox;class QSpinBox;class QDoubleSpinBox;class QCheckBox;class QProgressDialog;
namespace cad::contour{struct Repair;}
namespace cad::ui {
class CadCanvas;
class MaterialPlanSection;
class PanelizationDialog : public QDialog {
public:
    PanelizationDialog(const Document& source,const QSet<EntityId>& selection,QString converter,QWidget* parent=nullptr);
    ~PanelizationDialog() override;
    Document outputDocument();
    void accept() override;
    // The merged material tab uses this callback so generated material drawings
    // open in the main window instead of a separate material dialog.
    std::function<void(Document)> onDrawing;
    // Test / automation hook: material report export without a file dialog.
    void saveMaterialReport(QString path,bool pdf=false);
    void savePlanningTemplate(QString path);
    void loadPlanningTemplate(QString path);
    void applyReferenceLayout(QString path,double maxShapeDeviation=0);
    // Set a dimension group's line offset (0=PCS,1=ARRAY,2=SET) in mm and redraw.
    void setDimensionOffset(int group,double mm);
protected:
    void reject() override;
private:
    Document original_;
    QString converter_;
    QStringList referenceSources_;
    CadCanvas *sourceCanvas_,*preview_;
    CadCanvas *arrayDiagram_=nullptr,*panelDiagram_=nullptr;
    QLabel *arrayDiagramSummary_=nullptr,*panelDiagramSummary_=nullptr;
    bool diagramsDirty_=true;
    MaterialPlanSection* material_=nullptr;
    QComboBox *contours_,*rotation_,*content_;
    QSpinBox *rows_,*columns_,*precision_;
    QCheckBox *fixed_,*fit_,*alternate_,*alternateColumns_,*pitch_,*rails_,*autoBridges_,*dimensions_,*reference_,*dxf_,*dwg_,*pdf_;
    QCheckBox *mirrorX_=nullptr,*mirrorY_=nullptr;
    QCheckBox *railLeft_=nullptr,*railRight_=nullptr,*railTop_=nullptr,*railBottom_=nullptr;
    QCheckBox *artwork_=nullptr;
    QCheckBox *bridgeWaist_=nullptr;
    QDoubleSpinBox *width_,*height_,*gapX_,*gapY_,*offset_,*minimum_,*left_,*right_,*bottom_,*top_,*railWidth_,*railClearance_,*bridgeWidth_,*tolerance_;
    QDoubleSpinBox *stitch_=nullptr;
    QDoubleSpinBox *frameRadius_=nullptr,*auxRadius_=nullptr,*auxInset_=nullptr;
    QTableWidget* bridges_;
    QTableWidget* aux_=nullptr;
    QCheckBox* auxAvoid_=nullptr;
    QTableWidget* placements_=nullptr;
    QComboBox* layoutMode_=nullptr;
    QCheckBox *nestQuarter_=nullptr,*nestFill_=nullptr;
    QCheckBox *innerSlots_=nullptr;
    QPushButton* nest_=nullptr;
    QComboBox* strategy_=nullptr;
    QPushButton* runModes_=nullptr;
    class ModeComparisonSection* modeSection_=nullptr;
    std::optional<engineering::panel::ModeCandidate> modeShown_;
    void renderModePreview(const engineering::panel::ModeCandidate& c);
    bool applyingMode_=false;
    QLabel* status_;
    QPushButton* generate_;
    QTabWidget* tabs_;
    QTabWidget* modes_;
    QPushButton *zoomIn_,*zoomOut_,*zoomFit_,*fullscreen_;
    QTimer* regenerateTimer_;
    std::optional<Document> generated_;
    // Parsed once per interaction; every input mutation marks it dirty so the
    // generate / fromPanel / outputDocument reads in one regenerate share it.
    mutable std::optional<engineering::panel::Options> optionsCache_;
    mutable int ambiguousSlots_=0;
    QVector<Entity> candidates_;
    // Measurable geometry of the current input, in millimetres: used to offer
    // the remaining artwork for arraying and to detect a candidate that is
    // smaller than the outline the user actually selected.
    QVector<Entity> selectionGeometry_;
    QRectF selectionExtent_;
    QVector<QPair<QPointF,QPointF>> stitchedGaps_;
    QString recognitionNote_;
    std::optional<engineering::panel::Result> result_;
    bool refreshing_=false;
    bool automaticCandidates_=false;
    bool splineApproxApplied_=false;
    int splinesConsidered_=0;
    QRectF unresolvedSplineExtent_;
    QString splineNote_;
    bool optimizing_=false;
    bool autoPairPresentation_=false;
    bool pairSearch_=false;
    bool pairResultReady_=false;
    QVector<QVector<engineering::panel::Bridge>> bridgeUndo_;
    std::shared_ptr<std::atomic_bool> optimizeCancelled_;
    QFutureWatcher<engineering::panel::OptimizeResult> optimizeWatcher_;
    QPushButton *optimize_=nullptr,*cancelOptimize_=nullptr;
    // Export runs in a worker so DXF / ODA writing never blocks the GUI. PDF is
    // rendered to bytes on the GUI thread first (QWidget rendering is GUI-only).
    struct ExportJob {QStringList written;QString error;bool cancelled=false;};
    std::shared_ptr<std::atomic_bool> exportCancelled_;
    QFutureWatcher<ExportJob> exportWatcher_;
    QProgressDialog* exportProgress_=nullptr;
    // Panel-driven auto SET: envelope candidates + real-geometry refinement run
    // in a worker; the result is applied through applyMaterial like other searches.
    std::shared_ptr<std::atomic_bool> autoSetCancelled_;
    QFutureWatcher<engineering::panel::AutoSetResult> autoSetWatcher_;
    bool autoSetBusy_=false;
    QPushButton* autoSetCancel_=nullptr;
    // Multi-material auto panelization: run the real-outline SET search for every
    // preset material size, rank by total PCS, auto-apply the best and keep the
    // comparison list for manual selection.
    std::shared_ptr<std::atomic_bool> multiCancelled_;
    QFutureWatcher<engineering::panel::MultiPanelSetResult> multiWatcher_;
    bool multiBusy_=false;
    QVector<engineering::panel::AutoSetResult> multiData_;
    Entity multiSource_;
    QTableWidget* multiResults_=nullptr;
    CadCanvas* multiPreview_=nullptr;
    QPushButton* multiApply_=nullptr;
    QLabel* multiStatus_=nullptr;
    void startMultiMaterialAuto();
    void cancelMultiMaterialAndWait();
    void applyMultiMaterial(int row);
    void showMultiPreview(int row);
    // Auto panelization driven by a sibling supplier panel (*-panel.dxf) when
    // present; otherwise falls back to the multi-material search.
    QString locateReferencePanel() const;
    void startReferenceAuto();
    void autoSavePanel();
    // Interactive preview adjustments: rail inner edge -> rail width; dimension
    // line -> per-group offset override. Geometry is re-validated on every change.
    engineering::panel::DimensionOffsets dimOffsets_;
    void moveRail(int side,QPointF delta);
    void moveDimension(int code,QPointF delta);
    QDoubleSpinBox *panelSetW_=nullptr,*panelSetH_=nullptr,*panelSetMargin_=nullptr,*panelSetGap_=nullptr,*panelSetGift_=nullptr;
    QLabel* panelUtilization_=nullptr;
    // Live zoom readout for the currently active preview canvas.
    QLabel* zoomScale_=nullptr;
    void startOptimize();
    void startAutoPanel();
    void startNest();
    void startAlternatingRows();
    void startModeComparison();
    void startAutoSetFromPanel();
    void cancelAutoSetAndWait();
    void updatePanelUtilization();
    void updateLayoutDiagram();
    void invalidateModeComparison();
    void previewModeCandidate();
    void applyModeCandidate(const engineering::panel::ModeCandidate& c);
    void cancelOptimizeAndWait();
    void cancelExportAndWait();
    void confirmContour();
    void automaticPanel();
    bool confirmOutputContour();
    void setCandidates(QVector<Entity> candidates);
    // DXF SPLINE arrives as a read-only display preview. Panelizing must use the
    // real outline, so unmodified top-level splines are converted from the source
    // records; anything left unconverted is recorded so a slot cannot silently pass
    // as the PCS outline.
    bool approximateSourceSplines(QVector<Entity>& input);
    // Recognise the outer contour, escalating the stitch length when the drawing
    // has missing segments, until a candidate covers the measurable selection.
    QVector<Entity> detectWithStitchEscalation(const QVector<Entity>& input,double joinMm,double baseStitchMm,contour::Repair& repair,double& usedStitchMm);
    bool contourIncomplete() const;
    QString incompleteContourMessage() const;
    // Remember the measurable input so the remaining artwork can be offered
    // and a candidate that is smaller than the selected outline can be caught.
    void captureSelectionGeometry(const QVector<Entity>& input);
    // True when the chosen candidate leaves part of the selected outline
    // uncovered, i.e. the contour really is incomplete rather than merely
    // smaller than an unrelated neighbouring drawing.
    bool contourCoverageMissing() const;
    QString coverageMessage() const;
    QString candidateRole(int index) const;
    void regenerate();
    // Restart-style debounce: input changes coalesce into one regenerate so
    // geometry generation does not run on every spin-box keystroke.
    void scheduleRegenerate();
    // Run a pending debounced regenerate now: explicit actions (search, apply,
    // export, drag picking, output) must never observe stale geometry.
    void flushRegenerate();
    void updatePreview();
    void applyPreviewDisplay();
    void addBridge(engineering::panel::Bridge bridge);
    void editSuggestedBridges();
    void moveBridge(int index,int handle,QPointF delta);
    void addAuxFeature(QPointF position,double size,int kind);
    void addCornerAuxFeatures();
    void applyMaterial(const engineering::fpc::SetSpec& set);
    void exportFiles();
    CadCanvas* activeCanvas() const;
    void zoomActive(double factor);
    void fitActive();
    void updateZoomScale();
    void bindViewNavigation();
    engineering::panel::Options options() const;
    PanelParams readPanelParams() const;
    void writePanelParams(const PanelParams& p);
};
}
