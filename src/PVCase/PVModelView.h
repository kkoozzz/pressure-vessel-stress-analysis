#pragma once

#include "PVModelTypes.h"

#include <QPoint>
#include <QString>
#include <QWidget>

#include <vector>

namespace PV {

// 三维模型/网格预览控件（V1.0 补充：在界面内查看 3 号 PVGeometry 的建模/网格结果）
//   - 输入 PVGeometry::MeshData，自动提取边界表面面片（剔除单元间共享内部面）
//   - QPainter 软渲染：透视无关的正交投影 + 背面剔除 + 深度排序 + 法向光照，不依赖 OpenGL
//   - 交互：左键拖动旋转、滚轮缩放、双击复位
//   - 长径比很大（如 DN500 50 m 直管 L/D≈100）时默认按“径向示意放大”显示，可关闭
class PVModelView : public QWidget
{
public:
    explicit PVModelView(QWidget *parent = nullptr);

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
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    struct Face {
        int n = 0;                           // 3（四面体面）或 4（六面体面）
        int v[4] = {0, 0, 0, 0};             // 节点行索引（0-based）
        double nx = 0.0, ny = 0.0, nz = 0.0; // 外法向（原始坐标，已按单元中心定向）
    };

    void buildFaces(const MeshData &mesh);

    MeshData m_mesh;
    std::vector<Face> m_faces; // 边界表面面片
    double m_cx = 0.0, m_cy = 0.0, m_cz = 0.0;
    double m_halfX = 1.0, m_halfY = 1.0, m_halfZ = 1.0;
    double m_radialK = 1.0; // 径向示意放大系数（仅显示用，不改变网格数据）
    QString m_info;

    double m_roll = -0.52;  // 绕观察 X 轴旋转（rad）
    double m_pitch = 0.40;  // 绕观察 Y 轴旋转（rad）
    double m_zoom = 1.0;
    bool m_exaggerate = true;
    bool m_dragging = false;
    QPoint m_lastPos;
};

} // namespace PV
