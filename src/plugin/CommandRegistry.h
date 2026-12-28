#pragma once
#include <QString>
#include <QStringList>
#include <QHash>
#include <functional>

namespace cad::plugin {
// Extension point for secondary development: named commands with aliases. The main
// window's command line consults this registry, so plugins / scripts can add new
// commands without touching core code.
class CommandRegistry {
public:
    using Handler=std::function<bool(const QString& args)>;
    void add(const QString& name,const QStringList& aliases,Handler handler);
    bool contains(const QString& name) const;
    // Execute a full command line ("NAME arg1 arg2"); returns false if unknown.
    bool execute(const QString& line) const;
    QStringList names() const;
private:
    struct Entry {QString canonical;Handler handler;};
    QHash<QString,Entry> byName_;
};
// Run a multi-line macro / script; '#' comments and blank lines ignored.
QString runScript(const QString& script,const std::function<bool(const QString&)>& exec);
}