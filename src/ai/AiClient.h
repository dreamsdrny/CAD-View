#pragma once
#include "AiProvider.h"
#include <QObject>
#include <QVector>
#include <QJsonObject>
#include <QUrl>

class QNetworkAccessManager;class QNetworkReply;
namespace cad::ai {
struct ChatMessage {QString role,content;};
struct ToolCall {QString name,arguments;};
// Multi-provider OpenAI-compatible chat client. Pure request/parse helpers are
// static so they can be unit-tested without any network access.
class AiClient : public QObject {
    Q_OBJECT
public:
    explicit AiClient(QObject* parent=nullptr);
    void setProvider(const Provider& p){provider_=p;}
    Provider provider()const{return provider_;}
    void chat(const QVector<ChatMessage>& messages,bool withTools=false);
    void abort();
    static QUrl endpoint(const QString& baseUrl);
    static QJsonObject buildBody(const QString& model,const QVector<ChatMessage>& messages,bool withTools);
    static QString parseContent(const QByteArray& json);
    static QVector<ToolCall> parseToolCalls(const QByteArray& json);
    static QString parseError(const QByteArray& json);
signals:
    void reply(QString content,QVector<ToolCall> tools);
    void error(QString message);
private:
    Provider provider_;
    QNetworkAccessManager* net_;
    QNetworkReply* pending_=nullptr;
};
}