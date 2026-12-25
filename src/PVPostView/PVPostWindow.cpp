#include "PVPostWindow.h"

#include "PVCurveWidget.h"
#include "PVFrdReader.h"
#include "PVVtkWidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace PV {

PVPostWindow::PVPostWindow(QWidget *parent)
    : QWidget(parent)
{
    setWindowTitle(QStringLiteral("FastCAE-PVPostView — 压力管道应力后处理（VTK）"));
    buildUi();
}

void PVPostWindow::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 6, 8, 4);
    root->setSpacing(4);

    // 顶部：结果 / 网格 / 压力 文件选择
    m_topBar = new QWidget();
    auto *topBar = new QVBoxLayout(m_topBar);
    topBar->setContentsMargins(0, 0, 0, 0);
    topBar->setSpacing(4);
    auto *row1 = new QHBoxLayout();
    auto *openResultBtn = new QPushButton(QStringLiteral("打开结果文件 (.frd / result_<job>.csv)"));
    openResultBtn->setObjectName(QStringLiteral("btnOpenResult"));
    m_fileLabel = new QLabel(QStringLiteral("未加载结果文件"));
    m_fileLabel->setStyleSheet(QStringLiteral("color:#444;"));
    row1->addWidget(openResultBtn);
    row1->addWidget(m_fileLabel, 1);
    topBar->addLayout(row1);

    auto *row2 = new QHBoxLayout();
    auto *openMeshBtn = new QPushButton(QStringLiteral("打开网格文件 (.msh / .inp 四面体)"));
    openMeshBtn->setObjectName(QStringLiteral("btnOpenMesh"));
    m_meshLabel = new QLabel(QStringLiteral("未加载网格（无网格时自动生成直管四面体显示网格）"));
    m_meshLabel->setStyleSheet(QStringLiteral("color:#444;"));
    auto *openPressureBtn = new QPushButton(QStringLiteral("打开压力结果 (pressure_<job>.csv)"));
    openPressureBtn->setObjectName(QStringLiteral("btnOpenPressure"));
    m_pressureLabel = new QLabel(QStringLiteral("未加载压力结果"));
    m_pressureLabel->setStyleSheet(QStringLiteral("color:#444;"));
    row2->addWidget(openMeshBtn);
    row2->addWidget(m_meshLabel, 2);
    row2->addWidget(openPressureBtn);
    row2->addWidget(m_pressureLabel, 1);
    topBar->addLayout(row2);
    root->addWidget(m_topBar);

    // 结果摘要
    m_summaryLabel = new QLabel(QStringLiteral("请打开结果文件"));
    QFont summaryFont = m_summaryLabel->font();
    summaryFont.setBold(true);
    m_summaryLabel->setFont(summaryFont);
    m_summaryLabel->setStyleSheet(QStringLiteral("color:#123; padding:2px;"));
    root->addWidget(m_summaryLabel);

    // 主体：左侧控制面板 + 右侧标签页
    auto *body = new QHBoxLayout();
    auto *left = new QVBoxLayout();
    left->setSpacing(6);

    // ---- 显示设置 ----
    auto *displayGroup = new QGroupBox(QStringLiteral("显示设置（VTK 三维云图）"));
    auto *displayForm = new QFormLayout(displayGroup);
    displayForm->setContentsMargins(10, 8, 10, 8);
    displayForm->setHorizontalSpacing(10);
    displayForm->setVerticalSpacing(5);
    displayForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    displayForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_componentCombo = new QComboBox();
    m_componentCombo->addItem(QStringLiteral("等效应力 σ_eq"), int(StressComponent::SigmaEq));
    m_componentCombo->addItem(QStringLiteral("环向应力 σ_θ"), int(StressComponent::SigmaTheta));
    m_componentCombo->addItem(QStringLiteral("轴向应力 σ_z"), int(StressComponent::SigmaZ));
    m_componentCombo->addItem(QStringLiteral("合位移 |u|"), int(StressComponent::Displacement));
    m_surfaceCombo = new QComboBox();
    m_surfaceCombo->addItems({QStringLiteral("等轴测视角"), QStringLiteral("轴向俯视"),
                              QStringLiteral("径向侧视")});
    m_paletteCombo = new QComboBox();
    m_paletteCombo->addItems({QStringLiteral("彩虹 (蓝→红)"), QStringLiteral("蓝–白–红"),
                              QStringLiteral("灰度")});
    m_autoScaleCheck = new QCheckBox(QStringLiteral("自动色标"));
    m_autoScaleCheck->setChecked(true);
    m_edgesCheck = new QCheckBox(QStringLiteral("显示网格边线"));
    m_radialExagCheck = new QCheckBox(QStringLiteral("径向放大显示（长管清晰）"));
    m_radialExagCheck->setChecked(true);
    m_radialExagCheck->setToolTip(QStringLiteral("仅显示缩放：长径比大的直管按管径自适应放大径向尺寸，应力数值与网格数据不变；取消勾选恢复 1:1 真实比例"));
    for (QComboBox *combo : {m_componentCombo, m_surfaceCombo, m_paletteCombo}) {
        combo->setMinimumHeight(28);
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    for (QCheckBox *box : {m_autoScaleCheck, m_edgesCheck, m_radialExagCheck})
        box->setMinimumHeight(22);
    m_minSpin = new QDoubleSpinBox();
    m_maxSpin = new QDoubleSpinBox();
    for (QDoubleSpinBox *spin : {m_minSpin, m_maxSpin}) {
        spin->setMinimumHeight(24);
        spin->setRange(-1e9, 1e9);
        spin->setDecimals(4);
        spin->setSingleStep(1.0);
    }
    displayForm->addRow(QStringLiteral("分量"), m_componentCombo);
    displayForm->addRow(QStringLiteral("视角"), m_surfaceCombo);
    displayForm->addRow(QStringLiteral("色带"), m_paletteCombo);
    displayForm->addRow(QString(), m_autoScaleCheck);
    displayForm->addRow(QString(), m_edgesCheck);
    displayForm->addRow(QString(), m_radialExagCheck);
    displayForm->addRow(QStringLiteral("色标下限"), m_minSpin);
    displayForm->addRow(QStringLiteral("色标上限"), m_maxSpin);
    left->addWidget(displayGroup);

    // ---- 路径线性化 ----
    auto *linearGroup = new QGroupBox(QStringLiteral("路径线性化 (FR-08)"));
    auto *linearForm = new QFormLayout(linearGroup);
    linearForm->setContentsMargins(10, 8, 10, 8);
    linearForm->setVerticalSpacing(7);
    m_sectionCombo = new QComboBox();
    m_sectionCombo->setObjectName(QStringLiteral("comboSection"));
    m_sectionCombo->setMinimumHeight(30);
    m_sectionCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    linearForm->addRow(QStringLiteral("截面 z"), m_sectionCombo);
    left->addWidget(linearGroup);

    // ---- 导出 ----
    auto *exportGroup = new QGroupBox(QStringLiteral("导出"));
    auto *exportLayout = new QGridLayout(exportGroup);
    exportLayout->setContentsMargins(10, 8, 10, 8);
    exportLayout->setHorizontalSpacing(6);
    exportLayout->setVerticalSpacing(4);
    auto *btnResetView = new QPushButton(QStringLiteral("重置三维视角"));
    auto *btnPng = new QPushButton(QStringLiteral("导出当前三维云图 PNG"));
    auto *btnDefl = new QPushButton(QStringLiteral("导出挠度曲线 CSV"));
    auto *btnPress = new QPushButton(QStringLiteral("导出压降曲线 CSV"));
    auto *btnLinear = new QPushButton(QStringLiteral("导出线性化 CSV"));
    for (QPushButton *b : {btnResetView, btnPng, btnDefl, btnPress, btnLinear})
        b->setMinimumHeight(26);
    exportLayout->addWidget(btnResetView, 0, 0);
    exportLayout->addWidget(btnPng, 0, 1);
    exportLayout->addWidget(btnDefl, 1, 0);
    exportLayout->addWidget(btnPress, 1, 1);
    exportLayout->addWidget(btnLinear, 2, 0, 1, 2);
    exportLayout->setColumnStretch(0, 1);
    exportLayout->setColumnStretch(1, 1);
    left->addWidget(exportGroup);
    left->addStretch(1);

    // 左侧控制区放进独立滚动容器：窗口足够高时完整铺开不出现滚动条，
    // 窗口较矮时只滚动左侧控件，控件绝不互相挤压重叠，也不影响右侧三维云图铺满。
    auto *leftWidget = new QWidget();
    leftWidget->setLayout(left);
    leftWidget->setMinimumWidth(330);
    // 云图页签内收紧分组框标题/内边距，常规 1920×1080 窗口下无需滚动即可看到全部导出按钮
    leftWidget->setStyleSheet(QStringLiteral("QGroupBox{margin-top:10px; padding:6px 8px 6px 8px;} QGroupBox::title{top:1px;} QLabel{color:#263241;}"));
    auto *leftScroll = new QScrollArea();
    leftScroll->setWidgetResizable(true);
    leftScroll->setFrameShape(QFrame::NoFrame);
    leftScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    leftScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    leftScroll->setFixedWidth(374);
    leftScroll->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    leftScroll->setStyleSheet(QStringLiteral("QScrollArea{background:transparent;}"));
    leftScroll->setWidget(leftWidget);
    body->addWidget(leftScroll);

    // ---- 右侧标签页 ----
    m_tabs = new QTabWidget();
    m_vtkView = new PVVtkWidget();
    m_deflection = new PVCurveWidget();
    m_pressure = new PVCurveWidget();
    m_linearCurve = new PVCurveWidget();
    m_linearSummary = new QLabel(QStringLiteral("未加载结果"));
    m_linearSummary->setWordWrap(true);
    m_linearSummary->setStyleSheet(QStringLiteral("color:#123; padding:4px;"));

    m_tabs->addTab(m_vtkView, QStringLiteral("三维云图 (FR-07 / VTK)"));
    m_tabs->addTab(m_deflection, QStringLiteral("挠度沿管轴 (FR-09)"));
    m_tabs->addTab(m_pressure, QStringLiteral("压降沿程 (FR-09)"));
    auto *linearPage = new QWidget();
    auto *linearPageLayout = new QVBoxLayout(linearPage);
    linearPageLayout->setContentsMargins(0, 0, 0, 0);
    linearPageLayout->addWidget(m_linearSummary);
    linearPageLayout->addWidget(m_linearCurve, 1);
    m_tabs->addTab(linearPage, QStringLiteral("路径线性化 (FR-08)"));
    body->addWidget(m_tabs, 1);
    root->addLayout(body, 1);

    m_statusLabel = new QLabel(QStringLiteral("就绪"));
    m_statusLabel->setStyleSheet(QStringLiteral("color:#666;"));
    root->addWidget(m_statusLabel);

    // ---- 信号连接 ----
    connect(openResultBtn, &QPushButton::clicked, this, [this]() { pickResultFile(); });
    connect(openMeshBtn, &QPushButton::clicked, this, [this]() { pickMeshFile(); });
    connect(openPressureBtn, &QPushButton::clicked, this, [this]() { pickPressureFile(); });
    connect(m_componentCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { onContourSettingChanged(); });
    connect(m_surfaceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int idx) {
                if (!m_updating && m_vtkView)
                    m_vtkView->resetCamera(idx);
            });
    connect(m_paletteCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { onContourSettingChanged(); });
    connect(m_autoScaleCheck, &QCheckBox::toggled, this, [this](bool) { onContourSettingChanged(); });
    connect(m_edgesCheck, &QCheckBox::toggled, this, [this](bool) { onContourSettingChanged(); });
    connect(m_radialExagCheck, &QCheckBox::toggled, this, [this](bool) { onContourSettingChanged(); });
    connect(m_minSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double) { onContourSettingChanged(); });
    connect(m_maxSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double) { onContourSettingChanged(); });
    connect(m_sectionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { refreshLinearization(); });

    connect(btnResetView, &QPushButton::clicked, this, [this]() {
        if (m_vtkView)
            m_vtkView->resetCamera(m_surfaceCombo ? m_surfaceCombo->currentIndex() : 0);
    });
    connect(btnPng, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("导出三维云图 PNG"),
            QStringLiteral("%1_%2_contour3d.png").arg(defaultJobName(), componentKey(currentComponent())),
            QStringLiteral("PNG 图片 (*.png)"));
        if (!path.isEmpty()) {
            setStatusMessage(exportContourPng(path) ? QStringLiteral("已导出云图：%1").arg(path)
                                                    : QStringLiteral("导出失败：%1").arg(path));
        }
    });
    connect(btnDefl, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("导出挠度曲线 CSV"),
            QStringLiteral("%1_deflection.csv").arg(defaultJobName()),
            QStringLiteral("CSV 文件 (*.csv)"));
        if (!path.isEmpty()) {
            setStatusMessage(exportDeflectionCsv(path) ? QStringLiteral("已导出挠度曲线：%1").arg(path)
                                                       : QStringLiteral("导出失败：%1").arg(path));
        }
    });
    connect(btnPress, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("导出压降曲线 CSV"),
            QStringLiteral("%1_pressure_drop.csv").arg(defaultJobName()),
            QStringLiteral("CSV 文件 (*.csv)"));
        if (!path.isEmpty()) {
            setStatusMessage(exportPressureCsv(path) ? QStringLiteral("已导出压降曲线：%1").arg(path)
                                                     : QStringLiteral("导出失败（未加载压力结果或写入失败）"));
        }
    });
    connect(btnLinear, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("导出线性化 CSV"),
            QStringLiteral("%1_path_main.csv").arg(defaultJobName()),
            QStringLiteral("CSV 文件 (*.csv)"));
        if (!path.isEmpty()) {
            setStatusMessage(exportLinearizationCsv(path) ? QStringLiteral("已导出线性化：%1").arg(path)
                                                          : QStringLiteral("导出失败（无有效线性化结果）"));
        }
    });
}

