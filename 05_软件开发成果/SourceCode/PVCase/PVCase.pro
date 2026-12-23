# PVUI —— 压力管道应力分析界面骨架（2 号）
# 构建：qmake 或 CMake 均可；复用 ../PVValidation 的输入校验模块。
QT += core gui widgets
TEMPLATE = app
TARGET = PVUI
CONFIG += c++17 release
CONFIG -= debug

INCLUDEPATH += $$PWD $$PWD/../PVValidation

HEADERS += \
    $$PWD/PVUiTypes.h \
    $$PWD/PVFluidPreview.h \
    $$PWD/PipeWizardDialog.h \
    $$PWD/../PVValidation/PVValidationTypes.h \
    $$PWD/../PVValidation/PVValidator.h \
    $$PWD/../PVValidation/PVLog.h \
    $$PWD/../PVValidation/PVSolverGuard.h

SOURCES += \
    $$PWD/main.cpp \
    $$PWD/PVFluidPreview.cpp \
    $$PWD/PipeWizardDialog.cpp \
    $$PWD/../PVValidation/PVValidationTypes.cpp \
    $$PWD/../PVValidation/PVValidator.cpp \
    $$PWD/../PVValidation/PVLog.cpp \
    $$PWD/../PVValidation/PVSolverGuard.cpp

OBJECTS_DIR = $$PWD/build/obj
MOC_DIR = $$PWD/build/moc
RCC_DIR = $$PWD/build/rcc
DESTDIR = $$PWD/build/bin

msvc: QMAKE_CXXFLAGS += /utf-8 /W3