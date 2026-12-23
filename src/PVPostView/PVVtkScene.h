#pragma once

#include "PVMesh.h"
#include "PVPostCalc.h"
#include "PVPostTypes.h"

#include <QString>

#include <memory>

class vtkRenderer;
class vtkRenderWindow;

// PVVtkScene：基于 FastCAE 随附 VTK 9.4 的三维表面云图渲染场景（与 Qt 解耦）
//   - 输入：节点结果 PostResultSet + 三维网格 PostMeshData（.msh/.inp 四面体/六面体，或自动直管四面体网格）
//   - 输出：vtkRenderer（表面云图 + 色标 + 包围盒），可挂到 QVTKOpenGLNativeWidget 或离屏 vtkRenderWindow
//   - 结果读取、云图着色、色标范围/色带、三维显示全部由 VTK 管线完成

namespace PV {

class PVVtkScene
{
public:
    PVVtkScene();
    ~PVVtkScene();
    PVVtkScene(const PVVtkScene &) = delete;
    PVVtkScene &operator=(const PVVtkScene &) = delete;

    // 构建/重建场景。mesh 无效时，若 useAutoMeshFallback=true 且节点为结构化直管节点云，则自动生成四面体网格。
    bool build(const PostResultSet &result, const PostMeshData &mesh, StressComponent component,
               ColorPalette palette, bool autoScale, double minValue, double maxValue,
               bool showEdges, bool useAutoMeshFallback = true, QString *error = nullptr);

    void clear();

    // 长径比很大的直管默认启用“径向示意放大”（仅显示缩放，不改变应力数值与网格数据）。
    void setRadialExaggeration(bool on);
    bool radialExaggeration() const;
    double radialScale() const;

    vtkRenderer *renderer() const;
    bool valid() const;
    double scalarMin() const;
    double scalarMax() const;
    int surfacePoints() const;
    int surfaceCells() const;

    // 相机复位（preset：0 等轴测，1 轴向俯视，2 径向侧视；管轴 z 朝上）
    void resetCamera(vtkRenderer *ren = nullptr, int preset = 0);

    // 渲染窗口保存为 PNG（离屏导出与 GUI 均可用）
    static bool saveRenderWindowPng(vtkRenderWindow *window, const QString &path);

    // 色标标题（ASCII，避免 VTK 默认字体缺中文字形）
    static QString scalarBarTitle(StressComponent component);

private:
    struct Data;
    std::unique_ptr<Data> d;
};

} // namespace PV