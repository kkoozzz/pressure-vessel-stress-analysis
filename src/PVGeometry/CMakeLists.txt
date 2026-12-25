cmake_minimum_required(VERSION 3.16)
project(PVGeometry LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 3 号 PVGeometry：OCC 实体建模 + gmsh 网格需要 OpenCASCADE（来自 FastCAE 依赖 Tools/Win64/OCC）
set(OCC_DIR "E:/APPRadioss/Tools/Win64/OCC" CACHE PATH "OpenCASCADE root (include/lib)")

if(MSVC)
    add_compile_options(/utf-8 /W4)
endif()

add_library(PVModelBuilder STATIC
    PVModelBuilder.cpp
    PVModelBent.cpp
    PVModelBentHex.cpp
    PVModelIO.cpp
    PVModelPath.cpp
)
target_include_directories(PVModelBuilder PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(PVModelBuilder PRIVATE "${OCC_DIR}/include")
target_link_directories(PVModelBuilder PUBLIC "${OCC_DIR}/lib")
target_link_libraries(PVModelBuilder PUBLIC
    TKernel TKMath TKG2d TKG3d TKGeomBase TKGeomAlgo TKBRep TKTopAlgo TKPrim
    TKBO TKBool TKOffset TKShHealing TKSTEP TKSTEPBase TKSTEPAttr TKSTEP209 TKIGES TKXSBase TKService)

add_executable(PVGeometryTests tests/main.cpp)
target_include_directories(PVGeometryTests PRIVATE "${OCC_DIR}/include")
target_link_libraries(PVGeometryTests PRIVATE PVModelBuilder)

# ---------------- FastCAE / FITK 二次开发接入（可选） ----------------
# 设置 -DPV_FASTCAE_SOURCE_DIR=<FastCAE 应用根目录，如 E:/APPRadioss 或 FastCAE基座>
# 时编译 FITK 组件与动作操作器（PVGeometryFITK OBJECT 库）：
#   - PVGeometryFITKComponent : FITKComponentInterface，组件名 PVGeometry
#   - OperatorPVGeometryBuild : FITKActionOperator，动作名 actionPVGeometryBuild
# 宿主总装时把本 OBJECT 库链接进 FastCAE 应用/操作器组件，并在 ComponentFactory 中加入
# new PVFITK::PVGeometryFITKComponent 即可在 FastCAE 插件框架中调用 3 号建模。
set(PV_FASTCAE_SOURCE_DIR "" CACHE PATH "FastCAE/FITK 应用根目录（含 FITK_Kernel、FITK_Interface、FITK_Component）")
if(PV_FASTCAE_SOURCE_DIR)
    find_package(Qt5 5.14 REQUIRED COMPONENTS Core Widgets)
    add_library(PVGeometryFITK OBJECT
        FITK/OperatorPVGeometryBuild.h
        FITK/OperatorPVGeometryBuild.cpp
        FITK/PVGeometryFITKComponent.h
        FITK/PVGeometryFITKComponent.cpp
        FITK/PVGeometryFITKMesh.h
        FITK/PVGeometryFITKMesh.cpp
    )
    target_include_directories(PVGeometryFITK PRIVATE
        "${PV_FASTCAE_SOURCE_DIR}"
        "${OCC_DIR}/include"
    )
    target_link_libraries(PVGeometryFITK PRIVATE PVModelBuilder Qt5::Core Qt5::Widgets)
    if(MSVC)
        target_compile_options(PVGeometryFITK PRIVATE /utf-8)
    endif()
    message(STATUS "[PVGeometry] FastCAE/FITK 接入已启用: ${PV_FASTCAE_SOURCE_DIR}")

    # 可选：FITK 网格转换运行测试（链接 FastCAE 预编译库；需 output/bin 下 FITK*.lib 与运行时 DLL）
    set(PV_FASTCAE_LIB_DIR "${PV_FASTCAE_SOURCE_DIR}/output/bin" CACHE PATH "FastCAE/FITK 预编译库目录（含 FITK*.lib/.dll）")
    if(EXISTS "${PV_FASTCAE_LIB_DIR}/FITKInterfaceModel.lib" AND EXISTS "${PV_FASTCAE_LIB_DIR}/FITKAppFramework.lib")
        add_executable(PVGeometryFITKMeshTests tests/fitk_mesh_test.cpp FITK/PVGeometryFITKMesh.cpp)
        target_include_directories(PVGeometryFITKMeshTests PRIVATE
            "${PV_FASTCAE_SOURCE_DIR}"
            "${OCC_DIR}/include"
        )
        target_link_directories(PVGeometryFITKMeshTests PRIVATE "${PV_FASTCAE_LIB_DIR}")
        target_link_libraries(PVGeometryFITKMeshTests PRIVATE
            PVModelBuilder Qt5::Core Qt5::Widgets
            FITKInterfaceModel FITKAppFramework FITKCore
        )
        if(MSVC)
            target_compile_options(PVGeometryFITKMeshTests PRIVATE /utf-8)
        endif()
        message(STATUS "[PVGeometry] FITK 网格转换测试已启用: PVGeometryFITKMeshTests")
    endif()
endif()

# 运行环境提示：测试 exe 需要 OCC DLL 在 PATH 中（如 E:/APPRadioss/Tools/Win64/OCC/bin），
# 弯头网格测试需要 gmsh.exe（默认 E:/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe，可用环境变量 PV_GMSH_EXE 覆盖）。
