#include "PVModelView.h"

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
#include <unordered_map>

namespace PV {

namespace {

struct FaceKey {
    int a = 0, b = 0, c = 0, d = -1;
    bool operator<(const FaceKey &o) const
    {
        if (a != o.a) return a < o.a;
        if (b != o.b) return b < o.b;
        if (c != o.c) return c < o.c;
        return d < o.d;
    }
};

FaceKey makeKey(std::array<int, 4> v, int n)
{
    if (n == 3) {
        std::sort(v.begin(), v.begin() + 3);
        return FaceKey{v[0], v[1], v[2], -1};
    }
    std::sort(v.begin(), v.begin() + 4);
    return FaceKey{v[0], v[1], v[2], v[3]};
}

inline void sub3(const double *a, const double *b, double *o)
{
    o[0] = a[0] - b[0];
    o[1] = a[1] - b[1];
    o[2] = a[2] - b[2];
}

inline void cross3(const double *a, const double *b, double *o)
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}

} // namespace

PVModelView::PVModelView(QWidget *parent) : QWidget(parent)
{
    setMinimumSize(320, 280);
    setMouseTracking(false);
    setToolTip(QStringLiteral("左键拖动旋转 · 滚轮缩放 · 双击复位视图"));
}

void PVModelView::clear()
{
    m_mesh = MeshData();
    m_faces.clear();
    m_info.clear();
    m_radialK = 1.0;
    update();
}

void PVModelView::setInfoText(const QString &text)
{
    m_info = text;
    update();
}

void PVModelView::setExaggerateRadial(bool on)
{
    if (m_exaggerate == on)
        return;
    m_exaggerate = on;
    update();
}

void PVModelView::resetView()
{
    m_roll = -0.52;
    m_pitch = 0.40;
    m_zoom = 1.0;
    update();
}

void PVModelView::setMesh(const MeshData &mesh)
{
    m_mesh = mesh;
    m_faces.clear();
    m_radialK = 1.0;
    buildFaces(m_mesh);
    m_zoom = 1.0;
    m_roll = -0.52;
    m_pitch = 0.40;
    update();
}

