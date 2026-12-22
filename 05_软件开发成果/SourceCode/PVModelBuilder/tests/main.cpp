// PVModelBuilderTests: 几何/网格模块自测（FR-01 / FR-03 初版断言）
// 说明：输出用 ASCII，避免控制台代码页导致乱码；用例编号对应 docs/测试用例-T.md T-001 / T-002。
#include "PVModelBuilder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace PV;

static int gPass = 0, gFail = 0;
static void CHECK(bool ok, const std::string& name) {
    if (ok) { ++gPass; std::printf("PASS  %s\n", name.c_str()); }
    else    { ++gFail; std::printf("FAIL  %s\n", name.c_str()); }
}

static double hexVol(const std::vector<double>& n, const int* ids) {
    static const int tets[6][4] = {{0, 1, 2, 6}, {0, 2, 3, 6}, {0, 3, 7, 6}, {0, 7, 4, 6}, {0, 4, 5, 6}, {0, 5, 1, 6}};
    auto p = [&](int k) { int i = (ids[k] - 1) * 3; return std::array<double, 3>{n[i], n[i + 1], n[i + 2]}; };
    double v = 0.0;
    for (const auto& t : tets) {
        auto a = p(t[0]), b = p(t[1]), c = p(t[2]), d = p(t[3]);
        double ab[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        double ac[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        double ad[3] = {d[0] - a[0], d[1] - a[1], d[2] - a[2]};
        v += (ab[0] * (ac[1] * ad[2] - ac[2] * ad[1]) - ab[1] * (ac[0] * ad[2] - ac[2] * ad[0])
            + ab[2] * (ac[0] * ad[1] - ac[1] * ad[0])) / 6.0;
    }
    return v;
}

// C3D8 中心 Jacobian 行列式（>0 表示右手系、单元未翻转）
static double detJCenter(const std::vector<double>& n, const int* ids) {
    // 局部节点坐标：1(-,-,-) 2(+,-,-) 3(+,+,-) 4(-,+,-) 5(-,-,+) 6(+,-,+) 7(+,+,+) 8(-,+,+)
    static const double xi[8] = {-1, 1, 1, -1, -1, 1, 1, -1};
    static const double et[8] = {-1, -1, 1, 1, -1, -1, 1, 1};
    static const double ze[8] = {-1, -1, -1, -1, 1, 1, 1, 1};
    double J[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    for (int a = 0; a < 8; ++a) {
        // 形函数在单元中心 (0,0,0) 的偏导：dN_a/dξ = ξ_a/8 等
        const double dN[3] = {xi[a] / 8.0, et[a] / 8.0, ze[a] / 8.0};
        int i = (ids[a] - 1) * 3;
        for (int c = 0; c < 3; ++c) { J[c][0] += dN[0] * n[i + c]; J[c][1] += dN[1] * n[i + c]; J[c][2] += dN[2] * n[i + c]; }
    }
    return J[0][0] * (J[1][1] * J[2][2] - J[1][2] * J[2][1])
         - J[0][1] * (J[1][0] * J[2][2] - J[1][2] * J[2][0])
         + J[0][2] * (J[1][0] * J[2][1] - J[1][1] * J[2][0]);
}

int main() {
    // ---------- T-001 几何建模：D=1000, t=10, L=3000 ----------
    PVModelBuilder b;
    BuildResult r = b.build(1000.0, 10.0, 3000.0);
    CHECK(r.ok, "T-001 build(D=1000,t=10,L=3000) ok");
    CHECK(r.warnings.empty(), "T-001 no warnings for t<=D/20");

    MeshParams p;
    p.circumDiv = 48; p.radialLayers = 3; p.axialDiv = 10;
    MeshData m;
    r = b.mesh(p, m);
    CHECK(r.ok, "T-001 mesh ok (48x3x10)");
    CHECK(m.nodeCount() == 48 * 4 * 11, "T-001 node count = 48*4*11 = 2112");
    CHECK(m.elementCount() == 48 * 3 * 10, "T-001 element count = 48*3*10 = 1440");
    CHECK((int)m.innerFaces.size() / 2 == 48 * 10, "T-001 inner face count = Nt*Nz = 480");
    CHECK((int)m.endFaces.size() / 2 == 2 * 48 * 3, "T-001 end face count = 2*Nt*Nr = 288");

    double rmin = 1e9, rmax = 0.0, zmin = 1e9, zmax = -1e9;
    for (int i = 0; i < m.nodeCount(); ++i) {
        double x = m.nodes[i * 3], y = m.nodes[i * 3 + 1], z = m.nodes[i * 3 + 2];
        double rr = std::sqrt(x * x + y * y);
        rmin = std::min(rmin, rr); rmax = std::max(rmax, rr);
        zmin = std::min(zmin, z);  zmax = std::max(zmax, z);
    }
    CHECK(std::fabs(rmax * 2.0 - 1000.0) / 1000.0 <= 0.001, "T-001 outer diameter error <= 0.1%");
    CHECK(std::fabs((rmax - rmin) - 10.0) <= 1e-6, "T-001 wall thickness == 10 mm");
    CHECK(std::fabs(zmax - zmin - 3000.0) <= 1e-6, "T-001 length == 3000 mm");

    double vol = 0.0, minAbs = 1e9, maxAbs = 0.0;
    for (int e = 0; e < m.elementCount(); ++e) {
        double v = hexVol(m.nodes, &m.elements[e * 8]);
        vol += v; minAbs = std::min(minAbs, v); maxAbs = std::max(maxAbs, v);
    }
    const double kPi = 3.14159265358979323846;
    const double vAnalytic = kPi / 4.0 * (1000.0 * 1000.0 - 980.0 * 980.0) * 3000.0;
    // 48 边形近似圆截面：多边形面积 = Nt/2 * r^2 * sin(2pi/Nt) ≈ 0.9971*pi*r^2 -> 体积约 -0.29%
    CHECK(std::fabs(vol - vAnalytic) / vAnalytic <= 0.005, "T-001 mesh volume within 0.5% of analytic");
    CHECK(minAbs > 0.0, "T-001 all hex volumes positive (orientation ok)");

    bool jacOk = true;
    for (int e = 0; e < m.elementCount(); ++e) if (detJCenter(m.nodes, &m.elements[e * 8]) <= 0.0) jacOk = false;
    CHECK(jacOk, "T-001 all elements Jacobian(det) > 0 at center");

    // ---------- T-002 网格生成：Gmsh 前的结构化直管网格（DN500 基准） ----------
    PVModelBuilder b2;
    r = b2.build(508.0, 10.0, 50000.0);
    CHECK(r.ok, "T-002 build(DN500, L=50m) ok");
    MeshParams q = PVModelBuilder::suggestParams(508.0, 10.0, 50000.0, 20.0);
    CHECK(q.radialLayers >= 2, "T-002 radial layers >= 2");
    CHECK(q.circumDiv * q.radialLayers * q.axialDiv <= 50000, "T-002 elements <= 50000 (NF-01)");
    MeshData m2;
    r = b2.mesh(q, m2);
    CHECK(r.ok, "T-002 mesh ok with h=20mm suggested params");
    CHECK(m2.radialLayers >= 2, "T-002 mesh radial layers >= 2");

    MeshParams q5 = PVModelBuilder::suggestParams(508.0, 10.0, 50000.0, 5.0);
    CHECK(q5.radialLayers >= 2 && q5.circumDiv * q5.radialLayers * q5.axialDiv <= 50000,
          "T-002 h=5mm still respects radial>=2 and 50000 element cap");

    // DN500 短管基准（与 CalculiX 实测网格一致：48x3x10）
    PVModelBuilder b3;
    r = b3.build(508.0, 10.0, 3000.0);
    MeshData m3;
    MeshParams p3; p3.circumDiv = 48; p3.radialLayers = 3; p3.axialDiv = 10;
    r = b3.mesh(p3, m3);
    CHECK(r.ok && m3.nodeCount() == 2112 && m3.elementCount() == 1440, "DN500 benchmark mesh 2112 nodes / 1440 elems (CalculiX verified)");
    CHECK(m3.innerFaces.size() >= 2 && m3.innerFaces[0] == 1 && m3.innerFaces[1] == 6, "DN500 inner face[0] = (elem 1, face 6)");
    bool faceOk = true;
    for (size_t i = 0; i + 1 < m3.innerFaces.size(); i += 2) {
        int eid = m3.innerFaces[i], f = m3.innerFaces[i + 1];
        if (eid < 1 || eid > m3.elementCount() || f != 6) faceOk = false;
    }
    for (size_t i = 0; i + 1 < m3.endFaces.size(); i += 2) {
        int eid = m3.endFaces[i], f = m3.endFaces[i + 1];
        if (eid < 1 || eid > m3.elementCount() || (f != 1 && f != 2)) faceOk = false;
    }
    CHECK(faceOk, "DN500 all inner/end face ids valid");

    bool exported = b3.exportMeshInp(m3, "pipe_mesh_demo.inp");
    CHECK(exported, "DN500 export mesh-only .inp (pipe_mesh_demo.inp)");

    // 对接 4 号 adapter（feature/solve-calculix）：模型片段需含 ALL_ELEMENTS / inner_wall(S6) / left_end / right_end
    bool exportedModel = b3.exportModelInp(m3, "pipe_model_demo.inp");
    CHECK(exportedModel, "DN500 export adapter model .inp (pipe_model_demo.inp)");
    {
        std::ifstream in("pipe_model_demo.inp");
        std::stringstream ss; ss << in.rdbuf();
        const std::string txt = ss.str();
        CHECK(txt.find("*ELEMENT, TYPE=C3D8, ELSET=ALL_ELEMENTS") != std::string::npos, "model inp has ELSET=ALL_ELEMENTS");
        CHECK(txt.find("*NSET, NSET=left_end") != std::string::npos && txt.find("*NSET, NSET=right_end") != std::string::npos,
              "model inp has NSET left_end / right_end");
        CHECK(txt.find("*SURFACE, TYPE=ELEMENT, NAME=inner_wall") != std::string::npos, "model inp has SURFACE inner_wall");
        CHECK(txt.find("1, S6") != std::string::npos, "model inp inner_wall uses C3D8 S6 faces");
    }

    // ---------- 非法输入与告警（对应 T-008/T-010 边界/异常口径） ----------
    CHECK(!PVModelBuilder().build(50.0, 10.0, 3000.0).ok, "reject D=50 (<60)");
    CHECK(!PVModelBuilder().build(508.0, 0.5, 3000.0).ok, "reject t=0.5 (<1)");
    CHECK(!PVModelBuilder().build(508.0, 60.0, 3000.0).ok, "reject t=60 (>50)");
    CHECK(!PVModelBuilder().build(508.0, 254.0, 3000.0).ok, "reject t>=D/2");
    CHECK(!PVModelBuilder().build(508.0, 10.0, 0.0).ok, "reject L=0");
    BuildResult w = PVModelBuilder().build(508.0, 30.0, 3000.0);
    CHECK(w.ok && !w.warnings.empty(), "warn (not block) when t > D/20 (thin-wall assumption)");
    BuildResult e1 = PVModelBuilder().build(508.0, 10.0, 3000.0, {Fitting{}});
    CHECK(e1.ok, "elbow default Rb=0 -> treated as 1.5D long radius, accepted");
    Fitting shortElbow; shortElbow.Rb = 0.8 * 508.0;
    BuildResult e2 = PVModelBuilder().build(508.0, 10.0, 3000.0, {shortElbow});
    CHECK(!e2.ok, "reject elbow Rb=0.8D (<1.0D, PV-E008)");
    Fitting shortR; shortR.Rb = 1.2 * 508.0;
    BuildResult e3 = PVModelBuilder().build(508.0, 10.0, 3000.0, {shortR});
    CHECK(e3.ok && !e3.warnings.empty(), "warn (not block) short-radius elbow 1.2D");

    PVModelBuilder bad; bad.build(508.0, 10.0, 3000.0);
    MeshParams pb; pb.circumDiv = 48; pb.radialLayers = 1; pb.axialDiv = 10;
    MeshData mb;
    CHECK(!bad.mesh(pb, mb).ok, "reject mesh radialLayers=1 (<2)");
    pb.radialLayers = 3; pb.circumDiv = 8;
    CHECK(!bad.mesh(pb, mb).ok, "reject mesh circumDiv=8 (<12)");

    std::printf("\n---- summary ----\nPASS: %d   FAIL: %d   total: %d\n", gPass, gFail, gPass + gFail);
    return gFail == 0 ? 0 : 1;
}
