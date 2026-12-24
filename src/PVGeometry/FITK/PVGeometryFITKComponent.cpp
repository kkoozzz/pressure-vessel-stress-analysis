#include "PVGeometryFITKComponent.h"

#include "PVModelBuilder.h"
#include "FITK_Kernel/FITKCore/FITKAbstractDataObject.h"

#include <QString>

namespace PVFITK
{
    PVGeometryFITKComponent::~PVGeometryFITKComponent()
    {
        // 组件持有 FITK 网格等数据对象（setDataObject 不接管释放）。
        const auto objs = _dataObjects.values();
        _dataObjects.clear();
        for (Core::FITKAbstractDataObject *obj : objs)
            delete obj;
    }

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
