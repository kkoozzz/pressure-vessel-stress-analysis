#include "PVPostWindow.h"

#include "PVContourWidget.h"
#include "PVCurveWidget.h"
#include "PVFrdReader.h"
#include "PVVtkWidget.h"

#include <QAbstractSpinBox>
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
#include <QSpinBox>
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

    // V2-P1-04：变形放大 / 剖切 / 探针
    m_warpCheck = new QCheckBox(QStringLiteral("启用"));
    m_warpCheck->setChecked(false);
    m_warpCheck->setToolTip(QStringLiteral("按位移场放大几何显示（仅影响显示，不改变应力/位移数值与色标）"));
    m_warpSpin = new QDoubleSpinBox();
    m_warpSpin->setRange(0.0, 1e6);
    m_warpSpin->setDecimals(1);
    m_warpSpin->setSingleStep(10.0);
    m_warpSpin->setValue(100.0);
    m_warpSpin->setSuffix(QStringLiteral(" ×"));
    m_warpSpin->setEnabled(false);
    m_warpSpin->setMinimumHeight(24);
    auto *warpRow = new QWidget();
    auto *warpLay = new QHBoxLayout(warpRow);
    warpLay->setContentsMargins(0, 0, 0, 0);
    warpLay->setSpacing(6);
    warpLay->addWidget(m_warpCheck);
    warpLay->addWidget(m_warpSpin, 1);
    displayForm->addRow(QStringLiteral("变形放大"), warpRow);

    m_sliceCheck = new QCheckBox(QStringLiteral("启用"));
    m_sliceCheck->setToolTip(QStringLiteral("沿选定坐标轴剖开模型查看内部云图（色标与数值不变）"));
    m_sliceAxisCombo = new QComboBox();
    m_sliceAxisCombo->addItems({QStringLiteral("X 向"), QStringLiteral("Y 向"), QStringLiteral("Z 向")});
    m_sliceAxisCombo->setCurrentIndex(2);
    m_sliceAxisCombo->setEnabled(false);
    m_slicePosSpin = new QDoubleSpinBox();
    m_slicePosSpin->setRange(0.0, 100.0);
    m_slicePosSpin->setDecimals(0);
    m_slicePosSpin->setSingleStep(5.0);
    m_slicePosSpin->setValue(50.0);
    m_slicePosSpin->setSuffix(QStringLiteral(" %"));
    m_slicePosSpin->setEnabled(false);
    m_slicePosSpin->setMinimumHeight(24);
    auto *sliceRow = new QWidget();
    auto *sliceLay = new QHBoxLayout(sliceRow);
    sliceLay->setContentsMargins(0, 0, 0, 0);
    sliceLay->setSpacing(4);
    sliceLay->addWidget(m_sliceCheck);
    sliceLay->addWidget(m_sliceAxisCombo, 1);
    sliceLay->addWidget(m_slicePosSpin);
    displayForm->addRow(QStringLiteral("剖切平面"), sliceRow);

    m_probeCheck = new QCheckBox(QStringLiteral("探针点选（左键）"));
    m_probeCheck->setToolTip(QStringLiteral("勾选后左键点击模型表面，读取最近节点的原始坐标与当前分量数值"));
    m_probeLabel = new QLabel(QStringLiteral("探针：未取点"));
    m_probeLabel->setWordWrap(true);
    m_probeLabel->setStyleSheet(QStringLiteral("color:#0b3d6e; padding:1px;"));
    m_probeToStartBtn = new QPushButton(QStringLiteral("设为起点"));
    m_probeToEndBtn = new QPushButton(QStringLiteral("设为终点"));
    m_probeToStartBtn->setEnabled(false);
    m_probeToEndBtn->setEnabled(false);
    for (QPushButton *b : {m_probeToStartBtn, m_probeToEndBtn})
        b->setMinimumHeight(24);
    auto *probeBtnRow = new QWidget();
    auto *probeBtnLay = new QHBoxLayout(probeBtnRow);
    probeBtnLay->setContentsMargins(0, 0, 0, 0);
    probeBtnLay->setSpacing(4);
    probeBtnLay->addWidget(m_probeToStartBtn);
    probeBtnLay->addWidget(m_probeToEndBtn);
    displayForm->addRow(QString(), m_probeCheck);
    displayForm->addRow(QStringLiteral("探针读数"), m_probeLabel);
    displayForm->addRow(QString(), probeBtnRow);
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

    // V2-P1-04：任意起止点路径线性化
    m_anyPathCheck = new QCheckBox(QStringLiteral("任意起止点路径"));
    m_anyPathCheck->setToolTip(QStringLiteral("勾选后按起点→终点三维线段采样并分类膜/弯/峰应力；可先用探针取点再点“设为起点/终点”"));
    linearForm->addRow(QString(), m_anyPathCheck);
    auto makePathSpin = [](double value) {
        auto *spin = new QDoubleSpinBox();
        spin->setRange(-1e9, 1e9);
        spin->setDecimals(2);
        spin->setSingleStep(1.0);
        spin->setValue(value);
        spin->setMinimumHeight(24);
        spin->setMinimumWidth(76);
        spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spin->setEnabled(false);
        return spin;
    };
    m_pathStartXSpin = makePathSpin(0.0);
    m_pathStartYSpin = makePathSpin(0.0);
    m_pathStartZSpin = makePathSpin(0.0);
    m_pathEndXSpin = makePathSpin(0.0);
    m_pathEndYSpin = makePathSpin(0.0);
    m_pathEndZSpin = makePathSpin(0.0);
    auto *pathGrid = new QGridLayout();
    pathGrid->setContentsMargins(0, 0, 0, 0);
    pathGrid->setHorizontalSpacing(4);
    pathGrid->setVerticalSpacing(3);
    pathGrid->addWidget(new QLabel(QStringLiteral("起点")), 0, 0);
    pathGrid->addWidget(m_pathStartXSpin, 0, 1);
    pathGrid->addWidget(m_pathStartYSpin, 0, 2);
    pathGrid->addWidget(m_pathStartZSpin, 0, 3);
    pathGrid->addWidget(new QLabel(QStringLiteral("终点")), 1, 0);
    pathGrid->addWidget(m_pathEndXSpin, 1, 1);
    pathGrid->addWidget(m_pathEndYSpin, 1, 2);
    pathGrid->addWidget(m_pathEndZSpin, 1, 3);
    for (int c = 1; c <= 3; ++c)
        pathGrid->setColumnStretch(c, 1);
    auto *pathBox = new QWidget();
    auto *pathBoxLay = new QVBoxLayout(pathBox);
    pathBoxLay->setContentsMargins(0, 0, 0, 0);
    pathBoxLay->setSpacing(2);
    auto *pathHint = new QLabel(QStringLiteral("起止点坐标 (mm)，每组 X / Y / Z："));
    pathHint->setStyleSheet(QStringLiteral("color:#556;"));
    pathBoxLay->addWidget(pathHint);
    pathBoxLay->addLayout(pathGrid);
    linearForm->addRow(pathBox);
    m_pathSamplesSpin = new QSpinBox();
    m_pathSamplesSpin->setRange(5, 201);
    m_pathSamplesSpin->setValue(21);
    m_pathSamplesSpin->setSingleStep(2);
    m_pathSamplesSpin->setEnabled(false);
    m_pathSamplesSpin->setMinimumHeight(24);
    linearForm->addRow(QStringLiteral("路径采样点数"), m_pathSamplesSpin);
    left->addWidget(linearGroup);

    // ---- 导出 ----
    auto *exportGroup = new QGroupBox(QStringLiteral("导出"));
    auto *exportLayout = new QGridLayout(exportGroup);
    exportLayout->setContentsMargins(10, 8, 10, 8);
    exportLayout->setHorizontalSpacing(6);
    exportLayout->setVerticalSpacing(4);
    auto *btnResetView = new QPushButton(QStringLiteral("重置三维视角"));
    auto *btnPng = new QPushButton(QStringLiteral("导出当前三维云图 PNG"));
    auto *btnContourCsv = new QPushButton(QStringLiteral("导出云图节点值 CSV"));
    auto *btnDefl = new QPushButton(QStringLiteral("导出挠度曲线 CSV"));
    auto *btnPress = new QPushButton(QStringLiteral("导出压降曲线 CSV"));
    auto *btnLinear = new QPushButton(QStringLiteral("导出线性化 CSV"));
    for (QPushButton *b : {btnResetView, btnPng, btnContourCsv, btnDefl, btnPress, btnLinear})
        b->setMinimumHeight(26);
    exportLayout->addWidget(btnResetView, 0, 0);
    exportLayout->addWidget(btnPng, 0, 1);
    exportLayout->addWidget(btnContourCsv, 1, 0, 1, 2);
    exportLayout->addWidget(btnDefl, 2, 0);
    exportLayout->addWidget(btnPress, 2, 1);
    exportLayout->addWidget(btnLinear, 3, 0, 1, 2);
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

    // V2-P1-04 交互信号
    m_vtkView->setProbeCallback([this](const ProbeResult &probe) { onProbeResult(probe); });
    connect(m_warpCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_warpSpin)
            m_warpSpin->setEnabled(on);
        if (!m_updating)
            refreshContour();
    });
    connect(m_warpSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double) {
                if (!m_updating && m_warpCheck && m_warpCheck->isChecked())
                    refreshContour();
            });
    connect(m_sliceCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_sliceAxisCombo)
            m_sliceAxisCombo->setEnabled(on);
        if (m_slicePosSpin)
            m_slicePosSpin->setEnabled(on);
        if (!m_updating)
            refreshContour();
    });
    connect(m_sliceAxisCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) {
                if (!m_updating && m_sliceCheck && m_sliceCheck->isChecked())
                    refreshContour();
            });
    connect(m_slicePosSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double) {
                if (!m_updating && m_sliceCheck && m_sliceCheck->isChecked())
                    refreshContour();
            });
    connect(m_probeCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_vtkView)
            m_vtkView->setProbeMode(on);
        setStatusMessage(on ? QStringLiteral("探针模式已开启：左键点击模型表面读取节点值")
                            : QStringLiteral("探针模式已关闭"));
    });
    connect(m_probeToStartBtn, &QPushButton::clicked, this, [this]() {
        if (!m_lastProbe.valid || !m_pathStartXSpin)
            return;
        m_updating = true;
        m_pathStartXSpin->setValue(m_lastProbe.x);
        m_pathStartYSpin->setValue(m_lastProbe.y);
        m_pathStartZSpin->setValue(m_lastProbe.z);
        m_anyPathCheck->setChecked(true);
        m_updating = false;
        m_anyPathCheck->setEnabled(true);
        m_pathStartXSpin->setEnabled(true);
        m_pathStartYSpin->setEnabled(true);
        m_pathStartZSpin->setEnabled(true);
        m_pathEndXSpin->setEnabled(true);
        m_pathEndYSpin->setEnabled(true);
        m_pathEndZSpin->setEnabled(true);
        m_pathSamplesSpin->setEnabled(true);
        refreshLinearization();
        setStatusMessage(QStringLiteral("已将探针节点 %1 设为任意路径起点").arg(m_lastProbe.nodeId));
    });
    connect(m_probeToEndBtn, &QPushButton::clicked, this, [this]() {
        if (!m_lastProbe.valid || !m_pathEndXSpin)
            return;
        m_updating = true;
        m_pathEndXSpin->setValue(m_lastProbe.x);
        m_pathEndYSpin->setValue(m_lastProbe.y);
        m_pathEndZSpin->setValue(m_lastProbe.z);
        m_anyPathCheck->setChecked(true);
        m_updating = false;
        m_pathStartXSpin->setEnabled(true);
        m_pathStartYSpin->setEnabled(true);
        m_pathStartZSpin->setEnabled(true);
        m_pathEndXSpin->setEnabled(true);
        m_pathEndYSpin->setEnabled(true);
        m_pathEndZSpin->setEnabled(true);
        m_pathSamplesSpin->setEnabled(true);
        refreshLinearization();
        setStatusMessage(QStringLiteral("已将探针节点 %1 设为任意路径终点").arg(m_lastProbe.nodeId));
    });
    connect(m_anyPathCheck, &QCheckBox::toggled, this, [this](bool on) {
        for (QDoubleSpinBox *spin : {m_pathStartXSpin, m_pathStartYSpin, m_pathStartZSpin,
                                     m_pathEndXSpin, m_pathEndYSpin, m_pathEndZSpin})
            spin->setEnabled(on);
        m_pathSamplesSpin->setEnabled(on);
        if (m_sectionCombo)
            m_sectionCombo->setEnabled(!on);
        if (!m_updating)
            refreshLinearization();
    });
    for (QDoubleSpinBox *spin : {m_pathStartXSpin, m_pathStartYSpin, m_pathStartZSpin,
                                 m_pathEndXSpin, m_pathEndYSpin, m_pathEndZSpin}) {
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                [this](double) {
                    if (!m_updating && m_anyPathCheck && m_anyPathCheck->isChecked())
                        refreshLinearization();
                });
    }
    connect(m_pathSamplesSpin, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int) {
                if (!m_updating && m_anyPathCheck && m_anyPathCheck->isChecked())
                    refreshLinearization();
            });
    populateComponentCombo();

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
    connect(btnContourCsv, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("导出云图节点值 CSV"),
            QStringLiteral("%1_contour_%2.csv").arg(defaultJobName(), componentKey(currentComponent())),
            QStringLiteral("CSV 文件 (*.csv)"));
        if (!path.isEmpty()) {
            setStatusMessage(exportContourCsv(path)
                                 ? QStringLiteral("已导出云图节点值：%1").arg(path)
                                 : QStringLiteral("导出失败（无有效云图数据或写入失败）"));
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

void PVPostWindow::populateComponentCombo()
{
    if (!m_componentCombo)
        return;
    const int keep = m_componentCombo->count() > 0 ? m_componentCombo->currentData().toInt()
                                                   : int(StressComponent::SigmaEq);
    m_showHoopStress = m_hoopAllowedByCaller && (!m_result.valid() || m_result.sigmaThetaApplicable);
    const QSignalBlocker blocker(m_componentCombo);
    m_componentCombo->clear();
    m_componentCombo->addItem(componentLabel(StressComponent::SigmaEq), int(StressComponent::SigmaEq));
    if (m_showHoopStress)
        m_componentCombo->addItem(componentLabel(StressComponent::SigmaTheta),
                                  int(StressComponent::SigmaTheta));
    m_componentCombo->addItem(componentLabel(StressComponent::SigmaZ), int(StressComponent::SigmaZ));
    m_componentCombo->addItem(componentLabel(StressComponent::Displacement),
                              int(StressComponent::Displacement));
    m_componentCombo->addItem(componentLabel(StressComponent::Ux), int(StressComponent::Ux));
    m_componentCombo->addItem(componentLabel(StressComponent::Uy), int(StressComponent::Uy));
    m_componentCombo->addItem(componentLabel(StressComponent::Uz), int(StressComponent::Uz));
    if (m_result.hasPrincipal) {
        m_componentCombo->addItem(componentLabel(StressComponent::Sigma1), int(StressComponent::Sigma1));
        m_componentCombo->addItem(componentLabel(StressComponent::Sigma2), int(StressComponent::Sigma2));
        m_componentCombo->addItem(componentLabel(StressComponent::Sigma3), int(StressComponent::Sigma3));
    }
    if (m_result.hasReaction) {
        m_componentCombo->addItem(componentLabel(StressComponent::RFx), int(StressComponent::RFx));
        m_componentCombo->addItem(componentLabel(StressComponent::RFy), int(StressComponent::RFy));
        m_componentCombo->addItem(componentLabel(StressComponent::RFz), int(StressComponent::RFz));
    }
    int item = m_componentCombo->findData(keep);
    if (item < 0)
        item = m_componentCombo->findData(int(StressComponent::SigmaEq));
    m_componentCombo->setCurrentIndex(std::max(0, item));
}

void PVPostWindow::setHoopStressVisible(bool visible)
{
    const bool before = m_showHoopStress;
    m_hoopAllowedByCaller = visible;
    populateComponentCombo();
    if (before != m_showHoopStress) {
        refreshSummary();
        onContourSettingChanged();
    }
}

void PVPostWindow::setWarp(bool enabled, double scale)
{
    m_updating = true;
    if (m_warpCheck)
        m_warpCheck->setChecked(enabled);
    if (m_warpSpin) {
        m_warpSpin->setEnabled(enabled);
        m_warpSpin->setValue(scale);
    }
    m_updating = false;
    refreshContour();
}

void PVPostWindow::setSlice(bool enabled, int axis, double fraction)
{
    m_updating = true;
    if (m_sliceCheck)
        m_sliceCheck->setChecked(enabled);
    if (m_sliceAxisCombo) {
        m_sliceAxisCombo->setEnabled(enabled);
        m_sliceAxisCombo->setCurrentIndex(std::max(0, std::min(2, axis)));
    }
    if (m_slicePosSpin) {
        m_slicePosSpin->setEnabled(enabled);
        m_slicePosSpin->setValue(std::max(0.0, std::min(1.0, fraction)) * 100.0);
    }
    m_updating = false;
    refreshContour();
}

bool PVPostWindow::probeNode(int nodeId, ProbeResult &out) const
{
    if (!m_vtkView || !m_vtkView->hasScene())
        return false;
    const bool ok = m_vtkView->probeByNodeId(nodeId, out);
    if (ok)
        const_cast<PVPostWindow *>(this)->onProbeResult(out);
    return ok;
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
    m_lastProbe = ProbeResult();
    if (m_probeLabel)
        m_probeLabel->setText(QStringLiteral("探针：未取点"));
    if (m_probeToStartBtn)
        m_probeToStartBtn->setEnabled(false);
    if (m_probeToEndBtn)
        m_probeToEndBtn->setEnabled(false);
    populateComponentCombo();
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

    fillDefaultPathEndpoints();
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
    QString text;
    if (m_showHoopStress) {
        text = QStringLiteral("最大等效应力 σ_eq = %1 MPa　|　最大环向应力 σ_θ = %2 MPa　|　"
                              "最大轴向应力 σ_z = %3 MPa　|　最大合位移 |u| = %4 mm")
                   .arg(m_result.maxSigmaEq, 0, 'f', 3)
                   .arg(m_result.maxSigmaTheta, 0, 'f', 3)
                   .arg(m_result.maxSigmaZ, 0, 'f', 3)
                   .arg(m_result.maxDisplacement, 0, 'f', 4);
        if (!m_result.sigmaThetaApplicable)
            text += QStringLiteral("（σ_θ 不适用）");
    } else {
        text = QStringLiteral("最大等效应力 σ_eq = %1 MPa　|　最大轴向应力 σ_z = %2 MPa　|　"
                              "最大合位移 |u| = %3 mm")
                   .arg(m_result.maxSigmaEq, 0, 'f', 3)
                   .arg(m_result.maxSigmaZ, 0, 'f', 3)
                   .arg(m_result.maxDisplacement, 0, 'f', 4);
    }
    if (m_result.hasPrincipal) {
        text += QStringLiteral("　|　σ1 max = %1 MPa　|　σ2 max = %2 MPa　|　σ3 max = %3 MPa")
                    .arg(m_result.maxSigma1, 0, 'f', 3)
                    .arg(m_result.maxSigma2, 0, 'f', 3)
                    .arg(m_result.maxSigma3, 0, 'f', 3);
    }
    if (m_result.hasReaction)
        text += QStringLiteral("　|　最大支座反力 |RF| = %1 N").arg(m_result.maxReaction, 0, 'f', 2);
    m_summaryLabel->setText(text);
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
    const bool warpOn = m_warpCheck && m_warpCheck->isChecked();
    const double warpScale = m_warpSpin ? m_warpSpin->value() : 100.0;
    m_vtkView->setWarp(warpOn, warpScale);
    const bool sliceOn = m_sliceCheck && m_sliceCheck->isChecked();
    const int sliceAxis = m_sliceAxisCombo ? m_sliceAxisCombo->currentIndex() : 2;
    const double sliceFrac = m_slicePosSpin ? m_slicePosSpin->value() / 100.0 : 0.5;
    m_vtkView->setSlicePlane(sliceOn, sliceAxis, sliceFrac);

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
    if (m_probeCheck)
        m_vtkView->setProbeMode(m_probeCheck->isChecked());
    refreshContourStatus();
}

void PVPostWindow::refreshContourStatus()
{
    if (!m_vtkView || !m_vtkView->hasScene())
        return;
    const StressComponent comp = currentComponent();
    const double rs = m_vtkView->radialScale();
    QString notes = rs > 1.0001
            ? QStringLiteral("，径向示意放大 ×%1（仅显示）").arg(rs, 0, 'f', 1)
            : QStringLiteral("，真实比例 1:1");
    if (m_warpCheck && m_warpCheck->isChecked()) {
        notes += QStringLiteral("，变形放大 ×%1（仅显示）")
                     .arg(m_warpSpin ? m_warpSpin->value() : 100.0, 0, 'f', 1);
    }
    if (m_sliceCheck && m_sliceCheck->isChecked()) {
        const int axis = m_sliceAxisCombo ? m_sliceAxisCombo->currentIndex() : 2;
        const QChar axisChar = axis == 0 ? QLatin1Char('X') : (axis == 1 ? QLatin1Char('Y') : QLatin1Char('Z'));
        notes += QStringLiteral("，%1 向剖切 %2%")
                     .arg(axisChar)
                     .arg(m_slicePosSpin ? m_slicePosSpin->value() : 50.0, 0, 'f', 0);
    }
    setStatusMessage(QStringLiteral("VTK 三维表面云图：%1 个显示面节点 / %2 个显示面单元，色标 [%3, %4] %5%6")
                         .arg(m_vtkView->surfacePoints())
                         .arg(m_vtkView->surfaceCells())
                         .arg(m_vtkView->scalarMin(), 0, 'g', 6)
                         .arg(m_vtkView->scalarMax(), 0, 'g', 6)
                         .arg(componentUnit(comp))
                         .arg(notes));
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
    m_pathResult = PathLinearizationResult();
    m_pathCurve.clear();
    m_pathIsArbitrary = m_anyPathCheck && m_anyPathCheck->isChecked();
    if (!m_result.valid() || m_sectionCombo->count() == 0) {
        m_linearSummary->setText(QStringLiteral("未加载结果"));
        return;
    }
    const StressComponent comp = currentComponent();

    if (m_pathIsArbitrary) {
        const int samples = m_pathSamplesSpin ? m_pathSamplesSpin->value() : 21;
        const PathLinearizationResult pr = linearizeAlongPath(
            m_result.nodes, comp,
            m_pathStartXSpin->value(), m_pathStartYSpin->value(), m_pathStartZSpin->value(),
            m_pathEndXSpin->value(), m_pathEndYSpin->value(), m_pathEndZSpin->value(), samples);
        m_pathResult = pr;
        m_pathCurve = pr.curve;
        m_linearCurve->setTitle(QStringLiteral("任意路径线性化 — %1（L = %2 mm）")
                                    .arg(componentLabel(comp))
                                    .arg(pr.length, 0, 'f', 2));
        m_linearCurve->setAxisLabels(QStringLiteral("路径长度 s (mm，起点→终点)"),
                                     QStringLiteral("%1 (%2)")
                                         .arg(componentLabel(comp), componentUnit(comp)));
        if (pr.valid) {
            m_linearCurve->addSeries(QStringLiteral("σ(s) 采样值"), pr.curve, QColor(0, 120, 60));
            m_linearSummary->setText(
                QStringLiteral("任意路径 L = %1 mm（%2 点采样）　|　薄膜应力 σ_m = %3 %6　|　"
                               "弯曲应力 σ_b = %4 %6　|　峰值应力 σ_peak = %5 %6　|　"
                               "拟合起点 σ_m−σ_b = %7　|　拟合终点 σ_m+σ_b = %8")
                    .arg(pr.length, 0, 'f', 2)
                    .arg(pr.sampleCount)
                    .arg(pr.sigmaMembrane, 0, 'f', 3)
                    .arg(pr.sigmaBending, 0, 'f', 3)
                    .arg(pr.sigmaPeak, 0, 'f', 3)
                    .arg(componentUnit(comp))
                    .arg(pr.sigmaStartFit, 0, 'f', 3)
                    .arg(pr.sigmaEndFit, 0, 'f', 3));
        } else {
            m_linearSummary->setText(QStringLiteral("任意路径线性化失败：%1").arg(pr.error));
        }
        return;
    }

    const double z = m_sectionCombo->currentData().toDouble();
    const QVector<QPointF> curve = thicknessStressCurve(m_result.nodes, comp, z);
    const LinearizationResult lr = linearizeSection(m_result.nodes, comp, z);
    m_pathCurve = curve;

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
                           "峰值应力 σ_peak = %4 MPa　|　内壁 σ_m−σ_b = %5 MPa　|　外壁 σ_m+σ_b = %6 MPa")
                .arg(lr.thickness, 0, 'f', 2)
                .arg(lr.sigmaM, 0, 'f', 3)
                .arg(lr.sigmaB, 0, 'f', 3)
                .arg(lr.peakValue, 0, 'f', 3)
                .arg(lr.innerValue, 0, 'f', 3)
                .arg(lr.outerValue, 0, 'f', 3));
    } else {
        m_linearSummary->setText(QStringLiteral("线性化失败：%1").arg(lr.error));
    }
}

