// v0.2：单弯头管道（90°/45°）—— OCC 实体建模（直管 + 弯头 + 直管，中空）+ gmsh.exe 四面体网格
// 接口不变：输出 MeshData（nodes/nodeIds/elements/elementIds/innerFaces/endFaces/leftEndNodes/rightEndNodes），
// 可经 exportModelInp() 生成对接 4 号 CalculiX adapter 的模型片段。
#include "PVModelBuilder.h"
#include "PVModelPathInternal.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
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

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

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
#include <codecvt>
#include <locale>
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

// ---------- 三通辅助 ----------
struct TeeCtx { double Lm = 0, zb = 0, Ro = 0, Ri = 0, Rbo = 0, Rbi = 0, Lb = 0; };
TeeCtx makeTeeCtx(const PVModelBuilder::TeeGeometry& g) {
    TeeCtx c;
    c.Lm = g.L1 + g.L2; c.zb = g.branchZ; c.Ro = g.D * 0.5; c.Ri = c.Ro - g.t;
    c.Rbo = g.Db * 0.5; c.Rbi = c.Rbo - g.tb; c.Lb = g.Lb;
    return c;
}
double distToTeeAxis(const TeeCtx& c, double x, double y, double z, bool branch) {
    if (!branch) {
        const double zc = std::clamp(z, 0.0, c.Lm);
        return std::sqrt(x * x + y * y + (z - zc) * (z - zc));
    }
    const double xc = std::clamp(x, 0.0, c.Lb);
    return std::sqrt((x - xc) * (x - xc) + y * y + (z - c.zb) * (z - c.zb));
}
bool writeStraightPipeStep(const Segment& s, const std::string& stepPath, std::string& err) {
    const double Ro = s.D * 0.5, Ri = Ro - s.t;
    const gp_Ax2 ax(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0));
    const TopoDS_Shape outer = BRepPrimAPI_MakeCylinder(ax, Ro, s.L).Shape();
    const TopoDS_Shape inner = BRepPrimAPI_MakeCylinder(ax, Ri, s.L).Shape();
    BRepAlgoAPI_Cut cut(outer, inner);
    cut.Build();
    if (!cut.IsDone()) { err = "OCC Cut（直管外壁 - 内腔）失败"; return false; }
    const TopoDS_Shape hollow = cut.Shape();
    BRepCheck_Analyzer ca(hollow);
    if (!ca.IsValid()) { err = "OCC 直管实体有效性检查未通过"; return false; }
    STEPControl_Writer writer;
    writer.Transfer(hollow, STEPControl_AsIs);
    if (writer.Write(stepPath.c_str()) != IFSelect_RetDone) { err = "OCC STEP 写出失败: " + stepPath; return false; }
    return true;
}

bool writeTeePipeStep(const PVModelBuilder::TeeGeometry& g, const std::string& stepPath, std::string& err) {
    const double Ro = g.D * 0.5, Ri = Ro - g.t, Rbo = g.Db * 0.5, Rbi = Rbo - g.tb, Lm = g.L1 + g.L2;
    auto mkCyl = [](const gp_Pnt& p, const gp_Dir& d, double R, double H) {
        return BRepPrimAPI_MakeCylinder(gp_Ax2(p, d), R, H).Shape();
    };
    const TopoDS_Shape mo = mkCyl(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1), Ro, Lm);          // 主管外壁
    const TopoDS_Shape bo = mkCyl(gp_Pnt(0, 0, g.branchZ), gp_Dir(1, 0, 0), Rbo, g.Lb); // 支管外壁（+X）
    const TopoDS_Shape mi = mkCyl(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1), Ri, Lm);          // 主管内腔
    const TopoDS_Shape bi = mkCyl(gp_Pnt(0, 0, g.branchZ), gp_Dir(1, 0, 0), Rbi, g.Lb); // 支管内腔
    BRepAlgoAPI_Fuse fo(mo, bo); fo.Build();
    if (!fo.IsDone()) { err = "OCC Fuse（主管+支管外壁）失败"; return false; }
    BRepAlgoAPI_Fuse fi(mi, bi); fi.Build();
    if (!fi.IsDone()) { err = "OCC Fuse（主管+支管内腔）失败"; return false; }
    BRepAlgoAPI_Cut cut(fo.Shape(), fi.Shape()); cut.Build();
    if (!cut.IsDone()) { err = "OCC Cut（三通外壁 − 内腔）失败"; return false; }
    const TopoDS_Shape hollow = cut.Shape();
    BRepCheck_Analyzer ca(hollow);
    if (!ca.IsValid()) { err = "OCC 三通实体有效性检查未通过"; return false; }
    STEPControl_Writer writer;
    writer.Transfer(hollow, STEPControl_AsIs);
    if (writer.Write(stepPath.c_str()) != IFSelect_RetDone) { err = "OCC STEP 写出失败: " + stepPath; return false; }
    return true;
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
    _teeGeom = TeeGeometry{};
    _tee = false;
    _pathItems.clear(); _path = false;
    _combinedGeom = CombinedGeometry{}; _combined = false;
    r.ok = true;
    r.message = "弯头管道参数校验通过（OCC 实体 + gmsh 网格请调用 meshByGmsh）";
    return r;
}