void PVPostWindow::setCurrentTab(int index)
{
    if (m_tabs && index >= 0 && index < m_tabs->count())
        m_tabs->setCurrentIndex(index);
}

void PVPostWindow::setEmbeddedMode(bool embedded)
{
    if (m_topBar)
        m_topBar->setVisible(!embedded);
    if (embedded)
        setWindowTitle(QStringLiteral("PVPostView — 应力云图"));
}

void PVPostWindow::setDisplay(int componentIndex, int viewIndex, int paletteIndex)
{
    m_updating = true;
    if (m_componentCombo) {
        const int item = m_componentCombo->findData(componentIndex);
        if (item >= 0)
            m_componentCombo->setCurrentIndex(item);
    }
    if (m_surfaceCombo && viewIndex >= 0 && viewIndex < m_surfaceCombo->count())
        m_surfaceCombo->setCurrentIndex(viewIndex);
    if (m_paletteCombo && paletteIndex >= 0 && paletteIndex < m_paletteCombo->count())
        m_paletteCombo->setCurrentIndex(paletteIndex);
    m_updating = false;
    onContourSettingChanged();
}

void PVPostWindow::setHoopStressVisible(bool visible)
{
    if (!m_componentCombo || m_showHoopStress == visible)
        return;
    const int keep = m_componentCombo->currentData().toInt();
    m_showHoopStress = visible;
    const QSignalBlocker blocker(m_componentCombo);
    m_componentCombo->clear();
    m_componentCombo->addItem(QStringLiteral("等效应力 σ_eq"), int(StressComponent::SigmaEq));
    if (visible)
        m_componentCombo->addItem(QStringLiteral("环向应力 σ_θ"), int(StressComponent::SigmaTheta));
    m_componentCombo->addItem(QStringLiteral("轴向应力 σ_z"), int(StressComponent::SigmaZ));
    m_componentCombo->addItem(QStringLiteral("合位移 |u|"), int(StressComponent::Displacement));
    int item = m_componentCombo->findData(keep);
    if (item < 0)
        item = m_componentCombo->findData(int(StressComponent::SigmaEq));
    m_componentCombo->setCurrentIndex(std::max(0, item));
    m_updating = false;
    onContourSettingChanged();
}

