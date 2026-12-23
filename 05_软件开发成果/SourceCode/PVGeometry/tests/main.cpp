// PVModelBuilderTests: 几何/网格模块自测（FR-01 / FR-03 / FR-02 导入，仅直管）
// 说明：输出用 ASCII，避免控制台代码页导致乱码；用例编号对应 docs/测试用例-T.md T-001 / T-002。
// Q-10 口径：直管 C3D8 的 h = 壁厚方向径向单元高度（0 < h <= t/2）。
#include "PVModelBuilder.h"

#include <BRepPrimAPI_MakeBox.hxx>
#include <IGESControl_Writer.hxx>
#include <gp_Pnt.hxx>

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
    CHECK(std::fabs(m.hMm - 10.0 / 3.0) < 1e-9, "T-001 hMm = radial height t/Nr = 10/3 mm (Q-10)");
    {
        MeshQualityReport qr;
        BuildResult qres = PVModelBuilder::assessMeshQuality(m, qr);
        CHECK(qres.ok && qr.passed && qr.degenerate == 0, "T-001 structured C3D8 mesh quality passed (no inverted elems)");
        std::printf("  [quality T-001] elements=%d maxAspectRatio=%.2f minJac=%.4g maxSkew=%.4f\n",
                    qr.elementCount, qr.maxAspectRatio, qr.minJacobian, qr.maxSkewness);
    }

    // ---------- T-002 网格生成（Q-10 口径） ----------
    // 直管 C3D8：h 为壁厚方向径向单元高度，0 < h <= t/2（DN500 t=10 -> h<=5）；环/轴向密度自动推导
    PVModelBuilder b2;
    r = b2.build(508.0, 10.0, 50000.0);
    CHECK(r.ok, "T-002 build(DN500, L=50m) ok");
    MeshParams q20 = PVModelBuilder::suggestParams(508.0, 10.0, 50000.0, 20.0);
    CHECK(!q20.valid && q20.h == 0.0, "T-002 reject straight-pipe h=20mm > t/2=5mm (Q-10/IH-06)");
    MeshParams q5 = PVModelBuilder::suggestParams(508.0, 10.0, 50000.0, 5.0);
    CHECK(q5.valid && std::fabs(q5.h - 5.0) < 1e-12, "T-002 suggestParams(DN500,h=5mm) valid (h<=t/2)");
    CHECK(q5.radialLayers == 2 && q5.radialLayers >= 2, "T-002 h=5mm -> radialLayers=ceil(t/h)=2");
    CHECK(q5.circumDiv * q5.radialLayers * q5.axialDiv <= 50000, "T-002 h=5mm respects 50000 element cap (NF-01)");
    MeshData m2;
    r = b2.mesh(q5, m2);
    CHECK(r.ok && std::fabs(m2.hMm - 5.0) < 1e-9, "T-002 straight C3D8 mesh uses h=5mm radial height");
    CHECK(m2.radialLayers >= 2, "T-002 mesh radial layers >= 2");

    MeshParams q25 = PVModelBuilder::suggestParams(508.0, 10.0, 50000.0, 2.5);
    CHECK(q25.valid && q25.radialLayers == 4 && q25.circumDiv * q25.radialLayers * q25.axialDiv <= 50000,
          "T-002 h=2.5mm -> radialLayers=4, still <=50000 elements");

    MeshParams badH; badH.h = 20.0; badH.radialLayers = 2; badH.circumDiv = 48; badH.axialDiv = 10;
    MeshData badM;
    r = b2.mesh(badH, badM);
    CHECK(!r.ok && r.message.find("PV-E001") != std::string::npos, "T-002 mesh() rejects straight C3D8 h=20mm > t/2 (PV-E001)");
    MeshParams badH2; badH2.h = 2.0; badH2.radialLayers = 2; badH2.circumDiv = 48; badH2.axialDiv = 10;
    CHECK(!b2.mesh(badH2, badM).ok, "T-002 mesh() rejects radialLayers=2 with actual height 5mm > h=2mm");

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

    // 对接 4 号 adapter：模型片段需含 ALL_ELEMENTS / inner_wall(S6) / left_end / right_end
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
        CHECK(txt.find("branch_end") == std::string::npos, "model inp has no branch_end (straight pipe only)");
    }

    // ---------- 非法输入与告警（对应 T-008/T-010 边界/异常口径） ----------
    CHECK(!PVModelBuilder().build(50.0, 10.0, 3000.0).ok, "reject D=50 (<60)");
    CHECK(!PVModelBuilder().build(508.0, 0.5, 3000.0).ok, "reject t=0.5 (<1)");
    CHECK(!PVModelBuilder().build(508.0, 60.0, 3000.0).ok, "reject t=60 (>50)");
    CHECK(!PVModelBuilder().build(508.0, 254.0, 3000.0).ok, "reject t>=D/2");
    CHECK(!PVModelBuilder().build(508.0, 10.0, 0.0).ok, "reject L=0");
    BuildResult w = PVModelBuilder().build(508.0, 30.0, 3000.0);
    CHECK(w.ok && !w.warnings.empty(), "warn (not block) when t > D/20 (thin-wall assumption)");
    {
        std::vector<Segment> two = {Segment{508.0, 10.0, 1500.0, 0.0}, Segment{508.0, 10.0, 1500.0, 0.0}};
        CHECK(!PVModelBuilder().build(two).ok, "reject multi-segment build (V1.0 straight single segment only)");
    }

    PVModelBuilder bad; bad.build(508.0, 10.0, 3000.0);
    MeshParams pb; pb.circumDiv = 48; pb.radialLayers = 1; pb.axialDiv = 10;
    MeshData mb;
    CHECK(!bad.mesh(pb, mb).ok, "reject mesh radialLayers=1 (<2)");
    pb.radialLayers = 3; pb.circumDiv = 8;
    CHECK(!bad.mesh(pb, mb).ok, "reject mesh circumDiv=8 (<12)");

    // ---------- FR-02：直管 INP 回读 / BDF / IGES / 异常 ----------
    {
        PVModelBuilder io;
        MeshData imp;
        BuildResult r1 = io.importMeshInp("pipe_model_demo.inp", imp);
        CHECK(r1.ok && imp.elementType == "C3D8" && imp.nodesPerElement == 8, "FR-02 importMeshInp(C3D8 straight) ok");
        CHECK(imp.nodeCount() == 2112 && imp.elementCount() == 1440, "FR-02 importMeshInp straight 2112 nodes / 1440 elems");
        CHECK(imp.innerFaces.size() / 2 == 480 && (int)imp.leftEndNodes.size() == 192 && (int)imp.rightEndNodes.size() == 192,
              "FR-02 importMeshInp straight recovers sets (480 faces / 192+192 nodes)");
        GeometryInfo g0;
        CHECK(!io.importMeshInp("no_such_file.inp", imp).ok, "FR-02 importMeshInp missing file rejected");
        CHECK(!io.importGeometry("no_such_file.step", g0).ok, "FR-02 importGeometry missing file rejected");

        {
            std::ofstream b("tet_box.bdf");
            b << "BEGIN BULK\nGRID,1,,0.0,0.0,0.0\nGRID,2,,10.0,0.0,0.0\nGRID,3,,0.0,10.0,0.0\nGRID,4,,0.0,0.0,10.0\nCTETRA,1,1,1,2,3,4\nENDDATA\n";
        }
        MeshData bm; BuildResult rb = io.importMeshBdf("tet_box.bdf", bm);
        CHECK(rb.ok && bm.elementType == "C3D4" && bm.nodeCount() == 4 && bm.elementCount() == 1, "FR-02 importMeshBdf(CTETRA single tet) ok");

        {
            BRepPrimAPI_MakeBox box(gp_Pnt(0, 0, 0), 10.0, 20.0, 30.0);
            IGESControl_Writer writer;
            writer.AddShape(box.Shape());
            writer.ComputeModel();
            writer.Write("box_test.igs");
        }
        GeometryInfo gi; BuildResult rg = io.importGeometry("box_test.igs", gi);
        // IGES 无实体拓扑概念（BRep 以曲面片传递）：按面/面积校验；STEP 才带 Solid 与体积
        CHECK(rg.ok && gi.valid && gi.faces >= 6 && std::fabs(gi.area_mm2 - 2200.0) < 1e-3, "FR-02 importGeometry(IGES box 10x20x30) faces>=6 & area=2200");
    }

    std::printf("\n---- summary ----\nPASS: %d   FAIL: %d   total: %d\n", gPass, gFail, gPass + gFail);
    return gFail == 0 ? 0 : 1;
}
