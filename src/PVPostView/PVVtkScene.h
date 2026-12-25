#pragma once

// PVVtkScene —— VTK 9.4 三维表面云图场景（PIMPL 隐藏 VTK 头文件）
//
// FastCAE 后处理改造（v0.2）：
//   vtkUnstructuredGrid（通用 .msh/.inp 四面体/六面体）
//     -> vtkDataSetSurfaceFilter（提取三维表面）
//     -> vtkPolyDataMapper（标量着色 + vtkLookupTable 256 色）
//     -> vtkActor（Phong、边线可切换）+ vtkScalarBarActor + vtkOutlineFilter
// 结果节点与网格节点按 node_id 匹配，ID 对不上时回退最近坐标。
//
// V2-P1-04（B-022）新增：位移变形放大（warp）、剖切平面（slice）、探针取值（probe）。
// 本类不依赖 QWidget，可在无界面环境下做单元测试与离屏导出。

#include "PVMesh.h"
#include "PVPostCalc.h"
#include "PVPostTypes.h"

#include <QString>

class QColor;
class vtkRenderer;
class vtkRenderWindow;

namespace PV {

// 探针读数（V2-P1-04）：返回原始（未变形）节点编号/坐标与该分量数值
struct ProbeResult {
    bool valid = false;
    int nodeId = 0;          // 结果节点号
    int meshNodeIndex = -1;  // 命中的网格节点下标
    double x = 0.0, y = 0.0, z = 0.0; // 原始节点坐标 mm
    double distance = 0.0;   // 点击点到命中节点的三维距离（显示坐标系）
    double value = 0.0;      // 当前分量数值（MPa / mm / N）
    StressComponent component = StressComponent::SigmaEq;
};

class PVVtkScene {
public:
    PVVtkScene();
    ~PVVtkScene();

    // 构建场景；返回 false 时 error 给出原因。保留 v0.2 参数签名不变。
    bool build(const PostResultSet &result, const PostMeshData &mesh, StressComponent component,
               ColorPalette palette, bool autoScale = true, double minValue = 0.0,
               double maxValue = 1.0, bool showEdges = false, bool useAutoMeshFallback = true,
               QString *error = nullptr);

    void clear();
    bool valid() const;

    vtkRenderer *renderer() const;
    double scalarMin() const;
    double scalarMax() const;
    int surfacePoints() const;
    int surfaceCells() const;
    double radialScale() const;

    void setRadialExaggeration(bool on);
    bool radialExaggeration() const;

    // 变形放大：显示坐标 = 原始坐标（含径向放大）+ scale × (ux, uy, uz)
    // 仅影响几何显示，色标/探针数值仍为原始结果。
    void setWarp(bool enabled, double scale = 100.0);
    bool warpEnabled() const;
    double warpScale() const;

    // 剖切：axis 0=X / 1=Y / 2=Z，fraction ∈ [0,1] 为包围盒内位置；fraction=0.5 为中间剖切
    void setSlicePlane(bool enabled, int axis = 2, double fraction = 0.5);
    bool sliceEnabled() const;
    int sliceAxis() const;
    double sliceFraction() const;

    // 当前渲染网格包围盒（含径向放大与变形放大）：minx,miny,minz,maxx,maxy,maxz
    bool bounds(double *out6) const;

    // 探针：按显示坐标取最近节点；或按结果节点号直接读数
    bool probeNearest(double x, double y, double z, ProbeResult &out) const;
    bool probeByNodeId(int nodeId, ProbeResult &out) const;

    // 视角预设：0 等轴测 / 1 轴向俯视 / 2 径向侧视
    void resetCamera(vtkRenderer *ren = nullptr, int preset = 0);

    // 离屏保存当前 RenderWindow 为 1280×720 PNG
    static bool saveRenderWindowPng(vtkRenderWindow *window, const QString &path);

    // 色标标题与分量单位（供 UI/文档/测试共用）
    static QString scalarBarTitle(StressComponent component);

private:
    struct Data;
    Data *d;
};

} // namespace PV