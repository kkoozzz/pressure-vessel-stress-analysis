#include "PipeWizardDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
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

#include <cmath>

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
    setWindowTitle(QStringLiteral("压力管道应力分析 - PipeStress（2 号界面骨架）"));
    setMinimumSize(1060, 720);
    resize(1120, 780);
    buildUi();
    loadDefaults();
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
    m_steps->addItem(QStringLiteral("4  压力结果预览"));
    m_steps->addItem(QStringLiteral("5  求解与结果（接口占位）"));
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
        "压力结果预览（数据源：界面联调用 PreviewFluidCalculator，正式值以 5 号 PVFluid 为准）"), page);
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
        "求解与结果接口占位（按分工：4 号 CalculiX 封装 / 6 号后处理 / 7 号集成导出；V1.0 未接入，不伪造结果）"), page);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color:#4a5568;"));
    lay->addWidget(hint);

    m_handoffText = new QTextEdit(page);
    m_handoffText->setReadOnly(true);
    m_handoffText->setMinimumHeight(300);
    lay->addWidget(m_handoffText, 1);

    auto *btns = new QHBoxLayout();
    const QStringList labels = {
        QStringLiteral("生成 .inp（4 号）"),
        QStringLiteral("运行 CalculiX（4 号）"),
        QStringLiteral("应力云图（6 号）"),
        QStringLiteral("保存/导出（7 号）")
    };
    for (const QString &text : labels) {
        auto *b = new QPushButton(text, page);
        b->setEnabled(false);
        b->setToolTip(QStringLiteral("下游模块尚未接入（接口见 docs/接口规范.md v0.2）"));
        btns->addWidget(b);
    }
    lay->addLayout(btns);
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
    m_hasPreview = false;
    m_updatingUi = false;

    updateSourceUnit();
    updateMediumInfo();
    refreshPreviewView();
    refreshHandoffView();
    updateStepButtons();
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
            FluidPreviewResult r = PreviewFluidCalculator::compute(g, f);
            if (!r.computed) {
                check.add(PV::ErrorCode::E001_OutOfRange, PV::Severity::Error,
                          QStringLiteral("流体工况"), r.blockingError, true);
                ok = false;
            } else {
                m_lastFluid = r;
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
    FluidPreviewResult r = PreviewFluidCalculator::compute(g, f);
    if (!r.computed) {
        if (errorSummary)
            *errorSummary = r.blockingError;
        return false;
    }
    m_lastFluid = r;
    m_hasPreview = true;
    if (warnings)
        *warnings = r.warnings;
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
    lines << QStringLiteral("══════ 压力结果预览（界面骨架联调版，正式值以 5 号 PVFluid 为准）══════");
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
        m_handoffText->setPlainText(QStringLiteral(
            "尚未计算压力预览。\n\n按顺序完成前三步后，本页显示将传给 4 号 CalculiX 封装模块的数据摘要：\n"
            "  几何 D/t/L → 3 号建模/网格\n  材料 E/ν/[σ] 与许用应力依据 → 4 号写入 *MATERIAL\n"
            "  净压 Δp_i、告警标志、p_ext → 4 号写入 solveFile.inp 压力边界\n"
            "  结果 .frd/.dat → 6 号云图与路径曲线 → 7 号 HDF5/CSV/报告"));
        return;
    }
    const PipeGeometry g = geometryInput();
    const MaterialInput m = materialInput();
    const FluidCaseInput f = fluidInput();
    const FluidPreviewResult &r = m_lastFluid;
    QStringList lines;
    lines << QStringLiteral("【2 号界面 → 下游模块 数据交接摘要（接口规范 v0.2）】");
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
    lines << QStringLiteral("▸ 调用约定：ccx.exe -i <job>，输出 <job>.frd/.dat/.sta（当前 4 号未接入，界面不伪造求解结果）");
    lines << QStringLiteral("▸ 6 号（后处理）：读取 .frd 生成 σ_vm/σ_θ/σ_z 云图、壁厚线性化、压降曲线");
    lines << QStringLiteral("▸ 7 号（集成/数据）：写入 <job>_results.h5、results CSV、pressure_<job>.csv 与校核报告");
    lines << QString();
    lines << QStringLiteral("说明：V1.0 阶段本页按钮禁用；下游接口就绪后由 2 号把对应 QPushButton 接入实际算子。");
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
    if (row + 1 == 4)
        refreshHandoffView();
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
    if (row == 4)
        refreshHandoffView();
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

} // namespace PV