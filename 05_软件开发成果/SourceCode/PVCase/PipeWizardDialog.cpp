#include "PipeWizardDialog.h"

#include "PVFrdReader.h"
#include "PVProjectExport.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QStackedWidget>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <cmath>

#ifndef PV_SUITE_SOURCE_DIR
#define PV_SUITE_SOURCE_DIR ""
#endif

namespace {

struct GradeItem {
    const char *name;
    double E;
    double nu;
    double allow;
};

// 内置常见牌号（Q-04：许用应力来源写入材料属性与报告）
const GradeItem kGrades[] = {
    {"20#", 210000.0, 0.30, 137.0},
    {"Q235B", 206000.0, 0.30, 113.0},
    {"Q345R", 206000.0, 0.30, 189.0},
    {"304", 193000.0, 0.30, 137.0},
    {"自定义", 0.0, 0.0, 0.0}
};
const int kGradeCount = int(sizeof(kGrades) / sizeof(kGrades[0]));

// R-004：把全角数字/符号归一化为半角后再交给 PVValidation 校验
QString normalizeNumberText(const QString &raw)
{
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw) {
        const ushort u = ch.unicode();
        if (u >= 0xFF10 && u <= 0xFF19)
            out.append(QChar(ushort('0' + (u - 0xFF10))));
        else if (u == 0xFF0E || u == 0x3002)
            out.append(QLatin1Char('.'));
        else if (u == 0xFF0D || u == 0x2212)
            out.append(QLatin1Char('-'));
        else if (u == 0xFF0B)
            out.append(QLatin1Char('+'));
        else if (u == 0x3000)
            out.append(QLatin1Char(' '));
        else
            out.append(ch);
    }
    return out.trimmed();
}

QString fmt(double v, int prec = 4)
{
    return QString::number(v, 'f', prec);
}

} // namespace

namespace PV {

// ============================ PressurePlot ============================

PressurePlot::PressurePlot(QWidget *parent) : QWidget(parent)
{
    setMinimumSize(340, 260);
}

void PressurePlot::setData(double pIn, double pOut, bool hasData)
{
    m_pIn = pIn;
    m_pOut = pOut;
    m_hasData = hasData;
    update();
}

void PressurePlot::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), QColor(250, 251, 253));
    p.setPen(QColor(200, 206, 214));
    p.drawRect(rect().adjusted(0, 0, -1, -1));

    const QRectF area(58, 34, width() - 84, height() - 82);
    p.setPen(QColor(35, 45, 60));
    QFont f = p.font();
    f.setBold(true);
    p.setFont(f);
    p.drawText(QRectF(12, 8, width() - 24, 22), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("沿程净压 Δp 预览（MPa）"));
    f.setBold(false);
    p.setFont(f);

    p.setPen(QColor(150, 158, 170));
    p.drawLine(area.bottomLeft(), area.bottomRight());
    p.drawLine(area.bottomLeft(), area.topLeft());
    p.setPen(QColor(85, 95, 110));
    p.drawText(QRectF(area.left(), area.bottom() + 8, 140, 18), Qt::AlignLeft,
               QStringLiteral("沿程位置 x"));
    p.drawText(QRectF(area.right() - 90, area.bottom() + 8, 100, 18), Qt::AlignRight,
               QStringLiteral("出口"));

    if (!m_hasData) {
        p.setPen(QColor(130, 138, 150));
        p.drawText(area, Qt::AlignCenter, QStringLiteral("计算后显示沿程净压曲线"));
        return;
    }

    const double vMax = qMax(qAbs(m_pIn), qAbs(m_pOut)) * 1.15 + 1.0e-9;
    const double vMin = qMin(0.0, qMin(m_pIn, m_pOut)) * 1.15 - 1.0e-9;
    const double span = qMax(vMax - vMin, 1.0e-6);

    // 三条水平参考网格
    p.setPen(QColor(225, 229, 235));
    for (int i = 0; i <= 3; ++i) {
        const double y = area.bottom() - area.height() * i / 3.0;
        p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        p.setPen(QColor(120, 128, 140));
        const double val = vMin + span * i / 3.0;
        p.drawText(QRectF(4, y - 9, 50, 18), Qt::AlignRight | Qt::AlignVCenter, fmt(val, 3));
        p.setPen(QColor(225, 229, 235));
    }

    const auto mapY = [&](double v) {
        return area.bottom() - (v - vMin) / span * area.height();
    };
    const QPointF left(area.left(), mapY(m_pIn));
    const QPointF right(area.right(), mapY(m_pOut));

    QPen pen(QColor(28, 110, 200), 2.4);
    p.setPen(pen);
    p.drawLine(left, right);

    p.setBrush(QColor(28, 110, 200));
    p.drawEllipse(left, 4, 4);
    p.drawEllipse(right, 4, 4);
    p.setPen(QColor(35, 45, 60));
    p.drawText(QRectF(area.left() + 6, left.y() - 22, 180, 18), Qt::AlignLeft,
               QStringLiteral("入口 Δp = %1").arg(fmt(m_pIn, 4)));
    p.drawText(QRectF(area.right() - 190, right.y() - 22, 184, 18), Qt::AlignRight,
               QStringLiteral("出口 Δp = %1").arg(fmt(m_pOut, 4)));
}

// ============================ PipeWizardDialog ============================

PipeWizardDialog::PipeWizardDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(QStringLiteral("压力管道应力分析 - PipeStress（V1.1 全模块联调 · 模型/网格三维预览）"));
    setMinimumSize(1060, 720);
    resize(1120, 780);
    buildUi();
    loadDefaults();
    m_solver = new CalculiXProcess(this);
    connect(m_solver, &CalculiXProcess::finished, this,
            [this](const QJsonObject &result) { onSolverFinished(result); });
    connect(m_solver, &CalculiXProcess::failed, this,
            [this](const QString &code, const QString &message) { onSolverFailed(code, message); });
    updateFlowButtons();
}

QLineEdit *PipeWizardDialog::makeEdit(const QString &text, int minWidth)
{
    auto *edit = new QLineEdit(text);
    edit->setMinimumWidth(minWidth);
    edit->setMaxLength(32);
    return edit;
}

void PipeWizardDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    m_banner = new QLabel(this);
    m_banner->setWordWrap(true);
    m_banner->setTextFormat(Qt::RichText);
    m_banner->setText(QStringLiteral(
        "<b>压力管道应力分析（PipeStress）</b>　"
        "<span style='color:#4a5568;'>按《需求规格 v1.3》：压力由流体工况计算得到，界面不提供管内压力直填入口；结构侧只接收净压 Δp = p_abs − p_ext。</span>"));
    root->addWidget(m_banner);

    auto *body = new QHBoxLayout();
    body->setSpacing(12);
    root->addLayout(body, 1);

    m_steps = new QListWidget(this);
    m_steps->addItem(QStringLiteral("1  管道几何"));
    m_steps->addItem(QStringLiteral("2  材料与许用应力"));
    m_steps->addItem(QStringLiteral("3  流体工况（压力来源）"));
    m_steps->addItem(QStringLiteral("4  压力结果预览（5 号）"));
    m_steps->addItem(QStringLiteral("5  求解与结果（联调）"));
    m_steps->setFixedWidth(205);
    m_steps->setSpacing(6);
    m_steps->setStyleSheet(QStringLiteral(
        "QListWidget{background:#f5f7fa;border:1px solid #d9dee7;border-radius:6px;padding:6px;}"
        "QListWidget::item{padding:10px 8px;border-radius:4px;}"
        "QListWidget::item:selected{background:#1c6ec8;color:white;}"));
    body->addWidget(m_steps);

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(buildGeometryPage());
    m_stack->addWidget(buildMaterialPage());
    m_stack->addWidget(buildFluidPage());
    m_stack->addWidget(buildPreviewPage());
    m_stack->addWidget(buildHandoffPage());
    body->addWidget(m_stack, 1);

    auto *bottom = new QHBoxLayout();
    m_resetBtn = new QPushButton(QStringLiteral("恢复默认"), this);
    m_previewBtn = new QPushButton(QStringLiteral("校验并计算压力预览"), this);
    m_prevBtn = new QPushButton(QStringLiteral("上一步"), this);
    m_nextBtn = new QPushButton(QStringLiteral("下一步"), this);
    m_closeBtn = new QPushButton(QStringLiteral("关闭"), this);
    m_previewBtn->setStyleSheet(QStringLiteral(
        "QPushButton{background:#1c6ec8;color:white;border:none;border-radius:4px;padding:6px 14px;}"
        "QPushButton:hover{background:#155ba6;}"));
    bottom->addWidget(m_resetBtn);
    bottom->addStretch(1);
    bottom->addWidget(m_previewBtn);
    bottom->addWidget(m_prevBtn);
    bottom->addWidget(m_nextBtn);
    bottom->addWidget(m_closeBtn);
    root->addLayout(bottom);

    connect(m_steps, &QListWidget::currentRowChanged, this, &PipeWizardDialog::onStepClicked);
    connect(m_prevBtn, &QPushButton::clicked, this, &PipeWizardDialog::onPrev);
    connect(m_nextBtn, &QPushButton::clicked, this, &PipeWizardDialog::onNext);
    connect(m_resetBtn, &QPushButton::clicked, this, &PipeWizardDialog::onReset);
    connect(m_previewBtn, &QPushButton::clicked, this, &PipeWizardDialog::onComputePreview);
    connect(m_closeBtn, &QPushButton::clicked, this, &QDialog::close);
}

