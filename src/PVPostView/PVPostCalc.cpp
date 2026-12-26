#include "PVPostCalc.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMap>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace PV {

namespace {

constexpr double kPi = 3.14159265358979323846;

qint64 keyOf(double v)
{
    return static_cast<qint64>(std::llround(v * 1000.0));
}

QString makeBadFileDetail(const QString &detail)
{
    return QStringLiteral("PV-E007 压力结果文件缺失或损坏（%1）").arg(detail);
}

QByteArray formatNumber(double v, int significantDigits)
{
    return QString::number(v, 'g', significantDigits).toUtf8();
}

bool writeBytes(const QString &path, const QByteArray &data)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    const qint64 written = f.write(data);
    f.close();
    return written == data.size();
}

// 在 (K 个最近邻) 数组里按距离插入一个候选点
void insertNeighbor(double d2, double value, double *distances, double *values, int k)
{
    if (d2 >= distances[k - 1])
        return;
    int pos = k - 1;
    while (pos > 0 && distances[pos - 1] > d2) {
        distances[pos] = distances[pos - 1];
        values[pos] = values[pos - 1];
        --pos;
    }
    distances[pos] = d2;
    values[pos] = value;
}

double idwValue(const double *distances, const double *values, int k)
{
    for (int i = 0; i < k; ++i) {
        if (distances[i] < 1e-12)
            return values[i];
    }
    double sumW = 0.0;
    double sumWV = 0.0;
    for (int i = 0; i < k; ++i) {
        if (distances[i] == std::numeric_limits<double>::infinity())
            continue;
        const double w = 1.0 / distances[i];
        sumW += w;
        sumWV += w * values[i];
    }
    return sumW > 0.0 ? sumWV / sumW : 0.0;
}

} // namespace

ComponentStats computeStats(const QVector<NodeResult> &nodes, StressComponent component)
{
    ComponentStats s;
    if (nodes.isEmpty())
        return s;
    s.valid = true;
    s.minValue = s.maxValue = componentValue(nodes.first(), component);
    s.minNodeId = s.maxNodeId = nodes.first().nodeId;
    for (const NodeResult &n : nodes) {
        const double v = componentValue(n, component);
        if (v < s.minValue) {
            s.minValue = v;
            s.minNodeId = n.nodeId;
        }
        if (v > s.maxValue) {
            s.maxValue = v;
            s.maxNodeId = n.nodeId;
        }
    }
    return s;
}

ContourMap buildUnwrappedMap(const QVector<NodeResult> &nodes, StressComponent component,
                             bool innerSurface, int nTheta, int nZ)
{
    ContourMap map;
    if (nodes.isEmpty() || nTheta < 2 || nZ < 2)
        return map;

    double rMin = std::numeric_limits<double>::infinity();
    double rMax = -std::numeric_limits<double>::infinity();
    double zMin = std::numeric_limits<double>::infinity();
    double zMax = -std::numeric_limits<double>::infinity();
    for (const NodeResult &n : nodes) {
        const double r = n.radius();
        rMin = std::min(rMin, r);
        rMax = std::max(rMax, r);
        zMin = std::min(zMin, n.z);
        zMax = std::max(zMax, n.z);
    }

    const double target = innerSurface ? rMin : rMax;
    double tolerance = 0.0;
    if (rMax - rMin <= 1e-9 * std::max(1.0, rMax))
        tolerance = std::numeric_limits<double>::infinity(); // 单层壳：全部节点参与
    else
        tolerance = (rMax - rMin) * 0.25;

    QVector<const NodeResult *> layer;
    layer.reserve(nodes.size());
    for (const NodeResult &n : nodes) {
        if (std::fabs(n.radius() - target) <= tolerance)
            layer.append(&n);
    }
    if (layer.isEmpty()) {
        for (const NodeResult &n : nodes)
            layer.append(&n);
    }

    const int width = nZ;
    const int height = nTheta;
    map.width = width;
    map.height = height;
    map.xMin = zMin;
    map.xMax = zMax;
    map.yMin = 0.0;
    map.yMax = 360.0;
    map.values.resize(width * height);

    constexpr int kNeighbors = 8;
    double gridMin = std::numeric_limits<double>::infinity();
    double gridMax = -std::numeric_limits<double>::infinity();

    for (int row = 0; row < height; ++row) {
        const double thetaDeg = (row + 0.5) / height * 360.0;
        for (int col = 0; col < width; ++col) {
            const double z = (zMax > zMin) ? zMin + (col + 0.5) / width * (zMax - zMin) : zMin;
            double distances[kNeighbors];
            double values[kNeighbors];
            for (int k = 0; k < kNeighbors; ++k) {
                distances[k] = std::numeric_limits<double>::infinity();
                values[k] = 0.0;
            }
            for (const NodeResult *np : layer) {
                double nodeTheta = std::atan2(np->y, np->x) * 180.0 / kPi;
                if (nodeTheta < 0.0)
                    nodeTheta += 360.0;
                double dTheta = thetaDeg - nodeTheta;
                while (dTheta > 180.0)
                    dTheta -= 360.0;
                while (dTheta < -180.0)
                    dTheta += 360.0;
                const double arc = np->radius() * dTheta * kPi / 180.0;
                const double dz = z - np->z;
                const double d2 = arc * arc + dz * dz;
                insertNeighbor(d2, componentValue(*np, component), distances, values, kNeighbors);
            }
            const double v = idwValue(distances, values, kNeighbors);
            map.values[row * width + col] = v;
            gridMin = std::min(gridMin, v);
            gridMax = std::max(gridMax, v);
        }
    }

    map.minValue = gridMin;
    map.maxValue = gridMax;
    return map;
}

