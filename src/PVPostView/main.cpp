#include "PVCurveWidget.h"
#include "PVFrdReader.h"
#include "PVMesh.h"
#include "PVPostCalc.h"
#include "PVPostWindow.h"
#include "PVVtkScene.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QPixmap>
#include <QSurfaceFormat>
#include <QTextStream>
#include <QThread>

#include <QVTKOpenGLNativeWidget.h>

#include <vtkRenderWindow.h>
#include <vtkSmartPointer.h>

#include <algorithm>

using namespace PV;

static void printLine(const QString &line)
{
    QTextStream out(stdout);
    out.setCodec("UTF-8");
    out << line << "\n";
    out.flush();
}

static StressComponent componentFromKey(const QString &key)
{
    if (key == QLatin1String("sigma_theta") || key == QLatin1String("theta"))
        return StressComponent::SigmaTheta;
    if (key == QLatin1String("sigma_z") || key == QLatin1String("z"))
        return StressComponent::SigmaZ;
    if (key == QLatin1String("displacement") || key == QLatin1String("disp"))
        return StressComponent::Displacement;
    if (key == QLatin1String("sigma_1") || key == QLatin1String("sigma1"))
        return StressComponent::Sigma1;
    if (key == QLatin1String("sigma_2") || key == QLatin1String("sigma2"))
        return StressComponent::Sigma2;
    if (key == QLatin1String("sigma_3") || key == QLatin1String("sigma3"))
        return StressComponent::Sigma3;
    if (key == QLatin1String("u_x") || key == QLatin1String("ux"))
        return StressComponent::Ux;
    if (key == QLatin1String("u_y") || key == QLatin1String("uy"))
        return StressComponent::Uy;
    if (key == QLatin1String("u_z") || key == QLatin1String("uz"))
        return StressComponent::Uz;
    if (key == QLatin1String("rf_x") || key == QLatin1String("rfx"))
        return StressComponent::RFx;
    if (key == QLatin1String("rf_y") || key == QLatin1String("rfy"))
        return StressComponent::RFy;
    if (key == QLatin1String("rf_z") || key == QLatin1String("rfz"))
        return StressComponent::RFz;
    return StressComponent::SigmaEq;
}

static int componentIndexFromKey(const QString &key)
{
    return static_cast<int>(componentFromKey(key));
}

static ColorPalette paletteFromKey(const QString &key)
{
    if (key == QLatin1String("bwr"))
        return ColorPalette::BlueWhiteRed;
    if (key == QLatin1String("gray"))
        return ColorPalette::Gray;
    return ColorPalette::Rainbow;
}

static QString findNearbyMesh(const QString &resultPath)
{
    if (resultPath.isEmpty())
        return QString();
    const QFileInfo info(resultPath);
    QString job = info.completeBaseName();
    if (job.startsWith(QLatin1String("result_")))
        job = job.mid(7);
    const QString dir = info.absolutePath();
    const QStringList candidates{
        QStringLiteral("%1_tet.msh").arg(job), QStringLiteral("%1.msh").arg(job),
        QStringLiteral("mesh_%1.msh").arg(job), QStringLiteral("%1_tet.inp").arg(job),
        QStringLiteral("%1.inp").arg(job), QStringLiteral("mesh_%1.inp").arg(job)};
    for (const QString &name : candidates) {
        const QString p = QDir(dir).filePath(name);
        if (QFileInfo::exists(p))
            return p;
    }
    return QString();
}

