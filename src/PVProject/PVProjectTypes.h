#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// PVProject：压力管道工程数据管理与报告导出模块（7 号）
// 数据结构字段与 docs/接口规范.md v1.0 §4.3、§5.1~§5.3、§6 一一对应。
// 单位约定：长度/坐标/位移 = mm（压力表/曲线的位置用 m，字段名带 _m 后缀）；
// 应力/压力 = MPa（流体损失列名带 _Pa 后缀）；密度 = t/mm^3（钢 7.85e-9）。

namespace PVProj {

enum class ProjectError {
    Ok = 0,
    ReadWriteFailed = 11, // PV-E011 文件读写失败
    Incompatible = 12     // PV-E012 版本不兼容 / 结构缺失
};

QString projectErrorCode(ProjectError error);
QString projectErrorMessage(ProjectError error);

struct ProjectIoResult {
    ProjectError error = ProjectError::Ok;
    QString message;
    QStringList warnings;

    bool ok() const { return error == ProjectError::Ok; }
    QString codeString() const { return projectErrorCode(error); }
};

// ---------------- /geometry（§5.1，数据字典 SEGMENT / FITTING） ----------------

struct SegmentRow {
    double D_mm = 0.0;
    double t_mm = 0.0;
    double L_mm = 0.0;
    double z_mm = 0.0;
};

struct FittingRow {
    QString type = QStringLiteral("elbow"); // elbow / tee
    double angleDeg = 0.0;
    double Rb_mm = 0.0;
    double zeta = 0.0;
};

struct GeometryData {
    double D_mm = 0.0; // 单段直管基准（attrs）
    double t_mm = 0.0;
    double L_mm = 0.0;
    QVector<SegmentRow> segments; // 每行 D, t, L, z
    QVector<FittingRow> fittings; // 无则空
};

// ---------------- /mesh（§5.1 / §5.4，C3D8 面号约定） ----------------

// 网格质量摘要（V2-P0-06 报告 v2.0 网格质量表；对应 3 号 PV::MeshQualityReport）
struct MeshQualityData {
    bool available = false; // 界面是否已执行质量检查
    bool passed = false;    // 硬门槛是否通过（§3.4）
    int elementCount = 0;
    int degenerate = 0;        // 体积/Jacobian ≤ 0 的单元数（硬条件 = 0）
    double minVolume = 0.0;    // mm^3
    double maxAspectRatio = 0.0;
    double maxSkewness = 0.0;  // 四面体偏斜度；C3D8 不适用记 0
    double minJacobian = 0.0;
};

struct MeshData {
    double h_mm = 0.0; // 壁厚方向径向尺寸（Q-10）
    int radialLayers = 0;
    QString elementType = QStringLiteral("C3D8");
    int nodesPerElement = 8; // C3D4/C3D8/C3D10
    MeshQualityData quality;

    QVector<double> nodes;      // 3N：x,y,z 行序 = 求解器节点序号
    QVector<int> nodeIds;       // N：节点号（1 起）
    QVector<int> elements;      // M*W：单元-节点连接（值 = node_ids 节点号，不足 W 补 -1）
    QVector<int> elementIds;    // M：单元号（1 起）
    QVector<int> innerFaces;    // 2F：[element_id, face_no]（C3D8 内壁 = 面 6）
    QVector<int> endFaces;      // 2E：闭口端面组 [element_id, face_no]（面 1 / 面 2）

