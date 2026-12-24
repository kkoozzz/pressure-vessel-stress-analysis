#include "PVFluidBridge.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QProcessEnvironment>

#include <algorithm>
#include <cmath>

#ifndef PV_SUITE_SOURCE_DIR
#define PV_SUITE_SOURCE_DIR ""
#endif

namespace PV {

namespace {

// 界面 FluidCaseInput 暂无介质温度与管壁粗糙度输入项：介质物性表（PVUiTypes.h）按 20 ℃ 取值，
// 粗糙度沿用接口规范默认 0.045 mm。二者必须与物性表口径一致，集中在此声明，避免散落魔数。
constexpr double kDefaultTemperatureC = 20.0;
constexpr double kDefaultRoughnessMm = 0.045;

QString resolvePythonExecutable()
{
    const QString env = qEnvironmentVariable("PV_PYTHON_EXECUTABLE");
    if (!env.isEmpty())
        return env;
    const QString bundled = QDir(QCoreApplication::applicationDirPath())
                                .filePath(QStringLiteral("runtime/Python/python.exe"));
    if (QFileInfo::exists(bundled))
        return QDir::cleanPath(bundled);
    return QStringLiteral("python");
}

QString resolveBridgeScript()
{
    const QString env = qEnvironmentVariable("PV_FLUID_BRIDGE");
    if (!env.isEmpty())
        return env;
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList rel = {
        QStringLiteral("runtime/PVFluid/pvfluid_bridge.py"),
        QStringLiteral("PVFluid/pvfluid_bridge.py"),
        QStringLiteral("../PVFluid/pvfluid_bridge.py"),
    };
    for (const QString &r : rel) {
        const QString p = QDir(appDir).filePath(r);
        if (QFileInfo::exists(p))
            return QDir::cleanPath(p);
    }
    return QDir::cleanPath(QStringLiteral(PV_SUITE_SOURCE_DIR "/PVFluid/pvfluid_bridge.py"));
}

} // namespace

QString fluidLiquidIdForMedium(const QString &mediumName)
{
    // 界面介质名 → 5 号液体库 liquid_id。界面下拉当前只有 水/海水/柴油/原油/乙二醇 五项，
    // 其中海水、原油在液体库中暂无物性数据（B-009），故意不映射，由调用方回退到界面预览；
    // 液压油/汽油/导热油已在液体库中，先建好映射，界面补选项后即可直接走正式计算。
    struct Entry {
        const char *name;
        const char *id;
    };
    static const Entry table[] = {
        {"水", "water"},
        {"淡水", "water"},
        {"柴油", "diesel_0"},
        {"乙二醇", "glycol_50"},
        {"液压油", "hydraulic_oil_hl46"},
        {"汽油", "gasoline_92"},
        {"导热油", "heat_transfer_oil"},
    };
    for (const Entry &e : table) {
        if (mediumName == QString::fromUtf8(e.name))
            return QString::fromUtf8(e.id);
    }
    // 也接受直接传入液体库 id（如 "water"），便于联调脚本/测试绕过中文介质名。
    static const char *const ids[] = {
        "water", "glycol_50", "hydraulic_oil_hl46", "diesel_0", "gasoline_92", "heat_transfer_oil",
    };
    for (const char *id : ids) {
        if (mediumName == QString::fromUtf8(id))
            return mediumName;
    }
    return QString();
}

FluidBackendResult computeFluidPressure(const PipeGeometry &geometry,
                                        const FluidCaseInput &fluid)
{
    FluidBackendResult out;
    const QString liquidId = fluidLiquidIdForMedium(fluid.medium);
    const double Di = geometry.D - 2.0 * geometry.t;

    // 介质不在 5 号液体库（海水/原油）时回退界面预览，保持原有可用性并显式标注。
    if (liquidId.isEmpty()) {
        out.preview = PreviewFluidCalculator::compute(geometry, fluid);
        out.ok = out.preview.computed;
        out.official = false;
        if (!out.ok)
            out.error = out.preview.blockingError;
        else
            out.preview.warnings << QStringLiteral(
                "5 号 PVFluid 液体库无“%1”物性数据，当前结果为 2 号界面预览算法（B-009 跟踪）")
                .arg(fluid.medium);
        return out;
    }

    QJsonObject in;
    in.insert(QStringLiteral("case_id"), QStringLiteral("UI-CASE"));
    in.insert(QStringLiteral("liquid_id"), liquidId);
    in.insert(QStringLiteral("temperature_c"), kDefaultTemperatureC);
    in.insert(QStringLiteral("diameter_mm"), Di);
    in.insert(QStringLiteral("length_m"), geometry.L / 1000.0);
    in.insert(QStringLiteral("flow_m3_h"), fluid.Q);
    in.insert(QStringLiteral("roughness_mm"), kDefaultRoughnessMm);
    in.insert(QStringLiteral("p_ext_kpa"), fluid.pExtKPa);
    in.insert(QStringLiteral("zeta"), double(fluid.elbowCount) * fluid.elbowZeta + fluid.otherZeta);
    switch (fluid.sourceType) {
    case PressureSourceType::PumpHead:
        in.insert(QStringLiteral("source"), QStringLiteral("pump_head"));
        in.insert(QStringLiteral("pump_head_m"), fluid.sourceValue);
        break;
    case PressureSourceType::TankLevel:
        in.insert(QStringLiteral("source"), QStringLiteral("tank_head"));
        in.insert(QStringLiteral("tank_head_m"), fluid.sourceValue);
        break;
    case PressureSourceType::InletPressure:
        in.insert(QStringLiteral("source"), QStringLiteral("inlet_pressure"));
        in.insert(QStringLiteral("inlet_pressure_mpa"), fluid.sourceValue);
        break;
    case PressureSourceType::OutletToAmbient:
        in.insert(QStringLiteral("source"), QStringLiteral("outlet_ambient"));
        break;
    }

    const QString script = resolveBridgeScript();
    auto fallbackToPreview = [&](const QString &reason) {
        FluidBackendResult fb;
        fb.preview = PreviewFluidCalculator::compute(geometry, fluid);
        fb.ok = fb.preview.computed;
        fb.official = false;
        if (!fb.ok) {
            fb.error = fb.preview.blockingError.isEmpty() ? reason : fb.preview.blockingError;
        } else {
            fb.preview.warnings << QStringLiteral(
                "5 号 PVFluid Python 后端不可用，当前为 2 号界面预览算法（%1）").arg(reason);
        }
        return fb;
    };
    if (!QFileInfo::exists(script))
        return fallbackToPreview(QStringLiteral("找不到 PVFluid 桥接脚本：%1").arg(script));

    QProcess proc;
    proc.setProcessChannelMode(QProcess::SeparateChannels);
    proc.start(resolvePythonExecutable(), {QStringLiteral("-X"), QStringLiteral("utf8"), script});
    if (!proc.waitForStarted(5000))
        return fallbackToPreview(QStringLiteral("无法启动 Python（%1）：%2")
                                     .arg(resolvePythonExecutable(), proc.errorString()));
    proc.write(QJsonDocument(in).toJson(QJsonDocument::Compact));
    proc.closeWriteChannel();
    if (!proc.waitForFinished(20000)) {
        proc.kill();
        proc.waitForFinished(2000);
        return fallbackToPreview(QStringLiteral("PVFluid 计算超时（20 s）"));
    }

    const QByteArray stdoutData = proc.readAllStandardOutput().trimmed();
    const QByteArray stderrData = proc.readAllStandardError().trimmed();
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(stdoutData, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        return fallbackToPreview(QStringLiteral("PVFluid 输出无法解析（exit=%1）：%2 %3")
                                     .arg(proc.exitCode())
                                     .arg(QString::fromUtf8(stdoutData.left(200)),
                                          QString::fromUtf8(stderrData.left(200))));
    }
    const QJsonObject root = doc.object();
    if (!root.value(QStringLiteral("ok")).toBool()) {
        out.error = root.value(QStringLiteral("error")).toString(QStringLiteral("PVFluid 计算失败"));
        return out;
    }

    const QJsonObject r = root.value(QStringLiteral("result")).toObject();
    out.raw = r;
    out.official = true;
    out.ok = true;

    FluidPreviewResult &p = out.preview;
    p.computed = true;
    p.Di = r.value(QStringLiteral("diameter_mm")).toDouble();
    p.v = r.value(QStringLiteral("velocity_m_s")).toDouble();
    p.Re = r.value(QStringLiteral("reynolds")).toDouble();
    p.lambda = r.value(QStringLiteral("friction_factor")).toDouble();
    p.regime = r.value(QStringLiteral("regime")).toString();
    p.dpF_MPa = r.value(QStringLiteral("friction_drop_mpa")).toDouble();
    p.dpM_MPa = r.value(QStringLiteral("local_drop_mpa")).toDouble();
    p.dpTotal_MPa = r.value(QStringLiteral("total_drop_mpa")).toDouble();
    p.pAbsIn = r.value(QStringLiteral("inlet_p_abs_mpa")).toDouble();
    p.pAbsOut = r.value(QStringLiteral("outlet_p_abs_mpa")).toDouble();
    p.pGaugeIn = r.value(QStringLiteral("inlet_dp_mpa")).toDouble();
    p.pGaugeOut = r.value(QStringLiteral("outlet_dp_mpa")).toDouble();

    const QJsonObject cav = r.value(QStringLiteral("cavitation")).toObject();
    p.pAbsMin = cav.value(QStringLiteral("p_abs_min_kpa")).toDouble() / 1000.0;
    p.cavitationMargin = (cav.value(QStringLiteral("p_abs_min_kpa")).toDouble()
                          - cav.value(QStringLiteral("threshold_kpa")).toDouble()) / 1000.0;
    const QJsonArray extNodes = r.value(QStringLiteral("external_pressure_nodes")).toArray();
    const QJsonArray rowArr = r.value(QStringLiteral("rows")).toArray();
    const double lengthM = r.value(QStringLiteral("length_m")).toDouble();
    // 5 号契约把 dp ≤ 0 都记为外压告警；但“出口接外部环境”工况下出口表压=0 是正常开口边界，
    // 并非管内负压/外压。仅当被标记的节点全部是出口端（x=总长、dp=0）时豁免该边界告警；
    // 若上游任意节点出现 dp<0 仍按 PV-E010 告警。
    bool onlyOpenOutletBoundary = fluid.sourceType == PressureSourceType::OutletToAmbient && !extNodes.isEmpty();
    if (onlyOpenOutletBoundary) {
        for (const QJsonValue &ev : extNodes) {
            const int nodeId = ev.toInt(-1);
            bool foundOutlet = false;
            for (const QJsonValue &rv : rowArr) {
                const QJsonObject ro = rv.toObject();
                if (ro.value(QStringLiteral("node")).toInt(-2) != nodeId)
                    continue;
                const double xm = ro.value(QStringLiteral("x_m")).toDouble();
                const double dp = ro.value(QStringLiteral("dp_mpa")).toDouble();
                if (std::fabs(xm - lengthM) <= 1e-6 * std::max(1.0, lengthM) && std::fabs(dp) <= 1e-12) {
                    foundOutlet = true;
                    break;
                }
            }
            if (!foundOutlet) {
                onlyOpenOutletBoundary = false;
                break;
            }
        }
    }
    p.externalPressureWarn = !extNodes.isEmpty() && !onlyOpenOutletBoundary;
    const QJsonArray codes = r.value(QStringLiteral("error_codes")).toArray();
    for (const QJsonValue &v : codes) {
        if (v.toString() == QStringLiteral("PV-E009"))
            p.cavitationRisk = true;
        if (v.toString() == QStringLiteral("PV-E010") && !onlyOpenOutletBoundary)
            p.externalPressureWarn = true;
    }
    const QJsonArray warns = r.value(QStringLiteral("warnings")).toArray();
    for (const QJsonValue &v : warns) {
        const QString text = v.toString();
        if (onlyOpenOutletBoundary && text.contains(QStringLiteral("PV-E010")))
            continue;
        p.warnings << text;
    }
    if (p.cavitationRisk && p.warnings.isEmpty())
        p.warnings << QStringLiteral("PV-E009 汽蚀校核不通过");
    // 界面的“出口相对入口高差 Δz”只在预览公式（PVFluidPreview）里计入 ρgΔz；PVFluid 求解器当前
    // 按水平管处理（PressureCase.z_m 仅记录、不参与压力计算），正式路径会静默忽略 Δz。此处显式
    // 告知，避免结果表显示的高差与正式结果口径不一致（求解器标高项待后续在 PVFluid 侧补齐）。
    if (std::fabs(fluid.deltaZ) > 1.0e-9) {
        p.warnings << QStringLiteral(
            "界面高差 Δz=%1 m 未参与 PVFluid 求解：正式结果按水平管（Δz=0）计算；"
            "如需计入高差，请把 Δz 从泵扬程/高位槽液位中扣除后重新计算")
            .arg(QString::number(fluid.deltaZ, 'f', 2));
    }
    return out;
}

} // namespace PV