ContourMap buildSectionMap(const QVector<NodeResult> &nodes, StressComponent component,
                           int nR, int nZ)
{
    ContourMap map;
    if (nodes.isEmpty() || nR < 2 || nZ < 2)
        return map;

    double rMin = std::numeric_limits<double>::infinity();
    double rMax = -std::numeric_limits<double>::infinity();
    double zMin = std::numeric_limits<double>::infinity();
    double zMax = -std::numeric_limits<double>::infinity();
    for (const NodeResult &n : nodes) {
        const double r = n.radius();
        rMin = std::min(rMin, r);
        rMax = std::max(rMax, r);
        zMin = std::min(zMin, n.z);
        zMax = std::max(zMax, n.z);
    }

    const int width = nZ;
    const int height = nR;
    map.width = width;
    map.height = height;
    map.xMin = zMin;
    map.xMax = zMax;
    map.yMin = rMin;
    map.yMax = rMax;
    map.values.resize(width * height);

    constexpr int kNeighbors = 8;
    double gridMin = std::numeric_limits<double>::infinity();
    double gridMax = -std::numeric_limits<double>::infinity();

    for (int row = 0; row < height; ++row) {
        const double r = (rMax > rMin) ? rMin + (row + 0.5) / height * (rMax - rMin) : rMin;
        for (int col = 0; col < width; ++col) {
            const double z = (zMax > zMin) ? zMin + (col + 0.5) / width * (zMax - zMin) : zMin;
            double distances[kNeighbors];
            double values[kNeighbors];
            for (int k = 0; k < kNeighbors; ++k) {
                distances[k] = std::numeric_limits<double>::infinity();
                values[k] = 0.0;
            }
            for (const NodeResult &n : nodes) {
                const double dr = r - n.radius();
                const double dz = z - n.z;
                insertNeighbor(dr * dr + dz * dz, componentValue(n, component), distances, values,
                               kNeighbors);
            }
            const double v = idwValue(distances, values, kNeighbors);
            map.values[row * width + col] = v;
            gridMin = std::min(gridMin, v);
            gridMax = std::max(gridMax, v);
        }
    }

    map.minValue = gridMin;
    map.maxValue = gridMax;
    return map;
}