StressComponent PVPostWindow::currentComponent() const
{
    return static_cast<StressComponent>(m_componentCombo->currentData().toInt());
}

double PVPostWindow::currentComponentIndex() const
{
    return double(m_componentCombo->currentData().toInt());
}

double PVPostWindow::sectionZ() const
{
    return m_sectionCombo->currentData().toDouble();
}

QString PVPostWindow::defaultJobName() const
{
    return m_result.jobName.isEmpty() ? QStringLiteral("job") : m_result.jobName;
}

void PVPostWindow::setStatusMessage(const QString &text)
{
    if (m_statusLabel)
        m_statusLabel->setText(text);
}

void PVPostWindow::pickResultFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开结果文件"), QString(),
        QStringLiteral("结果文件 (*.frd *.csv);;CalculiX FRD (*.frd);;结果 CSV (*.csv);;所有文件 (*)"));
    if (!path.isEmpty())
        loadResultFile(path);
}

void PVPostWindow::pickMeshFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开三维网格文件"), QString(),
        QStringLiteral("网格文件 (*.msh *.inp);;Gmsh 网格 (*.msh);;CalculiX INP (*.inp);;所有文件 (*)"));
    if (!path.isEmpty())
        loadMeshFile(path);
}

void PVPostWindow::pickPressureFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开压力结果文件"), QString(),
        QStringLiteral("压力 CSV (pressure_*.csv);;CSV 文件 (*.csv);;所有文件 (*)"));
    if (!path.isEmpty())
        loadPressureFile(path);
}

