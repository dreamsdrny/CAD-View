#include "engineering/FpcMaterialPlanner.h"
#include "engineering/PanelModePlanner.h"
#include "core/ContourOperations.h"
#include "io/DxfAdapter.h"
#include <QtTest>
#include <QFile>
#include <algorithm>

using namespace cad;
using namespace cad::engineering;
class FpcMaterialTests : public QObject {
    Q_OBJECT
    Entity pcs() const {Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{65.3,0},{65.3,14.4},{48,14.4},{48,22.9},{36,22.9},{36,12.1},{0,12.1}};return e;}
private slots:
    void automaticModeComputesShipmentWithoutPitch() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};
        panel::Options o;o.fixedPanel=true;o.panelWidth=62;o.panelHeight=32;o.left=o.right=o.bottom=o.top=0;
        o.rails=false;o.automaticBridges=false;o.minimumGap=1;o.explicitPitch=true;o.gapX=o.gapY=o.pitchX=o.pitchY=9999;
        fpc::Material m;m.width=150;m.height=100;m.left=m.right=m.bottom=m.top=5;m.availablePanels=3;m.order=100;m.yieldPercent=90;
        panel::NestSettings budget;budget.maxChecks=10000;budget.maxMilliseconds=2000;
        auto result=panel::compareModes(e,o,m,panel::LayoutStrategy::Automatic,budget);
        // Automatic now also compares the classic layouts; pick the automatic row.
        QCOMPARE(result.candidates.size(),5);
        const auto* cp=&result.candidates.first();
        for(const auto& cand:result.candidates)if(cand.strategy==panel::LayoutStrategy::Automatic)cp=&cand;
        const auto& c=*cp;QVERIFY2(c.valid,qPrintable(c.message));QVERIFY(c.result.pcs.size()>=9);QVERIFY(c.material);
        QCOMPARE(c.material->metrics.piecesPerPanel,c.material->metrics.setsPerPanel*c.result.pcs.size());
        QCOMPARE(c.material->metrics.availableShipment,qint64(std::floor(c.material->metrics.piecesPerPanel*3*0.9+1e-9)));
    }
    void modeComparisonPreservesPitchCurrentLayoutAndFailureReasons() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{6,10},{6,8},{0,8}};
        panel::Options o;o.fixedPanel=true;o.panelWidth=56;o.panelHeight=34;o.rows=o.columns=1;
        o.explicitPitch=true;o.pitchX=o.gapX=22;o.pitchY=o.gapY=12;o.minimumGap=0.5;
        o.mirrorX=true;o.railTop=o.railBottom=false;o.railWidth=3;o.railClearance=0;
        o.left=o.right=3;o.top=o.bottom=0;
        fpc::Material m;m.width=150;m.height=100;m.left=m.right=m.bottom=m.top=5;m.order=100;m.availablePanels=3;m.yieldPercent=90;
        panel::NestSettings limits;limits.maxChecks=100;limits.maxMilliseconds=50;limits.quarterTurn=false;
        auto compared=panel::compareModes(e,o,m,panel::LayoutStrategy::CompareAll,limits);
        QCOMPARE(compared.candidates.size(),5);
        const auto& current=compared.candidates[0];const auto& regular=compared.candidates[1];
        QCOMPARE(current.strategy,panel::LayoutStrategy::Current);QVERIFY2(current.valid,qPrintable(current.message));
        QCOMPARE(current.result.pcs.size(),1);QCOMPARE(current.options.rows,1);QCOMPARE(current.options.columns,1);
        QVERIFY2(regular.valid,qPrintable(regular.message));QCOMPARE(regular.result.pcs.size(),6);
        QCOMPARE(regular.options.rows,3);QCOMPARE(regular.options.columns,2);QVERIFY(!regular.options.fitCount);
        QVERIFY(regular.options.explicitPitch);QCOMPARE(regular.options.pitchX,22.);QCOMPARE(regular.options.pitchY,12.);
        QVERIFY(regular.options.gapX<1&&regular.options.gapY<1); // not the UI's pitch values
        QVERIFY(regular.options.mirrorX);QVERIFY(!regular.options.railTop&&!regular.options.railBottom);
        QVERIFY(regular.message.contains("镜像")&&regular.message.contains("步距"));QVERIFY(regular.material);
        const auto& metrics=regular.material->metrics;
        QCOMPARE(metrics.piecesPerPanel,metrics.setsPerPanel*6);QVERIFY(metrics.setsPerPanel>0);
        QCOMPARE(metrics.availableShipment,qint64(std::floor(metrics.piecesPerPanel*3*0.9+1e-9)));
        for(const auto& c:compared.candidates)if(c.valid)QCOMPARE(panel::generate(e,c.options,true).pcs.size(),c.result.pcs.size());
        // A failed current layout must not abort comparison or lose its reason.
        o.rows=10;auto failed=panel::compareModes(e,o,m,panel::LayoutStrategy::Regular,limits);
        QCOMPARE(failed.candidates.size(),2);QVERIFY(!failed.candidates[0].valid);QVERIFY(!failed.candidates[0].message.isEmpty());
        QVERIFY(failed.candidates[1].valid);QCOMPARE(failed.candidates[1].result.pcs.size(),6);
        o.pitchX=1;failed=panel::compareModes(e,o,m,panel::LayoutStrategy::Regular,limits);
        for(const auto& c:failed.candidates){QVERIFY(!c.valid);QVERIFY(!c.message.isEmpty());}
        auto stopped=panel::compareModes(e,o,m,panel::LayoutStrategy::CompareAll,limits,[]{return true;});
        QVERIFY(stopped.cancelled);QVERIFY(stopped.candidates.isEmpty());
    }
    void modeComparisonChecksGeometryAndMaterialOutput() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{100,200},{112,200},{112,209},{138.841,209},{138.841,218},{112,218},{112,227.524},{100,227.524}};
        Entity slot;slot.kind=Kind::Polyline;slot.closed=true;slot.points={{102,202},{106,202},{106,206},{102,206}};
        panel::Options o;o.fixedPanel=true;o.panelWidth=110;o.panelHeight=65;o.rails=false;o.automaticBridges=false;o.innerContours={slot};o.minimumGap=0.2;
        fpc::Material m;m.width=250;m.height=150;m.left=m.right=m.top=m.bottom=5;m.gapX=m.gapY=2;m.availablePanels=3;m.order=100;m.yieldPercent=90;m.delivery=fpc::Delivery::Pieces;
        panel::NestSettings limits;limits.quarterTurn=false;limits.maxChecks=30000;limits.maxMilliseconds=5000;
        auto compared=panel::compareModes(e,o,m,panel::LayoutStrategy::CompareAll,limits);QVERIFY(!compared.cancelled);QCOMPARE(compared.candidates.size(),4);
        for(int i=0;i<compared.candidates.size();++i){const auto& c=compared.candidates[i];QCOMPARE(int(c.strategy),i);if(!c.valid)continue;
            QVERIFY(c.material);const auto& x=c.material->metrics;QCOMPARE(c.result.pcs.size(),c.material->set.units);QCOMPARE(x.piecesPerPanel,x.setsPerPanel*c.result.pcs.size());
            QVERIFY(std::abs(x.setPanelUtilization-100.*x.setsPerPanel*110*65/(250.*150))<1e-8);
            QCOMPARE(x.availableShipment,qint64(std::floor(x.piecesPerPanel*3*0.9+1e-9)));QVERIFY(x.expectedShipment>=m.order);
            auto detailed=fpc::drawing(m,*c.material,true);int copies=0;for(const auto& item:detailed.entities)if(item.layer=="WPNL_SET_SLOT")++copies;QCOMPARE(qint64(copies),x.piecesPerPanel);
            auto check=panel::generate(e,c.options,true);QCOMPARE(check.pcs.size(),c.result.pcs.size());}
        auto cancelled=panel::compareModes(e,o,m,panel::LayoutStrategy::CompareAll,limits,[]{return true;});QVERIFY(cancelled.cancelled);QVERIFY(cancelled.candidates.isEmpty());
        auto noFit=m;noFit.width=noFit.height=20;auto one=panel::compareModes(e,o,noFit,panel::LayoutStrategy::Regular,limits);QVERIFY(one.candidates.first().valid);QVERIFY(!one.candidates.first().material);
        auto bad=m;bad.yieldPercent=0;QVERIFY_EXCEPTION_THROWN(panel::compareModes(e,o,bad,panel::LayoutStrategy::CompareAll,limits),std::runtime_error);
    }
    void detailedWpnlRetainsRoundedFramesAndAux() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{20,0},{20,10},{0,10}};
        panel::Options o;o.fixedPanel=true;o.panelWidth=80;o.panelHeight=50;o.rows=o.columns=1;o.rails=false;o.automaticBridges=false;o.frameRadius=2;
        o.aux={{panel::AuxFeature::Kind::ToolingHole,{3,3},1},{panel::AuxFeature::Kind::Fiducial,{77,47},0.5},{panel::AuxFeature::Kind::MarkSquare,{10,40},4.5}};
        auto set=fpc::fromPanel("aux",panel::generate(e,o,false),o);fpc::Material m;m.width=200;m.height=180;
        auto schemes=fpc::compare(m,{set});QVERIFY(!schemes.isEmpty());bool rotated=false;
        for(const auto& scheme:schemes){auto d=fpc::drawing(m,scheme,true);int frames=0,tooling=0,fiducials=0,marks=0;
            for(const auto& x:d.entities){if(x.layer=="FPC_SET"){++frames;QCOMPARE(x.points.size(),8);QCOMPARE(x.bulges.size(),8);}if(x.layer=="WPNL_SET_TOOLING")++tooling;if(x.layer=="WPNL_SET_FIDUCIAL")++fiducials;if(x.layer=="WPNL_SET_MARK")++marks;}
            QCOMPARE(qint64(frames),scheme.metrics.setsPerPanel);QCOMPARE(tooling,frames);QCOMPARE(fiducials,frames);QCOMPARE(marks,frames);
            for(const auto& p:scheme.layout.placements){rotated|=p.rotation!=0;QPointF pos=o.aux[0].position;if(p.rotation==90)pos={set.height-pos.y(),pos.x()};
                else if(p.rotation==180)pos={set.width-pos.x(),set.height-pos.y()};else if(p.rotation==270)pos={pos.y(),set.width-pos.x()};
                pos+=p.box.topLeft();bool found=false;
                for(const auto& x:d.entities)if(x.layer=="WPNL_SET_TOOLING"&&geo::length(x.points[0],pos)<1e-8)found=true;
                QVERIFY(found);}
            auto reload=io::DxfAdapter::parse(io::DxfAdapter::serialize(d));QCOMPARE(reload.entities.size(),d.entities.size());}
        QVERIFY(rotated);
    }
    void wpnlCouponsMixedSetsAndCutting() {
        fpc::Material m;m.width=200;m.height=150;m.left=m.right=m.top=m.bottom=5;m.gapX=m.gapY=2;m.coupon={true,true,80,8,2,2};m.order=100;
        fpc::SetSpec s;s.width=60;s.height=40;s.units=4;s.unitArea=100;auto schemes=fpc::compare(m,{s});QVERIFY(!schemes.isEmpty());for(const auto& scheme:schemes){QCOMPARE(scheme.layout.coupons.size(),2);fpc::validateScheme(m,scheme);auto d=fpc::drawing(m,scheme);int coupons=0;for(const auto& e:d.entities)if(e.layer=="WPNL_COUPON"&&e.kind==Kind::Polyline)++coupons;QCOMPARE(coupons,2);}
        auto bad=schemes.first();bad.layout.coupons[0].moveTopLeft(bad.layout.placements.first().box.topLeft());QVERIFY_EXCEPTION_THROWN(fpc::calculateScheme(m,bad),std::runtime_error);
        fpc::Stock stock;stock.width=500;stock.height=400;auto cut=fpc::cutStock(stock,m.width,m.height);QVERIFY(!cut.panels.isEmpty());QVERIFY(cut.utilization<=100);auto output=fpc::cuttingDrawing(stock,m,schemes.first());int panels=0;for(const auto& e:output.entities)if(e.layer.startsWith("CUT_WPNL"))++panels;QCOMPARE(panels,cut.panels.size());
        panel::Options o;o.rows=o.columns=1;auto a=fpc::fromPanel("A",panel::generate(pcs(),o,false),o);o.columns=2;auto b=fpc::fromPanel("B",panel::generate(pcs(),o,false),o);m.coupon.enabled=false;m.width=300;m.height=250;m.delivery=fpc::Delivery::CompleteSets;auto mixed=fpc::compareAB(m,a,b);QVERIFY(!mixed.isEmpty());for(const auto& scheme:mixed){QVERIFY(scheme.alternative);qint64 count=0;for(const auto& p:scheme.layout.placements)count+=p.variant?b.units:a.units;QCOMPARE(count,scheme.metrics.piecesPerPanel);fpc::validateScheme(m,scheme);QVERIFY(scheme.metrics.expectedShipment>=m.order);}
        auto mixedCsv=fpc::csv(m,mixed);QVERIFY(mixedCsv.contains("B每SETPCS"));
        auto other=b;other.source.points[0]+=QPointF(1,0);QVERIFY_EXCEPTION_THROWN(fpc::compareAB(m,a,other),std::runtime_error);
        m.staggered=true;m.alternateRows=true;auto rows=fpc::pack(m,a.width,a.height);bool stagger=false,alternate=false;for(const auto& l:rows){stagger|=l.method.contains("错位");alternate|=l.method.contains("交替");fpc::validateLayout(m,a,l);}QVERIFY(stagger&&alternate);
    }
    void comprehensiveOccupancyCoversCouponsAndBreaks() {
        // Coupons and through-break bands consume real WPNL material; the
        // comprehensive occupancy must count them on top of the SET boxes while
        // the headline utilization stays SET-area based.
        fpc::Material m;m.width=200;m.height=150;m.left=m.right=m.top=m.bottom=5;m.gapX=m.gapY=2;m.coupon={true,true,80,8,2,2};m.order=100;
        fpc::SetSpec s;s.width=60;s.height=40;s.units=4;s.unitArea=100;
        auto schemes=fpc::compare(m,{s});QVERIFY(!schemes.isEmpty());
        for(const auto& scheme:schemes){
            const auto& x=scheme.metrics;QCOMPARE(scheme.layout.coupons.size(),2);
            QVERIFY(std::abs(x.couponArea-2.*80.*8.)<1e-6);
            QCOMPARE(x.breakArea,0.);
            QCOMPARE(x.occupiedArea,x.setsPerPanel*x.setArea+x.couponArea+x.breakArea);
            QVERIFY(x.occupiedArea>x.setsPerPanel*x.setArea+1e-9);
            QVERIFY(x.occupiedPanelUtilization>x.setPanelUtilization+1e-9);
            QVERIFY(x.occupiedPanelUtilization<=100+1e-8);
        }
        fpc::Material b;b.width=200;b.height=150;b.left=b.right=b.top=b.bottom=5;b.gapX=b.gapY=2;b.allowRotate=false;b.mixedOrientations=false;
        b.breaks={true,4,1,0};
        auto bs=fpc::compare(b,{s});QVERIFY(!bs.isEmpty());
        const auto& y=bs.first().metrics;
        QVERIFY(y.breakArea>0);
        QCOMPARE(y.couponArea,0.);
        QCOMPARE(y.occupiedArea,y.setsPerPanel*y.setArea+y.couponArea+y.breakArea);
        QVERIFY(y.occupiedPanelUtilization>y.setPanelUtilization+1e-9);
    }
    void wpnlBreaksReserveGapsAndRejectImpossible() {
        fpc::Material m;m.width=200;m.height=150;m.left=m.right=m.top=m.bottom=5;m.gapX=m.gapY=2;m.allowRotate=false;m.mixedOrientations=false;
        fpc::SetSpec s;s.width=60;s.height=40;s.units=4;s.unitArea=100;
        m.breaks={true,4,1,0};auto schemes=fpc::compare(m,{s});QVERIFY(!schemes.isEmpty());bool horizontal=false;
        for(const auto& scheme:schemes){
            auto lines=fpc::findBreaks(m,scheme.layout);QCOMPARE(lines.size(),1);QVERIFY(lines.first().horizontal);horizontal=true;
            QCOMPARE(fpc::breakPieceCount(m,scheme.layout),2);
            // The 4 mm slot must sit entirely inside a gap, never cross a SET.
            QRectF band(0,lines.first().coordinate-2,m.width,4);
            bool below=false,above=false;
            for(const auto& p:scheme.layout.placements){QVERIFY(!band.intersects(p.box));if(p.box.bottom()<=band.top()+1e-6)below=true;if(p.box.top()>=band.bottom()-1e-6)above=true;}
            QVERIFY(below&&above);
        }
        QVERIFY(horizontal);
        auto d=fpc::drawing(m,schemes.first());int bands=0,arrows=0;for(const auto& e:d.entities){if(e.layer=="WPNL_BREAK")++bands;if(e.layer=="WPNL_BREAK_DIM")++arrows;}QCOMPARE(bands,1);QCOMPARE(arrows,1);
        auto reload=io::DxfAdapter::parse(io::DxfAdapter::serialize(d));bool widthKept=false;for(const auto& e:reload.entities)if(e.layer=="WPNL_BREAK"){widthKept=true;QVERIFY(e.maximumWidth()>3.99);}QVERIFY(widthKept);
        m.breaks={true,4,1,1};auto both=fpc::compare(m,{s});QVERIFY(!both.isEmpty());for(const auto& scheme:both){QCOMPARE(fpc::findBreaks(m,scheme.layout).size(),2);QCOMPARE(fpc::breakPieceCount(m,scheme.layout),4);}
        m.breaks={true,4,0,5};QVERIFY_EXCEPTION_THROWN(fpc::findBreaks(m,both.first().layout),std::runtime_error);
        m.breaks={false,4,1,0};QVERIFY_EXCEPTION_THROWN(fpc::findBreaks(m,both.first().layout),std::runtime_error);
        m.breaks={true,4,1,0};m.coupon={true,true,80,8,2,1};auto together=fpc::compare(m,{s});QVERIFY(!together.isEmpty());
        for(const auto& scheme:together){QCOMPARE(scheme.layout.coupons.size(),1);QCOMPARE(fpc::findBreaks(m,scheme.layout).size(),1);}
    }
    void autoCountEnumerationAndWhiteOilRequireActualRail() {
        fpc::Material m;m.width=100;m.height=80;m.allowRotate=false;m.mixedOrientations=false;Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{5,0},{5,4},{0,4}};
        panel::Options o;o.rails=false;o.automaticBridges=false;o.left=o.right=o.top=o.bottom=1;
        fpc::SearchOptions settings;settings.automaticCounts=true;settings.nested=false;settings.allowPcsQuarterTurn=false;settings.minPieces=settings.maxPieces=10;settings.maxRows=settings.maxColumns=1;auto found=fpc::search(m,e,o,settings);QVERIFY(!found.schemes.isEmpty());for(const auto& s:found.schemes)QCOMPARE(s.set.units,10);
        auto set=fpc::fromPanel("rail",panel::generate(e,o,false),o);auto schemes=fpc::compare(m,{set});QVERIFY(!schemes.isEmpty());m.whiteOil=true;QVERIFY_EXCEPTION_THROWN(fpc::drawing(m,schemes.first()),std::runtime_error);
        o.rails=true;o.railWidth=4.5;o.railClearance=2;o.left=o.right=o.top=o.bottom=6.5;set=fpc::fromPanel("wide rail",panel::generate(e,o,false),o);schemes=fpc::compare(m,{set});QVERIFY(!schemes.isEmpty());auto d=fpc::drawing(m,schemes.first());int marks=0;for(const auto& x:d.entities)if(x.layer=="SET_WHITE_OIL"){++marks;QCOMPARE(x.area(),20.25);}QCOMPARE(qint64(marks),schemes.first().metrics.setsPerPanel);
    }
    void independentNestedSetDetailedMaterialPreservesPlacements() {
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{12,0},{12,9},{38.841,9},{38.841,18},{12,18},{12,27.524},{0,27.524}};
        panel::Options o;o.fixedPanel=true;o.panelWidth=110;o.panelHeight=65;o.rails=false;o.automaticBridges=false;
        panel::NestSettings settings;settings.quarterTurn=false;auto nested=panel::nest(e,o,settings);QVERIFY(nested.pieces>0);
        auto panel=panel::generate(e,nested.options,false);auto set=fpc::fromPanel("nested",panel,nested.options);QCOMPARE(set.units,nested.pieces);QVERIFY(set.options.independent);
        fpc::Material m;m.width=150;m.height=250;m.order=123;m.availablePanels=4;m.yieldPercent=95;m.delivery=fpc::Delivery::CompleteSets;
        auto schemes=fpc::compare(m,{set});QVERIFY(!schemes.isEmpty());for(const auto& scheme:schemes){auto d=fpc::drawing(m,scheme,true);int count=0;for(const auto& item:d.entities)if(item.layer=="FPC_PCS"){++count;QVERIFY(std::abs(item.area()-e.area())<1e-6);}QCOMPARE(qint64(count),scheme.metrics.piecesPerPanel);QCOMPARE(scheme.metrics.expectedShipment%set.units,qint64(0));auto reload=io::DxfAdapter::parse(io::DxfAdapter::serialize(d));QCOMPARE(reload.entities.size(),d.entities.size());}
    }
    void exactGridMarginsAndNoOverlap() {
        fpc::Material m;m.width=200;m.height=150;m.left=m.right=m.top=m.bottom=5;m.gapX=m.gapY=2;m.allowRotate=false;
        fpc::SetSpec s;s.width=60;s.height=40;s.units=4;s.unitArea=100;
        auto layouts=fpc::pack(m,s.width,s.height);QCOMPARE(layouts.size(),1);QCOMPARE(layouts.first().placements.size(),9);
        auto x=fpc::calculate(m,s,layouts.first());QCOMPARE(x.setsPerPanel,qint64(9));QCOMPARE(x.piecesPerPanel,qint64(36));QCOMPARE(x.setPanelUtilization,72.);QCOMPARE(x.pcsSetUtilization,100./6.);
        QCOMPARE(x.pcsPanelUtilization,100.*100*36/(200.*150));QCOMPARE(x.pcsWorkUtilization,100.*100*36/(190.*140));
        auto bad=layouts.first();bad.placements[1].box.translate(-20,0);QVERIFY_EXCEPTION_THROWN(fpc::calculate(m,s,bad),std::runtime_error);
        bad=layouts.first();bad.placements[0].box.translate(-10,0);QVERIFY_EXCEPTION_THROWN(fpc::calculate(m,s,bad),std::runtime_error);
        m.left=200;QVERIFY_EXCEPTION_THROWN(fpc::pack(m,60,40),std::runtime_error);
    }
    void mixedRotationImprovesOutput() {
        fpc::Material m;m.width=m.height=100;m.left=m.right=m.top=m.bottom=0;m.gapX=m.gapY=0;m.allowRotate=true;m.mixedOrientations=true;
        auto layouts=fpc::pack(m,60,40);QVERIFY(layouts.first().placements.size()>2);fpc::SetSpec s;s.width=60;s.height=40;
        for(const auto& l:layouts)fpc::validateLayout(m,s,l);
        m.allowRotate=false;layouts=fpc::pack(m,60,40);QCOMPARE(layouts.first().placements.size(),2);for(const auto& p:layouts.first().placements)QCOMPARE(p.rotation,0);
    }
    void variedMaterialSizesDirectionsAndProcessLimits() {
        for(int seed=1;seed<=100;++seed){fpc::Material m;m.width=130+seed*3;m.height=170+seed*2;m.left=seed%7;m.right=seed%9;m.bottom=seed%5;m.top=seed%11;m.gapX=(seed%4)*0.5;m.gapY=(seed%3)*0.7;m.allowRotate=seed%2;m.mixedOrientations=true;
            fpc::SetSpec set;set.width=35+seed%13;set.height=47+seed%17;set.units=seed%8+1;
            for(const auto& layout:fpc::pack(m,set.width,set.height)){fpc::validateLayout(m,set,layout);auto x=fpc::calculate(m,set,layout);QVERIFY(x.setPanelUtilization<=100+1e-8);QVERIFY(x.setWorkUtilization<=100+1e-8);}
        }
        fpc::Material m;panel::Options process;fpc::SearchOptions limits;limits.minSetWidth=120;limits.maxSetWidth=180;limits.maxSetHeight=130;limits.minPieces=4;limits.maxRows=limits.maxColumns=3;limits.maxPieces=9;
        auto result=fpc::search(m,pcs(),process,limits);QVERIFY(!result.schemes.isEmpty());for(const auto& s:result.schemes){QVERIFY(s.set.units>=4);QVERIFY(s.set.width>=120);QVERIFY(s.set.width<=180);QVERIFY(s.set.height<=130);}
    }
    void shipmentRoundingPiecesVsCompleteSets() {
        fpc::Material m;m.width=m.height=100;m.left=m.right=m.top=m.bottom=0;m.gapX=m.gapY=0;m.allowRotate=false;m.order=101;m.availablePanels=3;m.yieldPercent=95;
        fpc::SetSpec s;s.width=s.height=50;s.units=6;auto layout=fpc::pack(m,50,50).first();
        auto x=fpc::calculate(m,s,layout);QCOMPARE(x.piecesPerPanel,qint64(24));QCOMPARE(x.panelsRequired,qint64(5));QCOMPARE(x.expectedShipment,qint64(114));QCOMPARE(x.availableShipment,qint64(68));
        m.delivery=fpc::Delivery::CompleteSets;x=fpc::calculate(m,s,layout);QCOMPARE(x.panelsRequired,qint64(5));QCOMPARE(x.expectedShipment,qint64(114));QCOMPARE(x.availableShipment,qint64(66));
        m.order=23;m.yieldPercent=100;m.delivery=fpc::Delivery::Pieces;x=fpc::calculate(m,s,layout);QCOMPARE(x.panelsRequired,qint64(1));QCOMPARE(x.excess,qint64(1));
        m.order=0;x=fpc::calculate(m,s,layout);QCOMPARE(x.panelsRequired,qint64(0));QCOMPARE(x.expectedShipment,qint64(0));
        m.yieldPercent=0;QVERIFY_EXCEPTION_THROWN(fpc::calculate(m,s,layout),std::runtime_error);
    }
    void roundingAtVariedOrdersAndYields() {
        fpc::Material m;m.width=100;m.height=100;m.left=m.right=m.top=m.bottom=0;m.gapX=m.gapY=0;m.allowRotate=false;fpc::SetSpec s;s.width=s.height=50;s.units=6;auto layout=fpc::pack(m,50,50).first();
        for(double rate:{100.,99.8,95.,50.,1.})for(int order:{1,6,23,24,25,99,100,101,10000})for(auto delivery:{fpc::Delivery::Pieces,fpc::Delivery::CompleteSets}) {
            m.yieldPercent=rate;m.order=order;m.delivery=delivery;auto x=fpc::calculate(m,s,layout);QVERIFY(x.expectedShipment>=order);
            auto prior=delivery==fpc::Delivery::Pieces?qint64(std::floor((x.panelsRequired-1)*x.piecesPerPanel*rate/100+1e-9)):qint64(std::floor((x.panelsRequired-1)*x.setsPerPanel*rate/100+1e-9))*s.units;
            QVERIFY(prior<order);if(delivery==fpc::Delivery::CompleteSets)QCOMPARE(x.expectedShipment%s.units,qint64(0));
        }
    }
    void unknownAreaAndExplicitFormulas() {
        fpc::Material m;fpc::SetSpec s;s.width=107.2;s.height=194.41;s.units=6;s.left=s.right=s.top=s.bottom=5;
        auto layouts=fpc::pack(m,s.width,s.height);auto x=fpc::calculate(m,s,layouts.first());QVERIFY(!x.trueAreaKnown);
        QVERIFY(std::abs(x.setPanelUtilization-100*x.setsPerPanel*s.width*s.height/(m.width*m.height))<1e-10);
        s.unitArea=100;x=fpc::calculate(m,s,layouts.first());QVERIFY(x.trueAreaKnown);QVERIFY(x.pcsSetInnerUtilization>x.pcsSetUtilization);
        s.unitArea=s.width*s.height;QVERIFY_EXCEPTION_THROWN(fpc::calculate(m,s,layouts.first()),std::runtime_error);
    }
    void headlineUtilizationIsSetAreaOnly() {
        // The single panelization utilization is SET area * SET count / WPNL nominal
        // area; it must not change when the (auxiliary) PCS true area is supplied.
        fpc::Material m;m.width=200;m.height=150;m.left=m.right=m.top=m.bottom=0;m.gapX=m.gapY=0;m.allowRotate=false;
        fpc::SetSpec s;s.width=60;s.height=40;s.units=4;
        auto layout=fpc::pack(m,60,40).first();
        auto a=fpc::calculate(m,s,layout);
        s.unitArea=100;auto b=fpc::calculate(m,s,layout);
        QCOMPARE(a.setPanelUtilization,b.setPanelUtilization);
        QVERIFY(std::abs(b.setPanelUtilization-100.*b.setsPerPanel*60*40/(200.*150))<1e-9);
        QVERIFY(!a.trueAreaKnown);QVERIFY(b.trueAreaKnown);QVERIFY(b.pcsPanelUtilization>0);
    }
    void searchValidatesGeometryAndCancels() {
        fpc::Material m;panel::Options process;fpc::SearchOptions o;o.maxRows=o.maxColumns=3;o.maxPieces=9;o.maxResults=12;
        auto result=fpc::search(m,pcs(),process,o);QVERIFY(!result.schemes.isEmpty());QVERIFY(result.considered>0);QVERIFY(result.rejectedGeometry>0);
        for(const auto& scheme:result.schemes){fpc::validateLayout(m,scheme.set,scheme.layout);auto p=panel::generate(scheme.set.source,scheme.set.options,false);QCOMPARE(p.pcs.size(),scheme.set.units);QVERIFY(std::abs(p.panelBounds.width()-scheme.set.width)<1e-8);}
        QVERIFY_EXCEPTION_THROWN(fpc::search(m,pcs(),process,o,[]{return true;}),std::runtime_error);
        o.allowPcsQuarterTurn=false;process.rotation=270;o.maxSetWidth=100;o.maxSetHeight=160;
        result=fpc::search(m,pcs(),process,o);QVERIFY(!result.schemes.isEmpty());for(const auto& s:result.schemes){QCOMPARE(s.set.options.rotation,270);QVERIFY(s.set.width<=100);QVERIFY(s.set.height<=160);}
    }
    void productionFpcGeometryMaterialSearch() {
        auto path=qEnvironmentVariable("CAD_TEST_PANEL_REFERENCE");if(path.isEmpty())QSKIP("Set CAD_TEST_PANEL_REFERENCE for original E2 PCS material search.");
        auto d=io::DxfAdapter::read(path);QVector<Entity> selected;QRectF roi(110.94,150.58,65.34,22.94);
        for(const auto& e:d.entities)if(!e.readOnly&&(e.kind==Kind::Line||e.kind==Kind::Arc||e.kind==Kind::Polyline||e.kind==Kind::Rectangle)) {
            auto box=contour::bounds(e);if(roi.contains(box.topLeft())&&roi.contains(box.bottomRight()))selected.append(e);
        }
        auto candidates=contour::detect(selected);Entity source;
        for(const auto& e:candidates){auto b=contour::bounds(e);if(std::abs(b.width()-65.3)<0.001&&std::abs(b.height()-22.9)<0.001&&e.sourceAttributes!="panel-auto-approx"){source=e;break;}}
        QVERIFY(!source.points.isEmpty());fpc::Material m;m.order=5000;m.yieldPercent=96;m.availablePanels=25;panel::Options p;fpc::SearchOptions o;o.maxRows=o.maxColumns=3;o.maxPieces=9;o.maxResults=12;
        o.maxRows=o.maxColumns=4;o.maxPieces=16;
        auto result=fpc::search(m,source,p,o);QVERIFY(!result.schemes.isEmpty());
        for(const auto& s:result.schemes){fpc::validateLayout(m,s.set,s.layout);auto r=panel::generate(s.set.source,s.set.options,false);QCOMPARE(r.pcs.size(),s.set.units);QVERIFY(r.minimumGap+1e-8>=p.minimumGap||r.pcs.size()==1);QVERIFY(s.metrics.expectedShipment>=m.order);}
        for(int i=0;i<std::min(3,int(result.schemes.size()));++i){const auto& s=result.schemes[i];auto manufacturing=panel::generate(s.set.source,s.set.options,true);QVERIFY(!manufacturing.fused.isEmpty());QCOMPARE(manufacturing.pcs.size(),s.set.units);}
        const auto& best=result.schemes.first();qInfo()<<"E2 material best searched:"<<best.set.name<<best.set.width<<best.set.height<<"SET/Panel"<<best.metrics.setsPerPanel<<"PCS/Panel"<<best.metrics.piecesPerPanel<<"required"<<best.metrics.panelsRequired;
        auto output=qEnvironmentVariable("CAD_TEST_FPC_OUTPUT");if(!output.isEmpty()){auto drawing=fpc::drawing(m,best,true);io::DxfAdapter::write(drawing,output+"-E2.dxf");QFile file(output+"-E2.csv");QVERIFY(file.open(QIODevice::WriteOnly));file.write(fpc::csv(m,result.schemes).toUtf8());}
    }
    void documentAndCsvReopen() {
        fpc::Material m;m.width=250;m.height=180;panel::Options o;o.rows=o.columns=1;auto p=panel::generate(pcs(),o,false);auto s=fpc::fromPanel("sample,quoted\" SET",p,o);auto schemes=fpc::compare(m,{s});QVERIFY(!schemes.isEmpty());
        auto d=fpc::drawing(m,schemes.first(),true);auto loaded=io::DxfAdapter::parse(io::DxfAdapter::serialize(d));QCOMPARE(loaded.entities.size(),d.entities.size());
        int dimensions=0,pcsCount=0;for(const auto& e:loaded.entities){if(e.kind==Kind::Dimension)++dimensions;if(e.layer=="FPC_PCS")++pcsCount;}QCOMPARE(dimensions,2);QCOMPARE(pcsCount,schemes.first().metrics.piecesPerPanel);
        auto csv=fpc::csv(m,schemes);QCOMPARE(csv.front(),QChar(0xFEFF));QVERIFY(csv.contains("\"sample,quoted\"\" SET\""));
        auto output=qEnvironmentVariable("CAD_TEST_FPC_OUTPUT");if(!output.isEmpty()){io::DxfAdapter::write(d,output+".dxf");QFile file(output+".csv");QVERIFY(file.open(QIODevice::WriteOnly));file.write(csv.toUtf8());}
    }
    void csvNeutralizesSpreadsheetFormulas() {
        fpc::Material m;m.width=250;m.height=180;panel::Options o;o.rows=o.columns=1;auto p=panel::generate(pcs(),o,false);
        auto s=fpc::fromPanel("=1+1",p,o);auto schemes=fpc::compare(m,{s});QVERIFY(!schemes.isEmpty());
        auto csv=fpc::csv(m,schemes);QVERIFY(csv.contains("\"'=1+1\""));
        auto injected=fpc::fromPanel("+cmd|' /C calc'!A0",p,o);schemes=fpc::compare(m,{injected});QVERIFY(!schemes.isEmpty());
        csv=fpc::csv(m,schemes);QVERIFY(csv.contains("\"'+cmd|' /C calc'!A0\""));
    }
    void screenshotExampleRecalculatedNotHardcoded() {
        fpc::Material m;m.left=m.right=m.top=m.bottom=0;m.gapX=m.gapY=0;fpc::SetSpec a;a.name="1出6";a.width=107.2;a.height=194.41;a.units=6;auto b=a;b.name="1出4";b.width=107.4;b.height=165.24;b.units=4;
        auto result=fpc::compare(m,{a,b});QVERIFY(!result.isEmpty());for(const auto& s:result){QVERIFY(s.metrics.setPanelUtilization<=100+1e-8);QVERIFY(s.metrics.piecesPerPanel==s.set.units*s.layout.placements.size());}
        auto first=std::find_if(result.begin(),result.end(),[](const fpc::Scheme& s){return s.set.units==6;});QVERIFY(first!=result.end());
        qInfo()<<"Screenshot dimensions recalculated:"<<m.width<<m.height<<"mm; best for 6PCS SET:"<<first->metrics.setsPerPanel<<"SET,"<<first->metrics.piecesPerPanel<<"PCS,"<<first->metrics.setPanelUtilization<<"percent";
    }
};
QTEST_GUILESS_MAIN(FpcMaterialTests)
#include "FpcMaterialTests.moc"