ContourMap buildPlanarProjectionMap(const QVector<NodeResult> &nodes, StressComponent component,
                                    int nX, int nZ)
{
    ContourMap map;
    if (nodes.isEmpty() || nX < 2 || nZ < 2)
        return map;

    double xMin = std::numeric_limits<double>::infinity();
    double xMax = -std::numeric_limits<double>::infinity();
    double zMin = std::numeric_limits<double>::infinity();
    double zMax = -std::numeric_limits<double>::infinity();
    for (const NodeResult &n : nodes) {
        xMin = std::min(xMin, n.x);
        xMax = std::max(xMax, n.x);
        zMin = std::min(zMin, n.z);
        zMax = std::max(zMax, n.z);
    }

    const int width = nX;
    const int height = nZ;
    map.width = width;
    map.height = height;
    map.xMin = xMin;
    map.xMax = xMax;
    map.yMin = zMin;
    map.yMax = zMax;
    map.values.resize(width * height);

    const double dx = (xMax - xMin) / std::max(1, width - 1);
    const double dz = (zMax - zMin) / std::max(1, height - 1);
    const double cell = std::max(dx, dz);
    const bool useCutoff = cell > 0.0;
    const double cutoff2 = (2.5 * cell) * (2.5 * cell);
    constexpr int kNeighbors = 8;
    double gridMin = std::numeric_limits<double>::infinity();
    double gridMax = -std::numeric_limits<double>::infinity();

    for (int row = 0; row < height; ++row) {
        const double z = zMax > zMin ? zMin + row * dz : zMin;
        for (int col = 0; col < width; ++col) {
            const double x = xMax > xMin ? xMin + col * dx : xMin;
            double distances[kNeighbors];
            double values[kNeighbors];
            for (int k = 0; k < kNeighbors; ++k) {
                distances[k] = std::numeric_limits<double>::infinity();
                values[k] = 0.0;
            }
            double nearest = std::numeric_limits<double>::infinity();
            for (const NodeResult &n : nodes) {
                const double ddx = x - n.x;
                const double ddz = z - n.z;
                const double d2 = ddx * ddx + ddz * ddz;
                if (d2 < nearest)
                    nearest = d2;
                insertNeighbor(d2, componentValue(n, component), distances, values, kNeighbors);
            }
            if (useCutoff && nearest > cutoff2) {
                map.values[row * width + col] = std::numeric_limits<double>::quiet_NaN();
                continue;
            }
            const double v = idwValue(distances, values, kNeighbors);
            map.values[row * width + col] = v;
            gridMin = std::min(gridMin, v);
            gridMax = std::max(gridMax, v);
        }
    }
    map.minValue = std::isfinite(gridMin) ? gridMin : 0.0;
    map.maxValue = std::isfinite(gridMax) ? gridMax : 0.0;
    return map;
}

LinearizationResult linearize(const QVector<double> &s_mm, const QVector<double> &sigma_MPa)
{
    LinearizationResult lr;
    if (s_mm.size() != sigma_MPa.size() || s_mm.size() < 2) {
        lr.error = QStringLiteral("壁厚路径点数不足（至少需要 2 个点）");
        return lr;
    }

    QVector<int> order(s_mm.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(),
              [&s_mm](int a, int b) { return s_mm.at(a) < s_mm.at(b); });

    const double s0 = s_mm.at(order.first());
    const double thickness = s_mm.at(order.last()) - s0;
    if (!(thickness > 0.0)) {
        lr.error = QStringLiteral("壁厚路径长度必须大于 0");
        return lr;
    }

    double integralSigma = 0.0;   // ∫σ dx
    double integralMoment = 0.0;  // ∫σ (x − t/2) dx
    double peak = std::fabs(sigma_MPa.at(order.first()));
    for (int k = 1; k < order.size(); ++k) {
        const double x0 = s_mm.at(order.at(k - 1)) - s0;
        const double x1 = s_mm.at(order.at(k)) - s0;
        const double f0 = sigma_MPa.at(order.at(k - 1));
        const double f1 = sigma_MPa.at(order.at(k));
        const double dx = x1 - x0;
        integralSigma += 0.5 * (f0 + f1) * dx;

        // σ 在段内线性，g(x)=x−t/2 线性 → 用 Simpson 精确积分二次多项式
        const double xm = 0.5 * (x0 + x1);
        const double fm = 0.5 * (f0 + f1);
        integralMoment += (dx / 6.0)
                          * (f0 * (x0 - thickness / 2.0) + 4.0 * fm * (xm - thickness / 2.0)
                             + f1 * (x1 - thickness / 2.0));
        peak = std::max(peak, std::fabs(f1));
    }

    lr.thickness = thickness;
    lr.sigmaM = integralSigma / thickness;
    lr.sigmaB = 6.0 * integralMoment / (thickness * thickness);
    lr.innerValue = lr.sigmaM - lr.sigmaB;
    lr.outerValue = lr.sigmaM + lr.sigmaB;
    lr.peakValue = peak;
    lr.valid = true;
    return lr;
}

QVector<double> sectionZValues(const QVector<NodeResult> &nodes)
{
    QMap<qint64, double> unique;
    for (const NodeResult &n : nodes)
        unique.insert(keyOf(n.z), n.z);
    QVector<double> values;
    values.reserve(unique.size());
    for (auto it = unique.constBegin(); it != unique.constEnd(); ++it)
        values.append(it.value());
    return values;
}