QString PVPostWindow::autoFindMeshFile(const QString &resultPath) const
{
    if (resultPath.isEmpty())
        return QString();
    const QFileInfo info(resultPath);
    const QString dir = info.absolutePath();
    QString job = info.completeBaseName();
    if (job.startsWith(QLatin1String("result_")))
        job = job.mid(7);
    const QStringList candidates{
        QStringLiteral("%1_tet.msh").arg(job), QStringLiteral("%1.msh").arg(job),
        QStringLiteral("mesh_%1.msh").arg(job), QStringLiteral("%1_tet.inp").arg(job),
        QStringLiteral("%1.inp").arg(job), QStringLiteral("mesh_%1.inp").arg(job)};
    for (const QString &name : candidates) {
        const QString p = QDir(dir).filePath(name);
        if (QFileInfo::exists(p))
            return p;
    }
    return QString();
}

bool PVPostWindow::loadMeshFile(const QString &path)
{
    PostMeshData mesh;
    const PostStatus st = readMeshFile(path, mesh);
    if (!st.ok()) {
        setStatusMessage(st.message);
        if (isVisible() || parentWidget() != nullptr) {
            QMessageBox::warning(this, QStringLiteral("网格文件错误"),
                                 QStringLiteral("[%1] %2\n%3")
                                     .arg(postErrorCode(st.error), postErrorMessage(st.error), st.message));
        }
        return false;
    }
    m_mesh = mesh;
    m_meshPath = path;
    m_meshLabel->setText(QStringLiteral("%1（%2 节点 / %3 单元，四面体 %4）")
                             .arg(QFileInfo(path).fileName())
                             .arg(mesh.nodes.size())
                             .arg(mesh.cells.size())
                             .arg(mesh.tetraCount()));
    refreshContour();
    setStatusMessage(QStringLiteral("已加载网格：%1（%2 节点 / %3 单元）")
                         .arg(QFileInfo(path).fileName())
                         .arg(mesh.nodes.size())
                         .arg(mesh.cells.size()));
    return true;
}

