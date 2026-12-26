cmake_minimum_required(VERSION 3.16)
project(PVPostView LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC OFF)
set(CMAKE_AUTORCC OFF)

if(MSVC)
    add_compile_options(/utf-8 /W3)
endif()

find_package(Qt5 5.12 REQUIRED COMPONENTS Core Widgets)

# FastCAE 随附 VTK 9.4（Tools/Win64/VTK942）；优先用 -DPVPOST_VTK_DIR=<.../VTK942> 指定，
# 未指定时尝试环境变量 FASTCAE_VTK_DIR 与仓库同级 FastCAECodeBase 的默认部署路径。
set(PVPOST_VTK_DIR "" CACHE PATH "FastCAE bundled VTK 9.4 directory (contains include/vtk-9.4 and lib/cmake/vtk-9.4)")
if(NOT PVPOST_VTK_DIR)
    get_filename_component(_pv_repo_root "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
    foreach(_pv_cand "$ENV{FASTCAE_VTK_DIR}"
                     "${_pv_repo_root}/../FastCAECodeBase/FITK_Apps/APPGeomOCC/Tools/Win64/VTK942")
        if(_pv_cand AND EXISTS "${_pv_cand}/lib/cmake/vtk-9.4/vtk-config.cmake")
            set(PVPOST_VTK_DIR "${_pv_cand}" CACHE PATH "FastCAE bundled VTK 9.4 directory" FORCE)
            break()
        endif()
    endforeach()
endif()
if(PVPOST_VTK_DIR)
    list(APPEND CMAKE_PREFIX_PATH "${PVPOST_VTK_DIR}")
endif()
# FastCAE 随附 VTK 9.4 为 MPI 构建，其导入目标接口引用 MPI::MPI_C；
# 本模块不调用 MPI，若本机仅装 MS-MPI 运行库（无 SDK）则补空的导入目标以通过 VTK 配置检查。
if(NOT TARGET MPI::MPI_C)
    find_package(MPI QUIET COMPONENTS C)
endif()
if(NOT TARGET MPI::MPI_C)
    add_library(MPI::MPI_C INTERFACE IMPORTED)
endif()
find_package(VTK 9.4 REQUIRED COMPONENTS
    CommonCore CommonDataModel CommonColor
    FiltersCore FiltersGeometry FiltersModeling
    RenderingCore RenderingOpenGL2 RenderingFreeType RenderingAnnotation
    InteractionStyle GUISupportQt IOImage)

# VTK 的导入目标默认只在当前目录可见；提升为 GLOBAL，供顶层 PVCase/PVUI 链接 PVPostView 时解析 PUBLIC 依赖。
foreach(_vtk_tgt IN LISTS VTK_LIBRARIES)
    if(TARGET ${_vtk_tgt})
        get_target_property(_vtk_imported ${_vtk_tgt} IMPORTED)
        if(_vtk_imported)
            get_target_property(_vtk_global ${_vtk_tgt} IMPORTED_GLOBAL)
            if(NOT _vtk_global)
                set_target_properties(${_vtk_tgt} PROPERTIES IMPORTED_GLOBAL TRUE)
            endif()
        endif()
    endif()
endforeach()

# 后处理模块静态库：供 PVUI 链接（PVPostWindow / PVVtkWidget / PVVtkScene / PVCurveWidget / 计算与读取）
add_library(PVPostView STATIC
    PVPostTypes.cpp
    PVFrdReader.cpp
    PVMesh.cpp
    PVPostCalc.cpp
    PVVtkScene.cpp
    PVVtkWidget.cpp
    PVContourWidget.cpp
    PVCurveWidget.cpp
    PVPostWindow.cpp
)

target_include_directories(PVPostView PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(PVPostView PUBLIC
    Qt5::Core Qt5::Widgets
    VTK::CommonCore VTK::CommonDataModel VTK::CommonColor
    VTK::FiltersCore VTK::FiltersGeometry VTK::FiltersModeling
    VTK::RenderingCore VTK::RenderingOpenGL2 VTK::RenderingFreeType VTK::RenderingAnnotation
    VTK::InteractionStyle VTK::GUISupportQt VTK::IOImage
)

# 独立演示/离屏导出程序（整机唯一入口仍为 PVUI；本程序供 6 号验证与导出截图）
add_executable(PVPostViewDemo main.cpp)
target_link_libraries(PVPostViewDemo PRIVATE PVPostView)

# 单元测试：功能 + 数值 + 异常 + 回归
add_executable(PVPostViewTests tests/main.cpp)
target_link_libraries(PVPostViewTests PRIVATE PVPostView)
target_compile_definitions(PVPostViewTests PRIVATE
    PVPOST_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
if(MSVC)
    # Qt 5.14 与 VS 2026 工具集兼容：补 stdext 数组迭代器（见 src/qt_msvc_compat.h）
    target_compile_options(PVPostViewTests PRIVATE "/FI${CMAKE_CURRENT_SOURCE_DIR}/../qt_msvc_compat.h")
endif()