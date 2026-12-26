#include "PVVtkScene.h"

#include <QColor>
#include <QFileInfo>
#include <QHash>

#include <vtkActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCellType.h>
#include <vtkClipPolyData.h>
#include <vtkDataSetSurfaceFilter.h>
#include <vtkDoubleArray.h>
#include <vtkIdList.h>
#include <vtkLookupTable.h>
#include <vtkMapper.h>
#include <vtkNew.h>
#include <vtkOutlineFilter.h>
#include <vtkPlane.h>
#include <vtkPNGWriter.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkPointData.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkRenderWindow.h>
#include <vtkScalarBarActor.h>
#include <vtkSmartPointer.h>
#include <vtkTextProperty.h>
#include <vtkUnstructuredGrid.h>
#include <vtkWindowToImageFilter.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace PV {

struct PVVtkScene::Data {
    vtkSmartPointer<vtkRenderer> renderer;
    vtkSmartPointer<vtkLookupTable> lut;
    vtkSmartPointer<vtkUnstructuredGrid> grid;
    vtkSmartPointer<vtkPolyData> surface;
    vtkSmartPointer<vtkPolyDataMapper> mapper;
    vtkSmartPointer<vtkPlane> clipPlane;
    vtkSmartPointer<vtkClipPolyData> clipFilter;
    vtkSmartPointer<vtkPolyData> rawSurface;
    double minValue = 0.0;
    double maxValue = 0.0;
    double lastMin = 0.0;
    double lastMax = 0.0;
    int surfacePoints = 0;
    int surfaceCells = 0;
    bool valid = false;
    bool radialExaggeration = true;
    double radialScale = 1.0;
    // V2-P1-04
    bool warpEnabled = false;
    double warpScale = 100.0;
    bool sliceEnabled = false;
    int sliceAxis = 2;
    double sliceFraction = 0.5;
    PostResultSet resultSet;
    StressComponent component = StressComponent::SigmaEq;
    QVector<double> deformedPositions; // 3 * mesh node count（显示坐标）
    QVector<int> meshToResult;         // 网格节点 -> resultSet.nodes 下标，-1 未匹配
};

namespace {

void buildLookupTable(vtkLookupTable *lut, ColorPalette palette, double minValue, double maxValue)
{
    const int n = 256;
    lut->SetNumberOfTableValues(n);
    lut->SetIndexedLookup(false);
    const double lo = minValue;
    const double hi = (maxValue > minValue) ? maxValue : (minValue + 1.0);
    lut->SetTableRange(lo, hi);
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(n - 1);
        const QColor c = contourColor(t, palette);
        lut->SetTableValue(i, c.redF(), c.greenF(), c.blueF(), 1.0);
    }
    lut->SetNanColor(0.75, 0.75, 0.75, 1.0);
    lut->Build();
}

bool vtkCellInfo(PostMeshCellType type, int &vtkType, int &needNodes)
{
    switch (type) {
    case PostMeshCellType::Tet4:
        vtkType = VTK_TETRA;
        needNodes = 4;
        return true;
    case PostMeshCellType::Tet10:
        vtkType = VTK_QUADRATIC_TETRA;
        needNodes = 10;
        return true;
    case PostMeshCellType::Hex8:
        vtkType = VTK_HEXAHEDRON;
        needNodes = 8;
        return true;
    case PostMeshCellType::Hex20:
        vtkType = VTK_QUADRATIC_HEXAHEDRON;
        needNodes = 20;
        return true;
    }
    return false;
}

// 剖切管线：启用时用 vtkClipPolyData 裁出半个表面，关闭时恢复原始表面
void applySlicePipeline(vtkPolyDataMapper *mapper, vtkPlane *plane, vtkClipPolyData *clipFilter,
                        vtkPolyData *rawSurface, vtkUnstructuredGrid *grid, bool enabled, int axis,
                        double fraction)
{
    if (!mapper || !plane || !clipFilter || !rawSurface || !grid)
        return;
    if (!enabled) {
        mapper->SetInputData(rawSurface);
        mapper->Modified();
        return;
    }
    double b[6];
    grid->GetBounds(b);
    const int a = std::max(0, std::min(2, axis));
    const double f = std::max(0.0, std::min(1.0, fraction));
    double origin[3] = {0.5 * (b[0] + b[1]), 0.5 * (b[2] + b[3]), 0.5 * (b[4] + b[5])};
    origin[a] = b[2 * a] + f * (b[2 * a + 1] - b[2 * a]);
    double normal[3] = {0.0, 0.0, 0.0};
    normal[a] = 1.0;
    plane->SetOrigin(origin);
    plane->SetNormal(normal);
    clipFilter->SetClipFunction(plane);
    clipFilter->Update();
    mapper->SetInputData(clipFilter->GetOutput());
    mapper->Modified();
}

} // namespace