bool PVPostWindow::loadPressureFile(const QString &path)
{
    QVector<PressureRow> rows;
    const PostStatus st = readPressureCsv(path, rows);
    if (!st.ok()) {
        setStatusMessage(st.message);
        if (isVisible() || parentWidget() != nullptr) {
            QMessageBox::warning(this, QStringLiteral("压力结果文件错误"), st.message);
        }
        return false;
    }
    m_pressureRows = rows;
    m_pressurePath = path;
    m_pressureLabel->setText(QStringLiteral("%1（%2 段）")
                                 .arg(QFileInfo(path).fileName())
                                 .arg(rows.size()));
    refreshPressure();
    setStatusMessage(QStringLiteral("已加载压力结果：%1").arg(QFileInfo(path).fileName()));
    return true;
}

bool PVPostWindow::loadResultFile(const QString &path)
{
    PostResultSet rs;
    const PostStatus st = readResultFile(path, rs);
    if (!st.ok()) {
        setStatusMessage(st.message);
        if (isVisible() || parentWidget() != nullptr) {
            QMessageBox::warning(this, QStringLiteral("结果文件错误"),
                                 QStringLiteral("[%1] %2\n%3")
                                     .arg(postErrorCode(st.error), postErrorMessage(st.error),
                                          st.message));
        }
        return false;
    }
    showResult(rs);
    setStatusMessage(QStringLiteral("已加载结果：%1（%2 个节点）")
                         .arg(QFileInfo(path).fileName())
                         .arg(rs.nodes.size()));
    return true;
}

