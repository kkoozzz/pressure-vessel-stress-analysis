#include "PVValidator.h"

#include <QRegularExpression>

namespace {

void addRange(PV::CheckResult &result, const QString &field, double value,
              const QString &unit, double min, double max)
{
    result.add(PV::ErrorCode::E001_OutOfRange, PV::Severity::Error, field,
               QStringLiteral("%1 = %2 %3 超出允许范围 %4~%5，请修改后重试")
                   .arg(field, QString::number(value), unit,
                        QString::number(min), QString::number(max)),
               true);
}

} // namespace

namespace PV {

CheckResult Validator::validateNumber(const QString &field, const QString &raw,
                                     const QString &unit, double min, double max,
                                     bool minInclusive, bool maxInclusive) const
{
    CheckResult result;
    const QString text = raw.trimmed();

    static const QRegularExpression numeric(
        QStringLiteral("^[+-]?(\\d+(\\.\\d*)?|\\.\\d+)([eE][+-]?\\d+)?$"));

    if (text.isEmpty() || !numeric.match(text).hasMatch()) {
        result.add(ErrorCode::E002_InvalidChar, Severity::Error, field,
                   QStringLiteral("%1 只能输入数字（单位 %2），当前内容 '%3' 无效")
                       .arg(field, unit, text),
                   true);
        return result;
    }

    bool ok = false;
    const double value = text.toDouble(&ok);
    if (!ok) {
        result.add(ErrorCode::E002_InvalidChar, Severity::Error, field,
                   QStringLiteral("%1 数值解析失败（单位 %2），当前内容 '%3' 无效")
                       .arg(field, unit, text),
                   true);
        return result;
    }

    const bool belowMin = minInclusive ? (value < min) : (value <= min);
    const bool aboveMax = maxInclusive ? (value > max) : (value >= max);
    if (belowMin || aboveMax) {
        addRange(result, field, value, unit, min, max);
        return result;
    }

    return result;
}

CheckResult Validator::validateGeometry(double D, double t) const
{
    CheckResult result;

    if (D < Rules::DMin || D > Rules::DMax)
        addRange(result, QStringLiteral("外径"), D, QStringLiteral("mm"),
                 Rules::DMin, Rules::DMax);

    if (t < Rules::TMin || t > Rules::TMax)
        addRange(result, QStringLiteral("壁厚"), t, QStringLiteral("mm"),
                 Rules::TMin, Rules::TMax);

    if (t > 0.0 && D > 0.0 && t > Rules::thinWallLimit(D)) {
        result.add(ErrorCode::E001_OutOfRange, Severity::Warning, QStringLiteral("壁厚"),
                   QStringLiteral("壁厚 %1 mm 大于外径的 1/20（%2 mm），不满足薄壁假设，"
                                  "环向应力理论解仅作参考")
                       .arg(QString::number(t), QString::number(Rules::thinWallLimit(D))),
                   false);
    }
    return result;
}

CheckResult Validator::validatePressure(double p) const
{
    CheckResult result;
    if (p <= 0.0) {
        result.add(ErrorCode::E001_OutOfRange, Severity::Error, QStringLiteral("内压"),
                   QStringLiteral("内压须大于 0 MPa，当前为 %1 MPa").arg(QString::number(p)),
                   true);
    } else if (p > Rules::PMax) {
        addRange(result, QStringLiteral("内压"), p, QStringLiteral("MPa"), 0.0, Rules::PMax);
    }
    return result;
}

CheckResult Validator::validateMaterial(double E, double nu) const
{
    CheckResult result;

    if (E <= 0.0 || E > Rules::EMax) {
        result.add(ErrorCode::E001_OutOfRange, Severity::Error, QStringLiteral("弹性模量"),
                   QStringLiteral("弹性模量 %1 MPa 必须大于 0 且不超过 %2 MPa")
                       .arg(QString::number(E), QString::number(Rules::EMax)),
                   true);
    }

    if (nu <= Rules::NuMin || nu >= Rules::NuMax) {
        result.add(ErrorCode::E001_OutOfRange, Severity::Error, QStringLiteral("泊松比"),
                   QStringLiteral("泊松比 %1 必须在 0~0.5 之间（各向同性材料物理上限）")
                       .arg(QString::number(nu)),
                   true);
    }
    return result;
}

CheckResult Validator::validateMesh(double h, double t, int radialLayers) const
{
    CheckResult result;

    if (t <= 0.0)
        return result;

    const double hMax = t / 2.0;
    if (h <= 0.0 || h > hMax) {
        result.add(ErrorCode::E001_OutOfRange, Severity::Error, QStringLiteral("网格尺寸"),
                   QStringLiteral("网格尺寸 %1 mm 应大于 0 且不大于壁厚的一半（建议 ≤ %2 mm）")
                       .arg(QString::number(h), QString::number(hMax)),
                   true);
    }

    if (radialLayers < 2) {
        result.add(ErrorCode::E001_OutOfRange, Severity::Error, QStringLiteral("径向层数"),
                   QStringLiteral("管壁径向单元层数为 %1，至少需要 2 层才能分辨壁厚方向应力梯度")
                       .arg(radialLayers),
                   true);
    }
    return result;
}

CheckResult Validator::validateElbow(double Rb, double D) const
{
    CheckResult result;
    if (D <= 0.0)
        return result;

    const double minR = Rules::elbowMinRadius(D);
    const double longR = Rules::elbowLongRadius(D);

    if (Rb < minR) {
        result.add(ErrorCode::E008_ElbowRadius, Severity::Error, QStringLiteral("弯头曲率半径"),
                   QStringLiteral("弯头曲率半径 %1D 小于 1.0D，请改为 ≥ 1.5D 长半径弯头")
                       .arg(QString::number(Rb / D, 'f', 1)),
                   true);
    } else if (Rb < longR) {
        result.add(ErrorCode::E008_ElbowRadius, Severity::Warning,
                   QStringLiteral("弯头曲率半径"),
                   QStringLiteral("当前为短半径弯头（%1D），弯头处应力集中较大，结果仅供参考")
                       .arg(QString::number(Rb / D, 'f', 1)),
                   false);
    }
    return result;
}

CheckResult Validator::precheck(bool hasMaterial, bool hasMesh, bool hasLoad,
                                bool hasSolverPath)
{
    CheckResult result;

    if (!hasMaterial) {
        result.add(ErrorCode::E003_MissingParam, Severity::Error, QStringLiteral("材料"),
                   QStringLiteral("尚未定义材料，无法求解。请先在材料面板新建材料"), true);
    }
    if (!hasMesh) {
        result.add(ErrorCode::E003_MissingParam, Severity::Error, QStringLiteral("网格"),
                   QStringLiteral("尚未划分网格，无法求解。请先执行网格生成"), true);
    }
    if (!hasLoad) {
        result.add(ErrorCode::E003_MissingParam, Severity::Error, QStringLiteral("工况"),
                   QStringLiteral("缺少工况：未施加内压或约束，请先完成工况设置"), true);
    }
    if (!hasSolverPath) {
        result.add(ErrorCode::E004_SolverUnavailable, Severity::Error,
                   QStringLiteral("求解器"),
                   QStringLiteral("未找到 OpenRadioss 执行文件，请在设置中指定求解器路径"), true);
    }
    return result;
}

} // namespace PV
