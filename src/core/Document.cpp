#include "Document.h"
#include "DimensionLayout.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <QStringList>

namespace cad {
EntityId Document::allocateId() { return nextId_++; }
void Document::load(Entity e) { if(!e.id)e.id=allocateId(); nextId_=std::max(nextId_,e.id+1); entities.insert(e.id,std::move(e)); ++revision_; changeLogFull_=true; }
void Document::defineBlock(const QString& name,const QVector<Entity>& entities){
    if(name.isEmpty()||entities.isEmpty())return;
    QVector<Entity> norm;for(auto e:entities){e.id=0;e.sourceKey.clear();norm.append(e);}
    blocks.insert(name,norm);++revision_;
}
QVector<EntityId> Document::insertBlock(const QString& name,QPointF offset){
    if(!blocks.contains(name))return {};
    QVector<Entity> copies;for(auto e:blocks.value(name)){e.id=0;e.translate(offset);copies.append(e);}
    return commit("插入块 "+name,{},copies);
}
QVector<EntityId> Document::takeChangeLog() { changeLogFull_=false; QVector<EntityId> ids; ids.swap(changeLog_); return ids; }
void Document::apply(const Change& c,bool forward) {
    const auto& remove=forward?c.before:c.after;
    const auto& insert=forward?c.after:c.before;
    for(const auto& e:remove) entities.remove(e.id);
    for(const auto& e:insert) entities.insert(e.id,e);
    layers=forward?c.layersAfter:c.layersBefore;
    units=forward?c.unitsAfter:c.unitsBefore;
    deletedSources=forward?c.deletedSourcesAfter:c.deletedSourcesBefore;
    insertEdits=forward?c.insertEditsAfter:c.insertEditsBefore;
    if(!layers.contains(currentLayer)) currentLayer="0";
    // Layer/unit edits affect every cached path and index entry; entity-only
    // edits (including undo/redo) record just the touched ids for incremental sync.
    if(c.layersBefore!=c.layersAfter||c.unitsBefore!=c.unitsAfter)changeLogFull_=true;
    else if(!changeLogFull_)for(const auto& e:remove)changeLog_.append(e.id);
    if(!changeLogFull_)for(const auto& e:insert)changeLog_.append(e.id);
}
void Document::push(Change c) {
    if(savedCursor_>cursor_)savedCursor_=-1;
    history_.resize(cursor_);
    apply(c,true); history_.append(std::move(c)); ++cursor_;
    ++revision_;
    if(history_.size()>100) { history_.removeFirst(); --cursor_; if(savedCursor_>=0)--savedCursor_; }
    // Defensive: a saved cursor must always refer to an entry that still exists.
    if(savedCursor_<0||savedCursor_>cursor_)savedCursor_=-1;
}
QVector<EntityId> Document::commit(QString label,QVector<Entity> before,QVector<Entity> after) {
    if(before==after) return {};
    QHash<EntityId,Entity> afterById;
    for(const auto& a:after)if(a.id)afterById.insert(a.id,a);
    QSet<EntityId> beforeIds;for(const auto& b:before)beforeIds.insert(b.id);
    QSet<QString> materializeRoots,nextDeleted=deletedSources;
    auto nextEdits=insertEdits;
    QSet<EntityId> removedPreviewIds,handledBefore,emittedAfter;

    // Removing an edited preview must still delete its top-level source record.
    for(const auto& b:before) {
        if(!sourcePreview(b))continue;
        auto ait=afterById.constFind(b.id);
        if(ait!=afterById.cend()) {
            if(previewNeedsMaterialize(b,ait.value())) {
                const auto root=b.sourceKey.section('/',0,0);
                if(!root.isEmpty())materializeRoots.insert(root);
            }
        } else if(!b.sourceKey.isEmpty()) {
            const auto root=b.sourceKey.section('/',0,0);
            if(root.startsWith("copy:"))nextEdits.remove(root);else nextDeleted.insert(root);
            for(const auto& e:entities)
                if(!e.sourceKey.isEmpty()&&e.sourceKey.section('/',0,0)==root)removedPreviewIds.insert(e.id);
        }
    }

    QVector<Entity> finalBefore,finalAfter;
    for(auto id:removedPreviewIds) {
        auto it=entities.constFind(id);if(it==entities.cend())continue;
        finalBefore.append(it.value());handledBefore.insert(id);emittedAfter.insert(id);
    }
    for(const auto& root:materializeRoots) {
        if(root.startsWith("copy:"))nextEdits.remove(root);else nextDeleted.insert(root);
        for(const auto& member:sourceGroup(root)) {
            finalBefore.append(member);handledBefore.insert(member.id);
            if(beforeIds.contains(member.id)&&!afterById.contains(member.id)){emittedAfter.insert(member.id);continue;}
            Entity target=afterById.contains(member.id)?afterById.value(member.id):member;
            for(const auto& out:materializeEntities(target)){finalAfter.append(out);emittedAfter.insert(out.id);}
        }
    }
    for(const auto& b:before) {
        if(handledBefore.contains(b.id))continue;
        handledBefore.insert(b.id);
        finalBefore.append(b);
        auto ait=afterById.constFind(b.id);
        if(ait!=afterById.cend()&&!emittedAfter.contains(b.id)){finalAfter.append(ait.value());emittedAfter.insert(b.id);}
    }
    for(const auto& a:after) {
        if(!a.id){finalAfter.append(a);continue;}
        if(emittedAfter.contains(a.id))continue;
        if(!handledBefore.contains(a.id)){finalAfter.append(a);emittedAfter.insert(a.id);}
    }
    if(finalBefore==finalAfter) return {};
    QVector<EntityId> ids;ids.reserve(finalAfter.size());
    for(auto& e:finalAfter) {
        if(!e.id)e.id=allocateId();
        nextId_=std::max(nextId_,e.id+1);
        ids.append(e.id);
    }
    push({std::move(label),std::move(finalBefore),std::move(finalAfter),layers,layers,units,units,deletedSources,nextDeleted,insertEdits,nextEdits});
    return ids;
}
void Document::changeLayers(QString label,QMap<QString,Layer> next) {
    if(next!=layers) push({std::move(label),{},{},layers,std::move(next),units,units,deletedSources,deletedSources,insertEdits,insertEdits});
}
void Document::setUnits(int next) { if(next!=units)push({"设置单位",{},{},layers,layers,units,next,deletedSources,deletedSources,insertEdits,insertEdits}); }
bool Document::undo() { if(!canUndo())return false; apply(history_[--cursor_],false);++revision_;return true; }
bool Document::redo() { if(!canRedo())return false; apply(history_[cursor_++],true);++revision_;return true; }
bool Document::canUndo() const {return cursor_>0;}
bool Document::canRedo() const {return cursor_<history_.size();}
bool Document::modified() const {return savedCursor_!=cursor_;}
void Document::markSaved() {savedCursor_=cursor_;}
void Document::markUnsaved() {savedCursor_=-1;}
bool Document::editable(EntityId id) const {
    if(!entities.contains(id))return false;
    const auto l=layers.value(entities.value(id).layer);
    return l.visible&&!l.locked;
}
bool Document::transformable(EntityId id) const {
    return editable(id);
}
bool Document::isInsertMember(const Entity& entity) const {
    if(!entity.sourceKey.contains('/'))return false;
    const auto root=entity.sourceKey.section('/',0,0);
    return sourceInserts.contains(root)||insertEdits.contains(root);
}
bool Document::sourcePreview(const Entity& entity) const {
    if(entity.sourceKey.isEmpty())return false;
    if(entity.readOnly)return true;
    auto it=baseline.constFind(entity.sourceKey);
    if(it!=baseline.cend()&&it.value().readOnly)return true;
    return entity.sourceKey.endsWith("/preview");
}
bool Document::previewNeedsMaterialize(const Entity& before,const Entity& after) const {
    if(!sourcePreview(before))return false;
    if(sourceSolids.contains(before.sourceKey))return false;
    if(before.kind==Kind::Text&&after.kind==Kind::Text&&before.dimensionTextKey.isEmpty()&&after.dimensionTextKey.isEmpty()
       &&before.sourceKey.endsWith("/preview")) {
        Entity probe=after;
        probe.text=before.text;probe.height=before.height;probe.points=before.points;
        probe.readOnly=before.readOnly;probe.sourceKey=before.sourceKey;probe.sourceAttributes=before.sourceAttributes;
        if(probe==before&&!after.readOnly&&after.points.size()==1&&after.height>0&&!after.text.contains('\n')&&!after.text.contains('\r'))return false;
    }
    if(!before.dimensionTextKey.isEmpty()&&after.kind==Kind::Text&&after.dimensionTextKey==before.dimensionTextKey) {
        Entity probe=after;
        probe.text=before.text;probe.dimensionTextOverride=before.dimensionTextOverride;probe.height=before.height;probe.points=before.points;
        probe.readOnly=before.readOnly;probe.sourceKey=before.sourceKey;probe.sourceAttributes=before.sourceAttributes;
        if(probe==before&&after.points.size()==1&&after.height>0)return false;
    }
    return true;
}
QVector<Entity> Document::sourceGroup(const QString& root) const {
    QVector<Entity> result;
    if(root.isEmpty())return result;
    for(const auto& e:entities)
        if(!e.sourceKey.isEmpty()&&e.sourceKey.section('/',0,0)==root)result.append(e);
    std::sort(result.begin(),result.end(),[](const Entity& a,const Entity& b){return a.id<b.id;});
    return result;
}
QVector<Entity> Document::materializeEntities(const Entity& entity) {
    Entity base=entity;
    base.readOnly=false;base.sourceKey.clear();base.sourceAttributes.clear();
    if(base.kind==Kind::Text||base.kind==Kind::Dimension){
        base.dimensionTextKey.clear();base.dimensionTextOverride.clear();base.dimensionAutoText.clear();
    }
    if(base.kind==Kind::Text&&(base.text.contains('\n')||base.text.contains('\r'))) {
        QString normalized=base.text;normalized.replace("\r\n","\n");normalized.replace('\r','\n');
        const auto lines=normalized.split('\n');
        const double rad=base.rotation*geo::pi/180.;
        const QPointF down(std::sin(rad),-std::cos(rad));
        const double step=std::max(0.1,base.height)*std::max(0.25,base.textLineSpacing);
        const QPointF origin=base.points.value(0);
        QVector<Entity> result;
        for(qsizetype i=0;i<lines.size();++i) {
            Entity line=base;line.text=lines[i];line.textBoxWidth=0;line.textLineSpacing=1;
            line.points={origin+down*(step*i)};
            line.id=i==0?base.id:allocateId();
            result.append(line);
        }
        return result;
    }
    if(base.kind==Kind::SplinePreview) {
        base.kind=Kind::Polyline;base.closed=false;base.constantWidth=0;base.hatchLoops.clear();
        base.bulges=QVector<double>(base.points.size(),0);
        base.widths=QVector<QPair<double,double>>(base.points.size(),qMakePair(0.,0.));
    }
    if(base.kind==Kind::Hatch) {
        bool simple=base.hatchLoops==QVector<qsizetype>{0}&&base.points.size()==4&&
            std::all_of(base.bulges.cbegin(),base.bulges.cend(),[](double b){return b==0;});
        if(!simple) {
            QVector<qsizetype> starts=base.hatchLoops;
            if(starts.isEmpty())starts={0};
            QVector<Entity> loops;
            for(qsizetype i=0;i<starts.size();++i) {
                qsizetype begin=starts[i],end=i+1<starts.size()?starts[i+1]:base.points.size();
                if(begin<0||end<=begin||end>base.points.size())continue;
                Entity loop;loop.kind=Kind::Polyline;loop.closed=true;loop.layer=base.layer;loop.color=base.color;
                loop.lineType=base.lineType;loop.lineTypeScale=base.lineTypeScale;loop.lineWeight=base.lineWeight;
                loop.points=base.points.mid(begin,end-begin);
                if(base.bulges.size()>=end)loop.bulges=base.bulges.mid(begin,end-begin);
                else loop.bulges=QVector<double>(loop.points.size(),0);
                if(loop.points.size()>=2)loops.append(loop);
            }
            if(!loops.isEmpty()) {
                loops.first().id=base.id;
                for(qsizetype i=1;i<loops.size();++i)loops[i].id=allocateId();
                return loops;
            }
        }
    }
    return {base};
}
QSet<EntityId> Document::expandInsertSelection(const QSet<EntityId>& ids) const {
    QSet<QString> roots;
    for(auto id:ids){
        const auto e=entities.constFind(id);
        if(e!=entities.constEnd()&&isInsertMember(*e))roots.insert(e->sourceKey.section('/',0,0));
    }
    auto result=ids;
    if(!roots.isEmpty())for(const auto& e:entities){
        if(layers.value(e.layer).visible&&roots.contains(e.sourceKey.section('/',0,0)))result.insert(e.id);
    }
    return result;
}
QVector<Entity> Document::translationTargets(const QSet<EntityId>& ids,bool copy) const {
    QSet<QString> roots;
    QVector<Entity> result;
    for(const auto& e:selected(ids)){
        if(isInsertMember(e)&&layers.value(e.layer).visible)roots.insert(e.sourceKey.section('/',0,0));
        else if(transformable(e.id)||(!copy&&textEditable(e.id)))result.append(e);
    }
    if(!roots.isEmpty()){
        QHash<QString,QVector<Entity>> groups;
        QSet<QString> locked;
        for(const auto& e:entities){
            const auto root=e.sourceKey.section('/',0,0);
            if(!roots.contains(root))continue;
            groups[root].append(e);
            if(layers.value(e.layer).locked)locked.insert(root);
            // The shared definition editor and per-instance geometry delta are
            // separate save paths. Do not combine an unsaved child edit with a move.
            if(!insertEdits.contains(root)&&baseline.value(e.sourceKey)!=e)locked.insert(root);
        }
        for(auto it=groups.cbegin();it!=groups.cend();++it)if(!locked.contains(it.key()))result+=it.value();
        std::sort(result.begin(),result.end(),[](const Entity& a,const Entity& b){return a.id<b.id;});
    }
    return result;
}
bool Document::textEditable(EntityId id) const {
    if(!entities.contains(id))return false;
    const auto& e=entities[id];const auto l=layers.value(e.layer);
    if(isInsertMember(e)&&insertEdits.contains(e.sourceKey.section('/',0,0)))return false;
    // Imported TEXT/MTEXT arrive as read-only previews so the original record is
    // preserved on save. The user must still be able to edit the displayed text;
    // editText() clears readOnly so the edited label becomes a normal entity.
    return l.visible&&!l.locked&&(e.kind==Kind::Text||e.kind==Kind::Dimension||!e.dimensionTextKey.isEmpty());
}
bool Document::editText(EntityId id,QString text) {
    if(!textEditable(id))return false;
    const auto e=entities.value(id);
    QPointF position=e.points.value(0);
    if(e.kind==Kind::Dimension){auto parts=dimension::graphics(e,units);if(parts.isEmpty())return false;position=parts.last().points.first();}
    return editText(id,std::move(text),e.height,position);
}
bool Document::editText(EntityId id,QString text,double height,QPointF position) {
    if(!textEditable(id)||text.contains('\n')||text.contains('\r')||text.size()>20000)return false;
    if(!std::isfinite(height)||height<=0||height>1e6||!geo::finite(position)||std::abs(position.x())>1e9||std::abs(position.y())>1e9)return false;
    auto before=entities.value(id),after=before;
    if(!before.dimensionTextKey.isEmpty()) {
        // This editor accepts single-line content, not MTEXT formatting commands.
        if(text.contains('\\')||text.contains('{')||text.contains('}')||text.count("<>")>1)return false;
        if(text.isEmpty())text="<>";
        if(text.trimmed().isEmpty())return false;
        after.dimensionTextOverride=text;after.text=text;
        after.text.replace("<>",before.dimensionAutoText);
    } else after.text=text;
    // Editing an imported read-only preview converts it into a normal editable
    // label so the change is written on save instead of being silently dropped.
    if(after.dimensionTextKey.isEmpty())after.readOnly=false;
    after.height=height;
    if(after.kind==Kind::Dimension) {
        // Keep automatic positioning until the user actually moves the label.
        auto parts=dimension::graphics(before,units);if(parts.isEmpty())return false;
        auto original=parts.last().points.first();
        if(position!=original) {
            int labelIndex=after.dimensionType==3||after.dimensionType==4?2:after.dimensionType==5?4:3;
            if(after.dimensionType==5&&after.points.size()<4)after.points.append(QPointF{});
            if(after.points.size()<=labelIndex)after.points.resize(labelIndex+1,QPointF{});
            after.points[labelIndex]=position;
        }
    } else if(after.points.isEmpty())after.points.append(position);else after.points[0]=position;
    commit("编辑文字 / 标注",{before},{after});return true;
}
bool Document::moveEntities(const QSet<EntityId>& ids,QPointF delta) {
    return !translateEntities(ids,delta,false).isEmpty();
}
QVector<EntityId> Document::copyEntities(const QSet<EntityId>& ids,QPointF delta) {
    return translateEntities(ids,delta,true);
}
QVector<EntityId> Document::translateEntities(const QSet<EntityId>& ids,QPointF delta,bool copy) {
    if(!geo::finite(delta)||geo::length({},delta)<=geo::epsilon)return {};
    auto targets=translationTargets(ids,copy);
    if(targets.isEmpty())return {};
    QSet<EntityId> targetIds;for(const auto& e:targets)targetIds.insert(e.id);
    auto edits=insertEdits;
    auto nextDeleted=deletedSources;
    QHash<QString,QString> destinationRoots;
    QVector<Entity> before,after;
    QVector<EntityId> affected;
    QSet<EntityId> handled;

    QSet<QString> materializeRoots;
    if(!copy)for(const auto& e:targets) {
        if(isInsertMember(e)||!sourcePreview(e))continue;
        if(sourceSolids.contains(e.sourceKey))continue;
        if(e.kind==Kind::Text&&(e.sourceKey.endsWith("/preview")||!e.dimensionTextKey.isEmpty()))continue;
        const auto root=e.sourceKey.section('/',0,0);
        if(!root.isEmpty())materializeRoots.insert(root);
    }
    for(const auto& root:materializeRoots) {
        if(root.startsWith("copy:"))edits.remove(root);else nextDeleted.insert(root);
        for(const auto& member:sourceGroup(root)) {
            before.append(member);
            Entity target=member;
            if(targetIds.contains(member.id))target.translate(delta);
            for(const auto& out:materializeEntities(target)){affected.append(out.id);after.append(out);}
            handled.insert(member.id);
        }
    }
    for(const auto& e:targets) {
        if(handled.contains(e.id))continue;
        Entity moved=e;moved.translate(delta);
        for(const auto p:moved.points)if(!geo::finite(p)||std::abs(p.x())>1e9||std::abs(p.y())>1e9)return {};
        if(copy)moved.id=allocateId();
        if(isInsertMember(e)) {
            const auto root=e.sourceKey.section('/',0,0);
            if(!destinationRoots.contains(root)) {
                auto change=insertEdits.value(root,{root,{}});
                change.offset+=delta;
                const auto dest=copy?QString("copy:%1").arg(moved.id):root;
                edits.insert(dest,change);
                destinationRoots.insert(root,dest);
            }
            moved.sourceKey=destinationRoots.value(root)+e.sourceKey.mid(root.size());
        }else if(copy) {
            for(const auto& out:materializeEntities(moved)){affected.append(out.id);after.append(out);}
            handled.insert(e.id);
            continue;
        }else if(moved.kind==Kind::Text&&moved.dimensionTextKey.isEmpty()) {
            moved.readOnly=false;
        }
        affected.append(moved.id);
        after.append(moved);
        if(!copy)before.append(e);
    }
    if(copy)before.clear();
    if(before==after&&!copy)return {};
    push({copy?"复制":"移动",std::move(before),std::move(after),layers,layers,units,units,deletedSources,nextDeleted,insertEdits,edits});
    return affected;
}
QVector<Entity> Document::selected(const QSet<EntityId>& ids,bool editableOnly) const {
    QVector<Entity> result;
    for(auto id:ids) if(entities.contains(id)&&(!editableOnly||editable(id)||transformable(id)))result.append(entities.value(id));
    std::sort(result.begin(),result.end(),[](const Entity& a,const Entity& b){return a.id<b.id;});
    return result;
}
QVector<Entity> Document::deletionTargets(const QSet<EntityId>& ids) const {
    QSet<EntityId> targets;QSet<QString> roots;
    for(auto id:ids)if(entities.contains(id)) {
        const auto& e=entities[id];auto layer=layers.value(e.layer);
        if(!layer.visible||layer.locked)continue;
        if(isInsertMember(e))roots.insert(e.sourceKey.section('/',0,0));
        else if(!sourcePreview(e))targets.insert(id);
        else if(!e.sourceKey.isEmpty())roots.insert(e.sourceKey.section('/',0,0));
    }
    // A preview represents an entire source DIMENSION/MTEXT/INSERT instance.
    // Deleting any part removes that instance, never a shared block definition.
    for(const auto& root:roots) {
        QSet<EntityId> group;bool locked=false;
        for(const auto& e:entities)if(!e.sourceKey.isEmpty()&&e.sourceKey.section('/',0,0)==root){group.insert(e.id);locked|=layers.value(e.layer).locked;}
        if(!locked)targets.unite(group);
    }
    return selected(targets);
}
bool Document::deleteEntities(const QSet<EntityId>& ids) {
    auto before=deletionTargets(ids);if(before.isEmpty())return false;
    auto next=deletedSources;
    auto edits=insertEdits;
    for(const auto& e:before)if(sourcePreview(e)||isInsertMember(e)){
        if(e.sourceKey.isEmpty())continue;
        const auto root=e.sourceKey.section('/',0,0);
        if(!root.startsWith("copy:"))next.insert(root);
        edits.remove(root);
    }
    push({"删除",before,{},layers,layers,units,units,deletedSources,next,insertEdits,edits});return true;
}
QRectF Document::bounds(bool visibleOnly) const {
    QVector<QPointF> extrema;
    for(const auto& e:entities) if(!visibleOnly||layers.value(e.layer).visible) {
        auto b=e.bounds();
        if(e.kind==Kind::Dimension)for(const auto& part:dimension::graphics(e,units))b=b.united(part.bounds());
        extrema+={b.topLeft(),b.bottomRight()};
    }
    return extrema.isEmpty()?QRectF(-50,-35,100,70):geo::bounds(extrema);
}
QString Document::unitName() const {
    switch(units) {case 1:return "inch";case 2:return "ft";case 4:return "mm";case 5:return "cm";case 6:return "m";case 9:return "mil";case 13:return "µm";case 0:return "图形单位";default:return "未支持单位 ("+QString::number(units)+")";}
}
double Document::mmPerUnit(int units) {
    switch(units) {case 1:return 25.4;case 2:return 304.8;case 5:return 10.;case 6:return 1000.;case 9:return 0.0254;case 13:return 0.001;case 0:case 4:return 1.;default:return std::numeric_limits<double>::quiet_NaN();}
}
double Document::mmPerUnit() const {return mmPerUnit(units);}
QString Document::dualLengthInUnits(double length,int units,int mmPrecision,int milPrecision) {
    double mm=length*mmPerUnit(units);
    return QString::number(mm,'f',mmPrecision)+" mm / "+QString::number(mm/0.0254,'f',milPrecision)+" mil";
}
QString Document::dualLength(double length,int mmPrecision,int milPrecision) const {
    return dualLengthInUnits(length,units,mmPrecision,milPrecision);
}
Document Document::demo() {
    Document d; d.title="PCB 演示板"; d.currentLayer="BOARD";
    for(auto [name,color]:QVector<QPair<QString,QString>>{{"BOARD","#56d9bd"},{"DRILL","#ffce73"},{"PAD","#7ea7ff"},{"SILK","#c4b5fd"}})
        d.layers.insert(name,Layer{name,QColor(color)});
    Entity board;board.kind=Kind::Rectangle;board.layer="BOARD";board.closed=true;board.points={{0,0},{80,0},{80,50},{0,50}};d.load(board);
    for(double x:{5.,75.})for(double y:{5.,45.}) {Entity e;e.kind=Kind::Circle;e.layer="DRILL";e.points={{x,y}};e.radius=1.6;d.load(e);}
    for(double x=24;x<=56;x+=4)for(double y:{15.,35.}) {Entity e;e.kind=Kind::Rectangle;e.layer="PAD";e.closed=true;e.points={{x-1,y-1.5},{x+1,y-1.5},{x+1,y+1.5},{x-1,y+1.5}};d.load(e);}
    Entity silk;silk.kind=Kind::Rectangle;silk.layer="SILK";silk.closed=true;silk.points={{22,18},{58,18},{58,32},{22,32}};d.load(silk);
    Entity text;text.kind=Kind::Text;text.layer="SILK";text.points={{29,23}};text.text="Qiao CAD";text.height=2.2;d.load(text);
    Entity dim;dim.kind=Kind::Dimension;dim.points={{0,0},{80,0},{40,-8}};dim.text="<>";d.load(dim);
    d.markSaved();return d;
}
}
