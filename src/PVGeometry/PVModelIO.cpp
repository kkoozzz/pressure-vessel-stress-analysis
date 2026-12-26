// FR-02 模型导入：STEP/IGES 几何（OCC 读取 + 度量）与 BDF/INP 网格（解析为 MeshData）
#include "PVModelBuilder.h"
#include "PVGeometryPath.h"

#include <IGESControl_Reader.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <STEPControl_Reader.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shape.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace PV {
namespace {

std::string toUpper(std::string s) { for (auto& c : s) c = char(std::toupper((unsigned char)c)); return s; }
std::string toLower(std::string s) { for (auto& c : s) c = char(std::tolower((unsigned char)c)); return s; }

std::vector<double> numbersOf(const std::string& line) {
    std::string t = line;
    for (auto& c : t) if (c == ',' || c == '\t') c = ' ';
    std::istringstream ss(t);
    std::vector<double> v; double d;
    while (ss >> d) v.push_back(d);
    return v;
}

int elementNodes(const std::string& typeUpper) {
    if (typeUpper.rfind("C3D10", 0) == 0) return 10;
    if (typeUpper.rfind("C3D8", 0) == 0) return 8;
    if (typeUpper.rfind("C3D4", 0) == 0) return 4;
    if (typeUpper.rfind("C3D20", 0) == 0) return 20;
    return 0;
}

std::string canonicalType(int npe) {
    switch (npe) { case 4: return "C3D4"; case 8: return "C3D8"; case 10: return "C3D10"; case 20: return "C3D20"; default: return ""; }
}

void sortUnique(std::vector<int>& v) { std::sort(v.begin(), v.end()); v.erase(std::unique(v.begin(), v.end()), v.end()); }

}  // namespace

BuildResult PVModelBuilder::importGeometry(const std::string& path, GeometryInfo& info) const {
    BuildResult r;
    info = GeometryInfo{};
    std::error_code ec;
    if (!std::filesystem::exists(pvpath::fromUtf8(path), ec)) { r.message = "几何文件不存在: " + path; return r; }
    const std::string ext = toLower(pvpath::fromUtf8(path).extension().string());
    TopoDS_Shape shape;
    if (ext == ".step" || ext == ".stp") {
        STEPControl_Reader reader;
        if (reader.ReadFile(path.c_str()) != IFSelect_RetDone) { r.message = "STEP 读取失败（文件损坏或格式错误）: " + path; return r; }
        reader.TransferRoots();
        shape = reader.OneShape();
    } else if (ext == ".igs" || ext == ".iges") {
        IGESControl_Reader reader;
        if (reader.ReadFile(path.c_str()) != IFSelect_RetDone) { r.message = "IGES 读取失败（文件损坏或格式错误）: " + path; return r; }
        reader.TransferRoots();
        shape = reader.OneShape();
    } else {
        r.message = "不支持的几何格式（仅支持 .step/.stp/.igs/.iges）: " + ext;
        return r;
    }
    if (shape.IsNull()) { r.message = "几何为空（未读到任何实体/曲面）"; return r; }

    auto count = [&](TopAbs_ShapeEnum t) {
        int n = 0;
        for (TopExp_Explorer ex(shape, t); ex.More(); ex.Next()) ++n;
        return n;
    };
    info.solids = count(TopAbs_SOLID);
    info.faces = count(TopAbs_FACE);
    info.edges = count(TopAbs_EDGE);
    info.vertices = count(TopAbs_VERTEX);
    if (info.solids > 0) {
        GProp_GProps vp; BRepGProp::VolumeProperties(shape, vp); info.volume_mm3 = vp.Mass();
        GProp_GProps sp; BRepGProp::SurfaceProperties(shape, sp); info.area_mm2 = sp.Mass();
    } else {
        GProp_GProps sp; BRepGProp::SurfaceProperties(shape, sp); info.area_mm2 = sp.Mass();
    }
    BRepCheck_Analyzer ca(shape);
    info.valid = ca.IsValid();

    r.ok = true;
    r.message = "几何导入成功（" + ext + "）";
    return r;
}

