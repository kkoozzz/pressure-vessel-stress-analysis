#include "PVCurveWidget.h"

#include <QImage>
#include <QPainter>
#include <QPen>
#include <QPolygonF>

#include <cmath>
#include <limits>

namespace PV {

namespace {

QString formatTick(double v)
{
    const double a = std::fabs(v);
    if (a == 0.0)
        return QStringLiteral("0");
    if (a >= 10000.0 || a < 1e-3)
        return QString::number(v, 'g', 4);
    if (a >= 100.0)
        return QString::number(v, 'f', 1);
    if (a >= 1.0)
        return QString::number(v, 'f', 2);
    return QString::number(v, 'f', 3);
}

} // namespace

PVCurveWidget::PVCurveWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(420, 300);
}

void PVCurveWidget::clear()
{
    m_series.clear();
    update();
}

void PVCurveWidget::addSeries(const QString &name, const QVector<QPointF> &points,
                              const QColor &color)
{
    Series s;
    s.name = name;
    s.points = points;
    s.color = color;
    m_series.append(s);
    update();
}

void PVCurveWidget::setTitle(const QString &title)
{
    m_title = title;
    update();
}

void PVCurveWidget::setAxisLabels(const QString &xLabel, const QString &yLabel)
{
    m_xLabel = xLabel;
    m_yLabel = yLabel;
    update();
}

bool PVCurveWidget::hasData() const
{
    for (const Series &s : m_series) {
        if (!s.points.isEmpty())
            return true;
    }
    return false;
}

void PVCurveWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    draw(p, rect());
}

bool PVCurveWidget::savePng(const QString &path, int width, int height)
{
    if (path.isEmpty() || width < 200 || height < 150)
        return false;
    QImage img(width, height, QImage::Format_RGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    draw(p, QRect(0, 0, width, height));
    p.end();
    return img.save(path);
}

void PVCurveWidget::draw(QPainter &p, const QRect &bounds) const
{
    p.save();
    p.fillRect(bounds, Qt::white);

    QFont titleFont = p.font();
    titleFont.setPointSize(12);
    titleFont.setBold(true);
    p.setFont(titleFont);
    p.setPen(QColor(30, 30, 30));
    p.drawText(QRect(bounds.left() + 12, bounds.top() + 6, bounds.width() - 24, 28),
               Qt::AlignLeft | Qt::AlignVCenter, m_title);

    bool any = false;
    double minX = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();
    for (const Series &s : m_series) {
        for (const QPointF &pt : s.points) {
            if (!std::isfinite(pt.x()) || !std::isfinite(pt.y()))
                continue;
            any = true;
            minX = std::min(minX, pt.x());
            maxX = std::max(maxX, pt.x());
            minY = std::min(minY, pt.y());
            maxY = std::max(maxY, pt.y());
        }
    }

    if (!any) {
        QFont f = p.font();
        f.setPointSize(11);
        f.setBold(false);
        p.setFont(f);
        p.setPen(QColor(120, 120, 120));
        p.drawText(bounds, Qt::AlignCenter, QStringLiteral("无数据"));
        p.restore();
        return;
    }

    if (maxX <= minX)
        maxX = minX + 1.0;
    if (maxY <= minY) {
        minY -= 1.0;
        maxY += 1.0;
    } else {
        const double pad = (maxY - minY) * 0.06;
        minY -= pad;
        maxY += pad;
    }

    const QRect plot(bounds.left() + 88, bounds.top() + 52, std::max(50, bounds.width() - 88 - 40),
                     std::max(50, bounds.height() - 52 - 68));

    // 网格与刻度
    QFont tickFont = p.font();
    tickFont.setPointSize(9);
    tickFont.setBold(false);
    p.setFont(tickFont);

    const int tickCount = 5;
    for (int i = 0; i < tickCount; ++i) {
        const double t = double(i) / double(tickCount - 1);

        const int xpx = plot.left() + int(std::lround(t * plot.width()));
        p.setPen(QPen(QColor(225, 225, 225), 1));
        p.drawLine(xpx, plot.top(), xpx, plot.bottom());
        p.setPen(QColor(60, 60, 60));
        p.drawLine(xpx, plot.bottom(), xpx, plot.bottom() + 5);
        const double xv = minX + t * (maxX - minX);
        p.drawText(QRect(xpx - 46, plot.bottom() + 8, 92, 18), Qt::AlignHCenter | Qt::AlignTop,
                   formatTick(xv));

        const int ypx = plot.bottom() - int(std::lround(t * plot.height()));
        p.setPen(QPen(QColor(225, 225, 225), 1));
        p.drawLine(plot.left(), ypx, plot.right(), ypx);
        p.setPen(QColor(60, 60, 60));
        p.drawLine(plot.left() - 5, ypx, plot.left(), ypx);
        const double yv = minY + t * (maxY - minY);
        p.drawText(QRect(plot.left() - 84, ypx - 9, 76, 18), Qt::AlignRight | Qt::AlignVCenter,
                   formatTick(yv));
    }

    p.setPen(QPen(QColor(90, 90, 90), 1));
    p.drawRect(plot);

    // 曲线
    for (const Series &s : m_series) {
        if (s.points.isEmpty())
            continue;
        QPolygonF poly;
        poly.reserve(s.points.size());
        for (const QPointF &pt : s.points) {
            const double px = plot.left() + (pt.x() - minX) / (maxX - minX) * plot.width();
            const double py = plot.bottom() - (pt.y() - minY) / (maxY - minY) * plot.height();
            poly.append(QPointF(px, py));
        }
        QPen pen(s.color, 2.0);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(poly);
        if (s.points.size() <= 200) {
            p.setBrush(s.color);
            for (const QPointF &pt : poly)
                p.drawEllipse(pt, 2.6, 2.6);
            p.setBrush(Qt::NoBrush);
        }
    }

    // 图例（右上角）
    QFont legendFont = p.font();
    legendFont.setPointSize(9);
    p.setFont(legendFont);
    int legendY = plot.top() + 8;
    for (const Series &s : m_series) {
        if (s.points.isEmpty())
            continue;
        const QRect swatch(plot.right() - 170, legendY + 5, 24, 3);
        p.fillRect(swatch, s.color);
        p.setPen(QColor(50, 50, 50));
        p.drawText(QRect(plot.right() - 140, legendY - 3, 136, 18),
                   Qt::AlignLeft | Qt::AlignVCenter, s.name);
        legendY += 20;
    }

    // 坐标轴标题
    p.setPen(QColor(40, 40, 40));
    p.drawText(QRect(plot.left(), plot.bottom() + 32, plot.width(), 20),
               Qt::AlignHCenter | Qt::AlignTop, m_xLabel);
    p.save();
    p.translate(bounds.left() + 20, plot.center().y());
    p.rotate(-90.0);
    p.drawText(QRect(-plot.height() / 2, -10, plot.height(), 20), Qt::AlignCenter, m_yLabel);
    p.restore();

    p.restore();
}

} // namespace PV