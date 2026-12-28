#pragma once
#include "Entity.h"
#include <QMap>
#include <QHash>
#include <QSet>
#include <QByteArray>

namespace cad {
struct Layer {
    QString name="0";
    QColor color=QColor("#8fc8e8");
    bool visible=true, locked=false;
    double lineweight=0.25;
    QString lineType="CONTINUOUS";
    double lineTypeScale=1;
    bool operator==(const Layer&) const = default;
};
struct InsertEdit {
    QString source; // Original top-level INSERT record key.
    QPointF offset;
    bool operator==(const InsertEdit&) const = default;
};
struct Change {
    QString label;
    QVector<Entity> before, after;
    QMap<QString,Layer> layersBefore, layersAfter;
    int unitsBefore=4, unitsAfter=4;
    QSet<QString> deletedSourcesBefore,deletedSourcesAfter;
    QHash<QString,InsertEdit> insertEditsBefore,insertEditsAfter;
};
class Document {
public:
    QString title="未命名",path,currentLayer="0";
    QStringList protectedSourcePaths; // Derived drawings must never overwrite their source files.
    int units=4;
    QHash<EntityId,Entity> entities;
    QMap<QString,Layer> layers{{"0",Layer{}}};
    QMap<QString,Layer> sourceLayers; // Imported layer state; unchanged fields retain their original DXF tags.
    QByteArray sourceDxf;
    QHash<QString,Entity> baseline;
    QSet<QString> importedKeys;
    QSet<QString> sourceInserts; // Plain planar INSERTs whose positions can be edited losslessly.
    QSet<QString> sourceSolids;  // Top-level SOLID/TRACE preview keys.
    QHash<QString,InsertEdit> insertEdits;
    QSet<QString> deletedSources; // Explicitly deleted top-level source records (not shared BLOCK definitions).
    // Layer -> source record keys, built once while parsing so deleting a layer
    // does not have to re-parse the whole original DXF.
    QHash<QString,QSet<QString>> sourceLayerKeys;
    QStringList warnings;
    // Named block library (secondary development / professional editing). Definitions
    // are stored in document units; INSERT stamps independent copies.
    QHash<QString,QVector<Entity>> blocks;
    void defineBlock(const QString& name,const QVector<Entity>& entities);
    QVector<EntityId> insertBlock(const QString& name,QPointF offset);

    EntityId allocateId();
    void load(Entity e);
    // Returns the ids assigned to the entities in `after`, so callers can select
    // or reference newly created objects. Empty when the change is a no-op.
    QVector<EntityId> commit(QString label, QVector<Entity> before, QVector<Entity> after);
    void changeLayers(QString label, QMap<QString,Layer> next);
    void setUnits(int next);
    bool undo();
    bool redo();
    bool canUndo() const;
    bool canRedo() const;
    bool modified() const;
    void markSaved();
    void markUnsaved();
    quint64 revision() const { return revision_; }
    // Incremental-sync support: ids touched since the last takeChangeLog().
    // changeLogFull() means callers must rebuild everything (load / layer / unit
    // changes); takeChangeLog() clears both the pending ids and the full flag.
    // GUI-thread only: worker threads hold read-only value snapshots.
    bool changeLogFull() const { return changeLogFull_; }
    QVector<EntityId> takeChangeLog();
    bool editable(EntityId id) const;
    // Independently editable geometry, including imported previews and blocks.
    bool transformable(EntityId id) const;
    bool isInsertMember(const Entity& entity) const;
    // True for source-backed display previews (text, hatch, spline, partial
    // blocks, external dimensions). Editing one materializes it as normal geometry.
    bool sourcePreview(const Entity& entity) const;
    QSet<EntityId> expandInsertSelection(const QSet<EntityId>& ids) const;
    QVector<Entity> translationTargets(const QSet<EntityId>& ids,bool copy) const;
    bool textEditable(EntityId id) const;
    bool editText(EntityId id, QString text);
    bool editText(EntityId id, QString text, double height, QPointF position);
    bool moveEntities(const QSet<EntityId>& ids, QPointF delta);
    QVector<EntityId> copyEntities(const QSet<EntityId>& ids,QPointF delta);
    QVector<Entity> deletionTargets(const QSet<EntityId>& ids) const;
    bool deleteEntities(const QSet<EntityId>& ids);
    QVector<Entity> selected(const QSet<EntityId>& ids, bool editableOnly=false) const;
    QRectF bounds(bool visibleOnly=true) const;
    QString unitName() const;
    // Length formatting with a dual mm / mil readout. The declared document unit
    // defines the conversion: 1 inch = 25.4 mm = 1000 mil. Drawings without a
    // declared unit ($INSUNITS 0) are read as mm, which matches how PCB boards
    // are exchanged in practice.
    double mmPerUnit() const;
    static double mmPerUnit(int units);
    QString dualLength(double length, int mmPrecision = 3, int milPrecision = 1) const;
    static QString dualLengthInUnits(double length, int units, int mmPrecision = 3, int milPrecision = 1);
    static Document demo();
private:
    QVector<Change> history_;
    qsizetype cursor_=0;
    qint64 savedCursor_=0;
    EntityId nextId_=1;
    quint64 revision_=0;
    QVector<EntityId> changeLog_;
    bool changeLogFull_=true;
    void apply(const Change& c,bool forward);
    void push(Change c);
    QVector<EntityId> translateEntities(const QSet<EntityId>& ids,QPointF delta,bool copy);
    bool previewNeedsMaterialize(const Entity& before,const Entity& after) const;
    QVector<Entity> materializeEntities(const Entity& entity);
    QVector<Entity> sourceGroup(const QString& root) const;
};
}
