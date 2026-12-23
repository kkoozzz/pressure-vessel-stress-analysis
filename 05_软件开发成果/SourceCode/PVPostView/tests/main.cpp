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

#include <cmath>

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

    printLine(QStringLiteral("PASS: %1 FAIL: %2 total: %3").arg(g_pass).arg(g_fail).arg(g_pass + g_fail));
    return g_fail == 0 ? 0 : 1;
}