QWidget *PipeWizardDialog::buildGeometryPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(10, 4, 6, 4);

    auto *box = new QGroupBox(QStringLiteral("管道几何（FR-01 / IH-01、IH-02）"), page);
    auto *form = new QFormLayout(box);
    form->setLabelAlignment(Qt::AlignRight);
    form->setSpacing(12);
    m_D = makeEdit(QStringLiteral("508"));
    m_t = makeEdit(QStringLiteral("10"));
    m_L = makeEdit(QStringLiteral("50000"));
    m_bendAngle = makeEdit(QStringLiteral("90"));
    m_bendRb = makeEdit(QStringLiteral("762"));
    m_hasBranch = new QCheckBox(QStringLiteral("含支管（三通）"), box);
    m_branchDb = makeEdit(QStringLiteral("108"));
    m_branchTb = makeEdit(QStringLiteral("6"));
    m_branchLb = makeEdit(QStringLiteral("1000"));
    m_branchZ = makeEdit(QStringLiteral("25000"));
    for (QLineEdit *edit : {m_branchDb, m_branchTb, m_branchLb, m_branchZ})
        edit->setEnabled(false);
    connect(m_hasBranch, &QCheckBox::toggled, this, [this](bool on) {
        for (QLineEdit *edit : {m_branchDb, m_branchTb, m_branchLb, m_branchZ})
            edit->setEnabled(on);
    });
    form->addRow(QStringLiteral("外径 D："), m_D);
    form->addRow(QStringLiteral("壁厚 t："), m_t);
    form->addRow(QStringLiteral("计算管长 L："), m_L);
    form->addRow(QStringLiteral("弯头角度："), m_bendAngle);
    form->addRow(QStringLiteral("弯头曲率半径 R_b："), m_bendRb);
    form->addRow(QString(), m_hasBranch);
    form->addRow(QStringLiteral("支管外径 D_b："), m_branchDb);
    form->addRow(QStringLiteral("支管壁厚 t_b："), m_branchTb);
    form->addRow(QStringLiteral("支管长度 L_b："), m_branchLb);
    form->addRow(QStringLiteral("支管位置 z_b："), m_branchZ);
    auto *unitHint = new QLabel(QStringLiteral(
        "单位统一为 mm；D 允许 60~2000，t 允许 1~50；t > D/20 仅提示“不满足薄壁假设”，不阻断。"
        "弯头角度仅支持 45° 或 90°；R_b ≥ 1.5D 为长半径，1.0D~1.5D 提示短半径，< 1.0D 拒绝。"
        "勾选支管后填写 D_b/t_b/L_b/z_b（Q-09，FR-01）。"), box);
    unitHint->setWordWrap(true);
    unitHint->setStyleSheet(QStringLiteral("color:#4a5568;"));
    form->addRow(QString(), unitHint);
    lay->addWidget(box);

    m_geoStatus = new QLabel(QStringLiteral("尚未校验"), page);
    m_geoStatus->setWordWrap(true);
    m_geoStatus->setStyleSheet(QStringLiteral("color:#4a5568;"));
    lay->addWidget(m_geoStatus);
    lay->addStretch(1);
    return page;
}

QWidget *PipeWizardDialog::buildMaterialPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(10, 4, 6, 4);

    auto *box = new QGroupBox(QStringLiteral("材料与许用应力（FR-04 / IH-04；Q-04）"), page);
    auto *form = new QFormLayout(box);
    form->setLabelAlignment(Qt::AlignRight);
    form->setSpacing(12);

    m_grade = new QComboBox(box);
    for (int i = 0; i < kGradeCount; ++i)
        m_grade->addItem(QString::fromUtf8(kGrades[i].name));
    m_E = makeEdit(QStringLiteral("210000"));
    m_nu = makeEdit(QStringLiteral("0.3"));
    m_allow = makeEdit(QStringLiteral("137"));
    m_allowSource = new QComboBox(box);
    m_allowSource->addItem(QStringLiteral("ASME B31.3: min(2/3 ReL, 1/3 Rm)"));
    m_allowSource->addItem(QStringLiteral("GB/T 150 温度折减"));
    m_allowSource->addItem(QStringLiteral("用户输入"));

    auto *eRow = new QHBoxLayout();
    eRow->addWidget(m_E, 1);
    eRow->addWidget(new QLabel(QStringLiteral("MPa"), box));
    auto *nuRow = new QHBoxLayout();
    nuRow->addWidget(m_nu, 1);
    nuRow->addWidget(new QLabel(QStringLiteral("无量纲，0 < ν < 0.5"), box));
    auto *allowRow = new QHBoxLayout();
    allowRow->addWidget(m_allow, 1);
    allowRow->addWidget(new QLabel(QStringLiteral("MPa"), box));

    form->addRow(QStringLiteral("材质牌号："), m_grade);
    form->addRow(QStringLiteral("弹性模量 E："), eRow);
    form->addRow(QStringLiteral("泊松比 ν："), nuRow);
    form->addRow(QStringLiteral("许用应力 [σ]："), allowRow);
    form->addRow(QStringLiteral("许用应力依据："), m_allowSource);

    auto *note = new QLabel(QStringLiteral(
        "Q-04：许用应力来源随材料属性一并写入 solveFile.inp / HDF5 / 校核报告，结论不得只写“安全”。"
        "牌号选择会自动回填 E、ν、[σ]；手工修改任一数值后自动切为“自定义”。"), box);
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral("color:#4a5568;"));
    form->addRow(QString(), note);
    lay->addWidget(box);

    m_matStatus = new QLabel(QStringLiteral("尚未校验"), page);
    m_matStatus->setWordWrap(true);
    m_matStatus->setStyleSheet(QStringLiteral("color:#4a5568;"));
    lay->addWidget(m_matStatus);
    lay->addStretch(1);

    connect(m_grade, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int idx) { applyGrade(idx); });
    const auto markCustom = [this]() {
        if (m_updatingUi)
            return;
        m_updatingUi = true;
        m_grade->setCurrentIndex(kGradeCount - 1);
        m_allowSource->setCurrentIndex(2);
        m_updatingUi = false;
    };
    connect(m_E, &QLineEdit::textEdited, this, markCustom);
    connect(m_nu, &QLineEdit::textEdited, this, markCustom);
    connect(m_allow, &QLineEdit::textEdited, this, markCustom);
    return page;
}

QWidget *PipeWizardDialog::buildFluidPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(10, 4, 10, 4);

    auto *box = new QGroupBox(QStringLiteral("流体工况（FR-13/FR-14；压力由本页派生，界面无内压输入框）"), page);
    auto *form = new QFormLayout(box);
    form->setLabelAlignment(Qt::AlignRight);
    form->setSpacing(10);

    m_pExt = makeEdit(QStringLiteral("101.325"));
    auto *pExtRow = new QHBoxLayout();
    pExtRow->addWidget(m_pExt, 1);
    pExtRow->addWidget(new QLabel(QStringLiteral("kPa（默认标准大气压 101.325 kPa，可改 0~10000 kPa）"), box));
    form->addRow(QStringLiteral("外部环境压力 p_ext："), pExtRow);

    m_sourceType = new QComboBox(box);
    m_sourceType->addItem(QStringLiteral("泵扬程 H（m）"));
    m_sourceType->addItem(QStringLiteral("高位槽液位差 h（m）"));
    m_sourceType->addItem(QStringLiteral("系统入口表压 p_in（MPa，表压）"));
    m_sourceType->addItem(QStringLiteral("出口接外部环境（出口表压 0）"));
    form->addRow(QStringLiteral("压力来源（四选一）："), m_sourceType);

    m_sourceValue = makeEdit(QStringLiteral("408"));
    m_sourceUnit = new QLabel(QStringLiteral("m"), box);
    auto *srcRow = new QHBoxLayout();
    srcRow->addWidget(m_sourceValue, 1);
    srcRow->addWidget(m_sourceUnit);
    form->addRow(QStringLiteral("压力来源数值："), srcRow);

    m_medium = new QComboBox(box);
    int cnt = 0;
    const MediumItem *tab = mediumTable(&cnt);
    for (int i = 0; i < cnt; ++i)
        m_medium->addItem(QString::fromUtf8(tab[i].name));
    m_mediumInfo = new QLabel(box);
    m_mediumInfo->setStyleSheet(QStringLiteral("color:#4a5568;"));
    form->addRow(QStringLiteral("介质（液体库）："), m_medium);
    form->addRow(QString(), m_mediumInfo);

    m_Q = makeEdit(QStringLiteral("200"));
    auto *qRow = new QHBoxLayout();
    qRow->addWidget(m_Q, 1);
    qRow->addWidget(new QLabel(QStringLiteral("m³/h（Q 与 v 互算；v 须满足 0 < v ≤ 5 m/s）"), box));
    form->addRow(QStringLiteral("体积流量 Q："), qRow);

    m_elbowCount = makeEdit(QStringLiteral("2"));
    m_elbowZeta = makeEdit(QStringLiteral("0.3"));
    m_otherZeta = makeEdit(QStringLiteral("1.5"));
    m_dz = makeEdit(QStringLiteral("0.0"));
    form->addRow(QStringLiteral("90° 弯头数量："), m_elbowCount);
    form->addRow(QStringLiteral("单个弯头 ζ："), m_elbowZeta);
    form->addRow(QStringLiteral("其他局部阻力 Σζ："), m_otherZeta);
    form->addRow(QStringLiteral("出口相对入口标高差 Δz（m）："), m_dz);

    auto *note = new QLabel(QStringLiteral(
        "说明：ρ、μ、p_v 取所选介质物性（示例库，后续由 5 号液体库扩充）；其他局部阻力默认 1.5 = 入口 0.5 + 出口 1.0。"
        "本页与后续页面均不保存/不传输“管内设计压力”，只输出绝压 p_abs、净压 Δp = p_abs − p_ext 及告警标志。"), box);
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral("color:#4a5568;"));
    form->addRow(QString(), note);
    lay->addWidget(box);

    m_fluidStatus = new QLabel(QStringLiteral("尚未校验"), page);
    m_fluidStatus->setWordWrap(true);
    m_fluidStatus->setStyleSheet(QStringLiteral("color:#4a5568;"));
    lay->addWidget(m_fluidStatus);
    lay->addStretch(1);

    connect(m_sourceType, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { updateSourceUnit(); });
    connect(m_medium, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { updateMediumInfo(); });
    return page;
}

QWidget *PipeWizardDialog::buildPreviewPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(10, 4, 6, 4);
    auto *hint = new QLabel(QStringLiteral(
        "压力结果预览（数据源：5 号 PVFluid 正式计算；5 号液体库无对应介质的“海水/原油”回退界面预览并在告警中标注）"), page);
    hint->setStyleSheet(QStringLiteral("color:#4a5568;"));
    lay->addWidget(hint);

    auto *row = new QHBoxLayout();
    m_previewText = new QTextEdit(page);
    m_previewText->setReadOnly(true);
    m_previewText->setMinimumHeight(380);
    QFont mono(QStringLiteral("Consolas"));
    mono.setPointSize(10);
    m_previewText->setFont(mono);
    row->addWidget(m_previewText, 5);

    m_plot = new PressurePlot(page);
    row->addWidget(m_plot, 4);
    lay->addLayout(row, 1);
    return page;
}

