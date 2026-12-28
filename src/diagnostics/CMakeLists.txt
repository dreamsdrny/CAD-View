add_library(cad_diag STATIC SelfTest.cpp)
target_link_libraries(cad_diag PUBLIC cad_core cad_io cad_ai cad_plugin)