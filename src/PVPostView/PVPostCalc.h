#pragma once

#include "PVPostTypes.h"

#include <QColor>
#include <QPointF>
#include <QVector>

// PVPostCalc：后处理核心计算（与界面无关，可单元测试）
//   - 分量统计 / 云图网格（展开图、轴向剖面图，IDW 插值）
//   - 沿壁厚线性化（σ_m / σ_b，FR-08）
//   - 挠度沿管轴曲线、压降沿程曲线（FR-09）
//   - CSV 导入导出（pressure_<job>.csv、result_<job>.csv、曲线 CSV）

namespace PV {

enum class ColorPalette {
    Rainbow = 0,      // 蓝 → 青 → 绿 → 黄 → 红
    BlueWhiteRed = 1, // 蓝 → 白 → 红
    Gray = 2          // 灰度
};

struct ComponentStats {
    bool valid = false;
    double minValue = 0.0;
    double maxValue = 0.0;
    int minNodeId = 0;
    int maxNodeId = 0;
};

ComponentStats computeStats(const QVector<NodeResult> &nodes, StressComponent component);

// 云图网格：values 按行主序，row 0 = 纵轴最小值（画图时翻转显示）
struct ContourMap {
    int width = 0;
    int height = 0;
    QVector<double> values; // height * width；NaN 表示无数据
    double minValue = 0.0;
    double maxValue = 0.0;
    double xMin = 0.0, xMax = 0.0; // 横轴（z，mm）
    double yMin = 0.0, yMax = 0.0; // 纵轴（展开图 = θ，度；剖面图 = r，mm）