void PVPostWindow::showResult(const PostResultSet &result)
{
    m_result = result;
    m_fileLabel->setText(QStringLiteral("%1（%2 节点）")
                             .arg(QFileInfo(result.sourcePath).fileName())
                             .arg(result.nodes.size()));

    // 自动查找同名四面体网格（<job>_tet.msh / <job>.msh / <job>.inp 等）；找不到则自动剖分直管四面体网格
    m_mesh = PostMeshData();
    m_meshPath.clear();
    const QString found = autoFindMeshFile(result.sourcePath);
    bool meshLoaded = false;
    if (!found.isEmpty()) {
        PostMeshData mesh;
        if (readMeshFile(found, mesh).ok()) {
            m_mesh = mesh;
            m_meshPath = found;
            meshLoaded = true;
        }
    }
    if (!meshLoaded && buildAutoPipeMesh(result.nodes, m_mesh)) {
        m_meshPath = QStringLiteral("(自动直管四面体网格)");
        meshLoaded = true;
    }
    if (meshLoaded) {
        m_meshLabel->setText(QStringLiteral("%1（%2 节点 / %3 单元，四面体 %4）")
                                 .arg(m_meshPath == QStringLiteral("(自动直管四面体网格)")
                                          ? m_meshPath
                                          : QFileInfo(m_meshPath).fileName())
                                 .arg(m_mesh.nodes.size())
                                 .arg(m_mesh.cells.size())
                                 .arg(m_mesh.tetraCount()));
    } else {
        m_meshLabel->setText(QStringLiteral("未找到三维网格：请打开 .msh / .inp 四面体网格文件"));
    }

    refreshSummary();

    // 截面下拉框（默认取中截面）
    m_updating = true;
    m_sectionCombo->clear();
    const QVector<double> zValues = sectionZValues(result.nodes);
    for (double z : zValues)
        m_sectionCombo->addItem(QStringLiteral("z = %1 mm").arg(z, 0, 'f', 1), z);
    int midIndex = zValues.isEmpty() ? -1 : (zValues.size() - 1) / 2;
    if (midIndex >= 0)
        m_sectionCombo->setCurrentIndex(midIndex);
    m_updating = false;

    refreshContour();
    refreshDeflection();
    refreshPressure();
    refreshLinearization();
}