QWidget *PipeWizardDialog::buildHandoffPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(10, 4, 6, 4);
    auto *hint = new QLabel(QStringLiteral(
        "求解与结果（V1.1 起接入：3 号 OCC/gmsh 建模网格 → 4 号 CalculiX 求解 → 6 号后处理云图 → 7 号 HDF5/CSV/报告；"
        "V1.1 新增右侧模型/网格三维预览）"), page);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color:#4a5568;"));
    lay->addWidget(hint);

    auto *row = new QHBoxLayout();
    m_handoffText = new QTextEdit(page);
    m_handoffText->setReadOnly(true);
    m_handoffText->setMinimumHeight(320);
    QFont mono(QStringLiteral("Consolas"));
    mono.setPointSize(9);
    m_handoffText->setFont(mono);
    row->addWidget(m_handoffText, 3);

    auto *right = new QVBoxLayout();
    right->setSpacing(4);
    m_modelView = new PVModelView(page);
    m_modelView->setMinimumHeight(320);
    right->addWidget(m_modelView, 1);
    m_exagCheck = new QCheckBox(QStringLiteral("径向放大显示（长径比大时便于观察，仅示意、不改变网格数据）"), page);
    m_exagCheck->setChecked(true);
    m_exagCheck->setToolTip(QStringLiteral("关闭后按真实比例 1:1 显示（长直管将被压缩成细长条）"));
    right->addWidget(m_exagCheck);
    row->addLayout(right, 4);
    lay->addLayout(row, 1);
    connect(m_exagCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_modelView)
            m_modelView->setExaggerateRadial(on);
    });

    auto *btns = new QHBoxLayout();
    m_meshBtn = new QPushButton(QStringLiteral("① 生成模型/网格（3 号）"), page);
    m_solveBtn = new QPushButton(QStringLiteral("② 运行 CalculiX（4 号）"), page);
    m_postBtn = new QPushButton(QStringLiteral("③ 应力云图（6 号）"), page);
    m_exportBtn = new QPushButton(QStringLiteral("④ 保存/导出（7 号）"), page);
    m_meshBtn->setToolTip(QStringLiteral("调用 PVGeometry：build → suggestParams → mesh(C3D8) → 导出 model.inp"));
    m_solveBtn->setToolTip(QStringLiteral("调用 PVSolver/OperatorsModel：写配置 → calculix_solver.py → ccx.exe → 解析 frd/dat"));
    m_postBtn->setToolTip(QStringLiteral("打开 PVPostWindow 加载 result_<job>.csv 并显示应力云图"));
    m_exportBtn->setToolTip(QStringLiteral("调用 PVProject：HDF5 工程文件 + pressure/result CSV + Markdown 校核报告"));
    for (QPushButton *b : {m_meshBtn, m_solveBtn, m_postBtn, m_exportBtn})
        btns->addWidget(b);
    lay->addLayout(btns);
    connect(m_meshBtn, &QPushButton::clicked, this, &PipeWizardDialog::onBuildMesh);
    connect(m_solveBtn, &QPushButton::clicked, this, &PipeWizardDialog::onRunSolver);
    connect(m_postBtn, &QPushButton::clicked, this, &PipeWizardDialog::onOpenPost);
    connect(m_exportBtn, &QPushButton::clicked, this, &PipeWizardDialog::onExport);
    return page;
}

// ============================ 默认值与联动 ============================

void PipeWizardDialog::loadDefaults()
{
    m_updatingUi = true;
    m_D->setText(QStringLiteral("508"));
    m_t->setText(QStringLiteral("10"));
    m_L->setText(QStringLiteral("50000"));
    m_bendAngle->setText(QStringLiteral("90"));
    m_bendRb->setText(QStringLiteral("762"));
    m_hasBranch->setChecked(false);
    m_branchDb->setText(QStringLiteral("108"));
    m_branchTb->setText(QStringLiteral("6"));
    m_branchLb->setText(QStringLiteral("1000"));
    m_branchZ->setText(QStringLiteral("25000"));

    m_grade->setCurrentIndex(0);
    m_E->setText(QStringLiteral("210000"));
    m_nu->setText(QStringLiteral("0.3"));
    m_allow->setText(QStringLiteral("137"));
    m_allowSource->setCurrentIndex(0);

    m_pExt->setText(QStringLiteral("101.325"));
    m_sourceType->setCurrentIndex(0);
    m_sourceValue->setText(QStringLiteral("408"));
    m_medium->setCurrentIndex(0);
    m_mediumName = QStringLiteral("水");
    m_rho = 998.0;
    m_mu = 1.0e-3;
    m_pvKPa = 2.34;
    m_Q->setText(QStringLiteral("200"));
    m_elbowCount->setText(QStringLiteral("2"));
    m_elbowZeta->setText(QStringLiteral("0.3"));
    m_otherZeta->setText(QStringLiteral("1.5"));
    m_dz->setText(QStringLiteral("0.0"));

    for (QLineEdit *edit : findChildren<QLineEdit *>()) {
        edit->setStyleSheet(QString());
        edit->setToolTip(QString());
    }
    m_geoStatus->setText(QStringLiteral("尚未校验"));
    m_matStatus->setText(QStringLiteral("尚未校验"));
    m_fluidStatus->setText(QStringLiteral("尚未校验"));
    m_geoStatus->setStyleSheet(QStringLiteral("color:#4a5568;"));
    m_matStatus->setStyleSheet(QStringLiteral("color:#4a5568;"));
    m_fluidStatus->setStyleSheet(QStringLiteral("color:#4a5568;"));

    m_lastFluid = FluidPreviewResult();
    m_fluidResult = FluidBackendResult();
    m_hasPreview = false;
    m_mesh = MeshData();
    m_meshReady = false;
    if (m_modelView)
        m_modelView->clear();
    m_solverDone = false;
    m_solverBusy = false;
    m_modelInpPath.clear();
    m_resultCsvPath.clear();
    m_solverJson = QJsonObject();
    m_pipelineLog.clear();
    m_updatingUi = false;

    updateSourceUnit();
    updateMediumInfo();
    refreshPreviewView();
    refreshHandoffView();
    updateStepButtons();
    updateFlowButtons();
}

void PipeWizardDialog::applyGrade(int index)
{
    if (m_updatingUi || index < 0 || index >= kGradeCount - 1)
        return;
    m_updatingUi = true;
    m_E->setText(fmt(kGrades[index].E, 0));
    m_nu->setText(fmt(kGrades[index].nu, 2));
    m_allow->setText(fmt(kGrades[index].allow, 1));
    m_allowSource->setCurrentIndex(index == 0 ? 0 : 1);
    m_updatingUi = false;
}

void PipeWizardDialog::updateSourceUnit()
{
    const int idx = m_sourceType ? m_sourceType->currentIndex() : 0;
    const bool outlet = (idx == int(PressureSourceType::OutletToAmbient));
    m_sourceValue->setEnabled(!outlet);
    if (outlet) {
        m_sourceUnit->setText(QStringLiteral("出口接外部环境：绝压 = p_ext，表压 0"));
        return;
    }
    m_sourceUnit->setText(idx == int(PressureSourceType::InletPressure)
                              ? QStringLiteral("MPa（表压，相对外部环境）")
                              : QStringLiteral("m（相对外部环境的压头）"));
}

void PipeWizardDialog::updateMediumInfo()
{
    int cnt = 0;
    const MediumItem *tab = mediumTable(&cnt);
    const int idx = m_medium->currentIndex();
    if (idx < 0 || idx >= cnt)
        return;
    m_mediumName = QString::fromUtf8(tab[idx].name);
    m_rho = tab[idx].rho;
    m_mu = tab[idx].mu;
    m_pvKPa = tab[idx].pvKPa;
    m_mediumInfo->setText(QStringLiteral("ρ = %1 kg/m³，μ = %2 Pa·s，饱和蒸气压 p_v = %3 kPa（绝压）")
                              .arg(fmt(m_rho, 1), QString::number(m_mu, 'e', 2), fmt(m_pvKPa, 2)));
}

// ============================ 校验与数据收集 ============================

bool PipeWizardDialog::readField(QLineEdit *edit, const QString &field, const QString &unit,
                                 double min, double max, bool minIncl, bool maxIncl,
                                 double *out, PV::CheckResult &check)
{
    const QString norm = normalizeNumberText(edit->text());
    if (norm != edit->text())
        edit->setText(norm);
    PV::Validator validator;
    const PV::CheckResult single = validator.validateNumber(field, norm, unit, min, max, minIncl, maxIncl);
    check.issues.append(single.issues);
    if (single.hasBlocker())
        return false;
    if (out)
        *out = norm.toDouble();
    return true;
}

void PipeWizardDialog::markField(QLineEdit *edit, const PV::CheckResult &check, const QString &field)
{
    QString err;
    for (const PV::Issue &issue : check.issues) {
        if (issue.field == field && issue.blocking) {
            err = issue.message;
            break;
        }
    }
    if (err.isEmpty()) {
        edit->setStyleSheet(QString());
        edit->setToolTip(QString());
    } else {
        edit->setStyleSheet(QStringLiteral("QLineEdit{border:1px solid #d03b3b;background:#fff2f2;border-radius:3px;padding:3px;}"));
        edit->setToolTip(err);
    }
}

