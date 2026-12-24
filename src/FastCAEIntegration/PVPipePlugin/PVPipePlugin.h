#ifndef PVPIPE_PLUGIN_H
#define PVPIPE_PLUGIN_H

#include "FITK_Kernel/FITKAppFramework/FITKAbstractPlugin.h"

class QMenu;
class QAction;
class QWidget;

// FastCAE/OpenFascae 插件：在 FastCAE 主窗口中提供压力管道分析入口。
// 当前阶段是迁移用的过渡入口，后续几何/网格与后处理将逐步替换为 FastCAE 原生模块。
class PVPipePlugin : public AppFrame::FITKAbstractPlugin
{
public:
    explicit PVPipePlugin(QLibrary* dylibrary);
    ~PVPipePlugin() override;

    QString getPluginName() override;
    bool exec() override;

private:
    void install() override;
    void unInstall() override;

    void attachMenu();
    void openWorkbench();

private:
    QWidget* m_mainWindow = nullptr;
    QMenu* m_menu = nullptr;
    QAction* m_action = nullptr;
};

#endif // PVPIPE_PLUGIN_H