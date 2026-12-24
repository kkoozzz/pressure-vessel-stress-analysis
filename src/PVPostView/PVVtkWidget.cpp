#include "PVVtkWidget.h"

#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkRenderer.h>

namespace PV {

PVVtkWidget::PVVtkWidget(QWidget *parent)
    : QVTKOpenGLNativeWidget(parent)
{
    setMinimumSize(480, 360);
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

} // namespace PV