bool PipeWizardDialog::collectGeometry(PipeGeometry *out, PV::CheckResult &check)
{
    double D = 0.0, t = 0.0, L = 0.0, bendAngle = 0.0, bendRb = 0.0;
    const bool okD = readField(m_D, QStringLiteral("外径"), QStringLiteral("mm"), 60.0, 2000.0, true, true, &D, check);
    const bool okT = readField(m_t, QStringLiteral("壁厚"), QStringLiteral("mm"), 1.0, 50.0, true, true, &t, check);
    const bool okL = readField(m_L, QStringLiteral("计算管长"), QStringLiteral("mm"), 0.0, 1.0e6, false, true, &L, check);
    const bool okAngle = readField(m_bendAngle, QStringLiteral("弯头角度"), QStringLiteral("°"), 45.0, 90.0, true, true, &bendAngle, check);
    const bool okRb = readField(m_bendRb, QStringLiteral("弯头曲率半径"), QStringLiteral("mm"), 0.0, 1.0e5, false, true, &bendRb, check);
    if (okD && okT) {
        PV::Validator validator;
        const PV::CheckResult g = validator.validateGeometry(D, t);
        check.issues.append(g.issues);
        if (t >= D / 2.0) {
            check.add(PV::ErrorCode::E001_OutOfRange, PV::Severity::Error, QStringLiteral("壁厚"),
                      QStringLiteral("壁厚 t = %1 mm 必须小于外径的一半（%2 mm），请检查几何参数")
                          .arg(fmt(t, 2), fmt(D / 2.0, 2)), true);
        }
    }
    if (okAngle && std::fabs(bendAngle - 45.0) > 1e-9 && std::fabs(bendAngle - 90.0) > 1e-9) {
        check.add(PV::ErrorCode::E008_ElbowRadius, PV::Severity::Error, QStringLiteral("弯头角度"),
                  QStringLiteral("弯头角度仅支持 45° 或 90°，当前为 %1°").arg(fmt(bendAngle, 1)), true);
    }
    if (okD && okRb) {
        PV::Validator validator;
        check.issues.append(validator.validateElbow(bendRb, D).issues);
    }
    bool hasBranch = m_hasBranch->isChecked();
    double db = 0.0, tb = 0.0, lb = 0.0, bz = 0.0;
    bool okDb = true, okTb = true, okLb = true, okBz = true;
    if (hasBranch) {
        okDb = readField(m_branchDb, QStringLiteral("支管外径"), QStringLiteral("mm"), 0.0, 2000.0, false, true, &db, check);
        okTb = readField(m_branchTb, QStringLiteral("支管壁厚"), QStringLiteral("mm"), 0.0, 50.0, false, true, &tb, check);
        okLb = readField(m_branchLb, QStringLiteral("支管长度"), QStringLiteral("mm"), 0.0, 1.0e6, false, true, &lb, check);
        okBz = readField(m_branchZ, QStringLiteral("支管位置"), QStringLiteral("mm"), 0.0, 1.0e6, true, true, &bz, check);
        if (okDb && okD && db > D)
            check.add(PV::ErrorCode::E001_OutOfRange, PV::Severity::Error, QStringLiteral("支管外径"),
                      QStringLiteral("支管外径 D_b = %1 mm 不能大于主管外径 D = %2 mm").arg(fmt(db, 1), fmt(D, 1)), true);
        if (okTb && okDb && tb >= db / 2.0)
            check.add(PV::ErrorCode::E001_OutOfRange, PV::Severity::Error, QStringLiteral("支管壁厚"),
                      QStringLiteral("支管壁厚 t_b = %1 mm 必须小于支管外径的一半（%2 mm）").arg(fmt(tb, 2), fmt(db / 2.0, 2)), true);
        if (okBz && okL && (bz <= 0.0 || bz >= L))
            check.add(PV::ErrorCode::E001_OutOfRange, PV::Severity::Error, QStringLiteral("支管位置"),
                      QStringLiteral("支管位置 z_b = %1 mm 必须位于主管长度 (0, %2) mm 内").arg(fmt(bz, 1), fmt(L, 1)), true);
        else if (okBz && okDb && okL && (bz <= db / 2.0 || bz >= L - db / 2.0))
            check.add(PV::ErrorCode::E001_OutOfRange, PV::Severity::Error, QStringLiteral("支管位置"),
                      QStringLiteral("支管位置需避开主管端面（%1 < z_b < %2 mm）").arg(fmt(db / 2.0, 1), fmt(L - db / 2.0, 1)), true);
    }
    markField(m_D, check, QStringLiteral("外径"));
    markField(m_t, check, QStringLiteral("壁厚"));
    markField(m_L, check, QStringLiteral("计算管长"));
    markField(m_bendAngle, check, QStringLiteral("弯头角度"));
    markField(m_bendRb, check, QStringLiteral("弯头曲率半径"));
    if (hasBranch) {
        markField(m_branchDb, check, QStringLiteral("支管外径"));
        markField(m_branchTb, check, QStringLiteral("支管壁厚"));
        markField(m_branchLb, check, QStringLiteral("支管长度"));
        markField(m_branchZ, check, QStringLiteral("支管位置"));
    }
    if (check.hasBlocker())
        return false;
    out->D = D;
    out->t = t;
    out->L = L;
    out->bendAngleDeg = bendAngle;
    out->bendRb = bendRb;
    out->hasBranch = hasBranch;
    out->branchDb = hasBranch ? db : 0.0;
    out->branchTb = hasBranch ? tb : 0.0;
    out->branchLb = hasBranch ? lb : 0.0;
    out->branchZ = hasBranch ? bz : 0.0;
    return true;
}

bool PipeWizardDialog::collectMaterial(MaterialInput *out, PV::CheckResult &check)
{
    double E = 0.0, nu = 0.0, allow = 0.0;
    const bool okE = readField(m_E, QStringLiteral("弹性模量"), QStringLiteral("MPa"), 0.0, PV::Rules::EMax, false, true, &E, check);
    const bool okNu = readField(m_nu, QStringLiteral("泊松比"), QString(), 0.0, 0.5, false, false, &nu, check);
    (void)readField(m_allow, QStringLiteral("许用应力"), QStringLiteral("MPa"), 0.0, 1000.0, false, true, &allow, check);
    if (okE && okNu) {
        PV::Validator validator;
        const PV::CheckResult m = validator.validateMaterial(E, nu);
        // 避免与 validateNumber 重复报同一字段：仅追加 validateMaterial 的告警/未覆盖错误
        for (const PV::Issue &issue : m.issues) {
            if (issue.field == QStringLiteral("弹性模量") && !okE)
                continue;
            if (issue.field == QStringLiteral("泊松比") && !okNu)
                continue;
            check.issues.append(issue);
        }
    }
    markField(m_E, check, QStringLiteral("弹性模量"));
    markField(m_nu, check, QStringLiteral("泊松比"));
    markField(m_allow, check, QStringLiteral("许用应力"));
    if (check.hasBlocker())
        return false;
    out->grade = m_grade->currentText();
    out->E = E;
    out->nu = nu;
    out->allowable = allow;
    out->allowableSource = m_allowSource->currentText();
    return true;
}

bool PipeWizardDialog::collectFluid(FluidCaseInput *out, PV::CheckResult &check)
{
    FluidCaseInput f;
    f.mediumIndex = m_medium->currentIndex();
    f.medium = m_mediumName;
    f.rho = m_rho;
    f.mu = m_mu;
    f.pvKPa = m_pvKPa;
    f.sourceType = PressureSourceType(qBound(0, m_sourceType->currentIndex(), 3));

    double pExt = 0.0, Q = 0.0, elbowCount = 0.0, elbowZeta = 0.0, otherZeta = 0.0, dz = 0.0;
    (void)readField(m_pExt, QStringLiteral("外部环境压力"), QStringLiteral("kPa"), 0.0, 10000.0, true, true, &pExt, check);
    (void)readField(m_Q, QStringLiteral("体积流量"), QStringLiteral("m³/h"), 0.0, 1.0e6, false, true, &Q, check);
    const bool okN = readField(m_elbowCount, QStringLiteral("弯头数量"), QStringLiteral("个"), 0.0, 100.0, true, true, &elbowCount, check);
    (void)readField(m_elbowZeta, QStringLiteral("单个弯头ζ"), QString(), 0.0, 50.0, true, true, &elbowZeta, check);
    (void)readField(m_otherZeta, QStringLiteral("其他局部阻力"), QString(), 0.0, 100.0, true, true, &otherZeta, check);
    (void)readField(m_dz, QStringLiteral("标高差"), QStringLiteral("m"), -1000.0, 1000.0, true, true, &dz, check);

    if (okN && std::fmod(elbowCount, 1.0) != 0.0) {
        check.add(PV::ErrorCode::E001_OutOfRange, PV::Severity::Error, QStringLiteral("弯头数量"),
                  QStringLiteral("弯头数量必须为非负整数，当前为 %1").arg(fmt(elbowCount, 2)), true);
    }

    double srcVal = 0.0;
    bool okSrc = true;
    if (f.sourceType == PressureSourceType::OutletToAmbient) {
        srcVal = 0.0;
    } else if (f.sourceType == PressureSourceType::InletPressure) {
        okSrc = readField(m_sourceValue, QStringLiteral("入口表压"), QStringLiteral("MPa"), 0.0, PV::Rules::PMax, true, true, &srcVal, check);
    } else {
        okSrc = readField(m_sourceValue, QStringLiteral("压力来源数值"), QStringLiteral("m"), 0.0, 2000.0, true, true, &srcVal, check);
    }

    markField(m_pExt, check, QStringLiteral("外部环境压力"));
    markField(m_Q, check, QStringLiteral("体积流量"));
    markField(m_elbowCount, check, QStringLiteral("弯头数量"));
    markField(m_elbowZeta, check, QStringLiteral("单个弯头ζ"));
    markField(m_otherZeta, check, QStringLiteral("其他局部阻力"));
    markField(m_dz, check, QStringLiteral("标高差"));
    markField(m_sourceValue, check, QStringLiteral("入口表压"));

    if (check.hasBlocker())
        return false;

    f.pExtKPa = pExt;
    f.sourceValue = srcVal;
    f.Q = Q;
    f.elbowCount = int(elbowCount);
    f.elbowZeta = elbowZeta;
    f.otherZeta = otherZeta;
    f.deltaZ = dz;
    *out = f;
    return true;
}

// ============================ 校验步骤与预览 ============================

bool PipeWizardDialog::validateStep(int step, bool showMessage)
{
    PV::CheckResult check;
    bool ok = false;
    if (step == 0) {
        PipeGeometry g;
        ok = collectGeometry(&g, check);
    } else if (step == 1) {
        MaterialInput m;
        ok = collectMaterial(&m, check);
    } else if (step == 2) {
        PipeGeometry g = geometryInput();
        FluidCaseInput f;
        ok = collectFluid(&f, check);
        if (ok) {
            FluidBackendResult r = computeFluidPressure(g, f);
            if (!r.ok) {
                check.add(PV::ErrorCode::E001_OutOfRange, PV::Severity::Error,
                          QStringLiteral("流体工况"), r.error, true);
                ok = false;
            } else {
                m_lastFluid = r.preview;
                m_fluidResult = r;
                m_hasPreview = true;
            }
        }
    } else {
        ok = m_hasPreview;
    }

    // 页面状态提示
    const QString okStyle = QStringLiteral("color:#1c7a3a;font-weight:600;");
    const QString warnStyle = QStringLiteral("color:#a26a00;font-weight:600;");
    const QString errStyle = QStringLiteral("color:#c0392b;font-weight:600;");
    QStringList warns;
    for (const PV::Issue &issue : check.issues) {
        if (!issue.blocking)
            warns << QStringLiteral("[%1] %2").arg(PV::codeString(issue.code), issue.message);
    }
    if (step == 2 && m_hasPreview) {
        warns << m_lastFluid.warnings;
    }
    QLabel *status = step == 0 ? m_geoStatus : (step == 1 ? m_matStatus : m_fluidStatus);
    if (!ok) {
        QString firstErr;
        for (const PV::Issue &issue : check.issues) {
            if (issue.blocking) {
                firstErr = QStringLiteral("[%1] %2").arg(PV::codeString(issue.code), issue.message);
                break;
            }
        }
        status->setText(firstErr.isEmpty() ? QStringLiteral("校验未通过") : firstErr);
        status->setStyleSheet(errStyle);
    } else if (!warns.isEmpty()) {
        status->setText(QStringLiteral("校验通过（有告警）：\n") + warns.join(QStringLiteral("\n")));
        status->setStyleSheet(warnStyle);
    } else {
        status->setText(QStringLiteral("✓ 校验通过"));
        status->setStyleSheet(okStyle);
    }

    if (!ok && showMessage) {
        QString msg = check.summary();
        if (msg.isEmpty())
            msg = status->text();
        QMessageBox::warning(this, QStringLiteral("输入校验未通过"), msg);
    }
    return ok;
}

bool PipeWizardDialog::runPreview(QString *errorSummary, QStringList *warnings)
{
    PV::CheckResult all;
    PipeGeometry g;
    MaterialInput m;
    FluidCaseInput f;
    if (!collectGeometry(&g, all) || !collectMaterial(&m, all) || !collectFluid(&f, all)) {
        if (errorSummary)
            *errorSummary = all.summary();
        return false;
    }
    FluidBackendResult r = computeFluidPressure(g, f);
    if (!r.ok) {
        if (errorSummary)
            *errorSummary = r.error;
        return false;
    }
    m_lastFluid = r.preview;
    m_fluidResult = r;
    m_hasPreview = true;
    if (warnings)
        *warnings = r.preview.warnings;
    return true;
}