PVVtkScene::PVVtkScene()
    : d(new Data)
{
    d->renderer = vtkSmartPointer<vtkRenderer>::New();
    d->renderer->SetBackground(0.96, 0.97, 0.99);
    d->renderer->SetBackground2(0.82, 0.86, 0.92);
    d->renderer->GradientBackgroundOn();
}

PVVtkScene::~PVVtkScene() = default;

bool PVVtkScene::build(const PostResultSet &result, const PostMeshData &mesh, StressComponent component,
                       ColorPalette palette, bool autoScale, double minValue, double maxValue,
                       bool showEdges, bool useAutoMeshFallback, QString *error)
{
    d->valid = false;
    d->surfacePoints = 0;
    d->surfaceCells = 0;
    d->mapper = nullptr;
    d->clipPlane = nullptr;
    d->clipFilter = nullptr;
    d->rawSurface = nullptr;
    d->deformedPositions.clear();
    d->meshToResult.clear();
    d->renderer->RemoveAllViewProps();

    if (!result.valid()) {
        if (error)
            *error = QStringLiteral("没有可显示的结果节点");
        return false;
    }

    PostMeshData autoMesh;
    const PostMeshData *useMesh = &mesh;
    if (!mesh.valid()) {
        if (!useAutoMeshFallback || !buildAutoPipeMesh(result.nodes, autoMesh)) {
            if (error)
                *error = QStringLiteral("缺少三维网格：请打开 .msh / .inp 四面体网格文件"
                                        "（结果节点也不构成可自动剖分的结构化直管节点云）");
            return false;
        }
        useMesh = &autoMesh;
    }

    // 1) 结果节点按 node_id 对应网格节点；ID 对不上时按最近坐标回退
    QHash<int, int> resultById;
    resultById.reserve(result.nodes.size());
    for (int i = 0; i < result.nodes.size(); ++i)
        resultById.insert(result.nodes.at(i).nodeId, i);

    const int nMeshNodes = useMesh->nodes.size();
    QVector<double> values(nMeshNodes, std::numeric_limits<double>::quiet_NaN());
    vtkNew<vtkPoints> points; // VTK 9.4: vtkNew available
    points->SetDataTypeToDouble();
    points->SetNumberOfPoints(nMeshNodes);

    double minX = std::numeric_limits<double>::max();
    double maxX = -std::numeric_limits<double>::max();
    double minY = std::numeric_limits<double>::max();
    double maxY = -std::numeric_limits<double>::max();
    double minZ = std::numeric_limits<double>::max();
    double maxZ = -std::numeric_limits<double>::max();
    for (const PostMeshNode &mn : useMesh->nodes) {
        minX = std::min(minX, mn.x); maxX = std::max(maxX, mn.x);
        minY = std::min(minY, mn.y); maxY = std::max(maxY, mn.y);
        minZ = std::min(minZ, mn.z); maxZ = std::max(maxZ, mn.z);
    }
    const double cx = 0.5 * (minX + maxX);
    const double cy = 0.5 * (minY + maxY);
    const double radialSize = std::max(maxX - minX, maxY - minY);
    const double axialSize = maxZ - minZ;
    double radialScale = 1.0;
    if (d->radialExaggeration && axialSize > 4.0 * radialSize && radialSize > 1e-9)
        radialScale = std::min(40.0, std::max(1.0, axialSize / (3.6 * radialSize)));
    d->radialScale = radialScale;

    double vmin = std::numeric_limits<double>::max();
    double vmax = -std::numeric_limits<double>::max();
    int matchedById = 0;
    int matchedByCoord = 0;
    d->deformedPositions.resize(nMeshNodes * 3);
    d->meshToResult.resize(nMeshNodes);
    for (int i = 0; i < nMeshNodes; ++i) {
        const PostMeshNode &mn = useMesh->nodes.at(i);
        double px = cx + (mn.x - cx) * radialScale;
        double py = cy + (mn.y - cy) * radialScale;
        double pz = mn.z;
        int ridx = -1;
        const auto it = resultById.constFind(mn.id);
        if (it != resultById.constEnd()) {
            ridx = it.value();
            ++matchedById;
        } else {
            double bestD2 = std::numeric_limits<double>::max();
            for (int j = 0; j < result.nodes.size(); ++j) {
                const NodeResult &rn = result.nodes.at(j);
                const double dx = rn.x - mn.x;
                const double dy = rn.y - mn.y;
                const double dz = rn.z - mn.z;
                const double d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < bestD2) {
                    bestD2 = d2;
                    ridx = j;
                }
            }
            if (ridx >= 0)
                ++matchedByCoord;
        }
        d->meshToResult[i] = ridx;
        if (ridx >= 0) {
            const NodeResult &rn = result.nodes.at(ridx);
            // 变形放大（warp）：显示坐标叠加 scale × 位移分量；数值/色标仍用原始结果
            if (d->warpEnabled && std::isfinite(d->warpScale) && d->warpScale != 0.0) {
                px += rn.ux * d->warpScale;
                py += rn.uy * d->warpScale;
                pz += rn.uz * d->warpScale;
            }
            const double v = componentValue(rn, component);
            if (std::isfinite(v)) {
                values[i] = v;
                vmin = std::min(vmin, v);
                vmax = std::max(vmax, v);
            }
        }
        d->deformedPositions[i * 3 + 0] = px;
        d->deformedPositions[i * 3 + 1] = py;
        d->deformedPositions[i * 3 + 2] = pz;
        points->SetPoint(i, px, py, pz);
    }
    Q_UNUSED(matchedById);
    Q_UNUSED(matchedByCoord);
    if (!(vmax >= vmin)) {
        if (error)
            *error = QStringLiteral("结果数据没有有效数值");
        return false;
    }

    // 2) 构建 VTK 非结构网格（四面体 / 六面体）
    vtkNew<vtkUnstructuredGrid> grid;
    grid->SetPoints(points);
    for (const PostMeshCell &cell : useMesh->cells) {
        int vtkType = 0;
        int need = 0;
        if (!vtkCellInfo(cell.type, vtkType, need))
            continue;
        if (cell.nodes.size() < need)
            continue;
        vtkNew<vtkIdList> ids;
        ids->SetNumberOfIds(need);
        bool okCell = true;
        for (int k = 0; k < need; ++k) {
            const int idx = cell.nodes.at(k);
            if (idx < 0 || idx >= nMeshNodes) {
                okCell = false;
                break;
            }
            ids->SetId(k, idx);
        }
        if (!okCell)
            continue;
        grid->InsertNextCell(vtkType, ids);
    }
    if (grid->GetNumberOfCells() == 0) {
        if (error)
            *error = QStringLiteral("网格中没有可显示的四面体/六面体单元");
        return false;
    }

    vtkNew<vtkDoubleArray> scalarArray;
    const QByteArray arrayName = componentKey(component).toUtf8();
    scalarArray->SetName(arrayName.constData());
    scalarArray->SetNumberOfComponents(1);
    scalarArray->SetNumberOfTuples(nMeshNodes);
    for (int i = 0; i < nMeshNodes; ++i)
        scalarArray->SetValue(i, std::isfinite(values.at(i)) ? values.at(i) : vmin);
    grid->GetPointData()->SetScalars(scalarArray);

    // 3) 表面提取 + 色表 + 映射
    vtkNew<vtkDataSetSurfaceFilter> surfaceFilter;
    surfaceFilter->SetInputData(grid);
    surfaceFilter->Update();
    vtkSmartPointer<vtkPolyData> surface = surfaceFilter->GetOutput();

    const double rangeMin = autoScale ? vmin : minValue;
    double rangeMax = autoScale ? vmax : maxValue;
    if (rangeMax <= rangeMin)
        rangeMax = rangeMin + std::max(1.0, std::fabs(rangeMin) * 0.01);

    vtkSmartPointer<vtkLookupTable> lut = vtkSmartPointer<vtkLookupTable>::New();
    buildLookupTable(lut, palette, rangeMin, rangeMax);

    vtkSmartPointer<vtkPolyDataMapper> mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    mapper->SetInputData(surface);
    mapper->SetLookupTable(lut);
    mapper->SetScalarRange(rangeMin, rangeMax);
    mapper->SetUseLookupTableScalarRange(true);
    mapper->ScalarVisibilityOn();
    mapper->SetColorModeToMapScalars();
    mapper->SetScalarModeToUsePointData();
    mapper->SelectColorArray(arrayName.constData());

    // 剖切（V2-P1-04）：vtkClipPolyData 裁出半个表面，不改变颜色/色标/探针数值
    vtkSmartPointer<vtkPlane> clipPlane = vtkSmartPointer<vtkPlane>::New();
    vtkSmartPointer<vtkClipPolyData> clipFilter = vtkSmartPointer<vtkClipPolyData>::New();
    clipFilter->SetInputData(surface);
    clipFilter->SetClipFunction(clipPlane);
    d->clipPlane = clipPlane;
    d->clipFilter = clipFilter;
    d->rawSurface = surface;
    d->mapper = mapper;

    vtkNew<vtkActor> actor;
    actor->SetMapper(mapper);
    actor->GetProperty()->SetInterpolationToPhong();
    actor->GetProperty()->SetAmbient(0.25);
    actor->GetProperty()->SetDiffuse(0.8);
    actor->GetProperty()->SetSpecular(0.08);
    actor->GetProperty()->SetEdgeVisibility(showEdges ? 1 : 0);
    actor->GetProperty()->SetEdgeColor(0.18, 0.18, 0.22);

    // 4) 色标
    vtkNew<vtkScalarBarActor> scalarBar;
    scalarBar->SetLookupTable(lut);
    scalarBar->SetTitle(scalarBarTitle(component).toUtf8().constData());
    scalarBar->SetNumberOfLabels(6);
    scalarBar->SetLabelFormat("%.4g");
    scalarBar->GetPositionCoordinate()->SetValue(0.88, 0.09);
    scalarBar->SetWidth(0.10);
    scalarBar->SetHeight(0.74);
    scalarBar->SetVerticalTitleSeparation(10);
    scalarBar->GetTitleTextProperty()->SetColor(0.05, 0.05, 0.08);
    scalarBar->GetLabelTextProperty()->SetColor(0.05, 0.05, 0.08);
    scalarBar->GetTitleTextProperty()->SetFontFamilyToArial();
    scalarBar->GetLabelTextProperty()->SetFontFamilyToArial();
    scalarBar->GetTitleTextProperty()->SetFontSize(15);
    scalarBar->GetLabelTextProperty()->SetFontSize(14);

    // 5) 包围盒
    vtkNew<vtkOutlineFilter> outlineFilter;
    outlineFilter->SetInputData(grid);
    vtkNew<vtkPolyDataMapper> outlineMapper;
    outlineMapper->SetInputConnection(outlineFilter->GetOutputPort());
    vtkNew<vtkActor> outlineActor;
    outlineActor->SetMapper(outlineMapper);
    outlineActor->GetProperty()->SetColor(0.15, 0.15, 0.15);

    d->renderer->AddActor(actor);
    d->renderer->AddActor(outlineActor);
    d->renderer->AddActor2D(scalarBar);

    d->grid = grid;
    d->surface = surface;
    d->lut = lut;
    d->resultSet = result;
    d->component = component;
    d->minValue = rangeMin;
    d->maxValue = rangeMax;
    d->lastMin = vmin;
    d->lastMax = vmax;
    d->surfacePoints = static_cast<int>(surface->GetNumberOfPoints());
    d->surfaceCells = static_cast<int>(surface->GetNumberOfCells());
    applySlicePipeline(d->mapper, d->clipPlane, d->clipFilter, d->rawSurface, d->grid,
                       d->sliceEnabled, d->sliceAxis, d->sliceFraction);
    d->valid = true;
    resetCamera();
    return true;
}

