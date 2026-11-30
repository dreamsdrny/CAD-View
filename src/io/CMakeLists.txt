add_library(cad_io STATIC DxfAdapter.cpp DwgAdapter.cpp StepAdapter.cpp DrawingFormat.cpp FileSafety.cpp)
target_link_libraries(cad_io PUBLIC cad_core Qt6::Core)
