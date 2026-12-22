#pragma once

#include "PVModelTypes.h"

#include <string>
#include <vector>

namespace PV {

// 3 号：参数化管道建模与网格划分（FR-01 / FR-03 初版）。
//   build(D,t,L,fittings)  校验几何参数并登记 SEGMENT / FITTING（对齐 IH-01/02/05/06 口径）
//   suggestParams(D,t,L,h) 由目标单元尺寸 h 推导网格参数（受 5 万单元上限约束）
//   mesh(params, out)      生成直管结构化六面体 C3D8 网格 + 内壁/端面面组
// 说明：v0.1 只做直管（最小算例 D3 闭环所需）；弯头/支管的 OCC 建模与 Gmsh 划分列入 v0.2。
class PVModelBuilder {
public:
    // 单段直管（D,t,L）
    BuildResult build(double D, double t, double L,
                      const std::vector<Fitting>& fittings = {});

    // 多段（数据字典 SEGMENT[1..n]）；v0.1 只支持 1 段
    BuildResult build(const std::vector<Segment>& segments,
                      const std::vector<Fitting>& fittings = {});

    // 由目标单元尺寸 h 推导 MeshParams：
    //   circumDiv = clamp(round(pi*(D-t)/h), 12, 96)
    //   radialLayers = max(2, ceil(t/h))            // 径向 >= 2
    //   axialDiv = clamp(ceil(L/h), 1, 200)
    //   总单元数 > 50000 时按比例缩减 axialDiv，再缩减 circumDiv
    static MeshParams suggestParams(double D, double t, double L, double h);

    // 生成直管 C3D8 网格（要求已 build 且 radialLayers >= 2）
    BuildResult mesh(const MeshParams& params, MeshData& out) const;

    // 调试导出：只写 *NODE / *ELEMENT（供快速跑 ccx 验证；正式 .inp 由 4 号 InpWriter 生成）
    bool exportMeshInp(const MeshData& m, const std::string& path) const;

    // 导出对接 4 号 CalculiX adapter（feature/solve-calculix，*INCLUDE 读取）的模型片段 .inp：
    //   *NODE / *ELEMENT, TYPE=C3D8, ELSET=ALL_ELEMENTS
    //   *NSET, NSET=left_end / *NSET, NSET=right_end（每行 <=16 个节点号）
    //   *SURFACE, TYPE=ELEMENT, NAME=inner_wall（每行 "elem_id, S6"，S6 = C3D8 第 6 面 = 内壁）
    bool exportModelInp(const MeshData& m, const std::string& path) const;

    const std::vector<Segment>& segments() const { return _segments; }
    const std::vector<Fitting>& fittings() const { return _fittings; }
    bool isBuilt() const { return !_segments.empty(); }

private:
    std::vector<Segment> _segments;
    std::vector<Fitting> _fittings;
};

}  // namespace PV
