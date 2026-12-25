#include "OperatorPVGeometryBuild.h"
#include "PVModelBuilder.h"
#include "PVGeometryFITKMesh.h"

#include "FITK_Kernel/FITKCore/FITKOperatorRepo.h"
#include "FITK_Kernel/FITKAppFramework/FITKAppFramework.h"
#include "FITK_Kernel/FITKAppFramework/FITKGlobalData.h"
#include "FITK_Interface/FITKInterfaceModel/FITKUnstructuredMesh.h"
#include "FITK_Interface/FITKInterfaceGeometry/FITKAbsGeoImportBase.h"
#include "FITK_Interface/FITKInterfaceGeometry/FITKGeoCommandList.h"
#include "FITK_Interface/FITKInterfaceGeometry/FITKGeoInterfaceFactory.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QVariantList>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

namespace PVFITK
{
    namespace
    {
        QString resolveGmsh()
        {
            const QString env = qEnvironmentVariable("PV_GMSH_EXE");
            if (!env.isEmpty() && QFileInfo::exists(env))
                return env;
            const QStringList candidates = {
                QCoreApplication::applicationDirPath() + QStringLiteral("/runtime/gmsh/gmsh.exe"),
                QCoreApplication::applicationDirPath() + QStringLiteral("/Tools/gmsh/gmsh.exe"),
                QStringLiteral("E:/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe"),
                QStringLiteral("D:/FastCAE/OpenFascae/Tools/Win64/gmsh/gmsh.exe"),
                QStringLiteral("D:/FastCAE/OpenFascae/FITK_Apps/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe"),
                QStringLiteral("D:/FastCAETools/Win64/gmsh/gmsh.exe"),
                QStringLiteral("C:/Program Files/gmsh/bin/gmsh.exe")
            };
            for (const QString &c : candidates)
                if (QFileInfo::exists(c))
                    return c;
            return env;
        }

        // 通过 FastCAE 几何建模接口注册 PV 管道几何命令（FGTImport -> FITKGeoCommandList）
        bool registerFastCAEGeometry(const QString &stepPath, const QString &name, QString &err)
        {
            AppFrame::FITKApplication *app = qobject_cast<AppFrame::FITKApplication *>(qApp);
            if (!app || !app->getGlobalData())
            {
                err = QStringLiteral("FastCAE 应用/全局数据未初始化（需在 FastCAE 宿主进程中运行）");
                return false;
            }
            Interface::FITKGeoCommandList *geoList =
                app->getGlobalData()->getGeometryData<Interface::FITKGeoCommandList>();
            Interface::FITKInterfaceGeometryFactory *fac =
                Interface::FITKInterfaceGeometryFactory::getInstance();
            if (!geoList || !fac)
            {
                err = QStringLiteral("FastCAE 几何数据管理器/几何接口工厂不可用");
                return false;
            }
            Interface::FITKAbsGeoImportBase *cmd = fac->createCommandT<Interface::FITKAbsGeoImportBase>(
                Interface::FITKGeoEnum::FITKGeometryComType::FGTImport);
            if (!cmd)
            {
                err = QStringLiteral("FastCAE 无法创建 FGTImport 几何命令");
                return false;
            }
            cmd->setFileName(stepPath);
            cmd->setDataObjectName(geoList->checkName(name));
            if (!geoList->addAndUpdate(cmd, true))
            {
                err = QStringLiteral("FastCAE 几何命令 addAndUpdate 失败（FGTImport 未能读取 STEP）");
                return false;
            }
            return true;
        }

        std::vector<PV::PVModelBuilder::PathItem> readPathItems(const QVariant &v)
        {
            std::vector<PV::PVModelBuilder::PathItem> items;
            const QVariantList list = v.toList();
            for (const QVariant &raw : list)
            {
                const QVariantMap m = raw.toMap();
                PV::PVModelBuilder::PathItem it;
                it.isBend = m.value(QStringLiteral("isBend"), false).toBool();
                it.length = m.value(QStringLiteral("length"), 0.0).toDouble();
                it.angleDeg = m.value(QStringLiteral("angleDeg"), 0.0).toDouble();
                it.Rb = m.value(QStringLiteral("Rb"), 0.0).toDouble();
                items.push_back(it);
            }
            return items;
        }
    } // namespace

    OperatorPVGeometryBuild::OperatorPVGeometryBuild() = default;

    void OperatorPVGeometryBuild::publishResult(bool ok, const QString &message)
    {
        QJsonObject result;
        result.insert(QStringLiteral("ok"), ok);
        result.insert(QStringLiteral("message"), message);
        setArgs(QStringLiteral("ok"), ok);
        setArgs(QStringLiteral("message"), message);
        setArgs(QStringLiteral("result"), result);
        emit operatorAbstractSig2(this, QVariant::fromValue(result));
    }

