#pragma once

// 3 号 PVGeometry —— FastCAE / FITK 组件接口
// 在 FastCAE 的 ComponentFactory 中挂载（组件名 PVGeometry），加载本模块的
// 动作操作器 actionPVGeometryBuild 并对外暴露几何/网格建模能力。
#include "FITK_Kernel/FITKAppFramework/FITKComponentInterface.h"

namespace PVFITK
{
    class PVGeometryFITKComponent : public AppFrame::FITKComponentInterface
    {
    public:
        explicit PVGeometryFITKComponent() = default;
        ~PVGeometryFITKComponent() override = default;

        void init() override;
        QString getComponentName() override;
    };
}