void PipeWizardDialog::refreshPreviewView()
{
    if (!m_hasPreview) {
        m_previewText->setPlainText(QStringLiteral(
            "尚未计算。\n\n请依次填写“管道几何”“材料与许用应力”“流体工况”，\n"
            "然后点击下方“校验并计算压力预览”。\n\n"
            "注意：界面不提供管内压力直填入口；压力由流体工况计算得到。"));
        m_plot->setData(0.0, 0.0, false);
        return;
    }

    const PipeGeometry g = geometryInput();
    const FluidCaseInput f = fluidInput();
    const FluidPreviewResult &r = m_lastFluid;
    const double sumZeta = double(f.elbowCount) * f.elbowZeta + f.otherZeta;
    const double liftMPa = f.rho * 9.81 * f.deltaZ / 1.0e6;

    QStringList lines;
    lines << QStringLiteral("══════ 压力结果预览（%1）══════")
                 .arg(m_fluidResult.official
                          ? QStringLiteral("数据源：5 号 PVFluid（Python 子进程 solve）")
                          : QStringLiteral("数据源：2 号界面预览算法（5 号液体库无该介质，B-009）"));
    lines << QStringLiteral("【输入】D=%1 mm  t=%2 mm  L=%3 m  Di=%4 mm")
                 .arg(fmt(g.D, 1), fmt(g.t, 1), fmt(g.L / 1000.0, 2), fmt(r.Di, 1));
    lines << QStringLiteral("【流体工况】介质=%1  ρ=%2 kg/m³  μ=%3 Pa·s  p_v=%4 kPa(绝压)  Q=%5 m³/h")
                 .arg(f.medium, fmt(f.rho, 1), QString::number(f.mu, 'e', 2), fmt(f.pvKPa, 2), fmt(f.Q, 2));
    QString srcDesc;
    switch (f.sourceType) {
    case PressureSourceType::PumpHead: srcDesc = QStringLiteral("泵扬程 H=%1 m").arg(fmt(f.sourceValue, 2)); break;
    case PressureSourceType::TankLevel: srcDesc = QStringLiteral("高位槽液位差 h=%1 m").arg(fmt(f.sourceValue, 2)); break;
    case PressureSourceType::InletPressure: srcDesc = QStringLiteral("系统入口表压 p_in=%1 MPa").arg(fmt(f.sourceValue, 4)); break;
    case PressureSourceType::OutletToAmbient: srcDesc = QStringLiteral("出口接外部环境（出口表压 0）"); break;
    }
    lines << QStringLiteral("【压力来源】%1；外部环境压力 p_ext=%2 kPa（%3 MPa）；标高差 Δz=%4 m")
                 .arg(srcDesc, fmt(f.pExtKPa, 3), fmt(f.pExtKPa / 1000.0, 6), fmt(f.deltaZ, 2));
    lines << QStringLiteral("【流动参数】v=%1 m/s   Re=%2（%3）   λ=%4")
                 .arg(fmt(r.v, 4), QString::number(r.Re, 'f', 1), r.regime, fmt(r.lambda, 5));
    lines << QStringLiteral("【压降分解】沿程 Δp_f=%1 MPa（%2 Pa）；局部 Δp_m=%3 MPa（%4 Pa）；合计 %5 MPa")
                 .arg(QString::number(r.dpF_MPa, 'e', 3), fmt(r.dpF_MPa * 1.0e6, 2),
                      QString::number(r.dpM_MPa, 'e', 3), fmt(r.dpM_MPa * 1.0e6, 2), fmt(r.dpTotal_MPa, 6));
    lines << QStringLiteral("           局部阻力 Σζ=%1（%2 个弯头 × %3 + 其他 %4）；位差压头 ρgΔz=%5 MPa")
                 .arg(fmt(sumZeta, 2)).arg(f.elbowCount).arg(fmt(f.elbowZeta, 2), fmt(f.otherZeta, 2), fmt(liftMPa, 6));
    lines << QString();
    lines << QStringLiteral("【压力口径】内部统一按绝压；结构侧只用净压 Δp = p_abs − p_ext");
    lines << QStringLiteral("  入口绝压 p_abs=%1 MPa   入口净压 Δp=%2 MPa").arg(fmt(r.pAbsIn, 6), fmt(r.pGaugeIn, 6));
    lines << QStringLiteral("  出口绝压 p_abs=%1 MPa   出口净压 Δp=%2 MPa").arg(fmt(r.pAbsOut, 6), fmt(r.pGaugeOut, 6));
    lines << QStringLiteral("  全线最小绝压 p_abs,min=%1 MPa；汽蚀余量 = p_abs,min − (p_v + 30 kPa) = %2 MPa")
                 .arg(fmt(r.pAbsMin, 6), fmt(r.cavitationMargin, 6));
    const QString cav = r.cavitationRisk ? QStringLiteral("不通过（汽蚀风险，PV-E009 告警）") : QStringLiteral("通过");
    lines << QStringLiteral("【汽蚀校核 FR-14】%1").arg(cav);
    if (r.warnings.isEmpty())
        lines << QStringLiteral("【告警】无");
    else
        lines << QStringLiteral("【告警】") << r.warnings;
    lines << QStringLiteral("【传递下游】逐段净压 Δp_i（本预览单段：入口→出口线性分布）；不含“管内设计压力”输入项。");
    m_previewText->setPlainText(lines.join(QStringLiteral("\n")));
    m_plot->setData(r.pGaugeIn, r.pGaugeOut, true);

    if (r.cavitationRisk || r.externalPressureWarn)
        m_banner->setText(QStringLiteral("<b>压力结果预览</b>　<span style='color:#a26a00;'>存在告警（见预览区），告警不阻断，但须写入报告结论页。</span>"));
    else
        m_banner->setText(QStringLiteral("<b>压力结果预览</b>　<span style='color:#1c7a3a;'>计算完成：入口净压 %1 MPa → 出口净压 %2 MPa</span>")
                              .arg(fmt(r.pGaugeIn, 4), fmt(r.pGaugeOut, 4)));
}

void PipeWizardDialog::refreshHandoffView()
{
    if (!m_hasPreview) {
        QStringList lines;
        lines << QStringLiteral(
            "尚未计算压力预览。\n\n按顺序完成前三步后，本页显示将传给 4 号 CalculiX 封装模块的数据摘要：\n"
            "  几何 D/t/L → 3 号建模/网格\n  材料 E/ν/[σ] 与许用应力依据 → 4 号写入 *MATERIAL\n"
            "  净压 Δp_i、告警标志、p_ext → 4 号写入 solveFile.inp 压力边界\n"
            "  结果 .frd/.dat → 6 号云图与路径曲线 → 7 号 HDF5/CSV/报告");
        if (!m_pipelineLog.isEmpty()) {
            lines << QString();
            lines << QStringLiteral("── 已执行的联调流水线 ──");
            lines << m_pipelineLog;
        }
        m_handoffText->setPlainText(lines.join(QStringLiteral("\n")));
        return;
    }
    const PipeGeometry g = geometryInput();
    const MaterialInput m = materialInput();
    const FluidCaseInput f = fluidInput();
    const FluidPreviewResult &r = m_lastFluid;
    QStringList lines;
    lines << QStringLiteral("【2 号界面 → 下游模块 数据交接摘要（接口规范 v1.0）】");
    lines << QStringLiteral("工程单位：mm–N–MPa–s–t；管轴：全局 Z；外部环境 p_ext = %1 MPa").arg(fmt(f.pExtKPa / 1000.0, 6));
    lines << QString();
    lines << QStringLiteral("▸ 3 号（建模/网格）：D=%1 mm，t=%2 mm，L=%3 mm；弯头 %4°、R_b=%5 mm（%6D）")
                 .arg(fmt(g.D, 1), fmt(g.t, 1), fmt(g.L, 1),
                      fmt(g.bendAngleDeg, 0), fmt(g.bendRb, 1), fmt(g.bendRb / g.D, 2));
    if (g.hasBranch) {
        lines << QStringLiteral("   支管（三通）：D_b=%1 mm，t_b=%2 mm，L_b=%3 mm，位置 z_b=%4 mm")
                     .arg(fmt(g.branchDb, 1), fmt(g.branchTb, 1), fmt(g.branchLb, 1), fmt(g.branchZ, 1));
    }
    lines << QStringLiteral("▸ 4 号（CalculiX 封装）：E=%1 MPa，ν=%2，密度按牌号；许用应力 [σ]=%3 MPa（依据：%4）")
                 .arg(fmt(m.E, 1), fmt(m.nu, 3), fmt(m.allowable, 2), m.allowableSource);
    lines << QStringLiteral("   压力边界（只用净压）：入口 Δp=%1 MPa，出口 Δp=%2 MPa；p_abs: %3 → %4 MPa；p_ext=%5 MPa")
                 .arg(fmt(r.pGaugeIn, 6), fmt(r.pGaugeOut, 6), fmt(r.pAbsIn, 6), fmt(r.pAbsOut, 6), fmt(f.pExtKPa / 1000.0, 6));
    lines << QStringLiteral("   流体摘要：介质 %1，v=%2 m/s，Re=%3（%4），Σζ=%5，沿程损失=%6 Pa，局部损失=%7 Pa")
                 .arg(f.medium, fmt(r.v, 4), QString::number(r.Re, 'f', 0), r.regime,
                      fmt(double(f.elbowCount) * f.elbowZeta + f.otherZeta, 2),
                      fmt(r.dpF_MPa * 1.0e6, 2), fmt(r.dpM_MPa * 1.0e6, 2));
    lines << QStringLiteral("   告警标志：汽蚀 PV-E009=%1；外压/负净压 PV-E010=%2")
                 .arg(r.cavitationRisk ? QStringLiteral("是") : QStringLiteral("否"),
                      r.externalPressureWarn ? QStringLiteral("是") : QStringLiteral("否"));
    lines << QStringLiteral("▸ 调用约定：ccx.exe -i <job>，输出 <job>.frd/.dat/.sta（V1.1 已由下方按钮实际调用 4 号 CalculiX 适配器）");
    lines << QStringLiteral("▸ 6 号（后处理）：读取 _result.csv/.frd 生成 σ_vm/σ_θ/σ_z 云图、壁厚线性化、压降曲线");
    lines << QStringLiteral("▸ 7 号（集成/数据）：写入 <job>_project.h5、pressure/result CSV 与校核报告");
    lines << QString();
    lines << QStringLiteral("── V1.1 联调流水线（3 号→4 号→6 号→7 号）──");
    if (m_pipelineLog.isEmpty())
        lines << QStringLiteral("  尚未执行。点击下方“① 生成模型/网格”开始。");
    else
        lines << m_pipelineLog;
    lines << QString();
    lines << QStringLiteral("说明：界面输入 D/t/L 决定 3 号建模网格；压力边界取 4 号适配器 net pressure=入口净压 Δp；");
    lines << QStringLiteral("      弯头/三通 gmsh 网格尚未在界面联动（默认按直管 C3D8 网格），见 V1.1 版本说明“已知问题”。");
    m_handoffText->setPlainText(lines.join(QStringLiteral("\n")));
}

