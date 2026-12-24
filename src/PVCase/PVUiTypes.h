#pragma once

#include <QString>

// 2 号（总体设计/界面交互）界面层数据结构。
// 字段口径与《需求规格 v1.4》《docs/接口规范.md v1.0》保持一致：
//   - 长度 mm、应力/压力 MPa（外部环境压力界面用 kPa，结构侧只用净压 Δp）
//   - 界面不保存、不提供“管内设计压力”输入项，压力一律由流体工况派生
namespace PV {

// 压力来源（FR-13，四选一）
enum class PressureSourceType {
    PumpHead = 0,       // 泵扬程 H，单位 m
    TankLevel = 1,      // 高位槽液位差 h，单位 m
    InletPressure = 2,  // 系统入口表压 p_in，单位 MPa（表压）
    OutletToAmbient = 3 // 出口接外部环境，表压 0
};

// 管道几何（FR-01；单位 mm；Q-09 补弯头角度/R_b/支管字段）
struct PipeGeometry {
    double D = 508.0;      // 外径
    double t = 10.0;       // 壁厚
    double L = 50000.0;    // 计算管长（V-004/V-005 基准：50 m）
    bool hasBend = false;       // 是否启用弯头（单弯头/多弯头路径）
    int bendCount = 1;          // 弯头数量（1~3，V2.0 P1-01）
    double bendSpacing = 400.0; // 相邻弯头之间的直管长度（mm，仅 bendCount>1）
    double bendAngleDeg = 90.0; // 弯头角度（45°/90°，多弯头时各弯头相同）
    double bendRb = 762.0;      // 弯头曲率半径 R_b（默认 1.5D）
    double bendMeshH = 100.0;   // 弯管/路径 gmsh 网格特征尺寸 h（mm）
    bool hasBranch = false;     // 是否含支管（可单独三通，也可与弯头组合为弯头+支管）
    double branchDb = 0.0;      // 支管外径
    double branchTb = 0.0;      // 支管壁厚
    double branchLb = 0.0;      // 支管长度
    double branchZ = 0.0;       // 支管位置（无弯头时为距入口 z；有弯头时为沿中心线弧长 s）
};

// 材料与许用应力（FR-04；Q-04 口径）
struct MaterialInput {
    QString grade = QStringLiteral("20#");
    double E = 210000.0;            // 弹性模量 MPa
    double nu = 0.3;                // 泊松比
    double allowable = 137.0;       // 许用应力 [σ] MPa
    double yieldStrength = 245.0;   // 屈服强度 ReL MPa（V2-P0-05/P1-03）
    QString allowableSource = QStringLiteral("ASME B31.3: min(2/3 ReL, 1/3 Rm)");
};

// 流体工况（FR-13/FR-14；FR-05 的压力边界由本工况派生）
struct FluidCaseInput {
    double pExtKPa = 101.325;             // 外部环境压力，默认标准大气压
    PressureSourceType sourceType = PressureSourceType::PumpHead;
    double sourceValue = 408.0;           // H(m) / h(m) / p_in(MPa 表压)
    int mediumIndex = 0;                  // 介质库索引（水）
    QString medium = QStringLiteral("水");
    double rho = 998.0;                   // kg/m^3
    double mu = 1.0e-3;                   // Pa·s
    double pvKPa = 2.34;                  // 饱和蒸气压（绝压）kPa
    double temperatureC = 20.0;           // 介质温度 ℃（V2.0 P1-02）
    double roughnessMm = 0.045;           // 管壁绝对粗糙度 mm（新钢管典型值，V2.0 P1-02）
    double Q = 200.0;                     // 体积流量 m^3/h
    int elbowCount = 1;                   // 90° 长半径弯头数量（默认与单弯管几何一致）
    double elbowZeta = 0.168;             // 单个弯头 ζ：AFT xStream/Crane r/D=1.5、DN500 取 14 f_T=14×0.012
    double otherZeta = 1.5;               // 其他局部阻力合计（入口 0.5 + 出口 1.0）
    double deltaZ = 0.0;                  // 出口相对入口的标高差 m（抬高为正）
};

// 介质库条目（示例物性：供界面骨架联调，V1.0 后由 5 号介质库替换/扩充）
struct MediumItem {
    const char *name;
    double rho;      // kg/m^3（20 ℃）
    double mu;       // Pa·s
    double pvKPa;    // kPa（绝压）
    double tMin;     // 物性表温度下限 ℃
    double tMax;     // 物性表温度上限 ℃
};

inline const MediumItem *mediumTable(int *count)
{
    static const MediumItem table[] = {
        {"水", 998.0, 1.00e-3, 2.34, 10.0, 60.0},
        {"海水", 1024.8, 1.08e-3, 2.10, 10.0, 60.0},
        {"柴油", 840.0, 2.50e-3, 0.30, 0.0, 80.0},
        {"原油", 860.0, 10.0e-3, 2.50, 10.0, 60.0},
        {"乙二醇", 1110.0, 16.0e-3, 0.50, -20.0, 100.0}
    };
    if (count)
        *count = int(sizeof(table) / sizeof(table[0]));
    return table;
}

} // namespace PV