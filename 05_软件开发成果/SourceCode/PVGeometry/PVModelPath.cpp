// v0.2：多弯头路径管道（直管 → 弯头 → 直管 → 弯头 → …）—— OCC 扫掠 + gmsh 四面体网格
// 与单弯头/三通接口一致：MeshData（inner_faces / left_end / right_end），exportModelInp 可用。
#include "PVModelPathInternal.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <IFSelect_ReturnStatus.hxx>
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
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace PV {

namespace {
constexpr double kPiP = 3.14159265358979323846;

gp_Pnt pathPoint(double px, double pz, double phi, double t, double Rb, double* cx = nullptr, double* cz = nullptr) {
    // 弯头中心 C = P + Rb*(cosφ, 0, -sinφ)；圆弧上点 = C + Rb*(-cos(φ+t), 0, sin(φ+t))
    const double ccx = px + Rb * std::cos(phi);
    const double ccz = pz - Rb * std::sin(phi);
    if (cx) *cx = ccx;
    if (cz) *cz = ccz;
    return gp_Pnt(ccx - Rb * std::cos(phi + t), 0.0, ccz + Rb * std::sin(phi + t));
}

TopoDS_Wire pathSpineWire(const std::vector<PVModelBuilder::PathItem>& items, double RbDefault, std::string& err) {
    BRepBuilderAPI_MakeWire w;
    double px = 0.0, pz = 0.0, phi = 0.0;
    int nb = 0;
    for (const auto& it : items) {
        if (!it.isBend) {
            const double nx = px + it.length * std::sin(phi), nz = pz + it.length * std::cos(phi);
            w.Add(BRepBuilderAPI_MakeEdge(gp_Pnt(px, 0.0, pz), gp_Pnt(nx, 0.0, nz)).Edge());
            px = nx; pz = nz;
        } else {
            const double Rb = it.Rb > 0.0 ? it.Rb : RbDefault;
            const double th = it.angleDeg * kPiP / 180.0;
            const double cx = px + Rb * std::cos(phi), cz = pz - Rb * std::sin(phi);
            const gp_Pnt p0(px, 0.0, pz);
            const gp_Pnt pm = pathPoint(px, pz, phi, th * 0.5, Rb);
            const gp_Pnt p1 = pathPoint(px, pz, phi, th, Rb);
            w.Add(BRepBuilderAPI_MakeEdge(GC_MakeArcOfCircle(p0, pm, p1).Value()).Edge());
            px = p1.X(); pz = p1.Z(); phi += th;
            ++nb;
        }
    }
    if (!w.IsDone()) err = "路径中心线 Wire 构建失败";
    return w.Wire();
}

TopoDS_Shape pathTube(const TopoDS_Wire& spine, double R) {
    BRepOffsetAPI_MakePipeShell mk(spine);
    const gp_Circ circ(gp_Ax2(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0)), R);
    BRepBuilderAPI_MakeWire pw;
    pw.Add(BRepBuilderAPI_MakeEdge(circ).Edge());
    mk.Add(pw.Wire(), Standard_False, Standard_False);
    mk.Build();
    if (!mk.IsDone()) return TopoDS_Shape();
    mk.MakeSolid();
    return mk.Shape();
}

double arcDist(const pathdetail::Prim& p, double x, double y, double z) {
    const double vx = x - p.cx, vz = z - p.cz;
    double phi = std::atan2(vz, -vx);          // (-π, π]
    if (phi < 0.0 && p.phi0 >= 0.0) phi += 2.0 * kPiP;
    const double a = p.phi0, b = p.phi0 + p.theta;
    if (phi >= a && phi <= b) {
        const double rc = std::sqrt(vx * vx + vz * vz);
        return std::sqrt((rc - p.R) * (rc - p.R) + y * y);
    }
    const double pc = std::clamp(phi, a, b);
    const double qx = p.cx - p.R * std::cos(pc), qz = p.cz + p.R * std::sin(pc);
    return std::sqrt((x - qx) * (x - qx) + y * y + (z - qz) * (z - qz));
}

}  // namespace

