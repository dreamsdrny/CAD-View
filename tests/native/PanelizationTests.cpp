#include "core/ContourOperations.h"
#include "core/DimensionLayout.h"
#include "core/Editing.h"
#include "core/Measure.h"
#include "engineering/Panelization.h"
#include "io/DxfAdapter.h"
#include <QtTest>
#include <QFile>
#include <QTemporaryDir>

using namespace cad;
using namespace cad::engineering::panel;
class PanelizationTests : public QObject {
    Q_OBJECT
    Entity shape() const {Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{65.3,0},{65.3,14.4},{48,14.4},{48,22.9},{36,22.9},{36,12.1},{0,12.1}};return e;}
private slots:
    void actual847EighteenStaggeredPieces() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_847");if(path.isEmpty())QSKIP("real 847 input required");
        auto d=io::DxfAdapter::read(path);auto input=d.entities.values();std::sort(input.begin(),input.end(),[](const Entity& a,const Entity& b){return a.id<b.id;});
        auto converted=io::DxfAdapter::panelSplineEdges(d,input,0.0005);
        input.erase(std::remove_if(input.begin(),input.end(),[](const Entity& e){return e.kind==Kind::SplinePreview;}),input.end());input+=converted;
        auto loops=contour::detect(input,0.001/d.mmPerUnit());QVERIFY(!loops.isEmpty());
        for(auto& e:loops){for(auto& p:e.points)p*=d.mmPerUnit();e.radius*=d.mmPerUnit();}
        auto source=loops.first();Options o;o.fixedPanel=true;o.panelWidth=250;o.panelHeight=152.982423;o.left=o.right=o.bottom=o.top=5;
        o.minimumGap=2;o.gapX=2;o.gapY=2;o.rails=false;o.automaticBridges=false;o.frameRadius=2;
        for(int i=1;i<loops.size();++i)if(contour::bounds(source).contains(contour::bounds(loops[i]))&&loops[i].area()<source.area()*0.25)o.innerContours.append(loops[i]);
        NestSettings s;s.quarterTurn=false;s.maxPieces=18;auto best=alternatingRows(source,o,s);qInfo()<<best.message;
        QVERIFY2(best.pieces>=18,qPrintable(best.message));auto result=generate(source,best.options,true);QVERIFY(result.minimumGap>=2);
        int forward=0,reverse=0;double y0=0,y180=0;
        for(const auto& p:best.options.placements){if(p.rotation==0){++forward;y0=p.offset.y();}else if(p.rotation==180){++reverse;y180=p.offset.y();}else QFAIL("unexpected rotation");}
        QCOMPARE(forward,reverse);QVERIFY(std::abs(y0-y180)>10);
        for(const auto& holes:result.inners)QCOMPARE(holes.size(),2);
        auto prefix=qEnvironmentVariable("CAD_TEST_PANEL_OUT_847");if(!prefix.isEmpty())io::DxfAdapter::write(drawing(result,best.options,false,true,false),prefix+"-18pcs.dxf");
    }
    void actual847SplineAndTenPiecesNoReference() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_847");if(path.isEmpty())QSKIP("real 847 input required");
        auto d=io::DxfAdapter::read(path);auto input=d.entities.values();std::sort(input.begin(),input.end(),[](const Entity& a,const Entity& b){return a.id<b.id;});
        auto converted=io::DxfAdapter::panelSplineEdges(d,input,0.0005);QCOMPARE(converted.size(),21);
        auto prefix=qEnvironmentVariable("CAD_TEST_PANEL_OUT_847");if(!prefix.isEmpty()){Document edges;edges.units=4;for(auto e:converted){for(auto& p:e.points)p*=d.mmPerUnit();e.id=0;e.sourceKey.clear();edges.load(e);}io::DxfAdapter::write(edges,prefix+"-splines.dxf");}
        input.erase(std::remove_if(input.begin(),input.end(),[](const Entity& e){return e.kind==Kind::SplinePreview;}),input.end());input+=converted;
        auto loops=contour::detect(input,0.001/d.mmPerUnit());QVERIFY(!loops.isEmpty());Document detected;detected.units=4;
        for(auto e:loops){for(auto& p:e.points)p*=d.mmPerUnit();e.radius*=d.mmPerUnit();e.id=0;e.sourceKey.clear();detected.load(e);}
        if(!prefix.isEmpty())io::DxfAdapter::write(detected,prefix+"-contours.dxf");
        Entity source=loops.first();for(auto& p:source.points)p*=d.mmPerUnit();source.radius*=d.mmPerUnit();
        Options o;o.fixedPanel=true;o.panelWidth=155;o.panelHeight=154;o.minimumGap=2.0;o.gapX=o.gapY=2;o.rails=false;o.automaticBridges=false;o.innerContours.clear();
        for(int i=1;i<loops.size();++i){auto slot=loops[i];for(auto& p:slot.points)p*=d.mmPerUnit();slot.radius*=d.mmPerUnit();if(contour::bounds(source).contains(contour::bounds(slot))&&slot.area()<source.area()*0.25)o.innerContours.append(slot);}
        QCOMPARE(o.innerContours.size(),2);auto box=contour::bounds(source);QVERIFY(std::abs(box.width()-15.2179)<0.002);QVERIFY(std::abs(box.height()-116.892)<0.002);
        NestSettings budget;budget.maxPieces=10;auto best=autoPanelize(source,o,budget);QVERIFY2(best.pieces>=10,qPrintable(best.message));auto layout=generate(source,best.options,true);
        QCOMPARE(layout.pcs.size(),10);QCOMPARE(layout.inners.size(),10);QVERIFY(layout.minimumGap>=2.0);for(const auto& holes:layout.inners)QCOMPARE(holes.size(),2);
        QSet<int> angles;for(const auto& p:best.options.placements)angles.insert(p.rotation);QVERIFY(angles.size()>1);
        if(!prefix.isEmpty())io::DxfAdapter::write(drawing(layout,best.options,false,true,false),prefix+"-auto.dxf");
    }
    void actual906OffsetPairNoReference() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_906");if(path.isEmpty())QSKIP("real single board required");
        auto document=io::DxfAdapter::read(path);auto entities=document.entities.values();std::sort(entities.begin(),entities.end(),[](const Entity& a,const Entity& b){return a.id<b.id;});auto loops=contour::detect(entities,0.001/document.mmPerUnit());
        Document detected;detected.units=4;
        for(auto e:loops){for(auto& p:e.points)p*=document.mmPerUnit();e.radius*=document.mmPerUnit();detected.load(e);}
        auto output=qEnvironmentVariable("CAD_TEST_PANEL_OUT_906");if(!output.isEmpty())io::DxfAdapter::write(detected,output+"-contours.dxf");
        QVERIFY(!detected.entities.isEmpty());auto source=loops.first();for(auto& p:source.points)p*=document.mmPerUnit();source.radius*=document.mmPerUnit();
        auto bounds=contour::bounds(source);QVERIFY(std::abs(bounds.width()-71.6619)<0.001);QVERIFY(std::abs(bounds.height()-65.4030)<0.001);
        Options o;o.minimumGap=2.9;o.rails=false;o.automaticBridges=false;auto pair=autoPairPanel(source,o);QVERIFY2(pair.pieces==2,qPrintable(pair.message));auto result=generate(source,pair.options,true);
        QVERIFY(result.minimumGap>=2.9);QVERIFY(result.arrayBounds.width()*result.arrayBounds.height()<6400);
        auto delta=pair.options.placements[1].offset-pair.options.placements[0].offset;QVERIFY(std::abs(delta.x())>1);QVERIFY(std::abs(delta.y())>1);
        for(const auto& e:result.pcs){QCOMPARE(e.points.size(),source.points.size());QCOMPARE(e.bulges,source.bulges);QVERIFY(std::abs(e.area()-source.area())<1e-6);}
        if(!output.isEmpty())io::DxfAdapter::write(drawing(result,pair.options,false,true,false),output+"-pair.dxf");
        o.fixedPanel=true;o.panelWidth=91.64682;o.panelHeight=182.539585;o.left=o.right=o.bottom=o.top=5;o.minimumGap=2.5;
        auto full=offsetPairs(source,o);QVERIFY2(full.pieces>=4,qPrintable(full.message));auto layout=generate(source,full.options,true);qInfo()<<"906 full"<<layout.arrayBounds<<layout.minimumGap<<full.message;
        QVERIFY(layout.minimumGap>=2.5);QCOMPARE(full.pairs,2);
        if(!output.isEmpty())io::DxfAdapter::write(drawing(layout,full.options,false,true,false),output+"-set.dxf");
        auto automatic=autoPanelize(source,o);QVERIFY2(automatic.pieces>=4,qPrintable(automatic.message));QCOMPARE(generate(source,automatic.options,true).pcs.size(),automatic.pieces);
        if(!output.isEmpty())io::DxfAdapter::write(drawing(generate(source,automatic.options,true),automatic.options,false,true,false),output+"-auto.dxf");
    }
    void twoAxisPairsValidateLimitsSlotsAndCancellation() {
        Entity s;s.kind=Kind::Polyline;s.closed=true;s.points={{0,0},{8,0},{8,7},{5,7},{5,9},{10,9},{10,11},{3,11},{3,5},{6,5},{6,2},{0,2}};
        Entity slot;slot.kind=Kind::Polyline;slot.closed=true;slot.points={{0.5,0.5},{1.5,0.5},{1.5,1.5},{0.5,1.5}};
        Options o;o.fixedPanel=true;o.panelWidth=40;o.panelHeight=40;o.left=1;o.right=2;o.bottom=3;o.top=4;o.minimumGap=0.3;o.rails=false;o.automaticBridges=false;o.innerContours={slot};
        NestSettings budget;budget.maxChecks=5000;budget.maxMilliseconds=3000;budget.maxPieces=6;budget.quarterTurn=false;o.rotation=90;
        auto pair=offsetPairs(s,o,budget);QVERIFY2(pair.pieces>0,qPrintable(pair.message));QVERIFY(pair.pieces<=6);QCOMPARE(pair.pieces%2,0);auto result=generate(s,pair.options,true);QVERIFY(result.minimumGap>=o.minimumGap);
        for(int i=0;i<result.pcs.size();++i){QCOMPARE(result.inners[i].size(),1);QVERIFY(pair.options.placements[i].rotation==90||pair.options.placements[i].rotation==270);QVERIFY(contour::region(result.pcs[i]).contains(contour::region(result.inners[i][0])));}
        auto stopped=offsetPairs(s,o,budget,[]{return true;});QVERIFY(stopped.cancelled);QCOMPARE(stopped.pieces,0);QVERIFY(stopped.options.placements.isEmpty());
        int calls=0;stopped=offsetPairs(s,o,budget,[&]{return ++calls>200;});QVERIFY(stopped.cancelled);QCOMPARE(stopped.pieces,0);
        auto tiny=budget;tiny.maxChecks=1;tiny.maxMilliseconds=1;auto limited=offsetPairs(s,o,tiny);QVERIFY(limited.considered<=1);QVERIFY(limited.truncated);if(limited.pieces)QCOMPARE(generate(s,limited.options,true).pcs.size(),limited.pieces);
        auto invalid=o;invalid.fixedPanel=false;QVERIFY_EXCEPTION_THROWN(offsetPairs(s,invalid,budget),std::runtime_error);
        invalid=o;invalid.rails=true;QVERIFY_EXCEPTION_THROWN(offsetPairs(s,invalid,budget),std::runtime_error);
        invalid=o;invalid.bridges={{{0,0},{1,1},1}};QVERIFY_EXCEPTION_THROWN(offsetPairs(s,invalid,budget),std::runtime_error);
        auto invalidBudget=budget;invalidBudget.maxPieces=401;QVERIFY_EXCEPTION_THROWN(offsetPairs(s,o,invalidBudget),std::runtime_error);
        invalid=o;invalid.aux={{AuxFeature::Kind::MarkSquare,{20,20},39}};auto blocked=offsetPairs(s,invalid,budget);QCOMPARE(blocked.pieces,0);
    }
    void referenceFreeAutoPlannerValidatesAndCancels() {
        Entity square;square.kind=Kind::Polyline;square.closed=true;square.points={{0,0},{10,0},{10,8},{0,8}};
        Options o;o.fixedPanel=true;o.panelWidth=42;o.panelHeight=30;o.left=o.right=o.bottom=o.top=1;o.minimumGap=0.5;o.gapX=o.gapY=0.5;o.rails=false;o.automaticBridges=false;
        NestSettings s;s.maxChecks=5000;s.maxMilliseconds=1500;auto result=autoPanelize(square,o,s);QVERIFY2(result.pieces>0,qPrintable(result.message));auto layout=generate(square,result.options,true);QCOMPARE(layout.pcs.size(),result.pieces);QVERIFY(layout.minimumGap+1e-8>=o.minimumGap);
        auto stopped=autoPanelize(square,o,s,[]{return true;});QVERIFY(stopped.cancelled);QCOMPARE(stopped.pieces,0);
        auto invalid=o;invalid.fixedPanel=false;QVERIFY_EXCEPTION_THROWN(autoPanelize(square,invalid,s),std::runtime_error);
        invalid=o;invalid.bridges={{{0,0},{1,0},1}};QVERIFY_EXCEPTION_THROWN(autoPanelize(square,invalid,s),std::runtime_error);
        invalid=o;invalid.rails=true;invalid.railWidth=3;invalid.railClearance=2;QVERIFY_EXCEPTION_THROWN(autoPanelize(square,invalid,s),std::runtime_error);
        auto restricted=s;restricted.quarterTurn=false;o.rotation=90;auto rotated=autoPanelize(square,o,restricted);QVERIFY(rotated.pieces>0);for(const auto& p:rotated.options.placements)QVERIFY(p.rotation==90||p.rotation==270);
        restricted.maxChecks=2;restricted.maxMilliseconds=2;auto bounded=autoPanelize(square,o,restricted);if(bounded.pieces)QCOMPARE(generate(square,bounded.options,true).pcs.size(),bounded.pieces);
    }
    void defaultPairIsRealOutputAndCancellable() {
        auto input=shape();Options o;o.minimumGap=2.9;o.rails=false;o.automaticBridges=false;
        auto pair=autoPairPanel(input,o);QVERIFY2(pair.pieces==2,qPrintable(pair.message));auto result=generate(input,pair.options,true);
        QCOMPARE(result.pcs.size(),2);QVERIFY(result.minimumGap+1e-8>=o.minimumGap);QCOMPARE(pair.options.placements.size(),2);
        QCOMPARE((pair.options.placements[0].rotation-pair.options.placements[1].rotation+360)%360,180);
        auto document=drawing(result,pair.options,false,false,false);int n=0;for(const auto& e:document.entities)n+=e.layer=="PANEL_PCS";QCOMPARE(n,2);
        auto stopped=autoPairPanel(input,o,{},[]{return true;});QVERIFY(stopped.cancelled);QCOMPARE(stopped.pieces,0);
        auto invalid=o;invalid.aux.append({AuxFeature::Kind::ToolingHole,{1,1},1});QVERIFY_EXCEPTION_THROWN(autoPairPanel(input,invalid),std::runtime_error);
    }
    void actual895AutomaticAlternatingNoReference() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_895");if(path.isEmpty())QSKIP("real single board required");
        auto d=io::DxfAdapter::read(path);Entity outer,slot;
        for(const auto& e:d.entities)if(e.layer=="BG_OUTLINE"&&e.isClosed()&&e.area()>outer.area())outer=e;
        for(const auto& e:d.entities)if(e.layer=="BG_OUTLINE"&&e.isClosed()&&e.area()>0&&e.area()<outer.area()&&contour::bounds(outer).contains(contour::bounds(e)))slot=e;
        QVERIFY(!outer.points.isEmpty());QVERIFY(!slot.points.isEmpty());Options o;o.fixedPanel=true;o.panelWidth=120;o.panelHeight=100;o.left=o.right=4;o.bottom=o.top=5;o.minimumGap=2.9;o.gapX=2.9;o.gapY=4;o.rails=false;o.automaticBridges=false;o.frameRadius=2;o.innerContours={slot};
        NestSettings s;s.maxMilliseconds=20000;auto r=alternatingRows(outer,o,s);QVERIFY2(r.pieces==10,qPrintable(r.message));auto generated=generate(outer,r.options,true);
        QCOMPARE(generated.pcs.size(),10);QCOMPARE(generated.inners.size(),10);QVERIFY(generated.minimumGap+1e-8>=o.minimumGap);
        auto placements=r.options.placements;std::sort(placements.begin(),placements.end(),[](const auto& a,const auto& b){return a.offset.y()!=b.offset.y()?a.offset.y()<b.offset.y():a.offset.x()<b.offset.x();});
        for(int row=0;row<2;++row)for(int col=0;col<5;++col){QCOMPARE(placements[row*5+col].rotation%180,90);if(col)QCOMPARE((placements[row*5+col].rotation-placements[row*5+col-1].rotation+360)%360,180);}
        QCOMPARE((placements[0].rotation-placements[5].rotation+360)%360,180);
        auto cancelled=alternatingRows(outer,o,s,[]{return true;});QVERIFY(cancelled.cancelled);QCOMPARE(cancelled.pieces,0);
        auto best=autoPanelize(outer,o,s);QVERIFY2(best.pieces>=10,qPrintable(best.message));QCOMPARE(generate(outer,best.options,true).pcs.size(),best.pieces);
        auto target=o;target.minimumGap=0.2;target.gapX=2.9;auto targeted=alternatingRows(outer,target,s);QVERIFY2(targeted.pieces==10,qPrintable(targeted.message));auto targetResult=generate(outer,targeted.options,true);QVERIFY(targetResult.minimumGap>=2.8);
        auto invalid=o;invalid.rails=true;invalid.railWidth=3;invalid.railClearance=2;QVERIFY_EXCEPTION_THROWN(alternatingRows(outer,invalid,s),std::runtime_error);
        auto output=qEnvironmentVariable("CAD_TEST_PANEL_AUTO_OUT_895");if(!output.isEmpty())io::DxfAdapter::write(drawing(generated,r.options,false,false,false),output);
    }
    void actual895ReferenceDeviationRequiresApproval() {
        auto sourcePath=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE_895"),refPath=qEnvironmentVariable("CAD_TEST_PANEL_REF_895");if(sourcePath.isEmpty()||refPath.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE_895 and CAD_TEST_PANEL_REF_895 for S-860-000895.");
        auto source=io::DxfAdapter::read(sourcePath),reference=io::DxfAdapter::read(refPath);Entity pcs,slot;
        for(const auto& e:source.entities)if(e.layer=="BG_OUTLINE"&&e.isClosed()&&e.area()>pcs.area())pcs=e;
        for(const auto& e:source.entities)if(e.layer=="BG_OUTLINE"&&e.isClosed()&&e.area()>0&&e.area()<pcs.area()&&contour::bounds(pcs).contains(contour::bounds(e)))slot=e;
        QVERIFY(!pcs.points.isEmpty());QVERIFY(!slot.points.isEmpty());Options o;o.minimumGap=0.2;o.innerContours={slot};
        QVERIFY_EXCEPTION_THROWN(referenceLayout(pcs,o,reference),std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(referenceLayout(pcs,o,reference,0.03),std::runtime_error);
        auto imported=referenceLayout(pcs,o,reference,0.05);auto result=generate(pcs,imported,true);
        QCOMPARE(result.pcs.size(),10);QCOMPARE(result.inners.size(),10);QCOMPARE(result.aux.size(),11);
        QVERIFY(std::abs(imported.panelWidth-120)<1e-5);QVERIFY(std::abs(imported.panelHeight-100)<1e-5);QVERIFY(result.minimumGap>=o.minimumGap);QVERIFY(result.auxMinimumGap>=o.minimumGap);
        int quarter=0,reverse=0;for(const auto& p:imported.placements){quarter+=p.rotation==90;reverse+=p.rotation==270;}QCOMPARE(quarter,5);QCOMPARE(reverse,5);
        auto altered=pcs;altered.points[0]+=QPointF(2,2);QVERIFY_EXCEPTION_THROWN(referenceLayout(altered,o,reference,0.05),std::runtime_error);
        auto unsupported=reference;auto extra=altered;extra.id=0;extra.sourceKey="999999/0";unsupported.importedKeys.insert("999999");unsupported.load(extra);QVERIFY_EXCEPTION_THROWN(referenceLayout(pcs,o,unsupported,0.05),std::runtime_error);
        auto out=qEnvironmentVariable("CAD_TEST_PANEL_OUT_895");if(!out.isEmpty())io::DxfAdapter::write(drawing(result,imported,false,false,false),out);
    }
    void roundedFrameAndPanelAuxFeatures() {
        Entity e=shape();
        Options o;o.fixedPanel=true;o.panelWidth=120;o.panelHeight=95;o.rails=false;o.automaticBridges=false;o.rows=1;o.columns=1;o.minimumGap=0.5;o.frameRadius=2;
        // Coordinates measured from panel895-entity-panel.dxf, relative to the
        // frame's lower-left corner (92.8478, -2.4184).
        o.aux={{AuxFeature::Kind::ToolingHole,{3,3},1},{AuxFeature::Kind::ToolingHole,{117,3},1},{AuxFeature::Kind::ToolingHole,{3,92},1},{AuxFeature::Kind::ToolingHole,{117,92},1},
               {AuxFeature::Kind::ToolingHole,{11,3},1},
               {AuxFeature::Kind::Fiducial,{8,92},0.5},{AuxFeature::Kind::Fiducial,{112,92},0.5},{AuxFeature::Kind::Fiducial,{3,21},0.5},{AuxFeature::Kind::Fiducial,{112,3},0.5},
               {AuxFeature::Kind::MarkSquare,{9.0912,32.0964},4.5},{AuxFeature::Kind::MarkSquare,{110.909,52.904},4.5}};
        auto r=generate(e,o,true);
        QCOMPARE(r.frame.points.size(),8);QCOMPARE(r.frame.bulges.size(),8);
        double k=std::tan(22.5*geo::pi/180);QVERIFY(std::abs(r.frame.bulges[1]-k)<1e-9);QVERIFY(std::abs(r.frame.bulges[3]-k)<1e-9);QCOMPARE(r.frame.bulges[0],0.);
        // Entity::bounds() adds a display margin; geometric size uses contour::bounds().
        auto frameBox=contour::bounds(r.frame);
        QCOMPARE(value(frameBox.width(),4),QString("120.0000"));QCOMPARE(value(frameBox.height(),4),QString("95.0000"));
        QCOMPARE(value(frameBox.x(),4),QString("0.0000"));QCOMPARE(value(frameBox.y(),4),QString("0.0000"));
        int tooling=0,fiducial=0,mark=0;for(const auto& a:r.aux){if(a.layer=="PANEL_TOOLING")++tooling;if(a.layer=="PANEL_FIDUCIAL")++fiducial;if(a.layer=="PANEL_MARK")++mark;}
        QCOMPARE(tooling,5);QCOMPARE(fiducial,4);QCOMPARE(mark,2);
        for(const auto& a:r.aux)QVERIFY(r.panelBounds.adjusted(-1e-6,-1e-6,1e-6,1e-6).contains(contour::bounds(a)));
        QCOMPARE(value(r.aux[0].points[0].x(),4),QString("3.0000"));QCOMPARE(value(r.aux[0].radius,4),QString("1.0000"));
        auto markBox=contour::bounds(r.aux[9]);QCOMPARE(value(markBox.width(),4),QString("4.5000"));QCOMPARE(value(markBox.height(),4),QString("4.5000"));
        QCOMPARE(value(markBox.center().x(),4),QString("9.0912"));QCOMPARE(value(markBox.center().y(),4),QString("32.0964"));
        auto d=drawing(r,o,false,true,false);
        int frame=0,dTooling=0,dMark=0;for(const auto& x:d.entities){if(x.layer=="PANEL_FRAME")++frame;if(x.layer=="PANEL_TOOLING")++dTooling;if(x.layer=="PANEL_MARK")++dMark;}
        QCOMPARE(frame,1);QCOMPARE(dTooling,5);QCOMPARE(dMark,2);
        auto reload=io::DxfAdapter::parse(io::DxfAdapter::serialize(d));int reloadCircles=0,reloadMarks=0;
        for(const auto& x:reload.entities){if(x.layer=="PANEL_TOOLING"||x.layer=="PANEL_FIDUCIAL"){++reloadCircles;QCOMPARE(x.kind,Kind::Circle);}if(x.layer=="PANEL_MARK"){++reloadMarks;QVERIFY(std::abs(x.area()-20.25)<1e-6);}}
        QCOMPARE(reloadCircles,9);QCOMPARE(reloadMarks,2);
        // Rounded frame corners must not exceed half the short edge.
        Options badRadius=o;badRadius.frameRadius=50;QVERIFY_EXCEPTION_THROWN(generate(e,badRadius,true),std::runtime_error);
        // Aux features must keep the physical clearance and stay inside.
        Options collide=o;collide.aux={{AuxFeature::Kind::ToolingHole,r.pcs[0].bounds().center(),1}};QVERIFY_EXCEPTION_THROWN(generate(e,collide,true),std::runtime_error);
        Options outside=o;outside.aux={{AuxFeature::Kind::ToolingHole,{0.5,0.5},1}};QVERIFY_EXCEPTION_THROWN(generate(e,outside,true),std::runtime_error);
        Options touching=o;touching.aux={{AuxFeature::Kind::ToolingHole,{3,3},1},{AuxFeature::Kind::ToolingHole,{3.5,3},1}};QVERIFY_EXCEPTION_THROWN(generate(e,touching,true),std::runtime_error);
        Options contained=o;contained.aux={{AuxFeature::Kind::ToolingHole,{10,10},2},{AuxFeature::Kind::Fiducial,{10,10},0.5}};QVERIFY_EXCEPTION_THROWN(generate(e,contained,true),std::runtime_error);
        contained.minimumGap=0;QVERIFY_EXCEPTION_THROWN(generate(e,contained,true),std::runtime_error);
        Options corner=o;corner.aux={{AuxFeature::Kind::ToolingHole,{1,1},1}};QVERIFY_EXCEPTION_THROWN(generate(e,corner,true),std::runtime_error);
        corner.aux={{AuxFeature::Kind::MarkSquare,{0.5,0.5},1}};QVERIFY_EXCEPTION_THROWN(generate(e,corner,true),std::runtime_error);
        Options single=o;single.aux={o.aux.first()};auto only=generate(e,single,false);auto exact=measure::gap(only.aux[0],only.pcs[0]);QVERIFY(exact);QVERIFY(std::isfinite(only.auxMinimumGap));QVERIFY(std::abs(only.auxMinimumGap-exact->edgeDistance)<1e-8);
        Options tooMany=o;tooMany.aux.fill(o.aux.first(),201);QVERIFY_EXCEPTION_THROWN(generate(e,tooMany,false),std::runtime_error);
        // Automatic avoidance keeps the verified array and relocates the
        // offending feature to the nearest legal position, reported as a warning.
        Options avoid=o;avoid.auxAutoAvoid=true;avoid.aux={{AuxFeature::Kind::MarkSquare,{60,47.5},4.5}};
        // The same feature without avoidance must be refused instead of drawn.
        Options refuse=avoid;refuse.auxAutoAvoid=false;QVERIFY_EXCEPTION_THROWN(generate(e,refuse,false),std::runtime_error);
        auto moved=generate(e,avoid,false);QCOMPARE(moved.aux.size(),1);QCOMPARE(moved.auxMoved.size(),1);
        QVERIFY(moved.auxMoved.first().from!=moved.auxMoved.first().to);QVERIFY(moved.auxMinimumGap+1e-8>=o.minimumGap);
        QVERIFY(geo::length(moved.auxMoved.first().from,moved.auxMoved.first().to)<=20.001);
        bool reported=false;for(const auto& w:moved.warnings)if(w.contains("自动避让"))reported=true;QVERIFY(reported);
        // A feature larger than the free space still refuses the layout.
        Options crowded=o;crowded.auxAutoAvoid=true;crowded.aux={{AuxFeature::Kind::ToolingHole,{60,47.5},40}};
        QVERIFY_EXCEPTION_THROWN(generate(e,crowded,false),std::runtime_error);
        // Relocated features must survive into the drawing.
        auto movedDrawing=drawing(moved,avoid,false,false,false);int marks=0;
        for(const auto& x:movedDrawing.entities)if(x.layer=="PANEL_MARK"){++marks;QCOMPARE(contour::bounds(x).center(),contour::bounds(moved.aux[0]).center());}
        QCOMPARE(marks,1);
        auto fusedDrawing=drawing(r,o,true,false,false);int fusedAux=0;for(const auto& x:fusedDrawing.entities)if(x.layer=="PANEL_TOOLING"||x.layer=="PANEL_FIDUCIAL"||x.layer=="PANEL_MARK")++fusedAux;QCOMPARE(fusedAux,11);
        QCOMPARE(e.points.size(),qsizetype(8));
    }
    void productionPanel895EntityFeatureComparison() {
        auto entityPath=qEnvironmentVariable("CAD_TEST_PANEL_895_ENTITY");
        auto pcsPath=qEnvironmentVariable("CAD_TEST_PANEL_895");
        if(entityPath.isEmpty()||pcsPath.isEmpty())QSKIP("Set CAD_TEST_PANEL_895_ENTITY and CAD_TEST_PANEL_895 to reproduce the reference panel.");
        auto reference=io::DxfAdapter::read(entityPath);
        // Recover the reference frame, holes, fiducials and marks in frame-relative coordinates.
        Entity frame;for(const auto& e:reference.entities)if(e.kind==Kind::Polyline&&e.closed&&e.points.size()==8){auto b=contour::bounds(e);if(b.width()>contour::bounds(frame).width())frame=e;}
        QVERIFY(!frame.points.isEmpty());
        auto frameBox=contour::bounds(frame);QCOMPARE(value(frameBox.width(),3),QString("120.000"));QCOMPARE(value(frameBox.height(),3),QString("95.000"));
        // Derive the corner radius from the first arc segment; the reference
        // starts mid-edge and traverses clockwise, so vertex order differs.
        std::optional<geo::Arc> firstArc;int referenceArcs=0;
        for(qsizetype i=0;i<frame.points.size();++i){auto arc=geo::bulgeArc(frame.points[i],frame.points[(i+1)%frame.points.size()],frame.bulges.value(i));
            if(arc){++referenceArcs;if(!firstArc)firstArc=arc;}}
        QVERIFY(firstArc.has_value());QCOMPARE(referenceArcs,4);
        double radius=std::abs(firstArc->radius);
        QVERIFY(std::abs(radius-2.)<1e-3);
        QVector<AuxFeature> aux;
        for(const auto& e:reference.entities)if(e.kind==Kind::Circle)
            aux.append({e.radius>0.75?AuxFeature::Kind::ToolingHole:AuxFeature::Kind::Fiducial,e.points[0]-frameBox.topLeft(),e.radius});
        for(const auto& e:reference.entities)if(e.kind==Kind::Polyline&&e.closed&&e.points.size()==4){auto b=contour::bounds(e);if(std::abs(b.width()-4.5)<1e-3&&std::abs(b.height()-4.5)<1e-3)
            aux.append({AuxFeature::Kind::MarkSquare,b.center()-frameBox.topLeft(),b.width()});}
        QCOMPARE(aux.size(),11);
        int holes=0,fiducials=0,marks=0;for(const auto& a:aux){if(a.kind==AuxFeature::Kind::ToolingHole)++holes;if(a.kind==AuxFeature::Kind::Fiducial)++fiducials;if(a.kind==AuxFeature::Kind::MarkSquare)++marks;}
        QCOMPARE(holes,5);QCOMPARE(fiducials,4);QCOMPARE(marks,2);
        // Feed the recovered parameters back through the generator and compare.
        auto source=io::DxfAdapter::read(pcsPath);Entity pcs;
        for(const auto& e:source.entities)if(e.layer=="BG_OUTLINE"&&e.kind==Kind::Polyline&&e.area()>pcs.area())pcs=e;
        QVERIFY(!pcs.points.isEmpty());
        Options o;o.fixedPanel=true;o.panelWidth=frameBox.width();o.panelHeight=frameBox.height();o.rails=false;o.automaticBridges=false;o.rows=1;o.columns=1;o.minimumGap=0.2;o.frameRadius=radius;o.aux=aux;
        auto r=generate(pcs,o,true);QCOMPARE(r.pcs.size(),1);
        auto out=drawing(r,o,false,true,false);auto reload=io::DxfAdapter::parse(io::DxfAdapter::serialize(out));
        Entity ourFrame;for(const auto& e:reload.entities)if(e.layer=="PANEL_FRAME")ourFrame=e;
        QVERIFY(!ourFrame.points.isEmpty());
        auto ourBox=contour::bounds(ourFrame);QCOMPARE(value(ourBox.width(),3),QString("120.000"));QCOMPARE(value(ourBox.height(),3),QString("95.000"));
        QCOMPARE(ourFrame.points.size(),frame.points.size());
        int ourArcs=0;QVector<QPointF> ours,referencePoints;
        for(qsizetype i=0;i<ourFrame.points.size();++i){auto arc=geo::bulgeArc(ourFrame.points[i],ourFrame.points[(i+1)%ourFrame.points.size()],ourFrame.bulges.value(i));
            if(arc){++ourArcs;QVERIFY(std::abs(std::abs(arc->radius)-radius)<1e-3);}
            ours.append(ourFrame.points[i]-ourBox.topLeft());referencePoints.append(frame.points[i]-frameBox.topLeft());}
        QCOMPARE(ourArcs,referenceArcs);
        // Same rounded rectangle regardless of starting vertex or winding order.
        std::sort(ours.begin(),ours.end(),[](const QPointF&a,const QPointF&b){return a.x()!=b.x()?a.x()<b.x():a.y()<b.y();});
        std::sort(referencePoints.begin(),referencePoints.end(),[](const QPointF&a,const QPointF&b){return a.x()!=b.x()?a.x()<b.x():a.y()<b.y();});
        for(qsizetype i=0;i<ours.size();++i){QVERIFY(std::abs(ours[i].x()-referencePoints[i].x())<1e-3);QVERIFY(std::abs(ours[i].y()-referencePoints[i].y())<1e-3);}
        QList<QPair<double,QPointF>> circleRecords;int ourMarks=0;
        for(const auto& e:reload.entities){if(e.kind==Kind::Circle&&(e.layer=="PANEL_TOOLING"||e.layer=="PANEL_FIDUCIAL"))circleRecords.append({e.radius,e.points[0]});
            if(e.layer=="PANEL_MARK"){auto b=contour::bounds(e);QVERIFY(std::abs(b.width()-4.5)<1e-3);++ourMarks;}}
        QCOMPARE(circleRecords.size(),9);QCOMPARE(ourMarks,2);
        for(const auto& a:aux){bool found=false;if(a.kind==AuxFeature::Kind::MarkSquare){for(const auto& e:reload.entities)if(e.layer=="PANEL_MARK"){auto b=contour::bounds(e);if(geo::length(b.center(),a.position)<1e-3&&std::abs(b.width()-a.size)<1e-3&&std::abs(b.height()-a.size)<1e-3)found=true;}QVERIFY(found);continue;}
            for(const auto& record:circleRecords)if(std::abs(record.first-a.size)<1e-3&&std::abs(record.second.x()-a.position.x())<1e-3&&std::abs(record.second.y()-a.position.y())<1e-3)found=true;
            QVERIFY2(found,qPrintable(QString("missing aux %1 %2 %3").arg(a.size).arg(a.position.x()).arg(a.position.y())));}
        auto output=qEnvironmentVariable("CAD_TEST_PANEL_895_OUTPUT");
        if(!output.isEmpty())io::DxfAdapter::write(out,output+"-entity-match.dxf");
        for(const auto& in:source.entities)if(in.layer=="BG_OUTLINE"&&in.kind==Kind::Polyline&&in.area()>0&&in.area()<pcs.area()&&contour::bounds(pcs).contains(contour::bounds(in)))o.innerContours.append(in);
        o.minimumGap=0.5;NestSettings settings;settings.maxMilliseconds=60000;auto best=nest(pcs,o,settings);QVERIFY2(best.pieces>0,qPrintable(best.message));
        auto full=generate(pcs,best.options,true);QCOMPARE(full.aux.size(),11);QCOMPARE(full.inners.size(),best.pieces);
        qInfo()<<"895 with reference auxiliary geometry"<<best.pieces<<"PCS; minimum aux gap"<<full.auxMinimumGap<<best.message;
        // Automatic avoidance must keep the denser verified array and relocate
        // only the features that cannot coexist with it.
        Options avoid=o;avoid.auxAutoAvoid=true;NestSettings avoidSettings;avoidSettings.maxMilliseconds=60000;
        auto relaxed=nest(pcs,avoid,avoidSettings);QVERIFY2(relaxed.pieces>=12,qPrintable(relaxed.message));
        auto dense=generate(pcs,relaxed.options,true);QCOMPARE(dense.aux.size(),11);QCOMPARE(dense.inners.size(),relaxed.pieces);
        QVERIFY(!dense.auxMoved.isEmpty());QVERIFY(dense.auxMinimumGap+1e-8>=o.minimumGap);
        for(const auto& m:dense.auxMoved){QVERIFY(m.from!=m.to);QVERIFY(geo::length(m.from,m.to)<=20.001);}
        qInfo()<<"895 with auxiliary avoidance"<<relaxed.pieces<<"PCS;"<<dense.auxMoved.size()<<"relocated; minimum aux gap"<<dense.auxMinimumGap;
        auto denseDrawing=drawing(dense,relaxed.options,false,true,false);int denseAux=0;for(const auto& e:denseDrawing.entities)if(e.layer=="PANEL_TOOLING"||e.layer=="PANEL_FIDUCIAL"||e.layer=="PANEL_MARK")++denseAux;QCOMPARE(denseAux,11);
        if(!output.isEmpty())io::DxfAdapter::write(denseDrawing,output+"-nested-aux-avoid.dxf");
        if(!output.isEmpty())io::DxfAdapter::write(drawing(full,best.options,false,true,false),output+"-nested-aux.dxf");
    }
    void innerContoursRepeatAndBecomeFusedHoles() {
        Entity outer;outer.kind=Kind::Polyline;outer.closed=true;outer.points={{0,0},{20,0},{20,10},{0,10}};
        Entity slot;slot.kind=Kind::Polyline;slot.closed=true;slot.points={{4,3},{8,3},{8,7},{4,7}};
        Options o;o.rails=false;o.automaticBridges=false;o.rows=2;o.columns=2;o.gapX=o.gapY=2;o.minimumGap=0.2;o.innerContours={slot};
        auto r=generate(outer,o,true);QCOMPARE(r.pcs.size(),4);QCOMPARE(r.inners.size(),4);
        for(int i=0;i<r.pcs.size();++i) {
            QCOMPARE(r.inners[i].size(),1);QCOMPARE(r.inners[i][0].layer,QString("PANEL_SLOT"));
            auto ob=contour::bounds(r.pcs[i]),ib=contour::bounds(r.inners[i][0]);
            QVERIFY(ob.contains(ib));QCOMPARE(value(ib.topLeft().x()-ob.topLeft().x(),6),QString("4.000000"));
            QCOMPARE(value(ib.topLeft().y()-ob.topLeft().y(),6),QString("3.000000"));
            QVERIFY(std::abs(r.inners[i][0].area()-16.)<1e-8);
        }
        // Alternating 180° placements must carry the slot to the mirrored offset.
        Options flip=o;flip.alternateColumns=true;auto rotated=generate(outer,flip,true);
        QCOMPARE(rotated.inners.size(),qsizetype(4));
        auto flipSlot=contour::bounds(rotated.inners[1][0]),flipOuter=contour::bounds(rotated.pcs[1]);
        QCOMPARE(value(flipSlot.topLeft().x()-flipOuter.topLeft().x(),6),QString("12.000000"));
        QCOMPARE(value(flipSlot.topLeft().y()-flipOuter.topLeft().y(),6),QString("3.000000"));
        // Fused boundary must contain the slot as a void.
        QPainterPath material;material.setFillRule(Qt::OddEvenFill);
        for(const auto& e:r.fused)material.addPath(contour::region(e,o.tolerance));
        QVERIFY(material.contains({10,5}));QVERIFY(!material.contains(r.inners[0][0].points[0]+QPointF(2,2)));
        auto d=drawing(r,o,false,true,false);int copies=0;for(const auto& e:d.entities)if(e.layer=="PANEL_SLOT")++copies;QCOMPARE(copies,4);
        auto bytes=io::DxfAdapter::serialize(d);auto reload=io::DxfAdapter::parse(bytes);int reloadCopies=0;for(const auto& e:reload.entities)if(e.layer=="PANEL_SLOT"){++reloadCopies;QVERIFY(std::abs(e.area()-16.)<1e-6);}QCOMPARE(reloadCopies,4);
        // Independent placements repeat slots too.
        Options independent=o;independent.independent=true;independent.fixedPanel=true;independent.panelWidth=60;independent.panelHeight=30;
        independent.placements={{{5,5},0,0},{{32,5},180,1}};auto nested=generate(outer,independent,true);
        QCOMPARE(nested.pcs.size(),2);QCOMPARE(nested.inners.size(),2);for(const auto& group:nested.inners)QCOMPARE(group.size(),1);
        // A loop outside the PCS outline is rejected instead of silently dropped.
        Entity outside=slot;outside.translate({30,0});Options bad=o;bad.innerContours={outside};QVERIFY_EXCEPTION_THROWN(generate(outer,bad,true),std::runtime_error);
        Entity larger;larger.kind=Kind::Polyline;larger.closed=true;larger.points={{-1,-1},{21,-1},{21,11},{-1,11}};bad.innerContours={larger};QVERIFY_EXCEPTION_THROWN(generate(outer,bad,true),std::runtime_error);
    }
    void innerContoursFollowEveryPcsTransform() {
        Entity outer;outer.kind=Kind::Polyline;outer.closed=true;outer.points={{100,200},{120,200},{120,210},{100,210}};
        Entity slot;slot.kind=Kind::Polyline;slot.closed=true;slot.points={{102,201},{107,201},{107,204},{102,204}};
        for(int angle:{0,90,180,270})for(int mode=0;mode<4;++mode){
            Options o;o.rows=o.columns=2;o.rails=false;o.automaticBridges=false;o.rotation=angle;o.alternateRows=mode&1;o.alternateColumns=mode&2;o.innerContours={slot};
            auto r=generate(outer,o,true);QCOMPARE(r.pcs.size(),4);
            for(int i=0;i<r.pcs.size();++i){int row=i/2,col=i%2;bool flip=(o.alternateRows&&(row%2))!=(o.alternateColumns&&(col%2));
                auto expectedOuter=outer;expectedOuter.translate(-contour::bounds(outer).topLeft());expectedOuter.rotate({},angle+(flip?180:0));
                auto expectedSlot=slot;expectedSlot.translate(-contour::bounds(outer).topLeft());expectedSlot.rotate({},angle+(flip?180:0));
                expectedSlot.translate(contour::bounds(r.pcs[i]).topLeft()-contour::bounds(expectedOuter).topLeft());
                QCOMPARE(r.inners[i].size(),1);
                for(int v=0;v<expectedSlot.points.size();++v)QVERIFY(geo::length(expectedSlot.points[v],r.inners[i][0].points[v])<1e-7);
                QVERIFY(contour::region(r.inners[i][0],o.tolerance).subtracted(r.regions[i]).isEmpty());
            }
            auto reload=io::DxfAdapter::parse(io::DxfAdapter::serialize(drawing(r,o)));int count=0;for(const auto& e:reload.entities)if(e.layer=="PANEL_SLOT")++count;QCOMPARE(count,4);
        }
    }
    void innerContoursMustBeInsideAndDisjoint() {
        Entity tee;tee.kind=Kind::Polyline;tee.closed=true;tee.points={{0,0},{20,0},{20,5},{13,5},{13,20},{7,20},{7,5},{0,5}};
        Entity slot;slot.kind=Kind::Polyline;slot.closed=true;slot.points={{15,10},{18,10},{18,13},{15,13}};
        Options o;o.rows=o.columns=1;o.rails=false;o.automaticBridges=false;o.innerContours={slot};
        QVERIFY_EXCEPTION_THROWN(generate(tee,o,false),std::runtime_error);
        slot.points={{8,6},{12,6},{12,9},{8,9}};o.innerContours={slot};QCOMPARE(generate(tee,o,false).inners[0].size(),1);
        Entity crossing=slot;crossing.translate({3,0});o.innerContours={crossing};QVERIFY_EXCEPTION_THROWN(generate(tee,o,false),std::runtime_error);
        Entity touching=slot;touching.points={{7,6},{10,6},{10,9},{7,9}};o.innerContours={touching};QVERIFY_EXCEPTION_THROWN(generate(tee,o,false),std::runtime_error);
        Entity overlapping=slot;overlapping.translate({0,1});o.innerContours={slot,overlapping};QVERIFY_EXCEPTION_THROWN(generate(tee,o,false),std::runtime_error);
        Entity nested;nested.kind=Kind::Polyline;nested.closed=true;nested.points={{9,7},{10,7},{10,8},{9,8}};o.innerContours={slot,nested};QVERIFY_EXCEPTION_THROWN(generate(tee,o,false),std::runtime_error);
        Entity circle;circle.kind=Kind::Circle;circle.points={{10,12}};circle.radius=1;o.innerContours={slot,circle};QCOMPARE(generate(tee,o,false).inners[0].size(),2);
    }
    void bridgesAvoidPanelAuxAndInternalSlots() {
        Entity outer;outer.kind=Kind::Polyline;outer.closed=true;outer.points={{0,0},{20,0},{20,10},{0,10}};
        Options o;o.rows=o.columns=1;o.rails=true;o.automaticBridges=false;o.minimumGap=0.2;
        o.aux={{AuxFeature::Kind::ToolingHole,{3.4,10},0.5}};o.bridges={{{5,10},{2.5,10},1}};
        QVERIFY_EXCEPTION_THROWN(generate(outer,o,true),std::runtime_error);
        // Even with a zero clearance, a bridge cannot touch or contain a hole.
        o.minimumGap=0;o.aux={{AuxFeature::Kind::ToolingHole,{3.4,10},0.1}};QVERIFY_EXCEPTION_THROWN(generate(outer,o,true),std::runtime_error);
        // A bridge that reaches a valid inner slot is also invalid.
        Entity slot;slot.kind=Kind::Polyline;slot.closed=true;slot.points={{1,4},{3,4},{3,6},{1,6}};
        o.minimumGap=0.2;o.aux.clear();o.innerContours={slot};o.bridges={{{7,10},{2.5,10},1}};QVERIFY_EXCEPTION_THROWN(generate(outer,o,true),std::runtime_error);
        // Locate a real nearest bridge first; place an obstacle in its interior
        // without assuming which equally short side the geometry selects.
        o.innerContours.clear();o.bridges.clear();o.automaticBridges=true;o.aux.clear();
        auto baseline=generate(outer,o,true);QVERIFY(!baseline.bridges.isEmpty());
        auto centre=contour::bounds(baseline.bridges.first()).center();
        o.aux={{AuxFeature::Kind::ToolingHole,centre,0.1}};
        auto r=generate(outer,o,true);QVERIFY(!r.bridges.isEmpty());bool skipped=false;
        for(const auto& w:r.warnings)if(w.contains("跳过"))skipped=true;
        QVERIFY(skipped);
        for(const auto& bridge:r.bridges){QVERIFY(!contour::region(bridge,o.tolerance).intersects(contour::region(r.aux[0],o.tolerance)));auto gap=measure::gap(bridge,r.aux[0]);QVERIFY(gap);QVERIFY(gap->edgeDistance+1e-8>=o.minimumGap);}
        auto zero=o;zero.minimumGap=0;zero.aux={{AuxFeature::Kind::ToolingHole,centre,0.1}};auto zeroResult=generate(outer,zero,true);
        for(const auto& bridge:zeroResult.bridges)QVERIFY(!contour::region(bridge,zero.tolerance).intersects(contour::region(zeroResult.aux[0],zero.tolerance)));
        auto cancelled=o;cancelled.aux={o.aux.first()};auto moved=cancelled.aux.first();moved.position={15,10};cancelled.aux={moved};cancelled.auxAutoAvoid=true;
        // Fixed obstacle still blocks a hand-drawn bridge after PCS avoidance.
        cancelled.automaticBridges=false;cancelled.bridges={{{5,10},{2.5,10},1}};cancelled.aux.append({AuxFeature::Kind::ToolingHole,{3.4,10},0.5});
        QVERIFY_EXCEPTION_THROWN(generate(outer,cancelled,true),std::runtime_error);
    }
    void productionPanel895InterlockingNesting() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_895");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_895 to the S-860-000894 single-PCS DXF.");
        auto d=io::DxfAdapter::read(path);
        Entity outer;QVector<Entity> inner;
        for(const auto& e:d.entities)if(e.layer=="BG_OUTLINE"&&!e.readOnly&&e.kind==Kind::Polyline&&e.area()>outer.area())outer=e;
        QVERIFY(!outer.points.isEmpty());auto a=contour::bounds(outer);
        for(const auto& e:d.entities)if(e.layer=="BG_OUTLINE"&&!e.readOnly&&e.kind==Kind::Polyline&&e.area()>0&&e.area()<outer.area()){auto b=contour::bounds(e);if(a.adjusted(-1e-6,-1e-6,1e-6,1e-6).contains(b))inner.append(e);}
        QCOMPARE(inner.size(),1);
        Options o;o.fixedPanel=true;o.panelWidth=120;o.panelHeight=95;o.rails=false;o.automaticBridges=false;o.rows=o.columns=2;o.minimumGap=0.5;o.innerContours=inner;
        NestSettings settings;settings.maxChecks=200000;settings.maxMilliseconds=60000;
        auto best=nest(outer,o,settings);qInfo()<<"895 nested"<<best.pieces<<"pairs"<<best.pairs<<"fillers"<<best.fillers;
        QVERIFY2(best.pieces>=10,qPrintable(best.message));
        auto r=generate(outer,best.options,true);QCOMPARE(r.pcs.size(),best.pieces);QCOMPARE(r.inners.size(),best.pieces);
        QVERIFY(r.minimumGap+1e-8>=o.minimumGap);
        for(const auto& e:r.pcs){QVERIFY(std::abs(e.area()-outer.area())<1e-6);auto b=contour::bounds(e);QVERIFY(b.left()>=o.left-1e-6&&b.right()<=o.panelWidth-o.right+1e-6&&b.top()>=o.bottom-1e-6&&b.bottom()<=o.panelHeight-o.top+1e-6);}
        for(const auto& group:r.inners)for(const auto& e:group)QVERIFY(std::abs(e.area()-inner.first().area())<1e-6);
        auto output=qEnvironmentVariable("CAD_TEST_PANEL_895_OUTPUT");
        if(!output.isEmpty()){io::DxfAdapter::write(drawing(r,best.options,false,true,false),output+"-design.dxf");io::DxfAdapter::write(drawing(r,best.options,true,true,true),output+"-fused.dxf");}
    }
    void referenceBlockLayoutReproducesActualPanel() {
        auto referencePath=qEnvironmentVariable("CAD_TEST_PANEL_895_ENTITY"),sourcePath=qEnvironmentVariable("CAD_TEST_PANEL_895");
        if(referencePath.isEmpty()||sourcePath.isEmpty())QSKIP("Set CAD_TEST_PANEL_895_ENTITY and CAD_TEST_PANEL_895 for the reference DXF.");
        auto source=io::DxfAdapter::read(sourcePath),ref=io::DxfAdapter::read(referencePath);Entity pcs,slot;
        for(const auto& e:source.entities)if(e.layer=="BG_OUTLINE"&&e.kind==Kind::Polyline&&e.area()>pcs.area())pcs=e;
        for(const auto& e:source.entities)if(e.layer=="BG_OUTLINE"&&e.kind==Kind::Polyline&&e.area()>0&&e.area()<pcs.area()&&contour::bounds(pcs).contains(contour::bounds(e)))slot=e;
        QVERIFY(!pcs.points.isEmpty());QVERIFY(!slot.points.isEmpty());Options o;o.innerContours={slot};o.minimumGap=0.5;
        Options imported;try{imported=referenceLayout(pcs,o,ref);}catch(const std::exception& e){QFAIL(e.what());}auto result=generate(pcs,imported,true);
        QCOMPARE(result.pcs.size(),10);QCOMPARE(result.inners.size(),10);QCOMPARE(result.aux.size(),11);
        QVERIFY(std::abs(result.panelBounds.width()-120)<0.001);QVERIFY(std::abs(result.panelBounds.height()-95)<0.001);QVERIFY(std::abs(imported.frameRadius-2)<0.001);
        QVERIFY(result.minimumGap>=o.minimumGap);QVERIFY(result.auxMinimumGap>=o.minimumGap);
        int a=0,b=0;for(const auto& p:imported.placements){if(p.rotation==90)++a;if(p.rotation==270)++b;}QCOMPARE(a,5);QCOMPARE(b,5);
        auto bad=pcs;bad.points[0]+=QPointF(2,2);QVERIFY_EXCEPTION_THROWN(referenceLayout(bad,o,ref),std::runtime_error);
        auto out=qEnvironmentVariable("CAD_TEST_PANEL_895_OUTPUT");if(!out.isEmpty())io::DxfAdapter::write(drawing(result,imported,false,true,false),out+"-reference-import.dxf");
    }
    void actualPanel895AutomaticAlternatingRows() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_895");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_895 to the real single PCS DXF.");
        auto d=io::DxfAdapter::read(path);Entity outer,slot;
        for(const auto& e:d.entities)if(e.layer=="BG_OUTLINE"&&e.kind==Kind::Polyline&&e.area()>outer.area())outer=e;
        for(const auto& e:d.entities)if(e.layer=="BG_OUTLINE"&&e.kind==Kind::Polyline&&e.area()>0&&e.area()<outer.area()&&contour::bounds(outer).contains(contour::bounds(e)))slot=e;
        Options o;o.fixedPanel=true;o.panelWidth=120;o.panelHeight=95;o.left=o.right=4;o.bottom=o.top=5;o.minimumGap=2.9;o.gapY=4;o.rails=false;o.automaticBridges=false;o.innerContours={slot};
        auto best=alternatingRows(outer,o);qInfo()<<"alternating"<<best.pieces<<best.message;QCOMPARE(best.pieces,10);
        auto r=generate(outer,best.options,true);QCOMPARE(r.inners.size(),10);QVERIFY(r.minimumGap+1e-8>=o.minimumGap);
        QVector<PcsPlacement> p=best.options.placements;std::sort(p.begin(),p.end(),[](const auto& a,const auto& b){return a.offset.y()!=b.offset.y()?a.offset.y()<b.offset.y():a.offset.x()<b.offset.x();});
        for(int row=0;row<2;++row){for(int col=0;col<5;++col){QCOMPARE(p[row*5+col].rotation%180,90);if(col)QCOMPARE((p[row*5+col].rotation-p[row*5+col-1].rotation+360)%360,180);} }
        QCOMPARE((p[0].rotation-p[5].rotation+360)%360,180);
        for(int row=0;row<2;++row)for(int col=0;col<4;++col){double step=p[row*5+col+1].offset.x()-p[row*5+col].offset.x();QVERIFY(step>14&&step<28);}
        auto referencePath=qEnvironmentVariable("CAD_TEST_PANEL_895_ENTITY");
        if(!referencePath.isEmpty()){
            auto compareOptions=o;compareOptions.minimumGap=0.2;auto reference=referenceLayout(outer,compareOptions,io::DxfAdapter::read(referencePath));auto ref=reference.placements;
            std::sort(ref.begin(),ref.end(),[](const auto& a,const auto& b){return std::abs(a.offset.y()-b.offset.y())>1?a.offset.y()<b.offset.y():a.offset.x()<b.offset.x();});
            QCOMPARE(ref.size(),p.size());
            // Compare the generated arrangement after removing global translation;
            // reference and automatic spacing need not be numerically identical.
            for(int i=0;i<p.size();++i){QCOMPARE(p[i].rotation,ref[i].rotation);QVERIFY(std::abs((p[i].offset.x()-p[0].offset.x())-(ref[i].offset.x()-ref[0].offset.x()))<0.5);QVERIFY(std::abs((p[i].offset.y()-p[0].offset.y())-(ref[i].offset.y()-ref[0].offset.y()))<2.5);}
        }
        auto output=qEnvironmentVariable("CAD_TEST_PANEL_895_OUTPUT");if(!output.isEmpty())io::DxfAdapter::write(drawing(r,best.options,false,true,false),output+"-automatic-alternating.dxf");
    }
    void alternatingRowsValidatesBoundsAndCancellation() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{12,0},{12,9},{38.841,9},{38.841,18},{12,18},{12,27.524},{0,27.524}};
        Options o;o.fixedPanel=true;o.panelWidth=120;o.panelHeight=95;o.rails=false;o.automaticBridges=false;o.minimumGap=1;o.gapY=3;
        auto result=alternatingRows(e,o);QVERIFY2(result.pieces>1,qPrintable(result.message));auto r=generate(e,result.options,true);QVERIFY(r.minimumGap>=o.minimumGap);
        auto cancelled=alternatingRows(e,o,{},[]{return true;});QVERIFY(cancelled.cancelled);QCOMPARE(cancelled.pieces,0);
        Options impossible=o;impossible.panelWidth=20;impossible.panelHeight=20;QCOMPARE(alternatingRows(e,impossible).pieces,0);
        Options obstacle=o;obstacle.aux={{AuxFeature::Kind::ToolingHole,{60,47.5},1}};auto withObstacle=alternatingRows(e,obstacle);if(withObstacle.pieces){auto checked=generate(e,withObstacle.options,true);QVERIFY(checked.auxMinimumGap>=o.minimumGap);}
        auto angles=NestSettings{};angles.quarterTurn=false;o.rotation=90;auto restricted=alternatingRows(e,o,angles);for(const auto& p:restricted.options.placements)QVERIFY(p.rotation==90||p.rotation==270);
        Entity rectangle;rectangle.kind=Kind::Polyline;rectangle.closed=true;rectangle.points={{0,0},{20,0},{20,10},{0,10}};
        Options even;even.fixedPanel=true;even.panelWidth=53;even.panelHeight=21;even.rails=false;even.automaticBridges=false;even.minimumGap=1;even.gapY=1;
        auto evenSettings=angles;evenSettings.quarterTurn=true;auto two=alternatingRows(rectangle,even,evenSettings);QCOMPARE(two.pieces,2);QCOMPARE(generate(rectangle,two.options,false).pcs.size(),2);
        Entity tee;tee.kind=Kind::Polyline;tee.closed=true;tee.points={{0,0},{20,0},{20,5},{13,5},{13,20},{7,20},{7,5},{0,5}};
        Options tight;tight.fixedPanel=true;tight.panelWidth=40;tight.panelHeight=43;tight.left=tight.right=tight.bottom=tight.top=0;tight.minimumGap=0.5;tight.gapY=1;tight.rails=false;tight.automaticBridges=false;
        auto interlocking=alternatingRows(tee,tight);QVERIFY2(interlocking.pieces>=4,qPrintable(interlocking.message));auto packed=generate(tee,interlocking.options,false);QVERIFY(packed.minimumGap>=tight.minimumGap);
        bool overlaps=false;for(int i=0;i<packed.pcs.size();++i)for(int j=0;j<i;++j)if(contour::bounds(packed.pcs[i]).intersects(contour::bounds(packed.pcs[j])))overlaps=true;QVERIFY(overlaps);
    }
    void independentPairsAndSingleFillers() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{12,0},{12,9},{38.841,9},{38.841,18},{12,18},{12,27.524},{0,27.524}};
        Options o;o.fixedPanel=true;o.panelWidth=136;o.panelHeight=110;o.rails=false;o.automaticBridges=false;o.minimumGap=0.2;
        NestSettings settings;settings.quarterTurn=false;
        auto best=nest(e,o,settings);qInfo()<<"NEST"<<best.pieces<<best.pairs<<best.fillers<<best.considered<<best.truncated;
        QVERIFY2(best.pieces>0,qPrintable(best.message));QVERIFY(best.options.independent);
        auto r=generate(e,best.options,true);QCOMPARE(r.pcs.size(),best.pieces);QVERIFY(r.minimumGap+1e-8>=o.minimumGap);
        QVERIFY(best.pairs>0);
        auto small=o;small.panelWidth=110;small.panelHeight=65;auto filled=nest(e,small,settings);QCOMPARE(filled.pieces,5);QVERIFY(filled.pairs>0);QVERIFY(filled.fillers>0);QCOMPARE(2*filled.pairs+filled.fillers,filled.pieces);
        auto pairOnly=settings;pairOnly.fillSingles=false;auto unfilled=nest(e,small,pairOnly);QVERIFY(unfilled.pieces<filled.pieces);QCOMPARE(unfilled.fillers,0);
        auto rotated=settings;rotated.quarterTurn=true;auto allAngles=nest(e,small,rotated);QVERIFY(allAngles.pieces>=unfilled.pieces);for(const auto& placement:allAngles.options.placements)QCOMPARE(placement.rotation%90,0);
        small.rails=true;small.automaticBridges=true;auto withRails=nest(e,small,settings);QVERIFY(withRails.pieces>0);auto assembled=generate(e,withRails.options,true);QVERIFY(!assembled.bridges.isEmpty());QVERIFY(!assembled.fused.isEmpty());
        auto bytes=io::DxfAdapter::serialize(drawing(r,best.options));auto reopen=io::DxfAdapter::parse(bytes);int count=0;for(const auto& item:reopen.entities)if(item.layer=="PANEL_PCS")++count;QCOMPARE(count,best.pieces);
        auto output=qEnvironmentVariable("CAD_TEST_NEST_OUTPUT");if(!output.isEmpty()){io::DxfAdapter::write(drawing(r,best.options),output+".dxf");io::DxfAdapter::write(drawing(generate(e,filled.options,true),filled.options),output+"-fill.dxf");io::DxfAdapter::write(drawing(assembled,withRails.options,true),output+"-fused.dxf");}
        auto bad=best.options;bad.placements.last().offset=bad.placements.first().offset;bad.placements.last().rotation=bad.placements.first().rotation;QVERIFY_EXCEPTION_THROWN(generate(e,bad),std::runtime_error);
        auto cancel=nest(e,o,settings,[]{return true;});QVERIFY(cancel.cancelled);QCOMPARE(cancel.pieces,0);
    }
    void densePairLatticeImprovesNesting() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{12,0},{12,9},{38.841,9},{38.841,18},{12,18},{12,27.524},{0,27.524}};
        Options o;o.fixedPanel=true;o.panelWidth=135;o.panelHeight=90;o.rails=false;o.automaticBridges=false;o.minimumGap=0.5;
        NestSettings settings;settings.fillSingles=false;settings.maxMilliseconds=60000;
        auto old=settings;old.denseLattice=false;auto rectangular=nest(e,o,old);
        auto dense=nest(e,o,settings);
        qInfo()<<"pair grids"<<rectangular.pieces<<"dense lattice"<<dense.pieces<<dense.considered;
        QVERIFY2(dense.pieces>rectangular.pieces,qPrintable(dense.message));
        auto result=generate(e,dense.options,true);QCOMPARE(result.pcs.size(),dense.pieces);QVERIFY(result.minimumGap+1e-8>=o.minimumGap);
        QVERIFY(dense.pairs>0);QCOMPARE(dense.fillers,0);
        bool interlocked=false;
        for(int i=0;i<result.pcs.size();++i){auto a=contour::bounds(result.pcs[i]);
            QVERIFY(a.left()>=o.left-1e-6&&a.right()<=o.panelWidth-o.right+1e-6&&a.top()>=o.bottom-1e-6&&a.bottom()<=o.panelHeight-o.top+1e-6);
            for(int j=0;j<i;++j)if(dense.options.placements[i].group!=dense.options.placements[j].group&&a.intersects(contour::bounds(result.pcs[j])))interlocked=true;}
        QVERIFY(interlocked);
        auto bytes=io::DxfAdapter::serialize(drawing(result,dense.options));auto reopened=io::DxfAdapter::parse(bytes);int count=0;
        for(const auto& item:reopened.entities)if(item.layer=="PANEL_PCS")++count;
        QCOMPARE(count,dense.pieces);
        auto output=qEnvironmentVariable("CAD_TEST_DENSE_OUTPUT");if(!output.isEmpty())io::DxfAdapter::write(drawing(result,dense.options),output+".dxf");
    }
    void denseNestingRespectsSlotsObstaclesAndRotation() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{12,0},{12,9},{38.841,9},{38.841,18},{12,18},{12,27.524},{0,27.524}};
        Entity slot;slot.kind=Kind::Polyline;slot.closed=true;slot.points={{2,2},{6,2},{6,6},{2,6}};
        Options o;o.fixedPanel=true;o.panelWidth=135;o.panelHeight=90;o.rails=false;o.automaticBridges=false;o.minimumGap=0.5;o.rotation=90;o.innerContours={slot};
        o.aux={{AuxFeature::Kind::ToolingHole,{45,45},1},{AuxFeature::Kind::MarkSquare,{80,30},4.5}};
        NestSettings settings;settings.quarterTurn=false;settings.maxMilliseconds=60000;
        auto best=nest(e,o,settings);QVERIFY2(best.pieces>0,qPrintable(best.message));
        auto result=generate(e,best.options,true);QCOMPARE(result.aux.size(),2);QCOMPARE(result.inners.size(),best.pieces);
        QVERIFY(result.minimumGap+1e-8>=o.minimumGap);QVERIFY(result.auxMinimumGap+1e-8>=o.minimumGap);
        for(int i=0;i<best.pieces;++i){QVERIFY(best.options.placements[i].rotation==90||best.options.placements[i].rotation==270);QCOMPARE(result.inners[i].size(),1);QVERIFY(std::abs(result.inners[i][0].area()-slot.area())<1e-8);}
        QCOMPARE(contour::bounds(result.aux[0]).center(),o.aux[0].position);QCOMPARE(contour::bounds(result.aux[1]).center(),o.aux[1].position);
        int checks=0;auto cancelled=nest(e,o,settings,[&]{return ++checks>100;});QVERIFY(cancelled.cancelled);QCOMPARE(cancelled.pieces,0);
    }
    void independentCurvesRetainBulgesAndRejectOutside() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{10,0}};e.bulges={1,0};
        Options o;o.independent=true;o.fixedPanel=true;o.panelWidth=35;o.panelHeight=25;o.rails=false;o.automaticBridges=false;o.placements={{{5,5},0,1},{{7,12},180,1},{{20,5},90,0}};
        auto r=generate(e,o,false);QCOMPARE(r.pcs.size(),3);for(const auto& pcs:r.pcs){QCOMPARE(pcs.bulges,e.bulges);QVERIFY(std::abs(pcs.area()-e.area())<1e-8);}
        auto bytes=io::DxfAdapter::serialize(drawing(r,o));auto reload=io::DxfAdapter::parse(bytes);int pcs=0;for(const auto& item:reload.entities)if(item.layer=="PANEL_PCS"){++pcs;QCOMPARE(item.bulges,e.bulges);}QCOMPARE(pcs,3);
        o.placements.last().offset={34,5};QVERIFY_EXCEPTION_THROWN(generate(e,o,false),std::runtime_error);
    }
    void optimizeFixedSetFindsAlternatingNesting() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{12,0},{12,9},{38.841,9},{38.841,18},{12,18},{12,27.524},{0,27.524}};
        Options o;o.fixedPanel=true;o.panelWidth=89.683;o.panelHeight=67.048;o.rails=false;o.automaticBridges=false;o.rows=o.columns=2;o.minimumGap=0.2;
        auto regular=generate(e,o,false);QCOMPARE(regular.pcs.size(),4);
        auto best=optimize(e,o,{},1500,20000);qInfo()<<"optimized"<<best.pieces<<best.considered<<best.rejected<<best.truncated<<best.options.rows<<best.options.columns<<best.options.alternateRows<<best.options.alternateColumns<<best.options.pitchX<<best.options.pitchY<<best.options.rowOffset;
        QVERIFY2(best.pieces>=regular.pcs.size(),qPrintable(best.message));
        auto verified=generate(e,best.options,true);QCOMPARE(verified.pcs.size(),best.pieces);QVERIFY(verified.minimumGap+1e-8>=o.minimumGap);
        QVERIFY(verified.arrayBounds.height()+0.01<regular.arrayBounds.height()||verified.arrayBounds.width()+0.01<regular.arrayBounds.width()||best.pieces>regular.pcs.size());
        Options larger=o;larger.panelHeight=90;auto baseline=generate(e,larger,false);auto denser=optimize(e,larger,{},1500,20000);
        qInfo()<<"larger"<<denser.pieces<<denser.options.rows<<denser.options.columns;
        QVERIFY2(denser.pieces>baseline.pcs.size(),qPrintable(denser.message));QCOMPARE(generate(e,denser.options,true).pcs.size(),denser.pieces);
        auto cancelled=optimize(e,o,[]{return true;});QVERIFY(cancelled.cancelled);QCOMPARE(cancelled.pieces,0);
        Options far=o;far.panelWidth=2000;far.panelHeight=50;far.rows=1;far.columns=1;far.fitCount=true;auto straight=generate(e,far,false);QVERIFY(straight.columns>8);
        auto many=optimize(e,far,{},200,20000);QVERIFY(many.pieces>8);QCOMPARE(generate(e,many.options,false).pcs.size(),many.pieces);
    }
    void productionPanelReferenceAndFixedSetValidation() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_REFERENCE");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_REFERENCE for the supplied 120 x 150 / 10 PCS panel.");
        auto d=io::DxfAdapter::read(path);QVector<Entity> candidates;QRectF region(110.94,150.58,65.34,22.94);
        for(const auto& e:d.entities)if(!e.readOnly&&(e.kind==Kind::Line||e.kind==Kind::Arc||e.kind==Kind::Polyline||e.kind==Kind::Rectangle)) {
            auto b=contour::bounds(e);if(region.contains(b.topLeft())&&region.contains(b.bottomRight()))candidates.append(e);
        }
        auto detected=contour::detect(candidates);Entity source;
        for(const auto& e:detected){auto b=contour::bounds(e);if(std::abs(b.width()-65.3)<0.001&&std::abs(b.height()-22.9)<0.001){source=e;break;}}
        QVERIFY(!source.points.isEmpty());Options o;o.fixedPanel=true;o.fitCount=true;o.panelWidth=120;o.panelHeight=150;o.rotation=90;
        auto r=generate(source,o);QCOMPARE(r.panelBounds.size(),QSizeF(120,150));QCOMPARE(r.rows,2);QCOMPARE(r.columns,4);QCOMPARE(r.pcs.size(),8);
        for(const auto& e:r.pcs){auto b=contour::bounds(e);QVERIFY(std::abs(b.width()-22.9)<0.001);QVERIFY(std::abs(b.height()-65.3)<0.001);}
        auto design=drawing(r,o);auto reloaded=io::DxfAdapter::parse(io::DxfAdapter::serialize(design));QCOMPARE(reloaded.entities.size(),design.entities.size());
        auto output=qEnvironmentVariable("CAD_TEST_PANEL_OUTPUT");if(!output.isEmpty())io::DxfAdapter::write(design,output+"-120x150.dxf");
        qInfo()<<"Reference target verified 120 x 150; regular 90-degree fit produces 8 PCS, reference staggered alternating-column layout contains 10 (not reproduced by regular grid).";
    }
    void automaticContourIgnoresAnnotationsAndDanglingLines() {
        auto e=shape();auto lines=edit::explode(e);Entity text;text.kind=Kind::Text;text.text="unused";text.points={{3,3}};lines.append(text);
        Entity dangling;dangling.points={e.points[0],{-5,-5}};lines.append(dangling);lines.append(lines.first());
        auto detected=contour::detect(lines);QVERIFY(!detected.isEmpty());QCOMPARE(contour::bounds(detected.first()),contour::bounds(e));
        auto r=generate(detected.first(),Options{});QCOMPARE(r.pcs.size(),4);
    }
    void geometricBoundsAndContourAssembly() {
        auto e=shape();e.constantWidth=2;
        QCOMPARE(contour::bounds(e).width(),65.3);QVERIFY(e.bounds().width()>67);
        auto thin=e;thin.constantWidth=0;auto lines=edit::explode(thin);std::reverse(lines.begin(),lines.end());
        auto joined=contour::assemble(lines);QCOMPARE(joined.size(),1);QCOMPARE(contour::bounds(joined[0]),contour::bounds(e));
        lines.append(lines.first());QVERIFY_EXCEPTION_THROWN(contour::assemble(lines),std::runtime_error);
        lines.removeLast();lines.removeLast();QVERIFY_EXCEPTION_THROWN(contour::assemble(lines),std::runtime_error);
        Entity bow;bow.kind=Kind::Polyline;bow.closed=true;bow.points={{0,0},{10,10},{0,10},{10,0}};QVERIFY_EXCEPTION_THROWN(contour::validate(bow),std::runtime_error);
    }
    void curvedBoundsAndNoMirror() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{10,0}};e.bulges={1,1};
        QCOMPARE(contour::bounds(e).width(),10.);QVERIFY(std::abs(contour::bounds(e).height()-10)<1e-9);
        auto joined=contour::assemble(edit::explode(e));QVERIFY(std::abs(joined.first().area()-e.area())<1e-8);
        Options o;o.rails=false;o.automaticBridges=false;o.alternateRows=true;
        auto r=generate(shape(),o);QCOMPARE(r.pcs.size(),4);
        QCOMPARE(r.pcs[0].points[1]-r.pcs[0].points[0],QPointF(65.3,0));
        QVERIFY(geo::length(r.pcs[2].points[1]-r.pcs[2].points[0],{-65.3,0})<1e-9);
        for(const auto& pcs:r.pcs)QVERIFY(geo::signedArea(pcs.points)>0);
    }
    void arrayDimensionsAndRoundtrip() {
        Options o;o.rails=false;o.automaticBridges=false;o.gapX=5;o.gapY=3;
        auto r=generate(shape(),o);
        QVERIFY(std::abs(r.arrayBounds.width()-135.6)<1e-9);QVERIFY(std::abs(r.arrayBounds.height()-48.8)<1e-9);
        auto d=drawing(r,o);auto bytes=io::DxfAdapter::serialize(d);auto reloaded=io::DxfAdapter::parse(bytes);
        QCOMPARE(reloaded.entities.size(),d.entities.size());int count=0;
        for(const auto& e:reloaded.entities)if(e.kind==Kind::Dimension){++count;QCOMPARE(e.dimensionFormat,1);QCOMPARE(e.dimensionPrecision,3);
            auto expected=QString::number(geo::length(e.points[0],e.points[1]),'f',3);QVERIFY(dimension::label(e,4).endsWith(expected));QVERIFY(!dimension::label(e,4).contains("mil"));}
        QCOMPARE(count,6);QVERIFY(bytes.contains("ARRAY 135.600"));QVERIFY(bytes.contains("PCS 65.300"));
        o.gapX=7;auto changed=generate(shape(),o);QVERIFY(std::abs(changed.arrayBounds.width()-137.6)<1e-9);
    }
    void fixedFitAndOverlap() {
        Options o;o.rails=false;o.automaticBridges=false;o.fixedPanel=true;o.fitCount=true;o.panelWidth=200;o.panelHeight=100;
        auto r=generate(shape(),o);QCOMPARE(r.columns,2);QCOMPARE(r.rows,3);QCOMPARE(r.panelBounds.size(),QSizeF(200,100));
        o.fitCount=false;o.columns=4;QVERIFY_EXCEPTION_THROWN(generate(shape(),o),std::runtime_error);
        o.fixedPanel=false;o.columns=2;o.explicitPitch=true;o.pitchX=10;o.pitchY=10;QVERIFY_EXCEPTION_THROWN(generate(shape(),o),std::runtime_error);
        o.explicitPitch=false;o.gapX=0.1;o.minimumGap=0.2;QVERIFY_EXCEPTION_THROWN(generate(shape(),o),std::runtime_error);
    }
    void frameBridgesAndVoids() {
        Options o;auto r=generate(shape(),o);QVERIFY(!r.bridges.isEmpty());QVERIFY(r.fused.size()>1);
        QPainterPath material;material.setFillRule(Qt::OddEvenFill);
        for(const auto& e:r.fused)material.addPath(contour::region(e,o.tolerance));
        QVERIFY(material.contains(r.arrayBounds.topLeft()+QPointF(5,5)));
        QVERIFY(!material.contains({r.panelBounds.width()/2,o.railWidth+0.5}));
        for(const auto& e:r.fused)contour::validate(e,o.tolerance);
        auto d=drawing(r,o,true);for(const auto& e:d.entities)QVERIFY(e.layer!="PANEL_PCS"&&e.layer!="PANEL_FRAME");
        o.automaticBridges=false;o.bridges={{{1000,1000},{1001,1001},1}};QVERIFY_EXCEPTION_THROWN(generate(shape(),o),std::runtime_error);
        o.bridges={{{6,6},{2,6},1000}};QVERIFY_EXCEPTION_THROWN(generate(shape(),o),std::runtime_error);
    }
    void productionSourceContours() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_SOURCE");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_SOURCE to the original E2 FPC drawing.");
        auto d=io::DxfAdapter::read(path);QVector<Entity> edges;
        // Explicit source outline fixture (including the revised bowl), not set.dxf.
        // This tests geometry, not approval of the final manufacturing revision.
        QStringList handles{"176","177","178","179","17A","17B","17C","17D","17E","1B3","120A","120B","120C","120D","120E","120F","1210","1209","185","186","187","188","189","18A","18B","18C","1E7","1F3","1F4","1F5","1F6","1F7","1F8","1F1","1E5","18E","18F","190","191"};
        auto extra=qEnvironmentVariable("CAD_TEST_PANEL_HANDLES");if(!extra.isEmpty())handles=extra.split(',');
        // The native parser uses record ordinals, not DXF handles, as sourceKey.
        QFile file(path);QVERIFY(file.open(QIODevice::ReadOnly));auto lines=file.readAll().split('\n');QHash<QString,QString> keys;
        int ordinal=-1;QString handle;
        for(int i=0;i+1<lines.size();i+=2){int code=lines[i].trimmed().toInt();auto v=QString::fromLatin1(lines[i+1].trimmed());if(code==0){if(!handle.isEmpty())keys.insert(handle,QString::number(ordinal));handle.clear();++ordinal;}if(code==5)handle=v;}
        for(const auto& h:handles){bool found=false;for(const auto& e:d.entities)if(e.sourceKey==keys.value(h)){edges.append(e);found=true;break;}QVERIFY2(found,qPrintable("Missing handle "+h));}
        auto loops=contour::assemble(edges,0.001);QCOMPARE(loops.size(),1);auto b=contour::bounds(loops.first());
        QVector<Entity> roi;for(const auto& e:d.entities)if(!e.readOnly&&(e.kind==Kind::Line||e.kind==Kind::Arc||e.kind==Kind::Polyline||e.kind==Kind::Rectangle)) {
            auto bounds=contour::bounds(e);auto region=QRectF(110.94,150.58,65.34,22.94);
            if(region.contains(bounds.topLeft())&&region.contains(bounds.bottomRight()))roi.append(e);
        }
        auto detected=contour::detect(roi);bool match=false;for(const auto& e:detected){auto db=contour::bounds(e);if(std::abs(db.width()-65.3)<0.001&&std::abs(db.height()-22.9)<0.001)match=true;}
        for(const auto& e:detected)qInfo()<<"Detected"<<contour::bounds(e)<<"area"<<e.area();
        QVERIFY2(match,"Automatic detection must find the E2 single-PCS outline without using set.dxf");
        qInfo()<<"Automatically detected candidates:"<<detected.size()<<"first"<<contour::bounds(detected.first());
        QVERIFY(std::abs(b.width()-65.3)<0.001);QVERIFY(std::abs(b.height()-22.9)<0.001);
        Options o;auto r=generate(loops.first(),o);QCOMPARE(r.pcs.size(),4);
        auto dir=loops.first().points[1]-loops.first().points[0];QVERIFY(geo::length(r.pcs.first().points[1]-r.pcs.first().points[0],dir)<1e-8);
        auto design=drawing(r,o);auto fused=drawing(r,o,true,true,true);
        auto output=qEnvironmentVariable("CAD_TEST_PANEL_OUTPUT");
        if(!output.isEmpty()){io::DxfAdapter::write(design,output+"-design.dxf");io::DxfAdapter::write(fused,output+"-fused.dxf");}
        qInfo()<<"Source PCS:"<<b<<"ARRAY:"<<r.arrayBounds<<"SET:"<<r.panelBounds;
    }
};
QTEST_GUILESS_MAIN(PanelizationTests)
#include "PanelizationTests.moc"