void PVPostWindow::refreshSummary()
{
    if (!m_result.valid()) {
        m_summaryLabel->setText(QStringLiteral("请打开结果文件"));
        return;
    }
    if (m_showHoopStress) {
        m_summaryLabel->setText(
            QStringLiteral("最大等效应力 σ_eq = %1 MPa　|　最大环向应力 σ_θ = %2 MPa　|　"
                           "最大轴向应力 σ_z = %3 MPa　|　最大合位移 |u| = %4 mm")
                .arg(m_result.maxSigmaEq, 0, 'f', 3)
                .arg(m_result.maxSigmaTheta, 0, 'f', 3)
                .arg(m_result.maxSigmaZ, 0, 'f', 3)
                .arg(m_result.maxDisplacement, 0, 'f', 4));
    } else {
        m_summaryLabel->setText(
            QStringLiteral("最大等效应力 σ_eq = %1 MPa　|　最大轴向应力 σ_z = %2 MPa　|　"
                           "最大合位移 |u| = %3 mm")
                .arg(m_result.maxSigmaEq, 0, 'f', 3)
                .arg(m_result.maxSigmaZ, 0, 'f', 3)
                .arg(m_result.maxDisplacement, 0, 'f', 4));
    }
}

void PVPostWindow::onContourSettingChanged()
{
    if (m_updating)
        return;
    refreshContour();
    refreshLinearization();
}

void PVPostWindow::refreshContour()
{
    if (!m_vtkView)
        return;
    if (!m_result.valid()) {
        m_vtkView->clearScene();
        return;
    }
    const StressComponent comp = currentComponent();
    const ColorPalette palette = static_cast<ColorPalette>(std::max(0, m_paletteCombo->currentIndex()));
    const bool autoScale = m_autoScaleCheck->isChecked();
    const bool showEdges = m_edgesCheck->isChecked();
    m_vtkView->setRadialExaggeration(!m_radialExagCheck || m_radialExagCheck->isChecked());

    QString err;
    const bool ok = m_vtkView->setScene(
        m_result, m_mesh, comp, palette, autoScale,
        autoScale ? 0.0 : m_minSpin->value(), autoScale ? 1.0 : m_maxSpin->value(),
        showEdges, &err);
    if (!ok) {
        setStatusMessage(QStringLiteral("三维云图构建失败：%1").arg(err));
        return;
    }

    if (autoScale) {
        m_updating = true;
        const double lo = m_vtkView->scalarMin();
        const double hi = m_vtkView->scalarMax();
        m_minSpin->setValue(lo);
        m_maxSpin->setValue(hi);
        const double step = std::max(1e-4, (hi - lo) / 20.0);
        m_minSpin->setSingleStep(step);
        m_maxSpin->setSingleStep(step);
        m_updating = false;
    }
    m_vtkView->resetCamera(std::max(0, m_surfaceCombo->currentIndex()));
    const double rs = m_vtkView->radialScale();
    const QString radialNote = rs > 1.0001
            ? QStringLiteral("，径向示意放大 ×%1（仅显示）").arg(rs, 0, 'f', 1)
            : QStringLiteral("，真实比例 1:1");
    setStatusMessage(QStringLiteral("VTK 三维表面云图：%1 个显示面节点 / %2 个显示面单元，色标 [%3, %4] %5%6")
                         .arg(m_vtkView->surfacePoints())
                         .arg(m_vtkView->surfaceCells())
                         .arg(m_vtkView->scalarMin(), 0, 'g', 6)
                         .arg(m_vtkView->scalarMax(), 0, 'g', 6)
                         .arg(componentUnit(comp))
                         .arg(radialNote));
}

void PVPostWindow::refreshDeflection()
{
    m_deflection->clear();
    m_deflection->setTitle(QStringLiteral("挠度沿管轴分布（各截面最大合位移 |u|）"));
    m_deflection->setAxisLabels(QStringLiteral("轴向 z (mm)"), QStringLiteral("|u| (mm)"));
    if (m_result.valid()) {
        m_deflection->addSeries(QStringLiteral("|u| max"), deflectionAlongAxis(m_result.nodes),
                                QColor(0, 110, 200));
    }
}

