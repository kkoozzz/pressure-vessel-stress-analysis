#include "PVReportWriter.h"

#include <QDateTime>
#include <QSaveFile>
#include <QStringList>
#include <QtGlobal>
#include <algorithm>
#include <cmath>

namespace PVProj {

namespace {

QString fmt(double value)
{
    // 接口规范 §5.3：result_<job>.csv 按 %.6g 输出
    return QString::number(value, 'g', 6);
}

QString fixed(double value, int decimals)
{
    return QString::number(value, 'f', decimals);
}

// 压力来源：报告面向人阅读，内部枚举键（pump_head_H 等）译为与界面一致的描述；
// “出口通外部环境”不带无物理意义的 sourceValue（界面禁用该输入，默认 408 不得写入报告）。
QString pressureSourceText(const FluidCaseData &fc)
{
    if (fc.sourceType == QStringLiteral("pump_head_H"))
        return QStringLiteral("泵扬程 H = %1 m").arg(fixed(fc.sourceValue, 2));
    if (fc.sourceType == QStringLiteral("tank_level_h"))
        return QStringLiteral("高位槽液位差 h = %1 m").arg(fixed(fc.sourceValue, 2));
    if (fc.sourceType == QStringLiteral("inlet_pressure"))
        return QStringLiteral("系统入口表压 = %1 MPa").arg(fixed(fc.sourceValue, 4));
    if (fc.sourceType == QStringLiteral("outlet_to_ambient"))
        return QStringLiteral("出口通外部环境（出口表压为 0）");
    if (fc.sourceType.isEmpty())
        return QStringLiteral("未指定");
    return fc.sourceType;
}

bool writeTextFile(const QString &path, const QByteArray &content, QString *error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("无法写入文件 %1：%2").arg(path, file.errorString());
        return false;
    }
    if (file.write(content) != content.size() || !file.commit()) {
        if (error)
            *error = QStringLiteral("写入文件 %1 失败：%2").arg(path, file.errorString());
        return false;
    }
    return true;
}

} // namespace

bool PVReportWriter::writePressureCsv(const PressureData &pressure, const QString &csvPath,
                                      QString *error)
{
    QByteArray out("\xEF\xBB\xBF", 3);
    out.append("seg,x_m,z_m,v_mps,Re,lambda,dpf_Pa,dpm_Pa,p_abs_MPa,p_g_MPa,dp_MPa\n");
    for (const PressureRow &r : pressure.rows) {
        out.append(QByteArray::number(r.seg));
        out.append(',');
        out.append(fmt(r.x_m).toUtf8());
        out.append(',');
        out.append(fmt(r.z_m).toUtf8());
        out.append(',');
        out.append(fmt(r.v_mps).toUtf8());
        out.append(',');
        out.append(fmt(r.Re).toUtf8());
        out.append(',');
        out.append(fmt(r.lambda).toUtf8());
        out.append(',');
        out.append(fmt(r.dpf_Pa).toUtf8());
        out.append(',');
        out.append(fmt(r.dpm_Pa).toUtf8());
        out.append(',');
        out.append(fmt(r.p_abs_MPa).toUtf8());
        out.append(',');
        out.append(fmt(r.p_g_MPa).toUtf8());
        out.append(',');
        out.append(fmt(r.dp_MPa).toUtf8());
        out.append('\n');
    }
    return writeTextFile(csvPath, out, error);
}