namespace pathdetail {

std::vector<Prim> buildPrims(const std::vector<PVModelBuilder::PathItem>& items, double RbDefault) {
    std::vector<Prim> prims;
    double px = 0.0, pz = 0.0, phi = 0.0;
    for (const auto& it : items) {
        Prim p;
        if (!it.isBend) {
            p.arc = false;
            p.x0 = px; p.z0 = pz; p.dx = std::sin(phi); p.dz = std::cos(phi); p.len = it.length;
            px += it.length * p.dx; pz += it.length * p.dz;
        } else {
            const double Rb = it.Rb > 0.0 ? it.Rb : RbDefault;
            const double th = it.angleDeg * kPiP / 180.0;
            p.arc = true;
            p.cx = px + Rb * std::cos(phi); p.cz = pz - Rb * std::sin(phi);
            p.R = Rb; p.phi0 = phi; p.theta = th;
            const gp_Pnt e = pathPoint(px, pz, phi, th, Rb);
            px = e.X(); pz = e.Z(); phi += th;
        }
        prims.push_back(p);
    }
    return prims;
}

double distToPath(const std::vector<Prim>& prims, double x, double y, double z) {
    double best = 1e300;
    for (const auto& p : prims) {
        if (!p.arc) {
            const double t = std::clamp((x - p.x0) * p.dx + (z - p.z0) * p.dz, 0.0, p.len);
            const double qx = p.x0 + t * p.dx, qz = p.z0 + t * p.dz;
            const double d = std::sqrt((x - qx) * (x - qx) + y * y + (z - qz) * (z - qz));
            if (d < best) best = d;
        } else {
            const double d = arcDist(p, x, y, z);
            if (d < best) best = d;
        }
    }
    return best;
}

double pathTotalLength(const std::vector<PVModelBuilder::PathItem>& items, double RbDefault) {
    double len = 0.0;
    for (const auto& it : items) {
        if (!it.isBend) len += it.length;
        else len += (it.Rb > 0.0 ? it.Rb : RbDefault) * it.angleDeg * kPiP / 180.0;
    }
    return len;
}

PathAnchor locateOnPath(const std::vector<PVModelBuilder::PathItem>& items, double s, double RbDefault) {
    PathAnchor a;
    a.totalLength = pathTotalLength(items, RbDefault);
    double sAcc = 0.0, px = 0.0, pz = 0.0, phi = 0.0;
    for (const auto& it : items) {
        if (!it.isBend) {
            const double L = it.length;
            if (s >= sAcc - 1e-9 && s <= sAcc + L + 1e-9) {
                const double f = std::clamp(s - sAcc, 0.0, L);
                a.ok = true;
                a.onStraight = true;
                a.dx = std::sin(phi); a.dz = std::cos(phi);
                a.nx = a.dz; a.nz = -a.dx;  // 右手法向：直管 +Z 时 +X，与原三通一致
                a.x = px + f * a.dx; a.y = 0.0; a.z = pz + f * a.dz;
                a.sSeg0 = sAcc; a.sSeg1 = sAcc + L;
                return a;
            }
            px += L * std::sin(phi); pz += L * std::cos(phi); sAcc += L;
        } else {
            const double Rb = it.Rb > 0.0 ? it.Rb : RbDefault;
            const double th = it.angleDeg * kPiP / 180.0;
            const double L = Rb * th;
            if (s >= sAcc - 1e-9 && s <= sAcc + L + 1e-9) {
                a.ok = true;
                a.onStraight = false;  // 弯头段不能开孔
                const double f = std::clamp(s - sAcc, 0.0, L);
                const double ang = f / std::max(1e-12, Rb);
                const gp_Pnt pt = pathPoint(px, pz, phi, ang, Rb);
                a.x = pt.X(); a.y = 0.0; a.z = pt.Z();
                a.sSeg0 = sAcc; a.sSeg1 = sAcc + L;
                return a;
            }
            const gp_Pnt e = pathPoint(px, pz, phi, th, Rb);
            px = e.X(); pz = e.Z(); phi += th; sAcc += L;
        }
    }
    return a;
}

bool writePathWithTeeStep(double D, double t, const std::vector<PVModelBuilder::PathItem>& items,
                          double teeS, double Db, double tb, double Lb,
                          const std::string& stepPath, std::string& err) {
    const double Ro = D * 0.5, Ri = Ro - t, RbDefault = 1.5 * D;
    const PathAnchor a = locateOnPath(items, teeS, RbDefault);
    if (!a.ok || !a.onStraight) { err = "支管中心必须位于直管段上（弯头处不能开孔）"; return false; }
    const TopoDS_Wire sp = pathSpineWire(items, RbDefault, err);
    if (!err.empty()) return false;
    TopoDS_Shape outer = pathTube(sp, Ro);
    TopoDS_Shape inner = pathTube(sp, Ri);
    if (outer.IsNull() || inner.IsNull()) { err = "OCC MakePipeShell 失败（路径管道扫掠）"; return false; }
    const double Rbo = Db * 0.5, Rbi = Rbo - tb;
    const gp_Ax2 brAx(gp_Pnt(a.x, a.y, a.z), gp_Dir(a.nx, 0.0, a.nz));
    const TopoDS_Shape brOuter = BRepPrimAPI_MakeCylinder(brAx, Rbo, Lb).Shape();
    const TopoDS_Shape brInner = BRepPrimAPI_MakeCylinder(brAx, Rbi, Lb).Shape();
    BRepAlgoAPI_Fuse fo(outer, brOuter); fo.Build();
    if (!fo.IsDone()) { err = "OCC Fuse（路径主管外壁 + 支管外壁）失败"; return false; }
    BRepAlgoAPI_Fuse fi(inner, brInner); fi.Build();
    if (!fi.IsDone()) { err = "OCC Fuse（路径主管内腔 + 支管内腔）失败"; return false; }
    BRepAlgoAPI_Cut cut(fo.Shape(), fi.Shape()); cut.Build();
    if (!cut.IsDone()) { err = "OCC Cut（组合外壁 − 内腔）失败"; return false; }
    const TopoDS_Shape hollow = cut.Shape();
    BRepCheck_Analyzer ca(hollow);
    if (!ca.IsValid()) { err = "OCC 组合实体有效性检查未通过"; return false; }
    STEPControl_Writer writer;
    writer.Transfer(hollow, STEPControl_AsIs);
    if (writer.Write(stepPath.c_str()) != IFSelect_RetDone) { err = "OCC STEP 写出失败: " + stepPath; return false; }
    return true;
}

bool writePathPipeStep(double D, double t, const std::vector<PVModelBuilder::PathItem>& items,
                       const std::string& stepPath, std::string& err) {
    const double Ro = D * 0.5, Ri = Ro - t, RbDefault = 1.5 * D;
    const TopoDS_Wire sp = pathSpineWire(items, RbDefault, err);
    if (!err.empty()) return false;
    const TopoDS_Shape outer = pathTube(sp, Ro);
    const TopoDS_Shape inner = pathTube(sp, Ri);
    if (outer.IsNull() || inner.IsNull()) { err = "OCC MakePipeShell 失败（多弯头路径扫掠）"; return false; }
    BRepAlgoAPI_Cut cut(outer, inner);
    cut.Build();
    if (!cut.IsDone()) { err = "OCC Boolean Cut（外壁 - 内腔）失败"; return false; }
    const TopoDS_Shape hollow = cut.Shape();
    BRepCheck_Analyzer ca(hollow);
    if (!ca.IsValid()) { err = "OCC 多弯头实体有效性检查未通过"; return false; }
    STEPControl_Writer writer;
    writer.Transfer(hollow, STEPControl_AsIs);
    if (writer.Write(stepPath.c_str()) != IFSelect_RetDone) { err = "OCC STEP 写出失败: " + stepPath; return false; }
    return true;
}

}  // namespace pathdetail