BuildResult PVModelBuilder::importMeshInp(const std::string& path, MeshData& out) const {
    BuildResult r;
    std::ifstream in = pvpath::openIn(path);
    if (!in) { r.message = "INP 文件不存在或无法打开: " + path; return r; }

    MeshData m;
    std::string line;
    enum State { NONE, NODE, ELEM, SURF_INNER, NSET_LEFT, NSET_RIGHT } st = NONE;
    int npe = 0; std::string etype;
    int curEid = -1; std::vector<int> curNodes;
    auto flushElem = [&]() {
        if (curEid >= 0) {
            const int want = npe > 0 ? npe : int(curNodes.size());
            if (int(curNodes.size()) >= want) {
                m.elementIds.push_back(curEid);
                for (int k = 0; k < want; ++k) m.elements.push_back(curNodes[k]);
            }
        }
        curEid = -1; curNodes.clear();
    };
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string t = line;
        while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.erase(t.begin());
        if (t.empty() || t[0] == '*') {
            const std::string up = toUpper(t);
            if (up.rfind("**", 0) == 0) continue;
            if (up.rfind("*NODE", 0) == 0) { flushElem(); st = NODE; }
            else if (up.rfind("*ELEMENT", 0) == 0) {
                flushElem();
                const size_t p = up.find("TYPE=");
                npe = 0; etype.clear();
                if (p != std::string::npos) {
                    std::string ty; for (size_t i = p + 5; i < up.size() && (std::isalnum((unsigned char)up[i])); ++i) ty += up[i];
                    etype = ty; npe = elementNodes(ty);
                }
                st = ELEM;
            } else if (up.rfind("*SURFACE", 0) == 0) {
                flushElem();
                st = (up.find("INNER_WALL") != std::string::npos) ? SURF_INNER : NONE;
            } else if (up.rfind("*NSET", 0) == 0) {
                flushElem();
                if (up.find("NSET=LEFT_END") != std::string::npos) st = NSET_LEFT;
                else if (up.find("NSET=RIGHT_END") != std::string::npos) st = NSET_RIGHT;
                else st = NONE;
            } else {
                flushElem(); st = NONE;
            }
            continue;
        }
        if (st == NONE) continue;
        if (st == NODE) {
            const auto v = numbersOf(t);
            if (v.size() >= 4) {
                m.nodeIds.push_back(int(std::llround(v[0])));
                m.nodes.push_back(v[1]); m.nodes.push_back(v[2]); m.nodes.push_back(v[3]);
            }
        } else if (st == ELEM) {
            const auto v = numbersOf(t);
            if (v.empty()) continue;
            size_t a = 0;
            if (curEid < 0) { curEid = int(std::llround(v[0])); a = 1; }
            for (; a < v.size(); ++a) curNodes.push_back(int(std::llround(v[a])));
            if (npe > 0 && int(curNodes.size()) >= npe) flushElem();
        } else if (st == SURF_INNER) {
            const size_t comma = t.find(',');
            if (comma == std::string::npos) continue;
            const int eid = std::atoi(t.substr(0, comma).c_str());
            std::string f = toUpper(t.substr(comma + 1));
            const size_t sPos = f.find('S');
            if (eid > 0 && sPos != std::string::npos) {
                const int face = std::atoi(f.c_str() + sPos + 1);
                if (face > 0) m.innerFaces.insert(m.innerFaces.end(), {eid, face});
            }
        } else if (st == NSET_LEFT || st == NSET_RIGHT) {
            for (double d : numbersOf(t)) (st == NSET_LEFT ? m.leftEndNodes : m.rightEndNodes).push_back(int(std::llround(d)));
        }
    }
    flushElem();

    if (m.nodeIds.empty()) { r.message = "INP 中未找到 *NODE 数据"; return r; }
    if (m.elementIds.empty()) { r.message = "INP 中未找到受支持的 *ELEMENT（C3D4/C3D8/C3D10）"; return r; }
    if (npe == 0) npe = int(m.elements.size() / m.elementIds.size());
    m.nodesPerElement = npe;
    m.elementType = canonicalType(npe);
    m.secondOrder = (npe == 10 || npe == 20);
    sortUnique(m.leftEndNodes); sortUnique(m.rightEndNodes);
    out = std::move(m);
    r.ok = true;
    r.message = "INP 网格导入成功（" + out.elementType + "，" + std::to_string(out.nodeCount()) + " 节点 / " + std::to_string(out.elementCount()) + " 单元）";
    return r;
}

BuildResult PVModelBuilder::importMeshBdf(const std::string& path, MeshData& out) const {
    BuildResult r;
    std::ifstream in = pvpath::openIn(path);
    if (!in) { r.message = "BDF 文件不存在或无法打开: " + path; return r; }
    MeshData m;
    std::vector<int> rawType;  // 每单元节点数
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> f;
        { std::string cur; for (char c : line) { if (c == ',') { f.push_back(cur); cur.clear(); } else cur += c; } f.push_back(cur); }
        for (auto& x : f) { while (!x.empty() && x.front() == ' ') x.erase(x.begin()); while (!x.empty() && x.back() == ' ') x.pop_back(); }
        const std::string kw = toUpper(f[0]);
        if (kw == "GRID" && f.size() >= 6) {
            m.nodeIds.push_back(std::atoi(f[1].c_str()));
            m.nodes.push_back(std::atof(f[3].c_str())); m.nodes.push_back(std::atof(f[4].c_str())); m.nodes.push_back(std::atof(f[5].c_str()));
        } else if (kw == "CTETRA" && f.size() >= 7) {
            m.elementIds.push_back(std::atoi(f[1].c_str()));
            const int n = std::min<int>(int(f.size()) - 3, 10);
            for (int k = 0; k < n; ++k) m.elements.push_back(std::atoi(f[3 + k].c_str()));
            rawType.push_back(n >= 10 ? 10 : 4);
        } else if (kw == "CHEXA" && f.size() >= 11) {
            m.elementIds.push_back(std::atoi(f[1].c_str()));
            for (int k = 0; k < 8; ++k) m.elements.push_back(std::atoi(f[3 + k].c_str()));
            rawType.push_back(8);
        } else if (kw == "ENDDATA") {
            break;
        }
    }
    if (m.nodeIds.empty()) { r.message = "BDF 中未找到 GRID 节点"; return r; }
    if (m.elementIds.empty()) { r.message = "BDF 中未找到 CTETRA/CHEXA 实体单元"; return r; }
    // 仅支持同一种单元类型（按首单元判定）
    const int npe = rawType.empty() ? 4 : rawType.front();
    for (int x : rawType) if (x != npe) { r.message = "BDF 暂不支持混合单元类型（如 CTETRA 与 CHEXA 混用）"; return r; }
    m.nodesPerElement = npe; m.elementType = canonicalType(npe); m.secondOrder = (npe == 10);
    out = std::move(m);
    r.ok = true;
    r.message = "BDF 网格导入成功（" + out.elementType + "，" + std::to_string(out.nodeCount()) + " 节点 / " + std::to_string(out.elementCount()) + " 单元）";
    return r;
}

}  // namespace PV
