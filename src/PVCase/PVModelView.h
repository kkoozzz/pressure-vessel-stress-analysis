#pragma once

#include "PVModelTypes.h"

#include <QSize>
#include <QString>
#include <QWidget>

#include <vector>

class QLabel;
class QStackedWidget;
class QVTKOpenGLNativeWidget;

namespace PV {

// 三维模型/网格预览控件（V1.3：VTK 9.4 原生三维渲染）
//   - 输入 PVGeometry::MeshData，提取边界表面面片后交给 VTK 管线渲染（不再是 QPainter 自绘）
//   - 与 6 号 PVPostView 共用 FastCAE 随附 VTK 9.4 / QVTKOpenGLNativeWidget
//   - 交互：左键拖动旋转、滚轮缩放、滚轮平移、双击复位
//   - 长径比很大的直管默认“径向示意放大”（仅显示用，不改变网格数据），可在界面关闭
class PVModelView : public QWidget
{
public:
    explicit PVModelView(QWidget *parent = nullptr);
    ~PVModelView() override;

    void setMesh(const MeshData &mesh);
    void clear();
    void setInfoText(const QString &text);
    void setExaggerateRadial(bool on);
    bool exaggerateRadial() const { return m_exaggerate; }
    void resetView();
    bool hasMesh() const { return !m_faces.empty(); }
    bool savePng(const QString &path);

    QSize sizeHint() const override { return QSize(440, 360); }
    QSize minimumSizeHint() const override { return QSize(320, 280); }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Face {
        int n = 0;                           // 3（四面体面）或 4（六面体面）
        int v[4] = {0, 0, 0, 0};             // 节点行索引（0-based）
        double nx = 0.0, ny = 0.0, nz = 0.0; // 外法向（原始坐标，已按单元中心定向）
    };
    struct Impl;

    void buildFaces(const MeshData &mesh);
    void ensureScene();
    void rebuildActor(bool resetCamera);
    void renderNow();
    void updateFooter();

    MeshData m_mesh;
    std::vector<Face> m_faces;
    double m_cx = 0.0, m_cy = 0.0, m_cz = 0.0;
    double m_halfX = 1.0, m_halfY = 1.0, m_halfZ = 1.0;
    double m_radialK = 1.0;
    QString m_info;
    bool m_exaggerate = true;

    Impl *m_vtk = nullptr;
    QVTKOpenGLNativeWidget *m_vtkWidget = nullptr;
    QStackedWidget *m_stack = nullptr;
    QLabel *m_emptyLabel = nullptr;
    QLabel *m_headerLabel = nullptr;
    QLabel *m_footerLabel = nullptr;
};

} // namespace PV