// v0.2：单弯头管道（90°/45°）—— OCC 实体建模（直管 + 弯头 + 直管，中空）+ gmsh.exe 四面体网格
// 接口不变：输出 MeshData（nodes/nodeIds/elements/elementIds/innerFaces/endFaces/leftEndNodes/rightEndNodes），
// 可经 exportModelInp() 生成对接 4 号 CalculiX adapter 的模型片段。
#include "PVModelBuilder.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <GProp_GProps.hxx>
#include <STEPControl_Writer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <process.h>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace PV {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct BentCtx {
    double L1 = 0, th = 0, Rb = 0, L2 = 0;
    double Ex = 0, Ez = 0;     // 弯头出口（出口直管起点）
    double dx = 0, dz = 0;     // 出口直管方向
    double Ro = 0, Ri = 0;
};

BentCtx makeCtx(const PVModelBuilder::BentGeometry& b) {
    BentCtx c;
    c.L1 = b.L1; c.th = b.angleDeg * kPi / 180.0; c.Rb = b.Rb; c.L2 = b.L2;
    c.Ex = b.Rb * (1.0 - std::cos(c.th));
    c.Ez = b.L1 + b.Rb * std::sin(c.th);
    c.dx = std::sin(c.th); c.dz = std::cos(c.th);
    c.Ro = b.D * 0.5; c.Ri = c.Ro - b.t;
    return c;
}

// 点到单弯头中心线的最近距离（入口直线 + 圆弧 + 出口直线）
double distToCenterline(const BentCtx& c, double x, double y, double z, double* sOut = nullptr) {
    double best = 1e300, bestS = 0.0;
    // 1) 入口直线段：自原点沿 +Z 到 L1
    {
        const double zc = std::clamp(z, 0.0, c.L1);
        const double d = std::sqrt(x * x + y * y + (z - zc) * (z - zc));
        if (d < best) { best = d; bestS = zc; }
    }
    // 2) 圆弧：中心 (Rb, 0, L1)，φ∈[0,θ]
    {
        const double vx = x - c.Rb, vz = z - c.L1;
        const double phi = std::atan2(vz, -vx);
        if (phi >= 0.0 && phi <= c.th) {
            const double Rc = std::sqrt(vx * vx + vz * vz);
            const double d = std::sqrt((Rc - c.Rb) * (Rc - c.Rb) + y * y);
            if (d < best) { best = d; bestS = c.L1 + c.Rb * phi; }
        } else {
            const double pc = std::clamp(phi, 0.0, c.th);
            const double px = c.Rb * (1.0 - std::cos(pc)), pz = c.L1 + c.Rb * std::sin(pc);
            const double d = std::sqrt((x - px) * (x - px) + y * y + (z - pz) * (z - pz));
            if (d < best) { best = d; bestS = c.L1 + c.Rb * pc; }
        }
    }
    // 3) 出口直线段：E + t*d, t∈[0,L2]
    {
        const double t = std::clamp((x - c.Ex) * c.dx + (z - c.Ez) * c.dz, 0.0, c.L2);
        const double px = c.Ex + t * c.dx, pz = c.Ez + t * c.dz;
        const double d = std::sqrt((x - px) * (x - px) + y * y + (z - pz) * (z - pz));
        if (d < best) { best = d; bestS = c.L1 + c.Rb * c.th + t; }
    }
    if (sOut) *sOut = bestS;
    return best;
}

TopoDS_Wire circleProfile(double R) {
    const gp_Circ circ(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), R);
    BRepBuilderAPI_MakeWire w;
    w.Add(BRepBuilderAPI_MakeEdge(circ).Edge());
    return w.Wire();
}

