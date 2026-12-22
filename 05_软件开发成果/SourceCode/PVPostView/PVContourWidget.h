#pragma once

#include "PVPostCalc.h"

#include <QWidget>

namespace PV {

// PVContourWidget：应力云图绘制控件（FR-07）
//   - 绘制 ContourMap（展开图 θ-z 或轴向剖面 r-z）
//   - 右侧色标（色带可切换、色标范围可调）
//   - 支持离屏导出 PNG（用于报告/回归验证）
class PVContourWidget : public QWidget
{
public:
    explicit PVContourWidget(QWidget *parent = nullptr);

    void setMap(const ContourMap &map, const QString &title, const QString &xLabel,
                const QString &yLabel, const QString &unit);
    void clear();
    void setPalette(ColorPalette palette);
    void setAutoScale(bool autoScale);
    void setScaleRange(double minValue, double maxValue);
    double scaleMin() const;
    double scaleMax() const;
    bool hasMap() const { return m_map.valid(); }

    bool savePng(const QString &path, int width = 1280, int height = 720);

    QSize sizeHint() const override { return QSize(760, 500); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void draw(QPainter &p, const QRect &bounds) const;

    ContourMap m_map;
    QString m_title;
    QString m_xLabel;
    QString m_yLabel;
    QString m_unit;
    ColorPalette m_palette = ColorPalette::Rainbow;
    bool m_autoScale = true;
    double m_manualMin = 0.0;
    double m_manualMax = 1.0;
};

} // namespace PV