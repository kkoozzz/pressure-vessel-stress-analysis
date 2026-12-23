#include "PVPostWindow.h"

#include "PVContourWidget.h"
#include "PVCurveWidget.h"
#include "PVFrdReader.h"
#include "PVStress3DView.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace PV {

PVPostWindow::PVPostWindow(QWidget *parent)
    : QWidget(parent)
{
    setWindowTitle(QStringLiteral("FastCAE-PVPostView — 压力管道应力后处理"));
    buildUi();
}

void PVPostWindow::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 8);
    root->setSpacing(6);

    // 顶部：文件选择（嵌入 PVUI 工作台时隐藏，由工作台自动加载当前结果）
    m_topBar = new QWidget();
    auto *topBar = new QHBoxLayout(m_topBar);
    topBar->setContentsMargins(0, 0, 0, 0);
    auto *openResultBtn = new QPushButton(QStringLiteral("打开结果文件"));
    openResultBtn->setToolTip(QStringLiteral("支持 CalculiX .frd 或平台导出的 result_<job>.csv"));
    openResultBtn->setObjectName(QStringLiteral("btnOpenResult"));
    m_fileLabel = new QLabel(QStringLiteral("未加载结果文件"));
    m_fileLabel->setStyleSheet(QStringLiteral("color:#445;"));
    auto *openPressureBtn = new QPushButton(QStringLiteral("打开压力结果"));
    openPressureBtn->setToolTip(QStringLiteral("选择 pressure_<job>.csv，用于绘制沿程压降曲线"));
    openPressureBtn->setObjectName(QStringLiteral("btnOpenPressure"));
    m_pressureLabel = new QLabel(QStringLiteral("未加载压力结果"));
    m_pressureLabel->setStyleSheet(QStringLiteral("color:#445;"));
    topBar->addWidget(openResultBtn);
    topBar->addWidget(m_fileLabel, 1);
    topBar->addWidget(openPressureBtn);
    topBar->addWidget(m_pressureLabel, 1);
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
    left->setSpacing(8);

    // ---- 云图设置 ----
    auto *displayGroup = new QGroupBox(QStringLiteral("云图设置"));
    auto *displayForm = new QFormLayout(displayGroup);
    m_componentCombo = new QComboBox();
    m_componentCombo->addItems({QStringLiteral("等效应力 σ_eq"), QStringLiteral("环向应力 σ_θ"),
                                QStringLiteral("轴向应力 σ_z"), QStringLiteral("合位移 |u|")});
    m_componentCombo->setToolTip(QStringLiteral("等效应力（von Mises）：由三个方向应力合成，用于强度校核\n"
                                                "环向应力：沿管道圆周方向\n轴向应力：沿管道轴线方向\n合位移：总变形量"));
    m_surfaceCombo = new QComboBox();
    m_surfaceCombo->addItems({QStringLiteral("外表面"), QStringLiteral("内表面"),
                              QStringLiteral("半剖（显示壁厚）"), QStringLiteral("轴向剖面（二维）")});
    m_surfaceCombo->setCurrentIndex(2);
    m_surfaceCombo->setToolTip(QStringLiteral("半剖：切开朝向观察者的一半管壁，可同时看到内壁与壁厚方向的应力梯度（推荐）\n"
                                              "外表面 / 内表面：在完整三维管壁上显示对应壁面结果\n"
                                              "轴向剖面：沿壁厚剖开查看径向分布（显示在二维展开图页签）"));
    m_paletteCombo = new QComboBox();
    m_paletteCombo->addItems({QStringLiteral("彩虹（蓝→红）"), QStringLiteral("蓝–白–红"),
                              QStringLiteral("灰度")});
    m_autoScaleCheck = new QCheckBox(QStringLiteral("自动色标（全局）"));
    m_autoScaleCheck->setChecked(true);
    m_autoScaleCheck->setToolTip(QStringLiteral("按整个模型的最大/最小值统一色标，便于比较内壁、外壁与不同分量"));
    m_minSpin = new QDoubleSpinBox();
    m_maxSpin = new QDoubleSpinBox();
    for (QDoubleSpinBox *spin : {m_minSpin, m_maxSpin}) {
        spin->setRange(-1e9, 1e9);
        spin->setDecimals(4);
        spin->setSingleStep(1.0);
    }
    m_minSpin->setToolTip(QStringLiteral("色标最小值（数值越小颜色越偏蓝）"));
    m_maxSpin->setToolTip(QStringLiteral("色标最大值（数值越大颜色越偏红）"));
    displayForm->addRow(QStringLiteral("显示分量"), m_componentCombo);
    displayForm->addRow(QStringLiteral("显示位置"), m_surfaceCombo);
    displayForm->addRow(QStringLiteral("色带"), m_paletteCombo);
    displayForm->addRow(QString(), m_autoScaleCheck);
    displayForm->addRow(QStringLiteral("色标下限"), m_minSpin);
    displayForm->addRow(QStringLiteral("色标上限"), m_maxSpin);
    left->addWidget(displayGroup);

    // ---- 应力线性化（沿壁厚分解） ----
    auto *linearGroup = new QGroupBox(QStringLiteral("应力线性化"));
    linearGroup->setToolTip(QStringLiteral("在选定轴向位置沿壁厚（内壁→外壁）提取应力，并分解为薄膜应力与弯曲应力"));
    auto *linearForm = new QFormLayout(linearGroup);
    m_sectionCombo = new QComboBox();
    m_sectionCombo->setObjectName(QStringLiteral("comboSection"));
    m_sectionCombo->setToolTip(QStringLiteral("选择用于线性化分解的管道横截面位置"));
    linearForm->addRow(QStringLiteral("截面位置 z"), m_sectionCombo);
    left->addWidget(linearGroup);

    // ---- 导出 ----
    auto *exportGroup = new QGroupBox(QStringLiteral("导出"));
    auto *exportLayout = new QVBoxLayout(exportGroup);
    auto *btnPng = new QPushButton(QStringLiteral("导出当前云图 PNG"));
    btnPng->setToolTip(QStringLiteral("导出当前正在查看的三维云图或二维云图"));
    auto *btnDefl = new QPushButton(QStringLiteral("导出挠度曲线 CSV"));
    auto *btnPress = new QPushButton(QStringLiteral("导出压降曲线 CSV"));
    auto *btnLinear = new QPushButton(QStringLiteral("导出线性化结果 CSV"));
    for (QPushButton *b : {btnPng, btnDefl, btnPress, btnLinear})
        exportLayout->addWidget(b);
    left->addWidget(exportGroup);
    left->addStretch(1);

    auto *leftWidget = new QWidget();
    leftWidget->setLayout(left);
    leftWidget->setFixedWidth(310);
    body->addWidget(leftWidget);

    // ---- 右侧标签页 ----
    m_tabs = new QTabWidget();
    m_view3d = new PVStress3DView();
    m_contour = new PVContourWidget();
    m_deflection = new PVCurveWidget();
    m_pressure = new PVCurveWidget();
    m_linearCurve = new PVCurveWidget();
    m_linearSummary = new QLabel(QStringLiteral("未加载结果"));
    m_linearSummary->setWordWrap(true);
    m_linearSummary->setStyleSheet(QStringLiteral("color:#123; padding:4px;"));

    m_tabs->addTab(m_view3d, QStringLiteral("三维云图"));
    m_tabs->setTabToolTip(0, QStringLiteral("在三维管壁模型上显示应力/位移云图，可旋转、缩放"));
    m_tabs->addTab(m_deflection, QStringLiteral("挠度曲线"));
    m_tabs->setTabToolTip(1, QStringLiteral("沿管轴方向的合位移变化曲线"));
    m_tabs->addTab(m_pressure, QStringLiteral("压降曲线"));
    m_tabs->setTabToolTip(2, QStringLiteral("沿程净压变化曲线"));
    auto *linearPage = new QWidget();
    auto *linearPageLayout = new QVBoxLayout(linearPage);
    linearPageLayout->setContentsMargins(0, 0, 0, 0);
    linearPageLayout->addWidget(m_linearSummary);
    linearPageLayout->addWidget(m_linearCurve, 1);
    m_tabs->addTab(linearPage, QStringLiteral("应力线性化"));
    m_tabs->setTabToolTip(3, QStringLiteral("沿壁厚的薄膜应力与弯曲应力分解"));
    m_tabs->addTab(m_contour, QStringLiteral("二维展开图"));
    m_tabs->setTabToolTip(4, QStringLiteral("外壁/内壁 θ–z 展开云图或轴向 r–z 剖面云图"));
    body->addWidget(m_tabs, 1);
    root->addLayout(body, 1);

    m_statusLabel = new QLabel(QStringLiteral("就绪"));
    m_statusLabel->setStyleSheet(QStringLiteral("color:#666;"));
    root->addWidget(m_statusLabel);

    // ---- 信号连接 ----
    connect(openResultBtn, &QPushButton::clicked, this, [this]() { pickResultFile(); });
    connect(openPressureBtn, &QPushButton::clicked, this, [this]() { pickPressureFile(); });
    connect(m_componentCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { onContourSettingChanged(); });
    connect(m_surfaceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { onContourSettingChanged(); });
    connect(m_paletteCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { onContourSettingChanged(); });
    connect(m_autoScaleCheck, &QCheckBox::toggled, this, [this](bool) { onContourSettingChanged(); });
    connect(m_minSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double) { onContourSettingChanged(); });
    connect(m_maxSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double) { onContourSettingChanged(); });
    connect(m_sectionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { refreshLinearization(); });

    connect(btnPng, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("导出云图 PNG"),
            QStringLiteral("%1_%2_contour.png").arg(defaultJobName(), componentKey(currentComponent())),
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
    setWindowTitle(QStringLiteral("PipeStress V1.2 — 应力云图与结果分析"));
}

