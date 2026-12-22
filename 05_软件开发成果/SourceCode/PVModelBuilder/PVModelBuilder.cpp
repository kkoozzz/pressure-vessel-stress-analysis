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

double hexVolume(const std::vector<double>& n, const int* ids) {
    // 六面体 6 四面体分解（节点 0..7 -> 节点号 1..8）
    static const int tets[6][4] = {
        {0, 1, 2, 6}, {0, 2, 3, 6}, {0, 3, 7, 6},
        {0, 7, 4, 6}, {0, 4, 5, 6}, {0, 5, 1, 6}};
    auto p = [&](int local) { int idx = (ids[local] - 1) * 3; return std::array<double, 3>{n[idx], n[idx + 1], n[idx + 2]}; };
    double vol = 0.0;
    for (const auto& t : tets) {
        auto a = p(t[0]), b = p(t[1]), c = p(t[2]), d = p(t[3]);
        double ab[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        double ac[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        double ad[3] = {d[0] - a[0], d[1] - a[1], d[2] - a[2]};
        double det = ab[0] * (ac[1] * ad[2] - ac[2] * ad[1])
                   - ab[1] * (ac[0] * ad[2] - ac[2] * ad[0])
                   + ab[2] * (ac[0] * ad[1] - ac[1] * ad[0]);
        vol += det / 6.0;
    }
    return vol;
}

}  // namespace

BuildResult PVModelBuilder::build(double D, double t, double L, const std::vector<Fitting>& fittings) {
    return build(std::vector<Segment>{Segment{D, t, L, 0.0}}, fittings);
}

BuildResult PVModelBuilder::build(const std::vector<Segment>& segments, const std::vector<Fitting>& fittings) {
    BuildResult r;
    if (segments.empty()) { r.message = "至少需要 1 个管段 SEGMENT"; return r; }
    if (segments.size() != 1) { r.message = "v0.1 仅支持单段直管；多段/弯头/支管见 v0.2（设计说明 PVModelBuilder）"; return r; }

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
    r.ok = true;
    r.message = "几何参数校验通过（v0.1 直管；弯头/支管实体建模见 v0.2）";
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
    const int Nt = m.circumDiv, Nr = m.radialLayers, Nz = m.axialDiv;
    if (Nt <= 0 || Nr <= 0 || Nz <= 0) return false;
    if (m.nodeCount() != Nt * (Nr + 1) * (Nz + 1) || m.elementCount() != Nt * Nr * Nz) return false;

    std::ofstream f(path);
    if (!f) return false;

    f << "** PVModelBuilder straight-pipe model fragment for CalculiX adapter (4 号, *INCLUDE)\n";
    f << "** units: mm-N-MPa ; pipe axis = +Z ; pressure face = inner_wall (C3D8 S6)\n";
    f << "*NODE\n";
    f << std::setprecision(10);
    for (size_t i = 0; i < m.nodeIds.size(); ++i)
        f << m.nodeIds[i] << ", " << m.nodes[i * 3] << ", " << m.nodes[i * 3 + 1] << ", " << m.nodes[i * 3 + 2] << "\n";

    f << "*ELEMENT, TYPE=C3D8, ELSET=ALL_ELEMENTS\n";
    for (size_t i = 0; i < m.elementIds.size(); ++i) {
        f << m.elementIds[i];
        for (int k = 0; k < 8; ++k) f << ", " << m.elements[i * 8 + k];
        f << "\n";
    }

    // 节点编号公式与 mesh() 一致：(k*(Nr+1)+j)*Nt + (i % Nt) + 1
    auto nid = [Nt, Nr](int i, int j, int k) { return ((k * (Nr + 1) + j) * Nt + (i % Nt)) + 1; };
    auto writeSet = [&f](const char* name, const std::vector<int>& ids) {
        f << "*NSET, NSET=" << name << "\n";
        for (size_t a = 0; a < ids.size(); a += 16) {
            const size_t b = std::min(ids.size(), a + 16);
            for (size_t i = a; i < b; ++i) f << (i == a ? "" : ", ") << ids[i];
            f << "\n";
        }
    };
    std::vector<int> left, right;
    for (int j = 0; j <= Nr; ++j)
        for (int i = 0; i < Nt; ++i) { left.push_back(nid(i, j, 0)); right.push_back(nid(i, j, Nz)); }
    writeSet("left_end", left);
    writeSet("right_end", right);

    f << "*SURFACE, TYPE=ELEMENT, NAME=inner_wall\n";
    for (size_t i = 0; i + 1 < m.innerFaces.size(); i += 2)
        f << m.innerFaces[i] << ", S" << m.innerFaces[i + 1] << "\n";
    return bool(f);
}

bool PVModelBuilder::exportMeshInp(const MeshData& m, const std::string& path) const {
    std::ofstream f(path);
    if (!f) return false;
    f << "** PVModelBuilder v0.1 mesh-only export (debug; full .inp is generated by InpWriter)\n";
    f << "*NODE\n";
    f << std::setprecision(10);
    for (size_t i = 0; i < m.nodeIds.size(); ++i)
        f << m.nodeIds[i] << ", " << m.nodes[i * 3] << ", " << m.nodes[i * 3 + 1] << ", " << m.nodes[i * 3 + 2] << "\n";
    f << "*ELEMENT, TYPE=C3D8, ELSET=EALL\n";
    for (size_t i = 0; i < m.elementIds.size(); ++i) {
        f << m.elementIds[i];
        for (int k = 0; k < 8; ++k) f << ", " << m.elements[i * 8 + k];
        f << "\n";
    }
    return bool(f);
}

}  // namespace PV