TopoDS_Wire spineWire(const PVModelBuilder::BentGeometry& b) {
    const double th = b.angleDeg * kPi / 180.0;
    const gp_Pnt p0(0, 0, 0), p1(0, 0, b.L1);
    BRepBuilderAPI_MakeWire w;
    w.Add(BRepBuilderAPI_MakeEdge(p0, p1).Edge());
    if (b.angleDeg > 0.0) {
        auto arcPt = [&](double t) { return gp_Pnt(b.Rb * (1 - std::cos(t)), 0, b.L1 + b.Rb * std::sin(t)); };
        const gp_Pnt pm = arcPt(th * 0.5), p2 = arcPt(th);
        w.Add(BRepBuilderAPI_MakeEdge(GC_MakeArcOfCircle(p1, pm, p2).Value()).Edge());
        const gp_Dir d(std::sin(th), 0, std::cos(th));
        const gp_Pnt p3 = p2.Translated(gp_Vec(d) * b.L2);
        w.Add(BRepBuilderAPI_MakeEdge(p2, p3).Edge());
    } else {
        w.Add(BRepBuilderAPI_MakeEdge(p1, gp_Pnt(0, 0, b.L1 + b.L2)).Edge());
    }
    return w.Wire();
}

TopoDS_Shape makeTube(const TopoDS_Wire& spine, double R) {
    BRepOffsetAPI_MakePipeShell mk(spine);
    mk.Add(circleProfile(R), Standard_False, Standard_False);
    mk.Build();
    if (!mk.IsDone()) return TopoDS_Shape();
    mk.MakeSolid();
    return mk.Shape();
}

// OCC 生成单弯头中空实体并写 STEP；成功返回 true
bool writeBentPipeStep(const PVModelBuilder::BentGeometry& b, const std::string& stepPath, std::string& err) {
    const TopoDS_Wire sp = spineWire(b);
    const TopoDS_Shape outer = makeTube(sp, b.D * 0.5);
    const TopoDS_Shape inner = makeTube(sp, b.D * 0.5 - b.t);
    if (outer.IsNull() || inner.IsNull()) { err = "OCC MakePipeShell 失败（无法生成直管+弯头扫掠体）"; return false; }
    BRepAlgoAPI_Cut cut(outer, inner);
    cut.Build();
    if (!cut.IsDone()) { err = "OCC Boolean Cut（外壁 - 内腔）失败"; return false; }
    const TopoDS_Shape hollow = cut.Shape();
    BRepCheck_Analyzer ca(hollow);
    if (!ca.IsValid()) { err = "OCC 实体有效性检查未通过"; return false; }
    STEPControl_Writer writer;
    writer.Transfer(hollow, STEPControl_AsIs);
    if (writer.Write(stepPath.c_str()) != IFSelect_RetDone) { err = "OCC STEP 写出失败: " + stepPath; return false; }
    return true;
}

struct FaceInfo { int count = 0; int elem = -1; int face = 0; };

uint64_t pack3(int a, int b, int c) {
    int v[3] = {a, b, c};
    std::sort(v, v + 3);
    return (uint64_t(v[0]) << 42) | (uint64_t(v[1]) << 21) | uint64_t(v[2]);
}

}  // namespace