void PVPostWindow::setDisplay(int componentIndex, int surfaceIndex, int paletteIndex)
{
    m_updating = true;
    if (m_componentCombo && componentIndex >= 0 && componentIndex < m_componentCombo->count())
        m_componentCombo->setCurrentIndex(componentIndex);
    if (m_surfaceCombo && surfaceIndex >= 0 && surfaceIndex < m_surfaceCombo->count())
        m_surfaceCombo->setCurrentIndex(surfaceIndex);
    if (m_paletteCombo && paletteIndex >= 0 && paletteIndex < m_paletteCombo->count())
        m_paletteCombo->setCurrentIndex(paletteIndex);
    m_updating = false;
    onContourSettingChanged();
}

StressComponent PVPostWindow::currentComponent() const
{
    const int idx = std::max(0, std::min(3, m_componentCombo->currentIndex()));
    return static_cast<StressComponent>(idx);
}

double PVPostWindow::currentComponentIndex() const
{
    return double(m_componentCombo->currentIndex());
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

void PVPostWindow::pickPressureFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开压力结果文件"), QString(),
        QStringLiteral("压力 CSV (pressure_*.csv);;CSV 文件 (*.csv);;所有文件 (*)"));
    if (!path.isEmpty())
        loadPressureFile(path);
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

