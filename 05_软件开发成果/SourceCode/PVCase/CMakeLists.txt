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

add_executable(PVUI
    main.cpp
    PVFluidPreview.cpp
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

target_link_libraries(PVUI PRIVATE Qt5::Widgets)