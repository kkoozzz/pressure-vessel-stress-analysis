#include "FastCAEHost.h"

#ifdef PV_WITH_FASTCAE

#include "FITK_Kernel/FITKAppFramework/FITKAppFramework.h"
#include "FITK_Kernel/FITKAppFramework/FITKGlobalData.h"
#include "FITK_Kernel/FITKCore/FITKOperatorRepo.h"
#include "FITK_Interface/FITKInterfaceGeometry/FITKGeoCommandList.h"
#include "FITK/OperatorPVGeometryBuild.h"

#include <QJsonObject>
#include <QVariant>

#endif

namespace PV {

#ifdef PV_WITH_FASTCAE
namespace {
bool hasFastCaeGlobalGeometry()
{
    AppFrame::FITKApplication *app = qobject_cast<AppFrame::FITKApplication *>(qApp);
    if (!app || !app->getGlobalData())
        return false;
    return app->getGlobalData()->getGeometryData<Interface::FITKGeoCommandList>() != nullptr;
}
} // namespace
#endif

bool fastCaeHostActive()
{
#ifdef PV_WITH_FASTCAE
    return hasFastCaeGlobalGeometry();
#else
    return false;
#endif
}

bool fastCaeBuildStraight(double D, double t, double L, double h,
                          const QString &workDir,
                          const QString &stepPath,
                          const QString &modelInpPath,
                          FastCaeBuildInfo &info)
{
    info = FastCaeBuildInfo();
#ifdef PV_WITH_FASTCAE
    if (!hasFastCaeGlobalGeometry())
    {
        info.message = QStringLiteral("FastCAE 全局数据未就绪（缺少 FITKGeoCommandList）");
        return false;
    }

    PVFITK::OperatorPVGeometryBuild *op =
        FITKOPERREPO->getOperatorT<PVFITK::OperatorPVGeometryBuild>(QStringLiteral("actionPVGeometryBuild"));
    if (!op)
    {
        info.message = QStringLiteral("FastCAE 操作器仓库中未找到 actionPVGeometryBuild");
        return false;
    }

    op->setArgs(QStringLiteral("kind"), 0);
    op->setArgs(QStringLiteral("D"), D);
    op->setArgs(QStringLiteral("t"), t);
    op->setArgs(QStringLiteral("L"), L);
    op->setArgs(QStringLiteral("h"), h);
    op->setArgs(QStringLiteral("workDir"), workDir);
    op->setArgs(QStringLiteral("geometryStepPath"), stepPath);
    op->setArgs(QStringLiteral("modelInpPath"), modelInpPath);
    op->setArgs(QStringLiteral("registerFastCAEGeometry"), true);

    const bool execOk = op->execProfession();
    QVariant resultVar;
    op->argValue(QStringLiteral("result"), resultVar);
    const QJsonObject result = resultVar.toJsonObject();

    info.registered = result.value(QStringLiteral("fastcaeGeometryRegistered")).toBool();
    info.message = result.value(QStringLiteral("message")).toString();
    info.stepPath = result.value(QStringLiteral("geometryStepPath")).toString();
    info.modelInpPath = result.value(QStringLiteral("modelInpPath")).toString();
    info.modelBdfPath = result.value(QStringLiteral("modelBdfPath")).toString();
    info.nodeCount = result.value(QStringLiteral("nodeCount")).toInt();
    info.elementCount = result.value(QStringLiteral("elementCount")).toInt();

    info.fitkMeshCreated = result.value(QStringLiteral("fitkMeshCreated")).toBool();
    info.meshRegistered = result.value(QStringLiteral("fastcaeMeshRegistered")).toBool();
    info.fitkMeshName = result.value(QStringLiteral("fitkMeshName")).toString();
    info.fitkMeshMessage = result.value(QStringLiteral("fitkMeshMessage")).toString();
    info.fitkMeshNodeCount = result.value(QStringLiteral("fitkMeshNodeCount")).toInt();
    info.fitkMeshElementCount = result.value(QStringLiteral("fitkMeshElementCount")).toInt();
    info.fitkMeshElementType = result.value(QStringLiteral("fitkMeshElementType")).toString();

    if (!info.registered && result.contains(QStringLiteral("fastcaeMessage")))
    {
        const QString fcMsg = result.value(QStringLiteral("fastcaeMessage")).toString();
        if (!fcMsg.isEmpty())
            info.message += QStringLiteral("；") + fcMsg;
    }

    return execOk && result.value(QStringLiteral("ok")).toBool();
#else
    Q_UNUSED(D); Q_UNUSED(t); Q_UNUSED(L); Q_UNUSED(h);
    Q_UNUSED(workDir); Q_UNUSED(stepPath); Q_UNUSED(modelInpPath);
    info.message = QStringLiteral("本次构建未启用 FastCAE/FITK（需要设置 PV_FASTCAE_SOURCE_DIR）");
    return false;
#endif
}

bool fastCaeBuildBend(double D, double t, double L1, double angleDeg, double Rb, double L2,
                      double h, const QString &workDir, const QString &stepPath,
                      const QString &modelInpPath, const QString &gmshExe,
                      FastCaeBuildInfo &info)
{
    info = FastCaeBuildInfo();
#ifdef PV_WITH_FASTCAE
    if (!hasFastCaeGlobalGeometry())
    {
        info.message = QStringLiteral("FastCAE 全局数据未就绪（缺少 FITKGeoCommandList）");
        return false;
    }
    PVFITK::OperatorPVGeometryBuild *op =
        FITKOPERREPO->getOperatorT<PVFITK::OperatorPVGeometryBuild>(QStringLiteral("actionPVGeometryBuild"));
    if (!op)
    {
        info.message = QStringLiteral("FastCAE 操作器仓库中未找到 actionPVGeometryBuild");
        return false;
    }

    op->setArgs(QStringLiteral("kind"), 1);
    op->setArgs(QStringLiteral("D"), D);
    op->setArgs(QStringLiteral("t"), t);
    op->setArgs(QStringLiteral("L1"), L1);
    op->setArgs(QStringLiteral("L2"), L2);
    op->setArgs(QStringLiteral("angleDeg"), angleDeg);
    op->setArgs(QStringLiteral("Rb"), Rb);
    op->setArgs(QStringLiteral("h"), h);
    op->setArgs(QStringLiteral("secondOrder"), false);
    op->setArgs(QStringLiteral("mesh"), true);
    op->setArgs(QStringLiteral("workDir"), workDir);
    op->setArgs(QStringLiteral("geometryStepPath"), stepPath);
    op->setArgs(QStringLiteral("modelInpPath"), modelInpPath);
    op->setArgs(QStringLiteral("registerFastCAEGeometry"), true);
    if (!gmshExe.isEmpty())
        op->setArgs(QStringLiteral("gmshExe"), gmshExe);

    const bool execOk = op->execProfession();
    QVariant resultVar;
    op->argValue(QStringLiteral("result"), resultVar);
    const QJsonObject result = resultVar.toJsonObject();

    info.registered = result.value(QStringLiteral("fastcaeGeometryRegistered")).toBool();
    info.message = result.value(QStringLiteral("message")).toString();
    info.stepPath = result.value(QStringLiteral("geometryStepPath")).toString();
    info.modelInpPath = result.value(QStringLiteral("modelInpPath")).toString();
    info.modelBdfPath = result.value(QStringLiteral("modelBdfPath")).toString();
    info.nodeCount = result.value(QStringLiteral("nodeCount")).toInt();
    info.elementCount = result.value(QStringLiteral("elementCount")).toInt();

    info.fitkMeshCreated = result.value(QStringLiteral("fitkMeshCreated")).toBool();
    info.meshRegistered = result.value(QStringLiteral("fastcaeMeshRegistered")).toBool();
    info.fitkMeshName = result.value(QStringLiteral("fitkMeshName")).toString();
    info.fitkMeshMessage = result.value(QStringLiteral("fitkMeshMessage")).toString();
    info.fitkMeshNodeCount = result.value(QStringLiteral("fitkMeshNodeCount")).toInt();
    info.fitkMeshElementCount = result.value(QStringLiteral("fitkMeshElementCount")).toInt();
    info.fitkMeshElementType = result.value(QStringLiteral("fitkMeshElementType")).toString();

    if (!info.registered && result.contains(QStringLiteral("fastcaeMessage")))
    {
        const QString fcMsg = result.value(QStringLiteral("fastcaeMessage")).toString();
        if (!fcMsg.isEmpty())
            info.message += QStringLiteral("；") + fcMsg;
    }
    return execOk && result.value(QStringLiteral("ok")).toBool();
#else
    Q_UNUSED(D); Q_UNUSED(t); Q_UNUSED(L1); Q_UNUSED(angleDeg); Q_UNUSED(Rb);
    Q_UNUSED(L2); Q_UNUSED(h); Q_UNUSED(workDir); Q_UNUSED(stepPath);
    Q_UNUSED(modelInpPath); Q_UNUSED(gmshExe);
    info.message = QStringLiteral("本次构建未启用 FastCAE/FITK（需要设置 PV_FASTCAE_SOURCE_DIR）");
    return false;
#endif
}

bool fastCaeBuildTee(double D, double t, double L1, double L2, double branchZ,
                     double Db, double tb, double Lb, double h,
                     const QString &workDir, const QString &stepPath,
                     const QString &modelInpPath, const QString &gmshExe,
                     FastCaeBuildInfo &info)
{
    info = FastCaeBuildInfo();
#ifdef PV_WITH_FASTCAE
    if (!hasFastCaeGlobalGeometry())
    {
        info.message = QStringLiteral("FastCAE 全局数据未就绪（缺少 FITKGeoCommandList）");
        return false;
    }
    PVFITK::OperatorPVGeometryBuild *op =
        FITKOPERREPO->getOperatorT<PVFITK::OperatorPVGeometryBuild>(QStringLiteral("actionPVGeometryBuild"));
    if (!op)
    {
        info.message = QStringLiteral("FastCAE 操作器仓库中未找到 actionPVGeometryBuild");
        return false;
    }

    op->setArgs(QStringLiteral("kind"), 2);
    op->setArgs(QStringLiteral("D"), D);
    op->setArgs(QStringLiteral("t"), t);
    op->setArgs(QStringLiteral("L1"), L1);
    op->setArgs(QStringLiteral("L2"), L2);
    op->setArgs(QStringLiteral("branchZ"), branchZ);
    op->setArgs(QStringLiteral("Db"), Db);
    op->setArgs(QStringLiteral("tb"), tb);
    op->setArgs(QStringLiteral("Lb"), Lb);
    op->setArgs(QStringLiteral("h"), h);
    op->setArgs(QStringLiteral("secondOrder"), false);
    op->setArgs(QStringLiteral("mesh"), true);
    op->setArgs(QStringLiteral("workDir"), workDir);
    op->setArgs(QStringLiteral("geometryStepPath"), stepPath);
    op->setArgs(QStringLiteral("modelInpPath"), modelInpPath);
    op->setArgs(QStringLiteral("registerFastCAEGeometry"), true);
    if (!gmshExe.isEmpty())
        op->setArgs(QStringLiteral("gmshExe"), gmshExe);

    const bool execOk = op->execProfession();
    QVariant resultVar;
    op->argValue(QStringLiteral("result"), resultVar);
    const QJsonObject result = resultVar.toJsonObject();

    info.registered = result.value(QStringLiteral("fastcaeGeometryRegistered")).toBool();
    info.message = result.value(QStringLiteral("message")).toString();
    info.stepPath = result.value(QStringLiteral("geometryStepPath")).toString();
    info.modelInpPath = result.value(QStringLiteral("modelInpPath")).toString();
    info.modelBdfPath = result.value(QStringLiteral("modelBdfPath")).toString();
    info.nodeCount = result.value(QStringLiteral("nodeCount")).toInt();
    info.elementCount = result.value(QStringLiteral("elementCount")).toInt();

    info.fitkMeshCreated = result.value(QStringLiteral("fitkMeshCreated")).toBool();
    info.meshRegistered = result.value(QStringLiteral("fastcaeMeshRegistered")).toBool();
    info.fitkMeshName = result.value(QStringLiteral("fitkMeshName")).toString();
    info.fitkMeshMessage = result.value(QStringLiteral("fitkMeshMessage")).toString();
    info.fitkMeshNodeCount = result.value(QStringLiteral("fitkMeshNodeCount")).toInt();
    info.fitkMeshElementCount = result.value(QStringLiteral("fitkMeshElementCount")).toInt();
    info.fitkMeshElementType = result.value(QStringLiteral("fitkMeshElementType")).toString();

    if (!info.registered && result.contains(QStringLiteral("fastcaeMessage")))
    {
        const QString fcMsg = result.value(QStringLiteral("fastcaeMessage")).toString();
        if (!fcMsg.isEmpty())
            info.message += QStringLiteral("；") + fcMsg;
    }
    return execOk && result.value(QStringLiteral("ok")).toBool();
#else
    Q_UNUSED(D); Q_UNUSED(t); Q_UNUSED(L1); Q_UNUSED(L2); Q_UNUSED(branchZ);
    Q_UNUSED(Db); Q_UNUSED(tb); Q_UNUSED(Lb); Q_UNUSED(h); Q_UNUSED(workDir);
    Q_UNUSED(stepPath); Q_UNUSED(modelInpPath); Q_UNUSED(gmshExe);
    info.message = QStringLiteral("本次构建未启用 FastCAE/FITK（需要设置 PV_FASTCAE_SOURCE_DIR）");
    return false;
#endif
}

} // namespace PV