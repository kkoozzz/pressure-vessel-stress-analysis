cmake_minimum_required(VERSION 3.16)
project(PVGeometry LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 3 号 PVGeometry：直管建模 / 网格 / 导入（OCC 用于 STEP/IGES 几何导入）
set(OCC_DIR "E:/APPRadioss/Tools/Win64/OCC" CACHE PATH "OpenCASCADE root (include/lib)")

if(MSVC)
    add_compile_options(/utf-8 /W4)
endif()

add_library(PVModelBuilder STATIC
    PVModelBuilder.cpp
    PVModelIO.cpp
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

# 运行环境提示：测试 exe 需要 OCC DLL 在 PATH 中（如 E:/APPRadioss/Tools/Win64/OCC/bin）。
