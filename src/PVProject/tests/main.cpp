#include "PVProjectIO.h"
#include "PVReportWriter.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>

#include <H5Cpp.h>

#include <cmath>

#ifdef Q_OS_WIN
#  include <windows.h>
#endif

using namespace PVProj;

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

static bool almostEqual(double a, double b, double eps = 1e-9)
{
    return std::fabs(a - b) <= eps;
}

static bool hasError(const ProjectIoResult &res, ProjectError code)
{
    return res.error == code;
}

// DN500 基准算例样例（D=508, t=10, L=3000, 水，p_g=3.9945 MPa）
static ProjectData makeSampleProject()
{
    ProjectData d;

    d.geometry.D_mm = 508.0;
    d.geometry.t_mm = 10.0;
    d.geometry.L_mm = 3000.0;
    SegmentRow seg;
    seg.D_mm = 508.0;
    seg.t_mm = 10.0;
    seg.L_mm = 3000.0;
    seg.z_mm = 0.0;
    d.geometry.segments.append(seg);
    FittingRow fit;
    fit.type = QStringLiteral("elbow");
    fit.angleDeg = 45.0;
    fit.Rb_mm = 750.0;
    fit.zeta = 0.15;
    d.geometry.fittings.append(fit);

    d.mesh.h_mm = 5.0;
    d.mesh.radialLayers = 3;
    d.mesh.elementType = QStringLiteral("C3D8");
    d.mesh.nodesPerElement = 8;
    const double nodes[24] = { 0, 0, 0, 10, 0, 0, 10, 10, 0, 0, 10, 0,
                               0, 0, 1, 10, 0, 1, 10, 10, 1, 0, 10, 1 };
    for (double v : nodes)
        d.mesh.nodes.append(v);
    for (int i = 1; i <= 8; ++i)
        d.mesh.nodeIds.append(i);
    for (int i = 1; i <= 8; ++i)
        d.mesh.elements.append(i);
    d.mesh.elementIds.append(1);
    d.mesh.innerFaces << 1 << 6;
    d.mesh.endFaces << 1 << 1 << 1 << 2;
    d.mesh.quality.available = true;
    d.mesh.quality.passed = true;
    d.mesh.quality.elementCount = 1;
    d.mesh.quality.degenerate = 0;
    d.mesh.quality.minVolume = 100.0;
    d.mesh.quality.maxAspectRatio = 1.5;
    d.mesh.quality.maxSkewness = 0.0;
    d.mesh.quality.minJacobian = 1.0;

    d.material.name = QStringLiteral("20#");
    d.material.E_MPa = 2.1e5;
    d.material.nu = 0.3;
    d.material.density_t_mm3 = 7.85e-9;
    d.material.allowable_MPa = 137.0;
    d.material.allowableSource = QStringLiteral("ASME B31.3");

    d.fluidCase.medium = QStringLiteral("水");
    d.fluidCase.T = 20.0;
    d.fluidCase.rho_kg_m3 = 998.2;
    d.fluidCase.mu_Pa_s = 1.002e-3;
    d.fluidCase.pv_kPa = 2.339;
    d.fluidCase.p_ext_MPa = 0.101325;
    d.fluidCase.Q_m3_h = 200.0;
    d.fluidCase.v_m_s = 0.297;
    d.fluidCase.sourceType = QStringLiteral("pump_head_H");
    d.fluidCase.sourceValue = 407.0;
    d.fluidCase.Re = 1.447e5;
    d.fluidCase.regime = QStringLiteral("turbulent");
    d.fluidCase.lambda = 0.01622;
    d.fluidCase.delta_pf_Pa = 73.2;
    d.fluidCase.delta_pm_Pa = 92.4;
    d.fluidCase.delta_p_total_Pa = 165.6;
    d.fluidCase.cavitation = false;
    d.fluidCase.externalPressure = false;
    d.fluidCase.cavitation_margin_MPa = 0.5;
    d.fluidCase.p_abs_min_MPa = 4.0956;
    d.fluidCase.p_min_location_m = 3.0;

    d.pressure.p_ext_MPa = 0.101325;
    d.pressure.cavitation = false;
    d.pressure.externalPressure = false;
    PressureRow r1;
    r1.seg = 1;
    r1.x_m = 0.0;
    r1.z_m = 0.0;
    r1.v_mps = 0.297;
    r1.Re = 1.447e5;
    r1.lambda = 0.01622;
    r1.dpf_Pa = 73.2;
    r1.dpm_Pa = 92.4;
    r1.p_abs_MPa = 4.0958;
    r1.p_g_MPa = 3.9945;
    r1.dp_MPa = 3.9945;
    PressureRow r2 = r1;
    r2.seg = 2;
    r2.x_m = 3.0;
    r2.p_abs_MPa = 4.0956;
    r2.p_g_MPa = 3.9943;
    r2.dp_MPa = 3.9943;
    d.pressure.rows << r1 << r2;
    d.pressure.rowCavitation << 0 << 0;
    d.pressure.rowExternalPressure << 0 << 0;

    d.result.jobName = QStringLiteral("DN500");
    d.result.solverName = QStringLiteral("CalculiX");
    d.result.solverVersion = QStringLiteral("2.24");
    d.result.analysisType = QStringLiteral("Static");
    d.result.finishedUtc = QStringLiteral("2026-12-22T08:00:00Z");
    d.result.frdSha256 = QStringLiteral("0123456789abcdef");
    d.result.maxSigmaEq_MPa = 99.94;
    d.result.maxDeflection_mm = 0.0981;
    d.result.conclusion = QStringLiteral("合格");
    d.result.warnings << QStringLiteral("薄壁假设（t/D=0.0197）");
    const double disp[24] = { 0.001, 0, 0, 0.002, 0, 0, 0.003, 0, 0, 0.004, 0, 0,
                              0.005, 0, 0, 0.006, 0, 0, 0.007, 0, 0, 0.008, 0, 0 };
    for (double v : disp)
        d.result.displacement.append(v);
    for (int i = 0; i < 8; ++i) {
        d.result.sigmaTheta.append(90.0 + i * 1.4); // 最大 99.8（内壁）
        d.result.sigmaZ.append(47.0 + i * 0.1);
        d.result.sigmaEq.append(90.0 + i * 1.4);
    }
    d.result.sigmaTheta[0] = 99.94; // 内壁最大值
    d.result.sigmaEq[0] = 99.94;

    LinearizationPath path;
    path.id = QStringLiteral("path1");
    path.s_mm << 0.0 << 10.0;
    path.sigma_m_MPa << 60.0 << 58.0;
    path.sigma_b_MPa << 40.0 << 38.0;
    d.result.linearizations.append(path);

    return d;
}

