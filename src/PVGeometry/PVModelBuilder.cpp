#include "PVModelBuilder.h"
#include "PVGeometryPath.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <utility>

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
    _combinedGeom = CombinedGeometry{};
    _combined = false;
    r.ok = true;
    r.message = "几何参数校验通过（直管；弯头/三通/多弯头实体建模请用 buildBentPipe/buildTee/buildPipePath）";
    return r;
}

MeshParams PVModelBuilder::suggestParams(double D, double t, double L, double h) {
    MeshParams p;
    if (D <= 0.0 || t <= 0.0 || L <= 0.0 || h <= 0.0) return p;
    // Q-10：直管结构化 C3D8 的 h 是壁厚方向径向单元高度，必须 0 < h <= t/2
    if (h > t * 0.5 + 1e-12) return p;

    const double Dm = D - t;  // 平均直径近似（壁厚中线）
    p.h = h;
    p.radialLayers = std::max(2, int(std::ceil(t / h - 1e-9)));
    // 环向/轴向密度由程序按长细比与 h 自动给定（NF-01：<=5 万单元）
    p.circumDiv = std::clamp(int(std::lround(kPi * Dm / h)), 12, 96);
    p.axialDiv = std::clamp(int(std::ceil(L / h)), 1, 200);

    // 5 万单元上限（NF-01）：先缩轴向，再缩环向
    while (p.circumDiv * p.radialLayers * p.axialDiv > kMaxElements && p.axialDiv > 1) {
        p.axialDiv = std::max(1, int(p.axialDiv * 0.85));
    }
    while (p.circumDiv * p.radialLayers * p.axialDiv > kMaxElements && p.circumDiv > 12) {
        p.circumDiv = std::max(12, int(p.circumDiv * 0.85));
    }
    if (p.circumDiv * p.radialLayers * p.axialDiv > kMaxElements) return MeshParams{};
    p.valid = true;
    return p;
}