void PVVtkScene::clear()
{
    if (d->renderer)
        d->renderer->RemoveAllViewProps();
    d->valid = false;
    d->surfacePoints = 0;
    d->surfaceCells = 0;
    d->radialScale = 1.0;
    d->mapper = nullptr;
    d->clipPlane = nullptr;
    d->clipFilter = nullptr;
    d->rawSurface = nullptr;
    d->deformedPositions.clear();
    d->meshToResult.clear();
    d->resultSet = PostResultSet();
}

vtkRenderer *PVVtkScene::renderer() const
{
    return d->renderer;
}

bool PVVtkScene::valid() const
{
    return d->valid;
}

double PVVtkScene::scalarMin() const
{
    return d->minValue;
}

double PVVtkScene::scalarMax() const
{
    return d->maxValue;
}

int PVVtkScene::surfacePoints() const
{
    return d->surfacePoints;
}

int PVVtkScene::surfaceCells() const
{
    return d->surfaceCells;
}

void PVVtkScene::setRadialExaggeration(bool on)
{
    d->radialExaggeration = on;
}

bool PVVtkScene::radialExaggeration() const
{
    return d->radialExaggeration;
}

double PVVtkScene::radialScale() const
{
    return d->radialScale;
}

void PVVtkScene::setWarp(bool enabled, double scale)
{
    d->warpEnabled = enabled;
    d->warpScale = std::isfinite(scale) ? scale : 0.0;
}

