#include "PipeWizardDialog.h"

#include "FastCAEHost.h"
#include "PVFrdReader.h"
#include "PVProjectExport.h"
#include "PVProjectIO.h"
#include "PVReportWriter.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QEvent>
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
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSizePolicy>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <utility>

#ifndef PV_SUITE_SOURCE_DIR
#define PV_SUITE_SOURCE_DIR ""
#endif

namespace {

// 介质物性表温度范围（与 PVUiTypes.h mediumTable 顺序一致）
static const double kMediumTMin[] = {10.0, 10.0, 0.0, 10.0, -20.0};
static const double kMediumTMax[] = {60.0, 60.0, 80.0, 60.0, 100.0};

struct GradeItem {
    const char *name;
    double E;
    double nu;
    double allow;
    double ReL;   // 屈服强度 MPa
    double Rm;    // 抗拉强度 MPa
};

// 内置常见牌号（Q-04：许用应力来源写入材料属性与报告；V2-P0-05 依据驱动许用应力）
const GradeItem kGrades[] = {
    {"20#", 210000.0, 0.30, 137.0, 245.0, 410.0},
    {"Q235B", 206000.0, 0.30, 113.0, 235.0, 375.0},
    {"Q345R", 206000.0, 0.30, 189.0, 345.0, 510.0},
    {"304", 193000.0, 0.30, 137.0, 205.0, 520.0},
    {"自定义", 0.0, 0.0, 0.0, 0.0, 0.0}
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

// 网格无关性有效区最大 von Mises：剔除左端固定约束 5%L 边界层（clamp 端角点应力网格敏感）
double maxSigmaEffective(const QString &csvPath, double Lmm)
{
    PV::PostResultSet ps;
    if (csvPath.isEmpty() || !PV::readResultFile(csvPath, ps).ok())
        return 0.0;
    const double zcut = 0.05 * Lmm;
    double mx = 0.0;
    for (const PV::NodeResult &n : ps.nodes) {
        if (n.z < zcut)
            continue;
        mx = std::max(mx, n.sigmaEq);
    }
    return mx;
}

struct BendDims {
    double arc = 0.0;
    double L1 = 0.0;
    double L2 = 0.0;
};

// 单弯头中心线总长 L = L1 + Rb*theta + L2；两端直管段等长分配。
BendDims bendDims(double L, double angleDeg, double Rb)
{
    BendDims d;
    d.arc = Rb * qDegreesToRadians(angleDeg);
    const double straight = std::max(0.0, L - d.arc);
    d.L1 = straight / 2.0;
    d.L2 = straight / 2.0;
    return d;
}

// 多弯头路径布局（V2.0 P1-01）：
// 中心线总长 L = 2×端直管 + (n-1)×弯间直管 + n×Rb×θ；
// 返回的 items 可直接交给 3 号 buildPipePath / buildPipeWithTee。
struct PathLayout {
    bool valid = false;
    QString error;
    double arc = 0.0;
    double endStraight = 0.0;
    double spacing = 0.0;
    std::vector<PV::PVModelBuilder::PathItem> items;
    std::vector<std::pair<double, double>> straightRanges; // [s0, s1] 沿中心线弧长
};

PathLayout buildPathLayout(double L, int count, double angleDeg, double Rb, double spacing)
{
    PathLayout lay;
    if (count < 1 || count > 3) {
        lay.error = QStringLiteral("弯头数量仅支持 1~3 个，当前为 %1").arg(count);
        return lay;
    }
    if (Rb <= 0.0 || angleDeg <= 0.0) {
        lay.error = QStringLiteral("弯头角度与曲率半径必须大于 0");
        return lay;
    }
    lay.arc = Rb * qDegreesToRadians(angleDeg);
    lay.spacing = count > 1 ? spacing : 0.0;
    if (count > 1 && spacing <= 1.0) {
        lay.error = QStringLiteral("弯头间直管长度必须大于 0（当前 %1 mm）").arg(fmt(spacing, 1));
        return lay;
    }
    const double totalStraight = L - count * lay.arc - (count - 1) * lay.spacing;
    if (totalStraight <= 2.0) {
        lay.error = QStringLiteral("中心线总长 L=%1 mm 不足：%2 个弯头弧长共 %3 mm，弯间直管共 %4 mm，"
                                   "还需两端直管长度 > 0")
                        .arg(fmt(L, 1))
                        .arg(count)
                        .arg(fmt(count * lay.arc, 1))
                        .arg(fmt((count - 1) * lay.spacing, 1));
        return lay;
    }
    lay.endStraight = totalStraight / 2.0;
    double s = 0.0;
    auto addStraight = [&](double len) {
        PV::PVModelBuilder::PathItem it;
        it.isBend = false;
        it.length = len;
        lay.items.push_back(it);
        lay.straightRanges.emplace_back(s, s + len);
        s += len;
    };
    auto addBend = [&]() {
        PV::PVModelBuilder::PathItem it;
        it.isBend = true;
        it.angleDeg = angleDeg;
        it.Rb = Rb;
        lay.items.push_back(it);
        s += lay.arc;
    };
    addStraight(lay.endStraight);
    for (int i = 0; i < count; ++i) {
        addBend();
        if (i + 1 < count)
            addStraight(lay.spacing);
    }
    addStraight(lay.endStraight);
    lay.valid = true;
    return lay;
}

bool branchOnPath(const PathLayout &lay, double teeS, double Db)
{
    if (!lay.valid)
        return false;
    const double margin = Db / 2.0;
    for (const auto &r : lay.straightRanges) {
        if (teeS - r.first >= margin - 1e-6 && r.second - teeS >= margin - 1e-6)
            return true;
    }
    return false;
}

double suggestBranchS(const PathLayout &lay)
{
    double bestLen = -1.0;
    double bestMid = 0.0;
    for (const auto &r : lay.straightRanges) {
        const double len = r.second - r.first;
        if (len > bestLen) {
            bestLen = len;
            bestMid = 0.5 * (r.first + r.second);
        }
    }
    return bestMid;
}

QString resolveGmshExe()
{
    const QString env = qEnvironmentVariable("PV_GMSH_EXE");
    if (!env.isEmpty() && QFileInfo::exists(env))
        return QDir::cleanPath(env);
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QDir(appDir).filePath(QStringLiteral("runtime/gmsh/gmsh.exe")),
        QDir(appDir).filePath(QStringLiteral("gmsh/gmsh.exe")),
        QDir(appDir).filePath(QStringLiteral("Tools/gmsh/gmsh.exe")),
        QStringLiteral("D:/FastCAE/OpenFascae/Tools/Win64/gmsh/gmsh.exe"),
        QStringLiteral("D:/FastCAE/OpenFascae/FITK_Apps/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe"),
        QStringLiteral("D:/FastCAE/OpenFascae/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe"),
        QStringLiteral("D:/FastCAE/OpenFascae/可执行程序/AppRadioss/gmsh/gmsh.exe"),
        QStringLiteral("C:/Program Files/gmsh/bin/gmsh.exe")
    };
    for (const QString &c : candidates)
        if (QFileInfo::exists(c))
            return QDir::cleanPath(c);
    return QString();
}

} // namespace