QVector<QPointF> thicknessStressCurve(const QVector<NodeResult> &nodes, StressComponent component,
                                      double zTarget_mm)
{
    QVector<QPointF> curve;
    const QVector<double> zValues = sectionZValues(nodes);
    if (zValues.isEmpty())
        return curve;

    double zActual = zValues.first();
    for (double z : zValues) {
        if (std::fabs(z - zTarget_mm) < std::fabs(zActual - zTarget_mm))
            zActual = z;
    }
    const double zTol = std::max(1e-3, 1e-4 * std::max(1.0, std::fabs(zActual)));

    struct Sample {
        double r;
        double sigma;
    };
    QVector<Sample> samples;
    double rMin = std::numeric_limits<double>::infinity();
    double rMax = -std::numeric_limits<double>::infinity();
    for (const NodeResult &n : nodes) {
        if (std::fabs(n.z - zActual) > zTol)
            continue;
        const double r = n.radius();
        samples.append(Sample{r, componentValue(n, component)});
        rMin = std::min(rMin, r);
        rMax = std::max(rMax, r);
    }
    if (samples.size() < 2 || !(rMax > rMin))
        return curve;

    std::sort(samples.begin(), samples.end(),
              [](const Sample &a, const Sample &b) { return a.r < b.r; });

    // FRD 坐标只有 6 位有效数字，半径层会有微小抖动；按容差聚类（而不是固定舍入）
    const double clusterTol = std::max(0.05, 0.02 * (rMax - rMin));
    double clusterStart = samples.first().r;
    double sumR = 0.0;
    double sumSigma = 0.0;
    int count = 0;
    auto flush = [&]() {
        if (count > 0) {
            const double meanR = sumR / count - rMin;
            const double meanSigma = sumSigma / count;
            curve.append(QPointF(meanR, meanSigma));
        }
        sumR = 0.0;
        sumSigma = 0.0;
        count = 0;
    };
    for (const Sample &s : samples) {
        if (count > 0 && s.r - clusterStart > clusterTol) {
            flush();
            clusterStart = s.r;
        }
        sumR += s.r;
        sumSigma += s.sigma;
        ++count;
    }
    flush();

    if (curve.size() < 2) {
        curve.clear();
        return curve;
    }
    // 以该截面内壁聚类均值作为 s=0（消除 FRD 6 位有效数字造成的 0.0003 mm 级起点偏移）
    const double s0 = curve.first().x();
    for (QPointF &p : curve)
        p.setX(p.x() - s0);
    return curve;
}

LinearizationResult linearizeSection(const QVector<NodeResult> &nodes, StressComponent component,
                                     double zTarget_mm)
{
    const QVector<QPointF> curve = thicknessStressCurve(nodes, component, zTarget_mm);
    LinearizationResult lr;
    if (curve.size() < 2) {
        lr.error = QStringLiteral("该截面缺少可用的壁厚节点（不足 2 个半径层）");
        return lr;
    }
    QVector<double> s;
    QVector<double> sigma;
    s.reserve(curve.size());
    sigma.reserve(curve.size());
    for (const QPointF &p : curve) {
        s.append(p.x());
        sigma.append(p.y());
    }
    return linearize(s, sigma);
}

WorstSectionLinearization linearizeWorstSections(const QVector<NodeResult> &nodes, StressComponent component,
                                                 int maxSections)
{
    WorstSectionLinearization out;
    const QVector<double> zValues = sectionZValues(nodes);
    if (zValues.isEmpty() || maxSections < 1)
        return out;
    const int count = std::min(zValues.size(), maxSections);
    for (int k = 0; k < count; ++k) {
        const int idx = (count == 1) ? 0
                                     : int(std::lround(double(k) * (zValues.size() - 1) / double(count - 1)));
        const double z = zValues.at(idx);
        const LinearizationResult lr = linearizeSection(nodes, component, z);
        if (!lr.valid || !std::isfinite(lr.sigmaM) || !std::isfinite(lr.sigmaB))
            continue;
        const double membraneBending = lr.sigmaM + std::fabs(lr.sigmaB);
        ++out.sections;
        if (out.sections == 1 || lr.sigmaM > out.maxSigmaM) {
            out.maxSigmaM = lr.sigmaM;
            out.atZSigmaM = z;
        }
        if (out.sections == 1 || membraneBending > out.maxSigmaMB) {
            out.maxSigmaMB = membraneBending;
            out.atZSigmaMB = z;
        }
    }
    out.valid = out.sections > 0;
    return out;
}

