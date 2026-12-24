#include "PVModelView.h"

#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QLabel>
#include <QMouseEvent>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <QVTKOpenGLNativeWidget.h>

#include <vtkActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkInteractorStyleTrackballCamera.h>
#include <vtkNew.h>
#include <vtkPNGWriter.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkPolyDataNormals.h>
#include <vtkProperty.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>
#include <vtkSmartPointer.h>
#include <vtkWindowToImageFilter.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <unordered_map>
#include <vector>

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

struct PVModelView::Impl {
    vtkSmartPointer<vtkRenderer> renderer;
    vtkSmartPointer<vtkActor> actor;
    vtkSmartPointer<vtkPolyDataMapper> mapper;
    vtkSmartPointer<vtkPolyData> emptyData;
    vtkSmartPointer<vtkInteractorStyleTrackballCamera> style;
};

PVModelView::PVModelView(QWidget *parent) : QWidget(parent), m_vtk(new Impl)
{
    setMinimumSize(320, 280);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setToolTip(QStringLiteral("左键拖动旋转 · 滚轮缩放 · 滚轮平移 · 双击复位视图"));

    m_vtk->renderer = vtkSmartPointer<vtkRenderer>::New();
    m_vtk->renderer->SetBackground(0.075, 0.105, 0.150);
    m_vtk->renderer->SetBackground2(0.150, 0.205, 0.280);
    m_vtk->renderer->GradientBackgroundOn();
    m_vtk->renderer->SetUseDepthPeeling(0);

    m_vtk->mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    m_vtk->mapper->SetScalarVisibility(0);
    m_vtk->emptyData = vtkSmartPointer<vtkPolyData>::New();
    m_vtk->mapper->SetInputData(m_vtk->emptyData);

    m_vtk->actor = vtkSmartPointer<vtkActor>::New();
    m_vtk->actor->SetMapper(m_vtk->mapper);
    m_vtk->actor->VisibilityOff();
    vtkProperty *prop = m_vtk->actor->GetProperty();
    prop->SetColor(0.58, 0.72, 0.86);
    prop->SetAmbient(0.26);
    prop->SetDiffuse(0.74);
    prop->SetSpecular(0.18);
    prop->SetSpecularPower(24.0);
    prop->SetInterpolationToPhong();
    prop->EdgeVisibilityOn();
    prop->SetEdgeColor(0.18, 0.27, 0.38);
    prop->SetLineWidth(1.0);
    prop->SetBackfaceCulling(0);
    prop->SetFrontfaceCulling(0);
    m_vtk->renderer->AddActor(m_vtk->actor);

    m_headerLabel = new QLabel(QStringLiteral("三维建模视图 · PVGeometry / FastCAE-FITK 网格 · VTK 9.4"), this);
    m_headerLabel->setStyleSheet(QStringLiteral(
        "QLabel{color:#a9cdf2; background:#152030; font-weight:bold; padding:6px 10px; border-bottom:1px solid #2b3e55;}"));
    m_footerLabel = new QLabel(this);
    m_footerLabel->setWordWrap(true);
    m_footerLabel->setStyleSheet(QStringLiteral(
        "QLabel{color:#a8bdd4; background:#101923; padding:5px 10px; border-top:1px solid #24364b;}"));
    m_footerLabel->setMinimumHeight(28);

    m_emptyLabel = new QLabel(QStringLiteral(
        "尚未生成模型与网格\n\n在左侧设置管径 / 壁厚 / 长度后，点击工具栏「生成网格」\n左键拖动旋转 · 滚轮缩放 · 滚轮平移 · 双击复位"), this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setStyleSheet(QStringLiteral("QLabel{color:#8ea0b6; background:#0f1722; font-size:11pt;}"));

    m_vtkWidget = new QVTKOpenGLNativeWidget(this);
    m_vtkWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_vtkWidget->installEventFilter(this);
    if (vtkRenderWindow *win = m_vtkWidget->renderWindow()) {
        win->AddRenderer(m_vtk->renderer);
        if (auto *iren = m_vtkWidget->interactor()) {
            m_vtk->style = vtkSmartPointer<vtkInteractorStyleTrackballCamera>::New();
            iren->SetInteractorStyle(m_vtk->style);
        }
    }

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(m_emptyLabel);
    m_stack->addWidget(m_vtkWidget);
    m_stack->setCurrentWidget(m_emptyLabel);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addWidget(m_headerLabel);
    lay->addWidget(m_stack, 1);
    lay->addWidget(m_footerLabel);

    updateFooter();
}

PVModelView::~PVModelView()
{
    delete m_vtk;
    m_vtk = nullptr;
}

void PVModelView::clear()
{
    m_mesh = MeshData();
    m_faces.clear();
    m_radialK = 1.0;
    if (m_vtk && m_vtk->actor)
        m_vtk->actor->VisibilityOff();
    if (m_stack)
        m_stack->setCurrentWidget(m_emptyLabel);
    updateFooter();
    renderNow();
}

void PVModelView::setInfoText(const QString &text)
{
    m_info = text;
    updateFooter();
}

void PVModelView::setExaggerateRadial(bool on)
{
    if (m_exaggerate == on)
        return;
    m_exaggerate = on;
    if (hasMesh())
        rebuildActor(true);
    updateFooter();
    renderNow();
}

void PVModelView::resetView()
{
    if (!m_vtk || !m_vtk->renderer || !m_vtk->actor || !hasMesh())
        return;
    vtkRenderer *ren = m_vtk->renderer;
    vtkCamera *cam = ren->GetActiveCamera();
    double b[6];
    m_vtk->actor->GetBounds(b);
    if (!(b[1] >= b[0] && b[3] >= b[2] && b[5] >= b[4]))
        return;
    const double cx = 0.5 * (b[0] + b[1]);
    const double cy = 0.5 * (b[2] + b[3]);
    const double cz = 0.5 * (b[4] + b[5]);
    const double dx = b[1] - b[0];
    const double dy = b[3] - b[2];
    const double dz = b[5] - b[4];
    const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    const double d = dist > 1e-9 ? dist : 1.0;
    cam->SetParallelProjection(0);
    cam->SetFocalPoint(cx, cy, cz);
    cam->SetPosition(cx + 0.82 * d, cy - 1.05 * d, cz + 0.48 * d);
    cam->SetViewUp(0.0, 0.0, 1.0);
    ren->ResetCamera();
    cam->Zoom(1.06);
    ren->ResetCameraClippingRange();
    renderNow();
}

bool PVModelView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_vtkWidget) {
        if (event->type() == QEvent::MouseButtonDblClick) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                resetView();
                return true;
            }
        } else if (event->type() == QEvent::Resize && hasMesh()) {
            // 最大化/缩放后重新拟合裁剪范围并重绘，避免复位后模型被裁掉或停留在旧画面
            QTimer::singleShot(0, this, [this]() {
                renderNow();
            });
        }
    }
    return QWidget::eventFilter(watched, event);
}

