#include "PVGeometryFITKMesh.h"

#include "FITK_Interface/FITKInterfaceModel/FITKUnstructuredMesh.h"
#include "FITK_Interface/FITKInterfaceModel/FITKAbstractElement.h"
#include "FITK_Interface/FITKInterfaceModel/FITKElementFactory.h"
#include "FITK_Interface/FITKInterfaceModel/FITKModelEnum.h"
#include "FITK_Kernel/FITKAppFramework/FITKAppFramework.h"
#include "FITK_Kernel/FITKAppFramework/FITKComponents.h"
#include "FITK_Kernel/FITKAppFramework/FITKComponentInterface.h"

#include <QCoreApplication>
#include <QList>

namespace PVFITK
{
    namespace
    {
        bool resolveEleType(const QString &elementType, Interface::FITKModelEnum::FITKEleType &type, int &expectedNodes)
        {
            if (elementType == QStringLiteral("C3D8")) { type = Interface::FITKModelEnum::FITKEleType::Hex8; expectedNodes = 8; return true; }
            if (elementType == QStringLiteral("C3D4")) { type = Interface::FITKModelEnum::FITKEleType::Tet4; expectedNodes = 4; return true; }
            if (elementType == QStringLiteral("C3D10")) { type = Interface::FITKModelEnum::FITKEleType::Tet10; expectedNodes = 10; return true; }
            return false;
        }
    } // namespace

    Interface::FITKUnstructuredMesh *PVGeometryFITKMesh::toFITKMesh(const PV::MeshData &data,
                                                                     const QString &name,
                                                                     QString &err)
    {
        if (data.nodeCount() <= 0 || data.elementCount() <= 0)
        {
            err = QStringLiteral("PV::MeshData 为空（节点数/单元数为 0）");
            return nullptr;
        }
        const QString eleName = QString::fromStdString(data.elementType);
        Interface::FITKModelEnum::FITKEleType eleType = Interface::FITKModelEnum::FITKEleType::EleNone;
        int expectedNodes = 0;
        if (!resolveEleType(eleName, eleType, expectedNodes))
        {
            err = QStringLiteral("不支持的单元类型 %1（FITK 网格转换支持 C3D8/C3D4/C3D10）").arg(eleName);
            return nullptr;
        }
        const int stride = data.nodesPerElement > 0 ? data.nodesPerElement : expectedNodes;
        if (stride != expectedNodes)
        {
            err = QStringLiteral("单元 %1 节点数 %2 与类型要求 %3 不一致").arg(eleName).arg(stride).arg(expectedNodes);
            return nullptr;
        }
        if (int(data.elements.size()) != data.elementCount() * stride)
        {
            err = QStringLiteral("PV::MeshData 单元连接数组长度与单元数不一致");
            return nullptr;
        }

        Interface::FITKUnstructuredMesh *mesh = new Interface::FITKUnstructuredMesh;
        mesh->setDataObjectName(name);

        // 节点：保留 PV::MeshData 的节点号（与 .frd / 模型片段一致）
        for (int i = 0; i < data.nodeCount(); ++i)
        {
            const int id = data.nodeIds[i];
            const double x = data.nodes[size_t(i) * 3];
            const double y = data.nodes[size_t(i) * 3 + 1];
            const double z = data.nodes[size_t(i) * 3 + 2];
            mesh->addNode(id, x, y, z, false, 0);
        }

        // 单元：C3D8 -> Hex8，C3D4 -> Tet4，C3D10 -> Tet10（Abaqus 节点序）
        for (int e = 0; e < data.elementCount(); ++e)
        {
            Interface::FITKAbstractElement *ele = Interface::FITKElementFactory::createElement(eleType);
            if (!ele)
            {
                err = QStringLiteral("FITKElementFactory 无法创建单元类型 %1").arg(eleName);
                delete mesh;
                return nullptr;
            }
            QList<int> ids;
            ids.reserve(stride);
            for (int k = 0; k < stride; ++k)
                ids.append(data.elements[size_t(e) * stride + k]);
            if (ids.size() != ele->getNodeCount())
            {
                err = QStringLiteral("第 %1 个单元节点数与 FITK 单元定义不一致").arg(e + 1);
                delete ele;
                delete mesh;
                return nullptr;
            }
            ele->setNodeID(ids);
            ele->setEleID(data.elementIds[e]);
            mesh->appendElement(ele);
        }

        mesh->update();
        if (mesh->getNodeCount() != data.nodeCount() || mesh->getElementCount() != data.elementCount())
        {
            err = QStringLiteral("FITK 网格转换后数量不一致：节点 %1/%2，单元 %3/%4")
                      .arg(mesh->getNodeCount()).arg(data.nodeCount())
                      .arg(mesh->getElementCount()).arg(data.elementCount());
            delete mesh;
            return nullptr;
        }
        err.clear();
        return mesh;
    }

    bool PVGeometryFITKMesh::storeInComponent(Interface::FITKUnstructuredMesh *mesh,
                                              const QString &key,
                                              QString &err)
    {
        if (!mesh)
        {
            err = QStringLiteral("FITK 网格指针为空");
            return false;
        }
        AppFrame::FITKApplication *app = qobject_cast<AppFrame::FITKApplication *>(qApp);
        if (!app || !app->getComponents())
        {
            err = QStringLiteral("FastCAE 应用/组件管理器未初始化（需在 FastCAE 宿主进程中运行）");
            return false;
        }
        AppFrame::FITKComponentInterface *comp = app->getComponents()->getComponentByName(QStringLiteral("PVGeometry"));
        if (!comp)
        {
            err = QStringLiteral("未找到 PVGeometry 组件：请在 ComponentFactory 中挂载 PVFITK::PVGeometryFITKComponent");
            return false;
        }
        Core::FITKAbstractDataObject *old = comp->getDataObject(key);
        if (old && old != mesh)
        {
            comp->setDataObject(key, nullptr);
            delete old;
        }
        comp->setDataObject(key, mesh);
        err.clear();
        return true;
    }
} // namespace PVFITK
