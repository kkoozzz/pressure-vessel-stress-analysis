#pragma once

#include "PVVtkScene.h"

#include <QVTKOpenGLNativeWidget.h>

// PVVtkWidget：FastCAE 后处理同款 VTK 渲染窗口（QVTKOpenGLNativeWidget + 随附 VTK 9.4）
//   - 纯 VTK OpenGL 渲染：三维表面云图、色标、包围盒、鼠标交互旋转/缩放/平移
//   - 替代原先自绘 QPainter 的二维展开云图控件（PVContourWidget 保留作兼容，不再用于云图显示）

namespace PV {

class PVVtkWidget : public QVTKOpenGLNativeWidget
{
public:
    explicit PVVtkWidget(QWidget *parent = nullptr);

    bool setScene(const PostResultSet &result, const PostMeshData &mesh, StressComponent component,
                  ColorPalette palette, bool autoScale, double minValue, double maxValue,
                  bool showEdges, QString *error = nullptr);
    void clearScene();
    void setRadialExaggeration(bool on);
    double radialScale() const;
    bool hasScene() const;
    void resetCamera(int preset = 0);
    bool savePng(const QString &path);
    double scalarMin() const;
    double scalarMax() const;
    int surfacePoints() const;
    int surfaceCells() const;

private:
    void ensureRendererAttached();

    PVVtkScene m_scene;
    bool m_attached = false;
    bool m_hasScene = false;
};

} // namespace PV