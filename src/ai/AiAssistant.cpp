#include "AiAssistant.h"
#include <QComboBox>
#include <QLineEdit>
#include <QTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QSettings>
#include <QJsonDocument>
#include <QJsonObject>

namespace cad::ai {
AiAssistant::AiAssistant(QWidget* parent):QWidget(parent){
    auto* layout=new QVBoxLayout(this);
    auto* form=new QFormLayout;
    provider_=new QComboBox;for(const auto& p:defaultProviders())provider_->addItem(p.name,p.id);
    model_=new QLineEdit;base_=new QLineEdit;key_=new QLineEdit;key_->setEchoMode(QLineEdit::Password);
    form->addRow("服务商",provider_);form->addRow("模型",model_);form->addRow("Base URL",base_);form->addRow("API Key",key_);
    layout->addLayout(form);
    transcript_=new QTextEdit;transcript_->setReadOnly(true);transcript_->setPlaceholderText("AI 对话记录…");layout->addWidget(transcript_,1);
    auto* row=new QHBoxLayout;input_=new QLineEdit;input_->setPlaceholderText("向 AI 描述需求，如：把选中对象阵列 2×3 / 解释当前图纸");send_=new QPushButton("发送");
    row->addWidget(input_,1);row->addWidget(send_);layout->addLayout(row);
    connect(provider_,&QComboBox::currentIndexChanged,this,[this](int){
        auto id=provider_->currentData().toString();
        for(const auto& p:defaultProviders())if(p.id==id){model_->setText(p.model);base_->setText(p.baseUrl);break;}
        saveSettings();
    });
    connect(send_,&QPushButton::clicked,this,&AiAssistant::send);
    connect(input_,&QLineEdit::returnPressed,this,&AiAssistant::send);
    connect(&client_,&AiClient::reply,this,[this](QString content,QVector<ToolCall> tools){
        send_->setEnabled(true);
        if(!content.isEmpty())transcript_->append("AI: "+content);
        for(const auto& t:tools){
            if(t.name!="cad_command")continue;
            auto cmd=QJsonDocument::fromJson(t.arguments.toUtf8()).object()["command"].toString();
            if(cmd.isEmpty())continue;
            transcript_->append("建议命令: "+cmd);
            emit commandRequested(cmd);
            if(exec_)exec_(cmd);
        }
    });
    connect(&client_,&AiClient::error,this,[this](QString m){send_->setEnabled(true);transcript_->append("错误: "+m);});
    loadSettings();
}
void AiAssistant::loadSettings(){
    QSettings s;
    int idx=provider_->findData(s.value("ai/provider","deepseek").toString());
    provider_->setCurrentIndex(idx<0?0:idx);
    model_->setText(s.value("ai/model",model_->text()).toString());
    base_->setText(s.value("ai/base",base_->text()).toString());
    key_->setText(s.value("ai/key").toString());
}
void AiAssistant::saveSettings(){
    QSettings s;
    s.setValue("ai/provider",provider_->currentData().toString());
    s.setValue("ai/model",model_->text());s.setValue("ai/base",base_->text());s.setValue("ai/key",key_->text());
}
void AiAssistant::send(){
    auto text=input_->text().trimmed();if(text.isEmpty())return;
    saveSettings();
    Provider p;p.id=provider_->currentData().toString();p.name=provider_->currentText();
    p.baseUrl=base_->text().trimmed();p.model=model_->text().trimmed();p.key=key_->text().trimmed();
    p.local=(p.id=="ollama");
    client_.setProvider(p);
    transcript_->append("我: "+text);input_->clear();send_->setEnabled(false);
    QVector<ChatMessage> msgs;
    msgs.append(ChatMessage{"system","你是 CAD 助手。可调用 cad_command 工具执行命令（如 LINE、OFFSET、ARRAY、PANEL、DIST、ZOOM）。先简要说明，再给出命令。不确定时只解释不执行。"});
    if(context_)msgs.append(ChatMessage{"system","当前图纸上下文:\n"+context_()});
    msgs.append(ChatMessage{"user",text});
    client_.chat(msgs,true);
}
}