BuildResult PVModelBuilder::meshByGmsh(const MeshParams& params, MeshData& out, const std::string& workDir,
                                       const std::string& gmshExe) const {
    BuildResult r;
    if (!_bent && !_tee && !_path && !_combined) { r.message = "meshByGmsh() 仅用于弯头/三通/多弯头/组合模型：请先调用 buildBentPipe/buildTee/buildPipePath/buildPipeWithTee"; return r; }
    if (params.h <= 0.0) { r.message = "Gmsh 网格需要特征尺寸 params.h > 0（mm，Q-10：弯头/三通/多弯头 h 为 gmsh 特征尺寸）"; return r; }
    std::error_code ec;
    std::filesystem::create_directories(workDir, ec);

    const std::string step = workDir + "/pipe_bend.step";
    const std::string msh = workDir + "/pipe_bend.msh";
    if (_bent) { if (!writeBentPipeStep(_bend, step, r.message)) return r; }
    else if (_tee) { if (!writeTeePipeStep(_teeGeom, step, r.message)) return r; }
    else if (_combined) {
        const Segment& s0 = _segments.front();
        if (!pathdetail::writePathWithTeeStep(s0.D, s0.t, _combinedGeom.items, _combinedGeom.teeS,
                                              _combinedGeom.Db, _combinedGeom.tb, _combinedGeom.Lb, step, r.message)) return r;
    } else {
        const Segment& s0 = _segments.front();
        if (!pathdetail::writePathPipeStep(s0.D, s0.t, _pathItems, step, r.message)) return r;
    }

    // 调 gmsh.exe（批处理）：用 CreateProcessW 直接启动（不经 cmd.exe，避免引号/正斜杠解析问题），
    // gmsh 的 stdout/stderr 独立重定向到工作目录日志，不再继承父进程的句柄；
    // 失败时把退出码与 gmsh 输出末几行一起带回，便于定位参数/路径/网格问题。
    {
#if defined(_WIN32)
        // Qt QString::toStdString() 在 Windows 下是 UTF-8；直接按字节转 wchar_t 会把中文路径（如“工程软件过程与质量课程设计”）弄坏。
        // 用 MultiByteToWideChar 按 UTF-8 正确解码，并把路径分隔符统一成反斜杠。
        auto widen = [](const std::string& a) {
            std::wstring w;
            try {
                std::wstring_convert<std::codecvt_utf8_utf16<wchar_t>> cv;
                w = cv.from_bytes(a);
            } catch (...) {
                w.assign(a.begin(), a.end());
            }
            for (wchar_t& c : w) if (c == L'/') c = L'\\';
            return w;
        };
        // 按 Windows 命令行规则给单个参数加引号（空串或含空格/制表符/引号时），并处理反斜杠与引号的转义
        auto quoteArg = [](const std::wstring& a) {
            if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
            std::wstring q;
            q.push_back(L'"');
            for (size_t i = 0; i < a.size();) {
                size_t bs = 0;
                while (i < a.size() && a[i] == L'\\') { ++bs; ++i; }
                if (i == a.size()) { q.append(bs * 2, L'\\'); break; }
                if (a[i] == L'"') {
                    q.append(bs * 2 + 1, L'\\');
                    q.push_back(L'"');
                } else {
                    q.append(bs, L'\\');
                    q.push_back(a[i]);
                }
                ++i;
            }
            q.push_back(L'"');
            return q;
        };
        const std::wstring wexe = widen(gmshExe);
        const std::wstring wstep = widen(step);
        const std::wstring wmsh = widen(msh);
        const std::string logPath = workDir + "/gmsh_run.log";
        const std::wstring wlog = widen(logPath);
        char hbuf[64], cbuf[64]; std::snprintf(hbuf, sizeof(hbuf), "%.8g", params.h); std::snprintf(cbuf, sizeof(cbuf), "%.8g", 0.5 * params.h);
        const std::vector<std::wstring> args = {wexe, wstep, L"-3", L"-clmax", widen(hbuf), L"-clmin", widen(cbuf),
                                                L"-order", params.secondOrder ? L"2" : L"1", L"-format", L"msh2",
                                                L"-o", wmsh, L"-v", L"2"};
        std::wstring cmdLine;
        for (size_t i = 0; i < args.size(); ++i) {
            if (i) cmdLine.push_back(L' ');
            cmdLine += quoteArg(args[i]);
        }
        std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
        cmdBuf.push_back(L'\0');

        SECURITY_ATTRIBUTES sa{};
        sa.nLength = static_cast<DWORD>(sizeof(sa));
        sa.bInheritHandle = TRUE;
        HANDLE hLog = CreateFileW(wlog.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        HANDLE hNul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        STARTUPINFOW si{};
        si.cb = static_cast<DWORD>(sizeof(si));
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = (hNul != INVALID_HANDLE_VALUE) ? hNul : nullptr;
        si.hStdOutput = (hLog != INVALID_HANDLE_VALUE) ? hLog : nullptr;
        si.hStdError = si.hStdOutput;
        PROCESS_INFORMATION pi{};
        const BOOL ok = CreateProcessW(wexe.c_str(), cmdBuf.data(), nullptr, nullptr, TRUE,
                                       CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        DWORD exitCode = 0;
        const bool spawned = (ok != FALSE);
        if (spawned) {
            WaitForSingleObject(pi.hProcess, INFINITE);
            GetExitCodeProcess(pi.hProcess, &exitCode);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        } else {
            exitCode = GetLastError();
        }
        if (hLog != INVALID_HANDLE_VALUE) CloseHandle(hLog);
        if (hNul != INVALID_HANDLE_VALUE) CloseHandle(hNul);

        if (!spawned || exitCode != 0) {
            // 取 gmsh 输出最后 3 行非空内容附在错误信息里（过长时截断）
            std::string detail;
            {
                std::ifstream lf(logPath);
                std::string line;
                std::vector<std::string> lines;
                while (std::getline(lf, line)) {
                    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
                    if (!line.empty()) lines.push_back(line);
                }
                const size_t first = lines.size() > 3 ? lines.size() - 3 : 0;
                for (size_t i = first; i < lines.size(); ++i) {
                    if (!detail.empty()) detail += " | ";
                    detail += lines[i];
                }
                if (detail.size() > 400) detail = detail.substr(0, 400) + "...";
            }
            std::string msg = spawned
                ? "gmsh.exe 执行失败（exit=" + std::to_string(int(exitCode)) + "）"
                : "gmsh.exe 启动失败（error=" + std::to_string(int(exitCode)) + "）";
            msg += "，请检查 gmsh 路径与网格参数: " + gmshExe;
            if (!detail.empty()) msg += "；gmsh 输出: " + detail;
            r.message = msg;
            return r;
        }
        std::error_code rmEc;
        std::filesystem::remove(logPath, rmEc);  // 成功时清掉日志，不留临时文件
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
                    for (int k = 0; k < stride; ++k) {
                        if (idIndex.find(nd[k]) == idIndex.end()) {
                            r.message = "gmsh 输出单元引用了不存在的节点（msh2 文件不完整）";
                            return r;
                        }
                    }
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
                            if (bestk < 0) {
                                r.message = "gmsh 二次单元缺少边中节点（msh2 文件不完整）";
                                return r;
                            }
                            used[bestk] = true;
                            ordered.push_back(mid[bestk]);
                            // 线性化中节点：gmsh -order 2 会把边中节点投影到 OCC 曲面上，粗网格时偏离直边中点
                            // 可达 7.5mm（壁厚 10mm 的 DN500 弯头），CalculiX e_c3d 按直边二次单元检查 Jacobian，
                            // 会报 "nonpositive jacobian"（子四面体体积转负）。这里把中节点坐标改回直边中点，
                            // 与一阶网格使用同一组顶点/面三角形几何，CalculiX C3D10 可正常求解。
                            const int mi = idIndex[mid[bestk]] * 3;
                            nodes[mi + 0] = 0.5 * (a[0] + b[0]);
                            nodes[mi + 1] = 0.5 * (a[1] + b[1]);
                            nodes[mi + 2] = 0.5 * (a[2] + b[2]);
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

    MeshData md;
    md.nodes = nodes; md.nodeIds = nodeIds; md.elements = elems; md.elementIds = elemIds;
    md.hMm = params.h;
    md.hFeatureSize = true;  // Q-10：gmsh 四面体网格的 h 为特征尺寸（clmax），不是壁厚径向高度
    md.elementType = params.secondOrder ? "C3D10" : "C3D4";
    md.nodesPerElement = stride;
    md.secondOrder = params.secondOrder;
    auto P = [&](int nid) { const int idx = idIndex[nid] * 3; return std::array<double, 3>{nodes[idx], nodes[idx + 1], nodes[idx + 2]}; };
    std::set<int> leftNodes, rightNodes, branchNodes;
    // 用三角形三个顶点的半径均值判定内外壁；不能用三角形形心到轴线距离——
    // 粗网格时外壁三角形的形心会因弦高向轴内偏移，被误判成内壁面。
    auto vertexAvg = [&](const int* nd, int face, auto&& distFn) {
        const int* idx = kFace[face - 1];
        double s = 0.0;
        for (int k = 0; k < 3; ++k) {
            const auto p = P(nd[idx[k]]);
            s += distFn(p[0], p[1], p[2]);
        }
        return s / 3.0;
    };

    if (_bent) {
        const BentCtx ctx = makeCtx(_bend);
        const double Rm = 0.5 * (ctx.Ri + ctx.Ro);
        const double eps = 1e-6 * std::max(1.0, _bend.D);
        for (const auto& kv : fmap) {
            if (kv.second.count != 1) continue;
            const int e = kv.second.elem, face = kv.second.face;
            const int* nd = &elems[size_t(e) * stride];
            const auto p1 = P(nd[kFace[face - 1][0]]), p2 = P(nd[kFace[face - 1][1]]), p3 = P(nd[kFace[face - 1][2]]);
            bool onInlet = true, onOutlet = true;
            for (const auto& p : {p1, p2, p3}) {
                if (std::fabs(p[2]) > eps) onInlet = false;
                if (std::fabs((p[0] - ctx.Ex) * ctx.dx + (p[2] - ctx.Ez) * ctx.dz - ctx.L2) > eps) onOutlet = false;
            }
            if (onInlet || onOutlet) {
                md.endFaces.insert(md.endFaces.end(), {elemIds[e], face});
                for (int k = 0; k < stride; ++k) {
                    const auto p = P(nd[k]);
                    if (onInlet && std::fabs(p[2]) <= eps) leftNodes.insert(nd[k]);
                    if (onOutlet && std::fabs((p[0] - ctx.Ex) * ctx.dx + (p[2] - ctx.Ez) * ctx.dz - ctx.L2) <= eps) rightNodes.insert(nd[k]);
                }
                continue;
            }
            const double rr = vertexAvg(nd, face, [&](double x, double y, double z) {
                return distToCenterline(ctx, x, y, z);
            });
            if (rr < Rm) md.innerFaces.insert(md.innerFaces.end(), {elemIds[e], face});
        }
    } else if (_path) {
        // 多弯头路径：入口端面 z=0（原点附近）、出口端面沿最后直管末端平面；壁面按到中心线路径距离分内/外
        const Segment& s0 = _segments.front();
        const double Ro = s0.D * 0.5, Ri = Ro - s0.t, Rm = 0.5 * (Ri + Ro);
        const double eps = 1e-6 * std::max(1.0, s0.D);
        const auto prims = pathdetail::buildPrims(_pathItems, 1.5 * s0.D);
        double ex = 0.0, ez = 0.0, dxe = 0.0, dze = 1.0, ph = 0.0;
        for (const auto& it : _pathItems) {
            if (!it.isBend) { ex += it.length * std::sin(ph); ez += it.length * std::cos(ph); }
            else {
                const double Rb = it.Rb > 0.0 ? it.Rb : 1.5 * s0.D;
                const double th = it.angleDeg * kPi / 180.0;
                const double cx = ex + Rb * std::cos(ph), cz = ez - Rb * std::sin(ph);
                ph += th;
                ex = cx - Rb * std::cos(ph); ez = cz + Rb * std::sin(ph);
            }
        }
        dxe = std::sin(ph); dze = std::cos(ph);
        for (const auto& kv : fmap) {
            if (kv.second.count != 1) continue;
            const int e = kv.second.elem, face = kv.second.face;
            const int* nd = &elems[size_t(e) * stride];
            const auto p1 = P(nd[kFace[face - 1][0]]), p2 = P(nd[kFace[face - 1][1]]), p3 = P(nd[kFace[face - 1][2]]);
            bool onInlet = true, onOutlet = true;
            for (const auto& p : {p1, p2, p3}) {
                if (std::fabs(p[2]) > eps || std::fabs(p[0]) > Ro + eps || std::fabs(p[1]) > Ro + eps) onInlet = false;
                if (std::fabs((p[0] - ex) * dxe + (p[2] - ez) * dze) > eps) onOutlet = false;
            }
            if (onInlet || onOutlet) {
                md.endFaces.insert(md.endFaces.end(), {elemIds[e], face});
                for (int k = 0; k < stride; ++k) {
                    const auto p = P(nd[k]);
                    if (onInlet && std::fabs(p[2]) <= eps && std::fabs(p[0]) <= Ro + eps && std::fabs(p[1]) <= Ro + eps) leftNodes.insert(nd[k]);
                    if (onOutlet && std::fabs((p[0] - ex) * dxe + (p[2] - ez) * dze) <= eps) rightNodes.insert(nd[k]);
                }
                continue;
            }
            const double rr = vertexAvg(nd, face, [&](double x, double y, double z) {
                return pathdetail::distToPath(prims, x, y, z);
            });
            if (rr < Rm) md.innerFaces.insert(md.innerFaces.end(), {elemIds[e], face});
        }
    } else if (_combined) {
        // 组合建模：中心线路径（直管/弯头）+ 某直管段上的支管（三通）
        const Segment& s0 = _segments.front();
        const double Ro = s0.D * 0.5, Ri = Ro - s0.t;
        const double Rbo = _combinedGeom.Db * 0.5, Rbi = Rbo - _combinedGeom.tb, Lb = _combinedGeom.Lb;
        const double eps = 1e-6 * std::max(1.0, s0.D);
        const auto prims = pathdetail::buildPrims(_combinedGeom.items, 1.5 * s0.D);
        const auto anc = pathdetail::locateOnPath(_combinedGeom.items, _combinedGeom.teeS, 1.5 * s0.D);
        const double px = anc.x, pz = anc.z, nx = anc.nx, nz = anc.nz;
        const double bex = px + Lb * nx, bez = pz + Lb * nz;  // 支管端面中心
        // 路径出口端点与切向
        double ex = 0.0, ez = 0.0, dxe = 0.0, dze = 1.0, ph = 0.0;
        for (const auto& it : _combinedGeom.items) {
            if (!it.isBend) { ex += it.length * std::sin(ph); ez += it.length * std::cos(ph); }
            else {
                const double Rb = it.Rb > 0.0 ? it.Rb : 1.5 * s0.D;
                const double th = it.angleDeg * kPi / 180.0;
                const double cx = ex + Rb * std::cos(ph), cz = ez - Rb * std::sin(ph);
                ph += th;
                ex = cx - Rb * std::cos(ph); ez = cz + Rb * std::sin(ph);
            }
        }
        dxe = std::sin(ph); dze = std::cos(ph);
        auto distBranchAxis = [&](double x, double y, double z) {
            const double u = std::clamp((x - px) * nx + (z - pz) * nz, 0.0, Lb);
            const double qx = px + u * nx, qz = pz + u * nz;
            return std::sqrt((x - qx) * (x - qx) + y * y + (z - qz) * (z - qz));
        };
        for (const auto& kv : fmap) {
            if (kv.second.count != 1) continue;
            const int e = kv.second.elem, face = kv.second.face;
            const int* nd = &elems[size_t(e) * stride];
            const auto p1 = P(nd[kFace[face - 1][0]]), p2 = P(nd[kFace[face - 1][1]]), p3 = P(nd[kFace[face - 1][2]]);
            const double cx = (p1[0] + p2[0] + p3[0]) / 3.0, cy = (p1[1] + p2[1] + p3[1]) / 3.0, cz = (p1[2] + p2[2] + p3[2]) / 3.0;
            bool onInlet = true, onOutlet = true, onBranch = true;
            for (const auto& p : {p1, p2, p3}) {
                if (std::fabs(p[2]) > eps || std::fabs(p[0]) > Ro + eps || std::fabs(p[1]) > Ro + eps) onInlet = false;
                if (std::fabs((p[0] - ex) * dxe + (p[2] - ez) * dze) > eps) onOutlet = false;
                if (std::fabs((p[0] - bex) * nx + (p[2] - bez) * nz) > eps) onBranch = false;
            }
            if (onBranch) {
                const double dEnd = std::sqrt((cx - bex) * (cx - bex) + cy * cy + (cz - bez) * (cz - bez));
                if (dEnd > Rbo + 1e-4 * std::max(1.0, Rbo)) onBranch = false;
            }
            if (onInlet || onOutlet || onBranch) {
                md.endFaces.insert(md.endFaces.end(), {elemIds[e], face});
                for (int k = 0; k < stride; ++k) {
                    const auto p = P(nd[k]);
                    if (onInlet && std::fabs(p[2]) <= eps && std::fabs(p[0]) <= Ro + eps && std::fabs(p[1]) <= Ro + eps) leftNodes.insert(nd[k]);
                    if (onOutlet && std::fabs((p[0] - ex) * dxe + (p[2] - ez) * dze) <= eps) rightNodes.insert(nd[k]);
                    if (onBranch && std::fabs((p[0] - bex) * nx + (p[2] - bez) * nz) <= eps
                        && std::sqrt((p[0] - bex) * (p[0] - bex) + p[1] * p[1] + (p[2] - bez) * (p[2] - bez)) <= Rbo + eps * 10) branchNodes.insert(nd[k]);
                }
                continue;
            }
            // 壁面：到主管中心线距离与到支管轴线距离，分别比较内/外半径（按顶点均值判定）
            const double rm = vertexAvg(nd, face, [&](double x, double y, double z) {
                return pathdetail::distToPath(prims, x, y, z);
            });
            const double rb = vertexAvg(nd, face, [&](double x, double y, double z) {
                return distBranchAxis(x, y, z);
            });
            const double cin = std::min(std::fabs(rm - Ri), std::fabs(rb - Rbi));
            const double coutv = std::min(std::fabs(rm - Ro), std::fabs(rb - Rbo));
            if (cin < coutv) md.innerFaces.insert(md.innerFaces.end(), {elemIds[e], face});
        }
    } else {
        // 三通：主管 z∈[0,Lm]、支管 x∈[0,Lb] 于 z=zb 引出（+X）
        const TeeCtx tc = makeTeeCtx(_teeGeom);
        const double eps = 1e-6 * std::max(1.0, _teeGeom.D);
        for (const auto& kv : fmap) {
            if (kv.second.count != 1) continue;
            const int e = kv.second.elem, face = kv.second.face;
            const int* nd = &elems[size_t(e) * stride];
            const auto p1 = P(nd[kFace[face - 1][0]]), p2 = P(nd[kFace[face - 1][1]]), p3 = P(nd[kFace[face - 1][2]]);
            bool onInlet = true, onOutlet = true, onBranch = true;
            for (const auto& p : {p1, p2, p3}) {
                if (std::fabs(p[2]) > eps) onInlet = false;
                if (std::fabs(p[2] - tc.Lm) > eps) onOutlet = false;
                if (std::fabs(p[0] - tc.Lb) > eps) onBranch = false;
            }
            if (onInlet || onOutlet || onBranch) {
                md.endFaces.insert(md.endFaces.end(), {elemIds[e], face});
                for (int k = 0; k < stride; ++k) {
                    const auto p = P(nd[k]);
                    if (onInlet && std::fabs(p[2]) <= eps) leftNodes.insert(nd[k]);
                    if (onOutlet && std::fabs(p[2] - tc.Lm) <= eps) rightNodes.insert(nd[k]);
                    if (onBranch && std::fabs(p[0] - tc.Lb) <= eps) branchNodes.insert(nd[k]);
                }
                continue;
            }
            // 壁面：距主管/支管轴线距离，比较更接近内半径还是外半径（按顶点均值判定）
            const double rm = vertexAvg(nd, face, [&](double x, double y, double z) {
                return distToTeeAxis(tc, x, y, z, false);
            });
            const double rb = vertexAvg(nd, face, [&](double x, double y, double z) {
                return distToTeeAxis(tc, x, y, z, true);
            });
            const double cin = std::min(std::fabs(rm - tc.Ri), std::fabs(rb - tc.Rbi));
            const double coutv = std::min(std::fabs(rm - tc.Ro), std::fabs(rb - tc.Rbo));
            if (cin < coutv) md.innerFaces.insert(md.innerFaces.end(), {elemIds[e], face});
        }
    }
    md.leftEndNodes.assign(leftNodes.begin(), leftNodes.end());
    md.rightEndNodes.assign(rightNodes.begin(), rightNodes.end());
    md.branchEndNodes.assign(branchNodes.begin(), branchNodes.end());
    if (md.innerFaces.empty()) { r.message = "边界分类失败：未识别到内壁面（inner_wall）"; return r; }
    if (md.leftEndNodes.empty() || md.rightEndNodes.empty()) { r.message = "边界分类失败：未识别到进/出口端节点集"; return r; }
    if ((_tee || _combined) && md.branchEndNodes.empty()) { r.message = "边界分类失败：未识别到支管端面节点集（branch_end）"; return r; }

    out = std::move(md);
    r.ok = true;
    r.message = _bent ? "弯头 C3D10/C3D4 网格生成成功（OCC 实体 + gmsh）"
                      : (_tee ? "三通 C3D10/C3D4 网格生成成功（OCC 实体 + gmsh）"
                              : (_combined ? "弯头+支管组合 C3D10/C3D4 网格生成成功（OCC 实体 + gmsh）"
                                           : "多弯头路径 C3D10/C3D4 网格生成成功（OCC 实体 + gmsh）"));
    return r;
}


BuildResult PVModelBuilder::buildTee(double D, double t, double L1, double L2, double branchZ,
                                     double Db, double tb, double Lb) {
    BuildResult r;
    char buf[200];
    if (D < 60.0 || D > 2000.0) { std::snprintf(buf, sizeof(buf), "外径 D=%.1f mm 超出允许范围 60~2000 mm（PV-E001）", D); r.message = buf; return r; }
    if (t < 1.0 || t > 50.0)    { std::snprintf(buf, sizeof(buf), "壁厚 t=%.1f mm 超出允许范围 1~50 mm（PV-E001）", t); r.message = buf; return r; }
    if (t >= D * 0.5)           { r.message = "壁厚 t 必须小于 D/2"; return r; }
    if (t > D / 20.0)           { std::snprintf(buf, sizeof(buf), "壁厚 %.1f mm > D/20，不满足薄壁假设（告警不阻断）", t); r.warnings.push_back(buf); }
    if (L1 <= 0.0 || L2 <= 0.0) { r.message = "主管入口/出口直管长度 L1、L2 必须 > 0"; return r; }
    if (Db <= 0.0)              { r.message = "支管外径 Db 必须 > 0"; return r; }
    if (Db > D + 1e-9)          { r.message = "支管外径 Db 不应大于主管外径 D（缩径支管请取 Db<=D）"; return r; }
    if (tb <= 0.0) tb = t;      // 未给支管壁厚时默认同主管
    if (tb < 1.0 || tb > 50.0)  { r.message = "支管壁厚 tb 超出允许范围 1~50 mm（PV-E001）"; return r; }
    if (tb >= Db * 0.5)         { r.message = "支管壁厚 tb 必须小于 Db/2"; return r; }
    if (Lb <= 0.0)              { r.message = "支管长度 Lb 必须 > 0"; return r; }
    const double Lm = L1 + L2, Rbo = Db * 0.5;
    if (branchZ <= Rbo || branchZ >= Lm - Rbo) {
        std::snprintf(buf, sizeof(buf), "支管位置 branchZ=%.1f 距主管端部过近：需 %.1f < branchZ < %.1f（Db/2 以内）", branchZ, Rbo, Lm - Rbo);
        r.message = buf; return r;
    }
    _teeGeom = TeeGeometry{D, t, L1, L2, branchZ, Db, tb, Lb};
    _tee = true;
    _bent = false; _bend = BentGeometry{};
    _path = false; _pathItems.clear();
    _combinedGeom = CombinedGeometry{}; _combined = false;
    _segments = {Segment{D, t, Lm, 0.0}};
    _fittings = {Fitting{Fitting::Type::Tee, 0.0, 0.0, 1.5}};
    r.ok = true;
    r.message = "三通参数校验通过（OCC 实体 + gmsh 网格请调用 meshByGmsh）";
    return r;
}

BuildResult PVModelBuilder::exportGeometryStep(const std::string& stepPath) const {
    BuildResult r;
    if (stepPath.empty()) { r.message = "STEP 输出路径为空"; return r; }
    std::string err;
    bool ok = false;
    if (_bent) ok = writeBentPipeStep(_bend, stepPath, err);
    else if (_tee) ok = writeTeePipeStep(_teeGeom, stepPath, err);
    else if (_combined) {
        const Segment& s0 = _segments.front();
        ok = pathdetail::writePathWithTeeStep(s0.D, s0.t, _combinedGeom.items, _combinedGeom.teeS,
                                               _combinedGeom.Db, _combinedGeom.tb, _combinedGeom.Lb, stepPath, err);
    } else if (_path) {
        const Segment& s0 = _segments.front();
        ok = pathdetail::writePathPipeStep(s0.D, s0.t, _pathItems, stepPath, err);
    } else if (_segments.size() == 1) {
        ok = writeStraightPipeStep(_segments.front(), stepPath, err);
    } else {
        err = "尚未 build 模型（请先调用 build/buildBentPipe/buildTee/buildPipePath/buildPipeWithTee）";
    }
    r.ok = ok;
    r.message = ok ? ("OCC 中空实体 STEP 已写出: " + stepPath) : err;
    return r;
}

}  // namespace PV
