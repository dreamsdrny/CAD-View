#include "ExtTests.h"
#include "core/AdvancedEditing.h"
#include "core/Document.h"
#include "diagnostics/SelfTest.h"
#include "ai/AiClient.h"
#include "ai/AiContext.h"
#include "plugin/CommandRegistry.h"
#include "plugin/PluginInterface.h"
#include "io/DxfAdapter.h"
#include <QTemporaryDir>
#include <cmath>

using namespace cad;
void ExtTests::selfTestAllPass() {
    auto r=diag::runSelfTest();
    QVERIFY2(r.ok,qPrintable(r.report));
}
void ExtTests::booleanUnionDifferenceIntersection() {
    Entity a;a.kind=Kind::Rectangle;a.closed=true;a.points={{0,0},{10,0},{10,10},{0,10}};
    Entity b=a;b.points={{5,0},{15,0},{15,10},{5,10}};
    auto area=[](const QVector<Entity>& v){double s=0;for(const auto& e:v)s+=e.area();return s;};
    QVERIFY(std::abs(area(edit::booleanOp(a,b,edit::BoolOp::Union))-150)<1.0);
    QVERIFY(std::abs(area(edit::booleanOp(a,b,edit::BoolOp::Difference))-50)<1.0);
    QVERIFY(std::abs(area(edit::booleanOp(a,b,edit::BoolOp::Intersection))-50)<1.0);
}
void ExtTests::breakLengthenAlign() {
    Entity l;l.kind=Kind::Line;l.points={{0,0},{10,0}};
    auto p=edit::breakAt(l,{5,0});QCOMPARE(p.size(),2);
    QVERIFY(std::abs(edit::lengthen(l,2,1).length()-12)<1e-6);
    Entity v;v.kind=Kind::Line;v.points={{1,0},{1,1}};
    auto al=edit::align({v},{0,0},{1,0},{0,0},{0,2});
    QVERIFY(std::abs(al[0].points[0].y()-2)<1e-6);
    QVERIFY(std::abs(al[0].points[1].x()+2)<1e-6);
}
void ExtTests::aiHelpersOffline() {
    QCOMPARE(ai::AiClient::endpoint("https://api.deepseek.com/v1/").toString(),QString("https://api.deepseek.com/v1/chat/completions"));
    QByteArray canned=R"({"choices":[{"message":{"content":"ok","tool_calls":[{"function":{"name":"cad_command","arguments":"{\"command\":\"DIST\"}"}}]}}]})";
    QCOMPARE(ai::AiClient::parseContent(canned),QString("ok"));
    auto tc=ai::AiClient::parseToolCalls(canned);QCOMPARE(tc.size(),1);QCOMPARE(tc[0].name,QString("cad_command"));
    Document d;Entity l;l.kind=Kind::Line;l.points={{0,0},{1,1}};d.load(l);
    QVERIFY(ai::summarize(d).contains("直线"));
}
void ExtTests::pluginRegistryAndScript() {
    plugin::CommandRegistry r;plugin::PluginManager m;m.add(std::make_unique<plugin::SamplePlugin>());m.initializeAll(r);
    QVERIFY(r.contains("HELLO"));QVERIFY(r.execute("HELLO"));QVERIFY(!r.execute("UNKNOWN"));
    auto log=plugin::runScript("# comment\nHELLO\n",[](const QString& l){return l=="HELLO";});
    QVERIFY(log.contains("OK"));
}
void ExtTests::stretchWindowAndMatchProp() {
    Entity pl;pl.kind=Kind::Polyline;pl.points={{0,0},{5,0},{10,0}};
    auto s=edit::stretchWindow({pl},QRectF(4,-1,3,2),{0,5});
    QCOMPARE(s[0].points[1],QPointF(5,5));
    QCOMPARE(s[0].points[0],QPointF(0,0));
    QCOMPARE(s[0].points[2],QPointF(10,0));
    Entity src;src.layer="A";src.color=QColor("#ff0000");src.lineWeight=0.5;
    Entity t1;t1.layer="B";Entity t2;t2.layer="C";
    auto m=edit::matchProperties(src,{t1,t2});
    QCOMPARE(m[0].layer,QString("A"));QCOMPARE(m[1].layer,QString("A"));
    QCOMPARE(m[0].color,QColor("#ff0000"));QCOMPARE(m[0].lineWeight,0.5);
}
void ExtTests::blockDefineInsertAndDxf() {
    Document d;Entity l;l.kind=Kind::Line;l.points={{0,0},{5,0}};d.load(l);
    d.defineBlock("B",{l});
    QVERIFY(d.blocks.contains("B"));
    auto ids=d.insertBlock("B",{10,0});
    QCOMPARE(ids.size(),1);
    QCOMPARE(d.entities.size(),2);
    auto inserted=d.entities.value(ids[0]);
    QCOMPARE(inserted.points[0],QPointF(10,0));
    QCOMPARE(inserted.points[1],QPointF(15,0));
    auto dxf=io::DxfAdapter::serialize(d);
    QVERIFY(dxf.contains("BLOCK"));
    QVERIFY(dxf.contains("B"));
    auto re=io::DxfAdapter::parse(dxf);
    QVERIFY(re.entities.size()>=2);
}
void ExtTests::xrefLayerLockAndDetach() {
    Document ref;Entity l;l.kind=Kind::Line;l.points={{0,0},{3,3}};ref.load(l);
    QTemporaryDir tmp;auto path=tmp.filePath("ref.dxf");
    io::DxfAdapter::write(ref,path);
    auto loaded=io::DxfAdapter::read(path);
    QCOMPARE(loaded.entities.size(),1);
    Document host;
    auto layers=host.layers;Layer x;x.name="XREF:ref";x.locked=true;layers.insert(x.name,x);
    host.changeLayers("attach",layers);
    QVector<Entity> add;for(auto e:loaded.entities){e.id=0;e.readOnly=true;e.layer="XREF:ref";add.append(e);}
    host.commit("attach",{},add);
    QCOMPARE(host.entities.size(),1);
    QVERIFY(host.layers.value("XREF:ref").locked);
    QVERIFY(host.entities.begin().value().readOnly);
    QVector<Entity> before;for(const auto& e:host.entities)if(e.layer=="XREF:ref")before.append(e);
    host.commit("detach",before,{});
    QCOMPARE(host.entities.size(),0);
}
QTEST_MAIN(ExtTests)