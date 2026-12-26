cmake_minimum_required(VERSION 3.16)
project(PVProject LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC OFF)
set(CMAKE_AUTORCC OFF)

if(MSVC)
    add_compile_options(/utf-8 /W4)
endif()

find_package(Qt5 5.12 REQUIRED COMPONENTS Core)

# HDF5 复用 FastCAE 运行环境自带的库（D:/FastCAETools/Win64/hdf5），也可用 -DHDF5_ROOT_DIR=... 覆盖
set(HDF5_ROOT_DIR "D:/FastCAETools/Win64/hdf5" CACHE PATH "HDF5 根目录（含 include/ 与 lib/）")
find_path(HDF5_INCLUDE_DIR H5Cpp.h
    HINTS "${HDF5_ROOT_DIR}/include" "$ENV{HDF5_DIR}/include")
find_library(HDF5_CPP_LIBRARY NAMES hdf5_cpp
    HINTS "${HDF5_ROOT_DIR}/lib" "$ENV{HDF5_DIR}/lib")
find_library(HDF5_C_LIBRARY NAMES hdf5
    HINTS "${HDF5_ROOT_DIR}/lib" "$ENV{HDF5_DIR}/lib")

if(NOT HDF5_INCLUDE_DIR OR NOT HDF5_CPP_LIBRARY OR NOT HDF5_C_LIBRARY)
    message(FATAL_ERROR "未找到 HDF5（H5Cpp.h / hdf5_cpp / hdf5）。请用 -DHDF5_ROOT_DIR=<hdf5根目录> 指定。")
endif()

add_library(PVProject STATIC
    PVProjectTypes.cpp
    PVHDF5AdaptorBase.cpp
    PVGeometryAdaptor.cpp
    PVMeshAdaptor.cpp
    PVMaterialAdaptor.cpp
    PVFluidCaseAdaptor.cpp
    PVPressureAdaptor.cpp
    PVResultAdaptor.cpp
    PVProjectIO.cpp
    PVReportWriter.cpp
)

target_include_directories(PVProject PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${HDF5_INCLUDE_DIR})
target_compile_definitions(PVProject PUBLIC H5_BUILT_AS_DYNAMIC_LIB)
target_link_libraries(PVProject PUBLIC Qt5::Core ${HDF5_CPP_LIBRARY} ${HDF5_C_LIBRARY})

add_executable(PVProjectTests tests/main.cpp)
target_link_libraries(PVProjectTests PRIVATE PVProject)
if(MSVC)
    # Qt 5.14 与 VS 2026 工具集兼容：补 stdext 数组迭代器（见 src/qt_msvc_compat.h）
    target_compile_options(PVProjectTests PRIVATE "/FI${CMAKE_CURRENT_SOURCE_DIR}/../qt_msvc_compat.h")
endif()