BuildResult PVModelBuilder::buildBentPipe(double D, double t, double L1, double angleDeg, double Rb, double L2) {
    BuildResult r;
    Segment seg{D, t, L1 + L2, 0.0};
    // 几何参数校验（与 PVModelBuilder.cpp / 需求 IH-01/IH-02 同口径）
    {
        char buf[160];
        if (D < 60.0 || D > 2000.0) { std::snprintf(buf, sizeof(buf), "外径 D=%.1f mm 超出允许范围 60~2000 mm（PV-E001）", D); r.message = buf; return r; }
        if (t < 1.0 || t > 50.0)    { std::snprintf(buf, sizeof(buf), "壁厚 t=%.1f mm 超出允许范围 1~50 mm（PV-E001）", t); r.message = buf; return r; }
        if (t >= D * 0.5)           { r.message = "壁厚 t 必须小于 D/2"; return r; }
        if (t > D / 20.0)           { std::snprintf(buf, sizeof(buf), "壁厚 %.1f mm > D/20，不满足薄壁假设，结果仅供参考（告警不阻断）", t); r.warnings.push_back(buf); }
    }
    if (L1 <= 0.0 || L2 <= 0.0) { r.message = "入口/出口直管长度 L1、L2 必须 > 0"; return r; }
    if (std::fabs(angleDeg - 90.0) > 1e-9 && std::fabs(angleDeg - 45.0) > 1e-9) {
        r.message = "弯头角度仅支持 90° 或 45°（当前 " + std::to_string(angleDeg) + "°）";
        return r;
    }
    const double RbEff = (Rb > 0.0) ? Rb : 1.5 * D;
    if (RbEff < 1.0 * D) { r.message = "弯头曲率半径小于 1.0D，请改为 >= 1.5D 长半径弯头（PV-E008）"; return r; }
    if (RbEff < 1.5 * D) { r.warnings.push_back("短半径弯头（Rb < 1.5D），应力集中较大（告警不阻断）"); }

    const double th = angleDeg * kPi / 180.0;
    seg.L = L1 + RbEff * th + L2;  // 展开总长（中心线）
    _segments = {seg};
    _fittings = {Fitting{angleDeg > 60.0 ? Fitting::Type::Elbow90 : Fitting::Type::Elbow45, angleDeg, RbEff, 0.3}};
    _bend = BentGeometry{D, t, L1, angleDeg, RbEff, L2};
    _bent = true;
    r.ok = true;
    r.message = "弯头管道参数校验通过（OCC 实体 + gmsh 网格请调用 meshByGmsh）";
    return r;
}

