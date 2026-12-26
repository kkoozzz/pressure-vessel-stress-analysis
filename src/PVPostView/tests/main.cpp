// PVPostView 单元测试（功能 + 数值 + 异常 + 回归）
// 运行：PVPostViewTests.exe [dataDir]

#include "PVFrdReader.h"
#include "PVMesh.h"
#include "PVPostCalc.h"
#include "PVPostTypes.h"
#include "PVVtkScene.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace PV;

static int g_pass = 0;
static int g_fail = 0;

static void printLine(const QString &line)
{
    QTextStream out(stdout);
    out.setCodec("UTF-8");
    out << line << "\n";
    out.flush();
}

static void check(bool condition, const QString &name)
{
    if (condition) {
        ++g_pass;
        printLine(QStringLiteral("PASS  ") + name);
    } else {
        ++g_fail;
        printLine(QStringLiteral("FAIL  ") + name);
    }
}

static bool approx(double a, double b, double tol)
{
    return std::fabs(a - b) <= tol;
}

static QByteArray readAll(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QByteArray();
    const QByteArray data = f.readAll();
    f.close();
    return data;
}

static QString tempDir()
{
    const QString dir = QDir::tempPath() + QStringLiteral("/pvpostview_tests");
    QDir().mkpath(dir);
    return dir;
}

static QString writeTemp(const QString &name, const QByteArray &data)
{
    const QString path = tempDir() + QLatin1Char('/') + name;
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(data);
    f.close();
    return path;
}

static QVector<double> makeValues(int n, double base, double slope, double step)
{
    QVector<double> v;
    v.reserve(n);
    for (int i = 0; i < n; ++i)
        v.append(base + slope * (i * step));
    return v;
}