void PVPostWindow::fillDefaultPathEndpoints()
{
    if (!m_result.valid() || !m_pathStartXSpin)
        return;
    const NodeResult *start = nullptr;
    const NodeResult *end = nullptr;
    const double z = m_sectionCombo && m_sectionCombo->count() > 0
                         ? m_sectionCombo->currentData().toDouble()
                         : 0.0;
    QVector<const NodeResult *> nearZ;
    for (const NodeResult &n : m_result.nodes) {
        if (std::fabs(n.z - z) <= 0.5)
            nearZ.append(&n);
    }
    if (nearZ.size() >= 2) {
        const NodeResult *inner = nearZ.first();
        for (const NodeResult *n : nearZ) {
            if (n->radius() < inner->radius())
                inner = n;
        }
        const double ir = std::max(1e-9, inner->radius());
        const double ix = inner->x / ir;
        const double iy = inner->y / ir;
        double bestDot = -2.0;
        for (const NodeResult *n : nearZ) {
            const double r = std::max(1e-9, n->radius());
            const double dot = (n->x / r) * ix + (n->y / r) * iy;
            if (n != inner && dot > bestDot) {
                bestDot = dot;
                end = n;
            }
        }
        start = inner;
    }
    if (!start || !end) {
        start = &m_result.nodes.first();
        end = &m_result.nodes.last();
    }
    m_updating = true;
    m_pathStartXSpin->setValue(start->x);
    m_pathStartYSpin->setValue(start->y);
    m_pathStartZSpin->setValue(start->z);
    m_pathEndXSpin->setValue(end->x);
    m_pathEndYSpin->setValue(end->y);
    m_pathEndZSpin->setValue(end->z);
    m_updating = false;
}