PathLinearizationResult linearizeAlongPath(const QVector<NodeResult> &nodes, StressComponent component,
                                           double x0, double y0, double z0,
                                           double x1, double y1, double z1, int samples)
{
    PathLinearizationResult out;
    out.startX = x0; out.startY = y0; out.startZ = z0;
    out.endX = x1; out.endY = y1; out.endZ = z1;
    if (nodes.isEmpty()) {
        out.error = QStringLiteral("没有可用的结果节点");
        return out;
    }
    if (!std::isfinite(x0) || !std::isfinite(y0) || !std::isfinite(z0)
        || !std::isfinite(x1) || !std::isfinite(y1) || !std::isfinite(z1)) {
        out.error = QStringLiteral("路径起止点坐标无效");
        return out;
    }
    const double dx = x1 - x0;
    const double dy = y1 - y0;
    const double dz = z1 - z0;
    const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!(length > 1e-9)) {
        out.error = QStringLiteral("路径长度必须大于 0（起点与终点不能重合）");
        return out;
    }
    samples = std::max(2, std::min(501, samples));
    constexpr int kNeighbors = 6;

    QVector<double> s;
    QVector<double> sigma;
    QVector<QPointF> curve;
    s.reserve(samples);
    sigma.reserve(samples);
    curve.reserve(samples);
    for (int i = 0; i < samples; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(samples - 1);
        const double px = x0 + dx * t;
        const double py = y0 + dy * t;
        const double pz = z0 + dz * t;
        double distances[kNeighbors];
        double values[kNeighbors];
        for (int k = 0; k < kNeighbors; ++k) {
            distances[k] = std::numeric_limits<double>::infinity();
            values[k] = 0.0;
        }
        for (const NodeResult &n : nodes) {
            const double v = componentValue(n, component);
            if (!std::isfinite(v))
                continue;
            const double ex = px - n.x;
            const double ey = py - n.y;
            const double ez = pz - n.z;
            insertNeighbor(ex * ex + ey * ey + ez * ez, v, distances, values, kNeighbors);
        }
        if (!std::isfinite(distances[0])) {
            out.error = QStringLiteral("路径附近没有有效的节点结果");
            return out;
        }
        const double sv = idwValue(distances, values, kNeighbors);
        const double dist = length * t;
        s.append(dist);
        sigma.append(sv);
        curve.append(QPointF(dist, sv));
    }

    const LinearizationResult lr = linearize(s, sigma);
    if (!lr.valid) {
        out.error = lr.error;
        return out;
    }
    out.length = length;
    out.sigmaMembrane = lr.sigmaM;
    out.sigmaBending = lr.sigmaB;
    out.sigmaPeak = lr.peakValue;
    out.sigmaStartFit = lr.innerValue;
    out.sigmaEndFit = lr.outerValue;
    out.curve = curve;
    out.sampleCount = samples;
    out.valid = true;
    return out;
}

QVector<QPointF> deflectionAlongAxis(const QVector<NodeResult> &nodes)
{
    QMap<qint64, double> maxByZ;
    for (const NodeResult &n : nodes) {
        const qint64 key = keyOf(n.z);
        const double u = n.displacement();
        if (!maxByZ.contains(key) || u > maxByZ.value(key))
            maxByZ.insert(key, u);
    }
    QVector<QPointF> curve;
    curve.reserve(maxByZ.size());
    for (auto it = maxByZ.constBegin(); it != maxByZ.constEnd(); ++it)
        curve.append(QPointF(it.key() / 1000.0, it.value()));
    return curve;
}

