add_library(cad_plugin STATIC CommandRegistry.cpp SamplePlugin.cpp)
target_link_libraries(cad_plugin PUBLIC cad_core Qt6::Core)