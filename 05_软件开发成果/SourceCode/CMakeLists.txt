# 压力管应力分析软件 —— 第一版总装工程（V1.0）
#
# 用法（在任意空目录）：
#   cmake -S "05_软件开发成果/SourceCode" -B build -DCMAKE_PREFIX_PATH=<Qt5>
#         -DOCC_DIR=<OpenCASCADE 根目录> -DHDF5_ROOT_DIR=<HDF5 根目录>
#   cmake --build build
#
# 说明：
#   - 各模块目录由负责人通过 PR 合入，本文件只负责「发现并总装」，不做业务逻辑：
#     PVValidation / PVGeometry / PVProject / PVSolver / PVCase（目标 PVUI） / PVPostView
#   - 未合入的模块会被自动跳过并打印提示，不影响其它模块构建。
#   - Python 模块（OperatorsModel、PVFluid）不参与 CMake 编译，由 PVUI/PVSolver 按需调用。
cmake_minimum_required(VERSION 3.16)
project(PVSuite VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# 统一输出目录：所有 exe / lib 落到 build/bin 与 build/lib，避免各模块各自为政
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# FastCAE/FITK 接入（可选）：设置后 3 号 PVGeometry 同时编译 FITK 组件/操作器 OBJECT 库（PVGeometryFITK）
# 例：-DPV_FASTCAE_SOURCE_DIR=E:/APPRadioss 或 <FastCAE 基座根目录>
set(PV_FASTCAE_SOURCE_DIR "" CACHE PATH "FastCAE/FITK 应用根目录（含 FITK_Kernel/FITK_Interface/FITK_Component），可选")

# 第三方依赖默认路径（可用 -D 覆盖，按本机实际安装位置调整）
if(NOT DEFINED OCC_DIR)
    set(OCC_DIR "D:/FastCAETools/Win64/OCC" CACHE PATH "OpenCASCADE 根目录（含 include/ 与 lib/）")
endif()
if(NOT DEFINED HDF5_ROOT_DIR)
    set(HDF5_ROOT_DIR "D:/FastCAETools/Win64/hdf5" CACHE PATH "HDF5 根目录（含 include/ 与 lib/）")
endif()

# 模块总装顺序 = 依赖顺序；PVUI 为唯一程序入口（main.cpp）
set(PV_MODULES
    PVValidation
    PVGeometry
    PVProject
    PVSolver
    PVCase   # 2 号界面骨架：目录按模块表命名为 PVCase，CMake 目标名仍为 PVUI
    PVPostView
)

foreach(mod IN LISTS PV_MODULES)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${mod}/CMakeLists.txt")
        message(STATUS "[PV] 纳入模块: ${mod}")
        add_subdirectory(${mod})
    else()
        message(STATUS "[PV] 跳过（尚未合入 develop）: ${mod}")
    endif()
endforeach()

# 轻量检查：PVUI 是整个软件唯一的程序入口
if(NOT TARGET PVUI)
    message(STATUS "[PV] 提示：PVUI 尚未合入，本次仅构建已合入的库/测试。")
endif()
