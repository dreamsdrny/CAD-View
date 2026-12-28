#include "AiClient.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QJsonArray>

namespace cad::ai {
AiClient::AiClient(QObject* parent):QObject(parent),net_(new QNetworkAccessManager(this)){}
QUrl AiClient::endpoint(const QString& baseUrl){
    QString b=baseUrl;while(b.endsWith('/'))b.chop(1);
    return QUrl(b+"/chat/completions");
}
QJsonObject AiClient::buildBody(const QString& model,const QVector<ChatMessage>& messages,bool withTools){
    QJsonArray msgs;
    for(const auto& m:messages){QJsonObject o;o["role"]=m.role;o["content"]=m.content;msgs.append(o);}
    QJsonObject body;body["model"]=model;body["messages"]=msgs;body["stream"]=false;
    if(withTools){
        QJsonObject params;params["type"]="object";
        QJsonObject cmd;cmd["type"]="string";cmd["description"]="A CAD command line, e.g. LINE / OFFSET / ARRAY / PANEL / DIST";
        QJsonObject props;props["command"]=cmd;params["properties"]=props;params["required"]=QJsonArray{"command"};
        QJsonObject fn;fn["name"]="cad_command";fn["description"]="Run a CAD command on the current drawing.";fn["parameters"]=params;
        QJsonObject tool;tool["type"]="function";tool["function"]=fn;
        body["tools"]=QJsonArray{tool};
    }
    return body;
}
QString AiClient::parseContent(const QByteArray& json){
    auto doc=QJsonDocument::fromJson(json);if(!doc.isObject())return {};
    auto choices=doc.object()["choices"].toArray();if(choices.isEmpty())return {};
    return choices[0].toObject()["message"].toObject()["content"].toString();
}
QVector<ToolCall> AiClient::parseToolCalls(const QByteArray& json){
    QVector<ToolCall> out;
    auto doc=QJsonDocument::fromJson(json);if(!doc.isObject())return out;
    auto choices=doc.object()["choices"].toArray();if(choices.isEmpty())return out;
    auto calls=choices[0].toObject()["message"].toObject()["tool_calls"].toArray();
    for(const auto& c:calls){auto f=c.toObject()["function"].toObject();out.append({f["name"].toString(),f["arguments"].toString()});}
    return out;
}
QString AiClient::parseError(const QByteArray& json){
    auto doc=QJsonDocument::fromJson(json);if(!doc.isObject())return QString::fromUtf8(json);
    auto e=doc.object()["error"].toObject();
    return e["message"].toString(QString::fromUtf8(json));
}
void AiClient::chat(const QVector<ChatMessage>& messages,bool withTools){
    if(provider_.baseUrl.isEmpty()){emit error("未配置 API 地址。");return;}
    if(!provider_.local&&provider_.key.isEmpty()){emit error("未配置 API Key（本地 Ollama 可留空）。");return;}
    abort();
    QNetworkRequest req(endpoint(provider_.baseUrl));
    req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    if(!provider_.key.isEmpty())req.setRawHeader("Authorization","Bearer "+provider_.key.toUtf8());
    req.setTransferTimeout(60000);
    auto body=QJsonDocument(buildBody(provider_.model,messages,withTools)).toJson(QJsonDocument::Compact);
    auto* rep=net_->post(req,body);
    pending_=rep;
    connect(rep,&QNetworkReply::finished,this,[this,rep]{
        rep->deleteLater();
        if(pending_==rep)pending_=nullptr;
        if(rep->error()!=QNetworkReply::NoError){emit error(rep->errorString()+" "+parseError(rep->readAll()));return;}
        auto data=rep->readAll();
        emit reply(parseContent(data),parseToolCalls(data));
    });
}
void AiClient::abort(){if(pending_)pending_->abort();}
}