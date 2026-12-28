#pragma once
#include "CommandRegistry.h"
#include <QVector>
#include <memory>

namespace cad::plugin {
// Secondary-development contract. A plugin registers commands / hooks at startup.
// Built-in plugins are compiled in; the same interface can later be backed by shared
// libraries (load via QPluginLoader) without changing call sites.
class IPlugin {
public:
    virtual ~IPlugin()=default;
    virtual QString name()const=0;
    virtual QString version()const=0;
    virtual void initialize(CommandRegistry& registry)=0;
};
class PluginManager {
public:
    void add(std::unique_ptr<IPlugin> p){plugins_.push_back(std::move(p));}
    void initializeAll(CommandRegistry& r){for(auto& p:plugins_)p->initialize(r);}
    QStringList names()const{QStringList n;for(const auto& p:plugins_)n<<p->name()+" "+p->version();return n;}
private:
    std::vector<std::unique_ptr<IPlugin>> plugins_;
};
// Built-in example plugin: demonstrates the extension surface (adds HELLO / SCRIPT).
class SamplePlugin : public IPlugin {
public:
    QString name()const override{return "sample";}
    QString version()const override{return "1.0";}
    void initialize(CommandRegistry& r)override;
};
}