void PVModelView::setMesh(const MeshData &mesh)
{
    m_mesh = mesh;
    m_faces.clear();
    m_radialK = 1.0;
    buildFaces(m_mesh);
    if (!hasMesh()) {
        clear();
        return;
    }
    if (m_stack)
        m_stack->setCurrentWidget(m_vtkWidget);
    rebuildActor(true);
    updateFooter();
    renderNow();
}

void PVModelView::buildFaces(const MeshData &mesh)
{
    const int nNodes = int(mesh.nodeIds.size());
    const int nElems = int(mesh.elementIds.size());
    const int npe = mesh.nodesPerElement > 0 ? mesh.nodesPerElement : 8;
    if (nNodes <= 0 || nElems <= 0 || int(mesh.nodes.size()) < nNodes * 3 || int(mesh.elements.size()) < nElems * npe)
        return;

    std::unordered_map<int, int> rowById;
    rowById.reserve(size_t(nNodes) * 2);
    for (int i = 0; i < nNodes; ++i)
        rowById[mesh.nodeIds[size_t(i)]] = i;

    double minX = mesh.nodes[0], maxX = mesh.nodes[0];
    double minY = mesh.nodes[1], maxY = mesh.nodes[1];
    double minZ = mesh.nodes[2], maxZ = mesh.nodes[2];
    for (int i = 1; i < nNodes; ++i) {
        const double x = mesh.nodes[size_t(i) * 3 + 0];
        const double y = mesh.nodes[size_t(i) * 3 + 1];
        const double z = mesh.nodes[size_t(i) * 3 + 2];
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

    // 长径比过大时径向示意放大（仅显示用，与云图保持一致的自适应取景口径）
    const double radialSize = 2.0 * std::max(m_halfX, m_halfY);
    const double axialSize = 2.0 * m_halfZ;
    if (axialSize > 4.0 * radialSize && radialSize > 1e-9)
        m_radialK = std::min(40.0, std::max(1.0, axialSize / (3.6 * radialSize)));
    else
        m_radialK = 1.0;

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
    std::map<FaceKey, std::pair<int, int>> seen;

    auto nodeRow = [&](int localNode) -> int {
        const int id = mesh.elements[size_t(localNode)];
        auto it = rowById.find(id);
        return it == rowById.end() ? -1 : it->second;
    };

    for (int e = 0; e < nElems; ++e) {
        const int base = e * npe;
        double ec[3] = {0.0, 0.0, 0.0};
        int ecCnt = 0;
        const int cornerCnt = isHex ? 8 : 4;
        for (int j = 0; j < cornerCnt; ++j) {
            const int r = nodeRow(base + j);
            if (r < 0) continue;
            ec[0] += mesh.nodes[size_t(r) * 3 + 0];
            ec[1] += mesh.nodes[size_t(r) * 3 + 1];
            ec[2] += mesh.nodes[size_t(r) * 3 + 2];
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

            const double *p0 = &mesh.nodes[size_t(f.v[0]) * 3];
            const double *p1 = &mesh.nodes[size_t(f.v[1]) * 3];
            const double *p2 = &mesh.nodes[size_t(f.v[2]) * 3];
            double e1[3], e2[3], nrm[3];
            sub3(p1, p0, e1);
            sub3(p2, p0, e2);
            cross3(e1, e2, nrm);
            double len = std::sqrt(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
            if (len < 1e-12)
                continue;
            nrm[0] /= len; nrm[1] /= len; nrm[2] /= len;

            double fc[3] = {0.0, 0.0, 0.0};
            for (int j = 0; j < fn; ++j) {
                fc[0] += mesh.nodes[size_t(f.v[j]) * 3 + 0];
                fc[1] += mesh.nodes[size_t(f.v[j]) * 3 + 1];
                fc[2] += mesh.nodes[size_t(f.v[j]) * 3 + 2];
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

    m_faces.reserve(all.size() / 2 + 1);
    for (const auto &kv : seen) {
        if (kv.second.second == 1)
            m_faces.push_back(all[size_t(kv.second.first)]);
    }
}

void PVModelView::rebuildActor(bool doResetCamera)
{
    if (!m_vtk || m_faces.empty() || int(m_mesh.nodeIds.size()) <= 0) {
        if (m_vtk && m_vtk->actor)
            m_vtk->actor->VisibilityOff();
        return;
    }

    const int nNodes = int(m_mesh.nodeIds.size());
    const double k = m_exaggerate ? m_radialK : 1.0;

    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    points->SetNumberOfPoints(nNodes);
    for (int i = 0; i < nNodes; ++i) {
        const double x = (m_mesh.nodes[size_t(i) * 3 + 0] - m_cx) * k;
        const double y = (m_mesh.nodes[size_t(i) * 3 + 1] - m_cy) * k;
        const double z = (m_mesh.nodes[size_t(i) * 3 + 2] - m_cz);
        points->SetPoint(i, x, y, z);
    }

    vtkNew<vtkCellArray> polys;
    for (const Face &fc : m_faces) {
        // 按外法向统一面片绕向，保证 OpenGL 光照与正面朝向一致
        const double *p0 = &m_mesh.nodes[size_t(fc.v[0]) * 3];
        const double *p1 = &m_mesh.nodes[size_t(fc.v[1]) * 3];
        const double *p2 = &m_mesh.nodes[size_t(fc.v[2]) * 3];
        double e1[3], e2[3], nrm[3];
        sub3(p1, p0, e1);
        sub3(p2, p0, e2);
        cross3(e1, e2, nrm);
        const double dot = nrm[0] * fc.nx + nrm[1] * fc.ny + nrm[2] * fc.nz;
        vtkIdType ids[4];
        if (dot < 0.0) {
            for (int j = 0; j < fc.n; ++j)
                ids[j] = fc.v[fc.n - 1 - j];
        } else {
            for (int j = 0; j < fc.n; ++j)
                ids[j] = fc.v[j];
        }
        polys->InsertNextCell(fc.n, ids);
    }

    vtkNew<vtkPolyData> poly;
    poly->SetPoints(points);
    poly->SetPolys(polys);

    vtkNew<vtkPolyDataNormals> normals;
    normals->SetInputData(poly);
    normals->SplittingOff();
    normals->ConsistencyOn();
    normals->AutoOrientNormalsOff();
    normals->ComputePointNormalsOn();
    normals->Update();

    m_vtk->mapper->SetInputData(normals->GetOutput());
    m_vtk->mapper->Modified();
    m_vtk->actor->VisibilityOn();
    if (doResetCamera)
        resetView();
    m_vtk->renderer->ResetCameraClippingRange();
}

void PVModelView::updateFooter()
{
    if (!m_footerLabel)
        return;
    QStringList parts;
    if (!m_info.isEmpty())
        parts << m_info;
    if (hasMesh()) {
        if (m_exaggerate && m_radialK > 1.0001) {
            parts << QStringLiteral("径向示意放大 ×%1（仅显示，不改变网格数据）")
                         .arg(m_radialK <= 9.95 ? QString::number(m_radialK, 'f', 1)
                                                : QString::number(int(std::lround(m_radialK))));
        } else {
            parts << QStringLiteral("真实比例 1:1");
        }
    }
    parts << QStringLiteral("左键旋转 · 滚轮缩放 · 滚轮平移 · 双击复位");
    m_footerLabel->setText(parts.join(QStringLiteral("  ·  ")));
}

void PVModelView::renderNow()
{
    if (!m_vtkWidget)
        return;
    if (vtkRenderWindow *win = m_vtkWidget->renderWindow()) {
        m_vtk->renderer->ResetCameraClippingRange();
        win->Render();
    }
}

bool PVModelView::savePng(const QString &path)
{
    if (!hasMesh() || !m_vtkWidget || path.isEmpty())
        return false;
    vtkRenderWindow *win = m_vtkWidget->renderWindow();
    if (!win)
        return false;
    int w = m_vtkWidget->width();
    int h = m_vtkWidget->height();
    if (w < 100 || h < 100) {
        w = 760;
        h = 520;
    }
    const int oldW = win->GetSize()[0];
    const int oldH = win->GetSize()[1];
    if (oldW != w || oldH != h)
        win->SetSize(w, h);
    m_vtk->renderer->ResetCameraClippingRange();
    win->Render();

    vtkNew<vtkWindowToImageFilter> grabber;
    grabber->SetInput(win);
    grabber->SetInputBufferTypeToRGB();
    grabber->ReadFrontBufferOff();
    grabber->ShouldRerenderOn();
    grabber->Update();

    vtkNew<vtkPNGWriter> writer;
    const QByteArray utf8 = QDir::toNativeSeparators(path).toUtf8();
    writer->SetFileName(utf8.constData());
    writer->SetInputConnection(grabber->GetOutputPort());
    writer->Write();

    if (oldW > 0 && oldH > 0 && (oldW != w || oldH != h))
        win->SetSize(oldW, oldH);
    return QFileInfo::exists(path) && QFileInfo(path).size() > 0;
}

} // namespace PV