namespace PV {

// ============================ PressurePlot ============================

PressurePlot::PressurePlot(QWidget *parent) : QWidget(parent)
{
    setMinimumSize(280, 170);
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

    const QRectF area(56, 58, width() - 78, height() - 104);
    p.setPen(QColor(35, 45, 60));
    QFont f = p.font();
    f.setBold(true);
    p.setFont(f);
    p.drawText(QRectF(12, 8, width() - 24, 22), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("沿程净压 Δp 预览（MPa）"));
    f.setBold(false);
    p.setFont(f);
    if (m_hasData) {
        p.setPen(QColor(74, 92, 118));
        p.drawText(QRectF(12, 28, width() - 24, 20), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("● 入口 %1   ● 出口 %2 MPa").arg(fmt(m_pIn, 4), fmt(m_pOut, 4)));
    }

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
}

// ============================ PipeWizardDialog ============================

PipeWizardDialog::PipeWizardDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(QStringLiteral("PipeStress V2.0 · 压力管道应力分析工作台"));
    setWindowFlags(windowFlags() | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    setSizeGripEnabled(true);
    setMinimumSize(1100, 700);
    resize(1440, 900);
    buildUi();
    loadDefaults();
    m_solver = new CalculiXProcess(this);
    connect(m_solver, &CalculiXProcess::finished, this,
            [this](const QJsonObject &result) { onSolverFinished(result); });
    connect(m_solver, &CalculiXProcess::failed, this,
            [this](const QString &code, const QString &message) { onSolverFailed(code, message); });
    updateFlowButtons();
    // 打开即展示默认算例的压力与三维模型，避免空白工作台
    QTimer::singleShot(0, this, [this]() {
        if (!m_selfTest && !m_hasPreview)
            onComputePreview();
    });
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
    setStyleSheet(QStringLiteral(R"QSS(
QDialog { background:#eef1f5; color:#263241; font-family:"Microsoft YaHei UI","Segoe UI"; font-size:9pt; }
QLabel { color:#263241; }
QLineEdit, QComboBox { background:#ffffff; border:1px solid #cdd5df; border-radius:3px; padding:4px 6px; min-height:20px; selection-background-color:#1d6fd0; }
QLineEdit:focus, QComboBox:focus { border:1px solid #1d6fd0; }
QLineEdit:disabled, QComboBox:disabled { background:#f0f2f5; color:#8b97a6; }
QPushButton { background:#ffffff; border:1px solid #c8d1dc; border-radius:3px; padding:5px 12px; color:#263241; }
QPushButton:hover { background:#e8f1fb; border-color:#7fb0e6; }
QPushButton:pressed { background:#d8e7f8; }
QPushButton:disabled { color:#9aa6b5; background:#f2f4f7; border-color:#d9dee5; }
QPushButton#primaryBtn { background:#1668c4; color:white; border:1px solid #1259aa; font-weight:bold; padding:6px 14px; }
QPushButton#primaryBtn:hover { background:#1f78da; }
QPushButton#primaryBtn:disabled { background:#a9bfd8; border-color:#a9bfd8; color:#f0f4f8; }
QPushButton#toolBtn { background:#f7f9fc; border:1px solid #d5dce6; padding:6px 12px; }
QPushButton#toolBtn:hover { background:#e8f1fb; border-color:#7fb0e6; }
QGroupBox { background:#ffffff; border:1px solid #d7dee8; border-radius:4px; margin-top:14px; padding:10px 8px 8px 8px; font-weight:bold; color:#17527e; }
QGroupBox::title { subcontrol-origin:margin; subcontrol-position:top left; left:10px; top:2px; padding:0 6px; background:#ffffff; }
QCheckBox { color:#364556; spacing:6px; }
QScrollArea { border:none; background:#eef1f5; }
QScrollBar:vertical { background:#eef1f5; width:10px; margin:0; }
QScrollBar::handle:vertical { background:#c2ccd8; border-radius:4px; min-height:24px; }
QTabWidget::pane { border:1px solid #d3dbe5; background:#ffffff; top:-1px; }
QTabBar::tab { background:#e9edf3; color:#415064; padding:6px 16px; border:1px solid #d3dbe5; border-bottom:none; margin-right:2px; }
QTabBar::tab:selected { background:#ffffff; color:#1668c4; font-weight:bold; }
QTextEdit { border:none; background:#ffffff; color:#1f2a38; }
QSplitter::handle { background:#dbe1e9; }
QFrame#headerBar { background:#17263a; border:none; }
QFrame#toolbarBar { background:#ffffff; border-bottom:1px solid #d7dee8; }
QFrame#viewportCard { background:#ffffff; border:1px solid #d3dbe5; border-radius:3px; }
QFrame#statusBar { background:#e3e8ef; border-top:1px solid #ced6e0; }
QLabel#brandTitle { color:#ffffff; font-size:14pt; font-weight:bold; }
QLabel#brandSub { color:#9fb6cf; font-size:8pt; }
QLabel#brandBadge { background:#1e79d6; color:white; border-radius:3px; font-weight:bold; }
QLabel#panelTitle { color:#33465c; font-weight:bold; font-size:9.5pt; }
QLabel#statusText { color:#5a6b80; }
QFrame#metricCard { background:#f7fafd; border:1px solid #d7e3ef; border-radius:5px; }
QLabel#metricCap { color:#6b7a8d; font-size:8pt; }
QLabel#metricValue { color:#123a63; font-size:15pt; font-weight:bold; }
QLabel#metricSub { color:#6b7a8d; font-size:8pt; }
)QSS"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ── 顶部品牌栏 ──
    auto *header = new QFrame(this);
    header->setObjectName(QStringLiteral("headerBar"));
    header->setFixedHeight(58);
    auto *hl = new QHBoxLayout(header);
    hl->setContentsMargins(14, 6, 14, 6);
    hl->setSpacing(10);
    auto *badge = new QLabel(QStringLiteral("PS"), header);
    badge->setObjectName(QStringLiteral("brandBadge"));
    badge->setAlignment(Qt::AlignCenter);
    badge->setFixedSize(38, 30);
    hl->addWidget(badge);
    auto *titleCol = new QVBoxLayout();
    titleCol->setSpacing(0);
    auto *title = new QLabel(QStringLiteral("PipeStress 压力管道应力分析"), header);
    title->setObjectName(QStringLiteral("brandTitle"));
    auto *sub = new QLabel(QStringLiteral("参数设置 · 三维建模 · 求解计算 · 后处理一体化工作台"), header);
    sub->setObjectName(QStringLiteral("brandSub"));
    titleCol->addWidget(title);
    titleCol->addWidget(sub);
    hl->addLayout(titleCol);
    hl->addStretch(1);
    auto *verLabel = new QLabel(QStringLiteral("V1.0 全模块联调"), header);
    verLabel->setStyleSheet(QStringLiteral("color:#cfe3ff;border:1px solid #3c5a7c;border-radius:3px;padding:3px 8px;"));
    hl->addWidget(verLabel);
    m_resetBtn = new QPushButton(QStringLiteral("恢复默认"), header);
    m_resetBtn->setStyleSheet(QStringLiteral(
        "QPushButton{background:#243a54;color:#dbe8f7;border:1px solid #3d5a7a;border-radius:3px;padding:5px 12px;}"
        "QPushButton:hover{background:#2d4a6b;}"));
    hl->addWidget(m_resetBtn);
    root->addWidget(header);

    // ── 流程工具栏 ──
    auto *toolbar = new QFrame(this);
    toolbar->setObjectName(QStringLiteral("toolbarBar"));
    toolbar->setFixedHeight(46);
    auto *tb = new QHBoxLayout(toolbar);
    tb->setContentsMargins(12, 5, 12, 5);
    tb->setSpacing(6);
    auto *flowTag = new QLabel(QStringLiteral("工作流"), toolbar);
    flowTag->setObjectName(QStringLiteral("panelTitle"));
    tb->addWidget(flowTag);
    auto *sep1 = new QFrame(toolbar);
    sep1->setFrameShape(QFrame::VLine);
    sep1->setStyleSheet(QStringLiteral("color:#d7dee8;"));
    tb->addWidget(sep1);

    m_openBtn = new QPushButton(QStringLiteral("打开工程"), toolbar);
    m_openBtn->setObjectName(QStringLiteral("toolBtn"));
    m_openBtn->setToolTip(QStringLiteral("选择已导出的 *_project.h5，恢复六组参数、网格与结果并可直接查看应力云图"));
    m_previewBtn = new QPushButton(QStringLiteral("计算压力"), toolbar);
    m_previewBtn->setObjectName(QStringLiteral("primaryBtn"));
    m_previewBtn->setToolTip(QStringLiteral("校验几何、材料与流体参数，计算入口/出口压力和压降并刷新结果"));
    m_meshBtn = new QPushButton(QStringLiteral("生成网格"), toolbar);
    m_meshBtn->setObjectName(QStringLiteral("toolBtn"));
    m_meshBtn->setToolTip(QStringLiteral("按当前管道尺寸生成网格并写入计算模型；质量不合格时阻断求解"));
    m_refineBtn = new QPushButton(QStringLiteral("加密重划"), toolbar);
    m_refineBtn->setObjectName(QStringLiteral("toolBtn"));
    m_refineBtn->setToolTip(QStringLiteral("网格质量不合格时一键减小特征尺寸 h 重新划分（直管减半径向高度，弯头/三通 h×0.7）"));
    m_indepBtn = new QPushButton(QStringLiteral("无关性对照"), toolbar);
    m_indepBtn->setObjectName(QStringLiteral("toolBtn"));
    m_indepBtn->setToolTip(QStringLiteral("以当前 h 与 h/2 两套网格分别求解，比较 max σ_vm 相对差（≤5% 判网格无关性通过）"));
    m_solveBtn = new QPushButton(QStringLiteral("运行求解"), toolbar);
    m_solveBtn->setObjectName(QStringLiteral("toolBtn"));
    m_solveBtn->setToolTip(QStringLiteral("调用 CalculiX 求解器，计算管道应力与变形"));
    m_postBtn = new QPushButton(QStringLiteral("应力云图"), toolbar);
    m_postBtn->setObjectName(QStringLiteral("toolBtn"));
    m_postBtn->setToolTip(QStringLiteral("查看三维应力云图、挠度/压降曲线与应力线性化结果"));
    m_exportBtn = new QPushButton(QStringLiteral("导出报告"), toolbar);
    m_exportBtn->setObjectName(QStringLiteral("toolBtn"));
    m_exportBtn->setToolTip(QStringLiteral("选择导出文件夹，生成工程文件（HDF5）、CSV 数据与 Markdown 校核报告"));
    m_sweepBtn = new QPushButton(QStringLiteral("参数扫描"), toolbar);
    m_sweepBtn->setObjectName(QStringLiteral("toolBtn"));
    m_sweepBtn->setToolTip(QStringLiteral("对流量 Q / 壁厚 t / 弯头角度 / 曲率半径 Rb 批量计算并逐工况导出报告"));
    tb->addWidget(m_openBtn);
    tb->addWidget(m_previewBtn);
    tb->addWidget(m_meshBtn);
    tb->addWidget(m_refineBtn);
    tb->addWidget(m_indepBtn);
    tb->addWidget(m_solveBtn);
    tb->addWidget(m_postBtn);
    tb->addWidget(m_exportBtn);
    tb->addWidget(m_sweepBtn);
    tb->addStretch(1);
    auto *unitHint = new QLabel(QStringLiteral("单位  mm / MPa / m³·h⁻¹"), toolbar);
    unitHint->setObjectName(QStringLiteral("statusText"));
    tb->addWidget(unitHint);
    root->addWidget(toolbar);

    // ── 状态/告警提示条 ──
    m_banner = new QLabel(this);
    m_banner->setWordWrap(true);
    m_banner->setTextFormat(Qt::RichText);
    m_banner->setStyleSheet(QStringLiteral("background:#eaf2fb;color:#284a6d;border-bottom:1px solid #cbdcf0;padding:5px 12px;"));
    m_banner->setText(QStringLiteral(
        "<b>压力管道应力分析</b>　操作顺序：设定管道几何与流体工况 → <b>计算压力</b> → <b>生成网格</b> → <b>运行求解</b> → 查看<b>应力云图</b> / <b>导出报告</b>。管内压力由流体工况自动计算，无需手工输入。"));
    root->addWidget(m_banner);

    // ── 主工作区：左参数 / 右视图与结果 ──
    auto *split = new QSplitter(Qt::Horizontal, this);
    split->setHandleWidth(4);
    split->setChildrenCollapsible(false);

    m_leftPane = new QWidget(split);
    m_leftPane->setMinimumWidth(360);
    m_leftPane->setMaximumWidth(470);
    auto *leftPane = m_leftPane;
    auto *leftLay = new QVBoxLayout(leftPane);
    leftLay->setContentsMargins(0, 0, 0, 0);
    leftLay->setSpacing(0);
    auto *leftHead = new QLabel(QStringLiteral("模型参数  /  PARAMETERS"), leftPane);
    leftHead->setObjectName(QStringLiteral("panelTitle"));
    leftHead->setStyleSheet(QStringLiteral("padding:8px 10px 4px 10px;color:#33465c;font-weight:bold;"));
    leftLay->addWidget(leftHead);

    m_paramScroll = new QScrollArea(leftPane);
    m_paramScroll->setWidgetResizable(true);
    m_paramScroll->setFrameShape(QFrame::NoFrame);
    m_paramScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *paramBody = new QWidget(m_paramScroll);
    auto *paramLay = new QVBoxLayout(paramBody);
    paramLay->setContentsMargins(8, 2, 8, 10);
    paramLay->setSpacing(8);
    paramLay->addWidget(buildGeometryPage());
    paramLay->addWidget(buildMaterialPage());
    paramLay->addWidget(buildFluidPage());
    paramLay->addStretch(1);
    m_paramScroll->setWidget(paramBody);
    leftLay->addWidget(m_paramScroll, 1);
    split->addWidget(leftPane);

    m_rightSplit = new QSplitter(Qt::Vertical, split);
    m_rightSplit->setHandleWidth(4);
    m_rightSplit->setChildrenCollapsible(false);

    m_viewportCard = new QFrame(m_rightSplit);
    m_viewportCard->setObjectName(QStringLiteral("viewportCard"));
    auto *vpLay = new QVBoxLayout(m_viewportCard);
    vpLay->setContentsMargins(1, 1, 1, 1);
    vpLay->setSpacing(0);
    auto *vpHead = new QWidget(m_viewportCard);
    auto *vpH = new QHBoxLayout(vpHead);
    vpH->setContentsMargins(10, 5, 10, 4);
    vpH->setSpacing(8);
    auto *vpTitle = new QLabel(QStringLiteral("三维模型 / 网格视图"), vpHead);
    vpTitle->setObjectName(QStringLiteral("panelTitle"));
    m_viewSubLabel = new QLabel(QStringLiteral("等直管模型 · C3D8 实体单元"), vpHead);
    m_viewSubLabel->setObjectName(QStringLiteral("statusText"));
    vpH->addWidget(vpTitle);
    vpH->addWidget(m_viewSubLabel);
    vpH->addStretch(1);
    m_exagCheck = new QCheckBox(QStringLiteral("径向放大"), vpHead);
    m_exagCheck->setChecked(true);
    m_exagCheck->setToolTip(QStringLiteral("长径比大时便于观察，仅示意、不改变网格数据"));
    vpH->addWidget(m_exagCheck);
    auto *fitBtn = new QPushButton(QStringLiteral("复位视图"), vpHead);
    fitBtn->setObjectName(QStringLiteral("toolBtn"));
    vpH->addWidget(fitBtn);
    vpLay->addWidget(vpHead);
    m_modelView = new PVModelView(m_viewportCard);
    m_modelView->setExaggerateRadial(true);
    m_modelView->setMinimumHeight(280);
    m_modelView->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    vpLay->addWidget(m_modelView, 1);
    m_rightSplit->addWidget(m_viewportCard);

    m_workspaceTabs = new QTabWidget(m_rightSplit);
    m_workspaceTabs->setMinimumHeight(270);
    m_workspaceTabs->addTab(buildPreviewPage(), QStringLiteral("压力结果"));
    m_workspaceTabs->addTab(buildHandoffPage(), QStringLiteral("计算日志"));
    m_rightSplit->addWidget(m_workspaceTabs);
    m_rightSplit->setStretchFactor(0, 3);
    m_rightSplit->setStretchFactor(1, 2);
    m_rightSplit->setSizes({410, 330});
    split->addWidget(m_rightSplit);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setSizes({395, 1045});
    root->addWidget(split, 1);

    // 云图页签激活时让出整块右侧区域，切回其他页签时恢复三维视图
    connect(m_workspaceTabs, &QTabWidget::currentChanged, this, [this](int idx) {
        const bool cloud = m_postTab && m_workspaceTabs->widget(idx) == m_postTab;
        if (m_leftPane)
            m_leftPane->setVisible(!cloud);
        if (m_viewportCard)
            m_viewportCard->setVisible(!cloud);
        if (m_rightSplit)
            m_rightSplit->setSizes(cloud ? QList<int>{0, 700} : QList<int>{410, 330});
        if (m_postBtn)
            m_postBtn->setText(cloud ? QStringLiteral("← 返回建模") : QStringLiteral("应力云图"));
    });

    // ── 底部状态栏 ──
    auto *statusBar = new QFrame(this);
    statusBar->setObjectName(QStringLiteral("statusBar"));
    statusBar->setFixedHeight(26);
    auto *sl = new QHBoxLayout(statusBar);
    sl->setContentsMargins(12, 0, 12, 0);
    m_statusLabel = new QLabel(QStringLiteral("就绪 · 默认算例：DN500 水，Q=200 m³/h，H=408 m"), statusBar);
    m_statusLabel->setObjectName(QStringLiteral("statusText"));
    auto *rightTag = new QLabel(QStringLiteral("压力管道应力分析工作台"), statusBar);
    rightTag->setObjectName(QStringLiteral("statusText"));
    sl->addWidget(m_statusLabel);
    sl->addStretch(1);
    sl->addWidget(rightTag);
    root->addWidget(statusBar);

    connect(m_exagCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_modelView)
            m_modelView->setExaggerateRadial(on);
    });
    connect(fitBtn, &QPushButton::clicked, this, [this]() {
        if (m_modelView)
            m_modelView->resetView();
    });
    connect(m_openBtn, &QPushButton::clicked, this, &PipeWizardDialog::onOpenProject);
    connect(m_meshBtn, &QPushButton::clicked, this, &PipeWizardDialog::onBuildMesh);
    connect(m_refineBtn, &QPushButton::clicked, this, &PipeWizardDialog::onRefineMesh);
    connect(m_indepBtn, &QPushButton::clicked, this, &PipeWizardDialog::onMeshIndependence);
    connect(m_solveBtn, &QPushButton::clicked, this, &PipeWizardDialog::onRunSolver);
    connect(m_postBtn, &QPushButton::clicked, this, &PipeWizardDialog::onOpenPost);
    connect(m_exportBtn, &QPushButton::clicked, this, &PipeWizardDialog::onExport);
    connect(m_sweepBtn, &QPushButton::clicked, this, &PipeWizardDialog::onParameterSweep);
    connect(m_resetBtn, &QPushButton::clicked, this, &PipeWizardDialog::onReset);
    connect(m_previewBtn, &QPushButton::clicked, this, &PipeWizardDialog::onComputePreview);

    // 参数变化后使旧结果失效，防止拿旧压力/旧网格求解
    const auto markParamsDirty = [this]() {
        if (m_updatingUi || m_selfTest || m_paramsDirty)
            return;
        m_paramsDirty = true;
        m_hasPreview = false;
        if (m_workspaceTabs && m_postTab) {
            m_workspaceTabs->setCurrentIndex(0);
            const int postIdx = m_workspaceTabs->indexOf(m_postTab);
            if (postIdx >= 0)
                m_workspaceTabs->removeTab(postIdx);
        }
        updateFlowButtons();
        if (m_statusLabel)
            m_statusLabel->setText(QStringLiteral("参数已修改 · 请重新点击“计算压力”刷新结果与模型"));
        if (m_banner)
            m_banner->setText(QStringLiteral(
                "<b>参数已修改</b>　<span style='color:#a26a00;'>当前压力结果已失效，请点击工具栏“计算压力”重新计算后再求解。</span>"));
    };
    for (QLineEdit *edit : findChildren<QLineEdit *>())
        connect(edit, &QLineEdit::textEdited, this, [markParamsDirty](const QString &) { markParamsDirty(); });
    for (QComboBox *combo : findChildren<QComboBox *>()) {
        combo->installEventFilter(this);
        connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [markParamsDirty](int) { markParamsDirty(); });
    }
    for (QCheckBox *cb : findChildren<QCheckBox *>()) {
        if (cb == m_exagCheck)
            continue;
        connect(cb, &QCheckBox::toggled, this, [markParamsDirty](bool) { markParamsDirty(); });
    }
}

QWidget *PipeWizardDialog::buildGeometryPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(4);

    auto *box = new QGroupBox(QStringLiteral("管道几何"), page);
    box->setToolTip(QStringLiteral(
        "单位 mm；外径 D 允许 60~2000，壁厚 t 允许 1~50；t > D/20 仅提示薄壁假设不满足。"
        "直管：结构化 C3D8 实体网格；勾选“含弯头”：3 号用 OCC 建弯管（支持 1~3 个弯头的多弯头路径）；"
        "勾选“含支管”：在直管或弯头路径的直管段上引出 90° 支管（弯头+支管组合）。"));
    auto *form = new QFormLayout(box);
    form->setContentsMargins(10, 13, 8, 8);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setSpacing(7);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    auto addUnitRow = [&](const QString &label, QLineEdit *edit, const QString &unit) {
        auto *row = new QHBoxLayout();
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(5);
        row->addWidget(edit, 1);
        auto *u = new QLabel(unit, box);
        u->setStyleSheet(QStringLiteral("color:#7a8796;"));
        row->addWidget(u);
        form->addRow(label, row);
    };

    m_D = makeEdit(QStringLiteral("508"));
    m_t = makeEdit(QStringLiteral("10"));
    m_L = makeEdit(QStringLiteral("50000"));
    m_bendEnabled = new QCheckBox(QStringLiteral("含弯头（弯管）"), box);
    m_bendEnabled->setToolTip(QStringLiteral("勾选后按弯管建模：总长 L 为中心线展开长度；单弯头时 L1=L2=(L−Rb×θ)/2，多弯头时还需填写弯头间直管长度"));
    m_bendCount = new QComboBox(box);
    m_bendCount->addItem(QStringLiteral("1 个弯头（单弯管）"));
    m_bendCount->addItem(QStringLiteral("2 个弯头（多弯头路径）"));
    m_bendCount->addItem(QStringLiteral("3 个弯头（多弯头路径）"));
    m_bendCount->setToolTip(QStringLiteral("弯头数量 1~3；各弯头角度与曲率半径相同，布置在同一平面内"));
    m_bendAngle = makeEdit(QStringLiteral("90"));
    m_bendRb = makeEdit(QStringLiteral("762"));
    m_bendSpacing = makeEdit(QStringLiteral("400"));
    m_bendH = makeEdit(QStringLiteral("100"));
    m_bendAngle->setToolTip(QStringLiteral("仅支持 45° 或 90°（多弯头时各弯头相同）"));
    m_bendRb->setToolTip(QStringLiteral("弯头曲率半径 Rb，需 ≥ 1.0D；推荐 1.5D 长半径弯头"));
    m_bendSpacing->setToolTip(QStringLiteral("相邻两个弯头之间的直管段长度（mm）；仅弯头数量 > 1 时生效"));
    m_bendH->setToolTip(QStringLiteral("gmsh 网格特征尺寸 h（mm），越小越精细但求解越慢；含支管时建议 ≤ 60"));
    m_hasBranch = new QCheckBox(QStringLiteral("含支管（三通）"), box);
    m_hasBranch->setToolTip(QStringLiteral("勾选后在主管直管段上引出 90° 支管（可单独三通，也可与弯头组合）：支管中心沿中心线弧长位置 branchZ，OCC + gmsh 划 C3D4 网格"));
    m_branchDb = makeEdit(QStringLiteral("108"));
    m_branchTb = makeEdit(QStringLiteral("6"));
    m_branchLb = makeEdit(QStringLiteral("1000"));
    m_branchZ = makeEdit(QStringLiteral("2500"));
    for (QLineEdit *edit : {m_branchDb, m_branchTb, m_branchLb, m_branchZ})
        edit->setEnabled(false);

    addUnitRow(QStringLiteral("外径 D"), m_D, QStringLiteral("mm"));
    addUnitRow(QStringLiteral("壁厚 t"), m_t, QStringLiteral("mm"));
    addUnitRow(QStringLiteral("计算管长 L"), m_L, QStringLiteral("mm（中心线总长）"));
    form->addRow(QString(), m_bendEnabled);
    form->addRow(QStringLiteral("弯头数量"), m_bendCount);
    addUnitRow(QStringLiteral("弯头角度"), m_bendAngle, QStringLiteral("°（45/90）"));
    addUnitRow(QStringLiteral("曲率半径 Rb"), m_bendRb, QStringLiteral("mm"));
    addUnitRow(QStringLiteral("弯头间直管长度"), m_bendSpacing, QStringLiteral("mm（数量 >1）"));
    addUnitRow(QStringLiteral("网格特征尺寸 h"), m_bendH, QStringLiteral("mm"));
    form->addRow(QString(), m_hasBranch);
    addUnitRow(QStringLiteral("支管外径 Db"), m_branchDb, QStringLiteral("mm"));
    addUnitRow(QStringLiteral("支管壁厚 tb"), m_branchTb, QStringLiteral("mm"));
    addUnitRow(QStringLiteral("支管长度 Lb"), m_branchLb, QStringLiteral("mm"));
    addUnitRow(QStringLiteral("支管位置 branchZ"), m_branchZ, QStringLiteral("mm（弧长 s）"));
    for (QLineEdit *edit : {m_bendAngle, m_bendRb, m_bendSpacing, m_bendH})
        edit->setEnabled(false);
    m_bendCount->setEnabled(false);
    m_geoNote = new QLabel(QStringLiteral(
        "说明：未勾选时按等直管建模并求解（C3D8）；可勾选“含弯头”或“含支管（三通）”切换到三维实体网格全流程。"), box);
    m_geoNote->setWordWrap(true);
    m_geoNote->setStyleSheet(QStringLiteral("color:#6b7a8d;font-size:8pt;padding-top:2px;"));
    form->addRow(QString(), m_geoNote);
    lay->addWidget(box);

    const auto syncElbowCountFromGeometry = [this]() {
        if (!m_elbowCount || !m_bendEnabled || !m_bendCount)
            return;
        const int n = m_bendEnabled->isChecked() ? (m_bendCount->currentIndex() + 1) : 0;
        m_elbowCount->setText(QString::number(n));
    };
    // 多弯头路径：切换弯头数量/角度/曲率半径/弯间直管时，如果当前 L 连“弯头弧长 + 弯间直管 + 两端 D/2”
    // 都放不下，自动把 L 调到可行的最小整百值，避免用户被 L 不足卡死（例如单弯管改成 2×90° 时）。
    const auto ensureMultiBendLength = [this]() {
        if (m_updatingUi || !m_bendEnabled || !m_bendEnabled->isChecked() || !m_bendCount)
            return;
        const int count = m_bendCount->currentIndex() + 1;
        if (count <= 1)
            return;
        auto val = [](QLineEdit *e, double fallback) {
            if (!e)
                return fallback;
            bool ok = false;
            const double v = normalizeNumberText(e->text()).toDouble(&ok);
            return ok ? v : fallback;
        };
        const double D = val(m_D, 0.0), Rb = val(m_bendRb, 0.0), angle = val(m_bendAngle, 0.0),
                     spacing = val(m_bendSpacing, 0.0), L = val(m_L, 0.0);
        if (D <= 0.0 || Rb <= 0.0 || angle <= 0.0 || spacing <= 0.0)
            return;
        const double arc = Rb * qDegreesToRadians(angle);
        const double minEnd = 0.5 * D;
        const double need = count * arc + (count - 1) * spacing + 2.0 * minEnd;
        if (L + 1e-6 >= need)
            return;
        const double newL = std::ceil(need / 100.0) * 100.0;
        m_updatingUi = true;
        m_L->setText(fmt(newL, 0));
        m_updatingUi = false;
        appendLog(QStringLiteral("已自动加大计算管长 L=%1 mm：%2 个 %3° 弯头弧长与 %4 段弯间直管共需 %5 mm，另需两端直管各 ≥ %6 mm（D/2）")
                      .arg(fmt(newL, 0)).arg(count).arg(fmt(angle, 0))
                      .arg(count - 1).arg(fmt(count * arc + (count - 1) * spacing, 1))
                      .arg(fmt(minEnd, 1)));
    };
    connect(m_hasBranch, &QCheckBox::toggled, this, [this, syncElbowCountFromGeometry](bool) {
        if (m_updatingUi)
            return;
        updateGeometryControls();
        ensureBranchPositionValid();
        syncElbowCountFromGeometry();
    });
    connect(m_bendEnabled, &QCheckBox::toggled, this, [this, syncElbowCountFromGeometry, ensureMultiBendLength](bool) {
        if (m_updatingUi)
            return;
        updateGeometryControls();
        ensureMultiBendLength();
        ensureBranchPositionValid();
        syncElbowCountFromGeometry();
    });
    connect(m_bendCount, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this, syncElbowCountFromGeometry, ensureMultiBendLength](int) {
        if (m_updatingUi)
            return;
        updateGeometryControls();
        ensureMultiBendLength();
        ensureBranchPositionValid();
        syncElbowCountFromGeometry();
    });
    for (QLineEdit *edit : {m_D, m_L, m_bendAngle, m_bendRb, m_bendSpacing})
        connect(edit, &QLineEdit::editingFinished, this, ensureMultiBendLength);

    m_geoStatus = new QLabel(QStringLiteral("尚未校验"), page);
    m_geoStatus->setWordWrap(true);
    m_geoStatus->setStyleSheet(QStringLiteral("color:#6b7a8d;padding:0 3px 2px 3px;"));
    lay->addWidget(m_geoStatus);
    return page;
}

QWidget *PipeWizardDialog::buildMaterialPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(4);

    auto *box = new QGroupBox(QStringLiteral("材料与许用应力"), page);
    box->setToolTip(QStringLiteral("许用应力来源随材料属性一并写入 inp / HDF5 / 校核报告；牌号自动回填，手工修改后切为自定义。"));
    auto *form = new QFormLayout(box);
    form->setContentsMargins(10, 13, 8, 8);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setSpacing(7);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    auto addUnitRow = [&](const QString &label, QLineEdit *edit, const QString &unit, const QString &unitTip = QString()) {
        auto *row = new QHBoxLayout();
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(5);
        row->addWidget(edit, 1);
        auto *u = new QLabel(unit, box);
        u->setStyleSheet(QStringLiteral("color:#7a8796;"));
        if (!unitTip.isEmpty())
            u->setToolTip(unitTip);
        row->addWidget(u);
        form->addRow(label, row);
    };

    m_grade = new QComboBox(box);
    for (int i = 0; i < kGradeCount; ++i)
        m_grade->addItem(QString::fromUtf8(kGrades[i].name));
    m_E = makeEdit(QStringLiteral("210000"));
    m_nu = makeEdit(QStringLiteral("0.3"));
    m_allow = makeEdit(QStringLiteral("137"));
    m_yield = makeEdit(QStringLiteral("245"));
    m_yield->setToolTip(QStringLiteral("屈服强度 ReL（MPa），由牌号材料库提供；自定义牌号可自行填写"));
    m_allowSource = new QComboBox(box);
    m_allowSource->addItem(QStringLiteral("ASME B31.3: min(2/3 ReL, 1/3 Rm)"));
    m_allowSource->addItem(QStringLiteral("GB/T 150 温度折减"));
    m_allowSource->addItem(QStringLiteral("用户输入"));
    m_allowSource->setToolTip(QStringLiteral("选择 ASME/GB 时按材质 ReL、Rm 与介质温度自动计算并锁定 [σ]；选择用户输入时可手工编辑 [σ]"));

    form->addRow(QStringLiteral("材质牌号"), m_grade);
    addUnitRow(QStringLiteral("弹性模量 E"), m_E, QStringLiteral("MPa"));
    addUnitRow(QStringLiteral("泊松比 ν"), m_nu, QStringLiteral("—"), QStringLiteral("无量纲，0 < ν < 0.5"));
    addUnitRow(QStringLiteral("屈服强度 ReL"), m_yield, QStringLiteral("MPa"));
    addUnitRow(QStringLiteral("许用应力 [σ]"), m_allow, QStringLiteral("MPa"));
    form->addRow(QStringLiteral("许用应力依据"), m_allowSource);
    lay->addWidget(box);

    m_matStatus = new QLabel(QStringLiteral("尚未校验"), page);
    m_matStatus->setWordWrap(true);
    m_matStatus->setStyleSheet(QStringLiteral("color:#6b7a8d;padding:0 3px 2px 3px;"));
    lay->addWidget(m_matStatus);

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
    connect(m_yield, &QLineEdit::textEdited, this, markCustom);
    connect(m_allowSource, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) {
                if (m_updatingUi)
                    return;
                applyAllowableSource();
            });
    return page;
}

QWidget *PipeWizardDialog::buildFluidPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(4);

    auto *box = new QGroupBox(QStringLiteral("流体工况"), page);
    box->setToolTip(QStringLiteral(
        "压力由流体工况计算得到（不直接输入管内压力）：根据流量、介质、管路高差和阻力，计算入口/出口净压与压降，并做汽蚀校核。"));
    auto *form = new QFormLayout(box);
    form->setContentsMargins(10, 13, 8, 8);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setSpacing(7);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    auto addUnitRow = [&](const QString &label, QLineEdit *edit, const QString &unit) {
        auto *row = new QHBoxLayout();
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(5);
        row->addWidget(edit, 1);
        auto *u = new QLabel(unit, box);
        u->setStyleSheet(QStringLiteral("color:#7a8796;"));
        row->addWidget(u);
        form->addRow(label, row);
    };

    m_pExt = makeEdit(QStringLiteral("101.325"));
    addUnitRow(QStringLiteral("外部环境压力 p_ext"), m_pExt, QStringLiteral("kPa"));
    m_pExt->setToolTip(QStringLiteral("默认标准大气压 101.325 kPa，可改 0~10000 kPa"));

    m_sourceType = new QComboBox(box);
    m_sourceType->addItem(QStringLiteral("泵扬程 H（m）"));
    m_sourceType->addItem(QStringLiteral("高位槽液位差 h（m）"));
    m_sourceType->addItem(QStringLiteral("入口表压 p_in（MPa，表压）"));
    m_sourceType->addItem(QStringLiteral("出口接外部环境"));
    m_sourceType->setToolTip(QStringLiteral(
        "泵扬程/高位槽/入口表压：入口压力由压力源决定，不随流量 Q 变化；\n"
        "出口接外部环境：入口压力 = 沿程+局部总压降 Δp(Q)，随流量增大而增大，\n"
        "可直接演示“流量变化 → 压力变化 → 应力云图变化”。"));
    form->addRow(QStringLiteral("压力来源"), m_sourceType);

    m_sourceValue = makeEdit(QStringLiteral("408"));
    m_sourceUnit = new QLabel(QStringLiteral("m"), box);
    m_sourceUnit->setStyleSheet(QStringLiteral("color:#7a8796;"));
    m_sourceUnit->setWordWrap(true);
    auto *srcRow = new QHBoxLayout();
    srcRow->setContentsMargins(0, 0, 0, 0);
    srcRow->setSpacing(5);
    srcRow->addWidget(m_sourceValue, 1);
    srcRow->addWidget(m_sourceUnit);
    form->addRow(QStringLiteral("压力来源数值"), srcRow);

    m_medium = new QComboBox(box);
    int cnt = 0;
    const MediumItem *tab = mediumTable(&cnt);
    for (int i = 0; i < cnt; ++i)
        m_medium->addItem(QString::fromUtf8(tab[i].name));
    m_mediumInfo = new QLabel(box);
    m_mediumInfo->setStyleSheet(QStringLiteral("color:#6b7a8d;"));
    m_mediumInfo->setWordWrap(true);
    form->addRow(QStringLiteral("介质（液体库）"), m_medium);
    form->addRow(QString(), m_mediumInfo);

    m_Q = makeEdit(QStringLiteral("200"));
    addUnitRow(QStringLiteral("体积流量 Q"), m_Q, QStringLiteral("m³/h"));
    m_Q->setToolTip(QStringLiteral("Q 与 v 互算；v 须满足 0 < v ≤ 5 m/s"));

    m_temperature = makeEdit(QStringLiteral("20"));
    addUnitRow(QStringLiteral("介质温度 T"), m_temperature, QStringLiteral("℃"));
    m_temperature->setToolTip(QStringLiteral("介质温度（℃）驱动 5 号液体库的密度、黏度、饱和蒸气压插值；水 10~60℃、柴油 0~80℃ 等"));
    m_roughness = makeEdit(QStringLiteral("0.045"));
    addUnitRow(QStringLiteral("管壁绝对粗糙度 ε"), m_roughness, QStringLiteral("mm"));
    m_roughness->setToolTip(QStringLiteral("新轧制钢管典型值 0.045 mm；参与 5 号 Colebrook 沿程阻力系数计算，需小于管内径"));
    m_elbowCount = makeEdit(QStringLiteral("1"));
    m_elbowZeta = makeEdit(QStringLiteral("0.168"));
    m_otherZeta = makeEdit(QStringLiteral("1.5"));
    m_dz = makeEdit(QStringLiteral("0.0"));
    m_elbowCount->setToolTip(QStringLiteral("90° 弯头个数，仅用于计算局部水头损失（压降），随几何页弯头数量自动同步，也可手改"));
    m_elbowZeta->setToolTip(QStringLiteral("单个 90° 弯头的局部阻力系数 ζ；默认按 AFT xStream/Crane 长半径弯头 r/D=1.5、DN500 的 f_T=0.012 取 14f_T=0.168，可手改"));
    m_otherZeta->setToolTip(QStringLiteral("其他局部阻力系数之和 Σζ；默认 1.5=入口 0.5+出口 1.0，含阀门/三通时可手改"));
    form->addRow(QStringLiteral("弯头数量（仅用于压降）"), m_elbowCount);
    form->addRow(QStringLiteral("单个弯头阻力系数 ζ"), m_elbowZeta);
    form->addRow(QStringLiteral("其他管件阻力系数 Σζ"), m_otherZeta);
    addUnitRow(QStringLiteral("出口相对入口高差 Δz"), m_dz, QStringLiteral("m"));
    auto *fluidNote = new QLabel(QStringLiteral(
        "说明：弯头与管件数量只影响压降计算；是否按弯管/三通建模由左侧几何页“含弯头（弯管）”“含支管（三通）”决定。"), box);
    fluidNote->setWordWrap(true);
    fluidNote->setStyleSheet(QStringLiteral("color:#6b7a8d;font-size:8pt;padding-top:2px;"));
    form->addRow(QString(), fluidNote);
    lay->addWidget(box);

    m_fluidStatus = new QLabel(QStringLiteral("尚未校验"), page);
    m_fluidStatus->setWordWrap(true);
    m_fluidStatus->setStyleSheet(QStringLiteral("color:#6b7a8d;padding:0 3px 2px 3px;"));
    lay->addWidget(m_fluidStatus);

    connect(m_sourceType, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { updateSourceUnit(); });
    connect(m_medium, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { updateMediumInfo(); });
    connect(m_temperature, &QLineEdit::textEdited, this,
            [this](const QString &) { applyAllowableSource(); });
    return page;
}

QWidget *PipeWizardDialog::buildPreviewPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(8, 6, 8, 6);
    lay->setSpacing(6);

    // 关键指标卡片：一眼看清入口/出口净压、总压降与流态
    auto *cards = new QHBoxLayout();
    cards->setContentsMargins(0, 0, 0, 0);
    cards->setSpacing(8);
    const auto addCard = [&](const QString &caption, QLabel *&value, QLabel *&sub) {
        auto *card = new QFrame(page);
        card->setObjectName(QStringLiteral("metricCard"));
        card->setMinimumHeight(62);
        card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto *v = new QVBoxLayout(card);
        v->setContentsMargins(10, 5, 10, 5);
        v->setSpacing(0);
        auto *cap = new QLabel(caption, card);
        cap->setObjectName(QStringLiteral("metricCap"));
        value = new QLabel(QStringLiteral("—"), card);
        value->setObjectName(QStringLiteral("metricValue"));
        sub = new QLabel(QStringLiteral("等待计算"), card);
        sub->setObjectName(QStringLiteral("metricSub"));
        v->addWidget(cap);
        v->addWidget(value);
        v->addWidget(sub);
        cards->addWidget(card, 1);
    };
    addCard(QStringLiteral("入口净压（相对外压）"), m_cardInValue, m_cardInSub);
    addCard(QStringLiteral("出口净压（相对外压）"), m_cardOutValue, m_cardOutSub);
    addCard(QStringLiteral("总压降"), m_cardDpValue, m_cardDpSub);
    addCard(QStringLiteral("流速 / 流态"), m_cardFlowValue, m_cardFlowSub);
    lay->addLayout(cards);

    // 结果说明表占满整块区域；曲线图（压降/挠度等）统一放在“应力云图”页签中查看
    m_previewText = new QTextEdit(page);
    m_previewText->setReadOnly(true);
    m_previewText->setMinimumHeight(170);
    m_previewText->setStyleSheet(QStringLiteral(
        "QTextEdit{border:1px solid #d7e3ef;border-radius:4px;background:#ffffff;padding:4px 8px;}"
        "QTextEdit{font-family:'Microsoft YaHei UI','Segoe UI';font-size:9pt;color:#1f2a38;}"));
    lay->addWidget(m_previewText, 1);
    m_plot = nullptr;
    return page;
}

QWidget *PipeWizardDialog::buildHandoffPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->setSpacing(0);

    m_handoffText = new QTextEdit(page);
    m_handoffText->setReadOnly(true);
    m_handoffText->setMinimumHeight(170);
    QFont mono(QStringLiteral("Consolas"));
    mono.setPointSize(9);
    m_handoffText->setFont(mono);
    lay->addWidget(m_handoffText);
    return page;
}

// ============================ 默认值与联动 ============================

void PipeWizardDialog::loadDefaults()
{
    m_updatingUi = true;
    m_D->setText(QStringLiteral("508"));
    m_t->setText(QStringLiteral("10"));
    m_L->setText(QStringLiteral("5000"));
    m_bendEnabled->setChecked(true);
    m_bendCount->setCurrentIndex(0);
    m_bendAngle->setText(QStringLiteral("90"));
    m_bendRb->setText(QStringLiteral("762"));
    m_bendSpacing->setText(QStringLiteral("400"));
    m_bendH->setText(QStringLiteral("100"));
    if (m_viewSubLabel)
        m_viewSubLabel->setText(QStringLiteral("单弯管模型 · C3D8 实体单元"));
    m_hasBranch->setChecked(false);
    m_branchDb->setText(QStringLiteral("108"));
    m_branchTb->setText(QStringLiteral("6"));
    m_branchLb->setText(QStringLiteral("1000"));
    m_branchZ->setText(QStringLiteral("2500"));

    m_grade->setCurrentIndex(0);
    m_E->setText(QStringLiteral("210000"));
    m_nu->setText(QStringLiteral("0.3"));
    m_yield->setText(QStringLiteral("245"));
    m_allow->setText(QStringLiteral("137"));
    m_allowSource->setCurrentIndex(0);
    m_allow->setEnabled(false);
    m_yield->setEnabled(false);

    m_pExt->setText(QStringLiteral("101.325"));
    // 默认演示“流量—压降—应力”耦合：出口接外部环境时入口压力 = 总压降 Δp(Q)，Q 改变会改变结构内压与应力云图。
    // 泵扬程/入口表压模式下入口压力固定，改变 Q 不会改变最大应力（这是物理口径，不是接口故障）。
    m_sourceType->setCurrentIndex(3);
    m_sourceValue->setText(QStringLiteral("408"));
    m_medium->setCurrentIndex(0);
    m_mediumName = QStringLiteral("水");
    m_rho = 998.0;
    m_mu = 1.0e-3;
    m_pvKPa = 2.34;
    m_Q->setText(QStringLiteral("3000"));
    m_temperature->setText(QStringLiteral("20"));
    m_roughness->setText(QStringLiteral("0.045"));
    m_elbowCount->setText(QStringLiteral("1"));
    m_elbowZeta->setText(QStringLiteral("0.168"));
    m_otherZeta->setText(QStringLiteral("1.5"));
    m_dz->setText(QStringLiteral("0.0"));

    for (QLineEdit *edit : findChildren<QLineEdit *>()) {
        edit->setStyleSheet(QString());
        if (edit->property("pvBaseTip").isValid())
            edit->setToolTip(edit->property("pvBaseTip").toString());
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
    m_paramsDirty = false;
    m_mesh = MeshData();
    m_meshQuality = PV::MeshQualityReport();
    m_meshQualityChecked = false;
    m_meshRefineLevel = 0;
    m_indepPending = false;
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

    updateGeometryControls();
    updateSourceUnit();
    updateMediumInfo();
    applyAllowableSource();
    refreshPreviewView();
    refreshHandoffView();
    updateFlowButtons();
}

void PipeWizardDialog::updateGeometryControls()
{
    const bool bendOn = m_bendEnabled && m_bendEnabled->isChecked();
    const bool branchOn = m_hasBranch && m_hasBranch->isChecked();
    const int bendCount = m_bendCount ? m_bendCount->currentIndex() + 1 : 1;

    if (m_bendCount)
        m_bendCount->setEnabled(bendOn);
    for (QLineEdit *edit : {m_bendAngle, m_bendRb})
        if (edit)
            edit->setEnabled(bendOn);
    if (m_bendSpacing)
        m_bendSpacing->setEnabled(bendOn && bendCount > 1);
    if (m_bendH)
        m_bendH->setEnabled(bendOn || branchOn);
    for (QLineEdit *edit : {m_branchDb, m_branchTb, m_branchLb, m_branchZ})
        if (edit)
            edit->setEnabled(branchOn);

    if (branchOn && m_bendH) {
        bool ok = false;
        const double hv = normalizeNumberText(m_bendH->text()).toDouble(&ok);
        if (!ok || hv > 60.0)
            m_bendH->setText(QStringLiteral("30")); // 相贯线附近网格需更细；h=100 时 gmsh 易失败
    }

    if (m_geoNote) {
        if (!bendOn && !branchOn) {
            m_geoNote->setText(QStringLiteral(
                "直管模式：按等直管建模并求解（C3D8 实体单元）。"));
        } else if (bendOn && !branchOn) {
            if (bendCount == 1) {
                m_geoNote->setText(QStringLiteral(
                    "单弯管模式：总长 L 为中心线展开长度，L1 = L2 = (L − Rb×θ)/2；"
                    "3 号 OCC 建模 + 结构化 C3D8 六面体网格（壁厚径向 4 层），4 号按 elbow/configured 工况求解。"));
            } else {
                m_geoNote->setText(QStringLiteral(
                    "%1 个弯头路径：L = 2×端直管 + (%2−1)×弯间直管 + %3×Rb×θ；"
                    "各弯头同角度、同曲率半径；3 号 OCC + gmsh 划 C3D4 网格，4 号按 elbow/configured 工况求解。")
                                      .arg(bendCount).arg(bendCount).arg(bendCount));
            }
        } else if (!bendOn && branchOn) {
            m_geoNote->setText(QStringLiteral(
                "三通模式：主管总长 L，支管中心距左端 branchZ，支管外径 Db/壁厚 tb/长度 Lb；"
                "3 号 OCC 建模 + gmsh 划 C3D4 网格，4 号按 tee/configured 工况求解（左端固支、右端与支管端封闭端盖）。"));
        } else {
            m_geoNote->setText(QStringLiteral(
                "弯头+支管组合：%1 个弯头（L = 2×端直管 + 弯间直管 + 弯头弧长），支管从直管段引出；"
                "branchZ 为支管中心沿中心线的弧长 s，必须落在直管段且距端部 ≥ Db/2；"
                "3 号 OCC 组合实体 + gmsh 划 C3D4 网格，4 号按 tee/configured 工况求解。")
                                  .arg(bendCount));
        }
    }
}

void PipeWizardDialog::ensureBranchPositionValid()
{
    if (m_updatingUi || !m_bendEnabled || !m_hasBranch ||
        !m_bendEnabled->isChecked() || !m_hasBranch->isChecked())
        return;
    auto parseEdit = [](QLineEdit *edit, double fallback) {
        if (!edit)
            return fallback;
        bool ok = false;
        const double v = normalizeNumberText(edit->text()).toDouble(&ok);
        return ok ? v : fallback;
    };
    const double L = parseEdit(m_L, 0.0);
    const double angle = parseEdit(m_bendAngle, 0.0);
    const double Rb = parseEdit(m_bendRb, 0.0);
    const double spacing = parseEdit(m_bendSpacing, 0.0);
    const double db = parseEdit(m_branchDb, 0.0);
    const double bz = parseEdit(m_branchZ, 0.0);
    const int count = m_bendCount ? m_bendCount->currentIndex() + 1 : 1;
    const PathLayout lay = buildPathLayout(L, count, angle, Rb, spacing);
    if (!lay.valid || db <= 0.0)
        return;
    if (bz > 0.0 && branchOnPath(lay, bz, db))
        return;
    const double suggestion = suggestBranchS(lay);
    if (suggestion > 0.0)
        m_branchZ->setText(fmt(suggestion, 1));
}

void PipeWizardDialog::applyGrade(int index)
{
    if (m_updatingUi || index < 0)
        return;
    m_updatingUi = true;
    if (index < kGradeCount - 1) {
        m_E->setText(fmt(kGrades[index].E, 0));
        m_nu->setText(fmt(kGrades[index].nu, 2));
        m_yield->setText(fmt(kGrades[index].ReL, 1));
        m_allowSource->setCurrentIndex(index == 0 ? 0 : 1);
    } else {
        // 选“自定义”：保留当前数值，许用应力依据切换为用户输入
        m_allowSource->setCurrentIndex(2);
    }
    m_updatingUi = false;
    applyAllowableSource();
}

void PipeWizardDialog::applyAllowableSource()
{
    if (!m_allowSource || !m_allow || !m_yield || !m_grade)
        return;
    const int sourceIdx = m_allowSource->currentIndex();
    const int gradeIdx = m_grade->currentIndex();
    if (sourceIdx == 2 || gradeIdx < 0 || gradeIdx >= kGradeCount - 1) {
        // 用户输入 / 自定义牌号：允许手工填写许用应力与屈服强度
        m_allow->setEnabled(true);
        m_yield->setEnabled(gradeIdx == kGradeCount - 1 || sourceIdx == 2);
        return;
    }
    const double ReL = kGrades[gradeIdx].ReL;
    const double Rm = kGrades[gradeIdx].Rm;
    double val = 0.0;
    if (sourceIdx == 0) {
        val = std::min(2.0 / 3.0 * ReL, 1.0 / 3.0 * Rm);
    } else {
        // GB/T 150 温度折减：20℃ 起按 50→100→150→200℃ 线性折减至 0.70
        bool okT = false;
        double tempC = normalizeNumberText(m_temperature ? m_temperature->text() : QStringLiteral("20")).toDouble(&okT);
        if (!okT || !std::isfinite(tempC))
            tempC = 20.0;
        double factor = 1.0;
        if (tempC <= 50.0)
            factor = 1.0;
        else if (tempC >= 200.0)
            factor = 0.70;
        else if (tempC <= 100.0)
            factor = 1.0 - (tempC - 50.0) / 50.0 * 0.10;
        else if (tempC <= 150.0)
            factor = 0.90 - (tempC - 100.0) / 50.0 * 0.10;
        else
            factor = 0.80 - (tempC - 150.0) / 50.0 * 0.10;
        val = std::min(ReL / 1.5, Rm / 2.7) * factor;
    }
    const bool prev = m_updatingUi;
    m_updatingUi = true;
    m_yield->setText(fmt(ReL, 1));
    m_allow->setText(fmt(val, 1));
    m_yield->setEnabled(false);
    m_allow->setEnabled(false);
    m_updatingUi = prev;
    if (m_matStatus)
        m_matStatus->setText(QStringLiteral("许用应力按“%1”自动计算：ReL=%2 MPa，Rm=%3 MPa → [σ]=%4 MPa")
                                 .arg(m_allowSource->currentText(), fmt(ReL, 1), fmt(Rm, 1), fmt(val, 1)));
}

void PipeWizardDialog::updateSourceUnit()
{
    const int idx = m_sourceType ? m_sourceType->currentIndex() : 0;
    const bool outlet = (idx == int(PressureSourceType::OutletToAmbient));
    m_sourceValue->setEnabled(!outlet);
    if (outlet) {
        m_sourceUnit->setText(QStringLiteral("出口通环境：入口压力 = 总压降 Δp(Q)，随流量变化"));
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
    m_mediumInfo->setText(QStringLiteral("20 ℃ 参考物性：ρ = %1 kg/m³，μ = %2 Pa·s，p_v = %3 kPa；计算时由 5 号液体库按温度插值")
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
    if (!edit->property("pvBaseTip").isValid())
        edit->setProperty("pvBaseTip", edit->toolTip());
    QString err;
    for (const PV::Issue &issue : check.issues) {
        if (issue.field == field && issue.blocking) {
            err = issue.message;
            break;
        }
    }
    if (err.isEmpty()) {
        edit->setStyleSheet(QString());
        edit->setToolTip(edit->property("pvBaseTip").toString());
    } else {
        edit->setStyleSheet(QStringLiteral("QLineEdit{border:1px solid #d03b3b;background:#fff2f2;border-radius:3px;padding:3px;}"));
        edit->setToolTip(err);
    }
}

bool PipeWizardDialog::collectGeometry(PipeGeometry *out, PV::CheckResult &check)
{
    double D = 0.0, t = 0.0, L = 0.0, bendAngle = 90.0, bendRb = 0.0, bendH = 120.0, bendSpacing = 0.0;
    const int bendCount = m_bendCount ? qBound(1, m_bendCount->currentIndex() + 1, 3) : 1;
    const bool hasBend = m_bendEnabled && m_bendEnabled->isChecked();
    const bool hasBranch = m_hasBranch && m_hasBranch->isChecked();
    const bool okD = readField(m_D, QStringLiteral("外径"), QStringLiteral("mm"), 60.0, 2000.0, true, true, &D, check);
    const bool okT = readField(m_t, QStringLiteral("壁厚"), QStringLiteral("mm"), 1.0, 50.0, true, true, &t, check);
    const bool okL = readField(m_L, QStringLiteral("计算管长"), QStringLiteral("mm"), 0.0, 1.0e6, false, true, &L, check);
    bool okAngle = true, okRb = true, okH = true, okSpacing = true;
    if (hasBend) {
        okAngle = readField(m_bendAngle, QStringLiteral("弯头角度"), QStringLiteral("°"), 45.0, 90.0, true, true, &bendAngle, check);
        okRb = readField(m_bendRb, QStringLiteral("弯头曲率半径"), QStringLiteral("mm"), 0.0, 1.0e5, false, true, &bendRb, check);
        if (bendCount > 1)
            okSpacing = readField(m_bendSpacing, QStringLiteral("弯头间直管长度"), QStringLiteral("mm"),
                                  1.0, 1.0e5, false, true, &bendSpacing, check);
    }
    if (hasBend || hasBranch) {
        okH = readField(m_bendH, hasBranch ? QStringLiteral("支管网格特征尺寸") : QStringLiteral("弯管网格特征尺寸"),
                        QStringLiteral("mm"), 1.0, 500.0, true, true, &bendH, check);
    }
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
    if (hasBend && okAngle && std::fabs(bendAngle - 45.0) > 1e-9 && std::fabs(bendAngle - 90.0) > 1e-9) {
        check.add(PV::ErrorCode::E008_ElbowRadius, PV::Severity::Error, QStringLiteral("弯头角度"),
                  QStringLiteral("弯头角度仅支持 45° 或 90°，当前为 %1°").arg(fmt(bendAngle, 1)), true);
    }
    if (hasBend && okD && okRb) {
        PV::Validator validator;
        check.issues.append(validator.validateElbow(bendRb, D).issues);
    }
    PathLayout pathLayout;
    if (hasBend && okL && okAngle && okRb && (bendCount == 1 || okSpacing) &&
        (std::fabs(bendAngle - 45.0) < 1e-9 || std::fabs(bendAngle - 90.0) < 1e-9)) {
        pathLayout = buildPathLayout(L, bendCount, bendAngle, bendRb, bendCount > 1 ? bendSpacing : 0.0);
        if (!pathLayout.valid) {
            check.add(PV::ErrorCode::E001_OutOfRange, PV::Severity::Error, QStringLiteral("计算管长"),
                      pathLayout.error, true);
        }
    }
    double db = 0.0, tb = 0.0, lb = 0.0, bz = 0.0;
    bool okDb = true, okTb = true, okLb = true, okBz = true;
    if (hasBranch) {
        okDb = readField(m_branchDb, QStringLiteral("支管外径"), QStringLiteral("mm"), 0.0, 2000.0, false, true, &db, check);
        okTb = readField(m_branchTb, QStringLiteral("支管壁厚"), QStringLiteral("mm"), 1.0, 50.0, true, true, &tb, check);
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
        if (hasBend && pathLayout.valid && okBz && okDb && bz > 0.0 && bz < L && !branchOnPath(pathLayout, bz, db)) {
            QStringList ranges;
            for (const auto &r : pathLayout.straightRanges)
                ranges << QStringLiteral("[%1, %2]").arg(fmt(r.first, 1), fmt(r.second, 1));
            check.add(PV::ErrorCode::E001_OutOfRange, PV::Severity::Error, QStringLiteral("支管位置"),
                      QStringLiteral("弯头+支管组合时 branchZ=%1 mm 必须位于直管段且距该直管段两端 ≥ Db/2=%2 mm；"
                                     "当前可用直管段弧长区间为 %3 mm（需各向内缩 %2 mm）")
                          .arg(fmt(bz, 1), fmt(db / 2.0, 1), ranges.join(QStringLiteral("、"))), true);
        }
    }
    markField(m_D, check, QStringLiteral("外径"));
    markField(m_t, check, QStringLiteral("壁厚"));
    markField(m_L, check, QStringLiteral("计算管长"));
    if (hasBend) {
        markField(m_bendAngle, check, QStringLiteral("弯头角度"));
        markField(m_bendRb, check, QStringLiteral("弯头曲率半径"));
        if (bendCount > 1)
            markField(m_bendSpacing, check, QStringLiteral("弯头间直管长度"));
        markField(m_bendH, check, QStringLiteral("弯管网格特征尺寸"));
    }
    if (hasBranch) {
        markField(m_branchDb, check, QStringLiteral("支管外径"));
        markField(m_branchTb, check, QStringLiteral("支管壁厚"));
        markField(m_branchLb, check, QStringLiteral("支管长度"));
        markField(m_branchZ, check, QStringLiteral("支管位置"));
        markField(m_bendH, check, QStringLiteral("支管网格特征尺寸"));
    }
    if (check.hasBlocker())
        return false;
    out->D = D;
    out->t = t;
    out->L = L;
    out->hasBend = hasBend;
    out->bendCount = hasBend ? bendCount : 0;
    out->bendSpacing = hasBend ? bendSpacing : 0.0;
    out->bendAngleDeg = hasBend ? bendAngle : 90.0;
    out->bendRb = hasBend ? bendRb : 0.0;
    out->bendMeshH = (hasBend || hasBranch) ? bendH : 0.0;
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
        // 避免与 validateNumber 重复报同一字段：validateMaterial 的 E/ν 规则与 readField 范围一致，不再按 ok 过滤
        for (const PV::Issue &issue : m.issues) {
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
    double temperature = 20.0, roughness = 0.045;
    (void)readField(m_pExt, QStringLiteral("外部环境压力"), QStringLiteral("kPa"), 0.0, 10000.0, true, true, &pExt, check);
    (void)readField(m_Q, QStringLiteral("体积流量"), QStringLiteral("m³/h"), 0.0, 1.0e6, false, true, &Q, check);
    (void)readField(m_temperature, QStringLiteral("介质温度"), QStringLiteral("℃"), -20.0, 200.0, true, true, &temperature, check);
    (void)readField(m_roughness, QStringLiteral("管壁绝对粗糙度"), QStringLiteral("mm"), 0.0, 20.0, true, true, &roughness, check);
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
    markField(m_temperature, check, QStringLiteral("介质温度"));
    markField(m_roughness, check, QStringLiteral("管壁绝对粗糙度"));
    markField(m_elbowCount, check, QStringLiteral("弯头数量"));
    markField(m_elbowZeta, check, QStringLiteral("单个弯头ζ"));
    markField(m_otherZeta, check, QStringLiteral("其他局部阻力"));
    markField(m_dz, check, QStringLiteral("标高差"));
    markField(m_sourceValue, check, QStringLiteral("入口表压"));

    if (check.hasBlocker())
        return false;

    const int medIdx = qBound(0, f.mediumIndex, int(sizeof(kMediumTMin) / sizeof(kMediumTMin[0])) - 1);
    if (temperature < kMediumTMin[medIdx] || temperature > kMediumTMax[medIdx]) {
        check.add(PV::ErrorCode::E001_OutOfRange, PV::Severity::Error, QStringLiteral("介质温度"),
                  QStringLiteral("介质“%1”物性表温度范围为 %2~%3 ℃，当前 %4 ℃；请调整温度或更换介质")
                      .arg(f.medium).arg(fmt(kMediumTMin[medIdx], 1), fmt(kMediumTMax[medIdx], 1), fmt(temperature, 1)), true);
        markField(m_temperature, check, QStringLiteral("介质温度"));
        return false;
    }

    f.temperatureC = temperature;
    f.roughnessMm = roughness;
    f.pExtKPa = pExt;
    f.sourceValue = srcVal;
    f.Q = Q;
    f.elbowCount = int(std::llround(elbowCount));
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
        m_previewText->setHtml(QStringLiteral(
            "<div style='color:#5a6b80;line-height:150%;'>"
            "<p style='font-size:10pt;color:#33465c;'><b>尚未计算压力</b></p>"
            "<p>请确认左侧“管道几何 / 材料与许用应力 / 流体工况”，"
            "然后点击工具栏的 <b>计算压力</b>。</p>"
            "<p style='color:#7a8796;'>说明：管内压力由流量、介质和管路条件计算得到，"
            "不需要也不提供手工输入；后续结构计算使用“净压”＝绝对压力 − 外部环境压力。</p></div>"));
        if (m_cardInValue) { m_cardInValue->setText(QStringLiteral("—")); m_cardInSub->setText(QStringLiteral("等待计算")); }
        if (m_cardOutValue) { m_cardOutValue->setText(QStringLiteral("—")); m_cardOutSub->setText(QStringLiteral("等待计算")); }
        if (m_cardDpValue) { m_cardDpValue->setText(QStringLiteral("—")); m_cardDpSub->setText(QStringLiteral("等待计算")); }
        if (m_cardFlowValue) { m_cardFlowValue->setText(QStringLiteral("—")); m_cardFlowSub->setText(QStringLiteral("等待计算")); }
        if (m_plot)
            m_plot->setData(0.0, 0.0, false);
        return;
    }

    const PipeGeometry g = geometryInput();
    const FluidCaseInput f = fluidInput();
    const FluidPreviewResult &r = m_lastFluid;
    const double sumZeta = double(f.elbowCount) * f.elbowZeta + f.otherZeta;

    // 顶部指标卡
    if (m_cardInValue) {
        m_cardInValue->setText(fmt(r.pGaugeIn, 4) + QStringLiteral(" MPa"));
        m_cardInSub->setText(QStringLiteral("绝对压力 %1 MPa").arg(fmt(r.pAbsIn, 4)));
        m_cardOutValue->setText(fmt(r.pGaugeOut, 4) + QStringLiteral(" MPa"));
        m_cardOutSub->setText(QStringLiteral("绝对压力 %1 MPa").arg(fmt(r.pAbsOut, 4)));
        m_cardDpValue->setText(fmt(r.dpTotal_MPa * 1000.0, 3) + QStringLiteral(" kPa"));
        m_cardDpSub->setText(QStringLiteral("沿程损失 %1 + 局部损失 %2 kPa")
                                 .arg(fmt(r.dpF_MPa * 1000.0, 3), fmt(r.dpM_MPa * 1000.0, 3)));
        m_cardFlowValue->setText(fmt(r.v, 3) + QStringLiteral(" m/s"));
        m_cardFlowSub->setText(QStringLiteral("%1 · 雷诺数 %2").arg(r.regime, QString::number(r.Re, 'f', 0)));
    }

    // 结构化结果表（通俗中文说明，隐藏内部模块编号与开发术语）
    QString srcDesc;
    switch (f.sourceType) {
    case PressureSourceType::PumpHead: srcDesc = QStringLiteral("泵扬程 H = %1 m").arg(fmt(f.sourceValue, 2)); break;
    case PressureSourceType::TankLevel: srcDesc = QStringLiteral("高位槽液位差 h = %1 m").arg(fmt(f.sourceValue, 2)); break;
    case PressureSourceType::InletPressure: srcDesc = QStringLiteral("系统入口表压 = %1 MPa").arg(fmt(f.sourceValue, 4)); break;
    case PressureSourceType::OutletToAmbient: srcDesc = QStringLiteral("出口通外部环境（出口表压为 0）"); break;
    }

    const QString cellL = QStringLiteral("width='24%' style='color:#66758a;padding:3px 4px;vertical-align:top;'");
    const QString cellR = QStringLiteral("style='color:#1f2a38;padding:3px 4px;'");
    const QString secL = QStringLiteral("colspan='2' style='background:#eef4fa;color:#17527e;font-weight:bold;padding:4px 6px;'");
    auto row = [&](const QString &label, const QString &value) {
        return QStringLiteral("<tr><td %1>%2</td><td %3>%4</td></tr>").arg(cellL, label, cellR, value);
    };
    auto sec = [&](const QString &title) {
        return QStringLiteral("<tr><td %1>%2</td></tr>").arg(secL, title);
    };
    const QString dataSource = m_fluidResult.official
        ? QStringLiteral("正式计算结果")
        : QStringLiteral("界面预览算法（介质库中无该介质，结果仅供参考）");
    const QString cavHtml = r.cavitationRisk
        ? QStringLiteral("<span style='color:#c0392b;font-weight:bold;'>不通过（有汽蚀风险）</span>")
        : QStringLiteral("<span style='color:#1c7a3a;font-weight:bold;'>通过（最低压力高于汽化压力）</span>");

    QStringList rows;
    rows << sec(QStringLiteral("计算条件"));
    rows << row(QStringLiteral("介质与来源"), QStringLiteral("%1　·　T = %2 ℃　·　%3")
                                            .arg(f.medium, fmt(f.temperatureC, 1), dataSource));
    rows << row(QStringLiteral("管道尺寸"), QStringLiteral("外径 %1 mm　·　壁厚 %2 mm　·　长度 %3 m　·　内径 %4 mm")
                                            .arg(fmt(g.D, 1), fmt(g.t, 1), fmt(g.L / 1000.0, 2), fmt(r.Di, 1)));
    rows << row(QStringLiteral("压力来源"), QStringLiteral("%1　·　体积流量 %2 m³/h").arg(srcDesc, fmt(f.Q, 2)));
    rows << row(QStringLiteral("环境、粗糙度与高差"),
                QStringLiteral("外部环境压力 %1 kPa　·　绝对粗糙度 ε = %2 mm　·　出口相对入口高差 Δz = %3 m")
                    .arg(fmt(f.pExtKPa, 3), fmt(f.roughnessMm, 4), fmt(f.deltaZ, 2)));
    rows << sec(QStringLiteral("流动与压力损失"));
    rows << row(QStringLiteral("流速 / 流态"), QStringLiteral("%1 m/s　·　雷诺数 %2（%3）")
                                                .arg(fmt(r.v, 4), QString::number(r.Re, 'f', 1), r.regime));
    rows << row(QStringLiteral("沿程阻力系数 λ"), QStringLiteral("%1（用于计算沿程压力损失）").arg(fmt(r.lambda, 4)));
    rows << row(QStringLiteral("沿程压力损失"), QStringLiteral("%1 kPa").arg(fmt(r.dpF_MPa * 1000.0, 3)));
    rows << row(QStringLiteral("局部压力损失"), QStringLiteral("%1 kPa（弯头 %2 个 × 阻力系数 %3 + 其他管件 %4，合计 Σζ = %5）")
                                                .arg(fmt(r.dpM_MPa * 1000.0, 3))
                                                .arg(f.elbowCount).arg(fmt(f.elbowZeta, 2), fmt(f.otherZeta, 2), fmt(sumZeta, 2)));
    rows << row(QStringLiteral("总压降"), QStringLiteral("<b>%1 kPa</b>（沿程损失 + 局部损失 = 入口压力 − 出口压力）")
                                                  .arg(fmt(r.dpTotal_MPa * 1000.0, 3)));
    rows << sec(QStringLiteral("压力结果与校核"));
    rows << row(QStringLiteral("入口压力"), QStringLiteral("净压 <b>%1 MPa</b>（绝对压力 %2 MPa − 外部压力 %3 MPa）")
                                          .arg(fmt(r.pGaugeIn, 4), fmt(r.pAbsIn, 4), fmt(f.pExtKPa / 1000.0, 4)));
    rows << row(QStringLiteral("出口压力"), QStringLiteral("净压 <b>%1 MPa</b>（绝对压力 %2 MPa − 外部压力 %3 MPa）")
                                          .arg(fmt(r.pGaugeOut, 4), fmt(r.pAbsOut, 4), fmt(f.pExtKPa / 1000.0, 4)));
    rows << row(QStringLiteral("全线最低绝对压力"), QStringLiteral("%1 MPa（距汽化压力还有 %2 MPa 余量）")
                                            .arg(fmt(r.pAbsMin, 4), fmt(r.cavitationMargin, 4)));
    rows << row(QStringLiteral("汽蚀校核"), cavHtml);
    rows << row(QStringLiteral("提示与告警"), r.warnings.isEmpty()
                                             ? QStringLiteral("无")
                                             : QStringLiteral("<span style='color:#a26a00;'>%1</span>").arg(r.warnings.join(QStringLiteral("；"))));
    rows << row(QStringLiteral("后续用途"), QStringLiteral("入口、出口净压将作为结构应力计算的边界压力（入口→出口）"));

    m_previewText->setHtml(QStringLiteral(
        "<table width='100%' cellspacing='0' cellpadding='2' style='border-collapse:collapse;'>%1</table>")
        .arg(rows.join(QString())));
    if (m_plot)
        m_plot->setData(r.pGaugeIn, r.pGaugeOut, true);

    if (r.cavitationRisk || r.externalPressureWarn)
        m_banner->setText(QStringLiteral("<b>压力结果预览</b>　<span style='color:#a26a00;'>存在告警（见结果表），告警不阻断计算，但请在报告中说明。</span>"));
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
    lines << QStringLiteral("▸ 3 号（建模/网格）：D=%1 mm，t=%2 mm，L=%3 mm；%4")
                 .arg(fmt(g.D, 1), fmt(g.t, 1), fmt(g.L, 1),
                      g.hasBend
                          ? (g.hasBranch
                                 ? QStringLiteral("%1 个弯头+支管组合（θ=%2°、R_b=%3 mm，OCC 组合实体 + gmsh C3D4 网格）")
                                       .arg(g.bendCount).arg(fmt(g.bendAngleDeg, 0), fmt(g.bendRb, 1))
                                 : (g.bendCount > 1
                                        ? QStringLiteral("多弯头路径 %1 个弯头（θ=%2°、R_b=%3 mm、弯间 %4 mm，OCC + gmsh C3D4 网格）")
                                              .arg(g.bendCount).arg(fmt(g.bendAngleDeg, 0), fmt(g.bendRb, 1), fmt(g.bendSpacing, 1))
                                        : QStringLiteral("单弯管 %1°、R_b=%2 mm（%3D），OCC 建模 + 结构化 C3D8 六面体网格（壁厚径向 4 层）")
                                              .arg(fmt(g.bendAngleDeg, 0), fmt(g.bendRb, 1), fmt(g.bendRb / g.D, 2))))
                          : (g.hasBranch ? QStringLiteral("直管+支管三通（OCC 建模 + gmsh C3D4 网格）")
                                         : QStringLiteral("等直管 C3D8 结构化网格")));
    if (g.hasBranch) {
        lines << QStringLiteral("   支管（三通）：D_b=%1 mm，t_b=%2 mm，L_b=%3 mm，位置%4=%5 mm")
                     .arg(fmt(g.branchDb, 1), fmt(g.branchTb, 1), fmt(g.branchLb, 1),
                          g.hasBend ? QStringLiteral("弧长 s") : QStringLiteral(" z_b"), fmt(g.branchZ, 1));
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
    lines << QStringLiteral("      几何页勾选“含弯头（弯管）”或“含支管（三通）”后，3 号建模划网格（单弯管结构化 C3D8 六面体、壁厚径向 4 层；多弯头/三通/组合一阶 C3D4），4 号按 elbow/tee configured 工况求解；二者同时勾选为弯头+支管组合；未勾选按等直管 C3D8。");
    m_handoffText->setPlainText(lines.join(QStringLiteral("\n")));
}

// ============================ 工作台交互 ============================

void PipeWizardDialog::onComputePreview()
{
    for (int step : {0, 1, 2}) {
        if (!validateStep(step, !m_sweepActive)) {
            if (m_sweepActive)
                m_sweepCaseFailed = true;
            return;
        }
    }
    m_paramsDirty = false;
    refreshPreviewView();
    refreshHandoffView();
    if (!m_selfTest)
        onBuildMesh(); // 压力与三维模型同屏刷新
    updateFlowButtons();
    if (m_workspaceTabs) {
        if (m_postTab) {
            const int postIdx = m_workspaceTabs->indexOf(m_postTab);
            if (postIdx >= 0)
                m_workspaceTabs->removeTab(postIdx);
        }
        m_workspaceTabs->setCurrentIndex(0);
    }
    if (m_leftPane)
        m_leftPane->setVisible(true);
    if (m_viewportCard)
        m_viewportCard->setVisible(true);
}

bool PipeWizardDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Wheel && qobject_cast<QComboBox *>(watched) != nullptr) {
        event->ignore();
        return true; // 左侧滚动面板滚动时，不让下拉框跟着变值
    }
    return QDialog::eventFilter(watched, event);
}

void PipeWizardDialog::onReset()
{
    loadDefaults();
    if (m_workspaceTabs) {
        if (m_postTab) {
            const int postIdx = m_workspaceTabs->indexOf(m_postTab);
            if (postIdx >= 0)
                m_workspaceTabs->removeTab(postIdx);
        }
        m_workspaceTabs->setCurrentIndex(0);
    }
    if (m_leftPane)
        m_leftPane->setVisible(true);
    if (m_viewportCard)
        m_viewportCard->setVisible(true);
    if (m_rightSplit)
        m_rightSplit->setSizes(QList<int>{410, 330});
    m_banner->setText(QStringLiteral(
        "<b>压力管道应力分析</b>　"
        "<span style='color:#4a5568;'>已恢复默认参数（DN500 水，Q=200 m³/h，H=408 m，外部环境压力 101.325 kPa）。</span>"));
    if (m_statusLabel)
        m_statusLabel->setText(QStringLiteral("已恢复默认参数 · DN500 水 · Q=200 m³/h · H=408 m"));
    QTimer::singleShot(0, this, [this]() {
        if (!m_selfTest && !m_hasPreview)
            onComputePreview();
    });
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
    g.hasBend = m_bendEnabled && m_bendEnabled->isChecked();
    g.bendCount = g.hasBend ? (m_bendCount ? qBound(1, m_bendCount->currentIndex() + 1, 3) : 1) : 0;
    g.bendSpacing = 0.0;
    g.bendAngleDeg = 90.0;
    g.bendRb = 0.0;
    g.bendMeshH = 0.0;
    if (g.hasBend) {
        v = normalizeNumberText(m_bendAngle->text()).toDouble(&ok);
        if (ok && v > 0.0)
            g.bendAngleDeg = v;
        v = normalizeNumberText(m_bendRb->text()).toDouble(&ok);
        if (ok && v > 0.0)
            g.bendRb = v;
        if (g.bendCount > 1) {
            v = normalizeNumberText(m_bendSpacing->text()).toDouble(&ok);
            if (ok && v > 0.0)
                g.bendSpacing = v;
        }
    }
    g.hasBranch = m_hasBranch->isChecked();
    if (g.hasBend || g.hasBranch) {
        v = normalizeNumberText(m_bendH->text()).toDouble(&ok);
        if (ok && v > 0.0)
            g.bendMeshH = v;
    }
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
    v = normalizeNumberText(m_yield ? m_yield->text() : QStringLiteral("0")).toDouble(&ok);
    if (ok)
        m.yieldStrength = v;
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
    f.temperatureC = normalizeNumberText(m_temperature->text()).toDouble();
    f.roughnessMm = normalizeNumberText(m_roughness->text()).toDouble();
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
    auto isAscii = [](const QString &s) {
        for (const QChar ch : s) {
            if (ch.unicode() > 127)
                return false;
        }
        return true;
    };
    auto writableAsciiDir = [&isAscii](const QString &base) {
        if (base.trimmed().isEmpty() || !isAscii(base))
            return false;
        if (!QDir().mkpath(base))
            return false;
        QFile probe(QDir(base).filePath(
            QStringLiteral(".pv_write_test_%1").arg(QCoreApplication::applicationPid())));
        if (!probe.open(QIODevice::WriteOnly))
            return false;
        probe.close();
        probe.remove();
        return true;
    };
    // 中文用户名下 %TEMP% 含非 ASCII 字符：依次尝试可写的 ASCII 目录，不再固定回退到 C:/PVSuite_UI。
    const QStringList candidates = {
        qEnvironmentVariable("PV_WORK_DIR"),
        QDir(QDir::tempPath()).filePath(QStringLiteral("PVSuite_UI")),
        qEnvironmentVariable("ProgramData").isEmpty()
            ? QString()
            : QDir(qEnvironmentVariable("ProgramData")).filePath(QStringLiteral("PVStress/UI")),
        qEnvironmentVariable("PUBLIC").isEmpty()
            ? QString()
            : QDir(qEnvironmentVariable("PUBLIC")).filePath(QStringLiteral("PVStress/UI")),
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("work")),
    };
    QString base;
    for (const QString &candidate : candidates) {
        if (writableAsciiDir(candidate)) {
            base = candidate;
            break;
        }
    }
    if (base.isEmpty()) {
        // 最后兜底：仍使用系统临时目录（配合 PVGeometry / 求解器的 Unicode 路径支持），不写 C 盘根目录。
        base = QDir(QDir::tempPath()).filePath(QStringLiteral("PVSuite_UI"));
        QDir().mkpath(base);
    }
    // 每个 PVUI 进程使用独立会话目录，避免多开实例或复用旧目录时互相覆盖配置/网格/结果
    const QString session = QDir(base).filePath(
        QStringLiteral("session_%1").arg(QCoreApplication::applicationPid()));
    QDir().mkpath(session);
    m_workDir = QDir::cleanPath(session);
    return m_workDir;
}

void PipeWizardDialog::appendLog(const QString &line)
{
    const QString stamped = QStringLiteral("[%1] %2")
                                .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")), line);
    m_pipelineLog << stamped;
    if (m_statusLabel)
        m_statusLabel->setText(stamped.left(160));
    refreshHandoffView();
}

void PipeWizardDialog::updateFlowButtons()
{
    if (m_openBtn)
        m_openBtn->setEnabled(!m_solverBusy);
    if (m_meshBtn) {
        m_meshBtn->setEnabled(!m_solverBusy);
        m_meshBtn->setText(QStringLiteral("生成网格"));
    }
    if (m_refineBtn) {
        m_refineBtn->setEnabled(!m_solverBusy);
        m_refineBtn->setToolTip(m_meshQualityChecked && !m_meshQuality.passed
            ? QStringLiteral("当前网格质量不合格：点击按 h×0.7 重新划分（直管径向减半）")
            : QStringLiteral("一键减小网格特征尺寸 h 重新划分并刷新质量检查"));
    }
    const bool qualityOk = m_meshReady && m_meshQualityChecked && m_meshQuality.passed;
    const bool solveReady = qualityOk && m_hasPreview && !m_paramsDirty && !m_solverBusy;
    if (m_solveBtn) {
        m_solveBtn->setEnabled(solveReady);
        m_solveBtn->setText(m_solverBusy ? QStringLiteral("求解中…")
                                         : QStringLiteral("运行求解"));
        m_solveBtn->setToolTip(solveReady
            ? QStringLiteral("调用 4 号 PVSolver/CalculiX：写配置 → 求解 → 解析 frd/dat")
            : (m_paramsDirty ? QStringLiteral("参数已修改，请先重新点击“计算压力”")
                             : (m_meshReady && m_meshQualityChecked && !m_meshQuality.passed
                                    ? QStringLiteral("网格质量不合格（硬门槛阻断）：请点击“加密重划”或调整网格 h")
                                    : QStringLiteral("请先完成压力计算与网格生成"))));
    }
    const bool haveResult = m_solverDone && !m_resultCsvPath.isEmpty();
    if (m_indepBtn) {
        m_indepBtn->setEnabled(haveResult && !m_paramsDirty && !m_solverBusy);
        m_indepBtn->setToolTip(haveResult && !m_paramsDirty && !m_solverBusy
            ? QStringLiteral("以当前网格为基准，自动按 h/2 加密重划并再次求解，比较两套 max σ_vm（≤5% 通过）")
            : QStringLiteral("需先完成一次求解，再执行 h 与 h/2 的网格无关性对照"));
    }
    if (m_postBtn) {
        const bool cloudActive = m_postTab && m_workspaceTabs && m_workspaceTabs->currentWidget() == m_postTab;
        m_postBtn->setEnabled(cloudActive || (haveResult && !m_paramsDirty));
        m_postBtn->setText(cloudActive ? QStringLiteral("← 返回建模") : QStringLiteral("应力云图"));
        m_postBtn->setToolTip(cloudActive
            ? QStringLiteral("返回建模工作台（也可点击云图页签左上角的返回按钮）")
            : (haveResult && !m_paramsDirty
                ? QStringLiteral("查看三维应力云图、挠度/压降曲线与应力线性化结果")
                : QStringLiteral("需先完成“运行求解”；当前尚无可用的应力结果")));
    }
    if (m_exportBtn) {
        m_exportBtn->setEnabled(haveResult && !m_paramsDirty);
        m_exportBtn->setText(QStringLiteral("导出报告"));
        m_exportBtn->setToolTip(haveResult && !m_paramsDirty
            ? QStringLiteral("选择导出文件夹，生成 7 号 HDF5 工程文件 + CSV + Markdown 校核报告")
            : QStringLiteral("需先完成“运行求解”；当前尚无可导出的结果"));
    }
    if (m_sweepBtn) {
        m_sweepBtn->setEnabled(haveResult && !m_paramsDirty && !m_solverBusy && !m_sweepActive);
        m_sweepBtn->setText(m_sweepActive ? QStringLiteral("扫描中…") : QStringLiteral("参数扫描"));
    }
}

void PipeWizardDialog::onBuildMesh()
{
    if (m_solverBusy)
        return;
    if (!validateStep(0, !m_sweepActive)) {
        if (m_sweepActive)
            m_sweepCaseFailed = true;
        return;
    }
    PipeGeometry g = geometryInput();
    ensureWorkDir();

    PV::PVModelBuilder builder;
    PV::BuildResult br;
    PV::MeshData mesh;
    const bool hasBend = g.hasBend;
    const bool hasBranch = g.hasBranch;
    const bool combined = hasBend && hasBranch;
    const bool multiPath = hasBend && g.bendCount > 1;
    PathLayout pathLayout;
    QVector<PV::FastCaePathItem> fastItems;
    BendDims bd;
    double teeL1 = 0.0, teeL2 = 0.0;
    QString gmshExe;
    auto failMesh = [&](const QString &title, const QString &msg) {
        appendLog(QStringLiteral("%1：%2").arg(title, msg));
        if (m_sweepActive)
            m_sweepCaseFailed = true;
        else if (!m_selfTest)
            QMessageBox::warning(this, title, msg);
        else { m_selfTestFailed = true; m_selfTestDone = true; m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n")); }
    };
    if (hasBend) {
        pathLayout = buildPathLayout(g.L, g.bendCount, g.bendAngleDeg, g.bendRb,
                                     g.bendCount > 1 ? g.bendSpacing : 0.0);
        if (!pathLayout.valid) {
            failMesh(QStringLiteral("3 号建模失败"), pathLayout.error);
            return;
        }
        bd.L1 = pathLayout.endStraight;
        bd.L2 = pathLayout.endStraight;
        bd.arc = pathLayout.arc;
        fastItems.reserve(int(pathLayout.items.size()));
        for (const PV::PVModelBuilder::PathItem &it : pathLayout.items) {
            PV::FastCaePathItem fi;
            fi.isBend = it.isBend;
            fi.length = it.length;
            fi.angleDeg = it.angleDeg;
            fi.Rb = it.Rb;
            fastItems.append(fi);
        }
        if (combined || multiPath) {
            gmshExe = resolveGmshExe();
            if (gmshExe.isEmpty()) {
                failMesh(QStringLiteral("3 号弯管网格失败"),
                         QStringLiteral("未找到 gmsh.exe。请确认可运行版存在 runtime/gmsh/gmsh.exe，"
                                        "或设置环境变量 PV_GMSH_EXE 指向 gmsh.exe。"));
                return;
            }
        }
        PV::MeshParams mp;
        mp.h = g.bendMeshH;
        mp.secondOrder = false; // 多弯头/组合/三通一阶 C3D4；单弯管用结构化 C3D8（见下方分支）
        double usedH = g.bendMeshH;
        // 多弯头/弯头+支管用 gmsh 扫掠实体；壁厚只有 t 毫米，h 过大时四面体在薄壁上会
        // 触发 PLC Error（segment-facet intersection）。自动减半重试，避免“90° 多弯头建不出来”。
        auto meshWithGmshRetry = [&](const QString &subDir) {
            PV::MeshParams attempt = mp;
            PV::BuildResult result;
            const double hFloor = 20.0;
            for (int attemptNo = 0; attemptNo < 3; ++attemptNo) {
                attempt.h = usedH;
                result = builder.meshByGmsh(attempt, mesh, subDir.toStdString(), gmshExe.toStdString());
                if (result.ok)
                    break;
                const QString msg = QString::fromStdString(result.message);
                if (!msg.contains(QStringLiteral("gmsh")))
                    break; // 几何/导出等非网格尺寸错误，不重试
                const double nextH = std::max(hFloor, attempt.h * 0.5);
                if (nextH >= attempt.h - 1e-6 || attemptNo == 2)
                    break;
                usedH = nextH;
                appendLog(QStringLiteral("gmsh 网格失败，自动将特征尺寸 h 降为 %1 mm 后重试").arg(fmt(usedH, 1)));
            }
            return result;
        };
        if (combined) {
            br = builder.buildPipeWithTee(g.D, g.t, pathLayout.items, g.branchZ,
                                          g.branchDb, g.branchTb, g.branchLb);
            if (!br.ok) {
                failMesh(QStringLiteral("3 号弯头+支管组合建模失败"), QString::fromStdString(br.message));
                return;
            }
            const QString sub = QDir(m_workDir).filePath(QStringLiteral("gmsh_combined"));
            QDir().mkpath(sub);
            br = meshWithGmshRetry(sub);
            if (!br.ok) {
                failMesh(QStringLiteral("3 号弯头+支管组合网格失败"), QString::fromStdString(br.message));
                return;
            }
        } else if (multiPath) {
            br = builder.buildPipePath(g.D, g.t, pathLayout.items);
            if (!br.ok) {
                failMesh(QStringLiteral("3 号多弯头路径建模失败"), QString::fromStdString(br.message));
                return;
            }
            const QString sub = QDir(m_workDir).filePath(QStringLiteral("gmsh_path"));
            QDir().mkpath(sub);
            br = meshWithGmshRetry(sub);
            if (!br.ok) {
                failMesh(QStringLiteral("3 号多弯头路径网格失败"), QString::fromStdString(br.message));
                return;
            }
        } else {
            br = builder.buildBentPipe(g.D, g.t, bd.L1, g.bendAngleDeg, g.bendRb, bd.L2);
            if (!br.ok) {
                failMesh(QStringLiteral("3 号建模失败"), QString::fromStdString(br.message));
                return;
            }
            // 单弯管：结构化 C3D8 六面体（壁厚径向多层，h 为轴向/环向特征尺寸），不依赖 gmsh；
            // V2.0 复核整改：原 gmsh 四面体 h=100→50 壁厚方向仅约 1 层单元，网格无关性未通过。
            br = builder.meshBentHex(mp, mesh);
            if (!br.ok) {
                failMesh(QStringLiteral("3 号弯管网格失败"), QString::fromStdString(br.message));
                return;
            }
        }
        if (std::fabs(usedH - g.bendMeshH) > 1e-9) {
            g.bendMeshH = usedH;
            if (m_bendH) {
                m_updatingUi = true;
                m_bendH->setText(fmt(usedH, 0));
                m_updatingUi = false;
            }
        }
    } else if (hasBranch) {
        teeL1 = g.branchZ;
        teeL2 = g.L - g.branchZ;
        br = builder.buildTee(g.D, g.t, teeL1, teeL2, g.branchZ, g.branchDb, g.branchTb, g.branchLb);
        if (!br.ok) {
            failMesh(QStringLiteral("3 号三通建模失败"), QString::fromStdString(br.message));
            return;
        }
        gmshExe = resolveGmshExe();
        if (gmshExe.isEmpty()) {
            failMesh(QStringLiteral("3 号三通网格失败"),
                     QStringLiteral("未找到 gmsh.exe。请确认可运行版存在 runtime/gmsh/gmsh.exe，"
                                    "或设置环境变量 PV_GMSH_EXE 指向 gmsh.exe。"));
            return;
        }
        PV::MeshParams mp;
        mp.h = g.bendMeshH;
        mp.secondOrder = false; // 三通一阶 C3D4：控制网格规模，便于界面快速求解与云图预览
        const QString sub = QDir(m_workDir).filePath(QStringLiteral("gmsh_tee"));
        QDir().mkpath(sub);
        br = builder.meshByGmsh(mp, mesh, sub.toStdString(), gmshExe.toStdString());
        if (!br.ok) {
            failMesh(QStringLiteral("3 号三通网格失败"), QString::fromStdString(br.message));
            return;
        }
    } else {
        br = builder.build(g.D, g.t, g.L, {});
        if (!br.ok) {
            failMesh(QStringLiteral("3 号建模失败"), QString::fromStdString(br.message));
            return;
        }
        const double hTarget = std::max(0.5, g.t / 2.0 / std::pow(2.0, m_meshRefineLevel)); // 默认 t/2；一键加密减半
        const PV::MeshParams mp = PV::PVModelBuilder::suggestParams(g.D, g.t, g.L, hTarget);
        if (!mp.valid) {
            failMesh(QStringLiteral("网格参数无效"),
                     QStringLiteral("suggestParams 返回无效参数（h=%1 mm）").arg(fmt(hTarget, 2)));
            return;
        }
        br = builder.mesh(mp, mesh);
        if (!br.ok) {
            failMesh(QStringLiteral("3 号网格失败"), QString::fromStdString(br.message));
            return;
        }
    }
    PV::MeshQualityReport qr;
    const PV::BuildResult qres = PV::PVModelBuilder::assessMeshQuality(mesh, qr);
    m_meshQuality = qr;
    m_meshQualityChecked = true;

    m_modelInpPath = QDir(m_workDir).filePath(QStringLiteral("pipe_ui_model.inp"));
    const QString geomLabel = combined
        ? QStringLiteral("弯头+支管组合")
        : (hasBend ? (multiPath ? QStringLiteral("多弯头路径") : QStringLiteral("弯管"))
                   : (hasBranch ? QStringLiteral("三通") : QStringLiteral("直管")));
    bool fastCaeModelWritten = false;
    if (PV::fastCaeHostActive()) {
        PV::FastCaeBuildInfo fcInfo;
        const QString stepPath = QDir(m_workDir).filePath(QStringLiteral("pipe_ui_model.step"));
        bool fcOk = false;
        if (combined) {
            fcOk = multiPath
                ? PV::fastCaeBuildPathTee(g.D, g.t, fastItems, g.branchZ, g.branchDb, g.branchTb, g.branchLb,
                                          g.bendMeshH, m_workDir, stepPath, m_modelInpPath, gmshExe, fcInfo)
                : PV::fastCaeBuildBentTee(g.D, g.t, pathLayout.endStraight, g.bendAngleDeg, g.bendRb,
                                          pathLayout.endStraight, g.branchZ, g.branchDb, g.branchTb, g.branchLb,
                                          g.bendMeshH, m_workDir, stepPath, m_modelInpPath, gmshExe, fcInfo);
        } else if (hasBend) {
            fcOk = multiPath
                ? PV::fastCaeBuildPath(g.D, g.t, fastItems, g.bendMeshH, m_workDir, stepPath,
                                       m_modelInpPath, gmshExe, fcInfo)
                : PV::fastCaeBuildBend(g.D, g.t, pathLayout.endStraight, g.bendAngleDeg, g.bendRb,
                                       pathLayout.endStraight, g.bendMeshH, m_workDir, stepPath,
                                       m_modelInpPath, gmshExe, fcInfo);
        } else if (hasBranch) {
            fcOk = PV::fastCaeBuildTee(g.D, g.t, teeL1, teeL2, g.branchZ, g.branchDb, g.branchTb, g.branchLb,
                                       g.bendMeshH, m_workDir, stepPath, m_modelInpPath, gmshExe, fcInfo);
        } else {
            fcOk = PV::fastCaeBuildStraight(g.D, g.t, g.L, mesh.hMm, m_workDir, stepPath, m_modelInpPath, fcInfo);
        }
        if (fcOk) {
            fastCaeModelWritten = true;
            appendLog(QStringLiteral("3 号 FastCAE/FITK：actionPVGeometryBuild %1建模完成（几何已写入 FITKGeoCommandList=%2，STEP=%3）")
                          .arg(geomLabel,
                               fcInfo.registered ? QStringLiteral("是") : QStringLiteral("否"), fcInfo.stepPath));
            appendLog(QStringLiteral("3 号 FastCAE/FITK 网格：FITKUnstructuredMesh 已创建=%1，已写入 PVGeometry 组件=%2（%3 %4，%5 节点 / %6 单元，对象名=%7）")
                          .arg(fcInfo.fitkMeshCreated ? QStringLiteral("是") : QStringLiteral("否"),
                               fcInfo.meshRegistered ? QStringLiteral("是") : QStringLiteral("否"),
                               fcInfo.fitkMeshElementType.isEmpty() ? QString::fromStdString(mesh.elementType) : fcInfo.fitkMeshElementType)
                          .arg(fcInfo.elementCount)
                          .arg(fcInfo.fitkMeshNodeCount)
                          .arg(fcInfo.fitkMeshElementCount)
                          .arg(fcInfo.fitkMeshName.isEmpty() ? QStringLiteral("—") : fcInfo.fitkMeshName));
            if (!fcInfo.fitkMeshMessage.isEmpty())
                appendLog(QStringLiteral("   FITK 网格信息：%1").arg(fcInfo.fitkMeshMessage));
            if (!fcInfo.modelBdfPath.isEmpty())
                appendLog(QStringLiteral("   3 号 FastCAE 视图网格（BDF）：%1").arg(fcInfo.modelBdfPath));
        } else {
            appendLog(QStringLiteral("3 号 FastCAE/FITK：actionPVGeometryBuild 未成功，回退本地%1建模：%2")
                          .arg(geomLabel, fcInfo.message));
        }
    }
    if (!fastCaeModelWritten && !builder.exportModelInp(mesh, m_modelInpPath.toStdString())) {
        failMesh(QStringLiteral("导出失败"), QStringLiteral("无法写出模型片段：%1").arg(m_modelInpPath));
        return;
    }
    m_mesh = mesh;
    m_meshReady = true;
    m_solverDone = false;
    m_solverJson = QJsonObject();
    m_resultCsvPath.clear();
    if (m_viewSubLabel) {
        const QString sub = combined ? QStringLiteral("弯头+支管组合模型 · C3D4 实体单元")
            : (multiPath ? QStringLiteral("多弯头路径模型 · C3D4 实体单元")
                         : (hasBend ? QStringLiteral("单弯管模型 · %1 实体单元").arg(QString::fromStdString(mesh.elementType))
                                    : (hasBranch ? QStringLiteral("三通支管模型 · C3D4 实体单元")
                                                 : QStringLiteral("等直管模型 · C3D8 实体单元"))));
        m_viewSubLabel->setText(sub);
    }
    if (m_modelView) {
        QString geomText;
        if (combined) {
            geomText = QStringLiteral("%1 个弯头+支管组合 · θ=%2° · Rb=%3 · 弯间=%4 mm · 支管 s=%5 mm · Db=%6 · Lb=%7")
                           .arg(g.bendCount)
                           .arg(fmt(g.bendAngleDeg, 0), fmt(g.bendRb, 1), fmt(g.bendSpacing, 1),
                                fmt(g.branchZ, 1), fmt(g.branchDb, 1), fmt(g.branchLb, 1));
        } else if (multiPath) {
            geomText = QStringLiteral("%1 个弯头路径 · θ=%2° · Rb=%3 · 弯间=%4 mm · 端直管=%5 mm")
                           .arg(g.bendCount)
                           .arg(fmt(g.bendAngleDeg, 0), fmt(g.bendRb, 1), fmt(g.bendSpacing, 1),
                                fmt(pathLayout.endStraight, 1));
        } else if (hasBend) {
            geomText = QStringLiteral("弯管 %1° · Rb=%2 · L1=L2=%3 mm")
                           .arg(fmt(g.bendAngleDeg, 0), fmt(g.bendRb, 1), fmt(bd.L1, 1));
        } else if (hasBranch) {
            geomText = QStringLiteral("三通 · Db=%1 · tb=%2 · Lb=%3 · branchZ=%4 mm")
                           .arg(fmt(g.branchDb, 1), fmt(g.branchTb, 1), fmt(g.branchLb, 1), fmt(g.branchZ, 1));
        } else {
            geomText = QStringLiteral("等直管");
        }
        m_modelView->setInfoText(QStringLiteral("%1 · D=%2 · t=%3 · L=%4 mm · %5 · %6 节点 / %7 单元 · h=%8 mm")
                                     .arg(geomText, fmt(g.D, 1), fmt(g.t, 1), fmt(g.L, 1))
                                     .arg(QString::fromStdString(mesh.elementType))
                                     .arg(mesh.nodeCount()).arg(mesh.elementCount())
                                     .arg(fmt(mesh.hMm, 3)));
        m_modelView->setMesh(mesh);
    }
    if (combined) {
        appendLog(QStringLiteral("3 号 PVGeometry：弯头+支管组合 buildPipeWithTee(D=%1,t=%2,%3 个弯头,θ=%4°,Rb=%5,弯间=%6,teeS=%7,Db=%8,tb=%9,Lb=%10) → gmsh %11 网格 %12 节点 / %13 单元，h=%14 mm")
                      .arg(fmt(g.D, 1), fmt(g.t, 1)).arg(g.bendCount)
                      .arg(fmt(g.bendAngleDeg, 0), fmt(g.bendRb, 1), fmt(g.bendSpacing, 1), fmt(g.branchZ, 1))
                      .arg(fmt(g.branchDb, 1), fmt(g.branchTb, 1), fmt(g.branchLb, 1))
                      .arg(QString::fromStdString(mesh.elementType))
                      .arg(mesh.nodeCount()).arg(mesh.elementCount())
                      .arg(fmt(mesh.hMm, 3)));
    } else if (multiPath) {
        appendLog(QStringLiteral("3 号 PVGeometry：多弯头路径 buildPipePath(D=%1,t=%2,%3 个弯头,θ=%4°,Rb=%5,弯间=%6) → gmsh %7 网格 %8 节点 / %9 单元，h=%10 mm")
                      .arg(fmt(g.D, 1), fmt(g.t, 1)).arg(g.bendCount)
                      .arg(fmt(g.bendAngleDeg, 0), fmt(g.bendRb, 1), fmt(g.bendSpacing, 1))
                      .arg(QString::fromStdString(mesh.elementType))
                      .arg(mesh.nodeCount()).arg(mesh.elementCount())
                      .arg(fmt(mesh.hMm, 3)));
    } else if (hasBend) {
        appendLog(QStringLiteral("3 号 PVGeometry：弯管 buildBentPipe(D=%1,t=%2,L1=%3,%4°,Rb=%5,L2=%6) → 结构化六面体 %7 网格 %8 节点 / %9 单元，h=%10 mm（轴向/环向特征尺寸，壁厚径向多层）")
                      .arg(fmt(g.D, 1), fmt(g.t, 1), fmt(bd.L1, 1), fmt(g.bendAngleDeg, 0), fmt(g.bendRb, 1), fmt(bd.L2, 1))
                      .arg(QString::fromStdString(mesh.elementType))
                      .arg(mesh.nodeCount()).arg(mesh.elementCount())
                      .arg(fmt(mesh.hMm, 3)));
    } else if (hasBranch) {
        appendLog(QStringLiteral("3 号 PVGeometry：三通 buildTee(D=%1,t=%2,L1=%3,L2=%4,branchZ=%5,Db=%6,tb=%7,Lb=%8) → gmsh %9 网格 %10 节点 / %11 单元，h=%12 mm（特征尺寸）")
                      .arg(fmt(g.D, 1), fmt(g.t, 1), fmt(teeL1, 1), fmt(teeL2, 1), fmt(g.branchZ, 1))
                      .arg(fmt(g.branchDb, 1), fmt(g.branchTb, 1), fmt(g.branchLb, 1))
                      .arg(QString::fromStdString(mesh.elementType))
                      .arg(mesh.nodeCount()).arg(mesh.elementCount())
                      .arg(fmt(mesh.hMm, 3)));
    } else {
        appendLog(QStringLiteral("3 号 PVGeometry：直管 build(%1,%2,%3) → C3D8 网格 %4 节点 / %5 单元，h=%6 mm（径向层数 %7）")
                      .arg(fmt(g.D, 1), fmt(g.t, 1), fmt(g.L, 1))
                      .arg(mesh.nodeCount()).arg(mesh.elementCount())
                      .arg(fmt(mesh.hMm, 3)).arg(mesh.radialLayers));
    }
    appendLog(QStringLiteral("   网格质量：%1（degenerate=%2，maxVolume=%3 mm³，maxAspectRatio=%4，maxJacobian=%5）")
                  .arg(qres.ok ? QStringLiteral("通过") : QStringLiteral("不合格·已硬门槛阻断求解"))
                  .arg(qr.degenerate).arg(fmt(qr.maxVolume, 1))
                  .arg(fmt(qr.maxAspectRatio, 2)).arg(fmt(qr.minJacobian, 2)));
    if (!qres.ok) {
        appendLog(QStringLiteral("   网格质量不合格明细：%1；请点击顶部“加密重划”或减小网格特征尺寸 h")
                      .arg(QString::fromStdString(qres.message)));
        if (m_banner)
            m_banner->setText(QStringLiteral("<b>网格质量不合格</b>　<span style='color:#c0392b;'>%1。已阻断“运行求解”，请点击“加密重划”。</span>")
                                  .arg(QString::fromStdString(qres.message).toHtmlEscaped()));
        if (m_selfTest) {
            m_selfTestFailed = true;
            m_selfTestDone = true;
            m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n"));
        }
    } else if (m_banner && !m_solverDone) {
        m_banner->setText(QStringLiteral("<b>网格就绪</b>　质量检查通过（%1 节点 / %2 单元，h=%3 mm）")
                              .arg(mesh.nodeCount()).arg(mesh.elementCount()).arg(fmt(mesh.hMm, 3)));
    }
    appendLog(QStringLiteral("   模型片段：%1（*SURFACE inner_wall/left_end/right_end%2 / *NSET left_end,right_end%3）")
                  .arg(m_modelInpPath,
                       hasBranch ? QStringLiteral("/branch_end") : QString(),
                       hasBranch ? QStringLiteral(",branch_end") : QString()));
    updateFlowButtons();
}

void PipeWizardDialog::onRefineMesh()
{
    if (m_solverBusy)
        return;
    if (!validateStep(0, true))
        return;
    const PipeGeometry g = geometryInput();
    m_indepPending = false;
    if (g.hasBend || g.hasBranch) {
        bool ok = false;
        double h = normalizeNumberText(m_bendH->text()).toDouble(&ok);
        if (!ok || h <= 0.0) {
            QMessageBox::warning(this, QStringLiteral("网格尺寸无效"), QStringLiteral("请先填写有效的网格特征尺寸 h。"));
            return;
        }
        const double hMin = g.hasBranch ? 8.0 : 12.0;
        const double nh = std::max(hMin, h * 0.7);
        if (nh >= h - 0.05) {
            QMessageBox::information(this, QStringLiteral("已达到最小网格尺寸"),
                                     QStringLiteral("当前 h=%1 mm 已接近建议下限 %2 mm；继续加密会显著增加单元与求解时间。")
                                         .arg(fmt(h, 1), fmt(hMin, 1)));
            return;
        }
        m_bendH->setText(fmt(nh, 1));
        appendLog(QStringLiteral("网格质量闭环：一键加密重划 h %1 → %2 mm").arg(fmt(h, 1), fmt(nh, 1)));
    } else {
        if (m_meshRefineLevel >= 3) {
            QMessageBox::information(this, QStringLiteral("已达到加密上限"),
                                     QStringLiteral("直管径向网格已加密 3 次（当前 h=%1 mm）。")
                                         .arg(m_meshReady ? fmt(m_mesh.hMm, 3) : QStringLiteral("—")));
            return;
        }
        ++m_meshRefineLevel;
        appendLog(QStringLiteral("网格质量闭环：直管一键加密重划（径向层数 h→h/2，第 %1 级）").arg(m_meshRefineLevel));
    }
    onBuildMesh();
}

void PipeWizardDialog::onMeshIndependence()
{
    if (m_solverBusy)
        return;
    if (!m_solverDone || m_resultCsvPath.isEmpty() || m_paramsDirty) {
        QMessageBox::information(this, QStringLiteral("需基准结果"),
                                 QStringLiteral("请先用当前网格完成一次“运行求解”，再做 h 与 h/2 网格无关性对照。"));
        return;
    }
    if (!m_meshReady || !m_meshQualityChecked || !m_meshQuality.passed) {
        QMessageBox::information(this, QStringLiteral("网格未就绪"),
                                 QStringLiteral("当前网格未通过质量门槛，请先“加密重划”到质量合格。"));
        return;
    }
    if (m_mesh.elementCount() > 120000) {
        QMessageBox::information(this, QStringLiteral("h/2 规模过大"),
                                 QStringLiteral("当前网格已有 %1 个单元，按 h/2 加密预计超过 60 万单元，单次求解时间过长；"
                                                "建议先增大 h 再建立基准结果。").arg(m_mesh.elementCount()));
        return;
    }
    const PipeGeometry g = geometryInput();
    m_indepBaseSigma = m_solverJson.value(QStringLiteral("max_von_mises_stress_MPa")).toDouble();
    m_indepBaseH = m_mesh.hMm;
    m_indepBaseNodes = m_mesh.nodeCount();
    m_indepBaseElems = m_mesh.elementCount();
    m_indepBaseCsvPath = m_resultCsvPath;
    m_indepBaseValidSigma = maxSigmaEffective(m_indepBaseCsvPath, g.L);
    appendLog(QStringLiteral("网格无关性对照：基准 h=%1 mm，%2 节点 / %3 单元，max σ_vm=%4 MPa；开始按 h/2 重划并求解…")
                  .arg(fmt(m_indepBaseH, 3)).arg(m_indepBaseNodes).arg(m_indepBaseElems)
                  .arg(fmt(m_indepBaseSigma, 2)));
    m_indepPending = true;
    if (g.hasBend || g.hasBranch) {
        bool ok = false;
        const double h = normalizeNumberText(m_bendH->text()).toDouble(&ok);
        if (!ok || h <= 0.0) {
            m_indepPending = false;
            QMessageBox::warning(this, QStringLiteral("网格尺寸无效"), QStringLiteral("请先填写有效的网格特征尺寸 h。"));
            return;
        }
        const double hMin = g.hasBranch ? 8.0 : 12.0;
        const double nh = std::max(hMin, h * 0.5);
        if (nh >= h - 0.05) {
            m_indepPending = false;
            QMessageBox::information(this, QStringLiteral("已到网格下限"),
                                     QStringLiteral("当前 h=%1 mm 已到达建议下限，无法继续按 h/2 加密。").arg(fmt(h, 1)));
            return;
        }
        m_bendH->setText(fmt(nh, 1));
    } else {
        if (m_meshRefineLevel >= 3) {
            m_indepPending = false;
            QMessageBox::information(this, QStringLiteral("已到加密上限"), QStringLiteral("直管径向网格已加密 3 次，无法再按 h/2 加密。"));
            return;
        }
        ++m_meshRefineLevel;
    }
    onBuildMesh();
    if (!m_meshReady || !m_meshQuality.passed) {
        m_indepPending = false;
        return;
    }
    onRunSolver();
}

void PipeWizardDialog::onRunSolver()
{
    if (m_solverBusy)
        return;
    if (!m_meshReady) {
        QMessageBox::information(this, QStringLiteral("尚未网格"), QStringLiteral("请先点击工具栏“生成网格”。"));
        return;
    }
    if (!m_hasPreview) {
        if (!validateStep(2, true)) {
            QMessageBox::information(this, QStringLiteral("流体工况未就绪"), QStringLiteral("请先完成左侧参数并计算压力。"));
            return;
        }
    }
    const MaterialInput mat = materialInput();
    const FluidCaseInput fc = fluidInput();
    const PipeGeometry g = geometryInput();
    const bool hasBranch = g.hasBranch;
    ensureWorkDir();

    const double netPressure = std::max(0.0, m_lastFluid.pGaugeIn); // 结构侧净压 Δp（= p_abs − p_ext）
    const double yieldEstimate = mat.yieldStrength > 0.0
        ? mat.yieldStrength
        : std::max(mat.allowable * 1.5, 1.0); // 自定义未填屈服强度时保留 1.5×[σ] 回退
    QJsonObject project;
    project.insert(QStringLiteral("project_id"), QStringLiteral("PIPE-UI-001"));
    project.insert(QStringLiteral("project_name"), QStringLiteral("压力管道应力分析（PVUI 联调）"));
    project.insert(QStringLiteral("created_by"), QStringLiteral("PVUI"));
    project.insert(QStringLiteral("unit_system"), QStringLiteral("N-mm-MPa"));

    QJsonObject model;
    model.insert(QStringLiteral("model_file"), QDir::fromNativeSeparators(m_modelInpPath));
    const QString modelType = hasBranch ? QStringLiteral("tee")
                                        : (g.hasBend ? QStringLiteral("elbow") : QStringLiteral("solid_pipe"));
    model.insert(QStringLiteral("model_type"), modelType);
    model.insert(QStringLiteral("outer_diameter_mm"), g.D);
    model.insert(QStringLiteral("wall_thickness_mm"), g.t);
    model.insert(QStringLiteral("length_mm"), g.L);
    model.insert(QStringLiteral("pressure_face_set"), QStringLiteral("inner_wall"));
    model.insert(QStringLiteral("left_end_set"), QStringLiteral("left_end"));
    model.insert(QStringLiteral("right_end_set"), QStringLiteral("right_end"));
    if (g.hasBend) {
        const PathLayout lay = buildPathLayout(g.L, g.bendCount, g.bendAngleDeg, g.bendRb,
                                               g.bendCount > 1 ? g.bendSpacing : 0.0);
        model.insert(QStringLiteral("bend_angle_deg"), g.bendAngleDeg);
        model.insert(QStringLiteral("bend_radius_mm"), g.bendRb);
        model.insert(QStringLiteral("straight_length_mm"), lay.valid ? lay.endStraight : 0.0);
        model.insert(QStringLiteral("bend_count"), g.bendCount);
        model.insert(QStringLiteral("bend_spacing_mm"), g.bendCount > 1 ? g.bendSpacing : 0.0);
    }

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
    {
        // V2-P0-01：把 5 号 PVFluid 的逐段压力分布传给 4 号，按面心里程插值施加；无 rows 时回退单一净压。
        const QJsonArray rows = m_fluidResult.raw.value(QStringLiteral("rows")).toArray();
        QJsonArray profPts;
        for (const QJsonValue &v : rows) {
            const QJsonObject r = v.toObject();
            QJsonObject pt;
            pt.insert(QStringLiteral("s_m"), r.value(QStringLiteral("x_m")).toDouble());
            pt.insert(QStringLiteral("p_g_MPa"), r.value(QStringLiteral("p_g_mpa")).toDouble());
            profPts.append(pt);
        }
        if (profPts.size() >= 2) {
            QJsonObject profile;
            profile.insert(QStringLiteral("source"), QStringLiteral("PVFluid"));
            profile.insert(QStringLiteral("points"), profPts);
            lc.insert(QStringLiteral("pressure_profile"), profile);
        }
    }
    if (g.hasBend || hasBranch) {
        // 弯管/三通采用 configured 模式：内壁 + 端面环形端面施加压力，管端按封闭端盖等效推力处理，左端面全固定。
        const double innerD = std::max(1.0, g.D - 2.0 * g.t);
        QJsonObject section;
        section.insert(QStringLiteral("condition"), QStringLiteral("closed"));
        section.insert(QStringLiteral("inner_diameter_mm"), innerD);
        section.insert(QStringLiteral("outer_diameter_mm"), g.D);
        QJsonObject endSections;
        endSections.insert(QStringLiteral("left_end"), section);
        endSections.insert(QStringLiteral("right_end"), section);
        QJsonArray pressureFaces{QStringLiteral("inner_wall"), QStringLiteral("left_end"),
                                 QStringLiteral("right_end")};
        QJsonArray endFaces{QStringLiteral("left_end"), QStringLiteral("right_end")};
        if (hasBranch) {
            const double innerDb = std::max(1.0, g.branchDb - 2.0 * g.branchTb);
            QJsonObject branchSection;
            branchSection.insert(QStringLiteral("condition"), QStringLiteral("closed"));
            branchSection.insert(QStringLiteral("inner_diameter_mm"), innerDb);
            branchSection.insert(QStringLiteral("outer_diameter_mm"), g.branchDb);
            endSections.insert(QStringLiteral("branch_end"), branchSection);
            pressureFaces.append(QStringLiteral("branch_end"));
            endFaces.append(QStringLiteral("branch_end"));
        }

        QJsonObject bc;
        bc.insert(QStringLiteral("bc_id"), QStringLiteral("BC-001"));
        bc.insert(QStringLiteral("target_set"), QStringLiteral("left_end"));
        bc.insert(QStringLiteral("type"), QStringLiteral("displacement"));
        bc.insert(QStringLiteral("ux_mm"), 0.0);
        bc.insert(QStringLiteral("uy_mm"), 0.0);
        bc.insert(QStringLiteral("uz_mm"), 0.0);

        lc.insert(QStringLiteral("pressure_faces"), pressureFaces);
        lc.insert(QStringLiteral("pressure_end_faces"), endFaces);
        lc.insert(QStringLiteral("pressure_end_sections"), endSections);
        lc.insert(QStringLiteral("boundary_conditions"), QJsonArray{bc});
        lc.insert(QStringLiteral("boundary_mode"), QStringLiteral("configured"));
    } else {
        lc.insert(QStringLiteral("pressure_faces"), QJsonArray{QStringLiteral("inner_wall")});
        lc.insert(QStringLiteral("boundary_conditions"), QJsonArray());
        lc.insert(QStringLiteral("boundary_mode"), QStringLiteral("closed_end_reference"));
    }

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

    const QString appDir = QCoreApplication::applicationDirPath();
    QString py = qEnvironmentVariable("PV_PYTHON_EXECUTABLE");
    if (py.isEmpty()) {
        const QString bundledPy = QDir(appDir).filePath(QStringLiteral("runtime/Python/python.exe"));
        py = QFileInfo::exists(bundledPy) ? QDir::cleanPath(bundledPy) : QStringLiteral("python");
    }
    QString adapter = qEnvironmentVariable("PV_ADAPTER_SCRIPT");
    if (adapter.isEmpty()) {
        const QString appAdapter = QDir(appDir).filePath(QStringLiteral("runtime/OperatorsModel/calculix_solver.py"));
        adapter = QFileInfo::exists(appAdapter)
            ? QDir::cleanPath(appAdapter)
            : QDir::cleanPath(QStringLiteral(PV_SUITE_SOURCE_DIR "/OperatorsModel/calculix_solver.py"));
    }
    QString ccx = qEnvironmentVariable("CCX_EXECUTABLE");
    if (ccx.isEmpty()) {
        const QString appCcx = QDir(appDir).filePath(QStringLiteral("runtime/CalculiX/ccx.exe"));
        const QString guess = QStringLiteral("D:/FastCAETools/CalculiX/ccx.exe");
        if (QFileInfo::exists(appCcx))
            ccx = QDir::cleanPath(appCcx);
        else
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
    opts.timeoutSeconds = (g.hasBend || hasBranch) ? 900 : 300;

    m_solverBusy = true;
    m_solverDone = false;
    updateFlowButtons();
    appendLog(QStringLiteral("4 号 PVSolver：netPressure Δp=%1 MPa（入口净压），模型类型=%2，配置 %3")
                  .arg(fmt(netPressure, 6), modelType, cfgPath));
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
    const QJsonValue hoopVal = result.value(QStringLiteral("hoop_stress_MPa"));
    const QString hoopText = hoopVal.isDouble() ? fmt(hoopVal.toDouble(), 2) + QStringLiteral(" MPa")
                                                 : QStringLiteral("—（弯管不定义直管 σ_θ）");
    const QString refText = !ref.value(QStringLiteral("applicable")).toBool()
        ? [&ref]() {
              const QString note = ref.value(QStringLiteral("note")).toString();
              if (note.contains(QStringLiteral("Nonuniform pressure"), Qt::CaseInsensitive))
                  return QStringLiteral("不适用（非均匀压力分布，不适用均压圆筒理论解）");
              if (note.contains(QStringLiteral("Applied pressure unknown"), Qt::CaseInsensitive))
                  return QStringLiteral("不适用（缺少当前作业的压力记录）");
              if (note.contains(QStringLiteral("Not applicable to this boundary mode"), Qt::CaseInsensitive))
                  return QStringLiteral("不适用（当前边界或模型不满足 Lamé 闭口直管条件）");
              if (!note.isEmpty())
                  return QStringLiteral("不适用（%1）").arg(note);
              return QStringLiteral("不适用（当前边界或模型不满足 Lamé 闭口直管条件）");
          }()
        : (ref.value(QStringLiteral("passed")).toBool() ? QStringLiteral("通过") : QStringLiteral("未通过"));
    appendLog(QStringLiteral("4 号求解完成：max|u|=%1 mm，max σ_vm=%2 MPa，σ_θ=%3，参考校核=%4")
                  .arg(fmt(result.value(QStringLiteral("max_displacement_mm")).toDouble(), 4),
                       fmt(result.value(QStringLiteral("max_von_mises_stress_MPa")).toDouble(), 2),
                       hoopText, refText));
    appendLog(QStringLiteral("   结果文件：%1（frd: %2）")
                  .arg(m_resultCsvPath, result.value(QStringLiteral("frd_file")).toString()));
    if (!m_selfTest)
        m_banner->setText(QStringLiteral("<b>求解完成</b>　<span style='color:#1c7a3a;'>max σ_vm = %1 MPa，max |u| = %2 mm；可点击“应力云图”或“导出报告”。</span>")
                              .arg(fmt(result.value(QStringLiteral("max_von_mises_stress_MPa")).toDouble(), 2),
                                   fmt(result.value(QStringLiteral("max_displacement_mm")).toDouble(), 4)));
    updateFlowButtons();
    if (m_batchMode) {
        finishBatchCase(true, QString());
        return;
    }
    if (m_sweepActive) {
        const double paramVal = m_sweepIndex < m_sweepValues.size() ? m_sweepValues.at(m_sweepIndex) : 0.0;
        const double maxSigma = result.value(QStringLiteral("max_von_mises_stress_MPa")).toDouble();
        const double maxDisp = result.value(QStringLiteral("max_displacement_mm")).toDouble();
        const QString caseDir = m_nextExportDir;
        m_sweepCaseFailed = false;
        onExport();
        const bool exported = !m_sweepCaseFailed && !caseDir.isEmpty()
                              && QFileInfo::exists(QDir(caseDir).filePath(QStringLiteral("pipe_ui_report.md")));
        m_sweepRows << QStringLiteral("%1,%2,%3,%4,%5,%6")
                           .arg(m_sweepParam)
                           .arg(paramVal, 0, 'g', 8)
                           .arg(maxSigma, 0, 'g', 8)
                           .arg(maxDisp, 0, 'g', 8)
                           .arg(exported ? QStringLiteral("OK") : QStringLiteral("FAILED"))
                           .arg(QDir::toNativeSeparators(caseDir));
        appendLog(QStringLiteral("参数扫描 %1/%2：%3 = %4 → max σ_vm=%5 MPa，max|u|=%6 mm，报告=%7")
                      .arg(m_sweepIndex + 1).arg(m_sweepValues.size())
                      .arg(m_sweepParam).arg(paramVal, 0, 'g', 8)
                      .arg(fmt(maxSigma, 3), fmt(maxDisp, 4))
                      .arg(exported ? QStringLiteral("已导出") : QStringLiteral("导出失败")));
        m_nextExportDir.clear();
        ++m_sweepIndex;
        QTimer::singleShot(0, this, [this]() { startNextSweepCase(); });
        return;
    }
    if (m_selfTest && qEnvironmentVariableIntValue("PV_SELFTEST_INDEP") == 1
        && !m_selfTestIndepStarted && !m_indepPending) {
        m_selfTestIndepStarted = true;
        appendLog(QStringLiteral("自测：触发网格无关性对照（h → h/2）"));
        onMeshIndependence();
        return;
    }
    if (m_indepPending) {
        m_indepPending = false;
        const double newSigma = result.value(QStringLiteral("max_von_mises_stress_MPa")).toDouble();
        const double relPct = std::fabs(newSigma - m_indepBaseSigma) / std::max(std::fabs(newSigma), 1e-9) * 100.0;
        const double newValidSigma = maxSigmaEffective(m_resultCsvPath, geometryInput().L);
        const double validRelPct = (m_indepBaseValidSigma > 0.0 && newValidSigma > 0.0)
            ? std::fabs(newValidSigma - m_indepBaseValidSigma) / std::max(std::fabs(newValidSigma), 1e-9) * 100.0
            : 100.0;
        const bool globalPass = relPct <= 5.0;
        const bool validPass = m_indepBaseValidSigma > 0.0 && newValidSigma > 0.0 && validRelPct <= 5.0;
        const bool pass = globalPass || validPass;
        const QString modeNote = globalPass
            ? QStringLiteral("按全局 max σ_vm 判定通过")
            : (validPass ? QStringLiteral("全局最大值位于左端固定约束边界层（网格敏感），按有效区（剔除 z<5%L）max σ_vm 判定通过")
                         : QStringLiteral("全局与有效区相对差均超过 5%"));
        QString summary = QStringLiteral(
            "网格无关性对照结果\n\n"
            "基准网格：h=%1 mm，%2 节点 / %3 单元，全局 max σ_vm=%4 MPa（有效区 %5 MPa）\n"
            "加密网格：h=%6 mm，%7 节点 / %8 单元，全局 max σ_vm=%9 MPa（有效区 %10 MPa）\n"
            "相对差：全局 %11 %，有效区 %12 %（判据 ≤ 5%）\n"
            "判定：%13\n%14")
            .arg(fmt(m_indepBaseH, 3)).arg(m_indepBaseNodes).arg(m_indepBaseElems)
            .arg(fmt(m_indepBaseSigma, 2), fmt(m_indepBaseValidSigma, 2))
            .arg(fmt(m_mesh.hMm, 3)).arg(m_mesh.nodeCount()).arg(m_mesh.elementCount())
            .arg(fmt(newSigma, 2), fmt(newValidSigma, 2))
            .arg(fmt(relPct, 2), fmt(validRelPct, 2),
                 pass ? QStringLiteral("网格无关性通过") : QStringLiteral("网格无关性未通过"), modeNote);
        QString flat = summary;
        flat.replace(QStringLiteral("\n\n"), QStringLiteral("；")).replace(QStringLiteral("\n"), QStringLiteral("；"));
        appendLog(QStringLiteral("网格无关性对照：%1").arg(flat));
        if (m_banner)
            m_banner->setText(QStringLiteral("<b>网格无关性%1</b>　<span style='color:%2;'>h=%3→%4 mm，有效区 max σ_vm %5→%6 MPa，相对差 %7%</span>")
                                  .arg(pass ? QStringLiteral("通过") : QStringLiteral("未通过"),
                                       pass ? QStringLiteral("#1c7a3a") : QStringLiteral("#c0392b"),
                                       fmt(m_indepBaseH, 2), fmt(m_mesh.hMm, 2),
                                       fmt(m_indepBaseValidSigma, 2), fmt(newValidSigma, 2), fmt(validRelPct, 2)));
        if (!m_selfTest)
            QMessageBox::information(this, QStringLiteral("网格无关性对照"), summary);
    }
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
            if (qEnvironmentVariableIntValue("PV_SELFTEST_SWEEP") == 1 && m_sweepRows.isEmpty() && !m_sweepActive) {
                startSelfTestSweep();
                return;
            }
            if (qEnvironmentVariableIntValue("PV_SELFTEST_OPEN") == 1) {
                const double beforeSigma = ps.maxSigmaEq;
                const QString h5 = QDir(m_workDir).filePath(QStringLiteral("export/pipe_ui_project.h5"));
                const bool opened = loadProjectFile(h5);
                PostResultSet ps2;
                const PostStatus pst2 = opened ? readResultFile(m_resultCsvPath, ps2) : PostStatus{};
                if (opened && pst2.ok() && std::fabs(ps2.maxSigmaEq - beforeSigma) <= 0.01) {
                    onOpenPost();
                    if (m_postWindow && !m_postWindow->resultSet().nodes.isEmpty()) {
                        appendLog(QStringLiteral("自测：打开工程往返校验通过（max σ_vm %1 → %2 MPa，网格 %3 单元，云图 %4 节点）")
                                      .arg(fmt(beforeSigma, 2), fmt(ps2.maxSigmaEq, 2)).arg(m_mesh.elementCount())
                                      .arg(m_postWindow->resultSet().nodes.size()));
                    } else {
                        appendLog(QStringLiteral("自测：打开工程后云图加载失败"));
                        m_selfTestFailed = true;
                    }
                } else {
                    appendLog(QStringLiteral("自测：打开工程往返校验失败（导出 %1 MPa，读回 %2 MPa）")
                                  .arg(fmt(beforeSigma, 2)).arg(fmt(ps2.maxSigmaEq, 2)));
                    m_selfTestFailed = true;
                }
            }
        }
        m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n"));
        m_selfTestDone = true;
    }
}

void PipeWizardDialog::onSolverFailed(const QString &code, const QString &message)
{
    m_solverBusy = false;
    m_solverDone = false;
    updateFlowButtons();
    appendLog(QStringLiteral("4 号求解失败 [%1]：%2").arg(code, message));
    if (m_batchMode) {
        finishBatchCase(false, QStringLiteral("[%1] %2").arg(code, message));
        return;
    }
    if (m_sweepActive) {
        m_sweepRows << QStringLiteral("%1,%2,,,FAILED,%3")
                           .arg(m_sweepParam)
                           .arg(m_sweepIndex < m_sweepValues.size() ? m_sweepValues.at(m_sweepIndex) : 0.0, 0, 'g', 8)
                           .arg(QStringLiteral("%1: %2").arg(code, message).replace(QLatin1Char(','), QLatin1Char(';')));
        m_nextExportDir.clear();
        ++m_sweepIndex;
        QTimer::singleShot(0, this, [this]() { startNextSweepCase(); });
        return;
    }
    if (m_selfTest) {
        m_selfTestFailed = true;
        m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n"));
        m_selfTestDone = true;
        return;
    }
    QString hint;
    if (code == QLatin1String("PV-E004"))
        hint = QStringLiteral("\n\n原因：未找到 Python 或 CalculiX 求解器（ccx.exe）。\n"
                              "处理：确认可运行版目录下 runtime/Python/python.exe 与 runtime/CalculiX/ccx.exe 存在；"
                              "也可用环境变量 CCX_EXECUTABLE 指向 ccx.exe。");
    else if (code == QLatin1String("PV-E006"))
        hint = QStringLiteral("\n\n原因：求解进程启动后异常退出、被取消或超时（看门狗触发）。\n"
                              "处理：查看“计算日志”与求解工作目录下的 bridge_*.log，确认网格与边界条件后重新点击“运行求解”。");
    else if (code == QLatin1String("PV-E007"))
        hint = QStringLiteral("\n\n原因：求解进程已结束，但结果 JSON 缺失、格式损坏，或引用到的结果文件（.frd / .csv）不存在。\n"
                              "处理：查看“计算日志”与求解工作目录，排除磁盘空间或路径占用问题后重新求解；若反复出现请检查求解适配器脚本。");
    m_banner->setText(QStringLiteral("<b>求解失败</b>　<span style='color:#c0392b;'>[%1] %2</span>")
                          .arg(code, message.toHtmlEscaped()));
    QMessageBox::warning(this, QStringLiteral("CalculiX 求解失败"),
                         QStringLiteral("[%1] %2%3").arg(code, message, hint));
}

void PipeWizardDialog::closePostView()
{
    if (m_workspaceTabs) {
        const int idx = m_postTab ? m_workspaceTabs->indexOf(m_postTab) : -1;
        m_workspaceTabs->setCurrentIndex(0);
        if (idx >= 0)
            m_workspaceTabs->removeTab(idx);
    }
    if (m_leftPane)
        m_leftPane->setVisible(true);
    if (m_viewportCard)
        m_viewportCard->setVisible(true);
    if (m_rightSplit)
        m_rightSplit->setSizes(QList<int>{410, 330});
    if (m_postBtn) {
        m_postBtn->setText(QStringLiteral("应力云图"));
        m_postBtn->setToolTip(QStringLiteral("查看三维应力云图、挠度/压降曲线与应力线性化结果"));
    }
    if (m_statusLabel)
        m_statusLabel->setText(QStringLiteral("已返回建模工作台 · 可继续修改参数、查看三维模型或重新求解"));
}

void PipeWizardDialog::onOpenPost()
{
    if (m_postTab && m_workspaceTabs && m_workspaceTabs->currentWidget() == m_postTab) {
        closePostView();
        return;
    }
    if (m_resultCsvPath.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("尚无结果"), QStringLiteral("请先点击“运行求解”完成应力计算。"));
        return;
    }
    if (!m_postTab) {
        m_postTab = new QWidget(m_workspaceTabs);
        auto *lay = new QVBoxLayout(m_postTab);
        lay->setContentsMargins(4, 4, 4, 4);
        lay->setSpacing(4);
        auto *head = new QWidget(m_postTab);
        auto *hl = new QHBoxLayout(head);
        hl->setContentsMargins(4, 2, 4, 2);
        hl->setSpacing(8);
        auto *backBtn = new QPushButton(QStringLiteral("← 返回建模工作台"), head);
        backBtn->setObjectName(QStringLiteral("primaryBtn"));
        backBtn->setToolTip(QStringLiteral("关闭云图页签，回到左侧参数、三维模型与压力结果"));
        auto *title = new QLabel(QStringLiteral("应力云图与结果分析"), head);
        title->setObjectName(QStringLiteral("panelTitle"));
        auto *subTitle = new QLabel(QStringLiteral("三维云图 · 挠度/压降曲线 · 应力线性化"), head);
        subTitle->setObjectName(QStringLiteral("statusText"));
        hl->addWidget(backBtn);
        hl->addWidget(title);
        hl->addWidget(subTitle);
        hl->addStretch(1);
        lay->addWidget(head);
        // 直接铺满整个云图页签：不再放进 QScrollArea，避免最大化后下方留下大片空白或控件被压缩。
        m_postWindow = new PVPostWindow(m_postTab);
        m_postWindow->setEmbeddedMode(true);
        m_postWindow->setMinimumSize(860, 560);
        m_postWindow->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        lay->addWidget(m_postWindow, 1);
        connect(backBtn, &QPushButton::clicked, this, [this]() { closePostView(); });
    }
    // 弯管/三通尚无局部环向应力（CSV 用 0 占位），界面直接隐藏该分量与汇总，避免误读为 0 MPa。
    const bool showHoopStress = !(m_bendEnabled->isChecked() || m_hasBranch->isChecked());
    m_postWindow->setHoopStressVisible(showHoopStress);
    if (!m_postWindow->loadResultFile(m_resultCsvPath)) {
        appendLog(QStringLiteral("6 号后处理：加载结果文件失败 %1").arg(m_resultCsvPath));
        QMessageBox::warning(this, QStringLiteral("后处理加载失败"), m_resultCsvPath);
        return;
    }
    // 让 6 号 VTK 三维表面云图使用 3 号实际生成的直管 C3D8 网格，而不是无网格回退的显示网格。
    if (!m_modelInpPath.isEmpty() && QFileInfo::exists(m_modelInpPath)) {
        if (m_postWindow->loadMeshFile(m_modelInpPath)) {
            appendLog(QStringLiteral("6 号 PVPostView(VTK)：已加载 3 号网格 %1（%2 单元）")
                          .arg(m_modelInpPath).arg(m_postWindow->meshData().cells.size()));
        } else {
            appendLog(QStringLiteral("6 号 PVPostView(VTK)：加载 3 号网格失败 %1，使用内置回退显示网格").arg(m_modelInpPath));
        }
    }
    appendLog(QStringLiteral("6 号 PVPostView：已加载 %1（%2 个节点）")
                  .arg(m_resultCsvPath).arg(m_postWindow->resultSet().nodes.size()));
    if (m_workspaceTabs->indexOf(m_postTab) < 0)
        m_workspaceTabs->addTab(m_postTab, QStringLiteral("应力云图"));
    m_workspaceTabs->setCurrentWidget(m_postTab);
    if (m_leftPane)
        m_leftPane->setVisible(false);
    if (m_viewportCard)
        m_viewportCard->setVisible(false);
    if (m_rightSplit)
        m_rightSplit->setSizes(QList<int>{0, 700});
    if (m_postBtn) {
        m_postBtn->setText(QStringLiteral("← 返回建模"));
        m_postBtn->setToolTip(QStringLiteral("再次点击返回建模工作台（也可点击云图页签左上角的返回按钮）"));
    }
    if (m_statusLabel)
        m_statusLabel->setText(QStringLiteral("三维应力云图 · 可旋转/缩放模型，切换分量或色带；点击“← 返回建模工作台”回到主界面"));
}

void PipeWizardDialog::onOpenProject()
{
    if (m_solverBusy)
        return;
    const QString initialDir = m_lastExportDir.isEmpty()
        ? QDir(m_workDir.isEmpty() ? QDir::tempPath() : m_workDir).filePath(QStringLiteral("export"))
        : m_lastExportDir;
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开工程文件"), initialDir,
        QStringLiteral("压力管道工程 (*_project.h5 *.h5 *.hdf5);;所有文件 (*.*)"));
    if (path.isEmpty())
        return;
    loadProjectFile(path);
}

bool PipeWizardDialog::loadProjectFile(const QString &h5Path)
{
    PVProj::ProjectData d;
    const PVProj::ProjectIoResult lr = PVProj::PVProjectIO::load(h5Path, &d);
    if (!lr.ok()) {
        const QString msg = QStringLiteral("读取工程失败 [%1]：%2").arg(lr.codeString(), lr.message);
        appendLog(msg);
        if (!m_selfTest)
            QMessageBox::warning(this, QStringLiteral("打开工程失败"), msg);
        return false;
    }
    QString base = h5Path;
    if (base.endsWith(QStringLiteral("_project.h5")))
        base.chop(QStringLiteral("_project.h5").size());
    else if (base.contains(QLatin1Char('.')))
        base = base.left(base.lastIndexOf(QLatin1Char('.')));
    const QString statePath = base + QStringLiteral("_ui_state.json");
    QJsonObject st;
    if (QFileInfo::exists(statePath)) {
        QFile f(statePath);
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (doc.isObject())
                st = doc.object();
        }
    }
    auto stDouble = [&st](const QString &key, double fallback) {
        const QJsonValue v = st.value(key);
        return v.isDouble() ? v.toDouble() : fallback;
    };
    auto stInt = [&st](const QString &key, int fallback) {
        const QJsonValue v = st.value(key);
        return v.isDouble() ? int(std::llround(v.toDouble())) : fallback;
    };
    auto stBool = [&st](const QString &key, bool fallback) {
        const QJsonValue v = st.value(key);
        return v.isBool() ? v.toBool() : fallback;
    };

    ensureWorkDir();
    m_updatingUi = true;

    // ---- 恢复几何参数（HDF5 六组为底，_ui_state.json 补 V2 扩展字段）----
    int elbowCount = 0, teeCount = 0;
    double firstAngle = 90.0, firstRb = 0.0;
    for (const PVProj::FittingRow &fit : d.geometry.fittings) {
        if (fit.type.compare(QStringLiteral("elbow"), Qt::CaseInsensitive) == 0) {
            if (elbowCount == 0) {
                firstAngle = fit.angleDeg;
                firstRb = fit.Rb_mm;
            }
            ++elbowCount;
        } else if (fit.type.compare(QStringLiteral("tee"), Qt::CaseInsensitive) == 0) {
            ++teeCount;
        }
    }
    const double D = stDouble(QStringLiteral("D"), d.geometry.D_mm > 0.0 ? d.geometry.D_mm : 508.0);
    const double t = stDouble(QStringLiteral("t"), d.geometry.t_mm > 0.0 ? d.geometry.t_mm : 10.0);
    const double L = stDouble(QStringLiteral("L"), d.geometry.L_mm > 0.0 ? d.geometry.L_mm : 5000.0);
    const bool bendOn = stBool(QStringLiteral("bendEnabled"), elbowCount > 0);
    const bool branchOn = stBool(QStringLiteral("branchEnabled"), teeCount > 0);
    m_D->setText(fmt(D, 2));
    m_t->setText(fmt(t, 2));
    m_L->setText(fmt(L, 2));
    m_bendEnabled->setChecked(bendOn);
    m_bendCount->setCurrentIndex(qBound(0, stInt(QStringLiteral("bendCount"), std::max(1, elbowCount)) - 1, 2));
    m_bendAngle->setText(fmt(stDouble(QStringLiteral("bendAngle"), elbowCount > 0 ? firstAngle : 90.0), 1));
    m_bendRb->setText(fmt(stDouble(QStringLiteral("bendRb"), (elbowCount > 0 && firstRb > 0.0) ? firstRb : 1.5 * D), 2));
    m_bendSpacing->setText(fmt(stDouble(QStringLiteral("bendSpacing"), 400.0), 2));
    m_bendH->setText(fmt(stDouble(QStringLiteral("bendH"), (d.mesh.h_mm > 0.0 && (bendOn || branchOn)) ? d.mesh.h_mm : 100.0), 2));
    m_hasBranch->setChecked(branchOn);
    m_branchDb->setText(fmt(stDouble(QStringLiteral("branchDb"), 108.0), 2));
    m_branchTb->setText(fmt(stDouble(QStringLiteral("branchTb"), 6.0), 2));
    m_branchLb->setText(fmt(stDouble(QStringLiteral("branchLb"), 1000.0), 2));
    m_branchZ->setText(fmt(stDouble(QStringLiteral("branchZ"), 0.45 * L), 2));
    updateGeometryControls();

    // ---- 恢复材料 ----
    const QString gradeName = st.value(QStringLiteral("grade")).toString(d.material.name);
    const int gradeIdx = m_grade->findText(gradeName);
    m_grade->setCurrentIndex(gradeIdx >= 0 ? gradeIdx : kGradeCount - 1);
    m_E->setText(fmt(stDouble(QStringLiteral("E"), d.material.E_MPa), 2));
    m_nu->setText(fmt(stDouble(QStringLiteral("nu"), d.material.nu), 4));
    m_yield->setText(fmt(stDouble(QStringLiteral("yieldStrength"), std::max(1.0, 1.5 * d.material.allowable_MPa)), 2));
    m_allow->setText(fmt(stDouble(QStringLiteral("allowable"), d.material.allowable_MPa), 3));
    const QString srcText = st.value(QStringLiteral("allowableSourceText")).toString(d.material.allowableSource);
    int srcIdx = m_allowSource->findText(srcText);
    if (srcIdx < 0) {
        if (st.contains(QStringLiteral("allowableSourceIndex")))
            srcIdx = qBound(0, stInt(QStringLiteral("allowableSourceIndex"), 2), 2);
        else if (srcText.contains(QStringLiteral("B31.3"), Qt::CaseInsensitive))
            srcIdx = 0;
        else if (srcText.contains(QStringLiteral("GB/T 150"), Qt::CaseInsensitive))
            srcIdx = 1;
        else
            srcIdx = 2;
    }
    m_allowSource->setCurrentIndex(srcIdx);
    m_allow->setEnabled(srcIdx == 2 || m_grade->currentIndex() == kGradeCount - 1);
    m_yield->setEnabled(srcIdx == 2 || m_grade->currentIndex() == kGradeCount - 1);

    // ---- 恢复流体工况 ----
    const int mediumIdx = qBound(0, stInt(QStringLiteral("mediumIndex"), -1), std::max(0, m_medium->count() - 1));
    if (st.contains(QStringLiteral("mediumIndex")) && m_medium->count() > 0)
        m_medium->setCurrentIndex(mediumIdx);
    else {
        const int found = m_medium->findText(d.fluidCase.medium);
        m_medium->setCurrentIndex(found >= 0 ? found : 0);
    }
    updateMediumInfo();
    m_pExt->setText(fmt(stDouble(QStringLiteral("pExtKPa"), d.fluidCase.p_ext_MPa * 1000.0), 4));
    int sourceIdx = 3;
    const QString srcType = d.fluidCase.sourceType;
    if (srcType == QLatin1String("pump_head_H"))
        sourceIdx = 0;
    else if (srcType == QLatin1String("tank_level_h"))
        sourceIdx = 1;
    else if (srcType == QLatin1String("inlet_pressure"))
        sourceIdx = 2;
    else if (srcType == QLatin1String("outlet_to_ambient"))
        sourceIdx = 3;
    m_sourceType->setCurrentIndex(qBound(0, stInt(QStringLiteral("sourceType"), sourceIdx), 3));
    m_sourceValue->setText(fmt(stDouble(QStringLiteral("sourceValue"), d.fluidCase.sourceValue), 4));
    updateSourceUnit();
    m_Q->setText(fmt(stDouble(QStringLiteral("Q"), d.fluidCase.Q_m3_h), 3));
    m_temperature->setText(fmt(stDouble(QStringLiteral("temperatureC"), d.fluidCase.T > 0.0 ? d.fluidCase.T : 20.0), 2));
    m_roughness->setText(fmt(stDouble(QStringLiteral("roughnessMm"), 0.045), 4));
    m_elbowCount->setText(fmt(stDouble(QStringLiteral("elbowCount"), std::max(1, elbowCount)), 0));
    m_elbowZeta->setText(fmt(stDouble(QStringLiteral("elbowZeta"), 0.168), 4));
    m_otherZeta->setText(fmt(stDouble(QStringLiteral("otherZeta"), branchOn ? 1.5 : 0.0), 4));
    m_dz->setText(fmt(stDouble(QStringLiteral("deltaZ"), 0.0), 3));
    m_meshRefineLevel = stInt(QStringLiteral("meshRefineLevel"), 0);
    m_updatingUi = false;

    // ---- 恢复网格与质量信息 ----
    m_mesh = PV::MeshData{};
    for (double v : d.mesh.nodes) m_mesh.nodes.push_back(v);
    for (int v : d.mesh.nodeIds) m_mesh.nodeIds.push_back(v);
    for (int v : d.mesh.elements) m_mesh.elements.push_back(v);
    for (int v : d.mesh.elementIds) m_mesh.elementIds.push_back(v);
    for (int v : d.mesh.innerFaces) m_mesh.innerFaces.push_back(v);
    for (int v : d.mesh.endFaces) m_mesh.endFaces.push_back(v);
    m_mesh.hMm = d.mesh.h_mm;
    m_mesh.radialLayers = d.mesh.radialLayers;
    m_mesh.nodesPerElement = d.mesh.nodesPerElement > 0 ? d.mesh.nodesPerElement : 8;
    m_mesh.elementType = d.mesh.elementType.toStdString();
    m_mesh.hFeatureSize = (m_mesh.elementType == "C3D4" || m_mesh.elementType == "C3D10");
    m_mesh.secondOrder = (m_mesh.nodesPerElement == 10);
    m_meshQuality = PV::MeshQualityReport{};
    if (!m_mesh.nodes.empty() && !m_mesh.elements.empty())
        PV::PVModelBuilder::assessMeshQuality(m_mesh, m_meshQuality);
    m_meshQualityChecked = !m_mesh.elements.empty();
    m_meshReady = !m_mesh.elements.empty();

    // 写出可被 6 号后处理读取的模型片段与结果 CSV
    PV::PVModelBuilder loaderBuilder;
    m_modelInpPath = QDir(m_workDir).filePath(QStringLiteral("pipe_ui_model.inp"));
    loaderBuilder.exportModelInp(m_mesh, m_modelInpPath.toStdString());
    m_resultCsvPath = QDir(m_workDir).filePath(QStringLiteral("opened_result.csv"));
    QString csvErr;
    if (!PVProj::PVReportWriter::writeResultCsv(d, m_resultCsvPath, &csvErr)) {
        appendLog(QStringLiteral("打开工程：结果 CSV 重建失败：%1").arg(csvErr));
        m_resultCsvPath.clear();
    }

    // ---- 恢复流体预览与结果摘要 ----
    FluidPreviewResult fr;
    fr.computed = true;
    fr.Di = std::max(1.0, D - 2.0 * t);
    fr.v = d.fluidCase.v_m_s;
    fr.Re = d.fluidCase.Re;
    fr.lambda = d.fluidCase.lambda;
    fr.regime = d.fluidCase.regime;
    fr.dpF_MPa = d.fluidCase.delta_pf_Pa / 1.0e6;
    fr.dpM_MPa = d.fluidCase.delta_pm_Pa / 1.0e6;
    fr.dpTotal_MPa = d.fluidCase.delta_p_total_Pa / 1.0e6;
    if (!d.pressure.rows.isEmpty()) {
        const PVProj::PressureRow &r0 = d.pressure.rows.first();
        const PVProj::PressureRow &r1 = d.pressure.rows.last();
        fr.pAbsIn = r0.p_abs_MPa;
        fr.pAbsOut = r1.p_abs_MPa;
        fr.pGaugeIn = r0.p_g_MPa;
        fr.pGaugeOut = r1.p_g_MPa;
        fr.pAbsMin = d.fluidCase.p_abs_min_MPa > 0.0 ? d.fluidCase.p_abs_min_MPa : r0.p_abs_MPa;
        QJsonArray rows;
        for (const PVProj::PressureRow &pr : d.pressure.rows) {
            QJsonObject o;
            o.insert(QStringLiteral("x_m"), pr.x_m);
            o.insert(QStringLiteral("p_abs_mpa"), pr.p_abs_MPa);
            o.insert(QStringLiteral("p_g_mpa"), pr.p_g_MPa);
            o.insert(QStringLiteral("dp_mpa"), pr.dp_MPa);
            rows.append(o);
        }
        m_fluidResult.raw = QJsonObject{{QStringLiteral("rows"), rows}};
    } else {
        m_fluidResult.raw = QJsonObject();
        fr.pAbsIn = d.fluidCase.p_ext_MPa;
        fr.pGaugeIn = 0.0;
    }
    fr.cavitationRisk = d.fluidCase.cavitation;
    fr.externalPressureWarn = d.fluidCase.externalPressure;
    fr.cavitationMargin = d.fluidCase.cavitation_margin_MPa;
    fr.warnings = d.result.warnings;
    m_hasPreview = true;
    m_lastFluid = fr;
    m_fluidResult.ok = true;
    m_fluidResult.official = true;
    m_fluidResult.preview = fr;

    m_solverDone = !d.result.sigmaEq.isEmpty() && !m_resultCsvPath.isEmpty();
    m_solverJson = QJsonObject{
        {QStringLiteral("max_von_mises_stress_MPa"), d.result.maxSigmaEq_MPa},
        {QStringLiteral("max_displacement_mm"), d.result.maxDeflection_mm},
        {QStringLiteral("nodal_file"), m_resultCsvPath},
        {QStringLiteral("opened_from"), h5Path}
    };
    m_paramsDirty = false;
    m_meshQualityChecked = m_meshReady;
    m_indepPending = false;

    if (m_modelView && m_meshReady) {
        m_modelView->setMesh(m_mesh);
        m_modelView->setInfoText(QStringLiteral("已从工程文件恢复 · D=%1 · t=%2 · L=%3 mm · %4 节点 / %5 单元 · h=%6 mm")
                                     .arg(fmt(D, 1), fmt(t, 1), fmt(L, 1))
                                     .arg(m_mesh.nodeCount()).arg(m_mesh.elementCount()).arg(fmt(m_mesh.hMm, 3)));
    }
    refreshPreviewView();
    refreshHandoffView();
    updateFlowButtons();
    appendLog(QStringLiteral("打开工程：%1（%2 节点 / %3 单元，max σ_vm=%4 MPa，%5）%6")
                  .arg(h5Path).arg(m_mesh.nodeCount()).arg(m_mesh.elementCount())
                  .arg(fmt(d.result.maxSigmaEq_MPa, 2))
                  .arg(m_solverDone ? QStringLiteral("结果已恢复，可直接查看应力云图") : QStringLiteral("无结果数据"))
                  .arg(st.isEmpty() ? QStringLiteral("（未找到界面状态 JSON，按 HDF5 六组恢复）") : QString()));
    if (m_banner)
        m_banner->setText(QStringLiteral("<b>工程已打开</b>　参数、三维模型、结果与后处理均已恢复；可直接点击“应力云图”核对云图与报告数值。"));
    if (m_statusLabel)
        m_statusLabel->setText(QStringLiteral("已打开 %1").arg(QFileInfo(h5Path).fileName()));
    return true;
}

bool PipeWizardDialog::exportReportContourPng(const QString &path, int componentIndex)
{
    if (m_resultCsvPath.isEmpty() || path.isEmpty())
        return false;
    QDir().mkpath(QFileInfo(path).absolutePath());
    PVPostWindow temp;
    temp.setEmbeddedMode(true);
    temp.setHoopStressVisible(false);
    temp.resize(1100, 760);
    if (!temp.loadResultFile(m_resultCsvPath))
        return false;
    if (!m_modelInpPath.isEmpty() && QFileInfo::exists(m_modelInpPath))
        temp.loadMeshFile(m_modelInpPath);
    temp.setCurrentTab(0);
    temp.setDisplay(componentIndex, 0, 0);
    // 优先 VTK 三维表面云图；离屏/无 OpenGL 环境失败时回退纯 Qt 二维轴向剖面云图
    bool ok = false;
    temp.setAttribute(Qt::WA_DontShowOnScreen, true);
    temp.show();
    QCoreApplication::processEvents();
    ok = temp.exportContourPng(path);
    temp.hide();
    if (!ok) {
        ok = temp.exportContourPng2D(path, componentIndex);
        appendLog(QStringLiteral("7 号导出：云图 %1 回退平面投影云图导出 %2")
                      .arg(QFileInfo(path).fileName(), ok ? QStringLiteral("成功") : QStringLiteral("失败")));
    }
    return ok && QFileInfo::exists(path) && QFileInfo(path).size() > 0;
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
        if (m_sweepActive) { m_sweepCaseFailed = true; return; }
        if (m_selfTest)
            m_selfTestFailed = true;
        else
            QMessageBox::warning(this, QStringLiteral("结果解析失败"), st.message);
        return;
    }
    ensureWorkDir();
    QString exportDir;
    if (m_batchMode) {
        // 批量模式：每个工况一个目录，报告/CSV/HDF5 直接落在工况目录
        exportDir = m_workDir;
    } else if (!m_nextExportDir.isEmpty()) {
        exportDir = m_nextExportDir;
        QDir().mkpath(exportDir);
    } else if (m_selfTest) {
        exportDir = QDir(m_workDir).filePath(QStringLiteral("export"));
        QDir().mkpath(exportDir);
    } else {
        const QString initialDir = m_lastExportDir.isEmpty()
            ? QDir(m_workDir).filePath(QStringLiteral("export"))
            : m_lastExportDir;
        QDir().mkpath(initialDir);
        exportDir = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择导出文件夹"), initialDir,
            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
        if (exportDir.isEmpty()) {
            appendLog(QStringLiteral("7 号导出：已取消选择导出文件夹"));
            if (m_statusLabel)
                m_statusLabel->setText(QStringLiteral("已取消导出报告"));
            return;
        }
        m_lastExportDir = exportDir;
    }
    const PipeGeometry g = geometryInput();
    const MaterialInput mat = materialInput();
    const FluidCaseInput fc = fluidInput();
    const FluidPreviewResult &fr = m_lastFluid;

    PVApp::ExportRequest req;
    req.jobName = m_batchMode ? QFileInfo(m_workDir).fileName() : QStringLiteral("pipe_ui");
    req.outputDir = exportDir;
    req.D_mm = g.D;
    req.t_mm = g.t;
    req.L_mm = g.L;
    req.hasBend = g.hasBend;
    req.bendCount = g.hasBend ? g.bendCount : 0;
    req.bendSpacing_mm = g.hasBend ? g.bendSpacing : 0.0;
    req.bendAngleDeg = g.bendAngleDeg;
    req.bendRb_mm = g.bendRb;
    req.hasBranch = g.hasBranch;
    req.branchDb = g.branchDb;
    req.branchTb = g.branchTb;
    req.branchLb = g.branchLb;
    req.branchZ = g.branchZ;
    req.elbowZeta = fc.elbowZeta;
    req.otherZeta = fc.otherZeta;
    req.materialName = mat.grade;
    req.E_MPa = mat.E;
    req.nu = mat.nu;
    req.allowable_MPa = mat.allowable;
    req.allowableSource = mat.allowableSource;
    req.medium = fc.medium;
    req.T = fc.temperatureC;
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

    const QJsonArray segRows = m_fluidResult.raw.value(QStringLiteral("segment_rows")).toArray();
    const QJsonArray rows = m_fluidResult.raw.value(QStringLiteral("rows")).toArray();
    if (!segRows.isEmpty()) {
        // 5 号规范逐段接口行：seg/x_m/z_m/各段 v、Re、lambda、dpf、dpm、p_abs、p_g、dp
        for (const QJsonValue &v : segRows) {
            const QJsonObject r = v.toObject();
            PVApp::ExportPressureRow row;
            row.seg = r.value(QStringLiteral("seg")).toInt();
            row.x_m = r.value(QStringLiteral("x_m")).toDouble();
            row.z_m = r.value(QStringLiteral("z_m")).toDouble();
            row.v_mps = r.value(QStringLiteral("v_mps")).toDouble();
            row.Re = r.value(QStringLiteral("Re")).toDouble();
            row.lambda = r.value(QStringLiteral("lambda")).toDouble();
            row.dpf_Pa = r.value(QStringLiteral("dpf_Pa")).toDouble();
            row.dpm_Pa = r.value(QStringLiteral("dpm_Pa")).toDouble();
            row.p_abs_MPa = r.value(QStringLiteral("p_abs_MPa")).toDouble();
            row.p_g_MPa = r.value(QStringLiteral("p_g_MPa")).toDouble();
            row.dp_MPa = r.value(QStringLiteral("dp_MPa")).toDouble();
            req.pressureRows.append(row);
        }
    } else if (!rows.isEmpty()) {
        // 兼容旧结果（只有内部 rows、无 segment_rows）：seg 从 0 起，标高按入口/出口线性插值
        const int n = rows.size();
        for (int i = 0; i < n; ++i) {
            const QJsonObject r = rows.at(i).toObject();
            PVApp::ExportPressureRow row;
            row.seg = i;
            row.x_m = r.value(QStringLiteral("x_m")).toDouble();
            row.z_m = (g.L > 0.0) ? fc.deltaZ * row.x_m / (g.L / 1000.0) : 0.0;
            row.v_mps = fr.v;
            row.Re = fr.Re;
            row.lambda = fr.lambda;
            row.dpf_Pa = (i == 0 || n <= 1) ? 0.0 : req.delta_pf_Pa / double(n - 1);
            row.dpm_Pa = (i == 0 || n <= 1) ? 0.0 : req.delta_pm_Pa / double(n - 1);
            row.p_abs_MPa = r.value(QStringLiteral("p_abs_mpa")).toDouble();
            row.p_g_MPa = r.value(QStringLiteral("p_g_mpa")).toDouble();
            row.dp_MPa = r.value(QStringLiteral("dp_mpa")).toDouble();
            req.pressureRows.append(row);
        }
    } else {
        PVApp::ExportPressureRow in;
        in.seg = 0;
        in.x_m = 0.0;
        in.z_m = 0.0;
        in.v_mps = fr.v;
        in.Re = fr.Re;
        in.lambda = fr.lambda;
        in.dpf_Pa = 0.0;
        in.dpm_Pa = 0.0;
        in.p_abs_MPa = fr.pAbsIn;
        in.p_g_MPa = fr.pGaugeIn;
        in.dp_MPa = fr.pGaugeIn;
        PVApp::ExportPressureRow out;
        out.seg = 1;
        out.x_m = g.L / 1000.0;
        out.z_m = fc.deltaZ;
        out.v_mps = fr.v;
        out.Re = fr.Re;
        out.lambda = fr.lambda;
        out.dpf_Pa = req.delta_pf_Pa;
        out.dpm_Pa = req.delta_pm_Pa;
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

    // 网格质量摘要（3 号 PV::MeshQualityReport）随工程写入 HDF5 与报告 §4.3
    req.meshQualityAvailable = m_meshQualityChecked;
    req.meshQualityPassed = m_meshQuality.passed;
    req.meshQualityElementCount = m_meshQuality.elementCount > 0 ? m_meshQuality.elementCount
                                                                 : int(m_mesh.elementCount());
    req.meshQualityDegenerate = m_meshQuality.degenerate;
    req.meshMinVolume = m_meshQuality.minVolume;
    req.meshMaxAspectRatio = m_meshQuality.maxAspectRatio;
    req.meshMaxSkewness = m_meshQuality.maxSkewness;
    req.meshMinJacobian = m_meshQuality.minJacobian;

    req.solverVersion = QStringLiteral("ccx");
    req.analysisType = QStringLiteral("static_linear");
    req.finishedUtc = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ssZ"));
    req.maxSigmaEq_MPa = postSet.maxSigmaEq;
    req.maxDeflection_mm = postSet.maxDisplacement;
    req.warnings = fr.warnings;
    const bool withinAllowable = mat.allowable <= 0.0 || postSet.maxSigmaEq <= mat.allowable;
    req.conclusion = withinAllowable ? QStringLiteral("合格") : QStringLiteral("不合格");
    req.hoopStressApplicable = postSet.sigmaThetaApplicable;
    for (const NodeResult &n : postSet.nodes) {
        PVApp::ExportResultNode rn;
        rn.nodeId = n.nodeId;
        rn.ux = n.ux;
        rn.uy = n.uy;
        rn.uz = n.uz;
        rn.sigmaEq = n.sigmaEq;
        rn.sigmaTheta = n.sigmaTheta;
        rn.sigmaZ = n.sigmaZ;
        rn.sigma1 = n.sigma1;
        rn.sigma2 = n.sigma2;
        rn.sigma3 = n.sigma3;
        rn.rfx = n.rfx;
        rn.rfy = n.rfy;
        rn.rfz = n.rfz;
        req.resultNodes.append(rn);
    }
    // B-021 薄膜+弯曲分类：按 σ_eq 沿壁厚线性化，取最不利 z 截面（6 号 PVPostCalc）
    const WorstSectionLinearization lin = linearizeWorstSections(postSet.nodes, StressComponent::SigmaEq);
    req.membraneBendingAvailable = lin.valid;
    req.linearizationSections = lin.sections;
    req.maxMembrane_MPa = lin.maxSigmaM;
    req.maxMembraneBending_MPa = lin.maxSigmaMB;
    appendLog(QStringLiteral("7 号导出：壁厚线性化 %1 个截面，σ_m=%2 MPa，σ_m+σ_b=%3 MPa")
                  .arg(lin.sections).arg(fmt(lin.maxSigmaM, 2), fmt(lin.maxSigmaMB, 2)));

    // 报告 v2.0（B-020）：先离屏导出 σ_eq 与 |u| 云图 PNG，报告 §4.2 以相对路径嵌入
    const QString contourEqPath = QDir(req.outputDir).filePath(req.jobName + QStringLiteral("_contour_sigma_eq.png"));
    const QString contourDispPath = QDir(req.outputDir).filePath(req.jobName + QStringLiteral("_contour_disp.png"));
    const bool contourEqOk = exportReportContourPng(contourEqPath, 0);
    const bool contourDispOk = exportReportContourPng(contourDispPath, 3);
    appendLog(QStringLiteral("7 号导出：云图 PNG σ_eq %1 / |u| %2")
                  .arg(contourEqOk ? QStringLiteral("已生成") : QStringLiteral("未生成"),
                       contourDispOk ? QStringLiteral("已生成") : QStringLiteral("未生成")));

    const PVApp::ExportOutcome outcome = PVApp::exportProject(req);
    if (!outcome.ok) {
        appendLog(QStringLiteral("7 号导出失败：%1").arg(outcome.error));
        if (m_sweepActive) { m_sweepCaseFailed = true; return; }
        if (m_selfTest)
            m_selfTestFailed = true;
        else
            QMessageBox::warning(this, QStringLiteral("导出失败"), outcome.error);
        return;
    }
    QJsonObject uiState;
    uiState.insert(QStringLiteral("D"), g.D);
    uiState.insert(QStringLiteral("t"), g.t);
    uiState.insert(QStringLiteral("L"), g.L);
    uiState.insert(QStringLiteral("bendEnabled"), g.hasBend);
    uiState.insert(QStringLiteral("bendCount"), g.hasBend ? g.bendCount : 1);
    uiState.insert(QStringLiteral("bendAngle"), g.bendAngleDeg);
    uiState.insert(QStringLiteral("bendRb"), g.bendRb);
    uiState.insert(QStringLiteral("bendSpacing"), g.bendSpacing);
    uiState.insert(QStringLiteral("bendH"), normalizeNumberText(m_bendH->text()).toDouble());
    uiState.insert(QStringLiteral("branchEnabled"), g.hasBranch);
    uiState.insert(QStringLiteral("branchDb"), g.branchDb);
    uiState.insert(QStringLiteral("branchTb"), g.branchTb);
    uiState.insert(QStringLiteral("branchLb"), g.branchLb);
    uiState.insert(QStringLiteral("branchZ"), g.branchZ);
    uiState.insert(QStringLiteral("grade"), mat.grade);
    uiState.insert(QStringLiteral("E"), mat.E);
    uiState.insert(QStringLiteral("nu"), mat.nu);
    uiState.insert(QStringLiteral("yieldStrength"), mat.yieldStrength);
    uiState.insert(QStringLiteral("allowable"), mat.allowable);
    uiState.insert(QStringLiteral("allowableSourceText"), mat.allowableSource);
    uiState.insert(QStringLiteral("allowableSourceIndex"), m_allowSource ? m_allowSource->currentIndex() : 2);
    uiState.insert(QStringLiteral("mediumIndex"), fc.mediumIndex);
    uiState.insert(QStringLiteral("pExtKPa"), fc.pExtKPa);
    uiState.insert(QStringLiteral("sourceType"), int(fc.sourceType));
    uiState.insert(QStringLiteral("sourceValue"), fc.sourceValue);
    uiState.insert(QStringLiteral("Q"), fc.Q);
    uiState.insert(QStringLiteral("temperatureC"), fc.temperatureC);
    uiState.insert(QStringLiteral("roughnessMm"), fc.roughnessMm);
    uiState.insert(QStringLiteral("elbowCount"), fc.elbowCount);
    uiState.insert(QStringLiteral("elbowZeta"), fc.elbowZeta);
    uiState.insert(QStringLiteral("otherZeta"), fc.otherZeta);
    uiState.insert(QStringLiteral("deltaZ"), fc.deltaZ);
    uiState.insert(QStringLiteral("meshRefineLevel"), m_meshRefineLevel);
    const QString statePath = QDir(req.outputDir).filePath(req.jobName + QStringLiteral("_ui_state.json"));
    {
        QFile sf(statePath);
        if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate))
            sf.write(QJsonDocument(uiState).toJson(QJsonDocument::Indented));
    }
    QStringList writtenFiles = outcome.writtenFiles;
    if (contourEqOk && QFileInfo::exists(contourEqPath))
        writtenFiles << contourEqPath;
    if (contourDispOk && QFileInfo::exists(contourDispPath))
        writtenFiles << contourDispPath;
    if (QFileInfo::exists(statePath))
        writtenFiles << statePath;
    if (!m_nextExportDir.isEmpty()) {
        appendLog(QStringLiteral("7 号 PVProject 导出完成（参数扫描）：%1").arg(req.outputDir));
        for (const QString &file : writtenFiles)
            appendLog(QStringLiteral("   ✔ %1").arg(file));
        return;
    }
    appendLog(QStringLiteral("7 号 PVProject 导出完成（%1）：").arg(req.outputDir));
    for (const QString &file : writtenFiles)
        appendLog(QStringLiteral("   ✔ %1").arg(file));
    if (!m_selfTest)
        QMessageBox::information(this, QStringLiteral("导出完成"),
                                 QStringLiteral("已生成：\n%1").arg(writtenFiles.join(QStringLiteral("\n"))));
}

void PipeWizardDialog::onParameterSweep()
{
    if (m_solverBusy || m_sweepActive)
        return;
    if (!m_solverDone || m_resultCsvPath.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("尚无结果"), QStringLiteral("请先完成“运行求解”，再启动参数扫描。"));
        return;
    }
    const bool bendOn = m_bendEnabled && m_bendEnabled->isChecked();
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("参数扫描 / 批量计算"));
    auto *form = new QFormLayout(&dlg);
    auto *paramCb = new QComboBox(&dlg);
    paramCb->addItem(QStringLiteral("入口流量 Q (m³/h)"), QStringLiteral("Q_m3_h"));
    paramCb->addItem(QStringLiteral("壁厚 t (mm)"), QStringLiteral("t_mm"));
    paramCb->addItem(QStringLiteral("弯头角度 (°)"), QStringLiteral("bend_angle_deg"));
    paramCb->addItem(QStringLiteral("曲率半径 Rb (mm)"), QStringLiteral("bend_Rb_mm"));
    form->addRow(QStringLiteral("扫描参数"), paramCb);
    auto *startSpin = new QDoubleSpinBox(&dlg);
    auto *endSpin = new QDoubleSpinBox(&dlg);
    auto *countSpin = new QSpinBox(&dlg);
    countSpin->setRange(2, 8);
    countSpin->setValue(5);
    auto *outEdit = new QLineEdit(&dlg);
    auto *browseBtn = new QPushButton(QStringLiteral("浏览…"), &dlg);
    auto *outRow = new QHBoxLayout();
    outRow->addWidget(outEdit, 1);
    outRow->addWidget(browseBtn);
    form->addRow(QStringLiteral("起始值"), startSpin);
    form->addRow(QStringLiteral("结束值"), endSpin);
    form->addRow(QStringLiteral("工况数（2~8）"), countSpin);
    form->addRow(QStringLiteral("导出根目录"), outRow);

    auto setupRanges = [&]() {
        const QString p = paramCb->currentData().toString();
        if (p == QStringLiteral("Q_m3_h")) {
            startSpin->setDecimals(3); startSpin->setRange(0.1, 100000.0);
            const double cur = m_Q->text().trimmed().toDouble();
            const double base = cur > 0.0 ? cur : 10.0;
            startSpin->setValue(base * 0.5); endSpin->setDecimals(3); endSpin->setRange(0.1, 100000.0); endSpin->setValue(base * 1.5);
        } else if (p == QStringLiteral("t_mm")) {
            startSpin->setDecimals(2); startSpin->setRange(0.5, 100.0);
            const double cur = m_t->text().trimmed().toDouble();
            const double base = cur > 1.0 ? cur : 6.0;
            startSpin->setValue(std::max(1.0, base * 0.75)); endSpin->setDecimals(2); endSpin->setRange(0.5, 100.0); endSpin->setValue(base * 1.25);
        } else if (p == QStringLiteral("bend_angle_deg")) {
            startSpin->setDecimals(1); startSpin->setRange(5.0, 170.0);
            const double cur = m_bendAngle->text().trimmed().toDouble();
            const double base = cur > 0.0 ? cur : 90.0;
            startSpin->setValue(std::max(5.0, base * 0.5)); endSpin->setDecimals(1); endSpin->setRange(5.0, 170.0); endSpin->setValue(std::min(170.0, base * 1.5));
        } else {
            startSpin->setDecimals(1); startSpin->setRange(20.0, 10000.0);
            const double cur = m_bendRb->text().trimmed().toDouble();
            const double base = cur > 0.0 ? cur : 762.0;
            startSpin->setValue(std::max(20.0, base * 0.8)); endSpin->setDecimals(1); endSpin->setRange(20.0, 10000.0); endSpin->setValue(base * 1.2);
        }
    };
    setupRanges();
    connect(paramCb, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, [&](int) { setupRanges(); });
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QString defaultOut = QDir(m_workDir.isEmpty() ? QDir::tempPath() : m_workDir).filePath(QStringLiteral("sweep"));
    outEdit->setText(QDir::toNativeSeparators(defaultOut));
    connect(browseBtn, &QPushButton::clicked, &dlg, [&]() {
        const QString d = QFileDialog::getExistingDirectory(&dlg, QStringLiteral("选择参数扫描导出根目录"), outEdit->text());
        if (!d.isEmpty())
            outEdit->setText(QDir::toNativeSeparators(d));
    });
    if (dlg.exec() != QDialog::Accepted)
        return;
    m_sweepParam = paramCb->currentData().toString();
    if ((m_sweepParam == QStringLiteral("bend_angle_deg") || m_sweepParam == QStringLiteral("bend_Rb_mm")) && !bendOn) {
        QMessageBox::warning(this, QStringLiteral("无法扫描弯头参数"), QStringLiteral("请先勾选“启用弯头”并重新计算后再扫描角度或 Rb。"));
        return;
    }
    const double startVal = startSpin->value();
    const double endVal = endSpin->value();
    if (endVal <= startVal) {
        QMessageBox::warning(this, QStringLiteral("扫描范围无效"), QStringLiteral("结束值必须大于起始值。"));
        return;
    }
    m_sweepOutDir = QDir::fromNativeSeparators(outEdit->text().trimmed());
    if (m_sweepOutDir.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("导出目录为空"), QStringLiteral("请填写参数扫描导出根目录。"));
        return;
    }
    if (!QDir().mkpath(m_sweepOutDir)) {
        QMessageBox::warning(this, QStringLiteral("无法创建目录"), QStringLiteral("无法创建导出根目录：%1").arg(m_sweepOutDir));
        return;
    }
    m_sweepBaseQ = m_Q->text();
    m_sweepBaseT = m_t->text();
    m_sweepBaseAngle = m_bendAngle->text();
    m_sweepBaseRb = m_bendRb->text();
    m_sweepValues.clear();
    m_sweepRows.clear();
    const int n = countSpin->value();
    for (int i = 0; i < n; ++i)
        m_sweepValues.append(startVal + (endVal - startVal) * double(i) / double(std::max(1, n - 1)));
    m_sweepIndex = 0;
    m_sweepActive = true;
    m_sweepCaseFailed = false;
    appendLog(QStringLiteral("参数扫描启动：参数=%1，%2→%3，共 %4 个工况，输出目录=%5")
                  .arg(m_sweepParam).arg(startVal, 0, 'g', 8).arg(endVal, 0, 'g', 8).arg(n).arg(m_sweepOutDir));
    updateFlowButtons();
    QTimer::singleShot(0, this, [this]() { startNextSweepCase(); });
}

void PipeWizardDialog::startNextSweepCase()
{
    if (!m_sweepActive)
        return;
    if (m_sweepIndex >= m_sweepValues.size()) {
        finishParameterSweep();
        return;
    }
    const double val = m_sweepValues.at(m_sweepIndex);
    m_sweepCaseFailed = false;
    m_nextExportDir = QDir(m_sweepOutDir).filePath(QStringLiteral("case_%1").arg(m_sweepIndex + 1, 2, 10, QLatin1Char('0')));
    m_meshReady = false;
    m_solverDone = false;
    m_hasPreview = false;
    m_resultCsvPath.clear();
    m_updatingUi = true;
    if (m_sweepParam == QStringLiteral("Q_m3_h"))
        m_Q->setText(QString::number(val, 'g', 8));
    else if (m_sweepParam == QStringLiteral("t_mm"))
        m_t->setText(QString::number(val, 'g', 8));
    else if (m_sweepParam == QStringLiteral("bend_angle_deg"))
        m_bendAngle->setText(QString::number(val, 'g', 8));
    else if (m_sweepParam == QStringLiteral("bend_Rb_mm"))
        m_bendRb->setText(QString::number(val, 'g', 8));
    m_updatingUi = false;
    updateGeometryControls();
    appendLog(QStringLiteral("参数扫描 %1/%2：%3 = %4，开始计算").arg(m_sweepIndex + 1).arg(m_sweepValues.size())
                  .arg(m_sweepParam).arg(val, 0, 'g', 8));
    onComputePreview();
    if (m_selfTest && !m_sweepCaseFailed)
        onBuildMesh();
    if (m_sweepCaseFailed || !m_meshReady) {
        m_sweepRows << QStringLiteral("%1,%2,,,FAILED,%3")
                           .arg(m_sweepParam).arg(val, 0, 'g', 8)
                           .arg(QStringLiteral("网格/参数校验失败"));
        appendLog(QStringLiteral("参数扫描 %1/%2：网格或参数校验失败，跳过").arg(m_sweepIndex + 1).arg(m_sweepValues.size()));
        m_nextExportDir.clear();
        ++m_sweepIndex;
        QTimer::singleShot(0, this, [this]() { startNextSweepCase(); });
        return;
    }
    onRunSolver();
}

void PipeWizardDialog::startSelfTestSweep()
{
    m_sweepBaseQ = m_Q->text();
    m_sweepBaseT = m_t->text();
    m_sweepBaseAngle = m_bendAngle->text();
    m_sweepBaseRb = m_bendRb->text();
    double baseQ = m_sweepBaseQ.trimmed().toDouble();
    if (baseQ <= 0.0) baseQ = 10.0;
    m_sweepParam = QStringLiteral("Q_m3_h");
    m_sweepOutDir = QDir(m_workDir).filePath(QStringLiteral("sweep"));
    QDir().mkpath(m_sweepOutDir);
    m_sweepValues.clear();
    m_sweepValues << baseQ << baseQ * 1.1;
    m_sweepRows.clear();
    m_sweepIndex = 0;
    m_sweepActive = true;
    m_sweepCaseFailed = false;
    appendLog(QStringLiteral("自测：启动参数扫描（Q=%1→%2 m³/h，共 2 个工况）")
                  .arg(fmt(m_sweepValues.first(), 4), fmt(m_sweepValues.last(), 4)));
    QTimer::singleShot(0, this, [this]() { startNextSweepCase(); });
}

void PipeWizardDialog::finishParameterSweep()
{
    m_sweepActive = false;
    m_nextExportDir.clear();
    // 扫描过程改写了输入框，结束后恢复为扫描前的基准参数并让旧结果失效，避免“参数已变但云图还是上一工况”。
    m_updatingUi = true;
    if (!m_sweepBaseQ.isEmpty()) m_Q->setText(m_sweepBaseQ);
    if (!m_sweepBaseT.isEmpty()) m_t->setText(m_sweepBaseT);
    if (!m_sweepBaseAngle.isEmpty()) m_bendAngle->setText(m_sweepBaseAngle);
    if (!m_sweepBaseRb.isEmpty()) m_bendRb->setText(m_sweepBaseRb);
    m_updatingUi = false;
    m_meshReady = false;
    m_solverDone = false;
    m_hasPreview = false;
    m_resultCsvPath.clear();
    m_paramsDirty = true;
    updateGeometryControls();
    updateFlowButtons();
    const QString csvPath = QDir(m_sweepOutDir).filePath(QStringLiteral("sweep_summary.csv"));
    QFile f(csvPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write("\xEF\xBB\xBF");
        f.write("parameter,value,max_sigma_eq_MPa,max_disp_mm,status,report_dir_or_error\n");
        for (const QString &row : m_sweepRows)
            f.write(row.toUtf8() + "\n");
        f.close();
    }
    const QString mdPath = QDir(m_sweepOutDir).filePath(QStringLiteral("sweep_summary.md"));
    QFile mf(mdPath);
    if (mf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QString md;
        md += QStringLiteral("# 参数扫描汇总\n\n");
        md += QStringLiteral("- 参数：`%1`\n- 工况数：%2\n- 导出根目录：`%3`\n\n")
                  .arg(m_sweepParam).arg(m_sweepRows.size()).arg(m_sweepOutDir);
        md += QStringLiteral("| 参数 | 值 | max σ_vm (MPa) | max\\|u\\| (mm) | 状态 | 报告/错误 |\n");
        md += QStringLiteral("|---|---:|---:|---:|---|---|\n");
        for (const QString &row : m_sweepRows) {
            const QStringList c = row.split(QLatin1Char(','));
            const QString rep = c.size() >= 6 ? c.mid(5).join(QLatin1Char(',')) : QString();
            md += QStringLiteral("| %1 | %2 | %3 | %4 | %5 | %6 |\n")
                      .arg(c.value(0), c.value(1), c.value(2), c.value(3), c.value(4), rep);
        }
        mf.write(md.toUtf8());
        mf.close();
    }
    int okCount = 0, failCount = 0;
    for (const QString &row : m_sweepRows) {
        const QStringList c = row.split(QLatin1Char(','));
        if (c.size() >= 5 && c.at(4) == QStringLiteral("OK")) ++okCount; else ++failCount;
    }
    appendLog(QStringLiteral("参数扫描完成：成功 %1 个，失败 %2 个；汇总=%3").arg(okCount).arg(failCount).arg(QDir::toNativeSeparators(csvPath)));
    if (m_selfTest) {
        if (m_banner)
            m_banner->setText(QStringLiteral("<b>参数扫描完成</b>　<span style='color:#1c7a3a;'>成功 %1 / %2 个工况，汇总见 %3；已恢复扫描前参数。</span>")
                                  .arg(okCount).arg(m_sweepRows.size()).arg(QDir::toNativeSeparators(csvPath)));
        if (okCount != m_sweepRows.size())
            m_selfTestFailed = true;
        m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n"));
        m_selfTestDone = true;
        return;
    }
    // 恢复基准参数后同步重算基准压力/网格，避免界面仍显示最后一个扫描工况的压力结果且“运行求解”不可用。
    onComputePreview();
    const QString restoredHint = m_meshReady
        ? QStringLiteral("已恢复扫描前参数并重新计算基准压力与网格，请点击“运行求解”后再查看云图或导出。")
        : QStringLiteral("已恢复扫描前参数，但基准网格重建未通过，请检查参数后重新计算压力/生成网格/运行求解。");
    if (m_banner)
        m_banner->setText(QStringLiteral("<b>参数扫描完成</b>　<span style='color:#1c7a3a;'>成功 %1 / %2 个工况，汇总见 %3；%4</span>")
                              .arg(okCount).arg(m_sweepRows.size()).arg(QDir::toNativeSeparators(csvPath), restoredHint));
    if (m_workspaceTabs)
        m_workspaceTabs->setCurrentIndex(0);
    QMessageBox::information(this, QStringLiteral("参数扫描完成"),
                             QStringLiteral("已计算 %1 个工况（成功 %2，失败 %3）。\n%4\n汇总文件：\n%5\n%6")
                                 .arg(m_sweepRows.size()).arg(okCount).arg(failCount)
                                 .arg(restoredHint, QDir::toNativeSeparators(csvPath), QDir::toNativeSeparators(mdPath)));
}

void PipeWizardDialog::runSelfTest()
{
    m_selfTest = true;
    m_selfTestDone = false;
    m_selfTestFailed = false;
    m_selfTestIndepStarted = false;
    m_selfTestSummary.clear();
    if (qEnvironmentVariableIntValue("PV_SELFTEST_BEND") == 1 && m_bendEnabled) {
        m_updatingUi = true;
        m_bendEnabled->setChecked(true);
        m_bendCount->setCurrentIndex(0);
        m_hasBranch->setChecked(false);
        m_L->setText(QStringLiteral("5000"));
        m_bendAngle->setText(QStringLiteral("90"));
        m_bendRb->setText(QStringLiteral("762"));
        m_bendH->setText(QStringLiteral("100"));
        m_updatingUi = false;
        updateGeometryControls();
    }
    if (qEnvironmentVariableIntValue("PV_SELFTEST_TEE") == 1 && m_hasBranch) {
        m_updatingUi = true;
        m_hasBranch->setChecked(true);
        m_bendEnabled->setChecked(false);
        m_L->setText(QStringLiteral("5000"));
        m_branchZ->setText(QStringLiteral("2500"));
        m_bendH->setText(QStringLiteral("30"));
        m_updatingUi = false;
        updateGeometryControls();
    }
    if (qEnvironmentVariableIntValue("PV_SELFTEST_PATH") == 1 && m_bendEnabled) {
        m_updatingUi = true;
        m_bendEnabled->setChecked(true);
        m_bendCount->setCurrentIndex(1); // 2 个弯头
        m_hasBranch->setChecked(false);
        m_L->setText(QStringLiteral("10000"));
        m_bendAngle->setText(QStringLiteral("90"));
        m_bendRb->setText(QStringLiteral("762"));
        m_bendSpacing->setText(QStringLiteral("1000"));
        m_bendH->setText(QStringLiteral("100"));
        m_updatingUi = false;
        updateGeometryControls();
    }
    if (qEnvironmentVariableIntValue("PV_SELFTEST_BENTTEE") == 1 && m_bendEnabled && m_hasBranch) {
        m_updatingUi = true;
        m_bendEnabled->setChecked(true);
        m_bendCount->setCurrentIndex(0); // 1 个弯头 + 支管
        m_hasBranch->setChecked(true);
        m_L->setText(QStringLiteral("5000"));
        m_bendAngle->setText(QStringLiteral("90"));
        m_bendRb->setText(QStringLiteral("762"));
        m_branchZ->setText(QStringLiteral("950"));
        m_bendH->setText(QStringLiteral("30"));
        m_updatingUi = false;
        updateGeometryControls();
    }
    if (qEnvironmentVariableIntValue("PV_SELFTEST_COMBINED") == 1 && m_bendEnabled && m_hasBranch) {
        m_updatingUi = true;
        m_bendEnabled->setChecked(true);
        m_bendCount->setCurrentIndex(1); // 2 个弯头 + 支管
        m_hasBranch->setChecked(true);
        m_L->setText(QStringLiteral("10000"));
        m_bendAngle->setText(QStringLiteral("90"));
        m_bendRb->setText(QStringLiteral("762"));
        m_bendSpacing->setText(QStringLiteral("1000"));
        m_branchZ->setText(QStringLiteral("1000"));
        m_bendH->setText(QStringLiteral("30"));
        m_updatingUi = false;
        updateGeometryControls();
    }
    const QByteArray qOverride = qgetenv("PV_SELFTEST_Q");
    if (!qOverride.isEmpty() && m_Q)
        m_Q->setText(QString::fromLocal8Bit(qOverride));
    if (qEnvironmentVariableIntValue("PV_SELFTEST_PUMP") == 1) {
        m_sourceType->setCurrentIndex(0); // 泵扬程 H
        m_sourceValue->setText(QStringLiteral("408"));
        updateSourceUnit();
    }
    const QByteArray lOverride = qgetenv("PV_SELFTEST_L");
    if (!lOverride.isEmpty() && m_L)
        m_L->setText(QString::fromLocal8Bit(lOverride));
    const QByteArray hOverride = qgetenv("PV_SELFTEST_H");
    if (!hOverride.isEmpty() && m_bendH)
        m_bendH->setText(QString::fromLocal8Bit(hOverride));
    const QByteArray tOverride = qgetenv("PV_SELFTEST_T");
    if (!tOverride.isEmpty() && m_temperature)
        m_temperature->setText(QString::fromLocal8Bit(tOverride));
    const QByteArray epsOverride = qgetenv("PV_SELFTEST_EPS");
    if (!epsOverride.isEmpty() && m_roughness)
        m_roughness->setText(QString::fromLocal8Bit(epsOverride));
    const QByteArray dzOverride = qgetenv("PV_SELFTEST_DZ");
    if (!dzOverride.isEmpty() && m_dz)
        m_dz->setText(QString::fromLocal8Bit(dzOverride));
    const QByteArray medOverride = qgetenv("PV_SELFTEST_MEDIUM");
    if (!medOverride.isEmpty() && m_medium) {
        const int mi = m_medium->findText(QString::fromLocal8Bit(medOverride));
        if (mi >= 0)
            m_medium->setCurrentIndex(mi);
        updateMediumInfo();
    }
    const bool geoOk = validateStep(0, false);
    const bool materialOk = validateStep(1, false);
    const bool fluidOk = validateStep(2, false);
    if (!geoOk || !materialOk || !fluidOk) {
        // 离屏自测/CI 需要可读的失败原因：把各步页面校验提示写入自测摘要。
        QStringList reasons;
        if (!geoOk && m_geoStatus && !m_geoStatus->text().trimmed().isEmpty())
            reasons << QStringLiteral("几何参数：%1").arg(m_geoStatus->text());
        if (!materialOk && m_matStatus && !m_matStatus->text().trimmed().isEmpty())
            reasons << QStringLiteral("材料参数：%1").arg(m_matStatus->text());
        if (!fluidOk && m_fluidStatus && !m_fluidStatus->text().trimmed().isEmpty())
            reasons << QStringLiteral("流体工况：%1").arg(m_fluidStatus->text());
        appendLog(QStringLiteral("自测输入校验未通过：%1")
                      .arg(reasons.isEmpty() ? QStringLiteral("请检查输入参数") : reasons.join(QStringLiteral("；"))));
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
    if (m_workspaceTabs)
        m_workspaceTabs->setCurrentIndex(0);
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

// ============================ B-023 参数扫描 / 批量导出 ============================

void PipeWizardDialog::runBatch(const QString &specPath)
{
    m_batchMode = true;
    m_selfTest = true; // 复用自测的离屏/免弹窗流程
    m_selfTestDone = false;
    m_selfTestFailed = false;
    m_selfTestSummary.clear();
    m_batchAwaiting = false;
    m_batchIndex = -1;
    m_batchCases.clear();
    m_batchRows.clear();
    m_batchFailedCount = 0;
    m_batchSpecPath = specPath;

    auto failSpec = [&](const QString &msg) {
        appendLog(QStringLiteral("批量导出配置错误：%1").arg(msg));
        m_selfTestFailed = true;
        m_selfTestDone = true;
        m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n"));
    };

    QFile file(specPath);
    if (!file.open(QIODevice::ReadOnly)) {
        failSpec(QStringLiteral("无法读取 %1：%2").arg(specPath, file.errorString()));
        return;
    }
    QJsonParseError perr{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        failSpec(QStringLiteral("JSON 解析失败：%1").arg(perr.errorString()));
        return;
    }
    const QJsonObject root = doc.object();
    m_batchPrefix = root.value(QStringLiteral("job_prefix")).toString(QStringLiteral("scan"));
    m_batchOutputDir = root.value(QStringLiteral("output_dir")).toString();
    if (m_batchOutputDir.isEmpty())
        m_batchOutputDir = QDir(QFileInfo(specPath).absolutePath()).filePath(QStringLiteral("batch_out"));
    m_batchOutputDir = QDir::cleanPath(m_batchOutputDir);
    if (!QDir().mkpath(m_batchOutputDir)) {
        failSpec(QStringLiteral("无法创建输出目录 %1").arg(m_batchOutputDir));
        return;
    }
    const int maxCases = qBound(1, root.value(QStringLiteral("max_cases")).toInt(50), 200);
    const QJsonObject base = root.value(QStringLiteral("base")).toObject();
    const QJsonObject scan = root.value(QStringLiteral("scan")).toObject();
    static const QStringList allowedScan = {
        QStringLiteral("D"), QStringLiteral("t"), QStringLiteral("L"), QStringLiteral("Q"),
        QStringLiteral("temperatureC"), QStringLiteral("bendAngle"), QStringLiteral("bendRb"),
        QStringLiteral("bendH"), QStringLiteral("bendSpacing")};
    const QStringList scanKeysSorted = scan.keys();
    for (const QString &k : scanKeysSorted) {
        if (!allowedScan.contains(k)) {
            failSpec(QStringLiteral("scan 不支持的参数：%1（允许：%2）").arg(k, allowedScan.join(QStringLiteral("、"))));
            return;
        }
        if (!scan.value(k).isArray() || scan.value(k).toArray().isEmpty()) {
            failSpec(QStringLiteral("scan.%1 必须是非空数组").arg(k));
            return;
        }
    }
    // 扫描键按固定顺序生成工况名，避免 JSON 键序影响 case_id
    QStringList orderedKeys;
    for (const QString &k : allowedScan)
        if (scanKeysSorted.contains(k))
            orderedKeys << k;

    QVector<QJsonObject> combos;
    combos.append(QJsonObject());
    for (const QString &k : orderedKeys) {
        const QJsonArray arr = scan.value(k).toArray();
        QVector<QJsonObject> next;
        for (const QJsonObject &c : combos) {
            for (const QJsonValue &v : arr) {
                QJsonObject o = c;
                o.insert(k, v);
                next.append(o);
            }
        }
        combos = next;
        if (combos.size() > maxCases) {
            failSpec(QStringLiteral("参数组合数 %1 超过 max_cases=%2").arg(combos.size()).arg(maxCases));
            return;
        }
    }
    int seq = 1;
    for (const QJsonObject &c : combos) {
        QJsonObject merged = base;
        for (auto it = c.constBegin(); it != c.constEnd(); ++it)
            merged.insert(it.key(), it.value());
        QStringList parts;
        for (const QString &k : orderedKeys) {
            const QJsonValue v = c.value(k);
            QString s = v.isDouble() ? QString::number(v.toDouble(), 'g', 8) : v.toString();
            s.replace(QStringLiteral(" "), QString());
            s.replace(QLatin1Char('/'), QLatin1Char('_'));
            s.replace(QLatin1Char('\\'), QLatin1Char('_'));
            parts << (k + s);
        }
        BatchCase bc;
        bc.params = merged;
        bc.name = QStringLiteral("%1_%2").arg(m_batchPrefix).arg(seq, 3, 10, QLatin1Char('0'));
        if (!parts.isEmpty())
            bc.name += QStringLiteral("_") + parts.join(QStringLiteral("_"));
        m_batchCases.append(bc);
        ++seq;
    }
    appendLog(QStringLiteral("7 号批量导出：%1 个工况，输出目录 %2，配置 %3")
                  .arg(m_batchCases.size()).arg(m_batchOutputDir, specPath));
    startNextBatchCase();
}

bool PipeWizardDialog::applyBatchParams(const QJsonObject &p, QString *error)
{
    auto numeric = [&p](const QString &key, double *out) -> bool {
        if (!p.contains(key))
            return false;
        const QJsonValue v = p.value(key);
        if (v.isDouble()) {
            *out = v.toDouble();
            return true;
        }
        bool ok = false;
        const double d = v.toString().trimmed().toDouble(&ok);
        if (!ok)
            return false;
        *out = d;
        return true;
    };
    auto setEdit = [&](const QString &key, QLineEdit *edit) -> bool {
        if (!p.contains(key) || !edit)
            return true;
        double v = 0.0;
        if (!numeric(key, &v)) {
            if (error)
                *error = QStringLiteral("参数 %1 不是数值").arg(key);
            return false;
        }
        edit->setText(QString::number(v, 'g', 12));
        return true;
    };

    m_updatingUi = true;
    bool ok = true;
    ok = ok && setEdit(QStringLiteral("D"), m_D);
    ok = ok && setEdit(QStringLiteral("t"), m_t);
    ok = ok && setEdit(QStringLiteral("L"), m_L);
    ok = ok && setEdit(QStringLiteral("Q"), m_Q);
    ok = ok && setEdit(QStringLiteral("temperatureC"), m_temperature);
    ok = ok && setEdit(QStringLiteral("bendAngle"), m_bendAngle);
    ok = ok && setEdit(QStringLiteral("bendRb"), m_bendRb);
    ok = ok && setEdit(QStringLiteral("bendH"), m_bendH);
    ok = ok && setEdit(QStringLiteral("bendSpacing"), m_bendSpacing);
    ok = ok && setEdit(QStringLiteral("roughnessMm"), m_roughness);
    ok = ok && setEdit(QStringLiteral("deltaZ"), m_dz);
    ok = ok && setEdit(QStringLiteral("branchDb"), m_branchDb);
    ok = ok && setEdit(QStringLiteral("branchTb"), m_branchTb);
    ok = ok && setEdit(QStringLiteral("branchLb"), m_branchLb);
    ok = ok && setEdit(QStringLiteral("branchZ"), m_branchZ);
    ok = ok && setEdit(QStringLiteral("sourceValue"), m_sourceValue);
    if (!ok) {
        m_updatingUi = false;
        return false;
    }
    if (p.contains(QStringLiteral("hasBend"))) {
        const QJsonValue v = p.value(QStringLiteral("hasBend"));
        m_bendEnabled->setChecked(v.isBool() ? v.toBool() : v.toInt() != 0);
    }
    if (p.contains(QStringLiteral("bendCount"))) {
        const int count = p.value(QStringLiteral("bendCount")).toInt(1);
        if (count < 1 || count > m_bendCount->count()) {
            m_updatingUi = false;
            if (error)
                *error = QStringLiteral("bendCount 超出范围（1~%1）").arg(m_bendCount->count());
            return false;
        }
        m_bendCount->setCurrentIndex(count - 1);
    }
    if (p.contains(QStringLiteral("hasBranch"))) {
        const QJsonValue v = p.value(QStringLiteral("hasBranch"));
        m_hasBranch->setChecked(v.isBool() ? v.toBool() : v.toInt() != 0);
    }
    bool mediumChanged = false;
    if (p.contains(QStringLiteral("medium"))) {
        const QString name = p.value(QStringLiteral("medium")).toString();
        const int mi = m_medium ? m_medium->findText(name) : -1;
        if (mi < 0) {
            m_updatingUi = false;
            if (error)
                *error = QStringLiteral("未知介质：%1").arg(name);
            return false;
        }
        m_medium->setCurrentIndex(mi);
        mediumChanged = true;
    }
    bool sourceChanged = false;
    if (p.contains(QStringLiteral("sourceType"))) {
        static const QStringList keys = {QStringLiteral("pump_head_H"), QStringLiteral("tank_level_h"),
                                         QStringLiteral("inlet_pressure"), QStringLiteral("outlet_to_ambient")};
        const QJsonValue v = p.value(QStringLiteral("sourceType"));
        int idx = v.isDouble() ? v.toInt(-1) : keys.indexOf(v.toString());
        if (idx < 0 || idx > 3) {
            m_updatingUi = false;
            if (error)
                *error = QStringLiteral("sourceType 仅支持 pump_head_H/tank_level_h/inlet_pressure/outlet_to_ambient 或 0~3");
            return false;
        }
        m_sourceType->setCurrentIndex(idx);
        sourceChanged = true;
    }
    m_updatingUi = false;
    if (mediumChanged)
        updateMediumInfo();
    if (sourceChanged || p.contains(QStringLiteral("sourceValue")))
        updateSourceUnit();
    if (p.contains(QStringLiteral("grade")) && m_grade) {
        const int gi = m_grade->findText(p.value(QStringLiteral("grade")).toString());
        if (gi >= 0)
            applyGrade(gi);
    }
    updateGeometryControls();
    return true;
}

void PipeWizardDialog::startNextBatchCase()
{
    ++m_batchIndex;
    if (m_batchIndex >= m_batchCases.size()) {
        writeBatchSummary();
        m_selfTestDone = true;
        m_selfTestFailed = m_batchFailedCount > 0;
        m_selfTestSummary = m_pipelineLog.join(QStringLiteral("\n"));
        return;
    }
    const BatchCase &bc = m_batchCases.at(m_batchIndex);
    const QString caseDir = QDir(m_batchOutputDir).filePath(bc.name);
    if (!QDir().mkpath(caseDir)) {
        finishBatchCase(false, QStringLiteral("无法创建工况目录 %1").arg(caseDir));
        return;
    }
    m_workDir = caseDir;
    m_lastExportDir = caseDir;
    m_meshReady = false;
    m_solverBusy = false;
    m_solverDone = false;
    m_hasPreview = false;
    m_paramsDirty = false;
    m_indepPending = false;
    m_selfTestFailed = false;
    m_selfTestDone = false;
    m_mesh = MeshData();
    m_meshQuality = PV::MeshQualityReport();
    m_meshQualityChecked = false;
    m_meshRefineLevel = 0;
    m_modelInpPath.clear();
    m_resultCsvPath.clear();
    m_solverJson = QJsonObject();
    appendLog(QStringLiteral("== 批量工况 %1/%2：%3 ==").arg(m_batchIndex + 1).arg(m_batchCases.size()).arg(bc.name));
    QString err;
    if (!applyBatchParams(bc.params, &err)) {
        finishBatchCase(false, err);
        return;
    }
    if (!validateStep(0, false) || !validateStep(1, false) || !validateStep(2, false)) {
        finishBatchCase(false, QStringLiteral("参数校验未通过"));
        return;
    }
    onBuildMesh();
    if (!m_meshReady) {
        m_selfTestFailed = false;
        m_selfTestDone = false;
        finishBatchCase(false, QStringLiteral("网格生成失败"));
        return;
    }
    m_batchAwaiting = true;
    onRunSolver();
    if (m_batchAwaiting && !m_solverBusy && !m_solverDone) {
        m_batchAwaiting = false;
        finishBatchCase(false, QStringLiteral("求解器启动失败"));
    }
}

void PipeWizardDialog::finishBatchCase(bool solverOk, const QString &errorText)
{
    m_batchAwaiting = false;
    if (m_batchIndex < 0 || m_batchIndex >= m_batchCases.size())
        return;
    const BatchCase &bc = m_batchCases.at(m_batchIndex);
    bool ok = solverOk;
    QString message = errorText;
    double sigma = 0.0, disp = 0.0, allow = 0.0, utilPct = 0.0;
    double membrane = 0.0, membraneBending = 0.0;
    int linSections = 0;
    bool hoopApplicable = true;
    if (ok) {
        PostResultSet ps;
        const PostStatus st = readResultFile(m_resultCsvPath, ps);
        if (!st.ok()) {
            ok = false;
            message = QStringLiteral("结果读取失败：%1").arg(st.message);
        } else {
            sigma = ps.maxSigmaEq;
            disp = ps.maxDisplacement;
            hoopApplicable = ps.sigmaThetaApplicable;
            const WorstSectionLinearization lin = linearizeWorstSections(ps.nodes, StressComponent::SigmaEq);
            linSections = lin.sections;
            membrane = lin.maxSigmaM;
            membraneBending = lin.maxSigmaMB;
            allow = materialInput().allowable;
            utilPct = allow > 0.0 ? sigma / allow * 100.0 : 0.0;
            onExport();
            const QString report = QDir(m_workDir).filePath(bc.name + QStringLiteral("_report.md"));
            if (!QFileInfo::exists(report)) {
                ok = false;
                message = QStringLiteral("导出报告未生成");
            }
        }
    }
    const PipeGeometry g = geometryInput();
    const FluidCaseInput fc = fluidInput();
    const QString status = ok ? QStringLiteral("OK") : QStringLiteral("FAILED");
    if (!ok)
        ++m_batchFailedCount;
    QStringList row;
    row << bc.name << status
        << QString::number(g.D, 'f', 2) << QString::number(g.t, 'f', 2) << QString::number(g.L, 'f', 2)
        << QString::number(fc.Q, 'g', 8)
        << QString::number(g.hasBend ? g.bendAngleDeg : 0.0, 'f', 2)
        << QString::number(g.hasBend ? g.bendRb : 0.0, 'f', 2)
        << QString::number(normalizeNumberText(m_bendH->text()).toDouble(), 'f', 2)
        << fc.medium
        << QString::number(sigma, 'f', 4) << QString::number(disp, 'f', 6)
        << QString::number(allow, 'f', 2) << QString::number(utilPct, 'f', 2)
        << QString::number(membrane, 'f', 3) << QString::number(membraneBending, 'f', 3)
        << QString::number(linSections)
        << (hoopApplicable ? QStringLiteral("1") : QStringLiteral("0"))
        << message;
    m_batchRows.append(row);
    appendLog(QStringLiteral("批量工况 %1 %2：max σ_eq=%3 MPa，max |u|=%4 mm，η=%5%，σ_m=%6 MPa，σ_m+σ_b=%7 MPa%8")
                  .arg(bc.name, status, fmt(sigma, 2), fmt(disp, 4), fmt(utilPct, 2),
                       fmt(membrane, 2), fmt(membraneBending, 2),
                       message.isEmpty() ? QString() : QStringLiteral("（%1）").arg(message)));
    QTimer::singleShot(0, this, [this]() { startNextBatchCase(); });
}

void PipeWizardDialog::writeBatchSummary()
{
    auto escapeCsv = [](const QString &s) -> QString {
        if (!s.contains(QLatin1Char(',')) && !s.contains(QLatin1Char('"')) && !s.contains(QLatin1Char('\n')))
            return s;
        QString t = s;
        t.replace(QStringLiteral("\""), QStringLiteral("\"\""));
        return QStringLiteral("\"%1\"").arg(t);
    };
    auto writeBytes = [](const QString &path, const QByteArray &bytes) {
        QFile f(path);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write(bytes);
    };
    const QString csvPath = QDir(m_batchOutputDir).filePath(QStringLiteral("batch_summary.csv"));
    QByteArray csv("\xEF\xBB\xBF", 3);
    csv.append("case_id,status,D_mm,t_mm,L_mm,Q_m3_h,bendAngle_deg,bendRb_mm,bendH_mm,medium,max_sigma_eq_MPa,max_displacement_mm,allowable_MPa,utilization_pct,max_membrane_MPa,max_membrane_bending_MPa,linearization_sections,hoop_stress_applicable,message\n");
    for (const QStringList &row : m_batchRows) {
        QStringList cols;
        for (const QString &c : row)
            cols << escapeCsv(c);
        csv.append(cols.join(QLatin1Char(',')).toUtf8());
        csv.append('\n');
    }
    writeBytes(csvPath, csv);

    const int total = m_batchCases.size();
    const int okCount = total - m_batchFailedCount;
    QString md;
    md += QStringLiteral("# 参数扫描批量导出汇总\n\n");
    md += QStringLiteral("- 配置：`%1`\n").arg(m_batchSpecPath);
    md += QStringLiteral("- 输出目录：`%1`\n").arg(m_batchOutputDir);
    md += QStringLiteral("- 工况总数：%1，成功 %2，失败 %3\n\n").arg(total).arg(okCount).arg(m_batchFailedCount);
    md += QStringLiteral("| 工况 | 状态 | D (mm) | t (mm) | Q (m³/h) | 弯头角度 (°) | Rb (mm) | h (mm) | max σ_eq (MPa) | η (%) | σ_m (MPa) | σ_m+σ_b (MPa) | 报告 |\n");
    md += QStringLiteral("|---|---|---|---|---|---|---|---|---|---|---|---|---|\n");
    for (const QStringList &row : m_batchRows) {
        if (row.size() < 19)
            continue;
        const QString report = row.at(1) == QLatin1String("OK")
                ? QStringLiteral("`%1/%1_report.md`").arg(row.at(0)) : row.at(18);
        QString target = report;
        target.replace(QLatin1Char('|'), QLatin1Char('/'));
        md += QStringLiteral("| %1 | %2 | %3 | %4 | %5 | %6 | %7 | %8 | %9 | %10 | %11 | %12 | %13 |\n")
                  .arg(row.at(0), row.at(1), row.at(2), row.at(3), row.at(5), row.at(6), row.at(7),
                       row.at(8), row.at(10), row.at(13), row.at(14), row.at(15), target);
    }
    md += QStringLiteral("\n> 说明：每个工况一个子目录（建模/网格/求解中间文件 + HDF5 + CSV + 报告），"
                         "`batch_summary.csv` 与 `batch_summary.md` 为汇总；σ_m/σ_m+σ_b 为 σ_eq 沿壁厚线性化的最不利截面值。\n");
    writeBytes(QDir(m_batchOutputDir).filePath(QStringLiteral("batch_summary.md")), md.toUtf8());
    appendLog(QStringLiteral("7 号批量导出完成：%1/%2 成功，汇总 %3")
                  .arg(okCount).arg(total).arg(csvPath));
}

} // namespace PV