static QByteArray readAll(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QByteArray();
    return f.readAll();
}

int main()
{
#ifdef Q_OS_WIN
    SetConsoleOutputCP(65001);
#endif

    QTemporaryDir tmpDir;
    if (!tmpDir.isValid()) {
        printLine(QStringLiteral("FAIL  无法创建临时目录"));
        return 1;
    }
    const QString base = tmpDir.path();
    const QString h5Path = base + QStringLiteral("/results/DN500_project.h5");

    const ProjectData sample = makeSampleProject();

    // ---------- 1. 保存与原子替换 ----------
    ProjectIoResult saved = PVProjectIO::save(sample, h5Path);
    check(saved.ok(), QStringLiteral("save 返回成功"));
    check(QFile::exists(h5Path), QStringLiteral("工程文件已生成 results/DN500_project.h5"));
    check(!QFile::exists(h5Path + QStringLiteral(".tmp")), QStringLiteral("保存后不残留 .tmp 临时文件"));
    check(saved.codeString() == QStringLiteral("PV-OK"), QStringLiteral("成功时错误码为 PV-OK"));

    // ---------- 2. 读取与 round-trip 比对 ----------
    ProjectData loaded;
    ProjectIoResult read = PVProjectIO::load(h5Path, &loaded);
    check(read.ok(), QStringLiteral("load 返回成功（v1.0 版本兼容）"));

    check(almostEqual(loaded.geometry.D_mm, 508.0) && almostEqual(loaded.geometry.t_mm, 10.0)
              && almostEqual(loaded.geometry.L_mm, 3000.0),
          QStringLiteral("round-trip /geometry D/t/L 属性一致"));
    check(loaded.geometry.segments.size() == 1, QStringLiteral("round-trip /geometry segments 行数 = 1"));
    check(loaded.geometry.segments.size() == 1
              && almostEqual(loaded.geometry.segments[0].D_mm, 508.0)
              && almostEqual(loaded.geometry.segments[0].t_mm, 10.0)
              && almostEqual(loaded.geometry.segments[0].L_mm, 3000.0)
              && almostEqual(loaded.geometry.segments[0].z_mm, 0.0),
          QStringLiteral("round-trip /geometry segments 行内容一致"));
    check(loaded.geometry.fittings.size() == 1, QStringLiteral("round-trip /geometry fittings 行数 = 1"));
    check(loaded.geometry.fittings.size() == 1
              && loaded.geometry.fittings[0].type == QStringLiteral("elbow")
              && almostEqual(loaded.geometry.fittings[0].angleDeg, 45.0)
              && almostEqual(loaded.geometry.fittings[0].Rb_mm, 750.0)
              && almostEqual(loaded.geometry.fittings[0].zeta, 0.15),
          QStringLiteral("round-trip /geometry fittings 内容一致（type/角度/Rb/zeta）"));

    check(loaded.mesh.nodeCount() == 8 && loaded.mesh.elementCount() == 1,
          QStringLiteral("round-trip /mesh 节点数 8、单元数 1"));
    check(loaded.mesh.nodes.size() == 24 && almostEqual(loaded.mesh.nodes[0], 0.0)
              && almostEqual(loaded.mesh.nodes[3], 10.0) && almostEqual(loaded.mesh.nodes[23], 1.0),
          QStringLiteral("round-trip /mesh nodes[N,3] 坐标一致"));
    check(loaded.mesh.nodeIds.size() == 8 && loaded.mesh.nodeIds[0] == 1 && loaded.mesh.nodeIds[7] == 8,
          QStringLiteral("round-trip /mesh node_ids 一致"));
    check(loaded.mesh.elements.size() == 8 && loaded.mesh.elements[7] == 8,
          QStringLiteral("round-trip /mesh elements[M,8] 连接一致"));
    check(loaded.mesh.elementIds.size() == 1 && loaded.mesh.elementIds[0] == 1,
          QStringLiteral("round-trip /mesh element_ids 一致"));
    check(loaded.mesh.innerFaces == (QVector<int>{ 1, 6 }),
          QStringLiteral("round-trip /mesh inner_faces（内壁 = 面 6）一致"));
    check(loaded.mesh.endFaces == (QVector<int>{ 1, 1, 1, 2 }),
          QStringLiteral("round-trip /mesh end_faces（面 1 / 面 2）一致"));
    check(almostEqual(loaded.mesh.h_mm, 5.0) && loaded.mesh.radialLayers == 3
              && loaded.mesh.elementType == QStringLiteral("C3D8") && loaded.mesh.nodesPerElement == 8,
          QStringLiteral("round-trip /mesh 属性（h_mm/radial_layers/element_type）一致"));
    check(loaded.mesh.quality.available && loaded.mesh.quality.passed
              && loaded.mesh.quality.degenerate == 0
              && almostEqual(loaded.mesh.quality.maxAspectRatio, 1.5)
              && almostEqual(loaded.mesh.quality.minVolume, 100.0),
          QStringLiteral("round-trip /mesh 网格质量摘要（quality_* 属性）一致"));

    check(loaded.material.name == QStringLiteral("20#") && almostEqual(loaded.material.E_MPa, 2.1e5)
              && almostEqual(loaded.material.nu, 0.3) && almostEqual(loaded.material.density_t_mm3, 7.85e-9)
              && almostEqual(loaded.material.allowable_MPa, 137.0)
              && loaded.material.allowableSource == QStringLiteral("ASME B31.3"),
          QStringLiteral("round-trip /material 材料名/物性/[σ]/依据一致"));

    check(loaded.fluidCase.medium == QStringLiteral("水") && almostEqual(loaded.fluidCase.rho_kg_m3, 998.2)
              && almostEqual(loaded.fluidCase.mu_Pa_s, 1.002e-3) && almostEqual(loaded.fluidCase.pv_kPa, 2.339)
              && almostEqual(loaded.fluidCase.p_ext_MPa, 0.101325) && almostEqual(loaded.fluidCase.Q_m3_h, 200.0)
              && almostEqual(loaded.fluidCase.v_m_s, 0.297) && almostEqual(loaded.fluidCase.Re, 1.447e5)
              && loaded.fluidCase.regime == QStringLiteral("turbulent")
              && almostEqual(loaded.fluidCase.lambda, 0.01622) && almostEqual(loaded.fluidCase.delta_pf_Pa, 73.2)
              && almostEqual(loaded.fluidCase.delta_pm_Pa, 92.4)
              && almostEqual(loaded.fluidCase.delta_p_total_Pa, 165.6)
              && loaded.fluidCase.cavitation == false && loaded.fluidCase.externalPressure == false
              && almostEqual(loaded.fluidCase.cavitation_margin_MPa, 0.5)
              && almostEqual(loaded.fluidCase.p_abs_min_MPa, 4.0956)
              && almostEqual(loaded.fluidCase.p_min_location_m, 3.0)
              && loaded.fluidCase.sourceType == QStringLiteral("pump_head_H")
              && almostEqual(loaded.fluidCase.sourceValue, 407.0),
          QStringLiteral("round-trip /fluidcase 全部属性一致"));

    check(loaded.pressure.rows.size() == 2, QStringLiteral("round-trip /pressure 行数 = 2"));
    check(loaded.pressure.rows.size() == 2 && loaded.pressure.rows[0].seg == 1
              && almostEqual(loaded.pressure.rows[0].x_m, 0.0)
              && almostEqual(loaded.pressure.rows[0].p_abs_MPa, 4.0958)
              && almostEqual(loaded.pressure.rows[0].p_g_MPa, 3.9945)
              && almostEqual(loaded.pressure.rows[0].dp_MPa, 3.9945)
              && almostEqual(loaded.pressure.rows[0].Re, 1.447e5)
              && almostEqual(loaded.pressure.rows[0].dpf_Pa, 73.2),
          QStringLiteral("round-trip /pressure 第 1 段字段一致（逐段 PressureResult）"));
    check(loaded.pressure.rows.size() == 2 && loaded.pressure.rows[1].seg == 2
              && almostEqual(loaded.pressure.rows[1].x_m, 3.0)
              && almostEqual(loaded.pressure.rows[1].p_abs_MPa, 4.0956)
              && almostEqual(loaded.pressure.rows[1].dp_MPa, 3.9943),
          QStringLiteral("round-trip /pressure 第 2 段字段一致"));
    check(almostEqual(loaded.pressure.p_ext_MPa, 0.101325) && loaded.pressure.cavitation == false
              && loaded.pressure.externalPressure == false
              && loaded.pressure.rowCavitation == (QVector<int>{ 0, 0 })
              && loaded.pressure.rowExternalPressure == (QVector<int>{ 0, 0 }),
          QStringLiteral("round-trip /pressure 属性与逐段标志一致"));

    check(loaded.result.jobName == QStringLiteral("DN500")
              && loaded.result.solverName == QStringLiteral("CalculiX")
              && loaded.result.solverVersion == QStringLiteral("2.24")
              && loaded.result.analysisType == QStringLiteral("Static")
              && loaded.result.finishedUtc == QStringLiteral("2026-12-22T08:00:00Z")
              && loaded.result.frdSha256 == QStringLiteral("0123456789abcdef")
              && almostEqual(loaded.result.maxSigmaEq_MPa, 99.94)
              && almostEqual(loaded.result.maxDeflection_mm, 0.0981)
              && loaded.result.conclusion == QStringLiteral("合格")
              && loaded.result.warnings.size() == 1
              && loaded.result.warnings[0] == QStringLiteral("薄壁假设（t/D=0.0197）"),
          QStringLiteral("round-trip /result 属性与告警清单一致"));
    check(loaded.result.displacement.size() == 24 && almostEqual(loaded.result.displacement[3], 0.002),
          QStringLiteral("round-trip /result step0/displacement 一致"));
    check(loaded.result.sigmaEq.size() == 8 && almostEqual(loaded.result.sigmaEq[0], 99.94)
              && loaded.result.sigmaTheta.size() == 8 && almostEqual(loaded.result.sigmaTheta[0], 99.94)
              && loaded.result.sigmaZ.size() == 8 && almostEqual(loaded.result.sigmaZ[7], 47.7),
          QStringLiteral("round-trip /result step0 应力数组一致"));
    check(loaded.result.linearizations.size() == 1
              && loaded.result.linearizations[0].id == QStringLiteral("path1")
              && loaded.result.linearizations[0].s_mm == (QVector<double>{ 0.0, 10.0 })
              && loaded.result.linearizations[0].sigma_m_MPa == (QVector<double>{ 60.0, 58.0 })
              && loaded.result.linearizations[0].sigma_b_MPa == (QVector<double>{ 40.0, 38.0 }),
          QStringLiteral("round-trip /result step0/linearization/path1 一致"));

    // ---------- 3. 可选字段为空（无 fittings / 无压力行 / 未求解） ----------
    ProjectData minimal;
    minimal.geometry.D_mm = 508.0;
    minimal.geometry.t_mm = 10.0;
    minimal.geometry.L_mm = 3000.0;
    minimal.mesh.h_mm = 5.0;
    minimal.mesh.radialLayers = 3;
    minimal.material.name = QStringLiteral("20#");
    minimal.material.E_MPa = 2.1e5;
    minimal.material.nu = 0.3;
    minimal.fluidCase.mu_Pa_s = 1.002e-3;
    minimal.fluidCase.p_ext_MPa = 0.101325;
    minimal.result.jobName = QStringLiteral("minimal");

    const QString h5Min = base + QStringLiteral("/minimal_project.h5");
    ProjectIoResult rMinSave = PVProjectIO::save(minimal, h5Min);
    check(rMinSave.ok(), QStringLiteral("空可选字段工程可保存（无 fittings/压力行/结果数组）"));
    ProjectData minLoaded;
    ProjectIoResult rMinLoad = PVProjectIO::load(h5Min, &minLoaded);
    check(rMinLoad.ok(), QStringLiteral("空可选字段工程可读取"));
    check(minLoaded.geometry.segments.size() == 1
              && almostEqual(minLoaded.geometry.segments[0].D_mm, 508.0)
              && minLoaded.geometry.fittings.isEmpty(),
          QStringLiteral("属性 D/t/L 缺失 segments 时自动补单段、fittings 为空"));
    check(minLoaded.pressure.rows.isEmpty() && minLoaded.result.sigmaEq.isEmpty()
              && minLoaded.result.linearizations.isEmpty(),
          QStringLiteral("无压力行/未求解/无线性化时读回为空"));

    // ---------- 4. 缺组 → PV-E012 ----------
    const QString partialPath = base + QStringLiteral("/partial_project.h5");
    {
        H5::H5File file(partialPath.toUtf8().constData(), H5F_ACC_TRUNC);
        H5::Group g = file.createGroup("geometry");
        H5::StrType unitType(H5::PredType::C_S1, 64);
        H5::StrType verType(H5::PredType::C_S1, 32);
        H5::DataSpace scalar(H5S_SCALAR);
        char unit[64] = "mm";
        char ver[32] = "1.0";
        g.createAttribute("unit", unitType, scalar).write(unitType, unit);
        g.createAttribute("version", verType, scalar).write(verType, ver);
        double d = 508.0;
        g.createAttribute("D_mm", H5::PredType::NATIVE_DOUBLE, scalar)
            .write(H5::PredType::NATIVE_DOUBLE, &d);
        g.createAttribute("t_mm", H5::PredType::NATIVE_DOUBLE, scalar)
            .write(H5::PredType::NATIVE_DOUBLE, &d);
        g.createAttribute("L_mm", H5::PredType::NATIVE_DOUBLE, scalar)
            .write(H5::PredType::NATIVE_DOUBLE, &d);
        file.close();
    }
    ProjectData partialData;
    ProjectIoResult partialRes = PVProjectIO::load(partialPath, &partialData);
    check(hasError(partialRes, ProjectError::Incompatible),
          QStringLiteral("缺组工程返回 PV-E012（不兼容/结构缺失）"));
    check(partialRes.codeString() == QStringLiteral("PV-E012")
              && partialRes.message.contains(QStringLiteral("/mesh"))
              && partialRes.message.contains(QStringLiteral("/result")),
          QStringLiteral("缺组提示列出缺失的组 /mesh、/result"));

    // ---------- 5. 版本不兼容 → PV-E012 ----------
    const QString badVerPath = base + QStringLiteral("/bad_version_project.h5");
    {
        ProjectIoResult s = PVProjectIO::save(sample, badVerPath);
        check(s.ok(), QStringLiteral("版本测试文件保存成功"));
        H5::H5File file(badVerPath.toUtf8().constData(), H5F_ACC_RDWR);
        H5::Group g = file.openGroup("geometry");
        H5Adelete(g.getId(), "version");
        H5::StrType verType(H5::PredType::C_S1, 32);
        verType.setCset(H5T_CSET_UTF8);
        H5::DataSpace scalar(H5S_SCALAR);
        char ver[32] = "2.0";
        g.createAttribute("version", verType, scalar).write(verType, ver);
        file.close();
    }
    ProjectData badVerData;
    ProjectIoResult badVerRes = PVProjectIO::load(badVerPath, &badVerData);
    check(hasError(badVerRes, ProjectError::Incompatible),
          QStringLiteral("version=2.0 不兼容返回 PV-E012"));
    check(badVerRes.message.contains(QStringLiteral("版本不兼容"))
              && badVerRes.message.contains(QStringLiteral("/geometry")),
          QStringLiteral("版本不兼容提示指明 /geometry"));

    // ---------- 6. 缺 version 属性 → PV-E012 ----------
    const QString noVerPath = base + QStringLiteral("/no_version_project.h5");
    {
        ProjectIoResult s = PVProjectIO::save(sample, noVerPath);
        check(s.ok(), QStringLiteral("缺 version 测试文件保存成功"));
        H5::H5File file(noVerPath.toUtf8().constData(), H5F_ACC_RDWR);
        H5::Group g = file.openGroup("mesh");
        H5Adelete(g.getId(), "version");
        file.close();
    }
    ProjectData noVerData;
    ProjectIoResult noVerRes = PVProjectIO::load(noVerPath, &noVerData);
    check(hasError(noVerRes, ProjectError::Incompatible)
              && noVerRes.message.contains(QStringLiteral("缺少 version")),
          QStringLiteral("/mesh 缺 version 属性返回 PV-E012 并提示"));

    // ---------- 7. 读写失败 → PV-E011 ----------
    ProjectData dummy;
    ProjectIoResult noFileRes = PVProjectIO::load(base + QStringLiteral("/not_exist.h5"), &dummy);
    check(hasError(noFileRes, ProjectError::ReadWriteFailed) && noFileRes.codeString() == QStringLiteral("PV-E011"),
          QStringLiteral("读取不存在的文件返回 PV-E011"));

    const QString textFile = base + QStringLiteral("/not_hdf5.h5");
    {
        QFile f(textFile);
        f.open(QIODevice::WriteOnly);
        f.write("this is not hdf5");
        f.close();
    }
    ProjectIoResult badH5Res = PVProjectIO::load(textFile, &dummy);
    check(hasError(badH5Res, ProjectError::ReadWriteFailed),
          QStringLiteral("读取非 HDF5 文件返回 PV-E011"));

    const QString blocker = base + QStringLiteral("/blocker");
    {
        QFile f(blocker);
        f.open(QIODevice::WriteOnly);
        f.write("x");
        f.close();
    }
    ProjectIoResult badSaveRes = PVProjectIO::save(sample, blocker + QStringLiteral("/sub/out.h5"));
    check(hasError(badSaveRes, ProjectError::ReadWriteFailed) && badSaveRes.codeString() == QStringLiteral("PV-E011"),
          QStringLiteral("目录不可创建时保存返回 PV-E011"));

    // ---------- 8. CSV 导出（pressure_<job>.csv / result_<job>.csv） ----------
    const QString pressureCsv = base + QStringLiteral("/pressure_DN500.csv");
    QString err;
    bool csvOk = PVReportWriter::writePressureCsv(loaded.pressure, pressureCsv, &err);
    check(csvOk, QStringLiteral("pressure_<job>.csv 导出成功"));
    const QByteArray pBytes = readAll(pressureCsv);
    check(pBytes.startsWith("\xEF\xBB\xBF"), QStringLiteral("pressure CSV 为 UTF-8 带 BOM"));
    const QString pText = QString::fromUtf8(pBytes.mid(3));
    const QStringList pLines = pText.split(QLatin1Char('\n'), QString::SkipEmptyParts);
    check(pLines.size() == 3, QStringLiteral("pressure CSV 含 1 行表头 + 2 行数据"));
    check(pLines.size() > 0
              && pLines[0]
                     == QStringLiteral(
                         "seg,x_m,z_m,v_mps,Re,lambda,dpf_Pa,dpm_Pa,p_abs_MPa,p_g_MPa,dp_MPa"),
          QStringLiteral("pressure CSV 表头与 §4.3 完全一致"));
    check(pLines.size() > 2 && pLines[1].startsWith(QStringLiteral("1,0,0,0.297"))
              && pLines[1].contains(QStringLiteral("4.0958")),
          QStringLiteral("pressure CSV 第 1 段数值与 %.6g 格式一致"));
    check(pLines.size() > 2 && pLines[2].startsWith(QStringLiteral("2,3,0"))
              && pLines[2].contains(QStringLiteral("3.9943")),
          QStringLiteral("pressure CSV 第 2 段数值正确"));

    const QString emptyPressureCsv = base + QStringLiteral("/pressure_empty.csv");
    PressureData emptyPressure;
    check(PVReportWriter::writePressureCsv(emptyPressure, emptyPressureCsv, &err),
          QStringLiteral("无压力数据也能导出 pressure CSV"));
    const QString pEmptyText = QString::fromUtf8(readAll(emptyPressureCsv).mid(3));
    check(pEmptyText.trimmed()
              == QStringLiteral(
                  "seg,x_m,z_m,v_mps,Re,lambda,dpf_Pa,dpm_Pa,p_abs_MPa,p_g_MPa,dp_MPa"),
          QStringLiteral("无数据时 pressure CSV 仅输出表头"));

    const QString resultCsv = base + QStringLiteral("/result_DN500.csv");
    check(PVReportWriter::writeResultCsv(loaded, resultCsv, &err),
          QStringLiteral("result_<job>.csv 导出成功"));
    const QByteArray rBytes = readAll(resultCsv);
    check(rBytes.startsWith("\xEF\xBB\xBF"), QStringLiteral("result CSV 为 UTF-8 带 BOM"));
    const QStringList rLines = QString::fromUtf8(rBytes.mid(3))
                                   .split(QLatin1Char('\n'), QString::SkipEmptyParts);
    check(rLines.size() == 9, QStringLiteral("result CSV 含 1 行表头 + 8 行节点数据"));
    check(rLines.size() > 0
              && rLines[0]
                     == QStringLiteral(
                         "node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_theta_status,sigma_z_MPa,sigma_eq_MPa,sigma_1_MPa,sigma_2_MPa,sigma_3_MPa,RF_x_N,RF_y_N,RF_z_N"),
          QStringLiteral("result CSV 表头与接口规范 v0.8 完全一致"));
    check(rLines.size() > 1
              && rLines[1] == QStringLiteral("1,0,0,0,0.001,0,0,99.94,available,47,99.94,0,0,0,0,0,0"),
          QStringLiteral("result CSV 第 1 节点坐标/位移/应力/适用性状态正确"));

    // ---------- 9. 校核报告导出 ----------
    const QString reportMd = base + QStringLiteral("/DN500_report.md");
    check(PVReportWriter::writeReport(loaded, QStringLiteral("DN500"), reportMd, &err),
          QStringLiteral("<job>_report.md 导出成功"));
    const QString mdText = QString::fromUtf8(readAll(reportMd));
    check(mdText.contains(QStringLiteral("## 1. 基本信息"))
              && mdText.contains(QStringLiteral("## 2. 输入参数"))
              && mdText.contains(QStringLiteral("## 3. 流体压力计算"))
              && mdText.contains(QStringLiteral("## 4. 应力结果"))
              && mdText.contains(QStringLiteral("## 5. 规范校核结论"))
              && mdText.contains(QStringLiteral("## 6. 告警清单"))
              && mdText.contains(QStringLiteral("## 7. 导出文件清单")),
          QStringLiteral("报告 v2.0 含规范规定的七个章节"));
    check(mdText.contains(QStringLiteral("**合格**")) && mdText.contains(QStringLiteral("ASME B31.3"))
              && mdText.contains(QStringLiteral("pressure_DN500.csv")),
          QStringLiteral("报告含校核结论、许用应力依据与压力表来源"));
    check(mdText.contains(QStringLiteral("PV-E009")) == false
              && mdText.contains(QStringLiteral("薄壁假设")),
          QStringLiteral("无汽蚀时不出现 PV-E009，告警清单带求解告警"));
    check(mdText.contains(QStringLiteral("压力来源：泵扬程 H = 407.00 m"))
              && !mdText.contains(QStringLiteral("pump_head_H =")),
          QStringLiteral("报告压力来源按界面中文描述输出，不拼接内部枚举键"));
    check(mdText.contains(QStringLiteral("| 报告版本 | 2.0 |"))
              && mdText.contains(QStringLiteral("## 7. 导出文件清单")),
          QStringLiteral("报告 v2.0 标注版本号并含导出文件清单"));
    check(mdText.contains(QStringLiteral("### 4.3 网格质量"))
              && mdText.contains(QStringLiteral("| 质量判定 | **通过** |")),
          QStringLiteral("报告 v2.0 含网格质量表与质量判定"));
    check(mdText.contains(QStringLiteral("许用应力利用率"))
              && mdText.contains(QStringLiteral("η = 72.95%")),
          QStringLiteral("报告 v2.0 给出许用应力利用率 η = σ_eq,max/[σ]"));
    check(mdText.contains(QStringLiteral("不适用（弯管/三通不定义直管环向应力）"))
              && mdText.contains(QStringLiteral("### 4.4 约束反力"))
              && mdText.contains(QStringLiteral("RF_z | —")),
          QStringLiteral("非直管 σ_θ 标不适用，无 RF 结果时约束反力表输出占位"));

    // ---------- 9.1 B-017 / B-021：支座反力、主应力、适用性标记与分类利用率 ----------
    ProjectData rich = loaded;
    rich.result.hoopStressApplicable = false;
    rich.result.reactionForce.clear();
    rich.result.sigma1.clear();
    rich.result.sigma2.clear();
    rich.result.sigma3.clear();
    for (int i = 0; i < 8; ++i) {
        rich.result.reactionForce << 100.0 + i << -20.0 << 45.0;
        rich.result.sigma1 << 110.0 + i;
        rich.result.sigma2 << 0.0;
        rich.result.sigma3 << -30.0;
    }
    rich.result.membraneBendingAvailable = true;
    rich.result.linearizationSections = 12;
    rich.result.maxMembrane_MPa = 60.0;
    rich.result.maxMembraneBending_MPa = 120.0;

    const QString richCsv = base + QStringLiteral("/rich_result.csv");
    check(PVReportWriter::writeResultCsv(rich, richCsv, &err), QStringLiteral("带反力/主应力的结果 CSV 导出成功"));
    const QStringList richLines = QString::fromUtf8(readAll(richCsv).mid(3))
                                      .split(QLatin1Char('\n'), QString::SkipEmptyParts);
    check(richLines.size() == 9
              && richLines[0].contains(QStringLiteral("sigma_theta_status"))
              && richLines[1].contains(QStringLiteral("not_applicable"))
              && richLines[1].endsWith(QStringLiteral(",110,0,-30,100,-20,45")),
          QStringLiteral("结果 CSV 写 sigma_theta_status=not_applicable 与主应力/反力列"));

    const QString richMdPath = base + QStringLiteral("/rich_report.md");
    check(PVReportWriter::writeReport(rich, QStringLiteral("rich"), richMdPath, &err),
          QStringLiteral("带反力/分类的结果报告导出成功"));
    const QString richMd = QString::fromUtf8(readAll(richMdPath));
    check(richMd.contains(QStringLiteral("| RF_x | 107 |"))
              && richMd.contains(QStringLiteral("| RF_y | 20 |"))
              && richMd.contains(QStringLiteral("| RF_z | 45 |"))
              && richMd.contains(QStringLiteral("| σ1 最大值 | 117 MPa |")),
          QStringLiteral("报告 §4.1/§4.4 输出版主应力与支座反力"));
    check(richMd.contains(QStringLiteral("σ_m = 60.00 MPa"))
              && richMd.contains(QStringLiteral("η_m = 43.80%"))
              && richMd.contains(QStringLiteral("σ_m + σ_b = 120.00 MPa"))
              && richMd.contains(QStringLiteral("η_m+b = 58.39%"))
              && richMd.contains(QStringLiteral("共 12 个截面"))
              && richMd.contains(QStringLiteral("| 薄膜+弯曲应力分类 |"))
              && richMd.contains(QStringLiteral("通过")),
          QStringLiteral("报告 §5 输出薄膜+弯曲分类利用率与通过判定"));

    const QString richH5 = base + QStringLiteral("/rich_project.h5");
    check(PVProjectIO::save(rich, richH5).ok(), QStringLiteral("带反力/适用性标记工程保存成功"));
    ProjectData richLoaded;
    const ProjectIoResult richRes = PVProjectIO::load(richH5, &richLoaded);
    check(richRes.ok() && richLoaded.result.hoopStressApplicable == false
              && richLoaded.result.membraneBendingAvailable == true
              && richLoaded.result.linearizationSections == 12
              && almostEqual(richLoaded.result.maxMembrane_MPa, 60.0)
              && almostEqual(richLoaded.result.maxMembraneBending_MPa, 120.0)
              && richLoaded.result.sigma1.size() == 8
              && richLoaded.result.reactionForce.size() == 24,
          QStringLiteral("HDF5 往返保留适用性标记、线性化分类汇总、主应力与反力"));

    // 出口接外部环境：不得打印内部键与无效的默认 sourceValue（B-024）
    ProjectData outletData = loaded;
    outletData.fluidCase.sourceType = QStringLiteral("outlet_to_ambient");
    outletData.fluidCase.sourceValue = 408.0;
    const QString outletReport = base + QStringLiteral("/outlet_report.md");
    check(PVReportWriter::writeReport(outletData, QStringLiteral("outlet"), outletReport, &err),
          QStringLiteral("出口接外部环境工况报告导出成功"));
    const QString outletMd = QString::fromUtf8(readAll(outletReport));
    check(outletMd.contains(QStringLiteral("压力来源：出口通外部环境（出口表压为 0）"))
              && !outletMd.contains(QStringLiteral("outlet_to_ambient")),
          QStringLiteral("出口接外部环境压力来源不显示内部键与无效数值 408"));

    // ---------- 10. 未求解/空数据报告不崩溃 ----------
    const QString minReport = base + QStringLiteral("/minimal_report.md");
    check(PVReportWriter::writeReport(minLoaded, QStringLiteral("minimal"), minReport, &err),
          QStringLiteral("未求解工程也能生成报告（显示“尚未求解”）"));
    const QString minMd = QString::fromUtf8(readAll(minReport));
    check(minMd.contains(QStringLiteral("尚未求解")), QStringLiteral("未求解报告含占位说明"));

    printLine(QStringLiteral("TOTAL  PASS=%1  FAIL=%2").arg(g_pass).arg(g_fail));
    return g_fail == 0 ? 0 : 1;
}