BuildResult PVModelBuilder::mesh(const MeshParams& p, MeshData& out) const {
    BuildResult r;
    if (_bent || _tee || _path) { r.message = "弯头/三通/多弯头模型请使用 meshByGmsh()（结构化 C3D8 mesh() 仅用于直管）"; return r; }
    if (!isBuilt()) { r.message = "尚未 build：请先调用 build(D,t,L,...)"; return r; }
    if (p.circumDiv < 12) { r.message = "环向分段 circumDiv 须 >= 12"; return r; }
    if (p.radialLayers < 2) { r.message = "管壁径向层数须 >= 2（需求 IH-06/FR-03，等价 h <= t/2）"; return r; }
    if (p.axialDiv < 1) { r.message = "轴向分段 axialDiv 须 >= 1"; return r; }
    const Segment& s = _segments.front();
    const double hActual = s.t / p.radialLayers;  // 实际径向单元高度
    if (p.h > 0.0) {
        if (p.h > s.t * 0.5 + 1e-9) {
            r.message = "网格尺寸 h=" + fmt("%.3f", p.h) + " mm 超出壁厚方向径向尺寸上限 t/2="
                      + fmt("%.3f", s.t * 0.5) + " mm（Q-10/IH-06，PV-E001）；直管 h 为径向单元高度，"
                      + "弯头/三通 gmsh 才作特征尺寸";
            return r;
        }
        if (hActual > p.h + 1e-9 * std::max(1.0, s.t)) {
            r.message = "径向层数 " + std::to_string(p.radialLayers) + " 对应的径向高度 "
                      + fmt("%.3f", hActual) + " mm 大于目标 h=" + fmt("%.3f", p.h)
                      + " mm，请增加 radialLayers 或使用 suggestParams()";
            return r;
        }
    }
    const int Nt = p.circumDiv, Nr = p.radialLayers, Nz = p.axialDiv;
    if (Nt * Nr * Nz > kMaxElements * 4) { r.message = std::string("单元数过多，请减小网格参数"); return r; }

    const double Ro = s.D * 0.5;
    const double Ri = Ro - s.t;

    out = MeshData{};
    out.circumDiv = Nt;
    out.radialLayers = Nr;
    out.axialDiv = Nz;
    out.hMm = hActual;         // Q-10：C3D8 的 h 口径 = 壁厚方向径向单元高度（<= t/2）
    out.hFeatureSize = false;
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

namespace {

// C3D8 体积（6 个角点四面体分解，右手系为正）与单元中心 Jacobian 行列式
double hexVolume8(const std::vector<double>& n, const int* ids) {
    static const int tets[6][4] = {{0, 1, 2, 6}, {0, 2, 3, 6}, {0, 3, 7, 6}, {0, 7, 4, 6}, {0, 4, 5, 6}, {0, 5, 1, 6}};
    auto at = [&](int k) { const int i = (ids[k] - 1) * 3; return std::array<double, 3>{n[i], n[i + 1], n[i + 2]}; };
    double v = 0.0;
    for (const auto& t : tets) {
        const auto a = at(t[0]), b = at(t[1]), c = at(t[2]), d = at(t[3]);
        const double ab[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const double ac[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        const double ad[3] = {d[0] - a[0], d[1] - a[1], d[2] - a[2]};
        v += (ab[0] * (ac[1] * ad[2] - ac[2] * ad[1]) - ab[1] * (ac[0] * ad[2] - ac[2] * ad[0])
            + ab[2] * (ac[0] * ad[1] - ac[1] * ad[0])) / 6.0;
    }
    return v;
}

double hexDetJCenter(const std::vector<double>& n, const int* ids) {
    static const double xi[8] = {-1, 1, 1, -1, -1, 1, 1, -1};
    static const double et[8] = {-1, -1, 1, 1, -1, -1, 1, 1};
    static const double ze[8] = {-1, -1, -1, -1, 1, 1, 1, 1};
    double J[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    for (int a = 0; a < 8; ++a) {
        const double dN[3] = {xi[a] / 8.0, et[a] / 8.0, ze[a] / 8.0};
        const int i = (ids[a] - 1) * 3;
        for (int c = 0; c < 3; ++c) { J[c][0] += dN[0] * n[i + c]; J[c][1] += dN[1] * n[i + c]; J[c][2] += dN[2] * n[i + c]; }
    }
    return J[0][0] * (J[1][1] * J[2][2] - J[1][2] * J[2][1])
         - J[0][1] * (J[1][0] * J[2][2] - J[1][2] * J[2][0])
         + J[0][2] * (J[1][0] * J[2][1] - J[1][1] * J[2][0]);
}

struct Vec3 { double x = 0.0, y = 0.0, z = 0.0; };
Vec3 sub3(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
double dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross3(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double norm3(const Vec3& a) { return std::sqrt(dot3(a, a)); }

// 4x4 / 3x3 行列式，用于四面体外接球半径（Cramer）
double det3(const double a[3][3]) {
    return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1])
         - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0])
         + a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
}

// 四面体质量：体积 V、内切球半径 r=3V/S、外接球半径 R（解 2u·o=|u|^2 等线性方程）
void tetMetrics(const Vec3 p[4], double& vol, double& aspect, double& skew, double& jac) {
    const Vec3 u = sub3(p[1], p[0]), v = sub3(p[2], p[0]), w = sub3(p[3], p[0]);
    const double det = dot3(u, cross3(v, w));  // = 6V
    vol = det / 6.0;
    jac = det;  // 14 号/质量口径：顶点 Jacobian 行列式（6V，>0 为右手系）
    const double e[6] = {norm3(sub3(p[1], p[0])), norm3(sub3(p[2], p[0])), norm3(sub3(p[3], p[0])),
                         norm3(sub3(p[2], p[1])), norm3(sub3(p[3], p[1])), norm3(sub3(p[3], p[2]))};
    double emin = e[0], emax = e[0];
    for (double x : e) { emin = std::min(emin, x); emax = std::max(emax, x); }
    aspect = (emin > 1e-15) ? emax / emin : 1e30;
    // 四个三角形面积和
    auto area2 = [](const Vec3& a, const Vec3& b, const Vec3& c) { return norm3(cross3(sub3(b, a), sub3(c, a))); };
    const double S = 0.5 * (area2(p[0], p[1], p[2]) + area2(p[0], p[1], p[3]) + area2(p[0], p[2], p[3]) + area2(p[1], p[2], p[3]));
    const double rIn = (S > 1e-15) ? 3.0 * vol / S : 0.0;
    // 外接球：求 o 使 2(u·o)=|u|², 2(v·o)=|v|², 2(w·o)=|w|²
    double M[3][3] = {{2 * u.x, 2 * u.y, 2 * u.z}, {2 * v.x, 2 * v.y, 2 * v.z}, {2 * w.x, 2 * w.y, 2 * w.z}};
    const double rhs[3] = {dot3(u, u), dot3(v, v), dot3(w, w)};
    const double D = det3(M);
    double R = 1e30;
    if (std::fabs(D) > 1e-15) {
        double Mx[3][3], My[3][3], Mz[3][3];
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) { Mx[i][j] = M[i][j]; My[i][j] = M[i][j]; Mz[i][j] = M[i][j]; }
        for (int i = 0; i < 3; ++i) { Mx[i][0] = rhs[i]; My[i][1] = rhs[i]; Mz[i][2] = rhs[i]; }
        const Vec3 o{det3(Mx) / D, det3(My) / D, det3(Mz) / D};
        R = norm3(o);
    }
    skew = (R > 1e-15) ? 1.0 - 3.0 * rIn / R : 1.0;  // 0=正四面体，越接近 1 越扁/越尖
    if (skew < 0.0) skew = 0.0;
}

}  // namespace

BuildResult PVModelBuilder::assessMeshQuality(const MeshData& m, MeshQualityReport& rep) {
    BuildResult r;
    rep = MeshQualityReport{};
    const int M = m.elementCount();
    const int stride = m.nodesPerElement;
    if (M <= 0 || stride <= 0 || int(m.nodes.size()) < m.nodeCount() * 3) {
        r.message = "网格为空或数据不完整，无法检查质量";
        return r;
    }
    rep.elementCount = M;
    rep.minVolume = 1e30;
    double minJac = 1e30;
    bool isHex = (m.elementType == "C3D8" || stride == 8);
    for (int e = 0; e < M; ++e) {
        const int* nd = &m.elements[size_t(e) * stride];
        for (int k = 0; k < stride; ++k) {
            if (nd[k] < 1 || nd[k] > m.nodeCount()) { r.message = "单元 " + std::to_string(e + 1) + " 含非法节点号"; return r; }
        }
        if (isHex) {
            const double v = hexVolume8(m.nodes, nd);
            if (v <= 0.0) ++rep.degenerate;
            rep.minVolume = std::min(rep.minVolume, std::fabs(v));
            rep.maxVolume = std::max(rep.maxVolume, std::fabs(v));
            const double dj = hexDetJCenter(m.nodes, nd);
            minJac = std::min(minJac, dj);
            // 12 条边（局部节点序 1..8）：底 1-2-3-4、顶 5-6-7-8、竖 1-5..4-8
            static const int edges[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4},
                                             {0, 4}, {1, 5}, {2, 6}, {3, 7}};
            double emin = 1e30, emax = 0.0;
            for (const auto& ed : edges) {
                const int a = nd[ed[0]], b = nd[ed[1]];
                const Vec3 pa{m.nodes[(a - 1) * 3], m.nodes[(a - 1) * 3 + 1], m.nodes[(a - 1) * 3 + 2]};
                const Vec3 pb{m.nodes[(b - 1) * 3], m.nodes[(b - 1) * 3 + 1], m.nodes[(b - 1) * 3 + 2]};
                const double len = norm3(sub3(pa, pb));
                emin = std::min(emin, len); emax = std::max(emax, len);
            }
            if (emin > 1e-15) rep.maxAspectRatio = std::max(rep.maxAspectRatio, emax / emin);
        } else {
            Vec3 p[4];
            for (int a = 0; a < 4; ++a) {
                const int i = (nd[a] - 1) * 3;
                p[a] = {m.nodes[i], m.nodes[i + 1], m.nodes[i + 2]};
            }
            double v = 0.0, ar = 1.0, sk = 0.0, jac = 0.0;
            tetMetrics(p, v, ar, sk, jac);
            if (v <= 0.0 || jac <= 0.0) ++rep.degenerate;
            rep.minVolume = std::min(rep.minVolume, std::fabs(v));
            rep.maxVolume = std::max(rep.maxVolume, std::fabs(v));
            minJac = std::min(minJac, jac);
            rep.maxAspectRatio = std::max(rep.maxAspectRatio, ar);
            rep.maxSkewness = std::max(rep.maxSkewness, sk);
        }
    }
    rep.minJacobian = (minJac > 1e29) ? 0.0 : minJac;
    if (rep.minVolume > 1e29) rep.minVolume = 0.0;

    // 判定阈值（README §5）：Jacobian/体积 > 0 为硬条件；长宽比与四面体 Skewness 超限记问题
    if (rep.degenerate > 0) rep.issues.push_back("存在 " + std::to_string(rep.degenerate) + " 个翻转/退化单元（体积或 Jacobian <= 0）");
    if (isHex) {
        if (rep.maxAspectRatio > 200.0) rep.issues.push_back("C3D8 长宽比 " + std::to_string(rep.maxAspectRatio) + " > 200");
    } else {
        if (rep.maxAspectRatio > 20.0) rep.issues.push_back("四面体长宽比 " + std::to_string(rep.maxAspectRatio) + " > 20");
        if (rep.maxSkewness > 0.9999) rep.issues.push_back("四面体 Skewness " + std::to_string(rep.maxSkewness) + " > 0.9999（近退化单元）");
    }
    rep.passed = rep.issues.empty();
    r.ok = rep.passed;
    r.message = rep.passed ? "网格质量检查通过（无翻转单元，长宽比/Skewness 在阈值内）"
                           : "网格质量检查未通过：" + rep.issues.front();
    return r;
}