PostStatus readPressureCsv(const QString &path, QVector<PressureRow> &rows)
{
    rows.clear();
    if (path.isEmpty())
        return PostStatus::fail(PostError::ResultCorrupt, makeBadFileDetail(QStringLiteral("路径为空")));
    const QFileInfo info(path);
    if (!info.exists())
        return PostStatus::fail(PostError::ResultCorrupt,
                                makeBadFileDetail(QStringLiteral("文件不存在：%1").arg(info.fileName())));

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return PostStatus::fail(PostError::ResultCorrupt,
                                makeBadFileDetail(QStringLiteral("无法打开：%1").arg(info.fileName())));
    QByteArray raw = f.readAll();
    f.close();
    if (raw.startsWith("\xEF\xBB\xBF"))
        raw.remove(0, 3);
    if (raw.isEmpty())
        return PostStatus::fail(PostError::ResultCorrupt, makeBadFileDetail(QStringLiteral("文件为空")));

    const QStringList lines = QString::fromUtf8(raw).split(QLatin1Char('\n'));
    int li = 0;
    while (li < lines.size() && lines.at(li).trimmed().isEmpty())
        ++li;
    if (li >= lines.size())
        return PostStatus::fail(PostError::ResultCorrupt, makeBadFileDetail(QStringLiteral("缺少表头")));

    const QStringList header = lines.at(li).trimmed().split(QLatin1Char(','));
    QHash<QString, int> col;
    for (int i = 0; i < header.size(); ++i)
        col.insert(header.at(i).trimmed(), i);

    const QStringList required{QStringLiteral("seg"), QStringLiteral("x_m"), QStringLiteral("dp_MPa"),
                               QStringLiteral("p_abs_MPa")};
    for (const QString &name : required) {
        if (!col.contains(name))
            return PostStatus::fail(
                PostError::ResultCorrupt,
                makeBadFileDetail(QStringLiteral("CSV 缺少列 %1：%2").arg(name, info.fileName())));
    }

    auto has = [&col](const QString &name) { return col.contains(name); };

    for (++li; li < lines.size(); ++li) {
        const QString ln = lines.at(li).trimmed();
        if (ln.isEmpty())
            continue;
        const QStringList fields = ln.split(QLatin1Char(','));
        if (fields.size() < header.size())
            return PostStatus::fail(
                PostError::ResultCorrupt,
                makeBadFileDetail(QStringLiteral("CSV 第 %1 行列数不足").arg(li + 1)));

        auto number = [&](const QString &name, bool *ok) -> double {
            if (!has(name))
                return 0.0;
            bool good = false;
            const double v = fields.at(col.value(name)).trimmed().toDouble(&good);
            if (!good || !std::isfinite(v)) {
                *ok = false;
                return 0.0;
            }
            return v;
        };

        bool ok = true;
        PressureRow row;
        bool okSeg = false;
        row.seg = fields.at(col.value(QStringLiteral("seg"))).trimmed().toInt(&okSeg);
        if (!okSeg) {
            ok = false;
        }
        row.x_m = number(QStringLiteral("x_m"), &ok);
        row.dp_MPa = number(QStringLiteral("dp_MPa"), &ok);
        row.p_abs_MPa = number(QStringLiteral("p_abs_MPa"), &ok);
        if (has(QStringLiteral("z_m")))
            row.z_m = number(QStringLiteral("z_m"), &ok);
        if (has(QStringLiteral("v_mps")))
            row.v_mps = number(QStringLiteral("v_mps"), &ok);
        if (has(QStringLiteral("Re")))
            row.Re = number(QStringLiteral("Re"), &ok);
        if (has(QStringLiteral("lambda")))
            row.lambda = number(QStringLiteral("lambda"), &ok);
        if (has(QStringLiteral("dpf_Pa")))
            row.dpf_Pa = number(QStringLiteral("dpf_Pa"), &ok);
        if (has(QStringLiteral("dpm_Pa")))
            row.dpm_Pa = number(QStringLiteral("dpm_Pa"), &ok);
        if (has(QStringLiteral("p_g_MPa")))
            row.p_g_MPa = number(QStringLiteral("p_g_MPa"), &ok);
        if (!ok)
            return PostStatus::fail(
                PostError::ResultCorrupt,
                makeBadFileDetail(QStringLiteral("CSV 第 %1 行含无效数值").arg(li + 1)));
        rows.append(row);
    }

    if (rows.isEmpty())
        return PostStatus::fail(PostError::ResultCorrupt,
                                makeBadFileDetail(QStringLiteral("CSV 没有数据行")));
    return PostStatus::success();
}

