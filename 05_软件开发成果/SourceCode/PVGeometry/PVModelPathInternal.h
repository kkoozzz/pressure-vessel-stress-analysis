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

}  // namespace pathdetail
}  // namespace PV