bool PVModelBuilder::exportModelInp(const MeshData& m, const std::string& path) const {
    const int stride = m.nodesPerElement > 0 ? m.nodesPerElement : 8;
    const int Nt = m.circumDiv, Nr = m.radialLayers, Nz = m.axialDiv;
    const bool structured = (Nt > 0 && Nr > 0 && Nz > 0);
    if (structured && (m.nodeCount() != Nt * (Nr + 1) * (Nz + 1) || m.elementCount() != Nt * Nr * Nz)) return false;
    if (m.nodeCount() == 0 || m.elementCount() == 0) return false;

    std::ofstream f = pvpath::openOut(path);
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

    // 端面按所属端节点集分类，供弯头/三通 configured 工况施加端盖压力（CalculiX *SURFACE）。
    std::vector<std::pair<int, int>> leftFaces, rightFaces, branchFaces;
    for (size_t i = 0; i + 1 < m.endFaces.size(); i += 2) {
        const int eid = m.endFaces[i];
        const int face = m.endFaces[i + 1];
        if (eid < 1 || size_t(eid - 1) >= m.elementIds.size() || m.elementIds[size_t(eid - 1)] != eid)
            continue;
        const size_t base = size_t(eid - 1) * size_t(stride);
        const int corners = (stride == 10) ? 4 : stride;
        bool onLeft = false, onRight = false, onBranch = false;
        for (int k = 0; k < corners && k < stride; ++k) {
            const int nid = m.elements[base + size_t(k)];
            if (std::binary_search(left.begin(), left.end(), nid)) onLeft = true;
            if (std::binary_search(right.begin(), right.end(), nid)) onRight = true;
            if (std::binary_search(m.branchEndNodes.begin(), m.branchEndNodes.end(), nid)) onBranch = true;
        }
        if (onLeft) leftFaces.emplace_back(eid, face);
        else if (onRight) rightFaces.emplace_back(eid, face);
        else if (onBranch) branchFaces.emplace_back(eid, face);
    }
    auto writeFaces = [&f](const char* name, const std::vector<std::pair<int, int>>& faces) {
        if (faces.empty()) return;
        f << "*SURFACE, TYPE=ELEMENT, NAME=" << name << "\n";
        for (const auto& p : faces) f << p.first << ", S" << p.second << "\n";
    };
    writeFaces("left_end", leftFaces);
    writeFaces("right_end", rightFaces);
    writeFaces("branch_end", branchFaces);
    return bool(f);
}