void PVPostWindow::onProbeResult(const ProbeResult &probe)
{
    if (!probe.valid)
        return;
    m_lastProbe = probe;
    m_probeLabel->setText(
        QStringLiteral("节点 %1　|　%2 = %3 %4　|　原始坐标 (%5, %6, %7) mm")
            .arg(probe.nodeId)
            .arg(componentLabel(probe.component))
            .arg(probe.value, 0, 'f', 4)
            .arg(componentUnit(probe.component))
            .arg(probe.x, 0, 'f', 2)
            .arg(probe.y, 0, 'f', 2)
            .arg(probe.z, 0, 'f', 2));
    if (m_probeToStartBtn)
        m_probeToStartBtn->setEnabled(true);
    if (m_probeToEndBtn)
        m_probeToEndBtn->setEnabled(true);
    setStatusMessage(QStringLiteral("探针：节点 %1，%2 = %3 %4")
                         .arg(probe.nodeId)
                         .arg(componentLabel(probe.component))
                         .arg(probe.value, 0, 'f', 4)
                         .arg(componentUnit(probe.component)));
}

bool PVPostWindow::exportContourPng(const QString &path)
{
    if (!m_vtkView || !m_vtkView->hasScene())
        return false;
    return m_vtkView->savePng(path);
}

bool PVPostWindow::exportContourCsv(const QString &path)
{
    if (!m_result.valid())
        return false;
    return writeContourCsv(path, m_result.nodes, currentComponent()).ok();
}

