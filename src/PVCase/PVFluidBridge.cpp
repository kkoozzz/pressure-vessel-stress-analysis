#include "PVFluidBridge.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QList>
#include <QPair>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStringList>

#include <algorithm>
#include <cmath>

#ifndef PV_SUITE_SOURCE_DIR
#define PV_SUITE_SOURCE_DIR ""
#endif

namespace PV {

namespace {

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
    // 介质名 → 5 号液体库 liquid_id。表驱动：界面下拉 5 种（水/海水/柴油/原油/乙二醇）
    // 之外，液体库里已有的液压油/汽油/导热油也一并收录；新增介质只改这张表。
    static const QList<QPair<QString, QString>> kMediaNames = {
        {QStringLiteral("水"), QStringLiteral("water")},
        {QStringLiteral("淡水"), QStringLiteral("water")},
        {QStringLiteral("海水"), QStringLiteral("seawater")},
        {QStringLiteral("柴油"), QStringLiteral("diesel_0")},
        {QStringLiteral("原油"), QStringLiteral("crude_oil")},
        {QStringLiteral("乙二醇"), QStringLiteral("glycol_50")},
        {QStringLiteral("液压油"), QStringLiteral("hydraulic_oil_hl46")},
        {QStringLiteral("汽油"), QStringLiteral("gasoline_92")},
        {QStringLiteral("导热油"), QStringLiteral("heat_transfer_oil")},
    };
    for (const auto &item : kMediaNames) {
        if (mediumName == item.first)
            return item.second;
    }
    // 兼容直接传 liquid_id 的调用（脚本/测试）；仅接受液体库中存在的 8 个 id
    static const QStringList kLiquidIds = {
        QStringLiteral("water"), QStringLiteral("seawater"), QStringLiteral("diesel_0"),
        QStringLiteral("crude_oil"), QStringLiteral("glycol_50"),
        QStringLiteral("hydraulic_oil_hl46"), QStringLiteral("gasoline_92"),
        QStringLiteral("heat_transfer_oil"),
    };
    if (kLiquidIds.contains(mediumName))
        return mediumName;
    return QString();
}

FluidBackendResult computeFluidPressure(const PipeGeometry &geometry,
                                        const FluidCaseInput &fluid)
{
    FluidBackendResult out;
    const QString liquidId = fluidLiquidIdForMedium(fluid.medium);
    const double Di = geometry.D - 2.0 * geometry.t;

    // 介质不在 5 号液体库时回退界面预览，保持原有可用性并显式标注。
    if (liquidId.isEmpty()) {
        out.preview = PreviewFluidCalculator::compute(geometry, fluid);
        out.ok = out.preview.computed;
        out.official = false;
        if (!out.ok)
            out.error = out.preview.blockingError;
        else
            out.preview.warnings << QStringLiteral(
                "5 号 PVFluid 液体库无“%1”物性数据，当前结果为 2 号界面预览算法")
                .arg(fluid.medium);
        return out;
    }

    QJsonObject in;
    in.insert(QStringLiteral("case_id"), QStringLiteral("UI-CASE"));
    in.insert(QStringLiteral("liquid_id"), liquidId);
    in.insert(QStringLiteral("temperature_c"), fluid.temperatureC);
    in.insert(QStringLiteral("diameter_mm"), Di);
    in.insert(QStringLiteral("length_m"), geometry.L / 1000.0);
    in.insert(QStringLiteral("flow_m3_h"), fluid.Q);
    in.insert(QStringLiteral("roughness_mm"), fluid.roughnessMm);
    in.insert(QStringLiteral("delta_z_m"), fluid.deltaZ);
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
    return out;
}

} // namespace PV
