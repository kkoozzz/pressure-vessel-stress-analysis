#pragma once

// 3 号 PVGeometry —— PV::MeshData -> FastCAE/FITK 网格数据（Interface::FITKUnstructuredMesh）
// 单元映射：C3D8 -> Hex8，C3D4 -> Tet4，C3D10 -> Tet10（Abaqus 节点序，与 FITK 单元一致）。
#include "PVModelTypes.h"

#include <QString>

namespace Interface
{
    class FITKUnstructuredMesh;
}

namespace PVFITK
{
    class PVGeometryFITKMesh
    {
    public:
        // 创建 FITK 非结构网格数据对象（节点 ID 保留 PV nodeIds；单元 ID 保留 elementIds）。
        // 失败返回 nullptr 并填 err。调用方负责释放（storeInComponent 成功后由 PVGeometry 组件持有）。
        static Interface::FITKUnstructuredMesh *toFITKMesh(const PV::MeshData &data,
                                                           const QString &name,
                                                           QString &err);

        // 存入 FastCAE 组件 PVGeometry 的数据对象表（key 默认 "PVGeometryMesh"）；
        // 需要宿主在 ComponentFactory 中挂载 PVGeometryFITKComponent。
        static bool storeInComponent(Interface::FITKUnstructuredMesh *mesh,
                                     const QString &key,
                                     QString &err);
    };
}
