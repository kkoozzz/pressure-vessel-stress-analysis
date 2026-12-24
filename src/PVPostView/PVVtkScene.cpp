#include "PVVtkScene.h"

#include <QColor>
#include <QFileInfo>
#include <QHash>

#include <vtkActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCellType.h>
#include <vtkDataSetSurfaceFilter.h>
#include <vtkDoubleArray.h>
#include <vtkIdList.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include <vtkOutlineFilter.h>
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
    double minValue = 0.0;
    double maxValue = 0.0;
    double lastMin = 0.0;
    double lastMax = 0.0;
    int surfacePoints = 0;
    int surfaceCells = 0;
    bool valid = false;
    bool radialExaggeration = true;
    double radialScale = 1.0;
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
    for (int i = 0; i < nMeshNodes; ++i) {
        const PostMeshNode &mn = useMesh->nodes.at(i);
        points->SetPoint(i, cx + (mn.x - cx) * radialScale, cy + (mn.y - cy) * radialScale, mn.z);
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
        if (ridx >= 0) {
            const double v = componentValue(result.nodes.at(ridx), component);
            if (std::isfinite(v)) {
                values[i] = v;
                vmin = std::min(vmin, v);
                vmax = std::max(vmax, v);
            }
        }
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

    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(surface);
    mapper->SetLookupTable(lut);
    mapper->SetScalarRange(rangeMin, rangeMax);
    mapper->SetUseLookupTableScalarRange(true);
    mapper->ScalarVisibilityOn();
    mapper->SetColorModeToMapScalars();
    mapper->SetScalarModeToUsePointData();
    mapper->SelectColorArray(arrayName.constData());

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
    d->minValue = rangeMin;
    d->maxValue = rangeMax;
    d->lastMin = vmin;
    d->lastMax = vmax;
    d->surfacePoints = static_cast<int>(surface->GetNumberOfPoints());
    d->surfaceCells = static_cast<int>(surface->GetNumberOfCells());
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
    case StressComponent::SigmaEq:
    default:
        return QStringLiteral("sigma_eq [MPa]");
    }
}

} // namespace PV