BuildResult PVModelBuilder::meshByGmsh(const MeshParams& params, MeshData& out, const std::string& workDir,
                                       const std::string& gmshExe) const {
    BuildResult r;
    if (!_bent) { r.message = "meshByGmsh() 仅用于弯头模型：请先调用 buildBentPipe(...)"; return r; }
    if (params.h <= 0.0) { r.message = "Gmsh 网格需要目标单元尺寸 params.h > 0（mm）"; return r; }
    std::error_code ec;
    std::filesystem::create_directories(workDir, ec);

    const std::string step = workDir + "/pipe_bend.step";
    const std::string msh = workDir + "/pipe_bend.msh";
    if (!writeBentPipeStep(_bend, step, r.message)) return r;

    // 调 gmsh.exe（批处理）：直接 spawn 进程（不经 cmd.exe，避免引号/正斜杠解析问题）
    {
#if defined(_WIN32)
        auto widen = [](const std::string& a) { return std::wstring(a.begin(), a.end()); };
        const std::wstring wexe = widen(std::filesystem::path(gmshExe).make_preferred().string());
        const std::wstring wstep = widen(std::filesystem::path(step).make_preferred().string());
        const std::wstring wmsh = widen(std::filesystem::path(msh).make_preferred().string());
        char hbuf[64], cbuf[64]; std::snprintf(hbuf, sizeof(hbuf), "%.8g", params.h); std::snprintf(cbuf, sizeof(cbuf), "%.8g", 0.5 * params.h);
        std::vector<std::wstring> ws = {wexe, wstep, L"-3", L"-clmax", widen(hbuf), L"-clmin", widen(cbuf),
                                        L"-order", params.secondOrder ? L"2" : L"1", L"-format", L"msh2",
                                        L"-o", wmsh, L"-v", L"2"};
        std::vector<const wchar_t*> argv;
        for (const auto& a : ws) argv.push_back(a.c_str());
        argv.push_back(nullptr);
        const intptr_t prc = _wspawnv(_P_WAIT, wexe.c_str(), argv.data());
        if (prc != 0) { r.message = "gmsh.exe 执行失败（exit=" + std::to_string(int(prc)) + "），请检查 gmsh 路径: " + gmshExe; return r; }
#else
        std::ostringstream cmd;
        cmd << "\"" << gmshExe << "\" \"" << step << "\" -3 -clmax " << params.h << " -clmin " << (0.5 * params.h)
            << " -order " << (params.secondOrder ? 2 : 1) << " -format msh2 -o \"" << msh << "\" -v 2";
        if (std::system(cmd.str().c_str()) != 0) { r.message = "gmsh.exe 执行失败，请检查路径: " + gmshExe; return r; }
#endif
    }

    // 解析 msh2（$Nodes / $Elements）
    std::ifstream in(msh);
    if (!in) { r.message = "未找到 gmsh 输出文件: " + msh; return r; }
    std::vector<double> nodes; std::vector<int> nodeIds;
    std::vector<int> elems; std::vector<int> elemIds;
    std::unordered_map<int, int> idIndex;  // node id -> index in nodes/nodeIds
    const int wantType = params.secondOrder ? 11 : 4;
    const int stride = params.secondOrder ? 10 : 4;
    {
        std::string line;
        while (std::getline(in, line)) {
            if (line.rfind("$Nodes", 0) == 0) {
                std::getline(in, line);
                const int n = std::atoi(line.c_str());
                nodes.reserve(size_t(n) * 3); nodeIds.reserve(n); idIndex.reserve(size_t(n) * 2);
                for (int i = 0; i < n; ++i) {
                    std::getline(in, line);
                    std::istringstream ss(line);
                    int id; double x, y, z;
                    ss >> id >> x >> y >> z;
                    idIndex[id] = int(nodeIds.size());
                    nodeIds.push_back(id);
                    nodes.push_back(x); nodes.push_back(y); nodes.push_back(z);
                }
            } else if (line.rfind("$Elements", 0) == 0) {
                std::getline(in, line);
                const int m = std::atoi(line.c_str());
                for (int i = 0; i < m; ++i) {
                    std::getline(in, line);
                    std::istringstream ss(line);
                    int id, type, ntags;
                    ss >> id >> type >> ntags;
                    for (int k = 0; k < ntags; ++k) { int tag; ss >> tag; }
                    if (type != wantType) continue;
                    std::vector<int> nd(stride);
                    for (int k = 0; k < stride; ++k) ss >> nd[k];
                    if (params.secondOrder) {
                        // 按 Abaqus C3D10 约定重排中节点：5(1-2) 6(2-3) 7(3-1) 8(1-4) 9(2-4) 10(3-4)
                        const int edges[6][2] = {{0, 1}, {1, 2}, {2, 0}, {0, 3}, {1, 3}, {2, 3}};
                        auto pos = [&](int nid) { int idx = idIndex[nid] * 3; return std::array<double, 3>{nodes[idx], nodes[idx + 1], nodes[idx + 2]}; };
                        auto c = [&](int k) { return pos(nd[k]); };
                        std::vector<int> mid(nd.begin() + 4, nd.end());
                        std::vector<int> ordered(nd.begin(), nd.begin() + 4);
                        std::vector<bool> used(mid.size(), false);
                        for (int e = 0; e < 6; ++e) {
                            auto a = c(edges[e][0]), b = c(edges[e][1]);
                            double bestd = 1e300; int bestk = -1;
                            for (size_t k = 0; k < mid.size(); ++k) {
                                if (used[k]) continue;
                                auto m = pos(mid[k]);
                                double dx = m[0] - 0.5 * (a[0] + b[0]), dy = m[1] - 0.5 * (a[1] + b[1]), dz = m[2] - 0.5 * (a[2] + b[2]);
                                double d = dx * dx + dy * dy + dz * dz;
                                if (d < bestd) { bestd = d; bestk = int(k); }
                            }
                            used[bestk] = true;
                            ordered.push_back(mid[bestk]);
                        }
                        nd = ordered;
                    }
                    elemIds.push_back(int(elemIds.size()) + 1);
                    elems.insert(elems.end(), nd.begin(), nd.end());
                }
            }
        }
    }
    if (nodeIds.empty() || elemIds.empty()) { r.message = "gmsh 输出为空或未找到四面体单元（期望类型 " + std::to_string(wantType) + "）"; return r; }

    // 边界分类：面→(count, elem, face)；面号（CalculiX C3D4/C3D10）：1:{1,2,3} 2:{1,2,4} 3:{2,3,4} 4:{1,3,4}（以 1 起节点号）
    static const int kFace[4][3] = {{0, 1, 2}, {0, 1, 3}, {1, 2, 3}, {0, 2, 3}};
    const int M = int(elemIds.size());
    std::unordered_map<uint64_t, FaceInfo> fmap;
    fmap.reserve(size_t(M) * 6);
    for (int e = 0; e < M; ++e) {
        const int* nd = &elems[size_t(e) * stride];
        for (int f = 0; f < 4; ++f) {
            const uint64_t key = pack3(nd[kFace[f][0]], nd[kFace[f][1]], nd[kFace[f][2]]);
            auto& fi = fmap[key];
            fi.count++; fi.elem = e; fi.face = f + 1;
        }
    }

    const BentCtx ctx = makeCtx(_bend);
    const double Rm = 0.5 * (ctx.Ri + ctx.Ro);
    const double eps = 1e-6 * std::max(1.0, _bend.D);
    auto P = [&](int nid) { const int idx = idIndex[nid] * 3; return std::array<double, 3>{nodes[idx], nodes[idx + 1], nodes[idx + 2]}; };

    MeshData md;
    md.nodes = nodes; md.nodeIds = nodeIds; md.elements = elems; md.elementIds = elemIds;
    md.hMm = params.h;
    md.elementType = params.secondOrder ? "C3D10" : "C3D4";
    md.nodesPerElement = stride;
    md.secondOrder = params.secondOrder;

    std::set<int> leftNodes, rightNodes;
    for (const auto& kv : fmap) {
        if (kv.second.count != 1) continue;
        const int e = kv.second.elem, face = kv.second.face;
        const int* nd = &elems[size_t(e) * stride];
        const auto p1 = P(nd[kFace[face - 1][0]]), p2 = P(nd[kFace[face - 1][1]]), p3 = P(nd[kFace[face - 1][2]]);
        const double cx = (p1[0] + p2[0] + p3[0]) / 3.0, cy = (p1[1] + p2[1] + p3[1]) / 3.0, cz = (p1[2] + p2[2] + p3[2]) / 3.0;

        // 端面判定：面上三个角点全部位于入口平面 z=0 或出口平面（沿出口方向投影 t=0）
        bool onInlet = true, onOutlet = true;
        for (const auto& p : {p1, p2, p3}) {
            if (std::fabs(p[2]) > eps) onInlet = false;
            if (std::fabs((p[0] - ctx.Ex) * ctx.dx + (p[2] - ctx.Ez) * ctx.dz - ctx.L2) > eps) onOutlet = false;
        }
        if (onInlet || onOutlet) {
            md.endFaces.insert(md.endFaces.end(), {elemIds[e], face});
            for (int k = 0; k < stride; ++k) {  // 端面上全部节点（含 C3D10 中节点）
                const auto p = P(nd[k]);
                if (onInlet && std::fabs(p[2]) <= eps) leftNodes.insert(nd[k]);
                if (onOutlet && std::fabs((p[0] - ctx.Ex) * ctx.dx + (p[2] - ctx.Ez) * ctx.dz - ctx.L2) <= eps) rightNodes.insert(nd[k]);
            }
            continue;
        }
        // 壁面：按到中心线距离判断内壁/外壁
        const double rr = distToCenterline(ctx, cx, cy, cz);
        if (rr < Rm) md.innerFaces.insert(md.innerFaces.end(), {elemIds[e], face});
    }
    md.leftEndNodes.assign(leftNodes.begin(), leftNodes.end());
    md.rightEndNodes.assign(rightNodes.begin(), rightNodes.end());
    if (md.innerFaces.empty()) { r.message = "边界分类失败：未识别到内壁面（inner_wall）"; return r; }
    if (md.leftEndNodes.empty() || md.rightEndNodes.empty()) { r.message = "边界分类失败：未识别到进/出口端节点集"; return r; }

    out = std::move(md);
    r.ok = true;
    r.message = "弯头 C3D10/C3D4 网格生成成功（OCC 实体 + gmsh）";
    return r;
}

}  // namespace PV