    // HDF5 列宽：C3D8 规范 int32[M,8]；C3D4/C3D10 等按实际每单元节点数存储（列宽=4/10）
    int elementWidth() const { return nodesPerElement >= 4 ? nodesPerElement : 8; }
    int nodeCount() const { return nodeIds.size(); }
    int elementCount() const { return elementIds.size(); }
};

// ---------------- /material（§5.1，20# 默认 [σ] = 137 MPa @ ASME B31.3） ----------------

struct MaterialData {
    QString name; // 材料名（20# / Q345 等）
    double E_MPa = 0.0;
    double nu = 0.0;
    double density_t_mm3 = 0.0;
    double allowable_MPa = 0.0;
    QString allowableSource; // ASME B31.3 / GB/T 150 / 自定义
};

// ---------------- /fluidcase（§5.1，界面不提供管内压力直接输入） ----------------

struct FluidCaseData {
    QString medium;
    double T = 0.0;
    double rho_kg_m3 = 0.0;
    double mu_Pa_s = 0.0;
    double pv_kPa = 0.0;
    double p_ext_MPa = 0.101325;
    double Q_m3_h = 0.0;
    double v_m_s = 0.0;
    QString sourceType; // pump_head_H / tank_level_h / inlet_pressure / outlet_to_ambient
    double sourceValue = 0.0;
    double Re = 0.0;
    QString regime; // laminar / transition / turbulent
    double lambda = 0.0;
    double delta_pf_Pa = 0.0;
    double delta_pm_Pa = 0.0;
    double delta_p_total_Pa = 0.0;
    bool cavitation = false;
    bool externalPressure = false;
    double cavitation_margin_MPa = 0.0;
    double p_abs_min_MPa = 0.0;
    double p_min_location_m = 0.0;
};

// ---------------- /pressure（§4.3 / §5.1，逐段 PressureResult 为 V1.0 唯一接口） ----------------

struct PressureRow {
    int seg = 0;
    double x_m = 0.0;
    double z_m = 0.0;
    double v_mps = 0.0;
    double Re = 0.0;
    double lambda = 0.0;
    double dpf_Pa = 0.0;
    double dpm_Pa = 0.0;
    double p_abs_MPa = 0.0;
    double p_g_MPa = 0.0;
    double dp_MPa = 0.0; // 净压 = p_abs - p_ext，供 4 号施加
};

struct PressureData {
    double p_ext_MPa = 0.101325;
    bool cavitation = false;
    bool externalPressure = false;
    QVector<PressureRow> rows;
    QVector<int> rowCavitation;       // 可选：逐段汽蚀标志（0/1），空则不写
    QVector<int> rowExternalPressure; // 可选：逐段外压标志（0/1），空则不写
};

// ---------------- /result（§5.1 / §5.2） ----------------

struct LinearizationPath {
    QString id; // 路径标识（不含 '/'），V2.0 起使用，V1.0 允许为空
    QVector<double> s_mm;
    QVector<double> sigma_m_MPa;
    QVector<double> sigma_b_MPa;
};

struct ResultData {
    QString jobName;
    QString solverName = QStringLiteral("CalculiX");
    QString solverVersion;
    QString analysisType;
    QString finishedUtc;
    QString frdSha256;
    double maxSigmaEq_MPa = 0.0;
    double maxDeflection_mm = 0.0;
    QString conclusion;      // 合格 / 不合格 / 待定 等
    QStringList warnings;    // PV-E009 / PV-E010 等告警清单

    QVector<double> displacement; // 3N：ux,uy,uz（与 /mesh/node_ids 同序）
    QVector<double> sigmaEq;      // N：von Mises
    QVector<double> sigmaTheta;   // N：环向应力
    QVector<double> sigmaZ;       // N：轴向应力
    QVector<double> sigma1;       // N：第一主应力
    QVector<double> sigma2;       // N：第二主应力
    QVector<double> sigma3;       // N：第三主应力
    QVector<double> reactionForce; // 3N：节点支座反力 RFx,RFy,RFz（N）

    // B-021 持续载荷等效应力简化校核。codePassed 为 1/0，NaN 不写入文件。
    QString codeStandard;
    QString stressClassification;
    QString codeFormula;
    QString codeNote;
    double codeWorkingStress_MPa = 0.0;
    double codeAllowable_MPa = 0.0;
    double codeUtilization = 0.0;
    bool codePassed = false;

    // B-017：非直管（弯管/三通/组合）σ_θ 不适用；CSV 写 sigma_theta_status = not_applicable
    bool hoopStressApplicable = true;

    // B-021：壁厚线性化最不利截面（6 号 PVPostCalc::linearizeWorstSections）
    // maxMembrane_MPa = max σ_m；maxMembraneBending_MPa = max(σ_m + |σ_b|)
    bool membraneBendingAvailable = false;
    int linearizationSections = 0;
    double maxMembrane_MPa = 0.0;
    double maxMembraneBending_MPa = 0.0;

    QVector<LinearizationPath> linearizations; // 可选（FR-08 / P1，归 V2.0）
};

// ---------------- 工程整体（IF-05 六组） ----------------

struct ProjectData {
    GeometryData geometry;
    MeshData mesh;
    MaterialData material;
    FluidCaseData fluidCase;
    PressureData pressure;
    ResultData result;
};

} // namespace PVProj
