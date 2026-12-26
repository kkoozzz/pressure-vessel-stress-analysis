#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// 7 号：界面 → PVProject 导出桥。
// 单独成文件的原因：PVGeometry 与 PVProject 都在 namespace PV 下定义了 MeshData / PressureRow，
// 同一编译单元同时包含两套头文件会重名冲突，因此这里用中性结构体传值。
namespace PVApp {

struct ExportMesh {
    QVector<double> nodes;
    QVector<int> nodeIds;
    QVector<int> elements;
    QVector<int> elementIds;
    QVector<int> innerFaces;
    QVector<int> endFaces;
    double h_mm = 0.0;
    int radialLayers = 0;
    int nodesPerElement = 8;
    QString elementType = QStringLiteral("C3D8");
};

struct ExportPressureRow {
    int seg = 0;
    double x_m = 0.0;
    double z_m = 0.0;       // 标高（m），严格对应接口规范 §4.3
    double v_mps = 0.0;
    double Re = 0.0;
    double lambda = 0.0;
    double dpf_Pa = 0.0;    // 本段沿程损失（Pa）
    double dpm_Pa = 0.0;    // 本段局部损失（Pa）
    double p_abs_MPa = 0.0;
    double p_g_MPa = 0.0;
    double dp_MPa = 0.0;
};

struct ExportResultNode {
    int nodeId = 0;
    double ux = 0.0, uy = 0.0, uz = 0.0;
    double sigmaEq = 0.0;
    double sigmaTheta = 0.0;
    double sigmaZ = 0.0;
    double sigma1 = 0.0, sigma2 = 0.0, sigma3 = 0.0; // 主应力（4 号 CSV 扩展列，旧结果缺省 0）
    double rfx = 0.0, rfy = 0.0, rfz = 0.0;         // 支座反力 N（4 号 CSV 扩展列，旧结果缺省 0）
};

struct ExportRequest {
    QString jobName = QStringLiteral("pipe_ui");
    QString outputDir;

    // 几何（mm）
    double D_mm = 0.0, t_mm = 0.0, L_mm = 0.0;
    bool hasBend = false;
    int bendCount = 1;
    double bendSpacing_mm = 0.0;
    double bendAngleDeg = 90.0, bendRb_mm = 0.0;
    bool hasBranch = false;
    double branchDb = 0.0, branchTb = 0.0, branchLb = 0.0, branchZ = 0.0;

    // 局部阻力系数（直接取界面输入，写入管件表）
    double elbowZeta = 0.168; // 单个 90° 弯头 ζ
    double otherZeta = 1.5;   // 其他管件局部阻力系数合计 Σζ

    // 材料
    QString materialName;
    double E_MPa = 0.0, nu = 0.3, allowable_MPa = 0.0;
    QString allowableSource;

    // 流体工况（p_ext 已换算为 MPa）
    QString medium;
    double T = 20.0;
    double rho_kg_m3 = 0.0, mu_Pa_s = 0.0, pv_kPa = 0.0;
    double p_ext_MPa = 0.101325;
    double Q_m3_h = 0.0, v_m_s = 0.0;
    QString sourceType;
    double sourceValue = 0.0;
    double Re = 0.0;
    QString regime;
    double lambda = 0.0;
    double delta_pf_Pa = 0.0, delta_pm_Pa = 0.0, delta_p_total_Pa = 0.0;
    bool cavitation = false, externalPressure = false;
    double cavitation_margin_MPa = 0.0, p_abs_min_MPa = 0.0, p_min_location_m = 0.0;
    QVector<ExportPressureRow> pressureRows;

    // 网格
    ExportMesh mesh;

    // 网格质量摘要（3 号 PV::MeshQualityReport；报告 v2.0 §4.3 网格质量表，V2-P0-06）
    bool meshQualityAvailable = false;
    bool meshQualityPassed = false;
    int meshQualityElementCount = 0;
    int meshQualityDegenerate = 0;
    double meshMinVolume = 0.0;
    double meshMaxAspectRatio = 0.0;
    double meshMaxSkewness = 0.0;
    double meshMinJacobian = 0.0;

    // 结果
    QString solverVersion;
    QString analysisType = QStringLiteral("static_linear");
    QString finishedUtc;
    double maxSigmaEq_MPa = 0.0;
    double maxDeflection_mm = 0.0;
    QString conclusion;
    QStringList warnings;
    QVector<ExportResultNode> resultNodes;

    // B-017：非直管结果 σ_θ 不适用（PVPostView 读 CSV 标记，导出写 not_applicable）
    bool hoopStressApplicable = true;

    // B-021：最不利截面壁厚线性化结果（6 号 PVPostCalc::linearizeWorstSections）
    bool membraneBendingAvailable = false;
    int linearizationSections = 0;
    double maxMembrane_MPa = 0.0;
    double maxMembraneBending_MPa = 0.0;
};

struct ExportOutcome {
    bool ok = false;
    QString error;
    QStringList writtenFiles;
};

ExportOutcome exportProject(const ExportRequest &request);

} // namespace PVApp
