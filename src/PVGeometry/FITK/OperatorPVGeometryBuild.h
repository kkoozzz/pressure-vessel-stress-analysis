#pragma once

// 3 号 PVGeometry —— FastCAE / FITK 二次开发接入（动作操作器）
// 在 FastCAE 插件框架中注册操作器 actionPVGeometryBuild：
//   - 由 FastCAE 动作/Ribbon 或 2 号工作台通过 FITKOPERREPO 获取并设置参数；
//   - 调用 PV::PVModelBuilder 完成直管/弯头/三通/多弯头/弯头+支管组合建模与网格；
//   - 生成 STEP 后通过 FastCAE 几何建模接口（FITKInterfaceGeometryFactory 的 FGTImport 命令）
//     写入 FITKGeoCommandList，由 FastCAE 管理几何数据并显示在三维视图中。
#include "FITK_Kernel/FITKCore/FITKActionOperator.h"

#include <QVariant>
#include <QString>

namespace PVFITK
{
    // 说明：本类不声明自定义信号/槽，基类 FITKActionOperator 已提供 QObject 信号，
    // 因此不需要 Q_OBJECT/moc（同时规避 Qt5 moc 在中文源码路径下的路径编码问题）。
    class OperatorPVGeometryBuild : public Core::FITKActionOperator
    {
    public:
        explicit OperatorPVGeometryBuild();
        ~OperatorPVGeometryBuild() override = default;

        // 读取参数 -> 调用 PVModelBuilder -> 导出模型片段/STEP -> 注册 FastCAE 几何命令
        bool execProfession() override;

    private:
        void publishResult(bool ok, const QString &message);
    };
}
