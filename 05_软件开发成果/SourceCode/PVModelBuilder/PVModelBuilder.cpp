#include "PVModelBuilder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>

namespace PV {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kMaxElements = 50000;

std::string fmt(const char* f, double v) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), f, v);
    return buf;
}

bool checkSegment(const Segment& s, std::vector<std::string>& warns, std::string& err) {
    // 与需求规格 IH-01/IH-02 一致（PVValidation 同口径）
    if (s.D < 60.0 || s.D > 2000.0) { err = "外径 D=" + fmt("%.1f", s.D) + " mm 超出允许范围 60~2000 mm（PV-E001）"; return false; }
    if (s.t < 1.0 || s.t > 50.0)     { err = "壁厚 t=" + fmt("%.1f", s.t) + " mm 超出允许范围 1~50 mm（PV-E001）"; return false; }
    if (s.t >= s.D * 0.5)            { err = "壁厚 t 必须小于 D/2（D=" + fmt("%.1f", s.D) + ", t=" + fmt("%.1f", s.t) + "）"; return false; }
    if (s.L <= 0.0)                  { err = "管长 L 必须 > 0"; return false; }
    if (s.t > s.D / 20.0)            { warns.push_back("壁厚 " + fmt("%.1f", s.t) + " mm > D/20，不满足薄壁假设，结果仅供参考（告警不阻断）"); }
    return true;
}

}  // namespace

BuildResult PVModelBuilder::build(double D, double t, double L, const std::vector<Fitting>& fittings) {
    return build(std::vector<Segment>{Segment{D, t, L, 0.0}}, fittings);
}

BuildResult PVModelBuilder::build(const std::vector<Segment>& segments, const std::vector<Fitting>& fittings) {
    BuildResult r;
    if (segments.empty()) { r.message = "至少需要 1 个管段 SEGMENT"; return r; }
    if (segments.size() != 1) { r.message = "直管 build() 仅支持单段；带弯头请用 buildBentPipe()"; return r; }

    std::string err;
    if (!checkSegment(segments.front(), r.warnings, err)) { r.message = err; return r; }

    for (const Fitting& f : fittings) {
        const double D = segments.front().D;
        const double Rb = (f.Rb > 0.0) ? f.Rb : 1.5 * D;
        if (f.type == Fitting::Type::Elbow90 || f.type == Fitting::Type::Elbow45) {
            if (Rb < 1.0 * D) { r.message = "弯头曲率半径 " + fmt("%.2f", Rb / D) + "D 小于 1.0D，请改为 >= 1.5D 长半径弯头（PV-E008）"; return r; }
            if (Rb < 1.5 * D) { r.warnings.push_back("短半径弯头（Rb=" + fmt("%.2f", Rb / D) + "D < 1.5D），应力集中较大（告警不阻断）"); }
        }
    }

    _segments = segments;
    _fittings = fittings;
    _bend = BentGeometry{};
    _bent = false;
    _teeGeom = TeeGeometry{};
    _tee = false;
    _pathItems.clear();
    _path = false;
    r.ok = true;
    r.message = "几何参数校验通过（直管；弯头/三通/多弯头实体建模请用 buildBentPipe/buildTee/buildPipePath）";
    return r;
}

MeshParams PVModelBuilder::suggestParams(double D, double t, double L, double h) {
    MeshParams p;
    if (h <= 0.0 || D <= 0.0 || t <= 0.0 || L <= 0.0) return p;

    const double Dm = D - t;  // 平均直径近似（壁厚中线）
    p.h = h;
    p.circumDiv = std::clamp(int(std::lround(kPi * Dm / h)), 12, 96);
    p.radialLayers = std::max(2, int(std::ceil(t / h)));
    p.axialDiv = std::clamp(int(std::ceil(L / h)), 1, 200);

    // 5 万单元上限（NF-01）：先缩轴向，再缩环向
    while (p.circumDiv * p.radialLayers * p.axialDiv > kMaxElements && p.axialDiv > 1) {
        p.axialDiv = std::max(1, int(p.axialDiv * 0.85));
    }
    while (p.circumDiv * p.radialLayers * p.axialDiv > kMaxElements && p.circumDiv > 12) {
        p.circumDiv = std::max(12, int(p.circumDiv * 0.85));
    }
    return p;
}

