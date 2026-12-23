#include "PVContourWidget.h"

#include <QImage>
#include <QPainter>
#include <QPen>

#include <cmath>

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

// 色标刻度：按量程自适应小数位，避免极差很小时多个刻度显示成同一个数
QString formatColorTick(double v, double range)
{
    if (!(range > 0.0) || range >= 1.0)
        return formatTick(v);
    int decimals = 2;
    const double step = range / 4.0;
    if (step > 0.0) {
        decimals = int(std::ceil(-std::log10(step)));
        if (decimals < 2)
            decimals = 2;
        if (decimals > 6)
            decimals = 6;
    }
    return QString::number(v, 'f', decimals);
}

} // namespace

PVContourWidget::PVContourWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(420, 300);
}

void PVContourWidget::setMap(const ContourMap &map, const QString &title, const QString &xLabel,
                             const QString &yLabel, const QString &unit)
{
    m_map = map;
    m_title = title;
    m_xLabel = xLabel;
    m_yLabel = yLabel;
    m_unit = unit;
    update();
}

void PVContourWidget::clear()
{
    m_map = ContourMap();
    update();
}

void PVContourWidget::setPalette(ColorPalette palette)
{
    m_palette = palette;
    update();
}

void PVContourWidget::setAutoScale(bool autoScale)
{
    m_autoScale = autoScale;
    update();
}

void PVContourWidget::setScaleRange(double minValue, double maxValue)
{
    m_manualMin = minValue;
    m_manualMax = maxValue;
    update();
}

double PVContourWidget::scaleMin() const
{
    if (!m_map.valid())
        return 0.0;
    return m_autoScale ? m_map.minValue : m_manualMin;
}

double PVContourWidget::scaleMax() const
{
    if (!m_map.valid())
        return 1.0;
    return m_autoScale ? m_map.maxValue : m_manualMax;
}

void PVContourWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    draw(p, rect());
}

bool PVContourWidget::savePng(const QString &path, int width, int height)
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

void PVContourWidget::draw(QPainter &p, const QRect &bounds) const
{
    p.save();
    p.fillRect(bounds, Qt::white);

    // 标题
    QFont titleFont = p.font();
    titleFont.setPointSize(12);
    titleFont.setBold(true);
    p.setFont(titleFont);
    p.setPen(QColor(30, 30, 30));
    p.drawText(QRect(bounds.left() + 12, bounds.top() + 6, bounds.width() - 24, 28),
               Qt::AlignLeft | Qt::AlignVCenter, m_title);

    if (!m_map.valid()) {
        QFont f = p.font();
        f.setPointSize(11);
        f.setBold(false);
        p.setFont(f);
        p.setPen(QColor(120, 120, 120));
        p.drawText(bounds, Qt::AlignCenter,
                   QStringLiteral("无数据：请先加载结果文件（.frd 或 result_<job>.csv）"));
        p.restore();
        return;
    }

    const int leftMargin = 82;
    const int rightMargin = 122;
    const int topMargin = 52;
    const int bottomMargin = 62;
    const QRect plot(bounds.left() + leftMargin, bounds.top() + topMargin,
                     std::max(50, bounds.width() - leftMargin - rightMargin),
                     std::max(50, bounds.height() - topMargin - bottomMargin));

    const double vMin = scaleMin();
    double vMax = scaleMax();
    if (!(vMax > vMin))
        vMax = vMin + 1.0;

    // 1) 云图位图（row 0 = 纵轴最小，绘制时翻转）
    QImage img(m_map.width, m_map.height, QImage::Format_RGB32);
    for (int row = 0; row < m_map.height; ++row) {
        for (int col = 0; col < m_map.width; ++col) {
            const double v = m_map.at(row, col);
            QColor c;
            if (std::isnan(v)) {
                c = QColor(235, 235, 235);
            } else {
                const double t = (v - vMin) / (vMax - vMin);
                c = contourColor(t, m_palette);
            }
            img.setPixel(col, m_map.height - 1 - row, c.rgb());
        }
    }
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.drawImage(plot, img);
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);

    // 2) 边框与坐标轴刻度
    p.setPen(QPen(QColor(90, 90, 90), 1));
    p.drawRect(plot);

    QFont tickFont = p.font();
    tickFont.setPointSize(9);
    tickFont.setBold(false);
    p.setFont(tickFont);
    p.setPen(QColor(60, 60, 60));

    const int tickCount = 5;
    for (int i = 0; i < tickCount; ++i) {
        const double t = double(i) / double(tickCount - 1);
        // x 轴
        const int xpx = plot.left() + int(std::lround(t * plot.width()));
        p.drawLine(xpx, plot.bottom(), xpx, plot.bottom() + 5);
        const double xv = m_map.xMin + t * (m_map.xMax - m_map.xMin);
        p.drawText(QRect(xpx - 46, plot.bottom() + 8, 92, 18), Qt::AlignHCenter | Qt::AlignTop,
                   formatTick(xv));
        // y 轴
        const int ypx = plot.bottom() - int(std::lround(t * plot.height()));
        p.drawLine(plot.left() - 5, ypx, plot.left(), ypx);
        const double yv = m_map.yMin + t * (m_map.yMax - m_map.yMin);
        p.drawText(QRect(plot.left() - 78, ypx - 9, 70, 18), Qt::AlignRight | Qt::AlignVCenter,
                   formatTick(yv));
    }

    // 3) 坐标轴标题
    p.setPen(QColor(40, 40, 40));
    p.drawText(QRect(plot.left(), plot.bottom() + 30, plot.width(), 20),
               Qt::AlignHCenter | Qt::AlignTop, m_xLabel);
    p.save();
    p.translate(bounds.left() + 18, plot.center().y());
    p.rotate(-90.0);
    p.drawText(QRect(-plot.height() / 2, -10, plot.height(), 20), Qt::AlignCenter, m_yLabel);
    p.restore();

    // 4) 色标（右侧，顶端 = 最大值）
    const QRect bar(plot.right() + 26, plot.top(), 16, plot.height());
    QImage grad(1, std::max(2, bar.height()), QImage::Format_RGB32);
    for (int y = 0; y < grad.height(); ++y) {
        const double t = 1.0 - double(y) / double(grad.height() - 1);
        grad.setPixel(0, y, contourColor(t, m_palette).rgb());
    }
    p.drawImage(bar, grad);
    p.setPen(QPen(QColor(90, 90, 90), 1));
    p.drawRect(bar);

    for (int i = 0; i < tickCount; ++i) {
        const double t = double(i) / double(tickCount - 1);
        const int ypx = bar.bottom() - int(std::lround(t * bar.height()));
        p.drawLine(bar.right(), ypx, bar.right() + 4, ypx);
        const double value = vMin + t * (vMax - vMin);
        p.drawText(QRect(bar.right() + 8, ypx - 9, 84, 18), Qt::AlignLeft | Qt::AlignVCenter,
                   formatColorTick(value, vMax - vMin));
    }
    p.setPen(QColor(60, 60, 60));
    p.drawText(QRect(bar.left() - 2, bar.top() - 30, 90, 16), Qt::AlignLeft | Qt::AlignVCenter,
               m_unit);

    p.restore();
}

} // namespace PV