bool PVReportWriter::writeResultCsv(const ProjectData &project, const QString &csvPath,
                                    QString *error)
{
    const MeshData &mesh = project.mesh;
    const ResultData &res = project.result;

    QByteArray out("\xEF\xBB\xBF", 3);
    out.append("node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_z_MPa,sigma_eq_MPa,sigma_1_MPa,sigma_2_MPa,sigma_3_MPa,RF_x_N,RF_y_N,RF_z_N\n");

    const int n = mesh.nodeIds.size();
    auto coord = [&mesh](int idx) { return idx >= 0 && idx < mesh.nodes.size() ? mesh.nodes.at(idx) : 0.0; };
    auto disp = [&res](int idx) {
        return idx >= 0 && idx < res.displacement.size() ? res.displacement.at(idx) : 0.0;
    };
    auto stress = [](const QVector<double> &v, int idx) {
        return idx >= 0 && idx < v.size() ? v.at(idx) : 0.0;
    };

    for (int i = 0; i < n; ++i) {
        out.append(QByteArray::number(mesh.nodeIds.at(i)));
        out.append(',');
        out.append(fmt(coord(i * 3 + 0)).toUtf8());
        out.append(',');
        out.append(fmt(coord(i * 3 + 1)).toUtf8());
        out.append(',');
        out.append(fmt(coord(i * 3 + 2)).toUtf8());
        out.append(',');
        out.append(fmt(disp(i * 3 + 0)).toUtf8());
        out.append(',');
        out.append(fmt(disp(i * 3 + 1)).toUtf8());
        out.append(',');
        out.append(fmt(disp(i * 3 + 2)).toUtf8());
        out.append(',');
        out.append(fmt(stress(res.sigmaTheta, i)).toUtf8());
        out.append(',');
        out.append(fmt(stress(res.sigmaZ, i)).toUtf8());
        out.append(',');
        out.append(fmt(stress(res.sigmaEq, i)).toUtf8());
        out.append(',');
        out.append(fmt(stress(res.sigma1, i)).toUtf8());
        out.append(',');
        out.append(fmt(stress(res.sigma2, i)).toUtf8());
        out.append(',');
        out.append(fmt(stress(res.sigma3, i)).toUtf8());
        out.append(',');
        out.append(fmt(stress(res.reactionForce, i * 3 + 0)).toUtf8());
        out.append(',');
        out.append(fmt(stress(res.reactionForce, i * 3 + 1)).toUtf8());
        out.append(',');
        out.append(fmt(stress(res.reactionForce, i * 3 + 2)).toUtf8());
        out.append('\n');
    }
    return writeTextFile(csvPath, out, error);
}

