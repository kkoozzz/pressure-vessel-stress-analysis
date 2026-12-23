#pragma once

#include <QString>
#include <QVector>
#include <cmath>

// PVPostView：后处理 / 可视化 / 应力云图（6 号）
// 对应需求：FR-07 结果展示（环向/轴向/等效应力云图，色标可调）
//           FR-08 路径线性化（沿壁厚薄膜/弯曲应力）
//           FR-09 曲线（挠度沿管轴、压降沿程，可导出 CSV）
// 单位：坐标/位移 mm，应力 MPa；压力曲线 x_m 单位 m，dp_MPa 单位 MPa。
// 错误码沿用《需求规格》§7：PV-E007 结果缺失或损坏。

namespace PV {

enum class PostError {
    Ok = 0,
    ResultCorrupt = 7 // PV-E007 结果文件缺失/损坏/不完整
};

QString postErrorCode(PostError error);    // "PV-E007"；Ok 返回空串
QString postErrorMessage(PostError error); // 需求 §7 固定文案

struct PostStatus {
    PostError error = PostError::Ok;
    QString message; // 具体原因（含文件名/原因），面向日志与测试

    bool ok() const { return error == PostError::Ok; }

    static PostStatus success() { return PostStatus(); }
    static PostStatus fail(PostError e, const QString &msg)
    {
        PostStatus s;
        s.error = e;
        s.message = msg;
        return s;
    }
};

// 可切换的应力分量（FR-07：可切换分量）
enum class StressComponent {
    SigmaEq = 0, // 等效应力 (von Mises)
    SigmaTheta,  // 环向应力
    SigmaZ,      // 轴向应力
    Displacement // 合位移 |u|
};

QString componentKey(StressComponent c);   // "sigma_eq" / "sigma_theta" / "sigma_z" / "displacement"
QString componentLabel(StressComponent c); // "等效应力 σ_eq"
QString componentUnit(StressComponent c);  // "MPa" / "mm"

// 单个节点结果（与 .frd / result_<job>.csv 一一对应）
struct NodeResult {
    int nodeId = 0;
    double x = 0.0, y = 0.0, z = 0.0;       // 坐标 mm
    double ux = 0.0, uy = 0.0, uz = 0.0;    // 位移 mm
    double sigmaEq = 0.0;                   // von Mises MPa
    double sigmaTheta = 0.0;                // 环向应力 MPa
    double sigmaZ = 0.0;                    // 轴向应力 MPa
    double sxx = 0.0, syy = 0.0, szz = 0.0; // 张量分量（可选，CSV 扩展列）
    double sxy = 0.0, syz = 0.0, szx = 0.0;

    double radius() const { return std::sqrt(x * x + y * y); }
    double displacement() const { return std::sqrt(ux * ux + uy * uy + uz * uz); }
};

// 一套求解结果（节点按 nodeId 升序）
struct PostResultSet {
    QString jobName;    // 任务名（由结果文件名推断）
    QString sourcePath; // 来源文件
    QVector<NodeResult> nodes;
    double maxSigmaEq = 0.0;
    double maxSigmaTheta = 0.0;
    double maxSigmaZ = 0.0;
    double maxDisplacement = 0.0;

    bool valid() const { return !nodes.isEmpty(); }
};

double componentValue(const NodeResult &node, StressComponent component);

} // namespace PV