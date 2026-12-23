#pragma once

#include <string>
#include <vector>

// 3 号：几何与网格模块（FR-01 参数化几何 / FR-03 Gmsh 网格）数据结构。
// 口径对齐《分析模型与图表》§6 数据字典（SEGMENT / FITTING）与
// docs/接口规范.md v1.0 §5.4（单元面号、inner_faces / end_faces、Q-10 网格 h 口径）。
// 单位：mm（几何/网格）、度（角度）；管轴 = 全局 Z 轴。
namespace PV {

// 管段（数据字典 SEGMENT：外径 D + 壁厚 t + 长度 L + 起止标高 z）
struct Segment {
    double D = 508.0;    // 外径 mm，60 <= D <= 2000
    double t = 10.0;     // 壁厚 mm，1 <= t <= 50 且 t < D/2
    double L = 3000.0;   // 管段长度 mm，> 0
    double z = 0.0;      // 起点标高 mm（几何坐标；水力标高在流体侧以 m 计）
};

// 局部件（数据字典 FITTING：类型 + 曲率半径 Rb + zeta）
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

// 网格参数（Q-10 口径）
//   - 直管结构化 C3D8：h = 壁厚方向径向单元高度，0 < h <= t/2；环向/轴向密度由
//     suggestParams() 按长细比自动给出（并满足 5 万单元上限）。
//   - 弯头/三通/多弯头 meshByGmsh()：h = gmsh 网格特征尺寸（clmax，T-002 的 h=20mm 属此类）。
struct MeshParams {
    int circumDiv = 48;    // C3D8 直管：环向分段数 Nt（>=12）
    int radialLayers = 3;  // C3D8 直管：管壁径向层数 Nr（须 >=2，对应径向高度 t/Nr <= h）
    int axialDiv = 10;     // C3D8 直管：轴向分段数 Nz（>=1）
    double h = 0.0;        // Q-10：直管=壁厚方向径向高度（0<h<=t/2）；gmsh=特征尺寸（>0）
    bool secondOrder = true;  // Gmsh 弯头网格：true=C3D10 二阶四面体，false=C3D4
    bool valid = false;    // 仅 suggestParams() 返回：h/几何合法且参数已推导
};

// 网格数据（可直接映射到接口规范 §5.1 /mesh 组）
struct MeshData {
    std::vector<double> nodes;       // [N*3] x,y,z（mm），行序 = nodeIds
    std::vector<int> nodeIds;        // 节点号（与求解器 .frd 节点号一致）
    std::vector<int> elements;       // [M*nodesPerElement] 单元-节点连接（值为节点号）
    std::vector<int> elementIds;     // 1..M
    std::vector<int> innerFaces;     // [F*2] [element_id, face_no] 内壁面（C3D8 面 6；C3D4/C3D10 面 1..4）
    std::vector<int> endFaces;       // [E*2] [element_id, face_no] 管端面（C3D8 面 1/2；四面体面 1..4）
    std::vector<int> leftEndNodes;   // 入口端节点集（left_end），升序去重
    std::vector<int> rightEndNodes;  // 出口端节点集（right_end），升序去重
    std::vector<int> branchEndNodes; // 三通支管端节点集（branch_end），升序去重；非三通为空
    int circumDiv = 0;
    int radialLayers = 0;
    int axialDiv = 0;
    double hMm = 0.0;                  // C3D8=实际径向单元高度 t/Nr（<=t/2）；gmsh 四面体=特征尺寸
    bool hFeatureSize = false;         // false：hMm 为径向尺寸；true：hMm 为 gmsh 特征尺寸（Q-10）
    std::string elementType = "C3D8";  // C3D8 / C3D4 / C3D10（CalculiX 单元名）
    int nodesPerElement = 8;
    bool secondOrder = false;

    int nodeCount() const { return int(nodeIds.size()); }
    int elementCount() const { return int(elementIds.size()); }
};

// 网格质量检查结果（阈值见本模块 README §5）
struct MeshQualityReport {
    bool passed = false;
    int elementCount = 0;
    int degenerate = 0;         // 体积/Jacobian <= 0（翻转或退化）单元数
    double minVolume = 0.0;     // 单元体积最小值 mm^3
    double maxVolume = 0.0;     // 单元体积最大值 mm^3
    double maxAspectRatio = 0.0;  // 顶点边长长宽比 max(最长边/最短边)
    double maxSkewness = 0.0;   // 四面体 1-3r/R（0=正四面体）；C3D8 不适用记 0
    double minJacobian = 0.0;   // C3D8 单元中心 Jacobian 最小值；四面体为 6V 最小值
    std::vector<std::string> issues;  // 超阈值项（不阻断，但判定 passed=false）
};

// 几何导入信息（FR-02：STEP/IGES，由 OCC 读取）
struct GeometryInfo {
    bool valid = false;          // OCC 几何有效性检查
    int solids = 0, faces = 0, edges = 0, vertices = 0;
    double volume_mm3 = 0.0;     // 实体体积（无实体时为 0）
    double area_mm2 = 0.0;       // 表面积
};

}  // namespace PV