BuildResult PVModelBuilder::mesh(const MeshParams& p, MeshData& out) const {
    BuildResult r;
    if (_bent || _tee || _path) { r.message = "弯头/三通/多弯头模型请使用 meshByGmsh()（结构化 C3D8 mesh() 仅用于直管）"; return r; }
    if (!isBuilt()) { r.message = "尚未 build：请先调用 build(D,t,L,...)"; return r; }
    if (p.circumDiv < 12) { r.message = "环向分段 circumDiv 须 >= 12"; return r; }
    if (p.radialLayers < 2) { r.message = "管壁径向层数须 >= 2（需求 IH-06/FR-03）"; return r; }
    if (p.axialDiv < 1) { r.message = "轴向分段 axialDiv 须 >= 1"; return r; }
    const int Nt = p.circumDiv, Nr = p.radialLayers, Nz = p.axialDiv;
    if (Nt * Nr * Nz > kMaxElements * 4) { r.message = std::string("单元数过多，请减小网格参数"); return r; }

    const Segment& s = _segments.front();
    const double Ro = s.D * 0.5;
    const double Ri = Ro - s.t;

    out = MeshData{};
    out.circumDiv = Nt;
    out.radialLayers = Nr;
    out.axialDiv = Nz;
    out.hMm = p.h;
    out.elementType = "C3D8";
    out.nodesPerElement = 8;
    out.secondOrder = false;

    const int N = Nt * (Nr + 1) * (Nz + 1);
    const int M = Nt * Nr * Nz;
    out.nodes.reserve(size_t(N) * 3);
    out.nodeIds.reserve(N);
    out.elements.reserve(size_t(M) * 8);
    out.elementIds.reserve(M);
    out.innerFaces.reserve(size_t(Nt) * Nz * 2);
    out.endFaces.reserve(size_t(Nt) * Nr * 2 * 2);

    auto nid = [Nt, Nr](int i, int j, int k) { return ((k * (Nr + 1) + j) * Nt + (i % Nt)) + 1; };

    // 节点：行序 = (k 轴向层, j 径向层, i 环向)，编号 1 起连续
    for (int k = 0; k <= Nz; ++k) {
        const double z = s.L * k / Nz;
        for (int j = 0; j <= Nr; ++j) {
            const double rad = Ri + (Ro - Ri) * j / Nr;
            for (int i = 0; i < Nt; ++i) {
                const double th = 2.0 * kPi * i / Nt;
                out.nodes.push_back(rad * std::cos(th));
                out.nodes.push_back(rad * std::sin(th));
                out.nodes.push_back(z);
                out.nodeIds.push_back(int(out.nodeIds.size()) + 1);
            }
        }
    }
    for (int j = 0; j <= Nr; ++j)
        for (int i = 0; i < Nt; ++i) { out.leftEndNodes.push_back(nid(i, j, 0)); out.rightEndNodes.push_back(nid(i, j, Nz)); }
    std::sort(out.leftEndNodes.begin(), out.leftEndNodes.end());
    std::sort(out.rightEndNodes.begin(), out.rightEndNodes.end());

    // 单元：右手系节点序 -> 面 1=1-2-3-4(k-)，面 2=5-8-7-6(k+)，面 6=4-8-5-1(j- 内壁)
    int eid = 0;
    for (int k = 0; k < Nz; ++k) {
        for (int j = 0; j < Nr; ++j) {
            for (int i = 0; i < Nt; ++i) {
                ++eid;
                const int n[8] = {nid(i, j, k),     nid(i, j + 1, k),     nid(i + 1, j + 1, k),     nid(i + 1, j, k),
                                  nid(i, j, k + 1), nid(i, j + 1, k + 1), nid(i + 1, j + 1, k + 1), nid(i + 1, j, k + 1)};
                out.elements.insert(out.elements.end(), n, n + 8);
                out.elementIds.push_back(eid);
                if (j == 0) out.innerFaces.insert(out.innerFaces.end(), {eid, 6});
                if (k == 0) out.endFaces.insert(out.endFaces.end(), {eid, 1});
                if (k == Nz - 1) out.endFaces.insert(out.endFaces.end(), {eid, 2});
            }
        }
    }

    r.ok = true;
    r.message = "直管 C3D8 网格生成成功";
    return r;
}