// ============================ 导航交互 ============================

void PipeWizardDialog::updateStepButtons()
{
    const int row = m_stack->currentIndex();
    m_prevBtn->setEnabled(row > 0);
    m_nextBtn->setEnabled(row < 4);
    m_nextBtn->setText(row == 3 ? QStringLiteral("下一步：求解接口") : QStringLiteral("下一步"));
}

void PipeWizardDialog::onPrev()
{
    const int row = m_stack->currentIndex();
    if (row <= 0)
        return;
    m_updatingUi = true;
    m_stack->setCurrentIndex(row - 1);
    m_steps->setCurrentRow(row - 1);
    m_updatingUi = false;
    updateStepButtons();
}

void PipeWizardDialog::onNext()
{
    const int row = m_stack->currentIndex();
    if (row >= 4)
        return;
    if (!validateStep(row, true))
        return;
    if (row == 1 && m_hasPreview) {
        // 材料修改后压力预览不依赖材料，仍保留；下游交接摘要会在进入时刷新
    }
    if (row == 2) {
        refreshPreviewView();
        refreshHandoffView();
    }
    m_updatingUi = true;
    m_stack->setCurrentIndex(row + 1);
    m_steps->setCurrentRow(row + 1);
    m_updatingUi = false;
    updateStepButtons();
    if (row + 1 == 4) {
        refreshHandoffView();
        if (!m_meshReady && !m_solverBusy)
            onBuildMesh(); // 进入第 5 页时自动建模/划网格，模型预览立即显示
    }
}

void PipeWizardDialog::onComputePreview()
{
    const int jump[] = {0, 1, 2};
    for (int step : jump) {
        if (!validateStep(step, true)) {
            m_updatingUi = true;
            m_stack->setCurrentIndex(step);
            m_steps->setCurrentRow(step);
            m_updatingUi = false;
            updateStepButtons();
            return;
        }
    }
    refreshPreviewView();
    refreshHandoffView();
    m_updatingUi = true;
    m_stack->setCurrentIndex(3);
    m_steps->setCurrentRow(3);
    m_updatingUi = false;
    updateStepButtons();
}

void PipeWizardDialog::onStepClicked(int row)
{
    if (m_updatingUi || row < 0 || row >= m_stack->count())
        return;
    m_stack->setCurrentIndex(row);
    updateStepButtons();
    if (row == 3)
        refreshPreviewView();
    if (row == 4) {
        refreshHandoffView();
        if (!m_meshReady && !m_solverBusy)
            onBuildMesh(); // 进入第 5 页时自动建模/划网格，模型预览立即显示
    }
}

void PipeWizardDialog::onReset()
{
    loadDefaults();
    m_updatingUi = true;
    m_stack->setCurrentIndex(0);
    m_steps->setCurrentRow(0);
    m_updatingUi = false;
    updateStepButtons();
    m_banner->setText(QStringLiteral(
        "<b>压力管道应力分析（PipeStress）</b>　"
        "<span style='color:#4a5568;'>已恢复默认参数（V-004/V-005 基准：DN500 水，Q=200 m³/h，H=408 m，p_ext=101.325 kPa）。</span>"));
}

// ============================ 对外数据访问 ============================

PipeGeometry PipeWizardDialog::geometryInput() const
{
    PipeGeometry g;
    bool ok = false;
    double v = normalizeNumberText(m_D->text()).toDouble(&ok);
    if (ok && v > 0.0)
        g.D = v;
    v = normalizeNumberText(m_t->text()).toDouble(&ok);
    if (ok && v > 0.0)
        g.t = v;
    v = normalizeNumberText(m_L->text()).toDouble(&ok);
    if (ok && v > 0.0)
        g.L = v;
    v = normalizeNumberText(m_bendAngle->text()).toDouble(&ok);
    if (ok && v > 0.0)
        g.bendAngleDeg = v;
    v = normalizeNumberText(m_bendRb->text()).toDouble(&ok);
    if (ok && v > 0.0)
        g.bendRb = v;
    g.hasBranch = m_hasBranch->isChecked();
    if (g.hasBranch) {
        v = normalizeNumberText(m_branchDb->text()).toDouble(&ok);
        if (ok && v > 0.0)
            g.branchDb = v;
        v = normalizeNumberText(m_branchTb->text()).toDouble(&ok);
        if (ok && v > 0.0)
            g.branchTb = v;
        v = normalizeNumberText(m_branchLb->text()).toDouble(&ok);
        if (ok && v > 0.0)
            g.branchLb = v;
        v = normalizeNumberText(m_branchZ->text()).toDouble(&ok);
        if (ok && v >= 0.0)
            g.branchZ = v;
    }
    return g;
}

MaterialInput PipeWizardDialog::materialInput() const
{
    MaterialInput m;
    bool ok = false;
    double v = normalizeNumberText(m_E->text()).toDouble(&ok);
    if (ok)
        m.E = v;
    v = normalizeNumberText(m_nu->text()).toDouble(&ok);
    if (ok)
        m.nu = v;
    v = normalizeNumberText(m_allow->text()).toDouble(&ok);
    if (ok)
        m.allowable = v;
    m.grade = m_grade->currentText();
    m.allowableSource = m_allowSource->currentText();
    return m;
}

FluidCaseInput PipeWizardDialog::fluidInput() const
{
    FluidCaseInput f;
    f.pExtKPa = normalizeNumberText(m_pExt->text()).toDouble();
    f.sourceType = PressureSourceType(qBound(0, m_sourceType->currentIndex(), 3));
    f.sourceValue = normalizeNumberText(m_sourceValue->text()).toDouble();
    f.mediumIndex = m_medium->currentIndex();
    f.medium = m_mediumName;
    f.rho = m_rho;
    f.mu = m_mu;
    f.pvKPa = m_pvKPa;
    f.Q = normalizeNumberText(m_Q->text()).toDouble();
    f.elbowCount = int(normalizeNumberText(m_elbowCount->text()).toDouble());
    f.elbowZeta = normalizeNumberText(m_elbowZeta->text()).toDouble();
    f.otherZeta = normalizeNumberText(m_otherZeta->text()).toDouble();
    f.deltaZ = normalizeNumberText(m_dz->text()).toDouble();
    return f;
}

// ============================ V1.1 多模块联调 ============================

QString PipeWizardDialog::ensureWorkDir()
{
    if (!m_workDir.isEmpty())
        return m_workDir;
    QString base = QDir(QDir::tempPath()).filePath(QStringLiteral("PVSuite_UI"));
    bool ascii = true;
    for (const QChar ch : base) {
        if (ch.unicode() > 127) {
            ascii = false;
            break;
        }
    }
    if (!ascii)
        base = QStringLiteral("C:/PVSuite_UI");
    QDir().mkpath(base);
    m_workDir = QDir::cleanPath(base);
    return m_workDir;
}

void PipeWizardDialog::appendLog(const QString &line)
{
    const QString stamped = QStringLiteral("[%1] %2")
                                .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")), line);
    m_pipelineLog << stamped;
    refreshHandoffView();
}

void PipeWizardDialog::updateFlowButtons()
{
    if (m_meshBtn)
        m_meshBtn->setEnabled(!m_solverBusy);
    if (m_solveBtn) {
        m_solveBtn->setEnabled(m_meshReady && m_hasPreview && !m_solverBusy);
        m_solveBtn->setText(m_solverBusy ? QStringLiteral("② 求解中…")
                                         : QStringLiteral("② 运行 CalculiX（4 号）"));
    }
    const bool haveResult = m_solverDone && !m_resultCsvPath.isEmpty();
    if (m_postBtn)
        m_postBtn->setEnabled(haveResult);
    if (m_exportBtn)
        m_exportBtn->setEnabled(haveResult);
}

