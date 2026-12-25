// PVModelBuilderTests: 几何/网格模块自测（FR-01 / FR-03 初版断言）
// 说明：输出用 ASCII，避免控制台代码页导致乱码；用例编号对应 docs/测试用例-T.md T-001 / T-002。
// Q-10 口径：直管 C3D8 的 h = 壁厚方向径向单元高度（0 < h <= t/2）；弯头/三通 gmsh 的 h = 特征尺寸。
#include "PVModelBuilder.h"

#include <BRepPrimAPI_MakeBox.hxx>
#include <IGESControl_Writer.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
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
    CHECK(std::fabs(m.hMm - 10.0 / 3.0) < 1e-9 && !m.hFeatureSize, "T-001 hMm = radial height t/Nr = 10/3 mm (Q-10)");
    {
        // 3 号 STEP 导出接口（供 FastCAE FITK 几何命令 FGTImport 使用）
        BuildResult ser = b.exportGeometryStep("pipe_straight_demo.step");
        CHECK(ser.ok, "T-001 exportGeometryStep(straight) ok");
        GeometryInfo sgi;
        BuildResult srg = b.importGeometry("pipe_straight_demo.step", sgi);
        const double vExactStraight = kPi / 4.0 * (1000.0 * 1000.0 - 980.0 * 980.0) * 3000.0;
        CHECK(srg.ok && sgi.solids == 1 && sgi.valid
              && std::fabs(sgi.volume_mm3 - vExactStraight) / vExactStraight < 1e-4,
              "T-001 straight STEP solids=1 & volume matches analytic (<0.01%)");
    }
    {
        MeshQualityReport qr;
        BuildResult qres = PVModelBuilder::assessMeshQuality(m, qr);
        CHECK(qres.ok && qr.passed && qr.degenerate == 0, "T-001 structured C3D8 mesh quality passed (no inverted elems)");
        std::printf("  [quality T-001] elements=%d maxAspectRatio=%.2f minJac=%.4g maxSkew=%.4f\n",
                    qr.elementCount, qr.maxAspectRatio, qr.minJacobian, qr.maxSkewness);
    }

    {
        // FastCAE 网格视图：导出固定 8 列 Nastran BDF（FastCAE Import Mesh 可读）
        const bool bdfOk = b.exportMeshBdf(m, "pipe_straight_demo.bdf");
        CHECK(bdfOk, "T-001 exportMeshBdf(straight C3D8 -> CHEXA) ok");
        std::ifstream bf("pipe_straight_demo.bdf");
        std::stringstream bs; bs << bf.rdbuf();
        const std::string bt = bs.str();
        CHECK(bt.rfind("BEGIN BULK", 0) == 0 && bt.find("GRID") != std::string::npos
              && bt.find("CHEXA") != std::string::npos && bt.find("ENDDATA") != std::string::npos,
              "T-001 BDF starts with BEGIN BULK and has GRID / CHEXA / ENDDATA (no leading comment card)");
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
    CHECK(r.ok && std::fabs(m2.hMm - 5.0) < 1e-9 && !m2.hFeatureSize, "T-002 straight C3D8 mesh uses h=5mm radial height");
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

    // ---------- v0.2 单弯头：OCC 实体 + gmsh 四面体（C3D10 / C3D4） ----------
    {
        PVModelBuilder bb;
        BuildResult rb = bb.buildBentPipe(100.0, 5.0, 150.0, 90.0, 150.0, 150.0);
        CHECK(rb.ok, "v0.2 buildBentPipe(D=100,t=5,L1=150,90deg,Rb=150,L2=150) ok");
        CHECK(PVModelBuilder().buildBentPipe(100.0, 5.0, 150.0, 45.0, 150.0, 150.0).ok, "v0.2 buildBentPipe(45deg) ok");
        CHECK(!PVModelBuilder().buildBentPipe(100.0, 5.0, 150.0, 30.0, 150.0, 150.0).ok, "v0.2 reject bend angle 30deg");
        CHECK(!PVModelBuilder().buildBentPipe(100.0, 5.0, 150.0, 90.0, 80.0, 150.0).ok, "v0.2 reject Rb=0.8D (PV-E008)");
        BuildResult bw = PVModelBuilder().buildBentPipe(100.0, 5.0, 150.0, 90.0, 120.0, 150.0);
        CHECK(bw.ok && !bw.warnings.empty(), "v0.2 warn short-radius bend Rb=1.2D");
        MeshData bm;
        CHECK(!bb.mesh(p3, bm).ok, "v0.2 structured mesh() rejects bent model (use meshByGmsh)");

        // ---------- V2.0 整改：单弯头结构化六面体 C3D8（壁厚径向多层，界面默认单弯管） ----------
        {
            MeshParams mh; mh.h = 20.0;
            MeshData hm;
            BuildResult rh = bb.meshBentHex(mh, hm);
            CHECK(rh.ok, "V2.0 meshBentHex(C3D8 structured, h=20) ok :: " + rh.message);
            CHECK(rh.ok && hm.elementType == "C3D8" && hm.nodesPerElement == 8 && !hm.secondOrder,
                  "V2.0 bent hex element type C3D8");
            CHECK(rh.ok && hm.radialLayers >= 2 && (5.0 / hm.radialLayers) <= 2.5 + 1e-12 && hm.hFeatureSize,
                  "V2.0 bent hex radial layers >=2 with t/Nr <= t/2 (Q-10)");
            CHECK(rh.ok && hm.nodeCount() == hm.circumDiv * (hm.radialLayers + 1) * (hm.axialDiv + 1)
                      && hm.elementCount() == hm.circumDiv * hm.radialLayers * hm.axialDiv,
                  "V2.0 bent hex node/element counts consistent with Nt/Nr/Ns");
            CHECK(rh.ok && !hm.innerFaces.empty() && !hm.leftEndNodes.empty() && !hm.rightEndNodes.empty(),
                  "V2.0 bent hex inner_faces/left_end/right_end non-empty");
            {
                double xmin = 1e9, xmax = -1e9, ymin = 1e9, ymax = -1e9, zmin = 1e9, zmax = -1e9;
                for (int i = 0; i < hm.nodeCount(); ++i) {
                    const double x = hm.nodes[i * 3], y = hm.nodes[i * 3 + 1], z = hm.nodes[i * 3 + 2];
                    xmin = std::min(xmin, x); xmax = std::max(xmax, x); ymin = std::min(ymin, y); ymax = std::max(ymax, y);
                    zmin = std::min(zmin, z); zmax = std::max(zmax, z);
                }
                CHECK(std::fabs(xmin + 50.0) < 1e-6 && std::fabs(xmax - 300.0) < 1e-6
                      && std::fabs(ymin + 50.0) < 1e-6 && std::fabs(ymax - 50.0) < 1e-6
                      && std::fabs(zmin) < 1e-6 && std::fabs(zmax - 350.0) < 1e-6,
                      "V2.0 bent hex bbox matches analytic [0,350]x[-50,50]x[-50,300]");
            }
            {
                MeshQualityReport qh;
                BuildResult qhr = PVModelBuilder::assessMeshQuality(hm, qh);
                CHECK(qhr.ok && qh.passed && qh.degenerate == 0,
                      "V2.0 bent hex mesh quality passed (C3D8 thresholds README §5)");
                std::printf("  [quality bent hex h=20] elements=%d nodes=%d Nt=%d Nr=%d Ns=%d AR=%.3f minJac=%.4g\n",
                            qh.elementCount, hm.nodeCount(), hm.circumDiv, hm.radialLayers, hm.axialDiv,
                            qh.maxAspectRatio, qh.minJacobian);
            }
            const bool expH = bb.exportModelInp(hm, "pipe_bend_hex_demo.inp");
            CHECK(expH, "V2.0 bent hex exportModelInp (pipe_bend_hex_demo.inp) ok");
            {
                std::ifstream in("pipe_bend_hex_demo.inp");
                std::stringstream ss; ss << in.rdbuf();
                const std::string txt = ss.str();
                CHECK(txt.find("*ELEMENT, TYPE=C3D8, ELSET=ALL_ELEMENTS") != std::string::npos
                      && txt.find("*SURFACE, TYPE=ELEMENT, NAME=inner_wall") != std::string::npos
                      && txt.find(", S3") != std::string::npos,
                      "V2.0 bent hex inp has TYPE=C3D8 + inner_wall S3 + end surfaces");
                MeshData himp; BuildResult hri = bb.importMeshInp("pipe_bend_hex_demo.inp", himp);
                CHECK(hri.ok && himp.elementType == "C3D8" && himp.elementCount() == hm.elementCount()
                      && himp.nodeCount() == hm.nodeCount()
                      && himp.innerFaces == hm.innerFaces && himp.leftEndNodes == hm.leftEndNodes
                      && himp.rightEndNodes == hm.rightEndNodes,
                      "V2.0 bent hex importMeshInp roundtrip matches");
            }
            MeshParams mh2; mh2.h = 10.0; MeshData hm2;
            BuildResult rh2 = bb.meshBentHex(mh2, hm2);
            CHECK(rh2.ok && hm2.elementCount() > hm.elementCount(), "V2.0 bent hex h=10 has more elements than h=20");
        }

        const char* envGmsh = std::getenv("PV_GMSH_EXE");
        const std::string gmshExe = envGmsh ? std::string(envGmsh)
            : std::string("E:/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe");
        const bool hasGmsh = std::ifstream(gmshExe).good();
        CHECK(hasGmsh, "gmsh.exe found for bent-pipe mesh test");

        if (hasGmsh) {
            MeshParams mp; mp.h = 20.0; mp.secondOrder = true;  // T-002：Gmsh 单元尺寸 20mm（特征尺寸）
            BuildResult rg = bb.meshByGmsh(mp, bm, "pipe_bend_work", gmshExe);
            CHECK(rg.ok, "T-002/v0.2 meshByGmsh(C3D10, h=20mm feature size) ok :: " + rg.message);
            if (rg.ok) {
                CHECK(bm.elementType == "C3D10" && bm.nodesPerElement == 10 && bm.secondOrder, "v0.2 element type C3D10 second-order tet");
                CHECK(bm.nodeCount() > 500 && bm.elementCount() > 500, "v0.2 bent mesh nodes/elements generated");
                CHECK(bm.innerFaces.size() % 2 == 0 && bm.innerFaces.size() >= 2, "v0.2 bent mesh inner_faces non-empty");
                CHECK(!bm.leftEndNodes.empty() && !bm.rightEndNodes.empty(), "v0.2 bent mesh left_end/right_end node sets non-empty");
                CHECK(std::fabs(bm.hMm - 20.0) < 1e-12 && bm.hFeatureSize, "T-002 gmsh h=20mm recorded as feature size (Q-10)");
                {
                    MeshQualityReport qg;
                    BuildResult qres = PVModelBuilder::assessMeshQuality(bm, qg);
                    CHECK(qres.ok && qg.passed && qg.degenerate == 0, "T-002 gmsh C3D10 mesh quality passed (thresholds README §5)");
                    std::printf("  [quality T-002 h=20] elements=%d maxAspectRatio=%.3f maxSkew=%.4f minJac=%.4g minVol=%.4g maxVol=%.4g\n",
                                qg.elementCount, qg.maxAspectRatio, qg.maxSkewness, qg.minJacobian, qg.minVolume, qg.maxVolume);
                }
                // T-002 网格质量对比：同一弯头 h=20mm vs h=10mm（加密一倍）
                {
                    MeshData bm10;
                    MeshParams mp10; mp10.h = 10.0; mp10.secondOrder = true;
                    BuildResult rg10 = bb.meshByGmsh(mp10, bm10, "pipe_bend_work_h10", gmshExe);
                    CHECK(rg10.ok, "T-002 gmsh C3D10 h=10mm comparison mesh ok");
                    if (rg10.ok) {
                        MeshQualityReport q10;
                        BuildResult q10r = PVModelBuilder::assessMeshQuality(bm10, q10);
                        CHECK(q10r.ok && q10.passed && q10.degenerate == 0, "T-002 h=10mm mesh quality passed");
                        CHECK(bm10.elementCount() > bm.elementCount(), "T-002 h=10mm has more elements than h=20mm");
                        std::printf("  [quality T-002 h=10] elements=%d maxAspectRatio=%.3f maxSkew=%.4f minJac=%.4g minVol=%.4g maxVol=%.4g\n",
                                    q10.elementCount, q10.maxAspectRatio, q10.maxSkewness, q10.minJacobian, q10.minVolume, q10.maxVolume);
                    }
                }

                // node id -> index
                std::unordered_map<int, int> id2idx;
                for (int i = 0; i < bm.nodeCount(); ++i) id2idx[bm.nodeIds[i]] = i;
                auto px = [&](int nid, int c) { return bm.nodes[id2idx[nid] * 3 + c]; };

                // 几何一致性：包围盒（D=100,Ro=50,L1=150,Rb=150,L2=150,90deg）x[-50,300] y[-50,50] z[0,350]
                double xmin = 1e9, xmax = -1e9, ymin = 1e9, ymax = -1e9, zmin = 1e9, zmax = -1e9;
                for (int i = 0; i < bm.nodeCount(); ++i) {
                    const double x = bm.nodes[i * 3], y = bm.nodes[i * 3 + 1], z = bm.nodes[i * 3 + 2];
                    xmin = std::min(xmin, x); xmax = std::max(xmax, x); ymin = std::min(ymin, y); ymax = std::max(ymax, y);
                    zmin = std::min(zmin, z); zmax = std::max(zmax, z);
                }
                CHECK(std::fabs(xmin + 50.0) < 0.05 && std::fabs(xmax - 300.0) < 0.05, "v0.2 bent mesh bbox x in [-50, 300]");
                CHECK(std::fabs(ymin + 50.0) < 0.05 && std::fabs(ymax - 50.0) < 0.05, "v0.2 bent mesh bbox y in [-50, 50]");
                CHECK(std::fabs(zmin) < 0.05 && std::fabs(zmax - 350.0) < 0.05, "v0.2 bent mesh bbox z in [0, 350]");

                // 体积（角点四面体累加）vs 解析：pi*(Ro^2-Ri^2)*(L1 + Rb*pi/2 + L2)
                double vol = 0.0; int badVol = 0;
                for (int e = 0; e < bm.elementCount(); ++e) {
                    const int* nd = &bm.elements[size_t(e) * bm.nodesPerElement];
                    double p[4][3];
                    for (int a = 0; a < 4; ++a) for (int c = 0; c < 3; ++c) p[a][c] = px(nd[a], c);
                    double ab[3] = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]};
                    double ac[3] = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
                    double ad[3] = {p[3][0] - p[0][0], p[3][1] - p[0][1], p[3][2] - p[0][2]};
                    const double v = (ab[0] * (ac[1] * ad[2] - ac[2] * ad[1]) - ab[1] * (ac[0] * ad[2] - ac[2] * ad[0])
                                    + ab[2] * (ac[0] * ad[1] - ac[1] * ad[0])) / 6.0;
                    if (v <= 0) ++badVol;
                    vol += std::fabs(v);
                }
                const double len = 150.0 + 150.0 * (3.14159265358979323846 / 2.0) + 150.0;
                const double vexact = 3.14159265358979323846 * (50.0 * 50.0 - 45.0 * 45.0) * len;
                CHECK(badVol == 0, "v0.2 all tet corner volumes positive (orientation ok)");
                CHECK(std::fabs(vol - vexact) / vexact < 0.03, "v0.2 bent mesh volume within 3% of analytic");

                // 内壁面编号与归属校验：face in 1..4；面心到中心线距离 ≈ Ri
                bool faceOk = true;
                for (size_t k = 0; k + 1 < bm.innerFaces.size(); k += 2) {
                    const int eid = bm.innerFaces[k], f = bm.innerFaces[k + 1];
                    if (eid < 1 || eid > bm.elementCount() || f < 1 || f > 4) { faceOk = false; break; }
                }
                CHECK(faceOk, "v0.2 inner_faces element/face ids valid (face 1..4)");

                // C3D10 中节点次序校验：5(1-2) 6(2-3) 7(3-1) 8(1-4) 9(2-4) 10(3-4)，且位于直边中点（CalculiX e_c3d 要求）
                static const int ed[6][2] = {{0, 1}, {1, 2}, {2, 0}, {0, 3}, {1, 3}, {2, 3}};
                bool midOk = true;
                for (int e = 0; e < bm.elementCount() && midOk; ++e) {
                    const int* nd = &bm.elements[size_t(e) * bm.nodesPerElement];
                    for (int k = 0; k < 6; ++k) {
                        const int a = nd[ed[k][0]], b = nd[ed[k][1]], m = nd[4 + k];
                        const double mx = 0.5 * (px(a, 0) + px(b, 0)), my = 0.5 * (px(a, 1) + px(b, 1)), mz = 0.5 * (px(a, 2) + px(b, 2));
                        const double dx = px(m, 0) - mx, dy = px(m, 1) - my, dz = px(m, 2) - mz;
                        const double ex = px(b, 0) - px(a, 0), ey = px(b, 1) - px(a, 1), ez = px(b, 2) - px(a, 2);
                        const double L2 = ex * ex + ey * ey + ez * ez;
                        if ((dx * dx + dy * dy + dz * dz) > 1e-18 * L2) midOk = false;  // 直边中点（线性化后应为 0）
                    }
                }
                CHECK(midOk, "v0.2 C3D10 midside node order matches Abaqus (5:1-2 ... 10:3-4) at straight edge midpoints");

                const bool expB = bb.exportModelInp(bm, "pipe_bend_model_demo.inp");
                CHECK(expB, "v0.2 export bent model .inp (pipe_bend_model_demo.inp)");
                {
                    std::ifstream in("pipe_bend_model_demo.inp");
                    std::stringstream ss; ss << in.rdbuf();
                    const std::string txt = ss.str();
                    CHECK(txt.find("*ELEMENT, TYPE=C3D10, ELSET=ALL_ELEMENTS") != std::string::npos, "bent model inp uses TYPE=C3D10 ELSET=ALL_ELEMENTS");
                    CHECK(txt.find("*SURFACE, TYPE=ELEMENT, NAME=inner_wall") != std::string::npos && txt.find(", S") != std::string::npos,
                          "bent model inp has inner_wall surface with S1..S4");
                }

                // FR-02：导入回读（INP 网格 + STEP 几何）
                {
                    MeshData imp; BuildResult ri = bb.importMeshInp("pipe_bend_model_demo.inp", imp);
                    CHECK(ri.ok && imp.elementType == "C3D10" && imp.nodesPerElement == 10, "FR-02 importMeshInp(C3D10 bent) ok");
                    CHECK(imp.elementCount() == bm.elementCount() && imp.nodeCount() == bm.nodeCount(), "FR-02 importMeshInp bent counts match original");
                    CHECK(imp.innerFaces == bm.innerFaces && imp.leftEndNodes == bm.leftEndNodes && imp.rightEndNodes == bm.rightEndNodes,
                          "FR-02 importMeshInp bent recovers inner_faces/left_end/right_end");
                    GeometryInfo gi; BuildResult rg2 = bb.importGeometry("pipe_bend_work/pipe_bend.step", gi);
                    const double thb = 3.14159265358979323846 / 2.0;
                    const double vb = 3.14159265358979323846 * (50.0 * 50.0 - 45.0 * 45.0) * (150.0 + 150.0 * thb + 150.0);
                    CHECK(rg2.ok && gi.solids == 1 && gi.faces > 0 && gi.valid, "FR-02 importGeometry(STEP bent pipe) solids=1 & valid");
                    CHECK(std::fabs(gi.volume_mm3 - vb) / vb < 1e-3, "FR-02 STEP bent pipe volume matches analytic (<0.1%)");
                }

                // 一阶四面体 C3D4 也验证一次（较小网格）
                MeshData bm4;
                MeshParams mp4; mp4.h = 10.0; mp4.secondOrder = false;
                BuildResult rg4 = bb.meshByGmsh(mp4, bm4, "pipe_bend_work_c3d4", gmshExe);
                CHECK(rg4.ok && bm4.elementType == "C3D4" && bm4.nodesPerElement == 4, "v0.2 meshByGmsh first-order C3D4 ok");
                CHECK(rg4.ok && !bm4.innerFaces.empty() && !bm4.leftEndNodes.empty() && !bm4.rightEndNodes.empty(), "v0.2 C3D4 mesh faces/sets non-empty");
                {
                    MeshQualityReport q4;
                    BuildResult q4r = PVModelBuilder::assessMeshQuality(bm4, q4);
                    CHECK(q4r.ok && q4.passed && q4.degenerate == 0, "v0.2 C3D4 mesh quality passed (thresholds README §5)");
                    std::printf("  [quality C3D4 h=10] elements=%d maxAspectRatio=%.3f maxSkew=%.4f minJac=%.4g\n",
                                q4.elementCount, q4.maxAspectRatio, q4.maxSkewness, q4.minJacobian);
                }
            }
        }
    }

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

    // ---------- v0.2 三通（支管）：OCC 布尔 + gmsh C3D10 ----------
    {
        PVModelBuilder tb;
        BuildResult rt = tb.buildTee(100.0, 5.0, 150.0, 150.0, 150.0, 100.0, 5.0, 100.0);
        CHECK(rt.ok, "v0.2 buildTee(D=100,t=5,L=300,branchZ=150,Db=100,tb=5,Lb=100) ok");
        CHECK(PVModelBuilder().buildTee(100.0, 5.0, 150.0, 150.0, 150.0, 60.0, 0.0, 100.0).ok,
              "v0.2 buildTee reducing branch (Db=60, tb=0 -> default t) ok");
        CHECK(!PVModelBuilder().buildTee(100.0, 5.0, 150.0, 150.0, 40.0, 100.0, 5.0, 100.0).ok, "v0.2 reject branchZ too close to inlet");
        CHECK(!PVModelBuilder().buildTee(100.0, 5.0, 150.0, 150.0, 150.0, 120.0, 5.0, 100.0).ok, "v0.2 reject Db > D");
        CHECK(!PVModelBuilder().buildTee(100.0, 5.0, 150.0, 150.0, 150.0, 100.0, 50.0, 100.0).ok, "v0.2 reject tb >= Db/2");
        MeshData tm;
        CHECK(!tb.mesh(p3, tm).ok, "v0.2 structured mesh() rejects tee model");

        const char* envG = std::getenv("PV_GMSH_EXE");
        const std::string gmshExe = envG ? std::string(envG)
            : std::string("E:/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe");
        if (std::ifstream(gmshExe).good()) {
            MeshParams mp; mp.h = 22.0; mp.secondOrder = true;
            BuildResult rg = tb.meshByGmsh(mp, tm, "pipe_tee_work", gmshExe);
            CHECK(rg.ok, "v0.2 tee meshByGmsh(C3D10, h=22) ok :: " + rg.message);
            if (rg.ok) {
                CHECK(tm.elementType == "C3D10" && tm.nodesPerElement == 10 && tm.nodeCount() > 500 && tm.elementCount() > 500,
                      "v0.2 tee mesh C3D10 non-empty");
                CHECK(!tm.innerFaces.empty() && !tm.leftEndNodes.empty() && !tm.rightEndNodes.empty() && !tm.branchEndNodes.empty(),
                      "v0.2 tee mesh sets non-empty (inner_faces/left_end/right_end/branch_end)");
                double xmin = 1e9, xmax = -1e9, ymin = 1e9, ymax = -1e9, zmin = 1e9, zmax = -1e9;
                for (int i = 0; i < tm.nodeCount(); ++i) {
                    const double x = tm.nodes[i * 3], y = tm.nodes[i * 3 + 1], z = tm.nodes[i * 3 + 2];
                    xmin = std::min(xmin, x); xmax = std::max(xmax, x); ymin = std::min(ymin, y); ymax = std::max(ymax, y);
                    zmin = std::min(zmin, z); zmax = std::max(zmax, z);
                }
                CHECK(std::fabs(xmin + 50.0) < 0.05 && std::fabs(xmax - 100.0) < 0.05, "v0.2 tee bbox x in [-50, 100]");
                CHECK(std::fabs(ymin + 50.0) < 0.05 && std::fabs(ymax - 50.0) < 0.05, "v0.2 tee bbox y in [-50, 50]");
                CHECK(std::fabs(zmin) < 0.05 && std::fabs(zmax - 300.0) < 0.05, "v0.2 tee bbox z in [0, 300]");

                std::unordered_map<int, int> tid; for (int i = 0; i < tm.nodeCount(); ++i) tid[tm.nodeIds[i]] = i;
                auto tp = [&](int nid, int c) { return tm.nodes[tid[nid] * 3 + c]; };
                double tvol = 0.0; int tbad = 0;
                for (int e = 0; e < tm.elementCount(); ++e) {
                    const int* nd = &tm.elements[size_t(e) * tm.nodesPerElement];
                    double q[4][3]; for (int a = 0; a < 4; ++a) for (int c = 0; c < 3; ++c) q[a][c] = tp(nd[a], c);
                    double ab[3] = {q[1][0] - q[0][0], q[1][1] - q[0][1], q[1][2] - q[0][2]};
                    double ac[3] = {q[2][0] - q[0][0], q[2][1] - q[0][1], q[2][2] - q[0][2]};
                    double ad[3] = {q[3][0] - q[0][0], q[3][1] - q[0][1], q[3][2] - q[0][2]};
                    const double vv = (ab[0] * (ac[1] * ad[2] - ac[2] * ad[1]) - ab[1] * (ac[0] * ad[2] - ac[2] * ad[0])
                                     + ab[2] * (ac[0] * ad[1] - ac[1] * ad[0])) / 6.0;
                    if (vv <= 0) ++tbad; tvol += std::fabs(vv);
                }
                CHECK(tbad == 0, "v0.2 tee all tet corner volumes positive");
                GeometryInfo gi; BuildResult rgi = tb.importGeometry("pipe_tee_work/pipe_bend.step", gi);
                CHECK(rgi.ok && gi.solids == 1 && gi.valid, "v0.2 tee STEP solids=1 & valid");
                CHECK(rgi.ok && std::fabs(tvol - gi.volume_mm3) / gi.volume_mm3 < 0.04, "v0.2 tee mesh volume matches OCC solid within 4%");

                const bool expT = tb.exportModelInp(tm, "pipe_tee_model_demo.inp");
                CHECK(expT, "v0.2 export tee model .inp (pipe_tee_model_demo.inp)");
                std::ifstream tin("pipe_tee_model_demo.inp"); std::stringstream tss; tss << tin.rdbuf();
                const std::string ttxt = tss.str();
                CHECK(ttxt.find("*NSET, NSET=branch_end") != std::string::npos, "tee model inp has NSET branch_end");
                CHECK(ttxt.find("*SURFACE, TYPE=ELEMENT, NAME=inner_wall") != std::string::npos, "tee model inp has inner_wall surface");
            }
        }
    }

    // ---------- v0.2 多弯头路径：直管120→弯头90(Rb150)→直管100→弯头45(Rb150)→直管120 ----------
    {
        PVModelBuilder pb;
        const double kPiT = 3.14159265358979323846;
        using PI = PVModelBuilder::PathItem;
        auto S = [](double len) { PI a; a.isBend = false; a.length = len; return a; };
        auto B = [](double ang, double rb) { PI a; a.isBend = true; a.angleDeg = ang; a.Rb = rb; return a; };
        const std::vector<PI> items = {S(120.0), B(90.0, 150.0), S(100.0), B(45.0, 150.0), S(120.0)};
        BuildResult rp = pb.buildPipePath(100.0, 5.0, items);
        CHECK(rp.ok, "v0.2 buildPipePath(90+45 two bends) ok");
        CHECK(pb.isMultiPath() && pb.pathItems().size() == 5, "v0.2 pathItems kept (5 items)");
        {
            PVModelBuilder pm;
            const std::vector<PI> ms = {S(60.0), S(60.0), B(90.0, 150.0), S(100.0), B(45.0, 150.0), S(120.0)};
            BuildResult rm = pm.buildPipePath(100.0, 5.0, ms);
            CHECK(rm.ok && pm.pathItems().size() == 5 && std::fabs(pm.pathItems().front().length - 120.0) < 1e-9,
                  "v0.2 adjacent straight segments merged (60+60 -> 120)");
        }
        CHECK(!PVModelBuilder().buildPipePath(100.0, 5.0, {B(90.0, 150.0), S(100.0)}).ok, "v0.2 reject path starting with bend");
        CHECK(!PVModelBuilder().buildPipePath(100.0, 5.0, {S(100.0), B(90.0, 150.0)}).ok, "v0.2 reject path ending with bend");
        CHECK(!PVModelBuilder().buildPipePath(100.0, 5.0, {S(100.0), B(90.0, 150.0), B(45.0, 150.0), S(100.0)}).ok, "v0.2 reject adjacent bends");
        CHECK(!PVModelBuilder().buildPipePath(100.0, 5.0, {S(100.0), B(30.0, 150.0), S(100.0)}).ok, "v0.2 reject bend angle 30");
        CHECK(!PVModelBuilder().buildPipePath(100.0, 5.0, {S(100.0), B(90.0, 80.0), S(100.0)}).ok, "v0.2 reject Rb=0.8D");
        CHECK(!PVModelBuilder().buildPipePath(100.0, 5.0, {S(100.0), S(0.0), S(100.0)}).ok, "v0.2 reject zero-length straight");
        {
            PVModelBuilder pw; const std::vector<PI> shortB = {S(100.0), B(90.0, 120.0), S(100.0)};
            BuildResult rw = pw.buildPipePath(100.0, 5.0, shortB);
            CHECK(rw.ok && !rw.warnings.empty(), "v0.2 warn short-radius bend in path (Rb=1.2D)");
        }
        MeshData pm;
        CHECK(!pb.mesh(p3, pm).ok, "v0.2 structured mesh() rejects multi-bend path model");

        const char* envP = std::getenv("PV_GMSH_EXE");
        const std::string gmshExe = envP ? std::string(envP)
            : std::string("E:/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe");
        if (std::ifstream(gmshExe).good()) {
            MeshParams mp; mp.h = 20.0; mp.secondOrder = true;
            BuildResult rg = pb.meshByGmsh(mp, pm, "pipe_path_work", gmshExe);
            CHECK(rg.ok, "v0.2 path meshByGmsh(C3D10, h=20) ok :: " + rg.message);
            if (rg.ok) {
                CHECK(pm.elementType == "C3D10" && pm.nodesPerElement == 10 && pm.nodeCount() > 1000 && pm.elementCount() > 1000,
                      "v0.2 path mesh C3D10 non-empty");
                CHECK(!pm.innerFaces.empty() && !pm.leftEndNodes.empty() && !pm.rightEndNodes.empty(),
                      "v0.2 path mesh sets non-empty (inner_faces/left_end/right_end)");
                CHECK(pm.branchEndNodes.empty(), "v0.2 path mesh has no branch_end");
                const double totalLen = 120.0 + 100.0 + 120.0 + 150.0 * (kPiT / 2.0) + 150.0 * (kPiT / 4.0);
                const double vexact = kPiT * (50.0 * 50.0 - 45.0 * 45.0) * totalLen;
                std::unordered_map<int, int> pid; for (int i = 0; i < pm.nodeCount(); ++i) pid[pm.nodeIds[i]] = i;
                auto pp = [&](int nid, int c) { return pm.nodes[pid[nid] * 3 + c]; };
                double pvol = 0.0; int pbad = 0;
                for (int e = 0; e < pm.elementCount(); ++e) {
                    const int* nd = &pm.elements[size_t(e) * pm.nodesPerElement];
                    double q[4][3]; for (int a = 0; a < 4; ++a) for (int c = 0; c < 3; ++c) q[a][c] = pp(nd[a], c);
                    double ab[3] = {q[1][0] - q[0][0], q[1][1] - q[0][1], q[1][2] - q[0][2]};
                    double ac[3] = {q[2][0] - q[0][0], q[2][1] - q[0][1], q[2][2] - q[0][2]};
                    double ad[3] = {q[3][0] - q[0][0], q[3][1] - q[0][1], q[3][2] - q[0][2]};
                    const double vv = (ab[0] * (ac[1] * ad[2] - ac[2] * ad[1]) - ab[1] * (ac[0] * ad[2] - ac[2] * ad[0])
                                     + ab[2] * (ac[0] * ad[1] - ac[1] * ad[0])) / 6.0;
                    if (vv <= 0) ++pbad; pvol += std::fabs(vv);
                }
                CHECK(pbad == 0, "v0.2 path all tet corner volumes positive");
                CHECK(std::fabs(pvol - vexact) / vexact < 0.04, "v0.2 path mesh volume within 4% of analytic (pi*(Ro^2-Ri^2)*totalLen)");
                GeometryInfo pgi; BuildResult prg = pb.importGeometry("pipe_path_work/pipe_bend.step", pgi);
                CHECK(prg.ok && pgi.solids == 1 && pgi.valid, "v0.2 path STEP solids=1 & valid");
                CHECK(prg.ok && std::fabs(pgi.volume_mm3 - vexact) / vexact < 0.005, "v0.2 path OCC solid volume within 0.5% of analytic");
                const bool expP = pb.exportModelInp(pm, "pipe_path_model_demo.inp");
                CHECK(expP, "v0.2 export multi-bend model .inp (pipe_path_model_demo.inp)");
                MeshData pimp; BuildResult pri = pb.importMeshInp("pipe_path_model_demo.inp", pimp);
                CHECK(pri.ok && pimp.elementCount() == pm.elementCount() && pimp.innerFaces == pm.innerFaces,
                      "FR-02 importMeshInp multi-bend roundtrip matches");
            }
        }
    }

    // ---------- v0.4 组合建模：同一根管同时含 90° 弯头 + 支管（三通） ----------
    {
        PVModelBuilder cb;
        auto S = [](double len) { PVModelBuilder::PathItem a; a.isBend = false; a.length = len; return a; };
        auto B = [](double ang, double rb) { PVModelBuilder::PathItem a; a.isBend = true; a.angleDeg = ang; a.Rb = rb; return a; };
        const std::vector<PVModelBuilder::PathItem> items = {S(200.0), B(90.0, 150.0), S(150.0)};
        BuildResult rc = cb.buildBentTee(100.0, 5.0, 200.0, 90.0, 150.0, 150.0, 80.0, 60.0, 5.0, 100.0);
        CHECK(rc.ok && cb.isCombined() && !cb.isBent() && !cb.isTee() && !cb.isMultiPath(),
              "v0.4 buildBentTee(D=100,t=5,L1=200,90deg,Rb=150,L2=150,teeS=80,Db=60,Lb=100) ok");
        CHECK(std::fabs(cb.combinedGeometry().teeS - 80.0) < 1e-9 && cb.combinedGeometry().items.size() == 3,
              "v0.4 combinedGeometry keeps merged path + teeS");
        CHECK(PVModelBuilder().buildPipeWithTee(100.0, 5.0, items, 80.0, 60.0, 0.0, 100.0).ok,
              "v0.4 buildPipeWithTee(tb=0 -> default t) ok");
        {
            const std::vector<PVModelBuilder::PathItem> twoB = {S(150.0), B(90.0, 150.0), S(150.0), B(45.0, 150.0), S(150.0)};
            const double sSecondStraight = 150.0 + 150.0 * 3.14159265358979323846 / 2.0 + 50.0;
            CHECK(PVModelBuilder().buildPipeWithTee(100.0, 5.0, twoB, sSecondStraight, 60.0, 5.0, 100.0).ok,
                  "v0.4 multi-bend path + tee on second straight segment ok (generic combination)");
            CHECK(!PVModelBuilder().buildPipeWithTee(100.0, 5.0, twoB, sSecondStraight - 40.0, 60.0, 5.0, 100.0).ok,
                  "v0.4 reject tee near bend on second straight (<Db/2 clearance)");
        }
        CHECK(!PVModelBuilder().buildPipeWithTee(100.0, 5.0, items, 300.0, 60.0, 5.0, 100.0).ok,
              "v0.4 reject teeS on elbow arc (must be on straight)");
        CHECK(!PVModelBuilder().buildPipeWithTee(100.0, 5.0, items, 20.0, 60.0, 5.0, 100.0).ok,
              "v0.4 reject teeS too close to straight end (<Db/2)");
        CHECK(!PVModelBuilder().buildPipeWithTee(100.0, 5.0, items, 80.0, 120.0, 5.0, 100.0).ok,
              "v0.4 reject Db > D");
        CHECK(!PVModelBuilder().buildPipeWithTee(100.0, 5.0, items, 80.0, 60.0, 5.0, 0.0).ok,
              "v0.4 reject Lb <= 0");
        CHECK(!PVModelBuilder().buildPipeWithTee(100.0, 5.0, items, 80.0, 60.0, 30.0, 100.0).ok,
              "v0.4 reject tb >= Db/2");

        const char* envC = std::getenv("PV_GMSH_EXE");
        const std::string gmshExeC = envC ? std::string(envC)
            : std::string("E:/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe");
        if (std::ifstream(gmshExeC).good()) {
            MeshParams cmp; cmp.h = 15.0; cmp.secondOrder = true;
            MeshData cm;
            BuildResult rgc = cb.meshByGmsh(cmp, cm, "pipe_combined_work", gmshExeC);
            CHECK(rgc.ok, "v0.4 combined meshByGmsh(C3D10, h=15) ok :: " + rgc.message);
            if (rgc.ok) {
                CHECK(cm.elementType == "C3D10" && cm.nodesPerElement == 10 && cm.nodeCount() > 500 && cm.elementCount() > 500,
                      "v0.4 combined mesh C3D10 non-empty");
                CHECK(!cm.innerFaces.empty() && !cm.leftEndNodes.empty() && !cm.rightEndNodes.empty() && !cm.branchEndNodes.empty(),
                      "v0.4 combined mesh sets non-empty (inner_faces/left_end/right_end/branch_end)");
                double xmin = 1e9, xmax = -1e9, ymin = 1e9, ymax = -1e9, zmin = 1e9, zmax = -1e9;
                for (int i = 0; i < cm.nodeCount(); ++i) {
                    const double x = cm.nodes[i * 3], y = cm.nodes[i * 3 + 1], z = cm.nodes[i * 3 + 2];
                    xmin = std::min(xmin, x); xmax = std::max(xmax, x); ymin = std::min(ymin, y); ymax = std::max(ymax, y);
                    zmin = std::min(zmin, z); zmax = std::max(zmax, z);
                }
                CHECK(std::fabs(xmin + 50.0) < 0.05 && std::fabs(xmax - 300.0) < 0.05, "v0.4 combined bbox x in [-50, 300]");
                CHECK(std::fabs(ymin + 50.0) < 0.05 && std::fabs(ymax - 50.0) < 0.05, "v0.4 combined bbox y in [-50, 50]");
                CHECK(std::fabs(zmin) < 0.05 && std::fabs(zmax - 400.0) < 0.05, "v0.4 combined bbox z in [0, 400] (bend exit tube radius 50)");
                MeshQualityReport qc;
                BuildResult qcr = PVModelBuilder::assessMeshQuality(cm, qc);
                CHECK(qcr.ok && qc.passed && qc.degenerate == 0, "v0.4 combined C3D10 mesh quality passed");
                std::printf("  [quality combined h=15] elements=%d maxAspectRatio=%.3f maxSkew=%.4f minJac=%.4g\n",
                            qc.elementCount, qc.maxAspectRatio, qc.maxSkewness, qc.minJacobian);
                std::unordered_map<int, int> cid; for (int i = 0; i < cm.nodeCount(); ++i) cid[cm.nodeIds[i]] = i;
                auto cp = [&](int nid, int c) { return cm.nodes[cid[nid] * 3 + c]; };
                double cvol = 0.0; int cbad = 0;
                for (int e = 0; e < cm.elementCount(); ++e) {
                    const int* nd = &cm.elements[size_t(e) * cm.nodesPerElement];
                    double q[4][3]; for (int a = 0; a < 4; ++a) for (int c = 0; c < 3; ++c) q[a][c] = cp(nd[a], c);
                    double ab[3] = {q[1][0] - q[0][0], q[1][1] - q[0][1], q[1][2] - q[0][2]};
                    double ac[3] = {q[2][0] - q[0][0], q[2][1] - q[0][1], q[2][2] - q[0][2]};
                    double ad[3] = {q[3][0] - q[0][0], q[3][1] - q[0][1], q[3][2] - q[0][2]};
                    const double vv = (ab[0] * (ac[1] * ad[2] - ac[2] * ad[1]) - ab[1] * (ac[0] * ad[2] - ac[2] * ad[0])
                                     + ab[2] * (ac[0] * ad[1] - ac[1] * ad[0])) / 6.0;
                    if (vv <= 0) ++cbad; cvol += std::fabs(vv);
                }
                CHECK(cbad == 0, "v0.4 combined all tet corner volumes positive");
                GeometryInfo cgi; BuildResult crg = cb.importGeometry("pipe_combined_work/pipe_bend.step", cgi);
                CHECK(crg.ok && cgi.solids == 1 && cgi.valid, "v0.4 combined STEP solids=1 & valid");
                CHECK(crg.ok && std::fabs(cvol - cgi.volume_mm3) / cgi.volume_mm3 < 0.05,
                      "v0.4 combined mesh volume matches OCC solid within 5%");
                const bool expC = cb.exportModelInp(cm, "pipe_combined_model_demo.inp");
                CHECK(expC, "v0.4 export combined model .inp (pipe_combined_model_demo.inp)");
                std::ifstream cin2("pipe_combined_model_demo.inp"); std::stringstream css; css << cin2.rdbuf();
                const std::string ctxt = css.str();
                CHECK(ctxt.find("*NSET, NSET=branch_end") != std::string::npos
                      && ctxt.find("*SURFACE, TYPE=ELEMENT, NAME=inner_wall") != std::string::npos,
                      "v0.4 combined model inp has branch_end + inner_wall");
            }
        }
    }

    std::printf("\n---- summary ----\nPASS: %d   FAIL: %d   total: %d\n", gPass, gFail, gPass + gFail);
    return gFail == 0 ? 0 : 1;
}