    bool OperatorPVGeometryBuild::execProfession()
    {
        // ---------- 1. 读取 FastCAE 操作器参数 ----------
        int kind = 0;
        if (!argValue(QStringLiteral("kind"), kind))
        {
            publishResult(false, QStringLiteral("缺少参数 kind（0 直管 / 1 弯头 / 2 三通 / 3 弯头+支管 / 4 多弯头路径 / 5 路径+支管）"));
            return false;
        }
        double D = 0.0, t = 0.0, L = 0.0, h = 0.0;
        if (!argValue(QStringLiteral("D"), D) || !argValue(QStringLiteral("t"), t))
        {
            publishResult(false, QStringLiteral("缺少参数 D 或 t"));
            return false;
        }
        argValue(QStringLiteral("L"), L);
        argValue(QStringLiteral("h"), h);
        bool secondOrder = true;
        argValue(QStringLiteral("secondOrder"), secondOrder);
        bool doMesh = true;
        argValue(QStringLiteral("mesh"), doMesh);
        bool doRegister = true;
        argValue(QStringLiteral("registerFastCAEGeometry"), doRegister);
        QString workDir, gmshExe, modelInpPath, geometryStepPath, modelBdfPath;
        argValue(QStringLiteral("workDir"), workDir);
        argValue(QStringLiteral("gmshExe"), gmshExe);
        argValue(QStringLiteral("modelInpPath"), modelInpPath);
        argValue(QStringLiteral("geometryStepPath"), geometryStepPath);
        argValue(QStringLiteral("modelBdfPath"), modelBdfPath);
        if (workDir.isEmpty())
            workDir = QDir::currentPath() + QStringLiteral("/pv_geometry_work");
        if (modelInpPath.isEmpty())
            modelInpPath = workDir + QStringLiteral("/pv_geometry_model.inp");
        if (geometryStepPath.isEmpty())
            geometryStepPath = workDir + QStringLiteral("/pv_geometry.step");
        if (modelBdfPath.isEmpty())
            modelBdfPath = workDir + QStringLiteral("/pv_geometry_mesh.bdf");
        QDir().mkpath(workDir);

        // ---------- 2. 调用 3 号 PVGeometry 建模内核 ----------
        PV::PVModelBuilder builder;
        PV::BuildResult br;
        switch (kind)
        {
        case 0: // 直管
            br = builder.build(D, t, L, {});
            break;
        case 1: // 单弯头
        {
            double L1 = 0.0, L2 = 0.0, angle = 90.0, Rb = 0.0;
            argValue(QStringLiteral("L1"), L1);
            argValue(QStringLiteral("L2"), L2);
            argValue(QStringLiteral("angleDeg"), angle);
            argValue(QStringLiteral("Rb"), Rb);
            br = builder.buildBentPipe(D, t, L1, angle, Rb, L2);
            break;
        }
        case 2: // 三通
        {
            double L1 = 0.0, L2 = 0.0, branchZ = 0.0, Db = 0.0, tb = 0.0, Lb = 0.0;
            argValue(QStringLiteral("L1"), L1);
            argValue(QStringLiteral("L2"), L2);
            argValue(QStringLiteral("branchZ"), branchZ);
            argValue(QStringLiteral("Db"), Db);
            argValue(QStringLiteral("tb"), tb);
            argValue(QStringLiteral("Lb"), Lb);
            br = builder.buildTee(D, t, L1, L2, branchZ, Db, tb, Lb);
            break;
        }
        case 3: // 单弯头 + 支管组合
        {
            double L1 = 0.0, L2 = 0.0, angle = 90.0, Rb = 0.0, teeS = 0.0, Db = 0.0, tb = 0.0, Lb = 0.0;
            argValue(QStringLiteral("L1"), L1);
            argValue(QStringLiteral("L2"), L2);
            argValue(QStringLiteral("angleDeg"), angle);
            argValue(QStringLiteral("Rb"), Rb);
            argValue(QStringLiteral("teeS"), teeS);
            argValue(QStringLiteral("Db"), Db);
            argValue(QStringLiteral("tb"), tb);
            argValue(QStringLiteral("Lb"), Lb);
            br = builder.buildBentTee(D, t, L1, angle, Rb, L2, teeS, Db, tb, Lb);
            break;
        }
        case 4: // 多弯头路径
        {
            QVariant pathVar;
            if (!argValue(QStringLiteral("pathItems"), pathVar))
            {
                publishResult(false, QStringLiteral("kind=4 需要 pathItems 参数（列表：isBend/length/angleDeg/Rb）"));
                return false;
            }
            const auto items = readPathItems(pathVar);
            br = builder.buildPipePath(D, t, items);
            break;
        }
        case 5: // 多弯头路径 + 支管组合
        {
            QVariant pathVar;
            if (!argValue(QStringLiteral("pathItems"), pathVar))
            {
                publishResult(false, QStringLiteral("kind=5 需要 pathItems 参数"));
                return false;
            }
            double teeS = 0.0, Db = 0.0, tb = 0.0, Lb = 0.0;
            argValue(QStringLiteral("teeS"), teeS);
            argValue(QStringLiteral("Db"), Db);
            argValue(QStringLiteral("tb"), tb);
            argValue(QStringLiteral("Lb"), Lb);
            const auto items = readPathItems(pathVar);
            br = builder.buildPipeWithTee(D, t, items, teeS, Db, tb, Lb);
            break;
        }
        default:
            publishResult(false, QStringLiteral("不支持的 kind=%1（0~5）").arg(kind));
            return false;
        }
        if (!br.ok)
        {
            publishResult(false, QString::fromStdString(br.message));
            return false;
        }

        // ---------- 3. 网格（直管 C3D8；单弯头结构化 C3D8；三通/组合/路径 gmsh C3D10/C3D4） ----------
        PV::MeshData mesh;
        if (doMesh)
        {
            if (kind == 0)
            {
                if (h <= 0.0) h = t * 0.5; // Q-10：直管 h 默认 t/2（径向单元高度）
                const PV::MeshParams mp = PV::PVModelBuilder::suggestParams(D, t, L, h);
                if (!mp.valid)
                {
                    publishResult(false, QStringLiteral("直管网格参数 h=%1 非法（Q-10：0<h≤t/2=%2）").arg(h).arg(t * 0.5));
                    return false;
                }
                br = builder.mesh(mp, mesh);
            }
            else if (kind == 1)
            {
                // 单弯管：结构化 C3D8 六面体（壁厚径向多层），不依赖 gmsh；h 为轴向/环向特征尺寸
                if (h <= 0.0)
                {
                    publishResult(false, QStringLiteral("单弯头结构化网格需要特征尺寸 h>0"));
                    return false;
                }
                PV::MeshParams mp;
                mp.h = h;
                mp.secondOrder = false;
                br = builder.meshBentHex(mp, mesh);
            }
            else
            {
                if (h <= 0.0)
                {
                    publishResult(false, QStringLiteral("弯头/三通/组合/路径网格需要特征尺寸 h>0（gmsh clmax）"));
                    return false;
                }
                if (gmshExe.isEmpty())
                    gmshExe = resolveGmsh();
                if (gmshExe.isEmpty() || !QFileInfo::exists(gmshExe))
                {
                    publishResult(false, QStringLiteral("未找到 gmsh.exe：请设置环境变量 PV_GMSH_EXE 或传入 gmshExe"));
                    return false;
                }
                PV::MeshParams mp;
                mp.h = h;
                mp.secondOrder = secondOrder;
                const QString sub = workDir + QStringLiteral("/gmsh_%1").arg(kind);
                QDir().mkpath(sub);
                br = builder.meshByGmsh(mp, mesh, sub.toStdString(), gmshExe.toStdString());
            }
            if (!br.ok)
            {
                publishResult(false, QString::fromStdString(br.message));
                return false;
            }
        }

        // ---------- 4. 质量检查 + 模型片段/STEP 导出 ----------
        PV::MeshQualityReport qr;
        bool qualityPassed = false;
        if (doMesh)
        {
            const PV::BuildResult qres = PV::PVModelBuilder::assessMeshQuality(mesh, qr);
            qualityPassed = qres.ok;
            if (!builder.exportModelInp(mesh, modelInpPath.toStdString()))
            {
                publishResult(false, QStringLiteral("模型片段导出失败：%1").arg(modelInpPath));
                return false;
            }
            // 导出 FastCAE "Import Mesh" 可读的固定 8 列 Nastran BDF（视图显示用）
            if (!builder.exportMeshBdf(mesh, modelBdfPath.toStdString()))
            {
                publishResult(false, QStringLiteral("FastCAE 网格 BDF 导出失败：%1").arg(modelBdfPath));
                return false;
            }
        }
        const PV::BuildResult stepRes = builder.exportGeometryStep(geometryStepPath.toStdString());
        if (!stepRes.ok)
        {
            publishResult(false, QString::fromStdString(stepRes.message));
            return false;
        }

        // ---------- 4.5 网格转 FastCAE/FITK 网格数据（Interface::FITKUnstructuredMesh） ----------
        bool fitkMeshCreated = false;
        bool fastcaeMeshRegistered = false;
        QString fitkMeshMessage;
        Interface::FITKUnstructuredMesh *fitkMesh = nullptr;
        if (doMesh)
        {
            fitkMesh = PVGeometryFITKMesh::toFITKMesh(mesh, QStringLiteral("PVGeometryMesh_%1").arg(kind), fitkMeshMessage);
            if (fitkMesh)
            {
                fitkMeshCreated = true;
                if (PVGeometryFITKMesh::storeInComponent(fitkMesh, QStringLiteral("PVGeometryMesh"), fitkMeshMessage))
                    fastcaeMeshRegistered = true;
                else
                {
                    delete fitkMesh;
                    fitkMesh = nullptr;
                }
            }
        }

        // ---------- 5. 写入 FastCAE 几何命令管理器（FITK 建模接口） ----------
        bool fastcaeRegistered = false;
        QString fastcaeMessage;
        if (doRegister)
            fastcaeRegistered = registerFastCAEGeometry(geometryStepPath, QStringLiteral("PVPipe_%1").arg(kind), fastcaeMessage);

        // ---------- 6. 回传结果（setArgs + 信号） ----------
        QJsonObject result;
        result.insert(QStringLiteral("ok"), true);
        result.insert(QStringLiteral("message"), QString::fromStdString(br.message));
        result.insert(QStringLiteral("kind"), kind);
        result.insert(QStringLiteral("geometryStepPath"), geometryStepPath);
        result.insert(QStringLiteral("modelInpPath"), modelInpPath);
        if (doMesh) result.insert(QStringLiteral("modelBdfPath"), modelBdfPath);
        result.insert(QStringLiteral("fastcaeGeometryRegistered"), fastcaeRegistered);
        if (!fastcaeMessage.isEmpty())
            result.insert(QStringLiteral("fastcaeMessage"), fastcaeMessage);
        result.insert(QStringLiteral("fitkMeshCreated"), fitkMeshCreated);
        result.insert(QStringLiteral("fastcaeMeshRegistered"), fastcaeMeshRegistered);
        if (!fitkMeshMessage.isEmpty())
            result.insert(QStringLiteral("fitkMeshMessage"), fitkMeshMessage);
        if (fastcaeMeshRegistered && fitkMesh)
        {
            result.insert(QStringLiteral("fitkMeshName"), fitkMesh->getDataObjectName());
            result.insert(QStringLiteral("fitkMeshNodeCount"), fitkMesh->getNodeCount());
            result.insert(QStringLiteral("fitkMeshElementCount"), fitkMesh->getElementCount());
            result.insert(QStringLiteral("fitkMeshElementType"), QStringLiteral("FITK ") + QString::fromStdString(mesh.elementType));
        }
        if (doMesh)
        {
            result.insert(QStringLiteral("nodeCount"), mesh.nodeCount());
            result.insert(QStringLiteral("elementCount"), mesh.elementCount());
            result.insert(QStringLiteral("elementType"), QString::fromStdString(mesh.elementType));
            result.insert(QStringLiteral("hMm"), mesh.hMm);
            result.insert(QStringLiteral("hFeatureSize"), mesh.hFeatureSize);
            result.insert(QStringLiteral("qualityPassed"), qualityPassed);
            result.insert(QStringLiteral("maxAspectRatio"), qr.maxAspectRatio);
            result.insert(QStringLiteral("maxSkewness"), qr.maxSkewness);
            result.insert(QStringLiteral("minJacobian"), qr.minJacobian);
            setArgs(QStringLiteral("nodeCount"), mesh.nodeCount());
            setArgs(QStringLiteral("elementCount"), mesh.elementCount());
            setArgs(QStringLiteral("elementType"), QString::fromStdString(mesh.elementType));
            setArgs(QStringLiteral("hMm"), mesh.hMm);
            setArgs(QStringLiteral("hFeatureSize"), mesh.hFeatureSize);
            setArgs(QStringLiteral("qualityPassed"), qualityPassed);
        }
        if (fastcaeMeshRegistered && fitkMesh)
            setArgs(QStringLiteral("fitkMesh"), fitkMesh->FITKObj2QVarient());
        setArgs(QStringLiteral("fitkMeshCreated"), fitkMeshCreated);
        setArgs(QStringLiteral("fastcaeMeshRegistered"), fastcaeMeshRegistered);
        setArgs(QStringLiteral("ok"), true);
        setArgs(QStringLiteral("message"), QString::fromStdString(br.message));
        setArgs(QStringLiteral("geometryStepPath"), geometryStepPath);
        setArgs(QStringLiteral("modelInpPath"), modelInpPath);
        if (doMesh) setArgs(QStringLiteral("modelBdfPath"), modelBdfPath);
        setArgs(QStringLiteral("fastcaeGeometryRegistered"), fastcaeRegistered);
        setArgs(QStringLiteral("result"), result);
        emit operatorAbstractSig2(this, QVariant::fromValue(result));
        return true;
    }
    // 注册到 FastCAE 操作器仓库（动作名：actionPVGeometryBuild，不覆盖 FastCAE 原生动作）
    Register2FITKOperatorRepo(actionPVGeometryBuild, OperatorPVGeometryBuild);
} // namespace PVFITK