void PipeWizardDialog::onBuildMesh()
{
    if (m_solverBusy)
        return;
    if (!validateStep(0, true)) {
        m_updatingUi = true;
        m_stack->setCurrentIndex(0);
        m_steps->setCurrentRow(0);
        m_updatingUi = false;
        updateStepButtons();
        return;
    }
    const PipeGeometry g = geometryInput();
    ensureWorkDir();

    PV::PVModelBuilder builder;
    PV::BuildResult br = builder.build(g.D, g.t, g.L, {});
    if (!br.ok) {
        appendLog(QStringLiteral("建模失败：%1").arg(QString::fromStdString(br.message)));
        if (!m_selfTest)
            QMessageBox::warning(this, QStringLiteral("3 号建模失败"), QString::fromStdString(br.message));
        else { m_selfTestFailed = true; m_selfTestDone = true; m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n")); }
        return;
    }
    const double hTarget = std::max(0.5, g.t / 2.0); // Q-10：h 为壁厚方向径向单元高度，默认 t/2
    const PV::MeshParams mp = PV::PVModelBuilder::suggestParams(g.D, g.t, g.L, hTarget);
    if (!mp.valid) {
        appendLog(QStringLiteral("网格参数推导失败：h=%1 mm 超出 Q-10 允许范围（0<h≤t/2）").arg(fmt(hTarget, 2)));
        if (!m_selfTest)
            QMessageBox::warning(this, QStringLiteral("网格参数无效"), QStringLiteral("suggestParams 返回无效参数（h=%1 mm）").arg(fmt(hTarget, 2)));
        else { m_selfTestFailed = true; m_selfTestDone = true; m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n")); }
        return;
    }
    PV::MeshData mesh;
    br = builder.mesh(mp, mesh);
    if (!br.ok) {
        appendLog(QStringLiteral("网格划分失败：%1").arg(QString::fromStdString(br.message)));
        if (!m_selfTest)
            QMessageBox::warning(this, QStringLiteral("3 号网格失败"), QString::fromStdString(br.message));
        else { m_selfTestFailed = true; m_selfTestDone = true; m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n")); }
        return;
    }
    PV::MeshQualityReport qr;
    const PV::BuildResult qres = PV::PVModelBuilder::assessMeshQuality(mesh, qr);

    m_modelInpPath = QDir(m_workDir).filePath(QStringLiteral("pipe_ui_model.inp"));
    if (!builder.exportModelInp(mesh, m_modelInpPath.toStdString())) {
        appendLog(QStringLiteral("模型片段导出失败：%1").arg(m_modelInpPath));
        if (!m_selfTest)
            QMessageBox::warning(this, QStringLiteral("导出失败"), QStringLiteral("无法写出模型片段：%1").arg(m_modelInpPath));
        else { m_selfTestFailed = true; m_selfTestDone = true; m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n")); }
        return;
    }
    m_mesh = mesh;
    m_meshReady = true;
    m_solverDone = false;
    m_solverJson = QJsonObject();
    m_resultCsvPath.clear();
    if (m_modelView) {
        m_modelView->setInfoText(QStringLiteral("D=%1 · t=%2 · L=%3 mm · %4 · %5 节点 / %6 单元 · h=%7 mm")
                                     .arg(fmt(g.D, 1), fmt(g.t, 1), fmt(g.L, 1))
                                     .arg(QString::fromStdString(mesh.elementType))
                                     .arg(mesh.nodeCount()).arg(mesh.elementCount())
                                     .arg(fmt(mesh.hMm, 3)));
        m_modelView->setMesh(mesh);
    }
    appendLog(QStringLiteral("3 号 PVGeometry：直管 build(%1,%2,%3) → C3D8 网格 %4 节点 / %5 单元，h=%6 mm（径向层数 %7）")
                  .arg(fmt(g.D, 1), fmt(g.t, 1), fmt(g.L, 1))
                  .arg(mesh.nodeCount()).arg(mesh.elementCount())
                  .arg(fmt(mesh.hMm, 3)).arg(mesh.radialLayers));
    appendLog(QStringLiteral("   网格质量：%1（degenerate=%2，maxVolume=%3 mm³，maxAspectRatio=%4，maxJacobian=%5）")
                  .arg(qres.ok ? QStringLiteral("通过") : QStringLiteral("存在超阈值项"))
                  .arg(qr.degenerate).arg(fmt(qr.maxVolume, 1))
                  .arg(fmt(qr.maxAspectRatio, 2)).arg(fmt(qr.minJacobian, 2)));
    appendLog(QStringLiteral("   模型片段：%1（*SURFACE inner_wall / *NSET left_end,right_end）").arg(m_modelInpPath));
    updateFlowButtons();
}

void PipeWizardDialog::onRunSolver()
{
    if (m_solverBusy)
        return;
    if (!m_meshReady) {
        QMessageBox::information(this, QStringLiteral("尚未网格"), QStringLiteral("请先点击“① 生成模型/网格”。"));
        return;
    }
    if (!m_hasPreview) {
        if (!validateStep(2, true)) {
            QMessageBox::information(this, QStringLiteral("流体工况未就绪"), QStringLiteral("请先完成并校验前三步（尤其流体工况）。"));
            return;
        }
    }
    const MaterialInput mat = materialInput();
    const FluidCaseInput fc = fluidInput();
    const PipeGeometry g = geometryInput();
    ensureWorkDir();

    const double netPressure = std::max(0.0, m_lastFluid.pGaugeIn); // 结构侧净压 Δp（= p_abs − p_ext）
    const double yieldEstimate = std::max(mat.allowable * 1.5, 1.0); // 界面未收集屈服强度，按 1.5×[σ] 估算（见版本说明）
    QJsonObject project;
    project.insert(QStringLiteral("project_id"), QStringLiteral("PIPE-UI-001"));
    project.insert(QStringLiteral("project_name"), QStringLiteral("压力管道应力分析（PVUI 联调）"));
    project.insert(QStringLiteral("created_by"), QStringLiteral("PVUI"));
    project.insert(QStringLiteral("unit_system"), QStringLiteral("N-mm-MPa"));

    QJsonObject model;
    model.insert(QStringLiteral("model_file"), QDir::fromNativeSeparators(m_modelInpPath));
    model.insert(QStringLiteral("model_type"), QStringLiteral("solid_pipe"));
    model.insert(QStringLiteral("outer_diameter_mm"), g.D);
    model.insert(QStringLiteral("wall_thickness_mm"), g.t);
    model.insert(QStringLiteral("length_mm"), g.L);
    model.insert(QStringLiteral("pressure_face_set"), QStringLiteral("inner_wall"));
    model.insert(QStringLiteral("left_end_set"), QStringLiteral("left_end"));
    model.insert(QStringLiteral("right_end_set"), QStringLiteral("right_end"));

    QJsonObject material;
    material.insert(QStringLiteral("material_id"), QStringLiteral("UI_MAT"));
    material.insert(QStringLiteral("name"), mat.grade);
    material.insert(QStringLiteral("elastic_modulus_MPa"), mat.E);
    material.insert(QStringLiteral("poisson_ratio"), mat.nu);
    material.insert(QStringLiteral("yield_strength_MPa"), yieldEstimate);
    material.insert(QStringLiteral("allowable_stress_MPa"), mat.allowable);

    QJsonObject lc;
    lc.insert(QStringLiteral("case_id"), QStringLiteral("LC-001"));
    lc.insert(QStringLiteral("case_name"), QStringLiteral("流体工况净压"));
    lc.insert(QStringLiteral("active"), true);
    lc.insert(QStringLiteral("internal_pressure_MPa"), netPressure);
    lc.insert(QStringLiteral("pressure_faces"), QJsonArray{QStringLiteral("inner_wall")});
    lc.insert(QStringLiteral("boundary_conditions"), QJsonArray());
    lc.insert(QStringLiteral("boundary_mode"), QStringLiteral("closed_end_reference"));

    QJsonObject analysis;
    analysis.insert(QStringLiteral("analysis_type"), QStringLiteral("static_linear"));
    analysis.insert(QStringLiteral("large_deformation"), false);
    analysis.insert(QStringLiteral("nonlinear"), false);
    analysis.insert(QStringLiteral("solver_name"), QStringLiteral("CalculiX"));
    analysis.insert(QStringLiteral("requested_outputs"), QJsonArray{QStringLiteral("displacement"),
                                                                     QStringLiteral("stress_tensor"),
                                                                     QStringLiteral("von_mises_stress")});
    QJsonObject validation;
    validation.insert(QStringLiteral("enable_input_check"), true);
    validation.insert(QStringLiteral("warn_if_pressure_exceeds_allowable"), true);
    validation.insert(QStringLiteral("enable_thin_wall_theory_check"), true);

    QJsonObject config;
    config.insert(QStringLiteral("schema_version"), QStringLiteral("1.0"));
    config.insert(QStringLiteral("project"), project);
    config.insert(QStringLiteral("model"), model);
    config.insert(QStringLiteral("material"), material);
    config.insert(QStringLiteral("load_cases"), QJsonArray{lc});
    config.insert(QStringLiteral("analysis"), analysis);
    config.insert(QStringLiteral("validation"), validation);

    const QString cfgPath = QDir(m_workDir).filePath(QStringLiteral("pipe_ui_config.json"));
    QFile cfgFile(cfgPath);
    if (!cfgFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        appendLog(QStringLiteral("无法写入求解配置：%1").arg(cfgPath));
        return;
    }
    cfgFile.write(QJsonDocument(config).toJson(QJsonDocument::Indented));
    cfgFile.close();

    QString py = qEnvironmentVariable("PV_PYTHON_EXECUTABLE");
    if (py.isEmpty())
        py = QStringLiteral("python");
    QString adapter = qEnvironmentVariable("PV_ADAPTER_SCRIPT");
    if (adapter.isEmpty())
        adapter = QDir::cleanPath(QStringLiteral(PV_SUITE_SOURCE_DIR "/OperatorsModel/calculix_solver.py"));
    QString ccx = qEnvironmentVariable("CCX_EXECUTABLE");
    if (ccx.isEmpty()) {
        const QString guess = QStringLiteral("D:/FastCAETools/CalculiX/ccx.exe");
        ccx = QFileInfo::exists(guess) ? guess : QStringLiteral("ccx");
    }

    PV::SolverOptions opts;
    opts.pythonExecutable = py;
    opts.adapterScript = adapter;
    opts.calculixExecutable = ccx;
    opts.configFile = cfgPath;
    opts.workDirectory = QDir(ensureWorkDir()).filePath(QStringLiteral("solve"));
    QDir().mkpath(opts.workDirectory);
    opts.jobName = QStringLiteral("pipe_ui");
    opts.timeoutSeconds = 300;

    m_solverBusy = true;
    m_solverDone = false;
    updateFlowButtons();
    appendLog(QStringLiteral("4 号 PVSolver：netPressure Δp=%1 MPa（入口净压），配置 %2").arg(fmt(netPressure, 6), cfgPath));
    appendLog(QStringLiteral("   调用 python=%1 / ccx=%2").arg(py, ccx));
    if (!m_solver->start(opts)) {
        appendLog(QStringLiteral("   启动失败：%1").arg(m_solver->lastError()));
        m_solverBusy = false;
        updateFlowButtons();
    }
}

void PipeWizardDialog::onSolverFinished(const QJsonObject &result)
{
    m_solverBusy = false;
    m_solverDone = true;
    m_solverJson = result;
    m_resultCsvPath = result.value(QStringLiteral("nodal_file")).toString();
    const QJsonObject ref = result.value(QStringLiteral("reference_check")).toObject();
    appendLog(QStringLiteral("4 号求解完成：max|u|=%1 mm，max σ_vm=%2 MPa，σ_θ=%3 MPa，参考校核=%4")
                  .arg(fmt(result.value(QStringLiteral("max_displacement_mm")).toDouble(), 4),
                       fmt(result.value(QStringLiteral("max_von_mises_stress_MPa")).toDouble(), 2),
                       fmt(result.value(QStringLiteral("hoop_stress_MPa")).toDouble(), 2),
                       ref.value(QStringLiteral("passed")).toBool() ? QStringLiteral("通过") : QStringLiteral("未通过")));
    appendLog(QStringLiteral("   结果文件：%1（frd: %2）")
                  .arg(m_resultCsvPath, result.value(QStringLiteral("frd_file")).toString()));
    updateFlowButtons();
    if (m_selfTest) {
        if (m_resultCsvPath.isEmpty()) {
            m_selfTestFailed = true;
        } else {
            PostResultSet ps;
            const PostStatus pst = readResultFile(m_resultCsvPath, ps);
            if (pst.ok()) {
                appendLog(QStringLiteral("6 号 PVPostView 读取结果：%1 个节点，max σ_eq=%2 MPa，max |u|=%3 mm")
                              .arg(ps.nodes.size())
                              .arg(fmt(ps.maxSigmaEq, 2), fmt(ps.maxDisplacement, 4)));
            } else {
                appendLog(QStringLiteral("6 号 PVPostView 读取失败 [%1]：%2")
                              .arg(postErrorCode(pst.error), pst.message));
                m_selfTestFailed = true;
            }
            onExport();
        }
        m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n"));
        m_selfTestDone = true;
    }
}

void PipeWizardDialog::onSolverFailed(const QString &code, const QString &message)
{
    m_solverBusy = false;
    updateFlowButtons();
    appendLog(QStringLiteral("4 号求解失败 [%1]：%2").arg(code, message));
    if (m_selfTest) {
        m_selfTestFailed = true;
        m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n"));
        m_selfTestDone = true;
    }
}

void PipeWizardDialog::onOpenPost()
{
    if (m_resultCsvPath.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("尚无结果"), QStringLiteral("请先完成 CalculiX 求解。"));
        return;
    }
    if (!m_postWindow) {
        m_postDialog = new QDialog(this);
        m_postDialog->setWindowTitle(QStringLiteral("6 号 PVPostView 后处理"));
        m_postDialog->resize(1120, 760);
        auto *lay = new QVBoxLayout(m_postDialog);
        m_postWindow = new PVPostWindow(m_postDialog);
        lay->addWidget(m_postWindow);
    }
    if (!m_postWindow->loadResultFile(m_resultCsvPath)) {
        appendLog(QStringLiteral("6 号后处理：加载结果文件失败 %1").arg(m_resultCsvPath));
        QMessageBox::warning(this, QStringLiteral("后处理加载失败"), m_resultCsvPath);
        return;
    }
    appendLog(QStringLiteral("6 号 PVPostView：已加载 %1（%2 个节点）")
                  .arg(m_resultCsvPath).arg(m_postWindow->resultSet().nodes.size()));
    m_postDialog->show();
    m_postDialog->raise();
    m_postDialog->activateWindow();
}

void PipeWizardDialog::onExport()
{
    if (!m_solverDone || m_resultCsvPath.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("尚无结果"), QStringLiteral("请先完成 CalculiX 求解。"));
        return;
    }
    PostResultSet postSet;
    const PostStatus st = readResultFile(m_resultCsvPath, postSet);
    if (!st.ok()) {
        appendLog(QStringLiteral("7 号导出：结果文件解析失败 [%1] %2").arg(postErrorCode(st.error), st.message));
        if (m_selfTest)
            m_selfTestFailed = true;
        else
            QMessageBox::warning(this, QStringLiteral("结果解析失败"), st.message);
        return;
    }
    ensureWorkDir();
    const PipeGeometry g = geometryInput();
    const MaterialInput mat = materialInput();
    const FluidCaseInput fc = fluidInput();
    const FluidPreviewResult &fr = m_lastFluid;

    PVApp::ExportRequest req;
    req.jobName = QStringLiteral("pipe_ui");
    req.outputDir = QDir(m_workDir).filePath(QStringLiteral("export"));
    req.D_mm = g.D;
    req.t_mm = g.t;
    req.L_mm = g.L;
    req.bendAngleDeg = g.bendAngleDeg;
    req.bendRb_mm = g.bendRb;
    req.hasBranch = g.hasBranch;
    req.branchDb = g.branchDb;
    req.branchTb = g.branchTb;
    req.branchLb = g.branchLb;
    req.branchZ = g.branchZ;
    req.materialName = mat.grade;
    req.E_MPa = mat.E;
    req.nu = mat.nu;
    req.allowable_MPa = mat.allowable;
    req.allowableSource = mat.allowableSource;
    req.medium = fc.medium;
    req.T = 20.0;
    req.rho_kg_m3 = fc.rho;
    req.mu_Pa_s = fc.mu;
    req.pv_kPa = fc.pvKPa;
    req.p_ext_MPa = fc.pExtKPa / 1000.0;
    req.Q_m3_h = fc.Q;
    req.v_m_s = fr.v;
    switch (fc.sourceType) {
    case PressureSourceType::PumpHead: req.sourceType = QStringLiteral("pump_head_H"); break;
    case PressureSourceType::TankLevel: req.sourceType = QStringLiteral("tank_level_h"); break;
    case PressureSourceType::InletPressure: req.sourceType = QStringLiteral("inlet_pressure"); break;
    case PressureSourceType::OutletToAmbient: req.sourceType = QStringLiteral("outlet_to_ambient"); break;
    }
    req.sourceValue = fc.sourceValue;
    req.Re = fr.Re;
    req.regime = fr.regime;
    req.lambda = fr.lambda;
    req.delta_pf_Pa = fr.dpF_MPa * 1.0e6;
    req.delta_pm_Pa = fr.dpM_MPa * 1.0e6;
    req.delta_p_total_Pa = fr.dpTotal_MPa * 1.0e6;
    req.cavitation = fr.cavitationRisk;
    req.externalPressure = fr.externalPressureWarn;
    req.cavitation_margin_MPa = fr.cavitationMargin;
    req.p_abs_min_MPa = fr.pAbsMin;
    req.p_min_location_m = 0.0;
    const QJsonObject cav = m_fluidResult.raw.value(QStringLiteral("cavitation")).toObject();
    if (cav.contains(QStringLiteral("location_x_m")))
        req.p_min_location_m = cav.value(QStringLiteral("location_x_m")).toDouble();

    const QJsonArray rows = m_fluidResult.raw.value(QStringLiteral("rows")).toArray();
    if (!rows.isEmpty()) {
        for (int i = 0; i < rows.size(); ++i) {
            const QJsonObject r = rows.at(i).toObject();
            PVApp::ExportPressureRow row;
            row.seg = i + 1;
            row.x_m = r.value(QStringLiteral("x_m")).toDouble();
            row.p_abs_MPa = r.value(QStringLiteral("p_abs_mpa")).toDouble();
            row.p_g_MPa = r.value(QStringLiteral("p_g_mpa")).toDouble();
            row.dp_MPa = r.value(QStringLiteral("dp_mpa")).toDouble();
            req.pressureRows.append(row);
        }
    } else {
        PVApp::ExportPressureRow in;
        in.seg = 1;
        in.x_m = 0.0;
        in.p_abs_MPa = fr.pAbsIn;
        in.p_g_MPa = fr.pGaugeIn;
        in.dp_MPa = fr.pGaugeIn;
        PVApp::ExportPressureRow out;
        out.seg = 2;
        out.x_m = g.L / 1000.0;
        out.p_abs_MPa = fr.pAbsOut;
        out.p_g_MPa = fr.pGaugeOut;
        out.dp_MPa = fr.pGaugeOut;
        req.pressureRows << in << out;
    }

    req.mesh.nodes.reserve(int(m_mesh.nodes.size()));
    for (double v : m_mesh.nodes)
        req.mesh.nodes.append(v);
    for (int v : m_mesh.nodeIds)
        req.mesh.nodeIds.append(v);
    for (int v : m_mesh.elements)
        req.mesh.elements.append(v);
    for (int v : m_mesh.elementIds)
        req.mesh.elementIds.append(v);
    for (int v : m_mesh.innerFaces)
        req.mesh.innerFaces.append(v);
    for (int v : m_mesh.endFaces)
        req.mesh.endFaces.append(v);
    req.mesh.h_mm = m_mesh.hMm;
    req.mesh.radialLayers = m_mesh.radialLayers;
    req.mesh.nodesPerElement = m_mesh.nodesPerElement;
    req.mesh.elementType = QString::fromStdString(m_mesh.elementType);

    req.solverVersion = QStringLiteral("ccx");
    req.analysisType = QStringLiteral("static_linear");
    req.finishedUtc = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ssZ"));
    req.maxSigmaEq_MPa = postSet.maxSigmaEq;
    req.maxDeflection_mm = postSet.maxDisplacement;
    req.warnings = fr.warnings;
    const bool withinAllowable = mat.allowable <= 0.0 || postSet.maxSigmaEq <= mat.allowable;
    req.conclusion = withinAllowable ? QStringLiteral("合格") : QStringLiteral("不合格");
    for (const NodeResult &n : postSet.nodes) {
        PVApp::ExportResultNode rn;
        rn.nodeId = n.nodeId;
        rn.ux = n.ux;
        rn.uy = n.uy;
        rn.uz = n.uz;
        rn.sigmaEq = n.sigmaEq;
        rn.sigmaTheta = n.sigmaTheta;
        rn.sigmaZ = n.sigmaZ;
        req.resultNodes.append(rn);
    }

    const PVApp::ExportOutcome outcome = PVApp::exportProject(req);
    if (!outcome.ok) {
        appendLog(QStringLiteral("7 号导出失败：%1").arg(outcome.error));
        if (m_selfTest)
            m_selfTestFailed = true;
        else
            QMessageBox::warning(this, QStringLiteral("导出失败"), outcome.error);
        return;
    }
    appendLog(QStringLiteral("7 号 PVProject 导出完成（%1）：").arg(req.outputDir));
    for (const QString &file : outcome.writtenFiles)
        appendLog(QStringLiteral("   ✔ %1").arg(file));
    if (!m_selfTest)
        QMessageBox::information(this, QStringLiteral("导出完成"),
                                 QStringLiteral("已生成：\n%1").arg(outcome.writtenFiles.join(QStringLiteral("\n"))));
}

void PipeWizardDialog::runSelfTest()
{
    m_selfTest = true;
    m_selfTestDone = false;
    m_selfTestFailed = false;
    m_selfTestSummary.clear();
    if (!validateStep(0, false) || !validateStep(1, false) || !validateStep(2, false)) {
        m_selfTestFailed = true;
        m_selfTestDone = true;
        m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n"));
        return;
    }
    const FluidCaseInput fc0 = fluidInput();
    appendLog(QStringLiteral("5 号 PVFluid：%1，介质 %2，v=%3 m/s，Re=%4（%5），λ=%6，入口净压 Δp=%7 MPa，汽蚀=%8")
                  .arg(m_fluidResult.official ? QStringLiteral("正式结果（Python solve）")
                                              : QStringLiteral("界面预览回退（液体库无该介质）"),
                       fc0.medium, fmt(m_lastFluid.v, 4), QString::number(m_lastFluid.Re, 'f', 0),
                       m_lastFluid.regime, fmt(m_lastFluid.lambda, 5),
                       fmt(m_lastFluid.pGaugeIn, 6),
                       m_lastFluid.cavitationRisk ? QStringLiteral("告警 PV-E009") : QStringLiteral("通过")));
    refreshPreviewView();
    refreshHandoffView();
    onBuildMesh();
    if (!m_meshReady) {
        m_selfTestFailed = true;
        m_selfTestDone = true;
        m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n"));
        return;
    }
    // 模型/网格三维预览（V1.1 模型预览）：离屏渲染留证 + 切到第 5 页便于截图/查看
    if (m_modelView) {
        if (m_modelView->width() < 320 || m_modelView->height() < 280)
            m_modelView->resize(760, 520);
        const bool saved = m_modelView->savePng(QDir(m_workDir).filePath(QStringLiteral("model_view.png")));
        appendLog(QStringLiteral("模型三维预览：%1（%2）")
                      .arg(m_modelView->hasMesh() ? QStringLiteral("边界表面绘制完成") : QStringLiteral("无表面"),
                           saved ? QDir(m_workDir).filePath(QStringLiteral("model_view.png"))
                                 : QStringLiteral("PNG 导出失败")));
    }
    m_updatingUi = true;
    m_stack->setCurrentIndex(4);
    m_steps->setCurrentRow(4);
    m_updatingUi = false;
    updateStepButtons();
    onRunSolver();
    if (!m_solverBusy && !m_solverDone) {
        m_selfTestFailed = true;
        m_selfTestDone = true;
        m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n"));
    }
}

bool PipeWizardDialog::selfTestFinished() const
{
    return m_selfTest && m_selfTestDone;
}

} // namespace PV