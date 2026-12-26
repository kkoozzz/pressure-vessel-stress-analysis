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
class QEvent;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QSplitter;
class QTabWidget;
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

// 压力管道应力分析工作台主窗口（2 号：总体设计 / 界面及交互）。
// FastCAE 风格单页工作台：左侧统一参数面板（几何/材料/流体工况同屏），
// 中央三维模型/网格视图，底部结果与求解日志页签，顶部流程工具栏。
// 关键约束：界面不提供“管内压力”输入框；压力只能由流体工况派生，结构侧只用净压 Δp。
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

    // 参数扫描 / 批量导出入口（PVUI --batch <spec.json>，V2-P1-05 / B-023）
    void runBatch(const QString &specPath);

protected:
    // 阻止滚动左侧参数面板时滚轮误改下拉框选项
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void buildUi();
    QWidget *buildGeometryPage();
    QWidget *buildMaterialPage();
    QWidget *buildFluidPage();
    QWidget *buildPreviewPage();
    QWidget *buildHandoffPage();
    QLineEdit *makeEdit(const QString &text, int minWidth = 90);

    void loadDefaults();
    void updateSourceUnit();
    void updateMediumInfo();
    void applyGrade(int index);
    void applyAllowableSource();
    void updateGeometryControls();
    void ensureBranchPositionValid();
    void refreshPreviewView();
    void refreshHandoffView();

    // V1.1 多模块联调（3 号建模/网格 → 4 号 CalculiX → 6 号后处理 → 7 号导出）
    void onBuildMesh();
    void onRefineMesh();
    void onMeshIndependence();
    void onOpenProject();
    bool loadProjectFile(const QString &h5Path);
    void onRunSolver();
    void onSolverFinished(const QJsonObject &result);
    void onSolverFailed(const QString &code, const QString &message);
    void onOpenPost();
    void closePostView();
    void onExport();
    // 报告 v2.0 云图 PNG：优先 VTK 三维云图，离屏不可用时回退二维剖面云图
    bool exportReportContourPng(const QString &path, int componentIndex);
    void appendLog(const QString &line);
    QString ensureWorkDir();
    void updateFlowButtons();

    // B-023 批量导出：按 spec 的 base + scan 组合逐工况 建模→网格→求解→导出
    struct BatchCase {
        QString name;
        QJsonObject params;
    };
    bool applyBatchParams(const QJsonObject &params, QString *error);
    void startNextBatchCase();
    void finishBatchCase(bool solverOk, const QString &errorText);
    void writeBatchSummary();

    // 槽（使用函数指针连接，无需 Q_OBJECT / moc）
    void onReset();
    void onComputePreview();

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
    QCheckBox *m_bendEnabled = nullptr;
    QComboBox *m_bendCount = nullptr;
    QLineEdit *m_bendAngle = nullptr;
    QLineEdit *m_bendRb = nullptr;
    QLineEdit *m_bendSpacing = nullptr;
    QLineEdit *m_bendH = nullptr;
    QLabel *m_geoNote = nullptr;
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
    QLineEdit *m_yield = nullptr;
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
    QLineEdit *m_temperature = nullptr;
    QLineEdit *m_roughness = nullptr;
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
    QLabel *m_cardInValue = nullptr;
    QLabel *m_cardInSub = nullptr;
    QLabel *m_cardOutValue = nullptr;
    QLabel *m_cardOutSub = nullptr;
    QLabel *m_cardDpValue = nullptr;
    QLabel *m_cardDpSub = nullptr;
    QLabel *m_cardFlowValue = nullptr;
    QLabel *m_cardFlowSub = nullptr;

    // 页面 4：求解与结果（V1.1 已接入下游模块；V1.1 增加模型/网格三维预览）
    QTextEdit *m_handoffText = nullptr;
    PVModelView *m_modelView = nullptr;
    QCheckBox *m_exagCheck = nullptr;
    QPushButton *m_openBtn = nullptr;
    QPushButton *m_meshBtn = nullptr;
    QPushButton *m_refineBtn = nullptr;
    QPushButton *m_indepBtn = nullptr;
    QPushButton *m_solveBtn = nullptr;
    QPushButton *m_postBtn = nullptr;
    QPushButton *m_exportBtn = nullptr;
    QPushButton *m_sweepBtn = nullptr;

    // 联调状态
    CalculiXProcess *m_solver = nullptr;
    PVPostWindow *m_postWindow = nullptr;
    QWidget *m_postTab = nullptr;
    QSplitter *m_rightSplit = nullptr;
    QWidget *m_viewportCard = nullptr;
    QLabel *m_viewSubLabel = nullptr;
    QWidget *m_leftPane = nullptr;
    MeshData m_mesh;
    PV::MeshQualityReport m_meshQuality;
    bool m_meshQualityChecked = false;
    int m_meshRefineLevel = 0;
    bool m_meshReady = false;
    bool m_indepPending = false;
    bool m_selfTestIndepStarted = false;
    double m_indepBaseSigma = 0.0;
    double m_indepBaseH = 0.0;
    int m_indepBaseNodes = 0;
    int m_indepBaseElems = 0;
    QString m_indepBaseCsvPath;
    double m_indepBaseValidSigma = 0.0;
    bool m_solverDone = false;
    bool m_solverBusy = false;
    QString m_workDir;
    QString m_lastExportDir;
    QString m_modelInpPath;
    QString m_resultCsvPath;
    QJsonObject m_solverJson;
    FluidBackendResult m_fluidResult;
    QStringList m_pipelineLog;

    // 工作台框架（单页 FastCAE 风格）
    QScrollArea *m_paramScroll = nullptr;
    QTabWidget *m_workspaceTabs = nullptr;
    QLabel *m_banner = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_resetBtn = nullptr;
    QPushButton *m_previewBtn = nullptr;

    FluidPreviewResult m_lastFluid;
    bool m_hasPreview = false;
    bool m_updatingUi = false;
    bool m_paramsDirty = false;

    // 离屏自测状态
    bool m_selfTest = false;
    bool m_selfTestDone = false;
    bool m_selfTestFailed = false;
    QString m_selfTestSummary;

    // V2.0 B-023：参数扫描（批量计算 Q / t / 弯头角度 / Rb 并导出报告）
    bool m_sweepActive = false;
    bool m_sweepCaseFailed = false;
    int m_sweepIndex = 0;
    QString m_sweepParam;
    QString m_sweepOutDir;
    QString m_nextExportDir;
    QVector<double> m_sweepValues;
    QStringList m_sweepRows;
    QString m_sweepBaseQ;
    QString m_sweepBaseT;
    QString m_sweepBaseAngle;
    QString m_sweepBaseRb;
    void onParameterSweep();
    void startNextSweepCase();
    void finishParameterSweep();
    void startSelfTestSweep();

    // B-023 批量导出状态
    bool m_batchMode = false;
    bool m_batchAwaiting = false;
    int m_batchIndex = -1;
    QVector<BatchCase> m_batchCases;
    QString m_batchOutputDir;
    QString m_batchPrefix;
    QString m_batchSpecPath;
    QVector<QStringList> m_batchRows; // batch_summary.csv 数据行（不含表头）
    int m_batchFailedCount = 0;
};

} // namespace PV