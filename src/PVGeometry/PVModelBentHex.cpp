// 单弯头结构化六面体网格（C3D8，沿中心线扫掠）
// 入口直管（+Z，长度 L1）→ 弯头圆弧（XZ 平面内转 angleDeg，曲率半径 Rb）→ 出口直管（切线方向，长度 L2）。
// 设计目的（V2.0 网格无关性整改）：
//   gmsh 四面体在 h=100/50 时远大于壁厚 t=10，壁厚方向仅约 1 层单元，弯曲问题偏刚、h=100→50 不收敛；
//   本方法沿中心线扫掠带壁厚径向多层（默认 Nr=4，径向高度 t/Nr ≤ t/2，满足 Q-10）的六面体网格：
//     节点 (k, j, i)：k=0..Ns 为沿中心线的截面站，j=0..Nr 为径向层（j=0 内壁，j=Nr 外壁），i=0..Nt-1 环向（周向闭合）。
//     单元局部节点（CalculiX/Abaqus C3D8）：1..4 在站 k、5..8 在站 k+1；
//     面号：1=站 k 截面（入口端面），2=站 k+1 截面（出口端面），3=j 径向内侧面（j=0 即 inner_wall），6=j+1 径向外侧面。
#include "PVModelBuilder.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {
constexpr double kPi = 3.14159265358979323846;

struct Station {
    double cx = 0.0, cz = 0.0;   // 中心线点 (y=0)
    double e1x = 1.0, e1z = 0.0; // 截面第一主轴（XZ 平面内，与切线垂直；出口切向 sinθ,0,cosθ 时为 cosθ,0,−sinθ）
};
}  // namespace

