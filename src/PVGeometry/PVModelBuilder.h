#pragma once

#include "PVModelTypes.h"

#include <string>
#include <vector>

namespace PV {

// 3 号：参数化管道建模与网格划分（FR-01 / FR-03）。
//   v0.1：直管 build(D,t,L) + suggestParams + mesh()（结构化 C3D8）+ 模型片段导出
//   v0.2：单弯头 buildBentPipe(D,t,L1,angleDeg,Rb,L2)（OCC 实体建模：直管 + 弯头 + 直管）
//         + meshByGmsh()（gmsh.exe 划分二阶四面体 C3D10 / 一阶 C3D4，自动识别 inner_wall / left_end / right_end）
//   v0.4：组合建模 buildPipeWithTee()/buildBentTee()——同一根管上同时含弯头（可多个）与支管（三通）：
//         中心线路径 + 直管段开孔支管，OCC 布尔成中空实体，gmsh 自动识别 left_end/right_end/branch_end/inner_wall
class PVModelBuilder {
public:
    struct BentGeometry {
        double D = 0.0, t = 0.0;      // 外径 / 壁厚 mm
        double L1 = 0.0;              // 入口直管起点到弯头起点（沿 +Z）
        double angleDeg = 90.0;       // 弯头角度：45 或 90
        double Rb = 0.0;              // 弯头曲率半径 mm（>=1.5D 长半径）
        double L2 = 0.0;              // 弯头出口直管长度（沿出口切线方向）
    };

    // ---------- v0.1：直管 ----------
    BuildResult build(double D, double t, double L,
                      const std::vector<Fitting>& fittings = {});

    BuildResult build(const std::vector<Segment>& segments,
                      const std::vector<Fitting>& fittings = {});

    // Q-10：h = 壁厚方向径向单元高度，须 0 < h <= t/2；环/轴向密度按长细比自动推导（<=5 万单元）。
    // 返回 valid=false 表示 h 越界或无法满足 5 万单元上限（直管请用 C3D8；弯头/三通/路径 h 为 gmsh 特征尺寸）。
    static MeshParams suggestParams(double D, double t, double L, double h);

    // 直管结构化 C3D8 网格（要求已 build 且 radialLayers >= 2；弯头模型请用 meshByGmsh）
    // params.h > 0 时校验 0 < h <= t/2 且实际径向高度 t/Nr <= h；out.hMm 记实际径向高度 t/Nr。
    BuildResult mesh(const MeshParams& params, MeshData& out) const;

    // 网格质量检查（雅可比/体积、长宽比、四面体 Skewness；阈值见 README §5）
    static BuildResult assessMeshQuality(const MeshData& m, MeshQualityReport& rep);

    // 导出当前已 build 模型的 OCC 中空实体 STEP（直管/弯头/三通/多弯头/弯头+支管组合）。
    // 供 FastCAE 建模接口（FITK InterfaceGeometry 的 FGTImport 几何命令）与外部三维显示使用。
    BuildResult exportGeometryStep(const std::string& stepPath) const;

    // 导出网格为 FastCAE 可导入的 Nastran BDF（固定 8 列格式，BEGIN BULK/ENDDATA）：
    //   C3D8 -> CHEXA（8 节点）、C3D4 -> CTETRA（4 节点）、C3D10 -> CTETRA（取 4 角点的一阶预览网格）。
    // 用于 FastCAE AppRadioss "Import Mesh" → FITKRadiossMeshModel/FITKRadiossPart →
    // GraphVTKObjectPartMesh 三维网格显示（与 FITKUnstructuredMesh 转换互为补充）。
    bool exportMeshBdf(const MeshData& m, const std::string& path) const;

    // 调试导出：只写 *NODE / *ELEMENT
    bool exportMeshInp(const MeshData& m, const std::string& path) const;

    // 导出对接 4 号 CalculiX adapter（*INCLUDE 读取）的模型片段 .inp：
    //   *NODE / *ELEMENT, TYPE=<C3D8|C3D4|C3D10>, ELSET=ALL_ELEMENTS
    //   *NSET left_end / right_end（每行 <=16 个节点号）
    //   *SURFACE, TYPE=ELEMENT, NAME=inner_wall（C3D8: "elem, S6"；四面体: "elem, S1..S4"）
    bool exportModelInp(const MeshData& m, const std::string& path) const;

    // 多弯头路径项：直管段（isBend=false, length>0）或弯头（isBend=true, angleDeg 45/90, Rb 0→1.5D）
    struct PathItem { bool isBend = false; double length = 0.0; double angleDeg = 0.0; double Rb = 0.0; };

    // 三通（等径/缩径）：主管沿 +Z（z∈[0, L1+L2]），支管沿 +X（x∈[0, Lb]）在 z=branchZ 处垂直引出
    struct TeeGeometry {
        double D = 0.0, t = 0.0;      // 主管外径 / 壁厚 mm
        double L1 = 0.0, L2 = 0.0;    // 主管入口直管（0..L1）与出口直管（L1..L1+L2）长度
        double branchZ = 0.0;         // 支管中心线沿主管的 Z 位置（mm）
        double Db = 0.0, tb = 0.0;    // 支管外径 / 壁厚 mm（tb<=0 时取主管壁厚）
        double Lb = 0.0;              // 支管长度（自 x=0 起沿 +X）
    };

