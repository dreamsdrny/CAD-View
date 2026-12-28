#include "PluginInterface.h"

namespace cad::plugin {
void SamplePlugin::initialize(CommandRegistry& r){
    r.add("HELLO",{"HI"},[](const QString& args){Q_UNUSED(args);return true;});
}
}