void PVModelView::buildFaces(const MeshData &mesh)
{
    const int nNodes = int(mesh.nodeIds.size());
    const int nElems = int(mesh.elementIds.size());
    const int npe = mesh.nodesPerElement > 0 ? mesh.nodesPerElement : 8;
    if (nNodes <= 0 || nElems <= 0 || int(mesh.nodes.size()) < nNodes * 3 || int(mesh.elements.size()) < nElems * npe)
        return;

    // 节点号 -> 行索引
    std::unordered_map<int, int> rowById;
    rowById.reserve(size_t(nNodes) * 2);
    for (int i = 0; i < nNodes; ++i)
        rowById[m_mesh.nodeIds[size_t(i)]] = i;

    // 包围盒
    double minX = m_mesh.nodes[0], maxX = m_mesh.nodes[0];
    double minY = m_mesh.nodes[1], maxY = m_mesh.nodes[1];
    double minZ = m_mesh.nodes[2], maxZ = m_mesh.nodes[2];
    for (int i = 1; i < nNodes; ++i) {
        const double x = m_mesh.nodes[size_t(i) * 3 + 0];
        const double y = m_mesh.nodes[size_t(i) * 3 + 1];
        const double z = m_mesh.nodes[size_t(i) * 3 + 2];
        minX = std::min(minX, x); maxX = std::max(maxX, x);
        minY = std::min(minY, y); maxY = std::max(maxY, y);
        minZ = std::min(minZ, z); maxZ = std::max(maxZ, z);
    }
    m_cx = 0.5 * (minX + maxX);
    m_cy = 0.5 * (minY + maxY);
    m_cz = 0.5 * (minZ + maxZ);
    m_halfX = std::max(0.5 * (maxX - minX), 1e-6);
    m_halfY = std::max(0.5 * (maxY - minY), 1e-6);
    m_halfZ = std::max(0.5 * (maxZ - minZ), 1e-6);

    // 长径比过大时径向示意放大（仅显示用）
    const double radialSize = 2.0 * std::max(m_halfX, m_halfY);
    const double axialSize = 2.0 * m_halfZ;
    if (axialSize > 4.0 * radialSize && radialSize > 1e-9)
        m_radialK = std::min(40.0, std::max(1.0, axialSize / (3.6 * radialSize)));
    else
        m_radialK = 1.0;

    // 六面体 8 节点 / 四面体 4 节点（10 节点取前 4 角点）面定义（0-based 局部编号）
    static const int kHexFaces[6][4] = {
        {0, 1, 2, 3}, {4, 5, 6, 7}, {0, 1, 5, 4},
        {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}
    };
    static const int kTetFaces[4][3] = {
        {0, 1, 2}, {0, 1, 3}, {1, 2, 3}, {0, 2, 3}
    };
    const bool isHex = (npe == 8 || mesh.elementType == "C3D8");
    if (!isHex && npe != 4 && npe != 10)
        return;

    std::vector<Face> all;
    all.reserve(size_t(nElems) * (isHex ? 6 : 4));
    std::map<FaceKey, std::pair<int, int>> seen; // key -> (index in all, count)

    auto nodeRow = [&](int localNode) -> int {
        const int id = mesh.elements[size_t(localNode)];
        auto it = rowById.find(id);
        return it == rowById.end() ? -1 : it->second;
    };

    for (int e = 0; e < nElems; ++e) {
        const int base = e * npe;
        // 单元中心（角点平均）
        double ec[3] = {0.0, 0.0, 0.0};
        int ecCnt = 0;
        const int cornerCnt = isHex ? 8 : 4;
        for (int j = 0; j < cornerCnt; ++j) {
            const int r = nodeRow(base + j);
            if (r < 0) continue;
            ec[0] += m_mesh.nodes[size_t(r) * 3 + 0];
            ec[1] += m_mesh.nodes[size_t(r) * 3 + 1];
            ec[2] += m_mesh.nodes[size_t(r) * 3 + 2];
            ++ecCnt;
        }
        if (ecCnt == 0)
            continue;
        ec[0] /= ecCnt; ec[1] /= ecCnt; ec[2] /= ecCnt;

        const int nFace = isHex ? 6 : 4;
        for (int fi = 0; fi < nFace; ++fi) {
            std::array<int, 4> rows{-1, -1, -1, -1};
            const int fn = isHex ? 4 : 3;
            bool ok = true;
            for (int j = 0; j < fn; ++j) {
                const int local = isHex ? base + kHexFaces[fi][j] : base + kTetFaces[fi][j];
                rows[size_t(j)] = nodeRow(local);
                if (rows[size_t(j)] < 0) ok = false;
            }
            if (!ok)
                continue;

            Face f;
            f.n = fn;
            for (int j = 0; j < fn; ++j)
                f.v[j] = rows[size_t(j)];

            const double *p0 = &m_mesh.nodes[size_t(f.v[0]) * 3];
            const double *p1 = &m_mesh.nodes[size_t(f.v[1]) * 3];
            const double *p2 = &m_mesh.nodes[size_t(f.v[2]) * 3];
            double e1[3], e2[3], nrm[3];
            sub3(p1, p0, e1);
            sub3(p2, p0, e2);
            cross3(e1, e2, nrm);
            double len = std::sqrt(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
            if (len < 1e-12)
                continue;
            nrm[0] /= len; nrm[1] /= len; nrm[2] /= len;

            // 用单元中心定向外法向
            double fc[3] = {0.0, 0.0, 0.0};
            for (int j = 0; j < fn; ++j) {
                fc[0] += m_mesh.nodes[size_t(f.v[j]) * 3 + 0];
                fc[1] += m_mesh.nodes[size_t(f.v[j]) * 3 + 1];
                fc[2] += m_mesh.nodes[size_t(f.v[j]) * 3 + 2];
            }
            fc[0] /= fn; fc[1] /= fn; fc[2] /= fn;
            if ((fc[0] - ec[0]) * nrm[0] + (fc[1] - ec[1]) * nrm[1] + (fc[2] - ec[2]) * nrm[2] < 0.0) {
                nrm[0] = -nrm[0]; nrm[1] = -nrm[1]; nrm[2] = -nrm[2];
            }
            f.nx = nrm[0]; f.ny = nrm[1]; f.nz = nrm[2];

            const FaceKey key = makeKey(rows, fn);
            auto it = seen.find(key);
            if (it == seen.end()) {
                const int idx = int(all.size());
                all.push_back(f);
                seen.emplace(key, std::make_pair(idx, 1));
            } else {
                it->second.second += 1;
            }
        }
    }

    // 仅保留只出现一次的边界表面面片（去掉单元间共享的内部面）
    m_faces.reserve(all.size() / 2 + 1);
    for (const auto &kv : seen) {
        if (kv.second.second == 1)
            m_faces.push_back(all[size_t(kv.second.first)]);
    }
}

void PVModelView::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    QLinearGradient bg(0, 0, 0, height());
    bg.setColorAt(0.0, QColor(39, 48, 63));
    bg.setColorAt(1.0, QColor(19, 25, 35));
    p.fillRect(rect(), bg);

    // 工程网格底纹（仅装饰）
    p.setPen(QPen(QColor(255, 255, 255, 14), 1));
    for (int x = 24; x < width(); x += 44)
        p.drawLine(x, 46, x, height() - 30);
    for (int y = 52; y < height() - 30; y += 44)
        p.drawLine(1, y, width() - 2, y);
    p.setPen(QColor(68, 83, 104));
    p.drawRect(rect().adjusted(0, 0, -1, -1));

    // 标题
    QFont f = p.font();
    f.setBold(true);
    f.setPointSize(8);
    p.setFont(f);
    p.setPen(QColor(150, 195, 240));
    p.drawText(QRect(12, 8, width() - 24, 20), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("MODEL VIEW  ·  PVGeometry 网格"));
    f.setBold(false);
    f.setPointSize(9);
    p.setFont(f);

    if (m_faces.empty()) {
        p.setPen(QColor(142, 160, 182));
        p.drawText(rect().adjusted(20, 44, -20, -28), Qt::AlignCenter,
                   QStringLiteral("尚未生成模型与网格\n\n在左侧设置管径 / 壁厚 / 长度后，点击工具栏「生成网格」\n左键拖动旋转 · 滚轮缩放 · 双击复位"));
        return;
    }

    if (!m_info.isEmpty()) {
        p.setPen(QColor(170, 191, 215));
        p.drawText(QRect(12, 28, width() - 24, 18), Qt::AlignLeft | Qt::AlignVCenter, m_info);
    }

    const double k = m_exaggerate ? m_radialK : 1.0;
    const double cr = std::cos(m_roll), sr = std::sin(m_roll);
    const double cp = std::cos(m_pitch), sp = std::sin(m_pitch);

    // 坐标变换：原始 mm → 去中心 → 径向缩放(仅示意) → 映射 (z, kx, ky) → 绕观察轴旋转
    auto projectRaw = [&](double x, double y, double z, double &sx, double &sy, double &dep) {
        const double px = (x - m_cx) * k;
        const double py = (y - m_cy) * k;
        const double pz = (z - m_cz);
        const double qx = pz;
        const double qy = px;
        const double qz = py;
        const double y1 = qy * cr - qz * sr;
        const double z1 = qy * sr + qz * cr;
        const double x2 = qx * cp + z1 * sp;
        const double z2 = -qx * sp + z1 * cp;
        sx = x2;
        sy = y1;
        dep = z2;
    };

    // 按包围盒 8 角点求投影范围，自适应缩放
    double maxX = 1e-9, maxY = 1e-9;
    for (int ix = -1; ix <= 1; ix += 2) {
        for (int iy = -1; iy <= 1; iy += 2) {
            for (int iz = -1; iz <= 1; iz += 2) {
                double sx, sy, dep;
                projectRaw(m_cx + ix * m_halfX, m_cy + iy * m_halfY, m_cz + iz * m_halfZ, sx, sy, dep);
                maxX = std::max(maxX, std::abs(sx));
                maxY = std::max(maxY, std::abs(sy));
            }
        }
    }
    const double availW = std::max(40.0, width() - 28.0);
    const double availH = std::max(40.0, height() - 78.0);
    const double scale = 0.92 * std::min(availW / (2.0 * maxX), availH / (2.0 * maxY)) * m_zoom;
    const double cx0 = width() * 0.5;
    const double cy0 = 44.0 + availH * 0.5;

    const int nNodes = int(m_mesh.nodeIds.size());
    std::vector<float> px(nNodes), py(nNodes), pd(nNodes);
    for (int i = 0; i < nNodes; ++i) {
        double sx, sy, dep;
        projectRaw(m_mesh.nodes[size_t(i) * 3 + 0], m_mesh.nodes[size_t(i) * 3 + 1],
                   m_mesh.nodes[size_t(i) * 3 + 2], sx, sy, dep);
        px[size_t(i)] = float(cx0 + scale * sx);
        py[size_t(i)] = float(cy0 - scale * sy);
        pd[size_t(i)] = float(dep);
    }

    // 法向变换（径向非等比缩放按逆转置 n_q=(nz, nx/k, ny/k)）+ 背面剔除 + 光照
    const double lx = -0.38, ly = 0.56, lz = 0.737; // 归一化光照方向（观察坐标）
    struct VisFace {
        float depth;
        int idx;
        float shade;
    };
    std::vector<VisFace> vis;
    vis.reserve(m_faces.size());
    for (int i = 0; i < int(m_faces.size()); ++i) {
        const Face &fc = m_faces[size_t(i)];
        const double qnx = fc.nz;
        const double qny = fc.nx / k;
        const double qnz = fc.ny / k;
        const double ny1 = qny * cr - qnz * sr;
        const double nz1 = qny * sr + qnz * cr;
        const double nx2 = qnx * cp + nz1 * sp;
        const double nz2 = -qnx * sp + nz1 * cp;
        const double nlen = std::sqrt(nx2 * nx2 + ny1 * ny1 + nz2 * nz2);
        if (nlen < 1e-12)
            continue;
        const double ux = nx2 / nlen, uy = ny1 / nlen, uz = nz2 / nlen;
        if (uz <= 0.0)
            continue;
        const double ndl = std::max(0.0, ux * lx + uy * ly + uz * lz);
        const float shade = float(0.32 + 0.68 * ndl);
        float depth = 0.0f;
        for (int j = 0; j < fc.n; ++j)
            depth += pd[size_t(fc.v[j])];
        depth /= fc.n;
        vis.push_back(VisFace{depth, i, shade});
    }
    std::sort(vis.begin(), vis.end(), [](const VisFace &a, const VisFace &b) { return a.depth < b.depth; });

    p.setRenderHint(QPainter::Antialiasing, false);
    for (const VisFace &vf : vis) {
        const Face &fc = m_faces[size_t(vf.idx)];
        QPolygonF poly;
        poly.reserve(fc.n);
        for (int j = 0; j < fc.n; ++j)
            poly << QPointF(px[size_t(fc.v[j])], py[size_t(fc.v[j])]);
        const int r = std::min(255, int(58 + 138 * vf.shade));
        const int g = std::min(255, int(96 + 126 * vf.shade));
        const int b = std::min(255, int(132 + 106 * vf.shade));
        const QColor c(r, g, b);
        QPen pen(QColor(18, 30, 44));
        pen.setWidthF(0.55);
        p.setPen(pen);
        p.setBrush(c);
        p.drawPolygon(poly);
    }

    // 底部说明
    p.setPen(QColor(166, 186, 210));
    if (m_exaggerate && m_radialK > 1.0001)
        p.drawText(QRect(12, height() - 24, width() - 24, 18), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("径向示意放大 ×%1（非真实比例，仅便于观察模型）").arg(m_radialK <= 9.95 ? QString::number(m_radialK, 'f', 1) : QString::number(int(std::lround(m_radialK)))));
    else
        p.drawText(QRect(12, height() - 24, width() - 24, 18), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("真实比例（1:1）"));
    p.setPen(QColor(126, 145, 168));
    p.drawText(QRect(12, height() - 24, width() - 24, 18), Qt::AlignRight | Qt::AlignVCenter,
               QStringLiteral("左键拖动旋转 · 滚轮缩放 · 双击复位"));
}

void PVModelView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_lastPos = event->pos();
        setCursor(Qt::ClosedHandCursor);
    }
    QWidget::mousePressEvent(event);
}

void PVModelView::mouseMoveEvent(QMouseEvent *event)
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

void PVModelView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        unsetCursor();
    }
    QWidget::mouseReleaseEvent(event);
}

void PVModelView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        resetView();
    QWidget::mouseDoubleClickEvent(event);
}

void PVModelView::wheelEvent(QWheelEvent *event)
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

bool PVModelView::savePng(const QString &path)
{
    if (width() <= 0 || height() <= 0)
        return false;
    QPixmap pm(size());
    pm.fill(Qt::white);
    render(&pm);
    return pm.save(path);
}

} // namespace PV
