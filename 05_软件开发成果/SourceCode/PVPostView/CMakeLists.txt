cmake_minimum_required(VERSION 3.16)
project(PVPostView LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC OFF)
set(CMAKE_AUTORCC OFF)

if(MSVC)
    add_compile_options(/utf-8 /W3)
endif()

find_package(Qt5 5.12 REQUIRED COMPONENTS Core Widgets)

# 后处理模块静态库：供 PVUI 链接（PVPostWindow / PVContourWidget / PVCurveWidget / 计算与读取）
add_library(PVPostView STATIC
    PVPostTypes.cpp
    PVFrdReader.cpp
    PVPostCalc.cpp
    PVContourWidget.cpp
    PVStress3DView.cpp
    PVCurveWidget.cpp
    PVPostWindow.cpp
)

target_include_directories(PVPostView PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(PVPostView PUBLIC Qt5::Core Qt5::Widgets)

# 独立演示/离屏导出程序（整机唯一入口仍为 PVUI；本程序供 6 号验证与导出截图）
add_executable(PVPostViewDemo main.cpp)
target_link_libraries(PVPostViewDemo PRIVATE PVPostView)

# 单元测试：功能 + 数值 + 异常 + 回归
add_executable(PVPostViewTests tests/main.cpp)
target_link_libraries(PVPostViewTests PRIVATE PVPostView)
target_compile_definitions(PVPostViewTests PRIVATE
    PVPOST_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")