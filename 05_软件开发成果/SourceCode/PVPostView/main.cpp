#include "PVContourWidget.h"
#include "PVCurveWidget.h"
#include "PVFrdReader.h"
#include "PVPostCalc.h"
#include "PVPostWindow.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QPixmap>
#include <QTextStream>
#include <QThread>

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
    return StressComponent::SigmaEq;
}

static int componentIndexFromKey(const QString &key)
{
    return static_cast<int>(componentFromKey(key));
}

static void printUsage()
{
    printLine(QStringLiteral(
        "PVPostViewDemo — 压力管道应力后处理（6 号）\n"
        "用法：\n"
        "  PVPostViewDemo.exe [<result.frd|result_<job>.csv>] [--pressure <pressure_<job>.csv>]\n"
        "                     [--component sigma_eq|sigma_theta|sigma_z|displacement]\n"
        "                     [--surface outer|inner|section] [--palette rainbow|bwr|gray]\n"
        "  无 --export-dir：打开图形界面；有 --export-dir：离屏导出 PNG/CSV 后退出。\n"
        "  --export-dir <dir>  导出云图 PNG、挠度曲线 CSV、线性化 CSV（有压力文件时含压降曲线）\n"
        "  --shot <png>        打开界面加载结果后抓取窗口截图并退出（文档留证用）"));
}

int main(int argc, char *argv[])
{
    // 说明：导出模式只创建 QWidget 并渲染到 QImage，不 show() 窗口；
    // 使用默认平台插件（Windows）以获取系统字体；若在无桌面环境可自行设置
    // QT_QPA_PLATFORM=offscreen（但需保证平台字体可用）。
    QApplication app(argc, argv);

    QString resultPath;
    QString pressurePath;
    QString exportDir;
    QString componentKey = QStringLiteral("sigma_eq");
    QString surfaceKey = QStringLiteral("outer");
    QString paletteKey = QStringLiteral("rainbow");
    QString shotPath;
    int shotTab = 0;

    const QStringList args = app.arguments();
    for (int i = 1; i < args.size(); ++i) {
        const QString a = args.at(i);
        auto next = [&]() -> QString { return (i + 1 < args.size()) ? args.at(++i) : QString(); };
        if (a == QLatin1String("--result") || a == QLatin1String("--frd"))
            resultPath = next();
        else if (a == QLatin1String("--csv"))
            resultPath = next();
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
        else if (a == QLatin1String("--surface"))
            surfaceKey = next();
        else if (a == QLatin1String("--palette"))
            paletteKey = next();
        else if (a == QLatin1String("--help") || a == QLatin1String("-h")) {
            printUsage();
            return 0;
        } else if (!a.startsWith(QLatin1String("--")) && resultPath.isEmpty()) {
            resultPath = a;
        }
    }

    if (!exportDir.isEmpty()) {
        // ---------- 离屏导出模式（用于生成报告素材/回归证据） ----------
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

        const StressComponent comp = componentFromKey(componentKey);
        ContourMap map;
        QString surfaceFileKey;
        QString title;
        QString xLabel;
        QString yLabel;
        if (surfaceKey == QLatin1String("section")) {
            map = buildSectionMap(rs.nodes, comp);
            surfaceFileKey = QStringLiteral("section");
            const QString kind = (comp == StressComponent::Displacement) ? QStringLiteral("位移云图")
                                                        : QStringLiteral("应力云图");
            title = QStringLiteral("轴向剖面%1 — %2").arg(kind, componentLabel(comp));
            xLabel = QStringLiteral("轴向 z (mm)");
            yLabel = QStringLiteral("径向 r (mm)");
        } else {
            const bool inner = (surfaceKey == QLatin1String("inner"));
            map = buildUnwrappedMap(rs.nodes, comp, inner);
            surfaceFileKey = inner ? QStringLiteral("inner") : QStringLiteral("outer");
            title = QStringLiteral("%1%2 — %3")
                        .arg(inner ? QStringLiteral("内壁") : QStringLiteral("外壁"),
                             (comp == StressComponent::Displacement) ? QStringLiteral("位移云图") : QStringLiteral("应力云图"),
                             componentLabel(comp));
            xLabel = QStringLiteral("轴向 z (mm)");
            yLabel = QStringLiteral("周向 θ (°)");
        }
        if (!map.valid()) {
            printLine(QStringLiteral("错误：云图数据无效（节点数不足）"));
            return 3;
        }

        ColorPalette palette = ColorPalette::Rainbow;
        if (paletteKey == QLatin1String("bwr"))
            palette = ColorPalette::BlueWhiteRed;
        else if (paletteKey == QLatin1String("gray"))
            palette = ColorPalette::Gray;

        PVContourWidget contour;
        contour.resize(1280, 720);
        contour.setPalette(palette);
        contour.setAutoScale(true);
        contour.setMap(map, title, xLabel, yLabel, componentUnit(comp));

        const QString job = rs.jobName.isEmpty() ? QStringLiteral("job") : rs.jobName;
        const QString pngPath = QDir(exportDir).filePath(
            QStringLiteral("%1_contour_%2_%3.png").arg(job, componentKey, surfaceFileKey));
        if (!contour.savePng(pngPath, 1280, 720)) {
            printLine(QStringLiteral("错误：PNG 导出失败：%1").arg(pngPath));
            return 3;
        }
        printLine(QStringLiteral("exported: %1").arg(pngPath));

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

    // ---------- 图形界面模式 ----------
    PVPostWindow window;
    window.resize(1320, 860);
    if (!resultPath.isEmpty())
        window.loadResultFile(resultPath);
    if (!pressurePath.isEmpty())
        window.loadPressureFile(pressurePath);
    auto surfaceIndexFromKey = [](const QString &k) {
        if (k == QLatin1String("inner"))
            return 1;
        if (k == QLatin1String("half") || k == QLatin1String("cutaway"))
            return 2;
        if (k == QLatin1String("section"))
            return 3;
        return 0;
    };
    window.setDisplay(componentIndexFromKey(componentKey),
                      surfaceIndexFromKey(surfaceKey),
                      paletteKey == QLatin1String("bwr") ? 1 : (paletteKey == QLatin1String("gray") ? 2 : 0));
    window.setCurrentTab(shotTab);
    window.show();
    if (!shotPath.isEmpty()) {
        // 截图模式：显示窗口、刷新事件循环后抓取窗口画面并退出（用于生成文档截图）
        for (int i = 0; i < 12; ++i) {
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