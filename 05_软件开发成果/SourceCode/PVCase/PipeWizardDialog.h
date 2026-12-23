#pragma once

#include "CalculiXProcess.h"
#include "PVFluidBridge.h"
#include "PVFluidPreview.h"
#include "PVModelBuilder.h"
#include "PVModelView.h"
#include "PVPostWindow.h"
#include "PVUiTypes.h"
#include "PVValidator.h"

#include <QDialog>
#include <QJsonObject>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTextEdit;

namespace PV {

// 沿程净压预览曲线（界面骨架自绘，6 号正式曲线模块接入后替换）
class PressurePlot : public QWidget
{
public:
    explicit PressurePlot(QWidget *parent = nullptr);
    void setData(double pIn, double pOut, bool hasData);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    double m_pIn = 0.0;
    double m_pOut = 0.0;
    bool m_hasData = false;
};

// 压力管道应力分析向导式主对话框（2 号：总体设计 / 界面及交互）。
// 页面顺序：①管道几何 → ②材料与许用应力 → ③流体工况 → ④压力结果预览 → ⑤求解与结果接口占位。
// 关键约束：界面不提供“管内压力”输入框；压力只能由③流体工况派生，结构侧只用净压 Δp。
class PipeWizardDialog : public QDialog
{
public:
    explicit PipeWizardDialog(QWidget *parent = nullptr);

    // 供 FastCAE 宿主或后续模块读取当前界面状态（接口规范 v1.0）
    PipeGeometry geometryInput() const;
    MaterialInput materialInput() const;
    FluidCaseInput fluidInput() const;
    const FluidPreviewResult &lastFluidResult() const { return m_lastFluid; }

    // 离屏自测入口（PVUI --selftest）：按界面默认参数自动执行 流体→网格→求解→导出
    void runSelfTest();
    bool selfTestFinished() const;
    QString selfTestSummary() const { return m_selfTestSummary; }
    bool selfTestOk() const { return m_selfTest && m_selfTestDone && !m_selfTestFailed; }

private:
    void buildUi();
    QWidget *buildGeometryPage();
    QWidget *buildMaterialPage();
    QWidget *buildFluidPage();
    QWidget *buildPreviewPage();
    QWidget *buildHandoffPage();
    QLineEdit *makeEdit(const QString &text, int minWidth = 150);

    void loadDefaults();
    void updateStepButtons();
    void updateSourceUnit();
    void updateMediumInfo();
    void applyGrade(int index);
    void refreshPreviewView();
    void refreshHandoffView();

    // V1.1 多模块联调（3 号建模/网格 → 4 号 CalculiX → 6 号后处理 → 7 号导出）
    void onBuildMesh();
    void onRunSolver();
    void onSolverFinished(const QJsonObject &result);
    void onSolverFailed(const QString &code, const QString &message);
    void onOpenPost();
    void onExport();
    void appendLog(const QString &line);
    QString ensureWorkDir();
    void updateFlowButtons();

    // 槽（使用函数指针连接，无需 Q_OBJECT / moc）
    void onNext();
    void onPrev();
    void onReset();
    void onComputePreview();
    void onStepClicked(int row);

    // 校验与数据收集（复用 PVValidation；全角数字按 R-004 先归一化）
    bool readField(QLineEdit *edit, const QString &field, const QString &unit,
                   double min, double max, bool minIncl, bool maxIncl,
                   double *out, PV::CheckResult &check);
    bool collectGeometry(PipeGeometry *out, PV::CheckResult &check);
    bool collectMaterial(MaterialInput *out, PV::CheckResult &check);
    bool collectFluid(FluidCaseInput *out, PV::CheckResult &check);
    void markField(QLineEdit *edit, const PV::CheckResult &check, const QString &field);
    bool runPreview(QString *errorSummary, QStringList *warnings);
    bool validateStep(int step, bool showMessage);

    // 页面 0：管道几何（含 Q-09 弯头角度/R_b 与支管字段）
    QLineEdit *m_D = nullptr;
    QLineEdit *m_t = nullptr;
    QLineEdit *m_L = nullptr;
    QLineEdit *m_bendAngle = nullptr;
    QLineEdit *m_bendRb = nullptr;
    QCheckBox *m_hasBranch = nullptr;
    QLineEdit *m_branchDb = nullptr;
    QLineEdit *m_branchTb = nullptr;
    QLineEdit *m_branchLb = nullptr;
    QLineEdit *m_branchZ = nullptr;
    QLabel *m_geoStatus = nullptr;

    // 页面 1：材料与许用应力
    QComboBox *m_grade = nullptr;
    QLineEdit *m_E = nullptr;
    QLineEdit *m_nu = nullptr;
    QLineEdit *m_allow = nullptr;
    QComboBox *m_allowSource = nullptr;
    QLabel *m_matStatus = nullptr;

    // 页面 2：流体工况
    QLineEdit *m_pExt = nullptr;
    QComboBox *m_sourceType = nullptr;
    QLineEdit *m_sourceValue = nullptr;
    QLabel *m_sourceUnit = nullptr;
    QComboBox *m_medium = nullptr;
    QLabel *m_mediumInfo = nullptr;
    QLineEdit *m_Q = nullptr;
    QLineEdit *m_elbowCount = nullptr;
    QLineEdit *m_elbowZeta = nullptr;
    QLineEdit *m_otherZeta = nullptr;
    QLineEdit *m_dz = nullptr;
    QLabel *m_fluidStatus = nullptr;
    QString m_mediumName = QStringLiteral("水");
    double m_rho = 998.0;
    double m_mu = 1.0e-3;
    double m_pvKPa = 2.34;

    // 页面 3：压力结果预览
    QTextEdit *m_previewText = nullptr;
    PressurePlot *m_plot = nullptr;

    // 页面 4：求解与结果（V1.1 已接入下游模块；V1.1 增加模型/网格三维预览）
    QTextEdit *m_handoffText = nullptr;
    PVModelView *m_modelView = nullptr;
    QCheckBox *m_exagCheck = nullptr;
    QPushButton *m_meshBtn = nullptr;
    QPushButton *m_solveBtn = nullptr;
    QPushButton *m_postBtn = nullptr;
    QPushButton *m_exportBtn = nullptr;

    // 联调状态
    CalculiXProcess *m_solver = nullptr;
    PVPostWindow *m_postWindow = nullptr;
    QDialog *m_postDialog = nullptr;
    MeshData m_mesh;
    bool m_meshReady = false;
    bool m_solverDone = false;
    bool m_solverBusy = false;
    QString m_workDir;
    QString m_modelInpPath;
    QString m_resultCsvPath;
    QJsonObject m_solverJson;
    FluidBackendResult m_fluidResult;
    QStringList m_pipelineLog;

    // 框架与导航
    QListWidget *m_steps = nullptr;
    QStackedWidget *m_stack = nullptr;
    QLabel *m_banner = nullptr;
    QPushButton *m_prevBtn = nullptr;
    QPushButton *m_nextBtn = nullptr;
    QPushButton *m_previewBtn = nullptr;
    QPushButton *m_resetBtn = nullptr;
    QPushButton *m_closeBtn = nullptr;

    FluidPreviewResult m_lastFluid;
    bool m_hasPreview = false;
    bool m_updatingUi = false;

    // 离屏自测状态
    bool m_selfTest = false;
    bool m_selfTestDone = false;
    bool m_selfTestFailed = false;
    QString m_selfTestSummary;
};

} // namespace PV