static void printUsage()
{
    printLine(QStringLiteral(
        "PVPostViewDemo — 压力管道应力后处理（6 号，FastCAE/VTK 9.4 三维表面云图）\n"
        "用法：\n"
        "  PVPostViewDemo.exe [<result.frd|result_<job>.csv>] [--mesh <mesh.msh|mesh.inp>]\n"
        "                     [--pressure <pressure_<job>.csv>]\n"
        "                     [--component sigma_eq|sigma_theta|sigma_z|displacement|sigma_1|sigma_2|sigma_3|u_x|u_y|u_z|rf_x|rf_y|rf_z]\n"
        "                     [--view iso|axial|radial] [--palette rainbow|bwr|gray]\n"
        "                     [--warp <倍数>] [--slice <x|y|z>:<百分比>] [--probe-node <节点号>]\n"
        "                     [--path \"x0,y0,z0,x1,y1,z1\"]\n"
        "  无 --export-dir：打开图形界面（VTK 渲染窗口）；有 --export-dir：离屏导出 PNG/CSV 后退出。\n"
        "  --export-dir <dir>  导出 VTK 三维表面云图 PNG、云图节点值 CSV、挠度 CSV、线性化 CSV\n"
        "                      （有 --path 时额外导出任意路径线性化 CSV；有压力文件时含压降曲线）\n"
        "  --warp <倍数>       变形放大显示倍数（仅显示，默认 100）\n"
        "  --slice <轴:百分比> 剖切，例如 z:50 或 x:30\n"
        "  --probe-node <id>   按节点号输出一次探针读数\n"
        "  --path <6 个数>     任意起止点路径线性化：x0,y0,z0,x1,y1,z1（mm）\n"
        "  --shot <png>        打开界面加载结果后抓取窗口截图并退出（文档留证用）"));
}

