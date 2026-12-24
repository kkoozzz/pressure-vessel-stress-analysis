#include "PVPipePlugin.h"

#include <QLibrary>

// FastCAE/OpenFascae 插件动态库识别接口。
// 当前宿主使用 APPRadioss 示例程序，插件密钥必须与宿主 setPluginKey 一致。
extern "C" __declspec(dllexport) QString FITKLibraryRecognizeFun()
{
    return QStringLiteral("RadiossAppPlugin");
}

extern "C" __declspec(dllexport) AppFrame::FITKAbstractPlugin* FITKLibraryLoadFun(QLibrary* lib)
{
    return new PVPipePlugin(lib);
}