PressureCurve pressureCurves(const QVector<PressureRow> &rows)
{
    PressureCurve curve;
    if (rows.isEmpty())
        return curve;
    double minDp = rows.first().dp_MPa;
    double maxDp = rows.first().dp_MPa;
    for (const PressureRow &row : rows) {
        curve.dpPoints.append(QPointF(row.x_m, row.dp_MPa));
        curve.pAbsPoints.append(QPointF(row.x_m, row.p_abs_MPa));
        minDp = std::min(minDp, row.dp_MPa);
        maxDp = std::max(maxDp, row.dp_MPa);
    }
    curve.minDp = minDp;
    curve.maxDp = maxDp;
    return curve;
}

QColor contourColor(double t, ColorPalette palette)
{
    t = std::max(0.0, std::min(1.0, t));

    auto lerp = [](const QColor &a, const QColor &b, double f) -> QColor {
        auto mix = [f](int x, int y) { return static_cast<int>(x + (y - x) * f + 0.5); };
        return QColor(mix(a.red(), b.red()), mix(a.green(), b.green()), mix(a.blue(), b.blue()));
    };

    if (palette == ColorPalette::Gray) {
        const int v = static_cast<int>(t * 255.0 + 0.5);
        return QColor(v, v, v);
    }
    if (palette == ColorPalette::BlueWhiteRed) {
        if (t < 0.5)
            return lerp(QColor(0, 60, 200), QColor(255, 255, 255), t * 2.0);
        return lerp(QColor(255, 255, 255), QColor(200, 0, 0), (t - 0.5) * 2.0);
    }

    const QColor stops[5] = {QColor(0, 0, 255), QColor(0, 255, 255), QColor(0, 255, 0),
                             QColor(255, 255, 0), QColor(255, 0, 0)};
    const double scaled = t * 4.0;
    int index = static_cast<int>(scaled);
    if (index > 3)
        index = 3;
    return lerp(stops[index], stops[index + 1], scaled - index);
}

PostStatus writeResultCsv(const QString &path, const QVector<NodeResult> &nodes)
{
    if (path.isEmpty())
        return PostStatus::fail(PostError::ResultCorrupt, QStringLiteral("导出路径为空"));
    QByteArray data;
    data.append("\xEF\xBB\xBF");
    data.append("node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_z_MPa,sigma_eq_MPa\n");
    for (const NodeResult &n : nodes) {
        data.append(QByteArray::number(n.nodeId)).append(',');
        data.append(formatNumber(n.x, 6)).append(',');
        data.append(formatNumber(n.y, 6)).append(',');
        data.append(formatNumber(n.z, 6)).append(',');
        data.append(formatNumber(n.ux, 6)).append(',');
        data.append(formatNumber(n.uy, 6)).append(',');
        data.append(formatNumber(n.uz, 6)).append(',');
        data.append(formatNumber(n.sigmaTheta, 6)).append(',');
        data.append(formatNumber(n.sigmaZ, 6)).append(',');
        data.append(formatNumber(n.sigmaEq, 6)).append('\n');
    }
    if (!writeBytes(path, data))
        return PostStatus::fail(PostError::ResultCorrupt,
                                QStringLiteral("导出失败，无法写入：%1").arg(QFileInfo(path).fileName()));
    return PostStatus::success();
}

PostStatus writeCurveCsv(const QString &path, const QString &xHeader, const QString &yHeader,
                         const QVector<QPointF> &points, int significantDigits)
{
    if (path.isEmpty())
        return PostStatus::fail(PostError::ResultCorrupt, QStringLiteral("导出路径为空"));
    QByteArray data;
    data.append("\xEF\xBB\xBF");
    data.append(xHeader.toUtf8()).append(',').append(yHeader.toUtf8()).append('\n');
    for (const QPointF &p : points) {
        data.append(formatNumber(p.x(), significantDigits)).append(',');
        data.append(formatNumber(p.y(), significantDigits)).append('\n');
    }
    if (!writeBytes(path, data))
        return PostStatus::fail(PostError::ResultCorrupt,
                                QStringLiteral("导出失败，无法写入：%1").arg(QFileInfo(path).fileName()));
    return PostStatus::success();
}