int main(int argc, char *argv[])
{
    // VTK 9.4 + Qt5：必须在 QApplication 之前设置默认 OpenGL 表面格式
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
    QApplication app(argc, argv);

    QString resultPath;
    QString meshPath;
    QString pressurePath;
    QString exportDir;
    QString componentKey = QStringLiteral("sigma_eq");
    QString viewKey = QStringLiteral("iso");
    QString paletteKey = QStringLiteral("rainbow");
    QString shotPath;
    int shotTab = 0;
    bool warpSet = false;
    double warpScale = 100.0;
    int sliceAxis = -1;
    double sliceFraction = 0.5;
    int probeNodeId = -1;
    QString pathSpec;

    const QStringList args = app.arguments();
    for (int i = 1; i < args.size(); ++i) {
        const QString a = args.at(i);
        auto next = [&]() -> QString { return (i + 1 < args.size()) ? args.at(++i) : QString(); };
        if (a == QLatin1String("--result") || a == QLatin1String("--frd"))
            resultPath = next();
        else if (a == QLatin1String("--csv"))
            resultPath = next();
        else if (a == QLatin1String("--mesh"))
            meshPath = next();
        else if (a == QLatin1String("--pressure"))
            pressurePath = next();
        else if (a == QLatin1String("--export-dir"))
            exportDir = next();
        else if (a == QLatin1String("--shot"))
            shotPath = next();
        else if (a == QLatin1String("--shot-tab"))
            shotTab = next().toInt();
        else if (a == QLatin1String("--component"))
            componentKey = next();
        else if (a == QLatin1String("--view") || a == QLatin1String("--surface"))
            viewKey = next();
        else if (a == QLatin1String("--palette"))
            paletteKey = next();
        else if (a == QLatin1String("--warp")) {
            bool okW = false;
            const double v = next().toDouble(&okW);
            if (okW && v > 0.0) {
                warpSet = true;
                warpScale = v;
            }
        } else if (a == QLatin1String("--slice")) {
            const QStringList parts = next().toLower().split(QLatin1Char(':'));
            if (parts.size() == 2) {
                const QString ax = parts.at(0).trimmed();
                sliceAxis = ax == QLatin1String("x") ? 0 : (ax == QLatin1String("y") ? 1 : 2);
                bool okF = false;
                double f = parts.at(1).toDouble(&okF);
                if (okF) {
                    if (f > 1.0)
                        f /= 100.0;
                    sliceFraction = std::max(0.0, std::min(1.0, f));
                }
            }
        } else if (a == QLatin1String("--probe-node")) {
            bool okP = false;
            const int v = next().toInt(&okP);
            if (okP && v > 0)
                probeNodeId = v;
        } else if (a == QLatin1String("--path")) {
            pathSpec = next();
        } else if (a == QLatin1String("--help") || a == QLatin1String("-h")) {
            printUsage();
            return 0;
        } else if (!a.startsWith(QLatin1String("--")) && resultPath.isEmpty()) {
            resultPath = a;
        }
    }

    // 视角参数：兼容旧 --surface outer/inner/section 写法，统一映射到 0 等轴测 / 1 轴向 / 2 径向
    int viewIndex = 0;
    if (viewKey == QLatin1String("axial") || viewKey == QLatin1String("inner") || viewKey == QLatin1String("top"))
        viewIndex = 1;
    else if (viewKey == QLatin1String("radial") || viewKey == QLatin1String("section") || viewKey == QLatin1String("side"))
        viewIndex = 2;

    if (!exportDir.isEmpty()) {
        // ---------- 离屏导出模式（VTK 离屏 RenderWindow -> PNG，用于报告素材/回归证据） ----------
        if (resultPath.isEmpty()) {
            printLine(QStringLiteral("错误：导出模式需要指定结果文件（.frd 或 result_<job>.csv）"));
            printUsage();
            return 2;
        }
        PostResultSet rs;
        const PostStatus st = readResultFile(resultPath, rs);
        if (!st.ok()) {
            printLine(st.message);
            return 2;
        }

        if (!QDir().mkpath(exportDir)) {
            printLine(QStringLiteral("错误：无法创建导出目录：%1").arg(exportDir));
            return 2;
        }

        // 网格：显式 --mesh 优先；否则在结果文件同目录自动查找 <job>_tet.msh / <job>.msh / <job>.inp
        PostMeshData mesh;
        QString usedMesh = QStringLiteral("(自动直管四面体网格)");
        if (meshPath.isEmpty())
            meshPath = findNearbyMesh(resultPath);
        if (!meshPath.isEmpty()) {
            const PostStatus mst = readMeshFile(meshPath, mesh);
            if (!mst.ok()) {
                printLine(mst.message);
                return 2;
            }
            usedMesh = QFileInfo(meshPath).fileName();
        }

        const StressComponent comp = componentFromKey(componentKey);
        const ColorPalette palette = paletteFromKey(paletteKey);

        PVVtkScene scene;
        if (warpSet)
            scene.setWarp(true, warpScale);
        if (sliceAxis >= 0)
            scene.setSlicePlane(true, sliceAxis, sliceFraction);
        QString err;
        const bool built = scene.build(rs, mesh, comp, palette, true, 0.0, 1.0, false, true, &err);
        if (!built) {
            printLine(QStringLiteral("错误：VTK 三维云图构建失败：%1").arg(err));
            return 3;
        }
        printLine(QStringLiteral("vtk-scene: mesh=%1, surface_points=%2, surface_cells=%3, "
                                 "scalar_range=[%4, %5] %6")
                      .arg(usedMesh)
                      .arg(scene.surfacePoints())
                      .arg(scene.surfaceCells())
                      .arg(scene.scalarMin(), 0, 'g', 6)
                      .arg(scene.scalarMax(), 0, 'g', 6)
                      .arg(componentUnit(comp)));
        if (probeNodeId > 0) {
            ProbeResult pr;
            if (scene.probeByNodeId(probeNodeId, pr)) {
                printLine(QStringLiteral("probe: node=%1, component=%2, value=%3 %4, xyz=(%5, %6, %7) mm")
                              .arg(pr.nodeId)
                              .arg(PV::componentKey(pr.component))
                              .arg(pr.value, 0, 'f', 8)
                              .arg(componentUnit(pr.component))
                              .arg(pr.x, 0, 'f', 3)
                              .arg(pr.y, 0, 'f', 3)
                              .arg(pr.z, 0, 'f', 3));
            } else {
                printLine(QStringLiteral("错误：探针节点 %1 不存在").arg(probeNodeId));
                return 5;
            }
        }
        if (warpSet || sliceAxis >= 0) {
            double b[6] = {0, 0, 0, 0, 0, 0};
            if (scene.bounds(b)) {
                printLine(QStringLiteral("display-bounds: warp=%1 slice=%2 bounds=[%3,%4,%5 ~ %6,%7,%8] mm")
                              .arg(warpSet ? QStringLiteral("x%1").arg(warpScale, 0, 'f', 1)
                                           : QStringLiteral("off"))
                              .arg(sliceAxis >= 0
                                       ? QStringLiteral("%1@%2%")
                                             .arg(sliceAxis == 0 ? QStringLiteral("X")
                                                                 : (sliceAxis == 1 ? QStringLiteral("Y")
                                                                                   : QStringLiteral("Z")))
                                             .arg(sliceFraction * 100.0, 0, 'f', 0)
                                       : QStringLiteral("off"))
                              .arg(b[0], 0, 'f', 2).arg(b[1], 0, 'f', 2).arg(b[2], 0, 'f', 2)
                              .arg(b[3], 0, 'f', 2).arg(b[4], 0, 'f', 2).arg(b[5], 0, 'f', 2));
            }
        }

        vtkSmartPointer<vtkRenderWindow> renderWindow = vtkSmartPointer<vtkRenderWindow>::New();
        renderWindow->SetOffScreenRendering(1);
        renderWindow->SetSize(1280, 720);
        renderWindow->AddRenderer(scene.renderer());

        const QString job = rs.jobName.isEmpty() ? QStringLiteral("job") : rs.jobName;
        const QString pngPath = QDir(exportDir).filePath(
            QStringLiteral("%1_contour3d_%2.png").arg(job, componentKey));
        if (!PVVtkScene::saveRenderWindowPng(renderWindow, pngPath)) {
            printLine(QStringLiteral("错误：VTK 离屏 PNG 导出失败：%1").arg(pngPath));
            return 3;
        }
        printLine(QStringLiteral("exported: %1").arg(pngPath));

        // 云图节点值 CSV（V2-P1-04）
        const QString contourCsvPath = QDir(exportDir).filePath(
            QStringLiteral("%1_contour_%2.csv").arg(job, componentKey));
        if (writeContourCsv(contourCsvPath, rs.nodes, comp).ok())
            printLine(QStringLiteral("exported: %1").arg(contourCsvPath));
        else
            printLine(QStringLiteral("错误：云图节点值 CSV 导出失败"));

        // 任意起止点路径线性化（可选）
        if (!pathSpec.isEmpty()) {
            const QStringList nums = pathSpec.split(QLatin1Char(','), Qt::SkipEmptyParts);
            bool okPath = nums.size() == 6;
            double c[6] = {0, 0, 0, 0, 0, 0};
            if (okPath) {
                for (int i = 0; i < 6; ++i) {
                    bool okOne = false;
                    c[i] = nums.at(i).trimmed().toDouble(&okOne);
                    okPath = okPath && okOne;
                }
            }
            if (!okPath) {
                printLine(QStringLiteral("错误：--path 需要 6 个逗号分隔坐标 x0,y0,z0,x1,y1,z1"));
                return 5;
            }
            const PathLinearizationResult pr =
                linearizeAlongPath(rs.nodes, comp, c[0], c[1], c[2], c[3], c[4], c[5], 21);
            if (!pr.valid) {
                printLine(QStringLiteral("错误：任意路径线性化失败：%1").arg(pr.error));
                return 5;
            }
            const QString pathCsvPath = QDir(exportDir).filePath(
                QStringLiteral("%1_path_%2.csv").arg(job, componentKey));
            if (!writePathLinearizationCsv(pathCsvPath, pr).ok()) {
                printLine(QStringLiteral("错误：任意路径线性化 CSV 导出失败"));
                return 5;
            }
            printLine(QStringLiteral("exported: %1").arg(pathCsvPath));
            printLine(QStringLiteral("path: L=%1 mm, sigma_m=%2 %8, sigma_b=%3 %8, sigma_peak=%4 %8, "
                                     "fit=[%5, %6] %8, samples=%7")
                          .arg(pr.length, 0, 'f', 3)
                          .arg(pr.sigmaMembrane, 0, 'f', 4)
                          .arg(pr.sigmaBending, 0, 'f', 4)
                          .arg(pr.sigmaPeak, 0, 'f', 4)
                          .arg(pr.sigmaStartFit, 0, 'f', 4)
                          .arg(pr.sigmaEndFit, 0, 'f', 4)
                          .arg(pr.sampleCount)
                          .arg(componentUnit(comp)));
        }

        // 挠度沿管轴 CSV
        const QVector<QPointF> defl = deflectionAlongAxis(rs.nodes);
        const QString deflPath = QDir(exportDir).filePath(QStringLiteral("%1_deflection.csv").arg(job));
        if (writeCurveCsv(deflPath, QStringLiteral("z_mm"), QStringLiteral("deflection_mm"), defl).ok())
            printLine(QStringLiteral("exported: %1").arg(deflPath));
        else
            printLine(QStringLiteral("错误：挠度曲线导出失败"));

        // 中截面线性化 CSV
        const QVector<double> zValues = sectionZValues(rs.nodes);
        if (!zValues.isEmpty()) {
            const double zMid = zValues.at((zValues.size() - 1) / 2);
            const QVector<QPointF> thickCurve = thicknessStressCurve(rs.nodes, comp, zMid);
            const LinearizationResult lr = linearizeSection(rs.nodes, comp, zMid);
            const QString linPath =
                QDir(exportDir).filePath(QStringLiteral("%1_linearization_%2.csv").arg(job, componentKey));
            if (lr.valid && writeLinearizationCsv(linPath, thickCurve, lr).ok()) {
                printLine(QStringLiteral("exported: %1").arg(linPath));
                printLine(QStringLiteral("linearization z=%1 mm: t=%2 mm, sigma_m=%3 MPa, sigma_b=%4 MPa, "
                                         "inner=%5 MPa, outer=%6 MPa")
                              .arg(zMid, 0, 'f', 1)
                              .arg(lr.thickness, 0, 'f', 2)
                              .arg(lr.sigmaM, 0, 'f', 3)
                              .arg(lr.sigmaB, 0, 'f', 3)
                              .arg(lr.innerValue, 0, 'f', 3)
                              .arg(lr.outerValue, 0, 'f', 3));
            } else {
                printLine(QStringLiteral("错误：线性化失败：%1").arg(lr.error));
            }
        }

        // 压降曲线 CSV（可选）
        if (!pressurePath.isEmpty()) {
            QVector<PressureRow> rows;
            const PostStatus pst = readPressureCsv(pressurePath, rows);
            if (!pst.ok()) {
                printLine(pst.message);
                return 4;
            }
            const PressureCurve pc = pressureCurves(rows);
            const QString pressPath =
                QDir(exportDir).filePath(QStringLiteral("%1_pressure_drop.csv").arg(job));
            if (writeCurveCsv(pressPath, QStringLiteral("x_m"), QStringLiteral("dp_MPa"), pc.dpPoints).ok())
                printLine(QStringLiteral("exported: %1").arg(pressPath));
        }

        printLine(QStringLiteral("summary: nodes=%1, sigma_eq_max=%2 MPa, sigma_theta_max=%3 MPa, "
                                 "sigma_z_max=%4 MPa, |u|_max=%5 mm")
                      .arg(rs.nodes.size())
                      .arg(rs.maxSigmaEq, 0, 'f', 3)
                      .arg(rs.maxSigmaTheta, 0, 'f', 3)
                      .arg(rs.maxSigmaZ, 0, 'f', 3)
                      .arg(rs.maxDisplacement, 0, 'f', 4));
        return 0;
    }

    // ---------- 图形界面模式（VTK 渲染窗口） ----------
    PVPostWindow window;
    window.resize(1400, 900);
    if (!resultPath.isEmpty())
        window.loadResultFile(resultPath);
    if (!meshPath.isEmpty())
        window.loadMeshFile(meshPath);
    if (!pressurePath.isEmpty())
        window.loadPressureFile(pressurePath);
    window.setDisplay(componentIndexFromKey(componentKey), viewIndex,
                      paletteKey == QLatin1String("bwr") ? 1 : (paletteKey == QLatin1String("gray") ? 2 : 0));
    if (warpSet)
        window.setWarp(true, warpScale);
    if (sliceAxis >= 0)
        window.setSlice(true, sliceAxis, sliceFraction);
    if (probeNodeId > 0) {
        ProbeResult pr;
        if (window.probeNode(probeNodeId, pr)) {
            printLine(QStringLiteral("probe: node=%1, component=%2, value=%3 %4, xyz=(%5, %6, %7) mm")
                          .arg(pr.nodeId)
                          .arg(PV::componentKey(pr.component))
                          .arg(pr.value, 0, 'f', 8)
                          .arg(componentUnit(pr.component))
                          .arg(pr.x, 0, 'f', 3)
                          .arg(pr.y, 0, 'f', 3)
                          .arg(pr.z, 0, 'f', 3));
        }
    }
    window.setCurrentTab(shotTab);
    window.show();
    if (!shotPath.isEmpty()) {
        for (int i = 0; i < 20; ++i) {
            app.processEvents();
            QThread::msleep(60);
        }
        const bool ok = window.grab().save(shotPath);
        printLine(ok ? QStringLiteral("shot: %1").arg(shotPath)
                     : QStringLiteral("错误：截图保存失败 %1").arg(shotPath));
        return ok ? 0 : 5;
    }
    return app.exec();
}