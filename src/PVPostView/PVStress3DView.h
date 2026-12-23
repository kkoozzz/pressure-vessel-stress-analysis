#pragma once

#include "PVPostTypes.h"

#include <QColor>
#include <QPoint>
#include <QString>
#include <QWidget>

#include <vector>

namespace PV {

// 三维应力/位移云图控件（PVPostView · 三维应力云图）
//   - 输入结构化等直管节点结果（由计算网格生成：z 切片 × 半径层 × 周向节点）
//   - QPainter 软渲染：正交投影 + 背面剔除 + 深度排序 + 简单光照，不依赖 OpenGL
//   - 将云图颜色直接映射到管壁三维表面，并绘制色标与极值
//   - 左键拖动旋转、滚轮缩放、双击复位
class PVStress3DView : public QWidget
{
public:
    explicit PVStress3DView(QWidget *parent = nullptr);

    void setResult(const PostResultSet &result);
    void clear();
    void setComponent(StressComponent component);
    void setSurfaceMode(int mode); // 0 外表面，1 内表面
    void setPalette(int palette);  // 0 彩虹，1 蓝-白-红，2 灰度
    void setScaleRange(double minValue, double maxValue);
    void setExaggerateRadial(bool on);
    void resetView();

    bool hasModel() const { return m_hasGrid; }
    bool savePng(const QString &path);

    QSize sizeHint() const override { return QSize(640, 420); }
    QSize minimumSizeHint() const override { return QSize(420, 300); }

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    struct Face {
        int n = 4;
        int v[4] = {-1, -1, -1, -1};
        double value = 0.0;
        bool neutral = false; // 端面环等非主显示面用中性灰色
    };

    bool buildGrid();
    void buildFaces();
    QColor colorFor(double value) const;
    static QColor paletteColor(int palette, double t);

    PostResultSet m_result;
    StressComponent m_component = StressComponent::SigmaEq;
    int m_surfaceMode = 0;
    int m_palette = 0;
    double m_minValue = 0.0;
    double m_maxValue = 1.0;
    double m_exaggK = 1.0;
    bool m_exaggerate = true;

    bool m_hasGrid = false;
    int m_nz = 0;
    int m_nr = 0;
    int m_nt = 0;
    std::vector<int> m_grid; // (iz * nr + ir) * nt + it -> node index in m_result.nodes

    std::vector<Face> m_faces;
    double m_radialK = 1.0;
    double m_cz = 0.0;
    double m_halfX = 1.0, m_halfY = 1.0, m_halfZ = 1.0;

    double m_roll = -0.52;
    double m_pitch = 0.40;
    double m_zoom = 1.0;
    bool m_dragging = false;
    QPoint m_lastPos;
};

} // namespace PV