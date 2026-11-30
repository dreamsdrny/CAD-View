add_library(cad_engineering STATIC Analysis.cpp Panelization.cpp PanelNesting.cpp PanelAlternatingRows.cpp PanelAutoPlanner.cpp PanelReference.cpp PanelModePlanner.cpp FpcMaterialPlanner.cpp WorkPanelPlanner.cpp)
target_link_libraries(cad_engineering PUBLIC cad_core)
