add_library(cad_ai STATIC AiClient.cpp AiContext.cpp AiAssistant.cpp)
target_link_libraries(cad_ai PUBLIC cad_core Qt6::Widgets Qt6::Network)