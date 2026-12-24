#pragma once

#include <QString>

namespace PV {

struct FastCaeBuildInfo
{
    bool registered = false;
    QString message;
    QString stepPath;
    QString modelInpPath;
    QString modelBdfPath; // 3 号 v0.5.1：FastCAE Import Mesh 可读的固定 8 列 Nastran BDF
    int nodeCount = 0;
    int elementCount = 0;

    // 3 号 PVGeometry v0.5+：转换并写入 PVGeometry 组件的 FITKUnstructuredMesh
    bool fitkMeshCreated = false;
    bool meshRegistered = false;
    QString fitkMeshName;
    QString fitkMeshMessage;
    int fitkMeshNodeCount = 0;
    int fitkMeshElementCount = 0;
    QString fitkMeshElementType;
};

// 当前进程是否由 FastCAE/FITK 宿主驱动（PVUI 的 main.cpp 在启用 FastCAE 时使用 FITKApplication）。
bool fastCaeHostActive();

// 通过 3 号注册的 FastCAE/FITK 操作器 actionPVGeometryBuild 执行直管建模、网格、
// STEP 导出，并把几何写入 FITKGeoCommandList、把网格写入 PVGeometry 组件（FITKUnstructuredMesh）。
bool fastCaeBuildStraight(double D, double t, double L, double h,
                          const QString &workDir,
                          const QString &stepPath,
                          const QString &modelInpPath,
                          FastCaeBuildInfo &info);

// 通过 3 号 actionPVGeometryBuild（kind=1）执行单弯头 OCC 建模 + gmsh 划 C3D10 网格，
// 并写入 FITKGeoCommandList / PVGeometry 组件。
bool fastCaeBuildBend(double D, double t, double L1, double angleDeg, double Rb, double L2,
                      double h, const QString &workDir, const QString &stepPath,
                      const QString &modelInpPath, const QString &gmshExe,
                      FastCaeBuildInfo &info);

// 通过 3 号 actionPVGeometryBuild（kind=2）执行直管+支管三通 OCC 建模 + gmsh 划 C3D4 网格，
// 并写入 FITKGeoCommandList / PVGeometry 组件。branchZ 为支管中心距主管入口端面距离（mm）。
bool fastCaeBuildTee(double D, double t, double L1, double L2, double branchZ,
                     double Db, double tb, double Lb, double h,
                     const QString &workDir, const QString &stepPath,
                     const QString &modelInpPath, const QString &gmshExe,
                     FastCaeBuildInfo &info);

} // namespace PV