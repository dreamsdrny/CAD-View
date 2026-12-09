#pragma once
#include "core/SpatialIndex.h"
#include "core/Measure.h"
#include <QWidget>
#include <QPainterPath>
#include <QStringList>
#include <memory>

namespace cad::ui {
enum class Tool {Select,Line,Polyline,Rectangle,Circle,Arc,Ellipse,Text,Move,Copy,Mirror,Distance,Gap,Horizontal,Vertical,Continuous,Angle,Coordinate,Dimension,Zoom,PointGap,Radius,LineAngle};
class CadCanvas : public QWidget {
    Q_OBJECT
public:
    explicit CadCanvas(std::shared_ptr<Document> document,QWidget* parent=nullptr);
    std::shared_ptr<Document> document;
    QSet<EntityId> selection;
    bool snap=true,ortho=false,polar=false,grid=true;
    Tool tool() const {return tool_;}
    const QVector<QPointF>& inputPoints() const {return points_;}
    QPointF cursorPoint() const {return cursor_;}
    QPointF coordinateOrigin() const {return origin_;}
    void setCoordinateOrigin(QPointF o){origin_=o;emit coordinates(cursor_);}
    QPointF modelAt(QPointF screen) const;
    QPointF screenAt(QPointF model) const;
    void synchronize();
    void fitDrawing();
    void fitRegion(QRectF region);
    // Move the drawing on screen by a pixel delta. Positive X/Y move the
    // drawing right/down; arrow keys use this so the sheet follows the key.
    void panByPixels(QPointF delta);
    // Zoom around the mouse position when it is over the canvas, otherwise
    // around the viewport centre.
    void zoomBy(double factor);
    double zoomScale() const {return scale_;}
    // Cached document extent, invalidated by synchronize(), not by panning.
    double fittedZoomScale() const;
    void setTool(Tool tool);
    // View navigation: history-backed zoom restore and fit-to-selection.
    void zoomPrevious();
    void zoomToSelection();
    double viewScale() const {return scale_;}
    QPointF viewCenter() const {return center_;}
    // Magnifier loupe: hold M on the canvas, or toggle from the View menu.
    void setLoupe(bool on);
    bool loupeActive() const {return loupe_;}
    void acceptPoint(QPointF point);
    void finish(bool closed=false);
    void deleteSelection();
    void undo();
    void redo();
    void selectIds(QSet<EntityId> ids);
    void centerOnSelection();
    void renderDocument(QPainter& painter,QRectF target,bool darkBackground=false,QStringList* warnings=nullptr);
    static QString toolName(Tool tool);
    // document=nullptr keeps the legacy single-unit label; otherwise dimension
    // labels carry a dual mm / mil readout.
    static QPainterPath pathFor(const Entity& entity, const Document* document = nullptr);
    // budgetFallback (optional) reports that tessellation exceeded its budget and
    // the path degraded to the entity bounding box; screen and PDF share this path.
    static QPainterPath pathFor(const Entity& entity, const Document* document, bool* budgetFallback);
signals:
    void documentChanged();
    // Any view transform (zoom / pan / fit / box-zoom / previous) so toolbars can
    // refresh a live zoom readout.
    void viewChanged();
    void selectionChanged();
    void textEditRequested();
    void message(QString text);
    void coordinates(QPointF point);
    void toolChanged();
    // Live values while picking points or objects (dual-unit text).
    void liveMeasure(QString text);
    // Completed measurement: text includes kind and dual-unit values, ids locate
    // the involved objects in the drawing.
    void measured(QString text, QVector<EntityId> ids);
protected:
    void paintEvent(QPaintEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;
private:
    // GUI-thread-only caches; Document value snapshots shared with worker threads
    // must stay free of mutable caches. box caches bounds(), pathUnits stamps the
    // units a dimension path was built with (unit changes force a full synchronize).
    struct Cached {Entity entity;QPainterPath path;bool pathReady=false;QRectF box;bool boxReady=false;int pathUnits=0;bool budgetFallback=false;};
    QHash<EntityId,Cached> cache_;
    QSet<EntityId> budgetWarned_;
    // Original paths of the dragged selection, captured once at drag start so move
    // previews only translate and mirror previews transform instead of re-tessellating.
    struct DragGhost {Entity entity;QPainterPath path;bool transformable=false;};
    QVector<DragGhost> dragGhosts_;
    SpatialIndex index_;
    Tool tool_=Tool::Select;
    QVector<QPointF> points_;
    QPointF center_{},cursor_{};
    QPointF origin_{};
    double scale_=8;
    mutable std::optional<QRectF> drawingBounds_;
    bool panning_=false,dragging_=false,hasCursor_=false,hasMouseScreen_=false;
    QPointF lastPan_,dragStart_,dragEnd_,lastMouseScreen_;
    std::optional<QPair<QPointF,QString>> snapPoint_;
    EntityId gapFirst_=0, gapHover_=0;
    EntityId angleFirst_=0,angleHover_=0,radiusHover_=0,pointGapHover_=0;
    std::optional<measure::Gap> pointGapPreview_;
    bool loupe_=false;
    // {center, scale} snapshots taken before significant view changes; ZOOM P pops.
    QVector<QPair<QPointF,double>> viewHistory_;
    EntityId draggedText_=0;
    QPointF textDragStart_,textDragDelta_;
    std::optional<measure::Gap> gapPreview_;
    QTransform viewTransform() const;
    const QPainterPath& cachedPath(EntityId id);
    const QRectF& cachedBounds(EntityId id);
    void warnBudgetFallback(EntityId id,bool fallback);
    QPointF constrained(QPointF point);
    void refreshCursorFromMouse();
    EntityId add(Entity entity);
    EntityId pickEntity(QPointF modelPosition, bool measurableOnly = false);
    EntityId pickTextForEditing(QPointF modelPosition);
    void pickForGap(QPointF modelPosition);
    void pickForRadius(QPointF modelPosition);
    void pickForLineAngle(QPointF modelPosition);
    void pickForPointGap(QPointF modelPosition);
    void rememberView();
    QString gapReport(const Entity& first, const Entity& second, const measure::Gap& result) const;
};
}
