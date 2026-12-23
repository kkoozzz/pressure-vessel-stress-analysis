cmake_minimum_required(VERSION 3.16)
project(PVUI LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC OFF)

if(MSVC)
    add_compile_options(/utf-8 /W3)
endif()

find_package(Qt5 5.12 REQUIRED COMPONENTS Widgets)

# 复用 1 号完成的 PVValidation 输入校验模块（同仓兄弟目录）
set(PVVALIDATION_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../PVValidation)

# V1.0 起 PVUI 作为整机入口，链接 3/4/6/7 号模块；依赖由顶层总装脚本按依赖顺序先 add_subdirectory。
if(NOT TARGET PVModelBuilder OR NOT TARGET PVSolver OR NOT TARGET PVPostView OR NOT TARGET PVProject)
    message(FATAL_ERROR "PVUI 依赖 PVModelBuilder/PVSolver/PVPostView/PVProject，请从 05_软件开发成果/SourceCode/CMakeLists.txt 顶层总装构建")
endif()

add_executable(PVUI
    main.cpp
    PVFluidPreview.cpp
    PVFluidBridge.cpp
    PVModelView.cpp
    PVProjectExport.cpp
    PipeWizardDialog.cpp
    ${PVVALIDATION_DIR}/PVValidationTypes.cpp
    ${PVVALIDATION_DIR}/PVValidator.cpp
    ${PVVALIDATION_DIR}/PVLog.cpp
    ${PVVALIDATION_DIR}/PVSolverGuard.cpp
)

target_include_directories(PVUI PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PVVALIDATION_DIR}
)

# 运行期资源定位：PVFluid 桥接脚本与 OperatorsModel 求解适配器都从源码树读取（可用环境变量覆盖）
target_compile_definitions(PVUI PRIVATE
    PV_SUITE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/.."
)

# 链接 3 号建模/网格、4 号求解封装、6 号后处理、7 号数据/报告模块（依赖传递 OCC/HDF5）
target_link_libraries(PVUI PRIVATE
    Qt5::Widgets
    PVModelBuilder
    PVSolver
    PVPostView
    PVProject
)
