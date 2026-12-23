#pragma once

#include "PVPostCalc.h"

#include <QColor>
#include <QWidget>

namespace PV {

// PVCurveWidget：二维 XY 曲线绘制控件（FR-09：挠度沿管轴、压降沿程、壁厚应力分布）
class PVCurveWidget : public QWidget
{
public:
    struct Series {
        QString name;
        QVector<QPointF> points;
        QColor color;
    };

    explicit PVCurveWidget(QWidget *parent = nullptr);

    void clear();
    void addSeries(const QString &name, const QVector<QPointF> &points,
                   const QColor &color = QColor(0, 90, 200));
    void setTitle(const QString &title);
    void setAxisLabels(const QString &xLabel, const QString &yLabel);
    bool hasData() const;
    bool savePng(const QString &path, int width = 1280, int height = 720);

    QSize sizeHint() const override { return QSize(760, 500); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void draw(QPainter &p, const QRect &bounds) const;

    QVector<Series> m_series;
    QString m_title;
    QString m_xLabel;
    QString m_yLabel;
};

} // namespace PV