void PVPostWindow::showResult(const PostResultSet &result)
{
    m_result = result;
    m_fileLabel->setText(QStringLiteral("%1（%2 节点）")
                             .arg(QFileInfo(result.sourcePath).fileName())
                             .arg(result.nodes.size()));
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
    m_summaryLabel->setText(
        QStringLiteral("最大等效应力 σ_eq = %1 MPa　|　最大环向应力 σ_θ = %2 MPa　|　"
                       "最大轴向应力 σ_z = %3 MPa　|　最大合位移 |u| = %4 mm")
            .arg(m_result.maxSigmaEq, 0, 'f', 3)
            .arg(m_result.maxSigmaTheta, 0, 'f', 3)
            .arg(m_result.maxSigmaZ, 0, 'f', 3)
            .arg(m_result.maxDisplacement, 0, 'f', 4));
}

void PVPostWindow::onContourSettingChanged()
{
    if (m_updating)
        return;
    refreshContour();
    refreshLinearization();
    if (m_surfaceCombo && m_surfaceCombo->currentIndex() == 3 && m_tabs && m_contour)
        m_tabs->setCurrentWidget(m_contour);
}

void PVPostWindow::refreshContour()
{
    if (!m_result.valid()) {
        if (m_view3d)
            m_view3d->clear();
        m_contour->clear();
        return;
    }
    const StressComponent comp = currentComponent();
    const int surfaceMode = m_surfaceCombo->currentIndex(); // 0 外表面 1 内表面 2 半剖 3 轴向剖面

    // 自动色标：使用整个模型/当前分量的全局最小与最大值，保证内壁、外壁与二维/三维显示一致可比
    double globalMin = 1e300, globalMax = -1e300;
    for (const NodeResult &nd : m_result.nodes) {
        const double v = componentValue(nd, comp);
        globalMin = std::min(globalMin, v);
        globalMax = std::max(globalMax, v);
    }
    if (!(globalMax > globalMin))
        globalMax = globalMin + 1.0;

    ContourMap map;
    QString title;
    QString xLabel;
    QString yLabel;
    if (surfaceMode == 3) {
        map = buildSectionMap(m_result.nodes, comp);
        const QString kind = (comp == StressComponent::Displacement) ? QStringLiteral("位移云图")
                                                    : QStringLiteral("应力云图");
        title = QStringLiteral("轴向剖面%1 — %2").arg(kind, componentLabel(comp));
        xLabel = QStringLiteral("轴向 z (mm)");
        yLabel = QStringLiteral("径向 r (mm)");
    } else {
        const bool inner = (surfaceMode == 1);
        map = buildUnwrappedMap(m_result.nodes, comp, inner);
        title = QStringLiteral("%1%2 — %3")
                    .arg(inner ? QStringLiteral("内壁") : QStringLiteral("外壁"),
                         (comp == StressComponent::Displacement) ? QStringLiteral("位移云图") : QStringLiteral("应力云图"),
                         componentLabel(comp));
        xLabel = QStringLiteral("轴向 z (mm)");
        yLabel = QStringLiteral("周向 θ (°)");
    }

    double shownMin = globalMin, shownMax = globalMax;
    if (m_autoScaleCheck->isChecked()) {
        m_updating = true;
        m_minSpin->setValue(globalMin);
        m_maxSpin->setValue(globalMax);
        const double step = std::max(1e-4, (globalMax - globalMin) / 20.0);
        m_minSpin->setSingleStep(step);
        m_maxSpin->setSingleStep(step);
        m_updating = false;
    } else {
        shownMin = m_minSpin->value();
        shownMax = m_maxSpin->value();
        if (!(shownMax > shownMin))
            shownMax = shownMin + 1.0;
    }

    m_contour->setPalette(static_cast<ColorPalette>(std::max(0, m_paletteCombo->currentIndex())));
    m_contour->setAutoScale(false);
    m_contour->setScaleRange(shownMin, shownMax);
    m_contour->setMap(map, title, xLabel, yLabel, componentUnit(comp));

    if (m_view3d) {
        m_view3d->setResult(m_result);
        m_view3d->setComponent(comp);
        m_view3d->setSurfaceMode(surfaceMode <= 2 ? surfaceMode : 0);
        m_view3d->setPalette(std::max(0, m_paletteCombo->currentIndex()));
        m_view3d->setExaggerateRadial(true);
        m_view3d->setScaleRange(shownMin, shownMax);
    }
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
    if (m_tabs && m_view3d && m_tabs->currentWidget() == m_view3d && m_view3d->hasModel())
        return m_view3d->savePng(path);
    if (m_contour && m_contour->hasMap())
        return m_contour->savePng(path);
    if (m_view3d && m_view3d->hasModel())
        return m_view3d->savePng(path);
    return false;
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