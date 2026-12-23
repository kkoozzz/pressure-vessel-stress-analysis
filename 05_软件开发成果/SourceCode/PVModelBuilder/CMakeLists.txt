cmake_minimum_required(VERSION 3.16)
project(PVModelBuilder LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 3 号：v0.2 弯头 OCC 实体建模 + gmsh 网格需要 OpenCASCADE（来自 FastCAE 依赖 Tools/Win64/OCC）
set(OCC_DIR "E:/APPRadioss/Tools/Win64/OCC" CACHE PATH "OpenCASCADE root (include/lib)")

if(MSVC)
    add_compile_options(/utf-8 /W4)
endif()

add_library(PVModelBuilder STATIC
    PVModelBuilder.cpp
    PVModelBent.cpp
    PVModelIO.cpp
    PVModelPath.cpp
)
target_include_directories(PVModelBuilder PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(PVModelBuilder PRIVATE "${OCC_DIR}/include")
target_link_directories(PVModelBuilder PUBLIC "${OCC_DIR}/lib")
target_link_libraries(PVModelBuilder PUBLIC
    TKernel TKMath TKG2d TKG3d TKGeomBase TKGeomAlgo TKBRep TKTopAlgo TKPrim
    TKBO TKBool TKOffset TKShHealing TKSTEP TKSTEPBase TKSTEPAttr TKSTEP209 TKIGES TKXSBase TKService)

add_executable(PVModelBuilderTests tests/main.cpp)
target_include_directories(PVModelBuilderTests PRIVATE "${OCC_DIR}/include")
target_link_libraries(PVModelBuilderTests PRIVATE PVModelBuilder)

# 运行环境提示：测试 exe 需要 OCC DLL 在 PATH 中（如 E:/APPRadioss/Tools/Win64/OCC/bin），
# 弯头网格测试需要 gmsh.exe（默认 E:/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe，可用环境变量 PV_GMSH_EXE 覆盖）。
