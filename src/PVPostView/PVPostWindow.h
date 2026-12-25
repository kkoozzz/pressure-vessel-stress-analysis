#pragma once

#include "PVMesh.h"
#include "PVPostCalc.h"
#include "PVPostTypes.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QTabWidget;

namespace PV {

class PVCurveWidget;
class PVVtkWidget;

// PVPostWindow：基于 FastCAE/VTK 的后处理主窗口（可作为独立演示程序，也可由 PVUI 以嵌入/弹窗方式调用）
//   - 打开 .frd / result_<job>.csv / pressure_<job>.csv，以及三维网格 .msh / .inp（四面体/六面体）
//   - 应力云图（FR-07）：VTK 三维表面云图，分量切换、色带、色标范围可调、视角切换
//   - 路径线性化（FR-08）：σ_m / σ_b
//   - 曲线（FR-09）：挠度沿管轴、压降沿程
//   - 导出 PNG / CSV
class PVPostWindow : public QWidget
{
public:
    explicit PVPostWindow(QWidget *parent = nullptr);

    bool loadResultFile(const QString &path);      // .frd 或 result_<job>.csv
    bool loadMeshFile(const QString &path);        // .msh 或 .inp（四面体/六面体网格）
    bool loadPressureFile(const QString &path);    // pressure_<job>.csv
    void showResult(const PostResultSet &result);
    void setCurrentTab(int index);                 // 0 云图 1 挠度 2 压降 3 线性化
    void setDisplay(int componentIndex, int viewIndex, int paletteIndex); // 预置云图显示设置
    void setHoopStressVisible(bool visible);       // 弯管/三通无局部环向应力时隐藏该分量与汇总
    void setEmbeddedMode(bool embedded);           // 嵌入 PVUI 工作台时隐藏文件栏，只保留结果查看

    const PostResultSet &resultSet() const { return m_result; }
    const PostMeshData &meshData() const { return m_mesh; }
    const QVector<PressureRow> &pressureRows() const { return m_pressureRows; }
    double currentComponentIndex() const;
    double sectionZ() const;

    bool exportContourPng(const QString &path);
    bool exportDeflectionCsv(const QString &path);
    bool exportPressureCsv(const QString &path);
    bool exportLinearizationCsv(const QString &path);

private:
    void buildUi();
    void refreshSummary();
    void refreshContour();
    void refreshDeflection();
    void refreshPressure();
    void refreshLinearization();
    void onContourSettingChanged();
    void pickResultFile();
    void pickMeshFile();
    void pickPressureFile();
    void setStatusMessage(const QString &text);
    QString autoFindMeshFile(const QString &resultPath) const;
    StressComponent currentComponent() const;
    QString defaultJobName() const;

    QWidget *m_topBar = nullptr;
    QLabel *m_fileLabel = nullptr;
    QLabel *m_meshLabel = nullptr;
    QLabel *m_pressureLabel = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QLabel *m_statusLabel = nullptr;

    QComboBox *m_componentCombo = nullptr;
    QComboBox *m_surfaceCombo = nullptr; // 视角：0 等轴测 1 轴向 2 径向
    QComboBox *m_paletteCombo = nullptr;
    QComboBox *m_sectionCombo = nullptr;
    QCheckBox *m_autoScaleCheck = nullptr;
    QCheckBox *m_edgesCheck = nullptr;
    QCheckBox *m_radialExagCheck = nullptr;
    QDoubleSpinBox *m_minSpin = nullptr;
    QDoubleSpinBox *m_maxSpin = nullptr;

    QTabWidget *m_tabs = nullptr;
    PVVtkWidget *m_vtkView = nullptr;
    PVCurveWidget *m_deflection = nullptr;
    PVCurveWidget *m_pressure = nullptr;
    PVCurveWidget *m_linearCurve = nullptr;
    QLabel *m_linearSummary = nullptr;

    PostResultSet m_result;
    PostMeshData m_mesh;
    QString m_meshPath;
    QVector<PressureRow> m_pressureRows;
    QString m_pressurePath;
    bool m_showHoopStress = true;
    bool m_updating = false;
};

} // namespace PV