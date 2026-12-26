#pragma once

#include "PVVtkScene.h"

#include <QVTKOpenGLNativeWidget.h>

#include <functional>

class vtkCallbackCommand;

// PVVtkWidget：FastCAE 后处理同款 VTK 渲染窗口（QVTKOpenGLNativeWidget + 随附 VTK 9.4）
//   - 纯 VTK OpenGL 渲染：三维表面云图、色标、包围盒、鼠标交互旋转/缩放/平移
//   - V2-P1-04：变形放大、剖切平面、探针点选（左键点击模型回调 ProbeResult）
//   - 替代原先自绘 QPainter 的二维展开云图控件（PVContourWidget 保留作兼容，不再用于云图显示）

namespace PV {

class PVVtkWidget : public QVTKOpenGLNativeWidget
{
public:
    explicit PVVtkWidget(QWidget *parent = nullptr);
    ~PVVtkWidget() override;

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

    // V2-P1-04 交互能力
    void setWarp(bool enabled, double scale);
    void setSlicePlane(bool enabled, int axis, double fraction);
    void setProbeMode(bool on);
    bool probeMode() const;
    void setProbeCallback(std::function<void(const ProbeResult &)> callback);
    bool probeByNodeId(int nodeId, ProbeResult &out) const;

private:
    void ensureRendererAttached();
    void ensureProbeObserver();
    void handleProbePick();
    static void onLeftButtonPress(vtkObject *caller, unsigned long eventId, void *clientData,
                                  void *callData);

    PVVtkScene m_scene;
    bool m_attached = false;
    bool m_hasScene = false;
    bool m_probeMode = false;
    std::function<void(const ProbeResult &)> m_probeCallback;
    vtkCallbackCommand *m_pickCommand = nullptr;
};

} // namespace PV