PostStatus writeLinearizationCsv(const QString &path, const QVector<QPointF> &stressCurve,
                                 const LinearizationResult &linearization)
{
    if (path.isEmpty())
        return PostStatus::fail(PostError::ResultCorrupt, QStringLiteral("导出路径为空"));
    if (!linearization.valid)
        return PostStatus::fail(PostError::ResultCorrupt, QStringLiteral("线性化结果无效，不能导出"));

    QByteArray data;
    data.append("\xEF\xBB\xBF");
    data.append("s_mm,sigma_MPa,sigma_m_MPa,sigma_b_MPa\n");
    for (const QPointF &p : stressCurve) {
        data.append(formatNumber(p.x(), 8)).append(',');
        data.append(formatNumber(p.y(), 8)).append(',');
        data.append(formatNumber(linearization.sigmaM, 8)).append(',');
        data.append(formatNumber(linearization.sigmaB, 8)).append('\n');
    }
    if (!writeBytes(path, data))
        return PostStatus::fail(PostError::ResultCorrupt,
                                QStringLiteral("导出失败，无法写入：%1").arg(QFileInfo(path).fileName()));
    return PostStatus::success();
}

PostStatus writePathLinearizationCsv(const QString &path, const PathLinearizationResult &result)
{
    if (path.isEmpty())
        return PostStatus::fail(PostError::ResultCorrupt, QStringLiteral("导出路径为空"));
    if (!result.valid || result.curve.size() < 2)
        return PostStatus::fail(PostError::ResultCorrupt, QStringLiteral("任意路径线性化结果无效，不能导出"));

    QByteArray data;
    data.append("\xEF\xBB\xBF");
    data.append("s_mm,sigma_MPa,sigma_m_MPa,sigma_b_MPa\n");
    for (const QPointF &p : result.curve) {
        data.append(formatNumber(p.x(), 8)).append(',');
        data.append(formatNumber(p.y(), 8)).append(',');
        data.append(formatNumber(result.sigmaMembrane, 8)).append(',');
        data.append(formatNumber(result.sigmaBending, 8)).append('\n');
    }
    if (!writeBytes(path, data))
        return PostStatus::fail(PostError::ResultCorrupt,
                                QStringLiteral("导出失败，无法写入：%1").arg(QFileInfo(path).fileName()));
    return PostStatus::success();
}

QString contourCsvValueColumn(StressComponent component)
{
    switch (component) {
    case StressComponent::SigmaEq:
        return QStringLiteral("sigma_eq_MPa");
    case StressComponent::SigmaTheta:
        return QStringLiteral("sigma_theta_MPa");
    case StressComponent::SigmaZ:
        return QStringLiteral("sigma_z_MPa");
    case StressComponent::Displacement:
        return QStringLiteral("displacement_mm");
    case StressComponent::Sigma1:
        return QStringLiteral("sigma_1_MPa");
    case StressComponent::Sigma2:
        return QStringLiteral("sigma_2_MPa");
    case StressComponent::Sigma3:
        return QStringLiteral("sigma_3_MPa");
    case StressComponent::Ux:
        return QStringLiteral("ux_mm");
    case StressComponent::Uy:
        return QStringLiteral("uy_mm");
    case StressComponent::Uz:
        return QStringLiteral("uz_mm");
    case StressComponent::RFx:
        return QStringLiteral("RF_x_N");
    case StressComponent::RFy:
        return QStringLiteral("RF_y_N");
    case StressComponent::RFz:
        return QStringLiteral("RF_z_N");
    }
    return QStringLiteral("value");
}

PostStatus writeContourCsv(const QString &path, const QVector<NodeResult> &nodes,
                           StressComponent component)
{
    if (path.isEmpty())
        return PostStatus::fail(PostError::ResultCorrupt, QStringLiteral("导出路径为空"));
    if (nodes.isEmpty())
        return PostStatus::fail(PostError::ResultCorrupt, QStringLiteral("没有可导出的云图节点数据"));

    const QString valueColumn = contourCsvValueColumn(component);
    QByteArray data;
    data.append("\xEF\xBB\xBF");
    data.append("node_id,x_mm,y_mm,z_mm,");
    data.append(valueColumn.toUtf8());
    data.append('\n');
    for (const NodeResult &n : nodes) {
        const double v = componentValue(n, component);
        if (!std::isfinite(v))
            continue;
        data.append(QByteArray::number(n.nodeId)).append(',');
        data.append(formatNumber(n.x, 8)).append(',');
        data.append(formatNumber(n.y, 8)).append(',');
        data.append(formatNumber(n.z, 8)).append(',');
        data.append(formatNumber(v, 8)).append('\n');
    }
    if (!writeBytes(path, data))
        return PostStatus::fail(PostError::ResultCorrupt,
                                QStringLiteral("导出失败，无法写入：%1").arg(QFileInfo(path).fileName()));
    return PostStatus::success();
}

} // namespace PV