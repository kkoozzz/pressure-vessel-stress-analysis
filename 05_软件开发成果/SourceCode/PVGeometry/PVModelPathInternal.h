#pragma once

// 内部头：多弯头路径（buildPipePath）与弯头/三通共用（不对外公开）
#include "PVModelBuilder.h"

#include <string>
#include <vector>

namespace PV {
namespace pathdetail {

struct Prim {
    bool arc = false;
    // 直线段：起点 (x0,z0)、方向 (dx,dz)、长度 len（y 恒为 0 平面内）
    double x0 = 0, z0 = 0, dx = 0, dz = 0, len = 0;
    // 圆弧：圆心 (cx,cz)、半径 R、起始角 phi0（自 +Z 向 +X 为正）、转角 theta（弧度）
    double cx = 0, cz = 0, R = 0, phi0 = 0, theta = 0;
};

std::vector<Prim> buildPrims(const std::vector<PVModelBuilder::PathItem>& items, double RbDefault);
double distToPath(const std::vector<Prim>& prims, double x, double y, double z);
double pathTotalLength(const std::vector<PVModelBuilder::PathItem>& items, double RbDefault);
bool writePathPipeStep(double D, double t, const std::vector<PVModelBuilder::PathItem>& items,
                       const std::string& stepPath, std::string& err);

// 组合建模（路径 + 支管）：中心线上弧长 s 处的定位结果
struct PathAnchor {
    bool ok = false;
    bool onStraight = false;  // 必须落在直管段上才能开孔
    double x = 0.0, y = 0.0, z = 0.0;  // 锚点 (中心线上 s 处)
    double dx = 0.0, dz = 1.0;         // 该直管段中心线切向（单位）
    double nx = 1.0, nz = 0.0;         // 右手法向 (dz, 0, -dx)，支管引出方向
    double sSeg0 = 0.0, sSeg1 = 0.0;   // 所在直管段的弧长范围 [sSeg0,sSeg1]
    double totalLength = 0.0;
};
PathAnchor locateOnPath(const std::vector<PVModelBuilder::PathItem>& items, double s, double RbDefault);

// 生成“路径管道 + 支管”中空 OCC 实体并写 STEP
bool writePathWithTeeStep(double D, double t, const std::vector<PVModelBuilder::PathItem>& items,
                          double teeS, double Db, double tb, double Lb,
                          const std::string& stepPath, std::string& err);

}  // namespace pathdetail
}  // namespace PV
