QT += core gui widgets

TEMPLATE = lib
CONFIG += dll c++11 release
CONFIG -= debug
win32-msvc*: QMAKE_CXXFLAGS += /utf-8
TARGET = PVPipePlugin
DESTDIR = $$PWD/bin

# FastCAE/OpenFascae 应用源码根目录（包含 FITK_Kernel/FITK_Interface/FITK_Component 与 output/bin）
FASTCAE_APP_ROOT = $$(FASTCAE_APP_ROOT)
isEmpty(FASTCAE_APP_ROOT) {
    FASTCAE_APP_ROOT = D:/FastCAE/OpenFascae/FITK_Apps/APPRadioss
}

INCLUDEPATH += $$FASTCAE_APP_ROOT
LIBS += -L$$FASTCAE_APP_ROOT/output/bin -lFITKAppFramework -lFITKCore

SOURCES += \
    PVPipePlugin.cpp \
    dllmain.cpp

HEADERS += \
    PVPipePlugin.h