bool PVModelBuilder::exportMeshInp(const MeshData& m, const std::string& path) const {
    const int stride = m.nodesPerElement > 0 ? m.nodesPerElement : 8;
    std::ofstream f = pvpath::openOut(path);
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

bool PVModelBuilder::exportMeshBdf(const MeshData& m, const std::string& path) const {
    if (m.nodeCount() <= 0 || m.elementCount() <= 0 || path.empty()) return false;
    std::ofstream f = pvpath::openOut(path);
    if (!f) return false;
    const std::string ele = m.elementType;
    const int stride = m.nodesPerElement > 0 ? m.nodesPerElement : 8;
    int cornerCount = 4;
    const char* card = "CTETRA";
    if (ele == "C3D8" || stride == 8) { cornerCount = 8; card = "CHEXA"; }
    else if (ele == "C3D4" || stride == 4) { cornerCount = 4; card = "CTETRA"; }
    else if (ele == "C3D10" || stride == 10) { cornerCount = 4; card = "CTETRA"; }
    else return false;

    // FastCAE's Nastran BDF reader expects fixed 8-column fields and BEGIN BULK as first card
    // (free comma/space format or leading "$" may fail with "read node/element err").
    auto coord8 = [](double v) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.3f", v);
        if (std::strlen(buf) > 8)  // very long coordinates: 3 significant scientific digits, still 8 cols
            std::snprintf(buf, sizeof(buf), "%.2e", v);
        char out[40];
        std::snprintf(out, sizeof(out), "%8s", buf);
        return std::string(out);
    };
    f << "BEGIN BULK\n";
    for (int i = 0; i < m.nodeCount(); ++i) {
        const int nid = m.nodeIds[i];
        const double x = m.nodes[size_t(i) * 3];
        const double y = m.nodes[size_t(i) * 3 + 1];
        const double z = m.nodes[size_t(i) * 3 + 2];
        char head[80];
        std::snprintf(head, sizeof(head), "%-8s%8d%8d", "GRID", nid, 0);
        f << head << coord8(x) << coord8(y) << coord8(z) << "       0       0\n";
    }
    for (int e = 0; e < m.elementCount(); ++e) {
        char line[200];
        int used = std::snprintf(line, sizeof(line), "%-8s%8d%8d", card, m.elementIds[e], 1);
        for (int k = 0; k < cornerCount; ++k) {
            used += std::snprintf(line + used, sizeof(line) - size_t(used), "%8d", m.elements[size_t(e) * stride + k]);
        }
        std::snprintf(line + used, sizeof(line) - size_t(used), "\n");
        f << line;
    }
    f << "ENDDATA\n";
    return bool(f);
}

}  // namespace PV
