#include "PVProjectExport.h"

#include "PVProjectIO.h"
#include "PVReportWriter.h"

#include <QDateTime>
#include <QDir>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

namespace PVApp {

namespace {

QString jsonString(const QJsonObject &o, const QString &key, const QString &fallback = QString())
{
    const QJsonValue v = o.value(key);
    return v.isString() ? v.toString() : fallback;
}

double jsonDouble(const QJsonObject &o, const QString &key, double fallback = 0.0)
{
    const QJsonValue v = o.value(key);
    return v.isDouble() ? v.toDouble() : fallback;
}

} // namespace

ExportOutcome exportProject(const ExportRequest &req)
{
    ExportOutcome out;
    if (req.outputDir.trimmed().isEmpty()) {
        out.error = QStringLiteral("未指定导出目录");
        return out;
    }
    if (!QDir().mkpath(req.outputDir)) {
        out.error = QStringLiteral("无法创建导出目录：%1").arg(req.outputDir);
        return out;
    }

    PVProj::ProjectData d;

    // /geometry
    d.geometry.D_mm = req.D_mm;
    d.geometry.t_mm = req.t_mm;
    d.geometry.L_mm = req.L_mm;
    PVProj::SegmentRow seg;
    seg.D_mm = req.D_mm;
    seg.t_mm = req.t_mm;
    seg.L_mm = req.L_mm;
    seg.z_mm = 0.0;
    d.geometry.segments.append(seg);
    if (req.hasBend) {
        const int nBend = qBound(1, req.bendCount, 3);
        for (int i = 0; i < nBend; ++i) {
            PVProj::FittingRow fit;
            fit.type = QStringLiteral("elbow");
            fit.angleDeg = req.bendAngleDeg;
            fit.Rb_mm = req.bendRb_mm;
            fit.zeta = req.elbowZeta;
            d.geometry.fittings.append(fit);
        }
    }
    if (req.hasBranch) {
        PVProj::FittingRow tee;
        tee.type = QStringLiteral("tee");
        tee.angleDeg = 90.0;
        tee.Rb_mm = 0.0;
        tee.zeta = req.otherZeta;
        d.geometry.fittings.append(tee);
    }

    // /mesh
    d.mesh.h_mm = req.mesh.h_mm;
    d.mesh.radialLayers = req.mesh.radialLayers;
    d.mesh.elementType = req.mesh.elementType;
    d.mesh.nodesPerElement = req.mesh.nodesPerElement;
    d.mesh.nodes = req.mesh.nodes;
    d.mesh.nodeIds = req.mesh.nodeIds;
    d.mesh.elements = req.mesh.elements;
    d.mesh.elementIds = req.mesh.elementIds;
    d.mesh.innerFaces = req.mesh.innerFaces;
    d.mesh.endFaces = req.mesh.endFaces;
    d.mesh.quality.available = req.meshQualityAvailable;
    d.mesh.quality.passed = req.meshQualityPassed;
    d.mesh.quality.elementCount = req.meshQualityElementCount;
    d.mesh.quality.degenerate = req.meshQualityDegenerate;
    d.mesh.quality.minVolume = req.meshMinVolume;
    d.mesh.quality.maxAspectRatio = req.meshMaxAspectRatio;
    d.mesh.quality.maxSkewness = req.meshMaxSkewness;
    d.mesh.quality.minJacobian = req.meshMinJacobian;

    // /material
    d.material.name = req.materialName.isEmpty() ? QStringLiteral("自定义") : req.materialName;
    d.material.E_MPa = req.E_MPa;
    d.material.nu = req.nu;
    // 界面牌号表：304 不锈钢取 7.93e-9 t/mm^3，其余碳钢/低合金钢及自定义默认 7.85e-9
    d.material.density_t_mm3 = (req.materialName == QStringLiteral("304")) ? 7.93e-9 : 7.85e-9;
    d.material.allowable_MPa = req.allowable_MPa;
    d.material.allowableSource = req.allowableSource;

    // /fluidcase
    d.fluidCase.medium = req.medium;
    d.fluidCase.T = req.T;
    d.fluidCase.rho_kg_m3 = req.rho_kg_m3;
    d.fluidCase.mu_Pa_s = req.mu_Pa_s;
    d.fluidCase.pv_kPa = req.pv_kPa;
    d.fluidCase.p_ext_MPa = req.p_ext_MPa;
    d.fluidCase.Q_m3_h = req.Q_m3_h;
    d.fluidCase.v_m_s = req.v_m_s;
    d.fluidCase.sourceType = req.sourceType;
    d.fluidCase.sourceValue = req.sourceValue;
    d.fluidCase.Re = req.Re;
    d.fluidCase.regime = req.regime;
    d.fluidCase.lambda = req.lambda;
    d.fluidCase.delta_pf_Pa = req.delta_pf_Pa;
    d.fluidCase.delta_pm_Pa = req.delta_pm_Pa;
    d.fluidCase.delta_p_total_Pa = req.delta_p_total_Pa;
    d.fluidCase.cavitation = req.cavitation;
    d.fluidCase.externalPressure = req.externalPressure;
    d.fluidCase.cavitation_margin_MPa = req.cavitation_margin_MPa;
    d.fluidCase.p_abs_min_MPa = req.p_abs_min_MPa;
    d.fluidCase.p_min_location_m = req.p_min_location_m;

    // /pressure
    d.pressure.p_ext_MPa = req.p_ext_MPa;
    d.pressure.cavitation = req.cavitation;
    d.pressure.externalPressure = req.externalPressure;
    for (const ExportPressureRow &row : req.pressureRows) {
        PVProj::PressureRow pr;
        pr.seg = row.seg;
        pr.x_m = row.x_m;
        pr.z_m = row.z_m;
        pr.v_mps = row.v_mps > 0.0 ? row.v_mps : req.v_m_s;
        pr.Re = row.Re > 0.0 ? row.Re : req.Re;
        pr.lambda = row.lambda > 0.0 ? row.lambda : req.lambda;
        pr.dpf_Pa = row.dpf_Pa;
        pr.dpm_Pa = row.dpm_Pa;
        pr.p_abs_MPa = row.p_abs_MPa;
        pr.p_g_MPa = row.p_g_MPa;
        pr.dp_MPa = row.dp_MPa;
        d.pressure.rows.append(pr);
        d.pressure.rowCavitation.append(req.cavitation ? 1 : 0);
        d.pressure.rowExternalPressure.append(req.externalPressure ? 1 : 0);
    }

    // /result：按 /mesh/node_ids 顺序摆放
    d.result.jobName = req.jobName;
    d.result.solverName = QStringLiteral("CalculiX");
    d.result.solverVersion = req.solverVersion;
    d.result.analysisType = req.analysisType;
    d.result.finishedUtc = req.finishedUtc.isEmpty()
                               ? QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ssZ"))
                               : req.finishedUtc;
    d.result.maxSigmaEq_MPa = req.maxSigmaEq_MPa;
    d.result.maxDeflection_mm = req.maxDeflection_mm;
    d.result.conclusion = req.conclusion;
    d.result.warnings = req.warnings;
    d.result.hoopStressApplicable = req.hoopStressApplicable;
    d.result.membraneBendingAvailable = req.membraneBendingAvailable;
    d.result.linearizationSections = req.linearizationSections;
    d.result.maxMembrane_MPa = req.maxMembrane_MPa;
    d.result.maxMembraneBending_MPa = req.maxMembraneBending_MPa;

    QHash<int, ExportResultNode> byId;
    for (const ExportResultNode &n : req.resultNodes)
        byId.insert(n.nodeId, n);
    const int nNode = req.mesh.nodeIds.size();
    d.result.displacement.reserve(nNode * 3);
    d.result.sigmaEq.reserve(nNode);
    d.result.sigmaTheta.reserve(nNode);
    d.result.sigmaZ.reserve(nNode);
    d.result.sigma1.reserve(nNode);
    d.result.sigma2.reserve(nNode);
    d.result.sigma3.reserve(nNode);
    d.result.reactionForce.reserve(nNode * 3);
    bool anyPrincipal = false;
    bool anyReaction = false;
    for (int i = 0; i < nNode; ++i) {
        const int id = req.mesh.nodeIds.at(i);
        const ExportResultNode n = byId.value(id);
        d.result.displacement << n.ux << n.uy << n.uz;
        d.result.sigmaEq << n.sigmaEq;
        d.result.sigmaTheta << n.sigmaTheta;
        d.result.sigmaZ << n.sigmaZ;
        d.result.sigma1 << n.sigma1;
        d.result.sigma2 << n.sigma2;
        d.result.sigma3 << n.sigma3;
        d.result.reactionForce << n.rfx << n.rfy << n.rfz;
        anyPrincipal = anyPrincipal || n.sigma1 != 0.0 || n.sigma2 != 0.0 || n.sigma3 != 0.0;
        anyReaction = anyReaction || n.rfx != 0.0 || n.rfy != 0.0 || n.rfz != 0.0;
    }
    // 旧结果文件没有主应力/反力列时按“无该字段”写 HDF5，避免把 0 占位写成有效值
    if (!anyPrincipal) {
        d.result.sigma1.clear();
        d.result.sigma2.clear();
        d.result.sigma3.clear();
    }
    if (!anyReaction)
        d.result.reactionForce.clear();

    const QString base = QDir(req.outputDir).filePath(req.jobName);
    const QString h5Path = base + QStringLiteral("_project.h5");
    const QString pressureCsv = QDir(req.outputDir).filePath(QStringLiteral("pressure_%1.csv").arg(req.jobName));
    const QString resultCsv = QDir(req.outputDir).filePath(QStringLiteral("result_%1.csv").arg(req.jobName));
    const QString reportMd = QDir(req.outputDir).filePath(QStringLiteral("%1_report.md").arg(req.jobName));

    const PVProj::ProjectIoResult saved = PVProj::PVProjectIO::save(d, h5Path);
    if (!saved.ok()) {
        out.error = QStringLiteral("%1 %2").arg(saved.codeString(), saved.message);
        return out;
    }
    out.writtenFiles << h5Path;

    QString err;
    if (!PVProj::PVReportWriter::writePressureCsv(d.pressure, pressureCsv, &err)) {
        out.error = QStringLiteral("pressure CSV 导出失败：%1").arg(err);
        return out;
    }
    out.writtenFiles << pressureCsv;

    if (!PVProj::PVReportWriter::writeResultCsv(d, resultCsv, &err)) {
        out.error = QStringLiteral("result CSV 导出失败：%1").arg(err);
        return out;
    }
    out.writtenFiles << resultCsv;

    if (!PVProj::PVReportWriter::writeReport(d, req.jobName, reportMd, &err)) {
        out.error = QStringLiteral("校核报告导出失败：%1").arg(err);
        return out;
    }
    out.writtenFiles << reportMd;

    out.ok = true;
    return out;
}

} // namespace PVApp
