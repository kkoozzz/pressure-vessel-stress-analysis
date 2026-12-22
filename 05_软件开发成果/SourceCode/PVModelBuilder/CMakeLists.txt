cmake_minimum_required(VERSION 3.16)
project(PVModelBuilder LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/utf-8 /W4)
endif()

add_library(PVModelBuilder STATIC
    PVModelBuilder.cpp
)
target_include_directories(PVModelBuilder PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(PVModelBuilderTests tests/main.cpp)
target_link_libraries(PVModelBuilderTests PRIVATE PVModelBuilder)

# 演示：生成 DN500 直管网格并导出 mesh-only .inp（调试用，完整 .inp 由 4 号 InpWriter 生成）
add_custom_command(TARGET PVModelBuilderTests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E echo "PVModelBuilderTests built: $<TARGET_FILE:PVModelBuilderTests>")