    bool valid() const { return width > 0 && height > 0 && values.size() == width * height; }
    double at(int row, int col) const { return values.at(row * width + col); }
};

// 外壁/内壁展开云图：横轴 z (mm)，纵轴 θ (0~360°)
ContourMap buildUnwrappedMap(const QVector<NodeResult> &nodes, StressComponent component,
                             bool innerSurface, int nTheta = 96, int nZ = 80);

// 轴向剖面云图（轴对称）：横轴 z (mm)，纵轴 r (mm)
ContourMap buildSectionMap(const QVector<NodeResult> &nodes, StressComponent component,
                           int nR = 48, int nZ = 120);

// X-Z 平面投影云图：按节点 (x,z) 投影做 IDW 插值，无节点覆盖区域记 NaN；
// 对弯头/三通等非轴对称几何同样适用，用作报告离屏云图回退。
ContourMap buildPlanarProjectionMap(const QVector<NodeResult> &nodes, StressComponent component,
                                    int nX = 100, int nZ = 100);

// 沿壁厚线性化结果（ASME 薄膜 + 弯曲）
struct LinearizationResult {
    bool valid = false;
    QString error;
    double thickness = 0.0; // t (mm)
    double sigmaM = 0.0;    // 薄膜应力 MPa
    double sigmaB = 0.0;    // 弯曲应力 MPa
    double innerValue = 0.0; // σ_m − σ_b
    double outerValue = 0.0; // σ_m + σ_b
    double peakValue = 0.0;  // max |σ|
};

// 输入：沿壁厚路径坐标 s_mm（从内壁 0 起，单位 mm，任意间距）与对应应力 σ(s)
LinearizationResult linearize(const QVector<double> &s_mm, const QVector<double> &sigma_MPa);

// 截面 z 值（唯一、升序，mm）
QVector<double> sectionZValues(const QVector<NodeResult> &nodes);

// 指定截面的壁厚应力曲线：点 (s_mm, σ_MPa)，s 从内壁 0 起，按半径层平均
QVector<QPointF> thicknessStressCurve(const QVector<NodeResult> &nodes, StressComponent component,
                                      double zTarget_mm);

// 直管截面线性化：取最接近 zTarget 的截面，按壁厚曲线积分得到 σ_m / σ_b
LinearizationResult linearizeSection(const QVector<NodeResult> &nodes, StressComponent component,
                                     double zTarget_mm);

// 最不利截面线性化汇总（B-021 报告分类利用率）：在节点 z 截面中等距抽取至多 maxSections 个，
// 逐截面沿壁厚线性化，取 σ_m 最大与 σ_m + |σ_b| 最大的截面。
struct WorstSectionLinearization {
    bool valid = false;
    int sections = 0;
    double maxSigmaM = 0.0;   // max σ_m（MPa）
    double atZSigmaM = 0.0;   // 取到 max σ_m 的截面 z（mm）
    double maxSigmaMB = 0.0;  // max(σ_m + |σ_b|)（MPa）
    double atZSigmaMB = 0.0;  // 取到 max(σ_m + |σ_b|) 的截面 z（mm）
};

WorstSectionLinearization linearizeWorstSections(const QVector<NodeResult> &nodes, StressComponent component,
                                                 int maxSections = 48);

// 任意起止点路径线性化（V2-P1-04 / B-022）
// 沿三维线段 P0→P1 等距采样 samples 点，每个采样点取最近 k 个节点的反距离加权值得到 σ(s)，
// 再按沿路径膜/弯/峰应力分类：σ_m（膜）、σ_b（弯）、σ_peak=max|σ|（峰）。
struct PathLinearizationResult {
    bool valid = false;
    QString error;
    double length = 0.0;          // 路径长度 mm
    double sigmaMembrane = 0.0;   // 薄膜应力 σ_m（MPa）
    double sigmaBending = 0.0;    // 弯曲应力 σ_b（MPa）
    double sigmaPeak = 0.0;       // 峰值应力 σ_peak = max|σ|（MPa）
    double sigmaStartFit = 0.0;   // 线性拟合起点值 σ_m − σ_b
    double sigmaEndFit = 0.0;     // 线性拟合终点值 σ_m + σ_b
    QVector<QPointF> curve;       // (s_mm, σ_MPa) 采样曲线
    double startX = 0.0, startY = 0.0, startZ = 0.0;
    double endX = 0.0, endY = 0.0, endZ = 0.0;
    int sampleCount = 0;
};

PathLinearizationResult linearizeAlongPath(const QVector<NodeResult> &nodes, StressComponent component,
                                           double x0, double y0, double z0,
                                           double x1, double y1, double z1, int samples = 21);

// 任意路径线性化 CSV（UTF-8 BOM）：s_mm,sigma_MPa,sigma_m_MPa,sigma_b_MPa
PostStatus writePathLinearizationCsv(const QString &path, const PathLinearizationResult &result);

// 云图节点值 CSV（UTF-8 BOM）：node_id,x_mm,y_mm,z_mm,<valueColumn>
// 例如 sigma_eq_MPa / displacement_mm / sigma_1_MPa / ux_mm / RF_x_N
QString contourCsvValueColumn(StressComponent component);
PostStatus writeContourCsv(const QString &path, const QVector<NodeResult> &nodes,
                           StressComponent component);

// 挠度沿管轴分布：每个 z 截面取最大合位移 |u|，返回 (z_mm, |u|_max_mm)
QVector<QPointF> deflectionAlongAxis(const QVector<NodeResult> &nodes);

// pressure_<job>.csv（接口规范 §4.3）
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
    double dp_MPa = 0.0;
};

PostStatus readPressureCsv(const QString &path, QVector<PressureRow> &rows);

struct PressureCurve {
    QVector<QPointF> dpPoints;   // (x_m, dp_MPa)
    QVector<QPointF> pAbsPoints; // (x_m, p_abs_MPa)
    double minDp = 0.0;
    double maxDp = 0.0;

    bool valid() const { return !dpPoints.isEmpty(); }
};

PressureCurve pressureCurves(const QVector<PressureRow> &rows);

// 色标（t 会被钳制到 [0,1]）
QColor contourColor(double t, ColorPalette palette);

// CSV 导出（UTF-8 带 BOM）
PostStatus writeResultCsv(const QString &path, const QVector<NodeResult> &nodes);
PostStatus writeCurveCsv(const QString &path, const QString &xHeader, const QString &yHeader,
                         const QVector<QPointF> &points, int significantDigits = 6);
PostStatus writeLinearizationCsv(const QString &path, const QVector<QPointF> &stressCurve,
                                 const LinearizationResult &linearization);

} // namespace PV