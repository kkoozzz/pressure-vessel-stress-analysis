#include "PVVtkWidget.h"

#include <vtkCallbackCommand.h>
#include <vtkCellPicker.h>
#include <vtkCommand.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkNew.h>
#include <vtkRenderer.h>
#include <vtkRenderWindowInteractor.h>

namespace PV {

PVVtkWidget::PVVtkWidget(QWidget *parent)
    : QVTKOpenGLNativeWidget(parent)
{
    setMinimumSize(480, 360);
}

PVVtkWidget::~PVVtkWidget()
{
    if (m_pickCommand) {
        if (vtkRenderWindowInteractor *iren = interactor())
            iren->RemoveObserver(m_pickCommand);
        m_pickCommand->Delete();
        m_pickCommand = nullptr;
    }
}

void PVVtkWidget::ensureRendererAttached()
{
    if (m_attached)
        return;
    if (vtkRenderWindow *win = renderWindow()) {
        win->AddRenderer(m_scene.renderer());
        m_attached = true;
    }
}

bool PVVtkWidget::setScene(const PostResultSet &result, const PostMeshData &mesh, StressComponent component,
                           ColorPalette palette, bool autoScale, double minValue, double maxValue,
                           bool showEdges, QString *error)
{
    ensureRendererAttached();
    const bool ok = m_scene.build(result, mesh, component, palette, autoScale, minValue, maxValue,
                                  showEdges, true, error);
    m_hasScene = ok;
    if (vtkRenderWindow *win = renderWindow()) {
        win->Render();
    }
    return ok;
}

void PVVtkWidget::setRadialExaggeration(bool on)
{
    m_scene.setRadialExaggeration(on);
}

double PVVtkWidget::radialScale() const
{
    return m_scene.radialScale();
}

void PVVtkWidget::clearScene()
{
    m_scene.clear();
    m_hasScene = false;
    if (vtkRenderWindow *win = renderWindow())
        win->Render();
}

bool PVVtkWidget::hasScene() const
{
    return m_hasScene;
}

void PVVtkWidget::resetCamera(int preset)
{
    m_scene.resetCamera(nullptr, preset);
    if (vtkRenderWindow *win = renderWindow())
        win->Render();
}

bool PVVtkWidget::savePng(const QString &path)
{
    if (!m_hasScene)
        return false;
    return PVVtkScene::saveRenderWindowPng(renderWindow(), path);
}

double PVVtkWidget::scalarMin() const
{
    return m_scene.scalarMin();
}

double PVVtkWidget::scalarMax() const
{
    return m_scene.scalarMax();
}

int PVVtkWidget::surfacePoints() const
{
    return m_scene.surfacePoints();
}

int PVVtkWidget::surfaceCells() const
{
    return m_scene.surfaceCells();
}

void PVVtkWidget::setWarp(bool enabled, double scale)
{
    m_scene.setWarp(enabled, scale);
}

void PVVtkWidget::setSlicePlane(bool enabled, int axis, double fraction)
{
    m_scene.setSlicePlane(enabled, axis, fraction);
    if (m_hasScene) {
        if (vtkRenderWindow *win = renderWindow())
            win->Render();
    }
}

void PVVtkWidget::ensureProbeObserver()
{
    if (m_pickCommand)
        return;
    vtkRenderWindowInteractor *iren = interactor();
    if (!iren)
        return;
    m_pickCommand = vtkCallbackCommand::New();
    m_pickCommand->SetClientData(this);
    m_pickCommand->SetCallback(&PVVtkWidget::onLeftButtonPress);
    iren->AddObserver(vtkCommand::LeftButtonPressEvent, m_pickCommand);
}

void PVVtkWidget::onLeftButtonPress(vtkObject *, unsigned long, void *clientData, void *)
{
    auto *self = static_cast<PVVtkWidget *>(clientData);
    if (!self || !self->m_probeMode || !self->m_hasScene)
        return;
    self->handleProbePick();
}

void PVVtkWidget::handleProbePick()
{
    vtkRenderWindowInteractor *iren = interactor();
    if (!iren || !m_scene.renderer())
        return;
    const int *pos = iren->GetEventPosition();
    if (!pos)
        return;
    vtkNew<vtkCellPicker> picker;
    picker->SetTolerance(0.002);
    if (!picker->Pick(pos[0], pos[1], 0.0, m_scene.renderer()))
        return;
    double p[3] = {0.0, 0.0, 0.0};
    picker->GetPickPosition(p);
    ProbeResult pr;
    if (m_scene.probeNearest(p[0], p[1], p[2], pr) && m_probeCallback)
        m_probeCallback(pr);
}

void PVVtkWidget::setProbeMode(bool on)
{
    m_probeMode = on;
    if (on)
        ensureProbeObserver();
}

bool PVVtkWidget::probeMode() const
{
    return m_probeMode;
}

void PVVtkWidget::setProbeCallback(std::function<void(const ProbeResult &)> callback)
{
    m_probeCallback = std::move(callback);
}

bool PVVtkWidget::probeByNodeId(int nodeId, ProbeResult &out) const
{
    return m_scene.probeByNodeId(nodeId, out);
}

} // namespace PV