bool PVModelBuilder::exportModelInp(const MeshData& m, const std::string& path) const {
    const int stride = m.nodesPerElement > 0 ? m.nodesPerElement : 8;
    const int Nt = m.circumDiv, Nr = m.radialLayers, Nz = m.axialDiv;
    const bool structured = (Nt > 0 && Nr > 0 && Nz > 0);
    if (structured && (m.nodeCount() != Nt * (Nr + 1) * (Nz + 1) || m.elementCount() != Nt * Nr * Nz)) return false;
    if (m.nodeCount() == 0 || m.elementCount() == 0) return false;

    std::ofstream f(path);
    if (!f) return false;

    f << "** PVModelBuilder model fragment for CalculiX adapter (4 号, *INCLUDE)\n";
    f << "** units: mm-N-MPa ; element type = " << m.elementType << " ; pressure face = inner_wall\n";
    f << "*NODE\n";
    f << std::setprecision(10);
    for (size_t i = 0; i < m.nodeIds.size(); ++i)
        f << m.nodeIds[i] << ", " << m.nodes[i * 3] << ", " << m.nodes[i * 3 + 1] << ", " << m.nodes[i * 3 + 2] << "\n";

    f << "*ELEMENT, TYPE=" << m.elementType << ", ELSET=ALL_ELEMENTS\n";
    for (size_t i = 0; i < m.elementIds.size(); ++i) {
        f << m.elementIds[i];
        for (int k = 0; k < stride; ++k) f << ", " << m.elements[i * stride + k];
        f << "\n";
    }

    auto writeSet = [&f](const char* name, const std::vector<int>& ids) {
        f << "*NSET, NSET=" << name << "\n";
        for (size_t a = 0; a < ids.size(); a += 16) {
            const size_t b = std::min(ids.size(), a + 16);
            for (size_t i = a; i < b; ++i) f << (i == a ? "" : ", ") << ids[i];
            f << "\n";
        }
    };
    std::vector<int> left = m.leftEndNodes, right = m.rightEndNodes;
    if ((left.empty() || right.empty()) && structured) {
        // 结构化直管：节点编号公式 (k*(Nr+1)+j)*Nt + (i % Nt) + 1
        auto nid = [Nt, Nr](int i, int j, int k) { return ((k * (Nr + 1) + j) * Nt + (i % Nt)) + 1; };
        left.clear(); right.clear();
        for (int j = 0; j <= Nr; ++j)
            for (int i = 0; i < Nt; ++i) { left.push_back(nid(i, j, 0)); right.push_back(nid(i, j, Nz)); }
    }
    writeSet("left_end", left);
    writeSet("right_end", right);
    if (!m.branchEndNodes.empty()) writeSet("branch_end", m.branchEndNodes);

    f << "*SURFACE, TYPE=ELEMENT, NAME=inner_wall\n";
    for (size_t i = 0; i + 1 < m.innerFaces.size(); i += 2)
        f << m.innerFaces[i] << ", S" << m.innerFaces[i + 1] << "\n";
    return bool(f);
}

bool PVModelBuilder::exportMeshInp(const MeshData& m, const std::string& path) const {
    const int stride = m.nodesPerElement > 0 ? m.nodesPerElement : 8;
    std::ofstream f(path);
    if (!f) return false;
    f << "** PVModelBuilder mesh-only export (debug; full .inp is generated by InpWriter)\n";
    f << "*NODE\n";
    f << std::setprecision(10);
    for (size_t i = 0; i < m.nodeIds.size(); ++i)
        f << m.nodeIds[i] << ", " << m.nodes[i * 3] << ", " << m.nodes[i * 3 + 1] << ", " << m.nodes[i * 3 + 2] << "\n";
    f << "*ELEMENT, TYPE=" << m.elementType << ", ELSET=EALL\n";
    for (size_t i = 0; i < m.elementIds.size(); ++i) {
        f << m.elementIds[i];
        for (int k = 0; k < stride; ++k) f << ", " << m.elements[i * stride + k];
        f << "\n";
    }
    return bool(f);
}

}  // namespace PV