BuildResult PVModelBuilder::buildPipePath(double D, double t, const std::vector<PathItem>& items) {
    BuildResult r;
    char buf[200];
    if (D < 60.0 || D > 2000.0) { std::snprintf(buf, sizeof(buf), "外径 D=%.1f mm 超出允许范围 60~2000 mm（PV-E001）", D); r.message = buf; return r; }
    if (t < 1.0 || t > 50.0)    { std::snprintf(buf, sizeof(buf), "壁厚 t=%.1f mm 超出允许范围 1~50 mm（PV-E001）", t); r.message = buf; return r; }
    if (t >= D * 0.5)           { r.message = "壁厚 t 必须小于 D/2"; return r; }
    if (t > D / 20.0)           { std::snprintf(buf, sizeof(buf), "壁厚 %.1f mm > D/20，不满足薄壁假设（告警不阻断）", t); r.warnings.push_back(buf); }
    if (items.empty())          { r.message = "路径项不能为空（PathItem 列表）"; return r; }
    if (items.front().isBend)   { r.message = "路径必须以直管段开始（第一项 isBend=false, length>0）"; return r; }
    if (items.back().isBend)    { r.message = "路径必须以直管段结束（最后一项 isBend=false, length>0）"; return r; }
    for (size_t i = 0; i < items.size(); ++i) {
        const auto& it = items[i];
        if (!it.isBend) {
            if (it.length <= 0.0) { r.message = "直管段长度必须 > 0（第 " + std::to_string(i + 1) + " 项）"; return r; }
            // 直管前必须不是直管？允许留空，但连续直管会被合并处理
        } else {
            if (i > 0 && items[i - 1].isBend) { r.message = "不允许两个弯头直接相邻（中间需要直管段）"; return r; }
            if (std::fabs(it.angleDeg - 90.0) > 1e-9 && std::fabs(it.angleDeg - 45.0) > 1e-9) {
                r.message = "弯头角度仅支持 90° 或 45°（第 " + std::to_string(i + 1) + " 项）"; return r;
            }
            const double Rb = it.Rb > 0.0 ? it.Rb : 1.5 * D;
            if (Rb < 1.0 * D) { r.message = "弯头曲率半径小于 1.0D，请改为 >= 1.5D 长半径弯头（PV-E008）"; return r; }
            if (Rb < 1.5 * D) { r.warnings.push_back("短半径弯头（Rb < 1.5D），应力集中较大（告警不阻断）"); }
        }
    }
    // 合并相邻直管段（可选），保持顺序
    std::vector<PathItem> merged;
    for (const auto& it : items) {
        if (!it.isBend && !merged.empty() && !merged.back().isBend) merged.back().length += it.length;
        else merged.push_back(it);
    }
    const double total = pathdetail::pathTotalLength(merged, 1.5 * D);
    _pathItems = merged;
    _path = true;
    _bent = false; _bend = BentGeometry{};
    _tee = false; _teeGeom = TeeGeometry{};
    _combinedGeom = CombinedGeometry{}; _combined = false;
    _segments = {Segment{D, t, total, 0.0}};
    _fittings.clear();
    for (const auto& it : merged) {
        if (it.isBend) {
            const double Rb = it.Rb > 0.0 ? it.Rb : 1.5 * D;
            _fittings.push_back(Fitting{it.angleDeg > 60.0 ? Fitting::Type::Elbow90 : Fitting::Type::Elbow45, it.angleDeg, Rb, 0.3});
        }
    }
    r.ok = true;
    r.message = "多弯头路径参数校验通过（OCC 实体 + gmsh 网格请调用 meshByGmsh）";
    return r;
}