bool PVReportWriter::writeReport(const ProjectData &project, const QString &jobName,
                                 const QString &mdPath, QString *error)
{
    const GeometryData &geo = project.geometry;
    const MaterialData &mat = project.material;
    const FluidCaseData &fc = project.fluidCase;
    const PressureData &pr = project.pressure;
    const ResultData &res = project.result;

    QStringList md;
    md << QStringLiteral("# %1 压力管道应力校核报告").arg(jobName) << QString();

    // 1 基本信息
    md << QStringLiteral("## 1. 基本信息") << QString();
    md << QStringLiteral("| 项 | 内容 |") << QStringLiteral("|---|---|");
    md << QStringLiteral("| 工程名 | %1 |").arg(jobName);
    md << QStringLiteral("| 日期 | %1 |")
              .arg(res.finishedUtc.isEmpty() ? QDateTime::currentDateTimeUtc().toString(Qt::ISODate)
                                             : res.finishedUtc);
    md << QStringLiteral("| 软件 | PVProject v1.0（数据管理与报告模块） |");
    md << QStringLiteral("| 求解器 | %1 %2 |").arg(res.solverName, res.solverVersion);
    md << QStringLiteral("| 分析类型 | %1 |").arg(res.analysisType);
    md << QStringLiteral("| 报告版本 | 1.0 |");
    md << QString();

    // 2 输入参数
    md << QStringLiteral("## 2. 输入参数") << QString();
    md << QStringLiteral("### 2.1 几何（SEGMENT / FITTING）") << QString();
    md << QStringLiteral("| 段号 | D_mm | t_mm | L_mm | z_mm |") << QStringLiteral("|---|---|---|---|---|");
    if (geo.segments.isEmpty()) {
        md << QStringLiteral("| 1 | %1 | %2 | %3 | 0 |").arg(fmt(geo.D_mm), fmt(geo.t_mm), fmt(geo.L_mm));
    } else {
        for (int i = 0; i < geo.segments.size(); ++i) {
            const SegmentRow &s = geo.segments.at(i);
            md << QStringLiteral("| %1 | %2 | %3 | %4 | %5 |")
                      .arg(i + 1)
                      .arg(fmt(s.D_mm), fmt(s.t_mm), fmt(s.L_mm), fmt(s.z_mm));
        }
    }
    md << QString();
    if (!geo.fittings.isEmpty()) {
        md << QStringLiteral("| 管件 | type | angle_deg | Rb_mm | zeta |")
           << QStringLiteral("|---|---|---|---|---|");
        for (int i = 0; i < geo.fittings.size(); ++i) {
            const FittingRow &f = geo.fittings.at(i);
            md << QStringLiteral("| %1 | %2 | %3 | %4 | %5 |")
                      .arg(i + 1)
                      .arg(f.type, fmt(f.angleDeg), fmt(f.Rb_mm), fmt(f.zeta));
        }
        md << QString();
    }
    md << QStringLiteral("### 2.2 材料") << QString();
    md << QStringLiteral("| 材料 | E_MPa | nu | density_t_mm3 | [σ]_MPa | 依据 |")
       << QStringLiteral("|---|---|---|---|---|---|");
    md << QStringLiteral("| %1 | %2 | %3 | %4 | %5 | %6 |")
              .arg(mat.name, fmt(mat.E_MPa), fmt(mat.nu), fmt(mat.density_t_mm3),
                   fmt(mat.allowable_MPa), mat.allowableSource);
    md << QString();
    md << QStringLiteral("### 2.3 流体工况") << QString();
    md << QStringLiteral("- 介质：%1，温度 T = %2 ℃").arg(fc.medium, fmt(fc.T));
    md << QStringLiteral("- 流量 Q = %1 m³/h，流速 v = %2 m/s").arg(fmt(fc.Q_m3_h), fmt(fc.v_m_s));
    md << QStringLiteral("- 外部环境压力 p_ext = %1 MPa").arg(fmt(fc.p_ext_MPa));
    md << QStringLiteral("- 压力来源：%1").arg(pressureSourceText(fc));
    md << QString();

    // 3 流体压力计算
    md << QStringLiteral("## 3. 流体压力计算") << QString();
    md << QStringLiteral("- 雷诺数 Re = %1，流态 %2，阻力系数 λ = %3")
              .arg(fmt(fc.Re), fc.regime, fmt(fc.lambda));
    md << QStringLiteral("- 沿程损失 Δp_f = %1 Pa，局部损失 Δp_m = %2 Pa，总损失 %3 kPa（%4 Pa）")
              .arg(fmt(fc.delta_pf_Pa), fmt(fc.delta_pm_Pa),
                   fixed(fc.delta_p_total_Pa / 1000.0, 3), fmt(fc.delta_p_total_Pa));
    md << QStringLiteral("- 最低绝压 p_abs,min = %1 MPa（位置 x = %2 m）")
              .arg(fmt(fc.p_abs_min_MPa), fmt(fc.p_min_location_m));
    md << QStringLiteral("- 汽蚀判定：%1；汽蚀余量 %2 MPa")
              .arg(fc.cavitation ? QStringLiteral("存在汽蚀风险（PV-E009）") : QStringLiteral("无汽蚀风险"),
                   fmt(fc.cavitation_margin_MPa));
    md << QStringLiteral("- 外压/负净压：%1")
              .arg(fc.externalPressure ? QStringLiteral("存在（PV-E010）") : QStringLiteral("无"));
    md << QString();
    if (!pr.rows.isEmpty()) {
        md << QStringLiteral("| seg | x_m | z_m | v_mps | Re | lambda | dpf_Pa | dpm_Pa | p_abs_MPa | p_g_MPa | dp_MPa |")
           << QStringLiteral("|---|---|---|---|---|---|---|---|---|---|---|");
        for (const PressureRow &r : pr.rows) {
            md << QStringLiteral("| %1 | %2 | %3 | %4 | %5 | %6 | %7 | %8 | %9 | %10 | %11 |")
                      .arg(r.seg)
                      .arg(fmt(r.x_m), fmt(r.z_m), fmt(r.v_mps), fmt(r.Re), fmt(r.lambda),
                           fmt(r.dpf_Pa), fmt(r.dpm_Pa), fmt(r.p_abs_MPa), fmt(r.p_g_MPa),
                           fmt(r.dp_MPa));
        }
        md << QString();
        md << QStringLiteral("压力表来源：`pressure_%1.csv`").arg(jobName) << QString();
    }

    // 4 应力结果
    md << QStringLiteral("## 4. 应力结果") << QString();
    if (res.sigmaEq.isEmpty() && res.sigmaTheta.isEmpty() && res.sigmaZ.isEmpty()) {
        md << QStringLiteral("（尚未求解或未导入 .frd 结果）") << QString();
    } else {
        int iTheta = -1;
        int iZ = -1;
        int iEq = -1;
        for (int i = 0; i < res.sigmaTheta.size(); ++i)
            if (iTheta < 0 || res.sigmaTheta.at(i) > res.sigmaTheta.at(iTheta))
                iTheta = i;
        for (int i = 0; i < res.sigmaZ.size(); ++i)
            if (iZ < 0 || res.sigmaZ.at(i) > res.sigmaZ.at(iZ))
                iZ = i;
        for (int i = 0; i < res.sigmaEq.size(); ++i)
            if (iEq < 0 || res.sigmaEq.at(i) > res.sigmaEq.at(iEq))
                iEq = i;
        auto nodeLabel = [&project](int idx) -> QString {
            if (idx >= 0 && idx < project.mesh.nodeIds.size())
                return QString::number(project.mesh.nodeIds.at(idx));
            return QStringLiteral("—");
        };
        md << QStringLiteral("| 结果量 | 最大值 (MPa) | 位置（节点号） |") << QStringLiteral("|---|---|---|");
        md << QStringLiteral("| σ_eq（von Mises） | %1 | %2 |")
                  .arg(fixed(res.maxSigmaEq_MPa, 2), nodeLabel(iEq));
        md << QStringLiteral("| σ_θ（环向） | %1 | %2 |")
                  .arg(iTheta >= 0 ? fmt(res.sigmaTheta.at(iTheta)) : QStringLiteral("—"),
                       nodeLabel(iTheta));
        md << QStringLiteral("| σ_z（轴向） | %1 | %2 |")
                  .arg(iZ >= 0 ? fmt(res.sigmaZ.at(iZ)) : QStringLiteral("—"), nodeLabel(iZ));
        md << QStringLiteral("| 最大位移 | %1 mm | — |").arg(fmt(res.maxDeflection_mm));
        auto maxValue = [](const QVector<double> &values) {
            if (values.isEmpty())
                return 0.0;
            return *std::max_element(values.cbegin(), values.cend());
        };
        auto minValue = [](const QVector<double> &values) {
            if (values.isEmpty())
                return 0.0;
            return *std::min_element(values.cbegin(), values.cend());
        };
        if (!res.sigma1.isEmpty() || !res.sigma2.isEmpty() || !res.sigma3.isEmpty()) {
            md << QStringLiteral("| σ1 最大值 | %1 MPa | — |").arg(fmt(maxValue(res.sigma1)));
            md << QStringLiteral("| σ2 最大值 | %1 MPa | — |").arg(fmt(maxValue(res.sigma2)));
            md << QStringLiteral("| σ3 最小值 | %1 MPa | — |").arg(fmt(minValue(res.sigma3)));
        }
        if (!res.reactionForce.isEmpty()) {
            const auto it = std::max_element(res.reactionForce.cbegin(), res.reactionForce.cend(),
                                             [](double a, double b) { return std::abs(a) < std::abs(b); });
            md << QStringLiteral("| 支座反力最大分量 | %1 N | — |").arg(fmt(*it));
        }
        md << QString();
        md << QStringLiteral("云图 PNG 由后处理模块（6 号 PVPostView）导出。") << QString();
    }

    // 5 校核结论
    md << QStringLiteral("## 5. 校核结论") << QString();
    QString verdict = QStringLiteral("待定");
    if (mat.allowable_MPa > 0.0 && res.maxSigmaEq_MPa > 0.0) {
        verdict = res.maxSigmaEq_MPa <= mat.allowable_MPa ? QStringLiteral("合格") : QStringLiteral("不合格");
    } else if (!res.conclusion.isEmpty()) {
        verdict = res.conclusion;
    }
    md << QStringLiteral("- 强度校核：σ_eq,max = %1 MPa，许用应力 [σ] = %2 MPa → **%3**")
              .arg(fixed(res.maxSigmaEq_MPa, 2), fmt(mat.allowable_MPa), verdict);
    const double utilization = res.codeAllowable_MPa > 0.0
            ? res.codeWorkingStress_MPa / res.codeAllowable_MPa
            : (mat.allowable_MPa > 0.0 ? res.maxSigmaEq_MPa / mat.allowable_MPa : 0.0);
    md << QStringLiteral("- 应力分类：%1").arg(res.stressClassification.isEmpty()
                                             ? QStringLiteral("持续载荷等效应力（简化校核）")
                                             : res.stressClassification);
    md << QStringLiteral("- 规范依据：%1；公式：%2")
              .arg(res.codeStandard.isEmpty() ? mat.allowableSource : res.codeStandard,
                   res.codeFormula.isEmpty() ? QStringLiteral("S_L = σ_eq,max；利用率 = S_L / [σ]") : res.codeFormula);
    md << QStringLiteral("- 利用率：%1 → **%2**")
              .arg(fmt(utilization), (utilization <= 1.0 && (res.codeAllowable_MPa > 0.0 || mat.allowable_MPa > 0.0))
                   ? QStringLiteral("通过") : QStringLiteral("不通过/待定"));
    md << QStringLiteral("- 范围说明：%1").arg(res.codeNote.isEmpty()
                                             ? QStringLiteral("已实现持续载荷简化校核，未覆盖二次应力和峰值应力分类")
                                             : res.codeNote);
    if (!res.conclusion.isEmpty())
        md << QStringLiteral("- 求解器/校核结论：%1").arg(res.conclusion);
    md << QStringLiteral("- 汽蚀：%1")
              .arg(fc.cavitation ? QStringLiteral("存在汽蚀风险") : QStringLiteral("无汽蚀风险"));
    md << QStringLiteral("- 外压/负净压：%1")
              .arg(fc.externalPressure ? QStringLiteral("存在（PV-E010）") : QStringLiteral("无"));
    md << QString();

    // 6 告警清单
    md << QStringLiteral("## 6. 告警清单") << QString();
    QStringList allWarnings = res.warnings;
    if (fc.cavitation)
        allWarnings << QStringLiteral("PV-E009：存在汽蚀风险（p_abs,min < p_v + 30 kPa）");
    if (fc.externalPressure)
        allWarnings << QStringLiteral("PV-E010：存在外压/负净压段（dp ≤ 0）");
    if (allWarnings.isEmpty()) {
        md << QStringLiteral("- 无");
    } else {
        for (const QString &w : allWarnings)
            md << QStringLiteral("- %1").arg(w);
    }
    md << QString();

    return writeTextFile(mdPath, md.join(QStringLiteral("\n")).toUtf8(), error);
}

} // namespace PVProj
