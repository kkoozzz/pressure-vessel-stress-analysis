#pragma once

#include <string>
#include <vector>

// 3 号：几何与网格模块（FR-01 参数化几何 / FR-03 Gmsh 网格）数据结构。
// 口径对齐《分析模型与图表》§6 数据字典（SEGMENT / FITTING）与
// docs/接口规范.md v0.3 §5.4（C3D8 面号、inner_faces / end_faces）。
// 单位：mm（几何/网格）、度（角度）；管轴 = 全局 Z 轴。
namespace PV {

// 管段（数据字典 SEGMENT：外径 D + 壁厚 t + 长度 L + 起止标高 z）
struct Segment {
    double D = 508.0;    // 外径 mm，60 <= D <= 2000
    double t = 10.0;     // 壁厚 mm，1 <= t <= 50 且 t < D/2
    double L = 3000.0;   // 管段长度 mm，> 0
    double z = 0.0;      // 起点标高 mm（几何坐标；水力标高在流体侧以 m 计）
};

// 局部件（数据字典 FITTING：类型 + 曲率半径 Rb + zeta）；v0.1 仅登记，弯头实体/网格见 v0.2
struct Fitting {
    enum class Type { Elbow90, Elbow45, Tee, Valve };
    Type type = Type::Elbow90;
    double angleDeg = 90.0;   // 弯头角度（90 / 45）
    double Rb = 0.0;          // 曲率半径 mm（0 表示按长半径 1.5D 默认）
    double zeta = 0.3;        // 局部阻力系数（流体侧用）
};

struct BuildResult {
    bool ok = false;
    std::string message;
    std::vector<std::string> warnings;  // 如薄壁假设 t > D/20（告警不阻断）
};

// 网格参数：默认值对应 DN500 基准（D=508,t=10,L=3000）
struct MeshParams {
    int circumDiv = 48;    // 环向分段数 Nt（>=12）
    int radialLayers = 3;  // 管壁径向层数 Nr（须 >=2）
    int axialDiv = 10;     // 轴向分段数 Nz（>=1）
    double h = 0.0;        // 目标单元尺寸 mm；>0 时由 suggestParams() 推导上面三项
};

// 网格数据（可直接映射到接口规范 §5.1 /mesh 组）
struct MeshData {
    std::vector<double> nodes;       // [N*3] x,y,z（mm），行序 = nodeIds
    std::vector<int> nodeIds;        // 1..N（与求解器 .frd 节点号一致）
    std::vector<int> elements;       // [M*8] 单元-节点连接（值为节点号，不足 8 补 -1）
    std::vector<int> elementIds;     // 1..M
    std::vector<int> innerFaces;     // [F*2] [element_id, face_no] 内壁面（C3D8 面 6）
    std::vector<int> endFaces;       // [E*2] [element_id, face_no] 管端面（面 1 / 面 2）
    int circumDiv = 0;
    int radialLayers = 0;
    int axialDiv = 0;
    double hMm = 0.0;

    int nodeCount() const { return int(nodeIds.size()); }
    int elementCount() const { return int(elementIds.size()); }
};

}  // namespace PV