bool PVVtkScene::warpEnabled() const
{
    return d->warpEnabled;
}

double PVVtkScene::warpScale() const
{
    return d->warpScale;
}

void PVVtkScene::setSlicePlane(bool enabled, int axis, double fraction)
{
    d->sliceEnabled = enabled;
    d->sliceAxis = std::max(0, std::min(2, axis));
    d->sliceFraction = std::isfinite(fraction) ? std::max(0.0, std::min(1.0, fraction)) : 0.5;
    if (!d->mapper || !d->clipPlane || !d->grid)
        return;
    applySlicePipeline(d->mapper, d->clipPlane, d->clipFilter, d->rawSurface, d->grid,
                       d->sliceEnabled, d->sliceAxis, d->sliceFraction);
    if (d->renderer)
        d->renderer->ResetCameraClippingRange();
}

bool PVVtkScene::sliceEnabled() const
{
    return d->sliceEnabled;
}

int PVVtkScene::sliceAxis() const
{
    return d->sliceAxis;
}

double PVVtkScene::sliceFraction() const
{
    return d->sliceFraction;
}

bool PVVtkScene::bounds(double *out6) const
{
    if (!out6 || !d->grid)
        return false;
    d->grid->GetBounds(out6);
    return true;
}

bool PVVtkScene::probeNearest(double x, double y, double z, ProbeResult &out) const
{
    out = ProbeResult();
    if (!d->valid || d->resultSet.nodes.isEmpty() || d->meshToResult.isEmpty()
        || d->deformedPositions.size() != d->meshToResult.size() * 3)
        return false;
    int bestMesh = -1;
    double bestD2 = std::numeric_limits<double>::max();
    for (int i = 0; i < d->meshToResult.size(); ++i) {
        const int ridx = d->meshToResult.at(i);
        if (ridx < 0 || ridx >= d->resultSet.nodes.size())
            continue;
        const double dx = x - d->deformedPositions.at(i * 3 + 0);
        const double dy = y - d->deformedPositions.at(i * 3 + 1);
        const double dz = z - d->deformedPositions.at(i * 3 + 2);
        const double d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < bestD2) {
            bestD2 = d2;
            bestMesh = i;
        }
    }
    if (bestMesh < 0)
        return false;
    const int ridx = d->meshToResult.at(bestMesh);
    const NodeResult &rn = d->resultSet.nodes.at(ridx);
    out.valid = true;
    out.nodeId = rn.nodeId;
    out.meshNodeIndex = bestMesh;
    out.x = rn.x;
    out.y = rn.y;
    out.z = rn.z;
    out.distance = std::sqrt(bestD2);
    out.value = componentValue(rn, d->component);
    out.component = d->component;
    return true;
}

