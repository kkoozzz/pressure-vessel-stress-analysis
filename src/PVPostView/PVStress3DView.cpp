#include "PVStress3DView.h"

#include <QFont>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPolygonF>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <vector>

namespace PV {

namespace {

constexpr double kPi = 3.14159265358979323846;

using V3 = std::array<double, 3>;

inline V3 sub(const V3 &a, const V3 &b)
{
    return V3{a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

inline V3 cross(const V3 &a, const V3 &b)
{
    return V3{a[1] * b[2] - a[2] * b[1],
              a[2] * b[0] - a[0] * b[2],
              a[0] * b[1] - a[1] * b[0]};
}

inline double dot(const V3 &a, const V3 &b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

inline V3 normalize(const V3 &a)
{
    const double len = std::sqrt(dot(a, a));
    if (len < 1e-15)
        return V3{0.0, 0.0, 0.0};
    return V3{a[0] / len, a[1] / len, a[2] / len};
}

inline double clamp01(double v)
{
    return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
}

} // namespace

PVStress3DView::PVStress3DView(QWidget *parent) : QWidget(parent)
{
    setMinimumSize(420, 300);
    setMouseTracking(false);
    setToolTip(QStringLiteral("左键拖动旋转 · 滚轮缩放 · 双击复位视图"));
}

void PVStress3DView::clear()
{
    m_result = PostResultSet();
    m_grid.clear();
    m_faces.clear();
    m_hasGrid = false;
    m_nz = m_nr = m_nt = 0;
    m_radialK = 1.0;
    update();
}

void PVStress3DView::setResult(const PostResultSet &result)
{
    m_result = result;
    m_grid.clear();
    m_faces.clear();
    m_hasGrid = false;
    m_radialK = 1.0;
    if (m_result.valid()) {
        m_hasGrid = buildGrid();
        if (m_hasGrid)
            buildFaces();
    }
    update();
}

void PVStress3DView::setComponent(StressComponent component)
{
    if (m_component == component)
        return;
    m_component = component;
    if (m_hasGrid)
        buildFaces();
    update();
}

void PVStress3DView::setSurfaceMode(int mode)
{
    m_surfaceMode = std::max(0, std::min(2, mode)); // 0 外表面 1 内表面 2 半剖（显示壁厚）
    if (m_hasGrid)
        buildFaces();
    update();
}

void PVStress3DView::setPalette(int palette)
{
    m_palette = std::max(0, std::min(2, palette));
    update();
}

void PVStress3DView::setScaleRange(double minValue, double maxValue)
{
    m_minValue = minValue;
    m_maxValue = maxValue;
    if (!(m_maxValue > m_minValue))
        m_maxValue = m_minValue + 1.0;
    update();
}

void PVStress3DView::setExaggerateRadial(bool on)
{
    if (m_exaggerate == on)
        return;
    m_exaggerate = on;
    update();
}

void PVStress3DView::resetView()
{
    m_roll = -0.52;
    m_pitch = 0.40;
    m_zoom = 1.0;
    update();
}

// 将节点结果整理成结构化网格：按 z 切片 → 半径层 → 周向角排序。
// 3 号生成的直管 C3D8 结果满足该结构（z 切片数 × 3 层径向 × 96 周向）。
bool PVStress3DView::buildGrid()
{
    const int nNodes = int(m_result.nodes.size());
    if (nNodes < 16)
        return false;

    double minZ = m_result.nodes[0].z, maxZ = m_result.nodes[0].z;
    double maxAbsX = 0.0, maxAbsY = 0.0;
    for (const NodeResult &nd : m_result.nodes) {
        minZ = std::min(minZ, nd.z);
        maxZ = std::max(maxZ, nd.z);
        maxAbsX = std::max(maxAbsX, std::abs(nd.x));
        maxAbsY = std::max(maxAbsY, std::abs(nd.y));
    }
    if (!(maxZ > minZ))
        return false;

    std::map<long long, std::vector<int>> byZ;
    for (int i = 0; i < nNodes; ++i) {
        const long long key = static_cast<long long>(std::llround(m_result.nodes[i].z * 100.0)); // 0.01 mm
        byZ[key].push_back(i);
    }
    const int nz = int(byZ.size());
    if (nz < 2 || nNodes % nz != 0)
        return false;
    const int perSlice = nNodes / nz;
    if (perSlice < 16)
        return false;

    int nr = -1, nt = -1;
    std::vector<int> grid;
    grid.reserve(size_t(nNodes));
    for (const auto &kv : byZ) {
        const std::vector<int> &ids = kv.second;
        if (int(ids.size()) != perSlice)
            return false;

        std::map<long long, std::vector<int>> byR;
        for (int idx : ids) {
            const NodeResult &nd = m_result.nodes[idx];
            const double r = std::hypot(nd.x, nd.y);
            const long long rkey = static_cast<long long>(std::llround(r * 100.0));
            byR[rkey].push_back(idx);
        }
        if (int(byR.size()) < 2)
            return false;

        if (nr < 0) {
            nr = int(byR.size());
            if (perSlice % nr != 0)
                return false;
            nt = perSlice / nr;
            if (nt < 8)
                return false;
        } else if (int(byR.size()) != nr) {
            return false;
        }

        for (auto &ring : byR) {
            std::vector<int> &ringIds = ring.second;
            if (int(ringIds.size()) != nt)
                return false;
            std::sort(ringIds.begin(), ringIds.end(), [&](int a, int b) {
                const NodeResult &na = m_result.nodes[a];
                const NodeResult &nb = m_result.nodes[b];
                return std::atan2(na.y, na.x) < std::atan2(nb.y, nb.x);
            });
            grid.insert(grid.end(), ringIds.begin(), ringIds.end());
        }
    }

    m_nz = nz;
    m_nr = nr;
    m_nt = nt;
    m_grid.swap(grid);
    m_cz = 0.5 * (minZ + maxZ);
    m_halfX = std::max(maxAbsX, 1e-6);
    m_halfY = std::max(maxAbsY, 1e-6);
    m_halfZ = std::max(0.5 * (maxZ - minZ), 1e-6);

    const double radialSize = 2.0 * std::max(m_halfX, m_halfY);
    const double axialSize = 2.0 * m_halfZ;
    if (axialSize > 4.0 * radialSize && radialSize > 1e-9)
        m_radialK = std::min(40.0, std::max(1.0, axialSize / (3.6 * radialSize)));
    else
        m_radialK = 1.0;
    return true;
}

void PVStress3DView::buildFaces()
{
    m_faces.clear();
    if (!m_hasGrid || m_nz < 2 || m_nr < 2 || m_nt < 8)
        return;

    auto nodeVal = [&](int nodeIdx) {
        return componentValue(m_result.nodes[nodeIdx], m_component);
    };
    auto pos = [&](int nodeIdx) -> V3 {
        const NodeResult &nd = m_result.nodes[nodeIdx];
        return V3{nd.x, nd.y, nd.z};
    };

    const int zStep = std::max(1, (m_nz - 1) / 80);
    std::vector<int> zSlices;
    for (int iz = 0; iz < m_nz - 1; iz += zStep)
        zSlices.push_back(iz);
    if (zSlices.empty() || zSlices.back() != m_nz - 1)
        zSlices.push_back(m_nz - 1);

    auto gridNode = [&](int iz, int r, int it) {
        return m_grid[(size_t(iz) * size_t(m_nr) + size_t(r)) * size_t(m_nt) + size_t(it)];
    };
    auto addFace = [&](int a, int b, int c, int d, const V3 &wantNormal, bool neutral) {
        Face f;
        f.v[0] = a; f.v[1] = b; f.v[2] = c; f.v[3] = d;
        V3 p0 = pos(a), p1 = pos(b), p2 = pos(c);
        V3 nrm = cross(sub(p1, p0), sub(p2, p0));
        if (dot(nrm, wantNormal) < 0.0)
            std::swap(f.v[1], f.v[3]); // 翻转四边形绕向，使面法向指向期望方向
        f.neutral = neutral;
        f.value = neutral ? 0.0
                          : 0.25 * (nodeVal(f.v[0]) + nodeVal(f.v[1]) + nodeVal(f.v[2]) + nodeVal(f.v[3]));
        m_faces.push_back(f);
    };

    // sideSign=+1：外表面（法向朝管外）；-1：内表面（法向朝管轴）
    auto addSideFace = [&](int iz0, int iz1, int ir, double sideSign, int it0, int it1) {
        const int a = gridNode(iz0, ir, it0), b = gridNode(iz0, ir, it1);
        const int c = gridNode(iz1, ir, it1), d = gridNode(iz1, ir, it0);
        V3 p0 = pos(a), p1 = pos(b), p2 = pos(c), p3 = pos(d);
        V3 fc{(p0[0] + p1[0] + p2[0] + p3[0]) * 0.25,
              (p0[1] + p1[1] + p2[1] + p3[1]) * 0.25, 0.0};
        addFace(a, b, c, d, V3{fc[0] * sideSign, fc[1] * sideSign, 0.0}, false);
    };

    if (m_surfaceMode == 2) {
        // 半剖视图：去掉朝向观察者的一半管壁，露出内壁与管壁厚度方向的应力梯度
        const double frontX = 0.497, frontY = 0.868; // 默认视角下朝向观察者的径向（与 m_roll 对应）
        std::vector<char> keep(size_t(m_nt), 0);
        for (int it = 0; it < m_nt; ++it) {
            const int it2 = (it + 1) % m_nt;
            V3 pa = pos(gridNode(0, m_nr - 1, it)), pb = pos(gridNode(0, m_nr - 1, it2));
            const double mx = pa[0] + pb[0], my = pa[1] + pb[1];
            keep[size_t(it)] = (mx * frontX + my * frontY < -1e-6) ? 1 : 0;
        }
        for (size_t k = 0; k + 1 < zSlices.size(); ++k) {
            const int iz0 = zSlices[k];
            const int iz1 = zSlices[k + 1];
            for (int it = 0; it < m_nt; ++it) {
                if (!keep[size_t(it)])
                    continue;
                const int it2 = (it + 1) % m_nt;
                addSideFace(iz0, iz1, m_nr - 1, +1.0, it, it2); // 外表面
                addSideFace(iz0, iz1, 0, -1.0, it, it2);        // 内表面（朝腔内）
            }
            // 两个剖切面：沿壁厚连接内/外节点，显示径向应力梯度
            for (int it = 0; it < m_nt; ++it) {
                const int it2 = (it + 1) % m_nt;
                if (keep[size_t(it)] == keep[size_t(it2)])
                    continue;
                const int itB = !keep[size_t(it)] ? it : it2;
                for (int r = 0; r + 1 < m_nr; ++r) {
                    const int a = gridNode(iz0, r, itB), b = gridNode(iz0, r + 1, itB);
                    const int c = gridNode(iz1, r + 1, itB), d = gridNode(iz1, r, itB);
                    addFace(a, b, c, d, V3{frontX, frontY, 0.0}, false);
                }
            }
        }
        return;
    }

    // 整体外表面或内表面（内表面同样以朝外法向绘制，便于从外部观察内壁结果）
    const int ir = (m_surfaceMode == 1) ? 0 : (m_nr - 1);
    for (size_t k = 0; k + 1 < zSlices.size(); ++k) {
        const int iz0 = zSlices[k];
        const int iz1 = zSlices[k + 1];
        for (int it = 0; it < m_nt; ++it) {
            const int it2 = (it + 1) % m_nt;
            addSideFace(iz0, iz1, ir, +1.0, it, it2);
        }
    }

    // 两端环形端面（连接内/外壁节点），按中性灰色绘制，增强“管壁厚度”的空间感
    for (int end = 0; end < 2; ++end) {
        const int iz = (end == 0) ? 0 : (m_nz - 1);
        const double wantNz = (end == 0) ? -1.0 : 1.0;
        for (int r = 0; r + 1 < m_nr; ++r) {
            for (int it = 0; it < m_nt; ++it) {
                const int it2 = (it + 1) % m_nt;
                addFace(gridNode(iz, r, it), gridNode(iz, r + 1, it),
                        gridNode(iz, r + 1, it2), gridNode(iz, r, it2),
                        V3{0.0, 0.0, wantNz}, true);
            }
        }
    }
}

QColor PVStress3DView::paletteColor(int palette, double t)
{
    t = clamp01(t);
    if (palette == 1) { // 蓝-白-红
        const QColor a(30, 76, 190), b(245, 245, 245), c(205, 35, 35);
        if (t < 0.5) {
            const double u = t / 0.5;
            return QColor(int(a.red() + (b.red() - a.red()) * u),
                          int(a.green() + (b.green() - a.green()) * u),
                          int(a.blue() + (b.blue() - a.blue()) * u));
        }
        const double u = (t - 0.5) / 0.5;
        return QColor(int(b.red() + (c.red() - b.red()) * u),
                      int(b.green() + (c.green() - b.green()) * u),
                      int(b.blue() + (c.blue() - b.blue()) * u));
    }
    if (palette == 2) { // 灰度
        const int v = int(55 + 190 * t);
        return QColor(v, v, v);
    }
    // 彩虹（蓝 → 青 → 绿 → 黄 → 红），类似常用 CAE 云图色带
    struct Stop { double p; int r, g, b; };
    static const Stop stops[] = {
        {0.00, 20, 40, 190}, {0.25, 0, 185, 255}, {0.50, 40, 205, 70},
        {0.75, 255, 220, 0}, {1.00, 220, 25, 25}
    };
    for (int i = 0; i < 4; ++i) {
        if (t <= stops[i + 1].p) {
            const double u = (t - stops[i].p) / (stops[i + 1].p - stops[i].p);
            return QColor(int(stops[i].r + (stops[i + 1].r - stops[i].r) * u),
                          int(stops[i].g + (stops[i + 1].g - stops[i].g) * u),
                          int(stops[i].b + (stops[i + 1].b - stops[i].b) * u));
        }
    }
    return QColor(220, 25, 25);
}

QColor PVStress3DView::colorFor(double value) const
{
    const double range = std::max(1e-12, m_maxValue - m_minValue);
    return paletteColor(m_palette, (value - m_minValue) / range);
}

void PVStress3DView::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    QLinearGradient bg(0, 0, 0, height());
    bg.setColorAt(0.0, QColor(39, 48, 63));
    bg.setColorAt(1.0, QColor(19, 25, 35));
    p.fillRect(rect(), bg);

    // 工程网格底纹
    p.setPen(QPen(QColor(255, 255, 255, 12), 1));
    for (int x = 24; x < width(); x += 44)
        p.drawLine(x, 50, x, height() - 30);
    for (int y = 54; y < height() - 30; y += 44)
        p.drawLine(1, y, width() - 2, y);
    p.setPen(QColor(68, 83, 104));
    p.drawRect(rect().adjusted(0, 0, -1, -1));

    // 顶部标题
    QFont titleFont = p.font();
    titleFont.setBold(true);
    titleFont.setPointSize(9);
    p.setFont(titleFont);
    p.setPen(QColor(160, 205, 248));
    const QString surfaceName = (m_surfaceMode == 1) ? QStringLiteral("内表面")
                             : (m_surfaceMode == 2) ? QStringLiteral("半剖 · 显示壁厚方向")
                                                    : QStringLiteral("外表面");
    p.drawText(QRect(12, 8, width() - 140, 22), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("三维云图 · %1（%2）")
                   .arg(componentLabel(m_component), surfaceName));

    QFont subFont = p.font();
    subFont.setBold(false);
    subFont.setPointSize(8);
    p.setFont(subFont);
    p.setPen(QColor(155, 177, 202));
    if (m_hasGrid) {
        p.drawText(QRect(12, 29, width() - 140, 18), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("计算网格映射 · %1 个结果节点 · 管轴 Z")
                       .arg(m_result.nodes.size()));
    }

    if (!m_hasGrid) {
        p.setPen(QColor(150, 168, 190));
        p.drawText(rect().adjusted(24, 60, -24, -40), Qt::AlignCenter,
                   QStringLiteral("当前结果文件不是结构化等直管网格，无法绘制三维云图。\n"
                                  "请切换到“二维展开图”页签查看云图。"));
        return;
    }

    const int legendW = width() >= 560 ? 118 : 98;
    const double x0 = 12.0, y0 = 54.0;
    const double availW = std::max(60.0, width() - legendW - 20.0);
    const double availH = std::max(60.0, height() - 54.0 - 52.0);

    const double k = m_exaggerate ? m_radialK : 1.0;
    const double cr = std::cos(m_roll), sr = std::sin(m_roll);
    const double cp = std::cos(m_pitch), sp = std::sin(m_pitch);

    auto project = [&](double x, double y, double z, double &sx, double &sy, double &dep) {
        const double px = x * k;
        const double py = y * k;
        const double pz = z - m_cz;
        const double qx = pz, qy = px, qz = py;
        const double y1 = qy * cr - qz * sr;
        const double z1 = qy * sr + qz * cr;
        const double x2 = qx * cp + z1 * sp;
        const double z2 = -qx * sp + z1 * cp;
        sx = x2;
        sy = y1;
        dep = z2;
    };

    double maxX = 1e-9, maxY = 1e-9;
    for (int ix = -1; ix <= 1; ix += 2) {
        for (int iy = -1; iy <= 1; iy += 2) {
            for (int iz = -1; iz <= 1; iz += 2) {
                double sx, sy, dep;
                project(ix * m_halfX, iy * m_halfY, m_cz + iz * m_halfZ, sx, sy, dep);
                maxX = std::max(maxX, std::abs(sx));
                maxY = std::max(maxY, std::abs(sy));
            }
        }
    }
    const double scale = 0.92 * std::min(availW / (2.0 * maxX), availH / (2.0 * maxY)) * m_zoom;
    const double cx0 = x0 + availW * 0.5;
    const double cy0 = y0 + availH * 0.5;

    const int nNodes = int(m_result.nodes.size());
    std::vector<float> px(static_cast<size_t>(nNodes));
    std::vector<float> py(static_cast<size_t>(nNodes));
    std::vector<float> pd(static_cast<size_t>(nNodes));
    for (int i = 0; i < nNodes; ++i) {
        const NodeResult &nd = m_result.nodes[i];
        double sx, sy, dep;
        project(nd.x, nd.y, nd.z, sx, sy, dep);
        px[size_t(i)] = float(cx0 + scale * sx);
        py[size_t(i)] = float(cy0 - scale * sy);
        pd[size_t(i)] = float(dep);
    }

    const V3 light = normalize(V3{-0.38, 0.56, 0.737});
    struct Vis {
        float depth;
        int idx;
        float shade;
    };
    std::vector<Vis> vis;
    vis.reserve(m_faces.size());
    for (int i = 0; i < int(m_faces.size()); ++i) {
        const Face &f = m_faces[size_t(i)];
        const NodeResult &n0 = m_result.nodes[f.v[0]];
        const NodeResult &n1 = m_result.nodes[f.v[1]];
        const NodeResult &n2 = m_result.nodes[f.v[2]];
        V3 p0{n0.x * k, n0.y * k, n0.z - m_cz};
        V3 p1{n1.x * k, n1.y * k, n1.z - m_cz};
        V3 p2{n2.x * k, n2.y * k, n2.z - m_cz};
        V3 nrm = normalize(cross(sub(p1, p0), sub(p2, p0)));
        // 与 PVModelView 一致的观察变换：径向缩放后旋转
        const double qnx = nrm[2], qny = nrm[0], qnz = nrm[1];
        const double ny1 = qny * cr - qnz * sr;
        const double nz1 = qny * sr + qnz * cr;
        const double nx2 = qnx * cp + nz1 * sp;
        const double nz2 = -qnx * sp + nz1 * cp;
        V3 vn = normalize(V3{nx2, ny1, nz2});
        if (vn[2] <= 0.0)
            continue; // 背面剔除
        const double ndl = std::max(0.0, dot(vn, light));
        const float shade = float(0.62 + 0.38 * ndl);
        float depth = 0.0f;
        for (int j = 0; j < f.n; ++j)
            depth += pd[size_t(f.v[j])];
        depth /= f.n;
        vis.push_back(Vis{depth, i, shade});
    }
    std::sort(vis.begin(), vis.end(), [](const Vis &a, const Vis &b) { return a.depth < b.depth; });

    p.setRenderHint(QPainter::Antialiasing, false);
    for (const Vis &vf : vis) {
        const Face &f = m_faces[size_t(vf.idx)];
        QPolygonF poly;
        poly.reserve(f.n);
        for (int j = 0; j < f.n; ++j)
            poly << QPointF(px[size_t(f.v[j])], py[size_t(f.v[j])]);
        QColor c = f.neutral ? QColor(118, 132, 148) : colorFor(f.value);
        c = QColor(std::min(255, int(c.red() * vf.shade)),
                   std::min(255, int(c.green() * vf.shade)),
                   std::min(255, int(c.blue() * vf.shade)));
        QPen pen(c);
        pen.setWidthF(0.6);
        p.setPen(pen);
        p.setBrush(c);
        p.drawPolygon(poly);
    }

    // 色标（右侧）
    const int lx = width() - legendW + 10;
    const int ly = 66;
    const int lw = 18;
    const int lh = std::max(120, height() - 66 - 96);
    QLinearGradient grad(0, ly + lh, 0, ly);
    for (int i = 0; i <= 8; ++i) {
        const double t = i / 8.0;
        QColor c = paletteColor(m_palette, t);
        grad.setColorAt(t, c);
    }
    p.setPen(QColor(90, 106, 126));
    p.setBrush(grad);
    p.drawRect(lx, ly, lw, lh);
    p.setBrush(Qt::NoBrush);

    const QString unit = componentUnit(m_component);
    QFont lf = p.font();
    lf.setBold(true);
    lf.setPointSize(8);
    p.setFont(lf);
    p.setPen(QColor(190, 210, 232));
    p.drawText(QRect(lx - 8, 42, legendW, 18), Qt::AlignLeft | Qt::AlignVCenter,
               m_component == StressComponent::Displacement ? QStringLiteral("位移 (mm)")
                                                            : QStringLiteral("应力 (MPa)"));
    QFont vf = p.font();
    vf.setBold(false);
    vf.setPointSize(8);
    p.setFont(vf);
    p.setPen(QColor(205, 222, 240));
    const double range = std::max(1e-12, m_maxValue - m_minValue);
    const int decimals = range >= 10.0 ? 1 : (range >= 1.0 ? 2 : (range >= 0.1 ? 3 : 4));
    const double vals[3] = {m_maxValue, 0.5 * (m_minValue + m_maxValue), m_minValue};
    const int ys[3] = {ly + 10, ly + lh / 2 + 4, ly + lh};
    for (int i = 0; i < 3; ++i) {
        p.drawText(QRect(lx + lw + 6, ys[i] - 9, legendW - lw - 16, 18),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QString::number(vals[i], 'f', decimals));
    }
    QFont uf = p.font();
    uf.setPointSize(7);
    p.setFont(uf);
    p.setPen(QColor(150, 172, 196));
    p.drawText(QRect(lx - 8, ly + lh + 8, legendW, 16), Qt::AlignLeft | Qt::AlignVCenter, unit);

    // 底部说明
    QFont foot = p.font();
    foot.setPointSize(8);
    p.setFont(foot);
    p.setPen(QColor(166, 186, 210));
    if (m_exaggerate && m_radialK > 1.0001) {
        p.drawText(QRect(12, height() - 25, width() - 24, 18), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("径向显示放大 ×%1（仅显示效果，不改变计算结果）")
                       .arg(m_radialK <= 9.95 ? QString::number(m_radialK, 'f', 1)
                                              : QString::number(int(std::lround(m_radialK)))));
    } else {
        p.drawText(QRect(12, height() - 25, width() - 24, 18), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("真实比例（1:1）"));
    }
    p.setPen(QColor(126, 145, 168));
    p.drawText(QRect(12, height() - 25, width() - 24, 18), Qt::AlignRight | Qt::AlignVCenter,
               QStringLiteral("左键拖动旋转 · 滚轮缩放 · 双击复位"));
}

void PVStress3DView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_lastPos = event->pos();
        setCursor(Qt::ClosedHandCursor);
    }
    QWidget::mousePressEvent(event);
}

void PVStress3DView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging) {
        const QPoint d = event->pos() - m_lastPos;
        m_lastPos = event->pos();
        m_pitch += d.x() * 0.006;
        m_pitch = std::max(-1.45, std::min(1.45, m_pitch));
        m_roll += d.y() * 0.006;
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void PVStress3DView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        unsetCursor();
    }
    QWidget::mouseReleaseEvent(event);
}

void PVStress3DView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        resetView();
    QWidget::mouseDoubleClickEvent(event);
}

void PVStress3DView::wheelEvent(QWheelEvent *event)
{
    const int delta = event->angleDelta().y();
    if (delta != 0) {
        m_zoom *= (delta > 0 ? 1.15 : 1.0 / 1.15);
        m_zoom = std::max(0.3, std::min(8.0, m_zoom));
        update();
        event->accept();
        return;
    }
    QWidget::wheelEvent(event);
}

bool PVStress3DView::savePng(const QString &path)
{
    if (!m_hasGrid || width() <= 0 || height() <= 0)
        return false;
    QPixmap pm(size());
    pm.fill(QColor(24, 31, 43));
    render(&pm);
    return pm.save(path);
}

} // namespace PV