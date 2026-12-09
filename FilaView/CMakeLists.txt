cmake_minimum_required(VERSION 3.28)

find_package(Assimp REQUIRED)

add_library(FilaView SHARED
  FilaViewExport.h 
  FilaDef.h
  IWin.h 
  TWin.h 
  TWin.cpp 
  tmath.h 
  tvec.h
  intern/IWin.cpp 
  intern/FTWin.h 
  intern/FTWin.cpp
  node/mesh/Cube.h 
  node/mesh/Cube.cpp
  node/mesh/Sphere.h
  node/mesh/Sphere.cpp
  node/MeshSource.cpp
  op/TOperator.h 
  op/TOperator.cpp
  op/DefaultGuiOperator.h
  op/DefaultGuiOperator.cpp
  op/ViewAxisOperator.h 
  op/ViewAxisOperator.cpp
  op/ManipOperator.h 
  op/ManipOperator.cpp
  op/PickOperator.h 
  op/PickOperator.cpp
  op/Handler.h 
  op/Handler.cpp
)

target_compile_definitions(FilaView PRIVATE NOGDI)
target_include_directories(FilaView PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(FilaView PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/trd ${CMAKE_SOURCE_DIR}/FilaViewCore/intern)
target_link_libraries(FilaView PUBLIC FilaViewCore)
target_link_libraries(FilaView PRIVATE SDL3::SDL3 assimp::assimp absl::base absl::strings)
