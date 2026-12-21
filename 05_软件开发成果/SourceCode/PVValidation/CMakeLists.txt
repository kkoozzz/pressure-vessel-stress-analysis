cmake_minimum_required(VERSION 3.16)
project(PVValidation LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC OFF)
set(CMAKE_AUTORCC OFF)

if(MSVC)
    add_compile_options(/utf-8 /W4)
endif()

find_package(Qt5 5.12 REQUIRED COMPONENTS Core)

add_library(PVValidation STATIC
    PVValidationTypes.cpp
    PVValidator.cpp
    PVLog.cpp
    PVSolverGuard.cpp
)

target_include_directories(PVValidation PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(PVValidation PUBLIC Qt5::Core)

add_executable(PVValidationTests tests/main.cpp)
target_link_libraries(PVValidationTests PRIVATE PVValidation)