int main(int argc, char *argv[])
{
    QString dataDir;
#ifdef PVPOST_TEST_DATA_DIR
    dataDir = QStringLiteral(PVPOST_TEST_DATA_DIR);
#endif
    if (argc > 1)
        dataDir = QString::fromLocal8Bit(argv[1]);
    dataDir = QDir(dataDir).absolutePath();

    const QString frdPath = dataDir + QStringLiteral("/dn500.frd");
    const QString csvPath = dataDir + QStringLiteral("/result_dn500.csv");
    printLine(QStringLiteral("PVPostView tests — data dir: %1").arg(dataDir));

    // ======================= A. 真实 CalculiX FRD =======================
    PostResultSet frd;
    PostStatus st = readFrdFile(frdPath, frd);
    check(st.ok(), QStringLiteral("A01 frd: 打开真实 dn500.frd 成功"));
    check(frd.nodes.size() == 2112, QStringLiteral("A02 frd: 节点数 = 2112"));
    check(frd.nodes.size() == 2112 && frd.nodes.first().nodeId == 1
              && frd.nodes.last().nodeId == 2112,
          QStringLiteral("A03 frd: 节点号 1..2112 升序"));
    check(frd.nodes.size() == 2112 && approx(frd.nodes.at(0).sigmaTheta, 99.9393, 1e-3),
          QStringLiteral("A04 frd: 节点1 环向应力 σθ = 99.9393 MPa"));
    check(frd.nodes.size() == 2112 && approx(frd.nodes.at(0).sigmaZ, 48.2724, 1e-3),
          QStringLiteral("A05 frd: 节点1 轴向应力 σz = 48.2724 MPa"));
    check(frd.nodes.size() == 2112 && approx(frd.nodes.at(0).sigmaEq, 88.89004, 1e-3),
          QStringLiteral("A06 frd: 节点1 等效应力 σeq = 88.8900 MPa"));
    check(frd.nodes.size() == 2112 && approx(frd.nodes.at(0).displacement(), 0.100244, 1e-5),
          QStringLiteral("A07 frd: 节点1 合位移 |u| = 0.100244 mm"));
    check(frd.nodes.size() == 2112 && approx(frd.nodes.at(1).sigmaTheta, 99.939304, 1e-3),
          QStringLiteral("A08 frd: 节点2 环向应力（柱坐标公式） = 99.9393 MPa"));
    check(frd.nodes.size() == 2112 && approx(frd.nodes.last().sigmaTheta, 94.9506, 1e-3),
          QStringLiteral("A09 frd: 节点2112 环向应力 σθ = 94.9506 MPa"));

    const ComponentStats statsEq = computeStats(frd.nodes, StressComponent::SigmaEq);
    check(statsEq.valid && approx(statsEq.maxValue, 88.892, 0.01),
          QStringLiteral("A10 统计: σeq 最大 = 88.892 MPa"));
    check(statsEq.valid && approx(statsEq.minValue, 83.132, 0.01),
          QStringLiteral("A11 统计: σeq 最小 = 83.132 MPa"));
    check(approx(frd.maxSigmaTheta, 99.941, 0.01),
          QStringLiteral("A12 汇总: max σθ = 99.941 MPa"));
    check(approx(frd.maxSigmaZ, 48.273, 0.01),
          QStringLiteral("A13 汇总: max σz = 48.273 MPa"));
    check(approx(frd.maxDisplacement, 0.29071, 1e-4),
          QStringLiteral("A14 汇总: max |u| = 0.29071 mm"));
    check(approx(frd.maxSigmaEq, statsEq.maxValue, 1e-9),
          QStringLiteral("A15 汇总: maxSigmaEq 与统计一致"));

    // ======================= B. result_<job>.csv =======================
    PostResultSet csv;
    st = readResultCsvFile(csvPath, csv);
    check(st.ok() && csv.nodes.size() == 2112,
          QStringLiteral("B01 csv: 读取 result_dn500.csv 成功（2112 节点）"));
    check(csv.jobName == QLatin1String("dn500"),
          QStringLiteral("B02 csv: 任务名由 result_dn500 推断为 dn500"));
    check(csv.nodes.size() == 2112 && frd.nodes.size() == 2112
              && approx(csv.nodes.at(0).sigmaTheta, frd.nodes.at(0).sigmaTheta, 1e-3)
              && approx(csv.nodes.at(0).sigmaEq, frd.nodes.at(0).sigmaEq, 1e-3),
          QStringLiteral("B03 csv: 节点1 应力与 frd 一致"));
    check(csv.nodes.size() == 2112 && approx(csv.nodes.last().sigmaTheta, 94.9506, 1e-3),
          QStringLiteral("B04 csv: 节点2112 σθ = 94.9506 MPa"));
    check(approx(csv.maxDisplacement, 0.29071, 1e-4),
          QStringLiteral("B05 csv: max |u| = 0.29071 mm"));

    {
        QByteArray base = readAll(csvPath);
        if (base.startsWith("\xEF\xBB\xBF"))
            base.remove(0, 3);
        const QString bomPath = writeTemp(QStringLiteral("result_bom.csv"),
                                          QByteArray("\xEF\xBB\xBF") + base);
        PostResultSet csvBom;
        st = readResultCsvFile(bomPath, csvBom);
        check(st.ok() && csvBom.nodes.size() == 2112,
              QStringLiteral("B06 csv: UTF-8 BOM 文件读取成功"));
    }

    {
        PostResultSet a, b;
        check(readResultFile(frdPath, a).ok() && readResultFile(csvPath, b).ok(),
              QStringLiteral("B07 分派: readResultFile 按后缀自动选择 frd/csv"));
    }

    // ======================= C. 异常测试（PV-E007） =======================
    {
        PostResultSet tmp;
        const PostStatus s = readResultFile(dataDir + QStringLiteral("/not_exists.frd"), tmp);
        check(!s.ok() && s.error == PostError::ResultCorrupt
                  && postErrorCode(s.error) == QLatin1String("PV-E007")
                  && s.message.contains(QStringLiteral("无法显示云图")),
              QStringLiteral("C01 异常: 结果文件不存在 → PV-E007 + 固定提示文案"));
    }
    {
        const QString p = writeTemp(QStringLiteral("empty.frd"), QByteArray());
        PostResultSet tmp;
        const PostStatus s = readFrdFile(p, tmp);
        check(!s.ok() && s.error == PostError::ResultCorrupt,
              QStringLiteral("C02 异常: 空 FRD 文件 → PV-E007"));
    }
    {
        const QByteArray frdBytes = readAll(frdPath);
        const QString p = writeTemp(QStringLiteral("truncated.frd"), frdBytes.left(frdBytes.size() * 6 / 10));
        PostResultSet tmp;
        const PostStatus s = readFrdFile(p, tmp);
        check(!s.ok() && s.error == PostError::ResultCorrupt,
              QStringLiteral("C03 异常: 截断 60% 的 FRD → PV-E007"));
    }
    {
        const QString p = writeTemp(QStringLiteral("garbage.frd"),
                                    QByteArray("this is not a frd file\n9999\n"));
        PostResultSet tmp;
        const PostStatus s = readFrdFile(p, tmp);
        check(!s.ok() && s.error == PostError::ResultCorrupt,
              QStringLiteral("C04 异常: 非法内容 FRD → PV-E007"));
    }
    {
        const QByteArray noStress(
            "    2C                          2                                     1\n"
            " -1         1 1.00000E+00 0.00000E+00 0.00000E+00\n"
            " -1         2 2.00000E+00 0.00000E+00 0.00000E+00\n"
            " -3\n"
            "  100CL  101 1.000000000           2                     0    1           1\n"
            " -4  DISP        4    1\n"
            " -5  D1          1    2    1    0\n"
            " -5  D2          1    2    2    0\n"
            " -5  D3          1    2    3    0\n"
            " -1         1 1.00000E-03 0.00000E+00 0.00000E+00\n"
            " -1         2 2.00000E-03 0.00000E+00 0.00000E+00\n"
            " -3\n"
            " 9999\n");
        const QString p = writeTemp(QStringLiteral("no_stress.frd"), noStress);
        PostResultSet tmp;
        const PostStatus s = readFrdFile(p, tmp);
        check(!s.ok() && s.error == PostError::ResultCorrupt,
              QStringLiteral("C05 异常: FRD 缺少 STRESS 数据集 → PV-E007"));
    }
    {
        const QString p = writeTemp(
            QStringLiteral("missing_col.csv"),
            QByteArray("node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_z_MPa\n"
                       "1,1,0,0,0,0,0,1,1\n"));
        PostResultSet tmp;
        const PostStatus s = readResultCsvFile(p, tmp);
        check(!s.ok() && s.error == PostError::ResultCorrupt,
              QStringLiteral("C06 异常: CSV 缺少 sigma_eq_MPa 列 → PV-E007"));
    }
    {
        const QString p = writeTemp(
            QStringLiteral("bad_number.csv"),
            QByteArray("node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_z_MPa,sigma_eq_MPa\n"
                       "1,abc,0,0,0,0,0,1,1,1\n"));
        PostResultSet tmp;
        const PostStatus s = readResultCsvFile(p, tmp);
        check(!s.ok() && s.error == PostError::ResultCorrupt,
              QStringLiteral("C07 异常: CSV 含非数值 → PV-E007"));
    }
    {
        const QString p = writeTemp(
            QStringLiteral("header_only.csv"),
            QByteArray("node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_z_MPa,sigma_eq_MPa\n"));
        PostResultSet tmp;
        const PostStatus s = readResultCsvFile(p, tmp);
        check(!s.ok() && s.error == PostError::ResultCorrupt,
              QStringLiteral("C08 异常: CSV 只有表头无数据 → PV-E007"));
    }
    {
        PostResultSet tmp;
        const PostStatus s = readResultFile(QString(), tmp);
        check(!s.ok() && s.error == PostError::ResultCorrupt,
              QStringLiteral("C09 异常: 空路径 → PV-E007"));
    }
    {
        PostResultSet tmp;
        const PostStatus s = readResultCsvFile(dataDir + QStringLiteral("/none.csv"), tmp);
        check(!s.ok() && s.error == PostError::ResultCorrupt,
              QStringLiteral("C10 异常: CSV 文件不存在 → PV-E007"));
    }
    {
        // 非 .frd 后缀交给 readFrdFile 也应拒绝
        const QString p = writeTemp(QStringLiteral("result.txt"), QByteArray("hello"));
        PostResultSet tmp;
        const PostStatus s = readFrdFile(p, tmp);
        check(!s.ok() && s.error == PostError::ResultCorrupt,
              QStringLiteral("C11 异常: 非 FRD 文件 → PV-E007"));
    }

    // ======================= D. 路径线性化（FR-08） =======================
    {
        const QVector<double> s = {0.0, 2.5, 5.0, 7.5, 10.0};
        const LinearizationResult lr = linearize(s, QVector<double>(5, 50.0));
        check(lr.valid && approx(lr.sigmaM, 50.0, 1e-9) && approx(lr.sigmaB, 0.0, 1e-9),
              QStringLiteral("D01 线性化: 均匀应力 50 → σm=50, σb=0"));
    }
    {
        const QVector<double> s = {0.0, 2.5, 5.0, 7.5, 10.0};
        const LinearizationResult lr = linearize(s, makeValues(5, 100.0, 2.0, 2.5));
        check(lr.valid && approx(lr.sigmaM, 110.0, 1e-6) && approx(lr.sigmaB, 10.0, 1e-6),
              QStringLiteral("D02 线性化: σ=100+2s（t=10）→ σm=110, σb=10"));
        check(approx(lr.innerValue, 100.0, 1e-6) && approx(lr.outerValue, 120.0, 1e-6),
              QStringLiteral("D03 线性化: 内壁=100, 外壁=120"));
    }
    {
        const QVector<double> s = {0.0, 2.5, 5.0, 7.5, 10.0};
        const QVector<double> sigma = {0.0, 2.5, 5.0, 7.5, 10.0};
        const LinearizationResult lr = linearize(s, sigma);
        check(lr.valid && approx(lr.sigmaM, 5.0, 1e-6) && approx(lr.sigmaB, 5.0, 1e-6),
              QStringLiteral("D04 线性化: 纯弯曲 σ=s → σm=5, σb=5"));
    }
    {
        const LinearizationResult lr = linearize(QVector<double>{0.0, 0.0}, QVector<double>{1.0, 2.0});
        check(!lr.valid, QStringLiteral("D05 线性化: 零壁厚被拒绝"));
    }
    {
        const LinearizationResult lr = linearize(QVector<double>{0.0}, QVector<double>{1.0});
        check(!lr.valid, QStringLiteral("D06 线性化: 只有 1 个点被拒绝"));
    }

    {
        const QVector<double> zs = sectionZValues(frd.nodes);
        check(zs.size() == 11 && approx(zs.first(), 0.0, 1e-6) && approx(zs.last(), 3000.0, 1e-6),
              QStringLiteral("D07 截面: 11 个 z 截面（0 ~ 3000 mm）"));
    }
    {
        const QVector<QPointF> thick = thicknessStressCurve(frd.nodes, StressComponent::SigmaTheta, 1500.0);
        check(thick.size() == 4, QStringLiteral("D08 截面: 中截面壁厚曲线 4 个半径层"));
        check(thick.size() == 4 && approx(thick.first().x(), 0.0, 1e-3)
                  && approx(thick.last().x(), 10.0, 0.05),
              QStringLiteral("D09 截面: 壁厚路径 s = 0 ~ 10 mm"));
        check(thick.size() == 4 && approx(thick.first().y(), 99.939, 0.05)
                  && approx(thick.last().y(), 94.954, 0.05),
              QStringLiteral("D10 截面: 内壁 σθ=99.94, 外壁 σθ=94.95"));
    }
    {
        const LinearizationResult lr = linearizeSection(frd.nodes, StressComponent::SigmaTheta, 1500.0);
        check(lr.valid && approx(lr.thickness, 10.0, 0.05),
              QStringLiteral("D11 截面: 中截面线性化成功, t≈10 mm"));
        check(lr.valid && lr.sigmaM > 96.0 && lr.sigmaM < 99.0,
              QStringLiteral("D12 截面: 环向薄膜应力 σm≈97.4 MPa（96~99）"));
        check(lr.valid && lr.sigmaB < -1.0 && lr.sigmaB > -4.0,
              QStringLiteral("D13 截面: 环向弯曲应力 σb≈−2.5 MPa（−4~−1）"));
        const QVector<QPointF> thick = thicknessStressCurve(frd.nodes, StressComponent::SigmaTheta, 1500.0);
        check(lr.valid && thick.size() == 4 && approx(lr.sigmaM - lr.sigmaB, thick.first().y(), 0.2)
                  && approx(lr.sigmaM + lr.sigmaB, thick.last().y(), 0.2),
              QStringLiteral("D14 截面: σm±σb 与内外壁均值一致（≤0.2 MPa）"));
    }
    {
        const LinearizationResult lr = linearizeSection(frd.nodes, StressComponent::SigmaEq, 1500.0);
        check(lr.valid && lr.sigmaM > 80.0 && lr.sigmaM < 90.0,
              QStringLiteral("D15 截面: 等效应力中截面线性化有效"));
    }

    // ======================= E. 曲线（FR-09） =======================
    {
        const QVector<QPointF> defl = deflectionAlongAxis(frd.nodes);
        check(defl.size() == 11, QStringLiteral("E01 挠度: 11 个 z 截面曲线点"));
        check(defl.size() == 11 && approx(defl.first().x(), 0.0, 1e-6)
                  && approx(defl.last().x(), 3000.0, 1e-6),
              QStringLiteral("E02 挠度: 横轴 z = 0 ~ 3000 mm"));
        check(defl.size() == 11 && approx(defl.last().y(), 0.29071, 1e-4),
              QStringLiteral("E03 挠度: 末端最大 |u| = 0.29071 mm"));
        check(defl.size() >= 2 && defl.last().y() > defl.first().y(),
              QStringLiteral("E04 挠度: 沿管轴递增趋势"));
    }
    {
        QVector<PressureRow> rows;
        const QString p = writeTemp(
            QStringLiteral("pressure_dn500.csv"),
            QByteArray("\xEF\xBB\xBF"
                       "seg,x_m,z_m,v_mps,Re,lambda,dpf_Pa,dpm_Pa,p_abs_MPa,p_g_MPa,dp_MPa\n"
                       "1,0.0,0.0,0.297,144660,0.01622,0.0,0.0,4.095800,3.994475,3.994475\n"
                       "1,25.0,0.0,0.297,144660,0.01622,36.6,46.2,4.095717,3.994392,3.994392\n"
                       "1,50.0,0.0,0.297,144660,0.01622,73.2,92.5,4.095634,3.994309,3.994309\n"));
        const PostStatus s = readPressureCsv(p, rows);
        check(s.ok() && rows.size() == 3, QStringLiteral("E05 压力: 读取 pressure_<job>.csv 成功（3 段）"));
        check(rows.size() == 3 && approx(rows.at(2).dp_MPa, 3.994309, 1e-6)
                  && approx(rows.at(2).x_m, 50.0, 1e-9),
              QStringLiteral("E06 压力: 分段值 x=50 m, dp=3.994309 MPa"));
        const PressureCurve curve = pressureCurves(rows);
        check(curve.valid() && curve.dpPoints.size() == 3
                  && approx(curve.dpPoints.at(2).y(), 3.994309, 1e-6),
              QStringLiteral("E07 压力: 压降沿程曲线 3 点，数值一致"));
        check(curve.valid() && approx(curve.minDp, 3.994309, 1e-6)
                  && approx(curve.maxDp, 3.994475, 1e-6),
              QStringLiteral("E08 压力: dp 范围 3.994309 ~ 3.994475 MPa"));
    }
    {
        QVector<PressureRow> rows;
        const PostStatus s = readPressureCsv(dataDir + QStringLiteral("/no_pressure.csv"), rows);
        check(!s.ok() && s.error == PostError::ResultCorrupt,
              QStringLiteral("E09 压力: 压力结果文件不存在 → PV-E007"));
    }
    {
        QVector<PressureRow> rows;
        const QString p = writeTemp(QStringLiteral("bad_pressure.csv"),
                                    QByteArray("seg,x_m\n1,0\n"));
        const PostStatus s = readPressureCsv(p, rows);
        check(!s.ok() && s.error == PostError::ResultCorrupt,
              QStringLiteral("E10 压力: 压力 CSV 缺列 → PV-E007"));
    }

    // ======================= F. 云图网格与色标（FR-07） =======================
    {
        const ContourMap map = buildUnwrappedMap(frd.nodes, StressComponent::SigmaTheta, false, 96, 80);
        check(map.valid() && map.width == 80 && map.height == 96,
              QStringLiteral("F01 云图: 外壁展开网格 80(z)×96(θ) 有效"));
        check(map.valid() && approx(map.xMin, 0.0, 1e-6) && approx(map.xMax, 3000.0, 1e-6)
                  && approx(map.yMin, 0.0, 1e-9) && approx(map.yMax, 360.0, 1e-9),
              QStringLiteral("F02 云图: 展开图范围 z=0~3000 mm, θ=0~360°"));
        check(map.valid() && map.minValue >= 94.0 && map.maxValue <= 101.0,
              QStringLiteral("F03 云图: 外壁 σθ 色标范围落在 [94,101] MPa"));
    }
    {
        const ContourMap map = buildUnwrappedMap(frd.nodes, StressComponent::SigmaTheta, true, 96, 80);
        check(map.valid() && map.minValue >= 94.0 && map.maxValue <= 101.0,
              QStringLiteral("F04 云图: 内壁展开 σθ 网格有效"));
    }
    {
        const ContourMap map = buildSectionMap(frd.nodes, StressComponent::SigmaTheta, 48, 120);
        check(map.valid() && map.width == 120 && map.height == 48,
              QStringLiteral("F05 云图: 轴向剖面网格 120×48 有效"));
        check(map.valid() && approx(map.yMin, 244.0, 0.05) && approx(map.yMax, 254.0, 0.05),
              QStringLiteral("F06 云图: 剖面径向范围 r=244~254 mm"));
        check(map.valid() && map.minValue >= 94.0 && map.maxValue <= 101.0,
              QStringLiteral("F07 云图: 剖面 σθ 色标范围合理"));
    }
    {
        const ContourMap map = buildUnwrappedMap(frd.nodes, StressComponent::Displacement, false, 48, 60);
        check(map.valid() && map.minValue >= 0.0 && map.maxValue <= 0.30,
              QStringLiteral("F08 云图: 位移分量云图有效（0~0.29 mm）"));
    }
    {
        check(contourColor(0.0, ColorPalette::Rainbow) == QColor(0, 0, 255),
              QStringLiteral("F09 色标: 彩虹 t=0 为蓝"));
        check(contourColor(1.0, ColorPalette::Rainbow) == QColor(255, 0, 0),
              QStringLiteral("F10 色标: 彩虹 t=1 为红"));
        check(contourColor(-5.0, ColorPalette::Rainbow) == contourColor(0.0, ColorPalette::Rainbow)
                  && contourColor(9.0, ColorPalette::Rainbow) == contourColor(1.0, ColorPalette::Rainbow),
              QStringLiteral("F11 色标: 越界 t 被钳制到 [0,1]"));
        check(contourColor(0.5, ColorPalette::Gray) == QColor(128, 128, 128),
              QStringLiteral("F12 色标: 灰度 t=0.5 为 128 灰"));
        check(contourColor(0.0, ColorPalette::BlueWhiteRed) != contourColor(1.0, ColorPalette::BlueWhiteRed),
              QStringLiteral("F13 色标: 蓝白红两端颜色不同"));
        check(contourColor(0.5, ColorPalette::BlueWhiteRed) == QColor(255, 255, 255),
              QStringLiteral("F14 色标: 蓝白红中点 t=0.5 为白"));
    }
    {
        const ContourMap empty = buildUnwrappedMap(QVector<NodeResult>(), StressComponent::SigmaEq, false);
        check(!empty.valid(), QStringLiteral("F15 云图: 空节点集返回无效云图"));
    }

    // ======================= G. CSV 导出（回归） =======================
    {
        const QString outCsv = tempDir() + QStringLiteral("/export_result.csv");
        const PostStatus ws = writeResultCsv(outCsv, frd.nodes);
        check(ws.ok(), QStringLiteral("G01 导出: result_<job>.csv 写出成功"));
        const QByteArray bytes = readAll(outCsv);
        check(bytes.startsWith("\xEF\xBB\xBF")
                  && bytes.contains("node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_z_MPa,sigma_eq_MPa"),
              QStringLiteral("G02 导出: result CSV 带 UTF-8 BOM 与规范表头"));
        PostResultSet back;
        const PostStatus rs = readResultCsvFile(outCsv, back);
        check(rs.ok() && back.nodes.size() == 2112,
              QStringLiteral("G03 导出: 导出后回读 2112 节点一致"));
        check(back.nodes.size() == 2112
                  && approx(back.nodes.at(0).sigmaTheta, frd.nodes.at(0).sigmaTheta, 1e-3)
                  && approx(back.nodes.at(0).sigmaEq, frd.nodes.at(0).sigmaEq, 1e-3)
                  && approx(back.nodes.last().sigmaTheta, frd.nodes.last().sigmaTheta, 1e-3),
              QStringLiteral("G04 导出: 回读数值与原始结果一致（%.6g 精度）"));
    }
    {
        const QVector<QPointF> defl = deflectionAlongAxis(frd.nodes);
        const QString outCsv = tempDir() + QStringLiteral("/dn500_deflection.csv");
        const PostStatus ws = writeCurveCsv(outCsv, QStringLiteral("z_mm"),
                                            QStringLiteral("deflection_mm"), defl);
        const QByteArray bytes = readAll(outCsv);
        check(ws.ok() && bytes.startsWith("\xEF\xBB\xBF")
                  && bytes.contains("z_mm,deflection_mm"),
              QStringLiteral("G05 导出: 挠度曲线 CSV 带 BOM 与规范表头"));
        check(bytes.count('\n') == 12, QStringLiteral("G06 导出: 挠度曲线 CSV 共 1 表头 + 11 行"));
    }
    {
        const QVector<QPointF> thick = thicknessStressCurve(frd.nodes, StressComponent::SigmaTheta, 1500.0);
        const LinearizationResult lr = linearizeSection(frd.nodes, StressComponent::SigmaTheta, 1500.0);
        const QString outCsv = tempDir() + QStringLiteral("/dn500_path_main.csv");
        const PostStatus ws = writeLinearizationCsv(outCsv, thick, lr);
        const QByteArray bytes = readAll(outCsv);
        check(ws.ok() && bytes.startsWith("\xEF\xBB\xBF")
                  && bytes.contains("s_mm,sigma_MPa,sigma_m_MPa,sigma_b_MPa"),
              QStringLiteral("G07 导出: 线性化 CSV 带 BOM 与表头"));
        check(bytes.count('\n') == 5, QStringLiteral("G08 导出: 线性化 CSV 共 1 表头 + 4 个壁厚节点"));
        const LinearizationResult bad;
        check(!writeLinearizationCsv(tempDir() + QStringLiteral("/bad_lin.csv"), thick, bad).ok(),
              QStringLiteral("G09 导出: 无效线性化结果拒绝导出"));
    }
    {
        const PostStatus s = writeCurveCsv(QString(), QStringLiteral("x"), QStringLiteral("y"),
                                           QVector<QPointF>());
        check(!s.ok(), QStringLiteral("G10 导出: 空导出路径返回失败"));
    }

    // ======================= H. 回归基线（v1 数值锁定） =======================
    {
        check(approx(frd.maxSigmaEq, 88.892, 0.01) && approx(frd.maxSigmaTheta, 99.941, 0.01)
                  && approx(frd.maxSigmaZ, 48.273, 0.01) && approx(frd.maxDisplacement, 0.29071, 1e-4),
              QStringLiteral("H01 回归: dn500 结果四项极值与 v1 基线一致"));
        const LinearizationResult lr = linearizeSection(frd.nodes, StressComponent::SigmaTheta, 1500.0);
        check(lr.valid && approx(lr.sigmaM, 97.39, 0.15) && approx(lr.sigmaB, -2.49, 0.15),
              QStringLiteral("H02 回归: 中截面 σm/σb 与手工积分一致（97.39 / −2.49 MPa）"));
        const QVector<QPointF> defl = deflectionAlongAxis(frd.nodes);
        check(defl.size() == 11 && approx(defl.first().y(), 0.10024, 1e-3),
              QStringLiteral("H03 回归: 起点挠度 |u|(z=0) ≈ 0.100 mm"));
    }
    {
        PostResultSet cmp;
        check(readResultCsvFile(csvPath, cmp).ok() && approx(cmp.maxSigmaEq, 88.892, 0.01)
                  && approx(cmp.maxSigmaTheta, 99.941, 0.01),
              QStringLiteral("H04 回归: CSV 与 FRD 两条通路极值一致"));
    }

    // ======================= I. FastCAE/VTK 网格读取与三维表面云图 =======================
    {
        PostMeshData mesh;
        const PostStatus st = readMeshFile(dataDir + QStringLiteral("/dn500_tet.msh"), mesh);
        check(st.ok() && mesh.nodes.size() == 2112 && mesh.cells.size() == 8640
                  && mesh.tetraCount() == 8640 && mesh.hexCount() == 0,
              QStringLiteral("I01 网格: 读取 dn500_tet.msh（2112 节点 / 8640 四面体）"));
        check(st.ok() && mesh.nodes.size() == frd.nodes.size()
                  && approx(mesh.nodes.first().x, frd.nodes.first().x, 1e-3)
                  && approx(mesh.nodes.first().y, frd.nodes.first().y, 1e-3)
                  && approx(mesh.nodes.last().z, frd.nodes.last().z, 1e-3),
              QStringLiteral("I02 网格: Gmsh 节点坐标与 FRD 结果节点一致"));
    }
    {
        PostMeshData autoMesh;
        const bool ok = buildAutoPipeMesh(frd.nodes, autoMesh);
        check(ok && autoMesh.nodes.size() == 2112 && autoMesh.cells.size() == 8640
                  && autoMesh.tetraCount() == 8640,
              QStringLiteral("I03 网格: 结构化直管节点云自动生成 8640 个四面体"));
    }
    {
        PostMeshData mesh;
        const PostStatus st = readMeshFile(dataDir + QStringLiteral("/missing_mesh.msh"), mesh);
        check(!st.ok() && postErrorCode(st.error) == QLatin1String("PV-E007")
                  && st.message.contains(QStringLiteral("请重新求解")),
              QStringLiteral("I04 网格异常: 网格缺失返回 PV-E007 固定文案"));
        const PostStatus st2 = readMeshFile(dataDir + QStringLiteral("/dn500_tet.msh"), mesh);
        Q_UNUSED(st2);
        PostMeshData bad;
        const QString badPath = writeTemp(QStringLiteral("bad_mesh.msh"), QByteArray("not a gmsh file\n"));
        const PostStatus st3 = readMeshFile(badPath, bad);
        check(!st3.ok() && postErrorCode(st3.error) == QLatin1String("PV-E007")
                  && st3.message.contains(QStringLiteral("$MeshFormat")),
              QStringLiteral("I05 网格异常: 损坏的 .msh 返回 PV-E007"));
    }
    {
        const QByteArray inp(
            "*NODE\n1, 0, 0, 0\n2, 1, 0, 0\n3, 0, 1, 0\n4, 0, 0, 1\n"
            "*ELEMENT, TYPE=C3D4, ELSET=EALL\n1, 1, 2, 3, 4\n");
        const QString inpPath = writeTemp(QStringLiteral("tiny_tet.inp"), inp);
        PostMeshData mesh;
        const PostStatus st = readMeshFile(inpPath, mesh);
        check(st.ok() && mesh.nodes.size() == 4 && mesh.cells.size() == 1
                  && mesh.cells.first().type == PostMeshCellType::Tet4
                  && mesh.cells.first().nodes == QVector<int>({0, 1, 2, 3}),
              QStringLiteral("I06 网格: 读取 CalculiX INP（C3D4 四面体）"));
    }
    {
        const QByteArray msh4(
            "$MeshFormat\n4.1 0 8\n$EndMeshFormat\n"
            "$Nodes\n1 4 1 4\n2 1 0 4\n1\n2\n3\n4\n0 0 0\n1 0 0\n0 1 0\n0 0 1\n$EndNodes\n"
            "$Elements\n1 1 1 1\n3 1 4 1\n1 1 2 3 4\n$EndElements\n");
        const QString msh4Path = writeTemp(QStringLiteral("tiny_tet_v4.msh"), msh4);
        PostMeshData mesh;
        const PostStatus st = readMeshFile(msh4Path, mesh);
        check(st.ok() && mesh.nodes.size() == 4 && mesh.cells.size() == 1
                  && mesh.tetraCount() == 1,
              QStringLiteral("I07 网格: 读取 Gmsh v4.1 四面体网格"));
    }
    {
        const QString unsupported = writeTemp(QStringLiteral("tiny.vtk"), QByteArray("# vtk DataFile\n"));
        PostMeshData mesh;
        const PostStatus st = readMeshFile(unsupported, mesh);
        check(!st.ok() && postErrorCode(st.error) == QLatin1String("PV-E007"),
              QStringLiteral("I08 网格异常: 不支持的网格后缀返回 PV-E007"));
    }
    {
        PostMeshData mesh;
        readMeshFile(dataDir + QStringLiteral("/dn500_tet.msh"), mesh);
        PVVtkScene scene;
        QString err;
        const bool ok = scene.build(frd, mesh, StressComponent::SigmaEq, ColorPalette::Rainbow,
                                    true, 0.0, 1.0, false, true, &err);
        check(ok && scene.valid() && scene.surfacePoints() == 1248
                  && scene.surfaceCells() == 2496
                  && approx(scene.scalarMin(), 83.132, 0.01)
                  && approx(scene.scalarMax(), 88.892, 0.01),
              QStringLiteral("I09 VTK 场景: 四面体网格表面云图（1248 表面节点 / 2496 三角形，σ_eq 83.132~88.892）"));
    }
    {
        PVVtkScene scene;
        QString err;
        const bool ok = scene.build(frd, PostMeshData(), StressComponent::SigmaTheta,
                                    ColorPalette::BlueWhiteRed, true, 0.0, 1.0, true, true, &err);
        check(ok && scene.valid() && scene.surfaceCells() == 2496
                  && approx(scene.scalarMin(), 94.9506, 0.01)
                  && approx(scene.scalarMax(), 99.9411, 0.01),
              QStringLiteral("I10 VTK 场景: 无网格文件时自动四面体回退（σ_θ 极值正确）"));
    }
    {
        PostMeshData mesh;
        readMeshFile(dataDir + QStringLiteral("/dn500_tet.msh"), mesh);
        PVVtkScene scene;
        const bool ok = scene.build(frd, mesh, StressComponent::SigmaEq, ColorPalette::Gray,
                                    false, 80.0, 90.0, false, true, nullptr);
        check(ok && approx(scene.scalarMin(), 80.0, 1e-9) && approx(scene.scalarMax(), 90.0, 1e-9),
              QStringLiteral("I11 VTK 场景: 手动色标范围 80~90 MPa 生效"));
    }
    {
        PVVtkScene scene;
        QString err;
        PostResultSet empty;
        const bool ok = scene.build(empty, PostMeshData(), StressComponent::SigmaEq,
                                    ColorPalette::Rainbow, true, 0.0, 1.0, false, true, &err);
        check(!ok && !err.isEmpty(), QStringLiteral("I12 VTK 场景异常: 空结果构建失败并返回原因"));
        check(PVVtkScene::scalarBarTitle(StressComponent::SigmaEq) == QLatin1String("sigma_eq [MPa]")
                  && PVVtkScene::scalarBarTitle(StressComponent::Displacement) == QLatin1String("|u| [mm]"),
              QStringLiteral("I13 VTK 场景: 色标标题与单位正确"));
    }

    // ======================= J. V2-P1-04（B-022）新字段/变形/剖切/探针/任意路径/云图 CSV =======================
    {
        // 新 CSV 字段：主应力 + 支座反力 + sigma_theta_applicable
        const QByteArray newCsv =
            "node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_z_MPa,sigma_eq_MPa,"
            "sigma_1_MPa,sigma_2_MPa,sigma_3_MPa,RF_x_N,RF_y_N,RF_z_N,sigma_theta_applicable\n"
            "1,10,0,0,0.1,0,0,95,40,80,100,60,20,12.5,-3.5,0.5,1\n"
            "2,20,0,0,0.2,0,0,90,45,85,105,50,10,20,-4,1,1\n";
        const QString p = writeTemp(QStringLiteral("result_newfields.csv"), newCsv);
        PostResultSet rs;
        const PostStatus s = readResultCsvFile(p, rs);
        check(s.ok() && rs.nodes.size() == 2 && rs.hasPrincipal && rs.hasReaction
                  && approx(rs.nodes.at(0).sigma1, 100.0, 1e-9)
                  && approx(rs.nodes.at(0).sigma2, 60.0, 1e-9)
                  && approx(rs.nodes.at(0).sigma3, 20.0, 1e-9)
                  && approx(rs.nodes.at(0).rfx, 12.5, 1e-9)
                  && approx(rs.nodes.at(1).rfy, -4.0, 1e-9)
                  && rs.sigmaThetaApplicable,
              QStringLiteral("J01 CSV 新字段: 读取 sigma_1/2/3、RF_x/y/z 与 sigma_theta_applicable=1"));
        check(approx(rs.maxSigma1, 105.0, 1e-9) && approx(rs.maxSigma2, 60.0, 1e-9)
                  && approx(rs.maxSigma3, 20.0, 1e-9)
                  && approx(rs.maxReaction, std::sqrt(20.0 * 20.0 + 4.0 * 4.0 + 1.0), 1e-9),
              QStringLiteral("J02 CSV 新字段: 主应力/最大反力汇总正确"));
        check(PVVtkScene::scalarBarTitle(StressComponent::Sigma1) == QLatin1String("sigma_1 [MPa]")
                  && componentUnit(StressComponent::RFx) == QLatin1String("N")
                  && componentKey(StressComponent::Ux) == QLatin1String("u_x")
                  && componentValue(rs.nodes.at(0), StressComponent::RFz) == 0.5,
              QStringLiteral("J03 新分量: 主应力/位移分量/反力的 key、单位、色标标题与取值"));
    }
    {
        const QByteArray noThetaCsv =
            "node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_z_MPa,sigma_eq_MPa,"
            "sigma_theta_applicable\n"
            "1,10,0,0,0,0,0,0,40,80,0\n2,20,0,0,0,0,0,0,45,85,0\n";
        const QString p = writeTemp(QStringLiteral("result_bend_no_theta.csv"), noThetaCsv);
        PostResultSet rs;
        const PostStatus s = readResultCsvFile(p, rs);
        check(s.ok() && !rs.sigmaThetaApplicable && !rs.nodes.at(0).sigmaThetaApplicable,
              QStringLiteral("J04 CSV 弯管: sigma_theta_applicable=0 时标记 σ_θ 不适用"));
    }
    {
        // 4 号求解器 CSV 写法：sigma_theta_status = available / not_applicable（B-017 联调）
        const QByteArray naCsv =
            "node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_theta_status,sigma_z_MPa,sigma_eq_MPa\n"
            "1,10,0,0,0,0,0,0,not_applicable,40,80\n2,20,0,0,0,0,0,0,not_applicable,45,85\n";
        PostResultSet rsNa;
        const PostStatus sNa = readResultCsvFile(writeTemp(QStringLiteral("result_status_na.csv"), naCsv), rsNa);
        check(sNa.ok() && !rsNa.sigmaThetaApplicable && !rsNa.nodes.at(0).sigmaThetaApplicable,
              QStringLiteral("K01 CSV 兼容: sigma_theta_status=not_applicable 标记 σ_θ 不适用"));
        const QByteArray okCsv =
            "node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_theta_status,sigma_z_MPa,sigma_eq_MPa\n"
            "1,10,0,0,0,0,0,95,available,40,80\n2,20,0,0,0,0,0,90,available,45,85\n";
        PostResultSet rsOk;
        const PostStatus sOk = readResultCsvFile(writeTemp(QStringLiteral("result_status_ok.csv"), okCsv), rsOk);
        check(sOk.ok() && rsOk.sigmaThetaApplicable && rsOk.nodes.at(0).sigmaThetaApplicable
                  && approx(rsOk.nodes.at(0).sigmaTheta, 95.0, 1e-9),
              QStringLiteral("K02 CSV 兼容: sigma_theta_status=available 保留 σ_θ 数值"));
    }
    {
        // B-021 最不利截面线性化：3 个 z 截面，σ_eq 沿壁厚线性分布
        PostResultSet rs;
        int id = 1;
        for (double z : {0.0, 100.0, 200.0}) {
            const double outer = (z == 200.0) ? 160.0 : 120.0;
            for (double r : {50.0, 60.0}) {
                NodeResult n;
                n.nodeId = id++;
                n.x = r;
                n.y = 0.0;
                n.z = z;
                n.sigmaEq = (r == 50.0) ? 100.0 : outer;
                rs.nodes.append(n);
                NodeResult mirrored = n;
                mirrored.nodeId = id++;
                mirrored.x = -r;
                rs.nodes.append(mirrored);
            }
        }
        const WorstSectionLinearization w = linearizeWorstSections(rs.nodes, StressComponent::SigmaEq);
        check(w.valid && w.sections == 3 && approx(w.maxSigmaM, 130.0, 1e-6)
                  && approx(w.maxSigmaMB, 160.0, 1e-6) && approx(w.atZSigmaMB, 200.0, 1e-9),
              QStringLiteral("K03 最不利截面线性化: 取 σ_m 与 σ_m+|σ_b| 最大截面"));
    }
    {
        // 旧 10 列 CSV 回归：无新字段也能读，标记 hasPrincipal/hasReaction=false
        const QByteArray legacy =
            "node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_z_MPa,sigma_eq_MPa\n"
            "1,10,0,0,0.1,0,0,95,40,80\n";
        const QString p = writeTemp(QStringLiteral("result_legacy10.csv"), legacy);
        PostResultSet rs;
        const PostStatus s = readResultCsvFile(p, rs);
        check(s.ok() && rs.nodes.size() == 1 && !rs.hasPrincipal && !rs.hasReaction
                  && rs.sigmaThetaApplicable,
              QStringLiteral("J05 CSV 旧格式回归: 10 列 CSV 仍可读取，新字段标记为不可用"));
    }
    {
        // 现有 16 列 CSV（含张量）应自动计算主应力且与 Mises 恒等式一致
        const NodeResult &n = csv.nodes.first();
        const double eqFromPrincipal = std::sqrt(
            0.5 * ((n.sigma1 - n.sigma2) * (n.sigma1 - n.sigma2)
                   + (n.sigma2 - n.sigma3) * (n.sigma2 - n.sigma3)
                   + (n.sigma3 - n.sigma1) * (n.sigma3 - n.sigma1)));
        check(csv.hasPrincipal && frd.hasPrincipal
                  && n.sigma1 >= n.sigma2 && n.sigma2 >= n.sigma3
                  && approx(eqFromPrincipal, n.sigmaEq, 1e-3),
              QStringLiteral("J06 主应力: 由张量计算的 σ1≥σ2≥σ3 且与 Mises 应力一致"));
        check(approx(frd.nodes.at(0).sigma1, csv.nodes.at(0).sigma1, 1e-3)
                  && approx(frd.maxSigma1, csv.maxSigma1, 1e-2),
              QStringLiteral("J07 主应力: FRD 与 CSV 两条通路主应力一致"));
    }
    {
        // 任意 3D 斜线路径：11 个节点 d=0..14.142 mm，σ=50+3d，精确线性
        PostResultSet rs;
        for (int i = 0; i <= 10; ++i) {
            const double t = i / 10.0;
            NodeResult n;
            n.nodeId = i + 1;
            n.x = 10.0 * t;
            n.y = 10.0 * t;
            n.z = 0.0;
            n.sigmaEq = 50.0 + 3.0 * (std::sqrt(200.0) * t);
            rs.nodes.append(n);
        }
        const PathLinearizationResult pr =
            linearizeAlongPath(rs.nodes, StressComponent::SigmaEq, 0, 0, 0, 10, 10, 0, 11);
        const double len = std::sqrt(200.0);
        check(pr.valid && pr.sampleCount == 11 && approx(pr.length, len, 1e-9)
                  && approx(pr.sigmaMembrane, 50.0 + 1.5 * len, 1e-6)
                  && approx(pr.sigmaBending, 1.5 * len, 1e-6)
                  && approx(pr.sigmaPeak, 50.0 + 3.0 * len, 1e-6)
                  && approx(pr.sigmaStartFit, 50.0, 1e-6)
                  && approx(pr.sigmaEndFit, 50.0 + 3.0 * len, 1e-6),
              QStringLiteral("J08 任意路径: 3D 斜线 σ(s)=50+3s 精确分类膜/弯/峰应力"));
        check(pr.curve.size() == 11 && approx(pr.curve.first().x(), 0.0, 1e-9)
                  && approx(pr.curve.last().x(), len, 1e-9)
                  && approx(pr.curve.last().y(), 50.0 + 3.0 * len, 1e-6),
              QStringLiteral("J09 任意路径: 采样曲线首尾 s 与 σ 数值正确"));
    }
    {
        // 真实 DN500：从 z=1500 截面内壁节点到同方向外壁节点任意路径
        const NodeResult *inner = nullptr;
        QVector<const NodeResult *> midNodes;
        for (const NodeResult &n : frd.nodes) {
            if (approx(n.z, 1500.0, 0.5))
                midNodes.append(&n);
        }
        for (const NodeResult *n : midNodes) {
            if (!inner || n->radius() < inner->radius())
                inner = n;
        }
        const NodeResult *outer = nullptr;
        double bestDot = -2.0;
        if (inner) {
            const double ir = std::max(1e-9, inner->radius());
            for (const NodeResult *n : midNodes) {
                const double r = std::max(1e-9, n->radius());
                const double dot = (n->x / r) * (inner->x / ir) + (n->y / r) * (inner->y / ir);
                if (dot > bestDot && n != inner) {
                    bestDot = dot;
                    outer = n;
                }
            }
        }
        PathLinearizationResult pr;
        if (inner && outer) {
            pr = linearizeAlongPath(frd.nodes, StressComponent::SigmaTheta,
                                    inner->x, inner->y, inner->z, outer->x, outer->y, outer->z, 21);
        }
        const LinearizationResult sec = linearizeSection(frd.nodes, StressComponent::SigmaTheta, 1500.0);
        check(pr.valid && approx(pr.length, 10.0, 1e-2)
                  && approx(pr.sigmaMembrane, sec.sigmaM, 1.5)
                  && approx(pr.sigmaBending, sec.sigmaB, 1.5)
                  && pr.sigmaPeak > 0.0 && std::fabs(pr.sigmaMembrane) <= pr.sigmaPeak
                  && std::fabs(pr.sigmaBending) <= pr.sigmaPeak,
              QStringLiteral("J10 任意路径: DN500 中截面内外壁路径膜/弯/峰应力与截面线性化一致"));
    }
    {
        const PathLinearizationResult badEmpty =
            linearizeAlongPath(QVector<NodeResult>(), StressComponent::SigmaEq, 0, 0, 0, 1, 0, 0);
        const PathLinearizationResult badZero =
            linearizeAlongPath(frd.nodes, StressComponent::SigmaEq, 1, 2, 3, 1, 2, 3);
        const PathLinearizationResult badNan =
            linearizeAlongPath(frd.nodes, StressComponent::SigmaEq, 0, 0, 0,
                               std::numeric_limits<double>::quiet_NaN(), 0, 0);
        const PathLinearizationResult clamped =
            linearizeAlongPath(frd.nodes, StressComponent::SigmaEq, 244, 0, 1500, 254, 0, 1500, 1);
        check(!badEmpty.valid && !badEmpty.error.isEmpty() && !badZero.valid
                  && !badZero.error.isEmpty() && !badNan.valid && clamped.valid
                  && clamped.sampleCount == 2,
              QStringLiteral("J11 任意路径异常: 空节点/重合起止点/NaN 拒绝，采样点数限制在 [2,501]"));
    }
    {
        PostResultSet rs;
        for (int i = 0; i <= 10; ++i) {
            const double t = i / 10.0;
            NodeResult n;
            n.nodeId = i + 1;
            n.x = 10.0 * t;
            n.y = 10.0 * t;
            n.sigmaEq = 50.0 + 3.0 * std::sqrt(200.0) * t;
            rs.nodes.append(n);
        }
        const PathLinearizationResult pr =
            linearizeAlongPath(rs.nodes, StressComponent::SigmaEq, 0, 0, 0, 10, 10, 0, 11);
        const QString p = tempDir() + QStringLiteral("/path_export.csv");
        const PostStatus ws = writePathLinearizationCsv(p, pr);
        const QByteArray bytes = readAll(p);
        const QStringList lines = QString::fromUtf8(bytes).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        bool okVal = false;
        double csvM = 0.0, csvB = 0.0, csvS = 0.0;
        if (lines.size() >= 2) {
            const QStringList f = lines.at(1).trimmed().split(QLatin1Char(','));
            if (f.size() == 4) {
                csvS = f.at(0).toDouble(&okVal);
                csvM = f.at(2).toDouble();
                csvB = f.at(3).toDouble();
            }
        }
        const PathLinearizationResult invalid;
        check(ws.ok() && bytes.startsWith("\xEF\xBB\xBF")
                  && bytes.contains("s_mm,sigma_MPa,sigma_m_MPa,sigma_b_MPa")
                  && lines.size() == 12 && approx(csvS, 0.0, 1e-9)
                  && approx(csvM, pr.sigmaMembrane, 1e-6) && approx(csvB, pr.sigmaBending, 1e-6)
                  && !writePathLinearizationCsv(tempDir() + QStringLiteral("/bad_path.csv"), invalid).ok(),
              QStringLiteral("J12 任意路径 CSV: BOM/表头/行数与 σ_m/σ_b 数值和界面结果一致"));
    }
    {
        const QString p = tempDir() + QStringLiteral("/contour_export.csv");
        const PostStatus ws = writeContourCsv(p, frd.nodes, StressComponent::SigmaEq);
        const QByteArray bytes = readAll(p);
        const QStringList lines = QString::fromUtf8(bytes).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        bool okV = false;
        double v1 = 0.0;
        if (lines.size() >= 2) {
            const QStringList f = lines.at(1).trimmed().split(QLatin1Char(','));
            if (f.size() >= 5 && f.at(0).toInt() == 1)
                v1 = f.at(4).toDouble(&okV);
        }
        check(ws.ok() && bytes.startsWith("\xEF\xBB\xBF")
                  && lines.first().contains("node_id,x_mm,y_mm,z_mm,sigma_eq_MPa")
                  && lines.size() == 2113 && okV && approx(v1, frd.nodes.first().sigmaEq, 1e-4)
                  && contourCsvValueColumn(StressComponent::Ux) == QLatin1String("ux_mm")
                  && contourCsvValueColumn(StressComponent::RFx) == QLatin1String("RF_x_N"),
              QStringLiteral("J13 云图 CSV: 导出全部 2112 节点 σ_eq，节点 1 数值与结果一致"));
        check(!writeContourCsv(tempDir() + QStringLiteral("/empty_contour.csv"),
                               QVector<NodeResult>(), StressComponent::SigmaEq).ok()
                  && !writeContourCsv(QString(), frd.nodes, StressComponent::SigmaEq).ok(),
              QStringLiteral("J14 云图 CSV 异常: 空节点/空路径拒绝导出"));
    }
    {
        // 变形放大（warp）：显示包围盒随位移场扩展，原始数值不变
        PostMeshData mesh;
        readMeshFile(dataDir + QStringLiteral("/dn500_tet.msh"), mesh);
        PVVtkScene scene;
        scene.setWarp(true, 100.0);
        QString err;
        const bool ok = scene.build(frd, mesh, StressComponent::SigmaEq, ColorPalette::Rainbow,
                                    true, 0.0, 1.0, false, true, &err);
        double b[6] = {0, 0, 0, 0, 0, 0};
        bool okB = ok && scene.bounds(b);
        double expectedMaxZ = -std::numeric_limits<double>::max();
        double expectedMinZ = std::numeric_limits<double>::max();
        for (const NodeResult &n : frd.nodes) {
            expectedMaxZ = std::max(expectedMaxZ, n.z + n.uz * 100.0);
            expectedMinZ = std::min(expectedMinZ, n.z + n.uz * 100.0);
        }
        check(okB && scene.warpEnabled() && approx(scene.warpScale(), 100.0, 1e-9)
                  && approx(b[5], expectedMaxZ, 1e-6) && approx(b[4], expectedMinZ, 1e-6)
                  && approx(scene.scalarMax(), 88.892, 0.01),
              QStringLiteral("J15 变形放大: warp×100 显示包围盒按 uz 扩展，色标数值不变"));
        PVVtkScene noWarp;
        const bool okNo = noWarp.build(frd, mesh, StressComponent::SigmaEq, ColorPalette::Rainbow,
                                       true, 0.0, 1.0, false, true, nullptr);
        double b0[6] = {0, 0, 0, 0, 0, 0};
        check(okNo && noWarp.bounds(b0) && !noWarp.warpEnabled()
                  && approx(b0[5], 3000.0, 1e-3),
              QStringLiteral("J16 变形放大: 默认关闭时保持原始几何包围盒"));
    }
    {
        // 剖切平面：状态与参数校验
        PostMeshData mesh;
        readMeshFile(dataDir + QStringLiteral("/dn500_tet.msh"), mesh);
        PVVtkScene scene;
        const bool ok = scene.build(frd, mesh, StressComponent::SigmaEq, ColorPalette::Rainbow,
                                    true, 0.0, 1.0, false, true, nullptr);
        scene.setSlicePlane(true, 2, 0.5);
        const bool sliceState = ok && scene.sliceEnabled() && scene.sliceAxis() == 2
                                && approx(scene.sliceFraction(), 0.5, 1e-9);
        scene.setSlicePlane(true, 9, -1.0);
        const bool clampState = scene.sliceAxis() == 2 && approx(scene.sliceFraction(), 0.0, 1e-9);
        scene.setSlicePlane(false, 2, 0.5);
        check(sliceState && clampState && !scene.sliceEnabled()
                  && scene.surfaceCells() == 2496,
              QStringLiteral("J17 剖切: 开关/轴向/位置参数生效并夹紧到 [0,1]，不影响原始表面统计"));
    }
    {
        // 探针：小型四面体场景 + DN500 节点读数
        PostResultSet tiny;
        double coords[4][3] = {{0, 0, 0}, {10, 0, 0}, {0, 10, 0}, {0, 0, 10}};
        double vals[4] = {11.5, 22.5, 33.5, 44.5};
        for (int i = 0; i < 4; ++i) {
            NodeResult n;
            n.nodeId = 100 + i;
            n.x = coords[i][0]; n.y = coords[i][1]; n.z = coords[i][2];
            n.sigmaEq = vals[i];
            tiny.nodes.append(n);
        }
        PostMeshData tet;
        for (int i = 0; i < 4; ++i) {
            PostMeshNode mn;
            mn.id = 100 + i;
            mn.x = coords[i][0]; mn.y = coords[i][1]; mn.z = coords[i][2];
            tet.nodes.append(mn);
        }
        PostMeshCell c;
        c.type = PostMeshCellType::Tet4;
        c.nodes = QVector<int>({0, 1, 2, 3});
        tet.cells.append(c);
        PVVtkScene tscene;
        const bool tok = tscene.build(tiny, tet, StressComponent::SigmaEq, ColorPalette::Rainbow,
                                      true, 0.0, 1.0, false, false, nullptr);
        ProbeResult pr;
        const bool hit = tok && tscene.probeNearest(0.0, 0.0, 0.0, pr);
        ProbeResult prBad;
        check(hit && pr.valid && pr.nodeId == 100 && approx(pr.value, 11.5, 1e-9)
                  && approx(pr.x, 0.0, 1e-9) && approx(pr.distance, 0.0, 1e-9)
                  && !tscene.probeByNodeId(999, prBad),
              QStringLiteral("J18 探针: 最近节点拾取/按节点号读数/非法节点号"));
        PostMeshData mesh;
        readMeshFile(dataDir + QStringLiteral("/dn500_tet.msh"), mesh);
        PVVtkScene scene;
        const bool ok = scene.build(frd, mesh, StressComponent::SigmaEq, ColorPalette::Rainbow,
                                    true, 0.0, 1.0, false, true, nullptr);
        ProbeResult p1;
        const bool okProbe = ok && scene.probeByNodeId(1, p1);
        const QString contourPath = tempDir() + QStringLiteral("/contour_probe_check.csv");
        writeContourCsv(contourPath, frd.nodes, StressComponent::SigmaEq);
        const QStringList clines = QString::fromUtf8(readAll(contourPath)).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        double csvNode1 = 0.0;
        if (clines.size() > 1) {
            const QStringList f = clines.at(1).trimmed().split(QLatin1Char(','));
            if (f.size() >= 5)
                csvNode1 = f.at(4).toDouble();
        }
        check(okProbe && p1.valid && p1.nodeId == 1 && approx(p1.value, csvNode1, 1e-6)
                  && approx(p1.value, 88.89004, 1e-3) && approx(p1.x, frd.nodes.first().x, 1e-9),
              QStringLiteral("J19 探针一致性: DN500 节点 1 探针读数与云图 CSV 数值一致"));
    }
    {
        // 新分量可构建 VTK 场景（主应力 / 反力）
        PostResultSet rs;
        NodeResult n1;
        n1.nodeId = 1; n1.x = 0; n1.y = 0; n1.z = 0; n1.sigma1 = 100; n1.rfx = 12.5;
        NodeResult n2 = n1;
        n2.nodeId = 2; n2.x = 10; n2.y = 0; n2.z = 0; n2.sigma1 = 80; n2.rfx = -2.5;
        rs.nodes = {n1, n2};
        rs.hasPrincipal = true;
        rs.hasReaction = true;
        PostMeshData mesh;
        PostMeshNode a, b, c, d;
        a.id = 1; b.id = 3; c.id = 4; d.id = 2;
        b.x = 10; c.y = 10; d.x = 10; d.z = 10;
        mesh.nodes = {a, b, c, d};
        PostMeshCell cell;
        cell.type = PostMeshCellType::Tet4;
        cell.nodes = QVector<int>({0, 1, 2, 3});
        mesh.cells.append(cell);
        PVVtkScene s1, s2;
        const bool ok1 = s1.build(rs, mesh, StressComponent::Sigma1, ColorPalette::Rainbow,
                                  true, 0.0, 1.0, false, true, nullptr);
        const bool ok2 = s2.build(rs, mesh, StressComponent::RFx, ColorPalette::Rainbow,
                                  true, 0.0, 1.0, false, true, nullptr);
        check(ok1 && ok2 && approx(s1.scalarMin(), 80.0, 1e-9)
                  && approx(s1.scalarMax(), 100.0, 1e-9)
                  && approx(s2.scalarMin(), -2.5, 1e-9) && approx(s2.scalarMax(), 12.5, 1e-9),
              QStringLiteral("J20 新分量云图: σ1 与 RF_x 可构建 VTK 场景且色标范围正确"));
    }

    printLine(QStringLiteral("PASS: %1 FAIL: %2 total: %3").arg(g_pass).arg(g_fail).arg(g_pass + g_fail));
    return g_fail == 0 ? 0 : 1;
}