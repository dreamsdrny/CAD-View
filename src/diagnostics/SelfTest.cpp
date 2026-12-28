#include "SelfTest.h"
#include "core/Entity.h"
#include "core/Editing.h"
#include "core/AdvancedEditing.h"
#include "core/Document.h"
#include "io/DxfAdapter.h"
#include "ai/AiClient.h"
#include "plugin/CommandRegistry.h"
#include <QJsonDocument>
#include <cmath>

namespace cad::diag {
SelfTestResult runSelfTest(){
    QStringList lines;bool all=true;
    auto check=[&](const QString& name,bool cond){all&=cond;lines<<QString("[%1] %2").arg(cond?"PASS":"FAIL").arg(name);};
    using namespace cad;
    // --- geometry kernel ---
    {Entity l;l.kind=Kind::Line;l.points={{0,0},{10,0}};
     auto o=edit::offset(l,2);
     check("offset 平行线",o.points.size()==2&&std::abs(o.points[0].y()-2)<1e-6&&std::abs(o.points[1].y()-2)<1e-6);}
    {Entity a;a.kind=Kind::Rectangle;a.closed=true;a.points={{0,0},{10,0},{10,10},{0,10}};
     Entity b=a;b.points={{5,0},{15,0},{15,10},{5,10}};
     auto u=edit::booleanOp(a,b,edit::BoolOp::Union);
     double area=0;for(const auto& e:u)area+=e.area();
     check("boolean union 面积=150",std::abs(area-150)<1.0);}
    {Entity l;l.kind=Kind::Line;l.points={{0,0},{10,0}};
     auto p=edit::breakAt(l,{5,0});
     check("break 两段各5",p.size()==2&&std::abs(p[0].length()-5)<1e-6&&std::abs(p[1].length()-5)<1e-6);}
    {Entity l;l.kind=Kind::Line;l.points={{0,0},{10,0}};
     check("lengthen +2",std::abs(edit::lengthen(l,2,1).length()-12)<1e-6);}
    {Entity l;l.kind=Kind::Line;l.points={{1,0},{1,1}};
     auto al=edit::align({l},{0,0},{1,0},{0,0},{0,2});
     check("align 旋转+缩放",std::abs(al[0].points[0].y()-2)<1e-6&&std::abs(al[0].points[1].x()+2)<1e-6);}
    // --- IO round-trip ---
    {Document d;Entity l;l.kind=Kind::Line;l.points={{0,0},{5,5}};d.load(l);
     auto r=io::DxfAdapter::parse(io::DxfAdapter::serialize(d));
     check("DXF 往返对象数",r.entities.size()==d.entities.size());}
    // --- AI helpers (offline) ---
    {check("AI endpoint 拼接",ai::AiClient::endpoint("https://api.deepseek.com/v1/").toString()=="https://api.deepseek.com/v1/chat/completions");
     QVector<ai::ChatMessage> m{{"user","hi"}};
     auto body=ai::AiClient::buildBody("deepseek-chat",m,true);
     check("AI body 含 tools",body.contains("tools")&&body["model"].toString()=="deepseek-chat");
     QByteArray canned=R"({"choices":[{"message":{"content":"你好","tool_calls":[{"function":{"name":"cad_command","arguments":"{\"command\":\"ARRAY\"}"}}]}}]})";
     check("AI parseContent",ai::AiClient::parseContent(canned)=="你好");
     auto tc=ai::AiClient::parseToolCalls(canned);
     check("AI parseToolCalls",tc.size()==1&&tc[0].name=="cad_command");}
    // --- plugin registry ---
    {plugin::CommandRegistry r;r.add("TEST",{"T"},[](const QString&){return true;});
     check("plugin execute",r.execute("TEST x")&&r.contains("T")&&!r.execute("NOPE"));
     auto log=plugin::runScript("# c\nTEST\n",[](const QString& l){return l=="TEST";});
     check("script run",log.contains("OK"));}
    return {all,lines.join("\n")};
}
}