bool PVVtkScene::probeByNodeId(int nodeId, ProbeResult &out) const
{
    out = ProbeResult();
    if (!d->valid || d->resultSet.nodes.isEmpty())
        return false;
    for (int ridx = 0; ridx < d->resultSet.nodes.size(); ++ridx) {
        const NodeResult &rn = d->resultSet.nodes.at(ridx);
        if (rn.nodeId != nodeId)
            continue;
        out.valid = true;
        out.nodeId = rn.nodeId;
        out.x = rn.x;
        out.y = rn.y;
        out.z = rn.z;
        out.value = componentValue(rn, d->component);
        out.component = d->component;
        for (int i = 0; i < d->meshToResult.size(); ++i) {
            if (d->meshToResult.at(i) == ridx) {
                out.meshNodeIndex = i;
                break;
            }
        }
        return true;
    }
    return false;
}

void PVVtkScene::resetCamera(vtkRenderer *ren, int preset)
{
    vtkRenderer *r = ren ? ren : d->renderer.Get();
    if (!r || !d->grid)
        return;
    double b[6];
    d->grid->GetBounds(b);
    const double cx = 0.5 * (b[0] + b[1]);
    const double cy = 0.5 * (b[2] + b[3]);
    const double cz = 0.5 * (b[4] + b[5]);
    const double dx = b[1] - b[0];
    const double dy = b[3] - b[2];
    const double dz = b[5] - b[4];
    const double diag = std::sqrt(dx * dx + dy * dy + dz * dz);
    const double dist = (diag > 0.0) ? diag : 1.0;
    vtkCamera *cam = r->GetActiveCamera();
    cam->SetFocalPoint(cx, cy, cz);
    if (preset == 1) {
        cam->SetPosition(cx, cy, cz + 1.8 * dist);
        cam->SetViewUp(0.0, 1.0, 0.0);
    } else if (preset == 2) {
        cam->SetPosition(cx, cy - 1.8 * dist, cz);
        cam->SetViewUp(0.0, 0.0, 1.0);
    } else {
        cam->SetPosition(cx + 0.85 * dist, cy - 1.05 * dist, cz + 0.55 * dist);
        cam->SetViewUp(0.0, 0.0, 1.0);
    }
    r->ResetCamera();
    r->ResetCameraClippingRange();
}

