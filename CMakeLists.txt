cmake_minimum_required(VERSION 3.26)

project(FilaViewer)

set(CMAKE_CXX_STANDARD 20)
add_compile_options("$<$<C_COMPILER_ID:MSVC>:/utf-8>")
add_compile_options("$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
add_compile_options("$<$<CXX_COMPILER_ID:MSVC>:/Zc:__cplusplus>")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/0/bin)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_SOURCE_DIR}/0/CSViewer/bin/x64/Debug/net11.0)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_SOURCE_DIR}/0/CSViewer/bin/x64/Release/net11.0)

find_package(absl CONFIG REQUIRED)
find_package(SDL3 CONFIG REQUIRED)

include_directories(${CMAKE_SOURCE_DIR})
include_directories(${CMAKE_SOURCE_DIR}/Third)

set(vc_lib "" CACHE PATH "")
if(IS_DIRECTORY ${vc_lib})
include_directories(${vc_lib}/include)
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)

add_subdirectory(FilaViewCore)
add_subdirectory(FilaView)
add_subdirectory(ViewTest)
add_subdirectory(CCViewer)
