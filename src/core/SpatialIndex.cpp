#include "SpatialIndex.h"
#include "DimensionLayout.h"
#include <algorithm>

namespace cad {
std::unique_ptr<SpatialIndex::Node> SpatialIndex::build(QVector<Entry> entries) {
    if(entries.isEmpty())return {};
    auto node=std::make_unique<Node>();
    node->box=entries[0].box;
    for(const auto& e:entries)node->box=node->box.united(e.box);
    if(entries.size()<=16) {node->entries=std::move(entries);return node;}
    bool x=node->box.width()>=node->box.height();
    auto middle=entries.size()/2;
    // Only the median partition is needed; fully sorting every subtree adds
    // unnecessary work when rebuilding indexes for large drawings.
    std::nth_element(entries.begin(),entries.begin()+middle,entries.end(),[x](const Entry& a,const Entry& b){return x?a.box.center().x()<b.box.center().x():a.box.center().y()<b.box.center().y();});
    node->left=build(entries.mid(0,middle));node->right=build(entries.mid(middle));return node;
}
void SpatialIndex::registerNode(Node* node) {
    if(!node)return;
    for(const auto& e:node->entries)locations_.insert(e.id,node);
    registerNode(node->left.get());registerNode(node->right.get());
}
void SpatialIndex::rebuild(const Document& document) {
    QVector<Entry> entries;entries.reserve(document.entities.size());
    for(const auto& e:document.entities)if(document.layers.value(e.layer).visible) {
        auto box=e.bounds();
        if(e.kind==Kind::Dimension)for(const auto& part:dimension::graphics(e,document.units))box=box.united(part.bounds());
        entries.append({e.id,box.adjusted(-1e-6,-1e-6,1e-6,1e-6)});
    }
    root_=build(std::move(entries));locations_.clear();registerNode(root_.get());
}
void SpatialIndex::remove(EntityId id) {
    auto it=locations_.find(id);if(it==locations_.end())return;
    auto& entries=it.value()->entries;
    for(auto e=entries.begin();e!=entries.end();++e)if(e->id==id){entries.erase(e);break;}
    locations_.erase(it);
}
void SpatialIndex::insert(EntityId id,QRectF box) {
    remove(id);
    box=box.adjusted(-1e-6,-1e-6,1e-6,1e-6);
    if(!root_){root_=std::make_unique<Node>();root_->box=box;root_->entries.append({id,box});locations_.insert(id,root_.get());return;}
    auto node=root_.get();node->box=node->box.united(box);
    // Descend into the child whose box grows least, keeping the tree balanced.
    while(node->left||node->right) {
        Node* next=nullptr;
        if(node->left&&node->right) {
            auto area=[](const QRectF& r){return r.width()*r.height();};
            auto left=node->left->box.united(box),right=node->right->box.united(box);
            next=area(left)-area(node->left->box)<=area(right)-area(node->right->box)?node->left.get():node->right.get();
        } else next=node->left?node->left.get():node->right.get();
        next->box=next->box.united(box);node=next;
    }
    node->entries.append({id,box});locations_.insert(id,node);
    if(node->entries.size()>16) {
        auto subtree=build(node->entries);
        node->entries=std::move(subtree->entries);node->left=std::move(subtree->left);node->right=std::move(subtree->right);
        registerNode(node);
    }
}
void SpatialIndex::collect(const Node* node,QRectF region,QVector<EntityId>& out) {
    if(!node||!node->box.intersects(region))return;
    for(const auto& e:node->entries)if(e.box.intersects(region))out.append(e.id);
    collect(node->left.get(),region,out);collect(node->right.get(),region,out);
}
QVector<EntityId> SpatialIndex::query(QRectF region) const {QVector<EntityId> out;collect(root_.get(),region.normalized(),out);return out;}
}