BuildResult PVModelBuilder::buildPipeWithTee(double D, double t, const std::vector<PathItem>& items,
                                              double teeS, double Db, double tb, double Lb) {
    BuildResult r;
    char buf[240];
    if (D < 60.0 || D > 2000.0) { std::snprintf(buf, sizeof(buf), "外径 D=%.1f mm 超出允许范围 60~2000 mm（PV-E001）", D); r.message = buf; return r; }
    if (t < 1.0 || t > 50.0)    { std::snprintf(buf, sizeof(buf), "壁厚 t=%.1f mm 超出允许范围 1~50 mm（PV-E001）", t); r.message = buf; return r; }
    if (t >= D * 0.5)           { r.message = "壁厚 t 必须小于 D/2"; return r; }
    if (t > D / 20.0)           { std::snprintf(buf, sizeof(buf), "壁厚 %.1f mm > D/20，不满足薄壁假设（告警不阻断）", t); r.warnings.push_back(buf); }
    if (items.empty())          { r.message = "路径项不能为空（PathItem 列表）"; return r; }
    if (items.front().isBend)   { r.message = "路径必须以直管段开始（第一项 isBend=false, length>0）"; return r; }
    if (items.back().isBend)    { r.message = "路径必须以直管段结束（最后一项 isBend=false, length>0）"; return r; }
    for (size_t i = 0; i < items.size(); ++i) {
        const auto& it = items[i];
        if (!it.isBend) {
            if (it.length <= 0.0) { r.message = "直管段长度必须 > 0（第 " + std::to_string(i + 1) + " 项）"; return r; }
        } else {
            if (i > 0 && items[i - 1].isBend) { r.message = "不允许两个弯头直接相邻（中间需要直管段）"; return r; }
            if (std::fabs(it.angleDeg - 90.0) > 1e-9 && std::fabs(it.angleDeg - 45.0) > 1e-9) {
                r.message = "弯头角度仅支持 90° 或 45°（第 " + std::to_string(i + 1) + " 项）"; return r;
            }
            const double Rb = it.Rb > 0.0 ? it.Rb : 1.5 * D;
            if (Rb < 1.0 * D) { r.message = "弯头曲率半径小于 1.0D，请改为 >= 1.5D 长半径弯头（PV-E008）"; return r; }
            if (Rb < 1.5 * D) { r.warnings.push_back("短半径弯头（Rb < 1.5D），应力集中较大（告警不阻断）"); }
        }
    }
    if (Db <= 0.0)              { r.message = "支管外径 Db 必须 > 0"; return r; }
    if (Db > D + 1e-9)          { r.message = "支管外径 Db 不应大于主管外径 D（缩径支管请取 Db<=D）"; return r; }
    if (tb <= 0.0) tb = t;      // 未给支管壁厚时默认同主管
    if (tb < 1.0 || tb > 50.0)  { r.message = "支管壁厚 tb 超出允许范围 1~50 mm（PV-E001）"; return r; }
    if (tb >= Db * 0.5)         { r.message = "支管壁厚 tb 必须小于 Db/2"; return r; }
    if (Lb <= 0.0)              { r.message = "支管长度 Lb 必须 > 0"; return r; }

    // 合并相邻直管段（与 buildPipePath 一致）
    std::vector<PathItem> merged;
    for (const auto& it : items) {
        if (!it.isBend && !merged.empty() && !merged.back().isBend) merged.back().length += it.length;
        else merged.push_back(it);
    }
    const double total = pathdetail::pathTotalLength(merged, 1.5 * D);
    if (teeS <= 0.0 || teeS >= total) {
        std::snprintf(buf, sizeof(buf), "支管位置 teeS=%.2f 超出中心线总长范围 (0, %.2f) mm", teeS, total);
        r.message = buf; return r;
    }
    const pathdetail::PathAnchor a = pathdetail::locateOnPath(merged, teeS, 1.5 * D);
    if (!a.ok || !a.onStraight) {
        std::snprintf(buf, sizeof(buf), "支管位置 teeS=%.2f 位于弯头段（s∈[%.2f,%.2f]），支管必须开在直管段上", teeS, a.sSeg0, a.sSeg1);
        r.message = buf; return r;
    }
    const double Rbo = Db * 0.5;
    if (teeS - a.sSeg0 < Rbo - 1e-6 || a.sSeg1 - teeS < Rbo - 1e-6) {
        std::snprintf(buf, sizeof(buf), "支管中心 teeS=%.2f 距所在直管段端部过近：需距离 >= Db/2=%.2f mm（直管段弧长范围 [%.2f,%.2f]）", teeS, Rbo, a.sSeg0, a.sSeg1);
        r.message = buf; return r;
    }

    _combinedGeom = CombinedGeometry{D, t, merged, teeS, Db, tb, Lb};
    _combined = true;
    _bent = false; _bend = BentGeometry{};
    _tee = false; _teeGeom = TeeGeometry{};
    _path = false; _pathItems.clear();
    _segments = {Segment{D, t, total, 0.0}};
    _fittings.clear();
    for (const auto& it : merged) {
        if (it.isBend) {
            const double Rb = it.Rb > 0.0 ? it.Rb : 1.5 * D;
            _fittings.push_back(Fitting{it.angleDeg > 60.0 ? Fitting::Type::Elbow90 : Fitting::Type::Elbow45, it.angleDeg, Rb, 0.3});
        }
    }
    _fittings.push_back(Fitting{Fitting::Type::Tee, 0.0, 0.0, 1.5});
    r.ok = true;
    r.message = "弯头 + 支管组合参数校验通过（OCC 实体 + gmsh 网格请调用 meshByGmsh）";
    return r;
}

BuildResult PVModelBuilder::buildBentTee(double D, double t, double L1, double angleDeg, double Rb, double L2,
                                          double teeS, double Db, double tb, double Lb) {
    std::vector<PathItem> items;
    auto straight = [](double len) { PathItem a; a.isBend = false; a.length = len; return a; };
    if (std::fabs(angleDeg) < 1e-12) {
        items.push_back(straight(L1 + L2));
    } else {
        items.push_back(straight(L1));
        PathItem b; b.isBend = true; b.angleDeg = angleDeg; b.Rb = Rb;
        items.push_back(b);
        items.push_back(straight(L2));
    }
    return buildPipeWithTee(D, t, items, teeS, Db, tb, Lb);
}

}  // namespace PV
