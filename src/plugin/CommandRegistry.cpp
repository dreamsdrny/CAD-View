#include "CommandRegistry.h"

namespace cad::plugin {
void CommandRegistry::add(const QString& name,const QStringList& aliases,Handler handler){
    Entry e{name.toUpper(),handler};
    byName_.insert(name.toUpper(),e);
    for(const auto& a:aliases)byName_.insert(a.toUpper(),e);
}
bool CommandRegistry::contains(const QString& name)const{return byName_.contains(name.toUpper());}
QStringList CommandRegistry::names()const{
    QStringList out;for(auto it=byName_.cbegin();it!=byName_.cend();++it)if(it.value().canonical==it.key())out<<it.key();
    out.sort();return out;
}
bool CommandRegistry::execute(const QString& line)const{
    auto trimmed=line.trimmed();if(trimmed.isEmpty())return false;
    int sp=trimmed.indexOf(' ');
    QString name=(sp<0?trimmed:trimmed.left(sp)).toUpper();
    QString args=sp<0?QString():trimmed.mid(sp+1);
    auto it=byName_.find(name);if(it==byName_.end())return false;
    return it.value().handler(args);
}
QString runScript(const QString& script,const std::function<bool(const QString&)>& exec){
    QString log;int lineNo=0;
    for(const auto& raw:script.split('\n')){
        ++lineNo;auto line=raw.trimmed();
        if(line.isEmpty()||line.startsWith('#'))continue;
        bool ok=exec(line);
        log+=QString("%1: %2 %3\n").arg(lineNo).arg(line).arg(ok?"OK":"FAIL");
    }
    return log;
}
}