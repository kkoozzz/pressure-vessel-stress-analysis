#include "PVGeometryFITKComponent.h"

#include "PVModelBuilder.h"

#include <QString>

namespace PVFITK
{
    void PVGeometryFITKComponent::init()
    {
        // 组件加载时由静态注册表 Register2FITKOperatorRepo(actionPVGeometryBuild, ...)
        // 将 OperatorPVGeometryBuild 注入 FITKOperatorRepo；此处仅做数据对象占位。
        // 通过 FITKOPERREPO->getOperator("actionPVGeometryBuild") 即可获取操作器。
    }

    QString PVGeometryFITKComponent::getComponentName()
    {
        return QStringLiteral("PVGeometry");
    }
}