    // ---------- v0.2：单弯头（90°/45°） ----------
    // 入口直管 L1（沿 +Z，自原点起）→ 弯头（XZ 平面内向 +X 转 angleDeg，曲率半径 Rb）→ 出口直管 L2
    BuildResult buildBentPipe(double D, double t, double L1, double angleDeg, double Rb, double L2);

    // v0.2：三通（支管）参数校验：主管 D/t/L1/L2；branchZ 需在 (Db/2, L1+L2-Db/2) 内；Db<=D；tb<Db/2
    BuildResult buildTee(double D, double t, double L1, double L2, double branchZ, double Db, double tb, double Lb);

    // v0.2：多弯头路径（直管→弯头→直管→…）：首尾须为直管、弯头不相邻、角度 45/90、Rb>=1.0D（<1.5D 告警）；相邻直管自动合并
    BuildResult buildPipePath(double D, double t, const std::vector<PathItem>& items);

    // v0.4：组合建模——中心线路径（直管/弯头，可多个弯头）的某个直管段上开孔引出支管（三通）
    //   teeS：支管中心沿中心线的弧长位置（mm，自入口 0 起算）；必须落在直管段上且距该直管段两端 >= Db/2。
    //   支管方向：沿该直管段中心线的右手法向 n=(dz,0,-dx) 引出（直管沿 +Z 时 n=+X，与原三通一致）；
    //   Db<=D、tb<=0 默认同主管壁厚、Lb>0。成功后可调用 meshByGmsh()（输出含 branch_end）。
    BuildResult buildPipeWithTee(double D, double t, const std::vector<PathItem>& items,
                                 double teeS, double Db, double tb, double Lb);

    // v0.4：单弯头 + 支管便捷入口（等价于 buildPipeWithTee({S(L1),B(angleDeg,Rb),S(L2)}, teeS, Db, tb, Lb)）
    BuildResult buildBentTee(double D, double t, double L1, double angleDeg, double Rb, double L2,
                             double teeS, double Db, double tb, double Lb);

    // 单弯头结构化六面体网格（C3D8，沿中心线扫掠）：壁厚径向默认 4 层（t/Nr ≤ t/2，满足 Q-10），
    // 环向/轴向按特征尺寸 params.h 划分（h 为沿中心线的轴向/环向目标边长）。用于界面默认单弯管与
    // V2.0 网格无关性对照（h=100→50 两套网格相对差 ≤5%）。不依赖 gmsh，仅需已 buildBentPipe。
    BuildResult meshBentHex(const MeshParams& params, MeshData& out) const;

    // 用 OCC 生成弯头实体（STEP）并调用 gmsh.exe 划分网格（四面体 C3D10/C3D4），
    // 自动分类内壁面（inner_faces）与进/出口端面集（left_end/right_end）。
    // workDir：中间文件目录（需已存在或自动创建）；gmshExe：gmsh.exe 路径；
    // params.h：gmsh 特征尺寸（>0，Q-10：弯头/三通/多弯头以 h 作为特征尺寸，不做 h<=t/2 限制）
    BuildResult meshByGmsh(const MeshParams& params, MeshData& out, const std::string& workDir,
                           const std::string& gmshExe) const;

    // ---------- v0.2 FR-02：模型导入 ----------
    // 读取 STEP/IGES 几何（按扩展名 .step/.stp/.igs/.iges），输出实体/面/边/点数量、体积、表面积、有效性
    BuildResult importGeometry(const std::string& path, GeometryInfo& info) const;
    // 读取 CalculiX/Abaqus 网格 .inp（*NODE + *ELEMENT TYPE=C3D4/C3D8/C3D10；解析 inner_wall 面组与 left_end/right_end 节点集）
    BuildResult importMeshInp(const std::string& path, MeshData& out) const;
    // 读取 Nastran .bdf 网格（GRID + CTETRA/CHEXA，自由格式单行；暂不支持混合单元类型/续行）
    BuildResult importMeshBdf(const std::string& path, MeshData& out) const;

    const std::vector<Segment>& segments() const { return _segments; }
    const std::vector<Fitting>& fittings() const { return _fittings; }
    bool isBuilt() const { return !_segments.empty(); }
    bool isBent() const { return _bent; }
    BentGeometry bentGeometry() const { return _bend; }
    bool isTee() const { return _tee; }
    TeeGeometry teeGeometry() const { return _teeGeom; }
    bool isMultiPath() const { return _path; }
    const std::vector<PathItem>& pathItems() const { return _pathItems; }
    bool isCombined() const { return _combined; }
    struct CombinedGeometry {
        double D = 0.0, t = 0.0;
        std::vector<PathItem> items;  // 中心线路径（已合并相邻直管）
        double teeS = 0.0;            // 支管中心弧长位置 mm
        double Db = 0.0, tb = 0.0, Lb = 0.0;
    };
    CombinedGeometry combinedGeometry() const { return _combinedGeom; }

private:
    std::vector<Segment> _segments;
    std::vector<Fitting> _fittings;
    BentGeometry _bend;
    bool _bent = false;
    TeeGeometry _teeGeom;
    bool _tee = false;
    std::vector<PathItem> _pathItems;
    bool _path = false;
    CombinedGeometry _combinedGeom;
    bool _combined = false;
};

}  // namespace PV