bool PVPostWindow::exportContourPng2D(const QString &path, int componentIndex, int width,
                                       int height)
{
    if (!m_result.valid())
        return false;
    const StressComponent comp = static_cast<StressComponent>(componentIndex);
    ContourMap map = buildPlanarProjectionMap(m_result.nodes, comp);
    if (!map.valid())
        return false;
    PVContourWidget widget;
    widget.setMap(map,
                  QStringLiteral("%1 — X-Z 平面投影云图（%2）").arg(componentLabel(comp), componentUnit(comp)),
                  QStringLiteral("X (mm)"), QStringLiteral("Z (mm)"), componentUnit(comp));
    return widget.savePng(path, width, height);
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
    if (m_anyPathCheck && m_anyPathCheck->isChecked()) {
        const int samples = m_pathSamplesSpin ? m_pathSamplesSpin->value() : 21;
        const PathLinearizationResult pr = linearizeAlongPath(
            m_result.nodes, comp,
            m_pathStartXSpin->value(), m_pathStartYSpin->value(), m_pathStartZSpin->value(),
            m_pathEndXSpin->value(), m_pathEndYSpin->value(), m_pathEndZSpin->value(), samples);
        return writePathLinearizationCsv(path, pr).ok();
    }
    const double z = m_sectionCombo->currentData().toDouble();
    const QVector<QPointF> curve = thicknessStressCurve(m_result.nodes, comp, z);
    const LinearizationResult lr = linearizeSection(m_result.nodes, comp, z);
    if (!lr.valid)
        return false;
    return writeLinearizationCsv(path, curve, lr).ok();
}

} // namespace PV