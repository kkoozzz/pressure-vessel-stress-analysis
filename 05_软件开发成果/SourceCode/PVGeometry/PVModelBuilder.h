#pragma once

#include "PVModelTypes.h"

#include <string>
#include <vector>

namespace PV {

// 3 号：参数化管道建模与网格划分（FR-01 / FR-03）。
//   V1.0：直管 build(D,t,L) + suggestParams + mesh()（结构化 C3D8）+ 模型片段导出
//         + FR-02 导入（STEP/IGES 几何、INP/BDF 网格）。
//   范围：仅等直管，不含弯头、三通等多管件建模。
class PVModelBuilder {
public:
    // ---------- 直管建模 ----------
    BuildResult build(double D, double t, double L);

    // 仅支持单段直管；多段（弯头/多段路径）不在 V1.0 范围内。
    BuildResult build(const std::vector<Segment>& segments);

    // Q-10：h = 壁厚方向径向单元高度，须 0 < h <= t/2；环/轴向密度按长细比自动推导（<=5 万单元）。
    // 返回 valid=false 表示 h 越界或无法满足 5 万单元上限。
    static MeshParams suggestParams(double D, double t, double L, double h);

    // 直管结构化 C3D8 网格（要求已 build 且 radialLayers >= 2）。
    // params.h > 0 时校验 0 < h <= t/2 且实际径向高度 t/Nr <= h；out.hMm 记实际径向高度 t/Nr。
    BuildResult mesh(const MeshParams& params, MeshData& out) const;

    // 网格质量检查（雅可比/体积、长宽比、四面体 Skewness；阈值见 README §5）
    static BuildResult assessMeshQuality(const MeshData& m, MeshQualityReport& rep);

    // 调试导出：只写 *NODE / *ELEMENT
    bool exportMeshInp(const MeshData& m, const std::string& path) const;

    // 导出对接 4 号 CalculiX adapter（*INCLUDE 读取）的模型片段 .inp：
    //   *NODE / *ELEMENT, TYPE=<C3D8|C3D4|C3D10>, ELSET=ALL_ELEMENTS
    //   *NSET left_end / right_end（每行 <=16 个节点号）
    //   *SURFACE, TYPE=ELEMENT, NAME=inner_wall（C3D8: "elem, S6"；四面体: "elem, S1..S4"）
    bool exportModelInp(const MeshData& m, const std::string& path) const;

    // ---------- FR-02：模型导入 ----------
    // 读取 STEP/IGES 几何（按扩展名 .step/.stp/.igs/.iges），输出实体/面/边/点数量、体积、表面积、有效性
    BuildResult importGeometry(const std::string& path, GeometryInfo& info) const;
    // 读取 CalculiX/Abaqus 网格 .inp（*NODE + *ELEMENT TYPE=C3D4/C3D8/C3D10；解析 inner_wall 面组与 left_end/right_end 节点集）
    BuildResult importMeshInp(const std::string& path, MeshData& out) const;
    // 读取 Nastran .bdf 网格（GRID + CTETRA/CHEXA，自由格式单行；暂不支持混合单元类型/续行）
    BuildResult importMeshBdf(const std::string& path, MeshData& out) const;

    const std::vector<Segment>& segments() const { return _segments; }
    bool isBuilt() const { return !_segments.empty(); }

private:
    std::vector<Segment> _segments;
};

}  // namespace PV