namespace PV {

BuildResult PVModelBuilder::meshBentHex(const MeshParams& params, MeshData& out) const {
    BuildResult r;
    if (!_bent) {
        r.message = "meshBentHex() 仅用于单弯头模型：请先调用 buildBentPipe";
        return r;
    }
    if (params.h <= 0.0) {
        r.message = "单弯头结构化网格需要特征尺寸 params.h > 0（mm，沿中心线的轴向/环向目标边长）";
        return r;
    }
    const BentGeometry& b = _bend;
    const double h = params.h;
    const double th = b.angleDeg * kPi / 180.0;
    const double arc = b.Rb * th;
    const double L1 = b.L1, L2 = b.L2;
    const double Ro = 0.5 * b.D, Ri = Ro - b.t;
    const double Rm = 0.5 * (Ri + Ro);
    if (L1 < 0.0 || L2 < 0.0 || arc <= 0.0) {
        r.message = "单弯头结构化网格：几何长度非法（需 L1,L2 >= 0 且弯头弧长 > 0）";
        return r;
    }

    // 径向层数：默认 4 层（t/Nr <= t/2）；若单元超过 5 万上限则回退到 3/2 层
    // 网格分辨率：
    //   环向 Nt：按平均半径处弧长 ≈ h 取 8 的倍数（32~96）；
    //   圆弧 Nb：至少 24 段（90° 弯头 3.75°/段），h 更小时再按弧长/h 增加；
    //   出口直管 Na2：按 h 均分；
    //   入口直管（左端固支）：壁厚径向 4 层已保证弯曲刚度，但固支边界层（特征长度 ~sqrt(Rm*t)）
    //     与端部弯曲应力沿轴向梯度大，按几何级数从端部加密（首层 ~0.3*sqrt(Rm*t)，公比 1.2）
    //     渐变到 h；这样 h=100 与 h=50 两套网格在固支端局部分辨率一致，网格无关性更稳定。
    int Nt = int(std::ceil(2.0 * kPi * Rm / h / 8.0)) * 8;
    Nt = std::clamp(Nt, 32, 96);
    const int Nb = std::max(24, int(std::lround(arc / h)));
    const int Na2 = std::max(2, int(std::lround(L2 / h)));
    const double a0 = std::min(h, std::max(0.5, 0.3 * std::sqrt(Rm * b.t)));
    std::vector<double> s1;  // 入口直管截面站弧长（含 0 与 L1）
    {
        s1.push_back(0.0);
        double sPos = 0.0, step = a0;
        int guard = 0;
        while (sPos < L1 - 1e-9 && ++guard < 100000) {
            const double use = std::min(step, h);
            if (L1 - sPos <= use * 1.25) sPos = L1;
            else sPos += use;
            s1.push_back(sPos);
            step *= 1.2;
        }
        if (s1.size() < 2) s1.push_back(L1);
    }
    const int Na1 = int(s1.size()) - 1;
    const int Ns = Na1 + Nb + Na2;
    int Nr = 4;
    long long elemCount = 1LL * Nt * Nr * Ns;
    if (elemCount > 50000) { Nr = 3; elemCount = 1LL * Nt * Nr * Ns; }
    if (elemCount > 50000) { Nr = 2; elemCount = 1LL * Nt * Nr * Ns; }
    if (elemCount > 50000) {
        char buf[200];
        std::snprintf(buf, sizeof(buf),
                      "单弯头结构化网格单元数 %lld 超过 5 万上限（h=%.3g mm，环向 %d × 径向 %d × 轴向 %d），请增大 h",
                      elemCount, h, Nt, Nr, Ns);
        r.message = buf;
        return r;
    }

    // 截面站沿中心线弧长 s 分布：入口直管（端部渐变）+ 圆弧 + 出口直管
    const double cs = std::cos(th), sn = std::sin(th);
    auto stationAt = [&](double s) {
        Station st;
        if (s <= L1) {
            st = {0.0, s, 1.0, 0.0};
        } else if (s < L1 + arc) {
            const double phi = (s - L1) / b.Rb;
            st = {b.Rb * (1.0 - std::cos(phi)), L1 + b.Rb * std::sin(phi), std::cos(phi), -std::sin(phi)};
        } else {
            const double u = std::min(L2, s - L1 - arc);
            const double Ex = b.Rb * (1.0 - cs), Ez = L1 + b.Rb * sn;
            st = {Ex + u * sn, Ez + u * cs, cs, -sn};
        }
        return st;
    };
    std::vector<double> ss;
    ss.reserve(size_t(Ns) + 1);
    ss = s1;
    for (int k = 1; k <= Nb; ++k) ss.push_back(L1 + arc * k / Nb);
    for (int k = 1; k <= Na2; ++k) ss.push_back(L1 + arc + L2 * k / Na2);
    if (int(ss.size()) != Ns + 1) { r.message = "单弯头结构化网格：截面站生成错误"; return r; }
    std::vector<Station> stations(ss.size());
    for (size_t k = 0; k < ss.size(); ++k) stations[k] = stationAt(ss[k]);

    // 节点编号（1 起）：id = 1 + (k*(Nr+1)+j)*Nt + i，i 为 0..Nt-1 环向（首尾闭合）
    auto nidx = [Nt, Nr](int k, int j, int i) {
        i %= Nt;
        if (i < 0) i += Nt;
        return (k * (Nr + 1) + j) * Nt + i;
    };
    const int nodesPerStation = (Nr + 1) * Nt;
    const int totalNodes = int(ss.size()) * nodesPerStation;
    const int totalElems = int(elemCount);

    MeshData md;
    md.nodeIds.resize(size_t(totalNodes));
    md.nodes.resize(size_t(totalNodes) * 3);
    for (int k = 0; k <= Ns; ++k) {
        const Station& st = stations[size_t(k)];
        for (int j = 0; j <= Nr; ++j) {
            const double rr = Ri + (Ro - Ri) * double(j) / double(Nr);
            for (int i = 0; i < Nt; ++i) {
                const int idx = nidx(k, j, i);
                const double th2 = 2.0 * kPi * double(i) / double(Nt);
                const double c = std::cos(th2), s2 = std::sin(th2);
                md.nodeIds[size_t(idx)] = idx + 1;
                md.nodes[size_t(idx) * 3 + 0] = st.cx + rr * c * st.e1x;
                md.nodes[size_t(idx) * 3 + 1] = rr * s2;
                md.nodes[size_t(idx) * 3 + 2] = st.cz + rr * c * st.e1z;
            }
        }
    }

    md.elementIds.reserve(size_t(totalElems));
    md.elements.reserve(size_t(totalElems) * 8);
    int eid = 0;
    for (int k = 0; k < Ns; ++k) {
        for (int j = 0; j < Nr; ++j) {
            for (int i = 0; i < Nt; ++i) {
                ++eid;
                // 1..4 在站 k，5..8 在站 k+1；环向取 i-1 方向使单元体积为正
                const int n[8] = {
                    nidx(k, j, i) + 1,         nidx(k, j, i - 1) + 1,
                    nidx(k, j + 1, i - 1) + 1, nidx(k, j + 1, i) + 1,
                    nidx(k + 1, j, i) + 1,     nidx(k + 1, j, i - 1) + 1,
                    nidx(k + 1, j + 1, i - 1) + 1, nidx(k + 1, j + 1, i) + 1};
                md.elementIds.push_back(eid);
                md.elements.insert(md.elements.end(), n, n + 8);
                if (j == 0) md.innerFaces.insert(md.innerFaces.end(), {eid, 3});   // 内壁面（径向最内层）
                if (k == 0) md.endFaces.insert(md.endFaces.end(), {eid, 1});        // 入口端面（站 k=0）
                if (k == Ns - 1) md.endFaces.insert(md.endFaces.end(), {eid, 2});   // 出口端面（站 k=Ns）
            }
        }
    }

    auto fillRing = [&](int k, std::vector<int>& ids) {
        ids.clear();
        ids.reserve(size_t(nodesPerStation));
        for (int j = 0; j <= Nr; ++j)
            for (int i = 0; i < Nt; ++i) ids.push_back(nidx(k, j, i) + 1);
        std::sort(ids.begin(), ids.end());
    };
    fillRing(0, md.leftEndNodes);
    fillRing(Ns, md.rightEndNodes);

    md.circumDiv = Nt;
    md.radialLayers = Nr;
    md.axialDiv = Ns;
    md.hMm = h;
    md.hFeatureSize = true;  // 单弯头 h 为沿中心线的轴向/环向目标边长（特征尺寸）；径向高度由 t/Nr 决定
    md.elementType = "C3D8";
    md.nodesPerElement = 8;
    md.secondOrder = false;

    if (md.innerFaces.empty()) { r.message = "单弯头结构化网格：内壁面为空"; return r; }
    out = std::move(md);
    char buf[220];
    std::snprintf(buf, sizeof(buf),
                  "单弯头结构化 C3D8 六面体网格生成成功（环向 %d × 径向 %d 层 × 轴向 %d 站，径向高度 %.3g mm）",
                  Nt, Nr, Ns, b.t / double(Nr));
    r.message = buf;
    r.ok = true;
    return r;
}

}  // namespace PV