void PVPostWindow::refreshPressure()
{
    m_pressure->clear();
    m_pressure->setTitle(QStringLiteral("压降沿程曲线（pressure_<job>.csv）"));
    m_pressure->setAxisLabels(QStringLiteral("沿程位置 x (m)"), QStringLiteral("净压 dp (MPa)"));
    if (!m_pressureRows.isEmpty()) {
        const PressureCurve curve = pressureCurves(m_pressureRows);
        m_pressure->addSeries(QStringLiteral("净压 dp_MPa"), curve.dpPoints, QColor(200, 60, 0));
    }
}

void PVPostWindow::refreshLinearization()
{
    m_linearCurve->clear();
    m_linearCurve->setTitle(QStringLiteral("沿壁厚应力分布"));
    if (!m_result.valid() || m_sectionCombo->count() == 0) {
        m_linearSummary->setText(QStringLiteral("未加载结果"));
        return;
    }
    const StressComponent comp = currentComponent();
    const double z = m_sectionCombo->currentData().toDouble();
    const QVector<QPointF> curve = thicknessStressCurve(m_result.nodes, comp, z);
    const LinearizationResult lr = linearizeSection(m_result.nodes, comp, z);

    m_linearCurve->setTitle(QStringLiteral("沿壁厚应力分布 — %1（z = %2 mm）")
                                .arg(componentLabel(comp))
                                .arg(z, 0, 'f', 1));
    m_linearCurve->setAxisLabels(QStringLiteral("壁厚路径 s (mm，内壁→外壁)"),
                                 QStringLiteral("%1 (%2)")
                                     .arg(componentLabel(comp), componentUnit(comp)));
    if (!curve.isEmpty())
        m_linearCurve->addSeries(QStringLiteral("σ(s) 节点值"), curve, QColor(0, 120, 60));

    if (lr.valid) {
        m_linearSummary->setText(
            QStringLiteral("t = %1 mm　|　薄膜应力 σ_m = %2 MPa　|　弯曲应力 σ_b = %3 MPa　|　"
                           "内壁 σ_m−σ_b = %4 MPa　|　外壁 σ_m+σ_b = %5 MPa")
                .arg(lr.thickness, 0, 'f', 2)
                .arg(lr.sigmaM, 0, 'f', 3)
                .arg(lr.sigmaB, 0, 'f', 3)
                .arg(lr.innerValue, 0, 'f', 3)
                .arg(lr.outerValue, 0, 'f', 3));
    } else {
        m_linearSummary->setText(QStringLiteral("线性化失败：%1").arg(lr.error));
    }
}

bool PVPostWindow::exportContourPng(const QString &path)
{
    if (!m_vtkView || !m_vtkView->hasScene())
        return false;
    return m_vtkView->savePng(path);
}

bool PVPostWindow::exportDeflectionCsv(const QString &path)
{
    if (!m_result.valid())
        return false;
    return writeCurveCsv(path, QStringLiteral("z_mm"), QStringLiteral("deflection_mm"),
                         deflectionAlongAxis(m_result.nodes))
        .ok();
}

bool PVPostWindow::exportPressureCsv(const QString &path)
{
    if (m_pressureRows.isEmpty())
        return false;
    const PressureCurve curve = pressureCurves(m_pressureRows);
    return writeCurveCsv(path, QStringLiteral("x_m"), QStringLiteral("dp_MPa"), curve.dpPoints).ok();
}

bool PVPostWindow::exportLinearizationCsv(const QString &path)
{
    if (!m_result.valid() || m_sectionCombo->count() == 0)
        return false;
    const StressComponent comp = currentComponent();
    const double z = m_sectionCombo->currentData().toDouble();
    const QVector<QPointF> curve = thicknessStressCurve(m_result.nodes, comp, z);
    const LinearizationResult lr = linearizeSection(m_result.nodes, comp, z);
    if (!lr.valid)
        return false;
    return writeLinearizationCsv(path, curve, lr).ok();
}

} // namespace PV