bool PVVtkScene::saveRenderWindowPng(vtkRenderWindow *window, const QString &path)
{
    if (!window || path.isEmpty())
        return false;
    window->Render();
    vtkNew<vtkWindowToImageFilter> grabber;
    grabber->SetInput(window);
    grabber->SetInputBufferTypeToRGB();
    grabber->ReadFrontBufferOff();
    grabber->ShouldRerenderOn();
    grabber->Update();

    vtkNew<vtkPNGWriter> writer;
    const QByteArray utf8 = path.toUtf8();
    writer->SetFileName(utf8.constData());
    writer->SetInputConnection(grabber->GetOutputPort());
    writer->Write();
    return QFileInfo::exists(path) && QFileInfo(path).size() > 0;
}

QString PVVtkScene::scalarBarTitle(StressComponent component)
{
    switch (component) {
    case StressComponent::SigmaTheta:
        return QStringLiteral("sigma_theta [MPa]");
    case StressComponent::SigmaZ:
        return QStringLiteral("sigma_z [MPa]");
    case StressComponent::Displacement:
        return QStringLiteral("|u| [mm]");
    case StressComponent::Sigma1:
        return QStringLiteral("sigma_1 [MPa]");
    case StressComponent::Sigma2:
        return QStringLiteral("sigma_2 [MPa]");
    case StressComponent::Sigma3:
        return QStringLiteral("sigma_3 [MPa]");
    case StressComponent::Ux:
        return QStringLiteral("u_x [mm]");
    case StressComponent::Uy:
        return QStringLiteral("u_y [mm]");
    case StressComponent::Uz:
        return QStringLiteral("u_z [mm]");
    case StressComponent::RFx:
        return QStringLiteral("RF_x [N]");
    case StressComponent::RFy:
        return QStringLiteral("RF_y [N]");
    case StressComponent::RFz:
        return QStringLiteral("RF_z [N]");
    case StressComponent::SigmaEq:
    default:
        return QStringLiteral("sigma_eq [MPa]");
    }
}

} // namespace PV