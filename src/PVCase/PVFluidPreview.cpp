#include "PVFluidPreview.h"

#include <QtMath>

namespace {

constexpr double kG = 9.81;          // 重力加速度 m/s^2
constexpr double kPi = 3.14159265358979323846;
constexpr double kCavitationMargin = 0.030; // 汽蚀安全余量 30 kPa -> MPa

// 湍流高雷诺数：光滑管 Colebrook 迭代（1/sqrt(f) = -2 lg(2.51/(Re sqrt(f)))）
double colebrookSmooth(double Re)
{
    double f = 0.02;
    for (int i = 0; i < 60; ++i) {
        const double rhs = 2.0 * std::log10(2.51 / (Re * std::sqrt(f)));
        const double next = 1.0 / (rhs * rhs);
        if (std::fabs(next - f) < 1.0e-12) {
            f = next;
            break;
        }
        f = next;
    }
    return f;
}

// 沿程阻力系数 λ：层流 64/Re；过渡区线性过渡；湍流 Blasius / Colebrook
double frictionFactor(double Re)
{
    if (Re < 2300.0)
        return 64.0 / Re;
    if (Re <= 4000.0) {
        const double fLam = 64.0 / 2300.0;
        const double fBl = 0.3164 * std::pow(4000.0, -0.25);
        return fLam + (fBl - fLam) * (Re - 2300.0) / 1700.0;
    }
    // 需求 §7.2 基准算例 V-004/V-005（Re≈1.45e5，λ≈0.0162，Δp_f≈73 Pa）按 Blasius 计算；
    // 因此预览实现对 Re < 1e6 使用 Blasius，更高 Re 使用 Colebrook 迭代
    // （正式口径由 5 号 PVFluid 定稿，本预览仅用于界面联调）。
    if (Re < 1.0e6)
        return 0.3164 * std::pow(Re, -0.25);
    return colebrookSmooth(Re);
}

QString regimeName(double Re)
{
    if (Re < 2300.0)
        return QStringLiteral("层流");
    if (Re <= 4000.0)
        return QStringLiteral("过渡流");
    return QStringLiteral("湍流");
}

// 由压力来源确定入口表压（Pa）；出口接外部环境时由调用方按出口边界反推
double inletGaugePa(const PV::FluidCaseInput &f)
{
    switch (f.sourceType) {
    case PV::PressureSourceType::PumpHead:
        return f.rho * kG * f.sourceValue;
    case PV::PressureSourceType::TankLevel:
        return f.rho * kG * f.sourceValue;
    case PV::PressureSourceType::InletPressure:
        return f.sourceValue * 1.0e6; // MPa -> Pa
    case PV::PressureSourceType::OutletToAmbient:
        return 0.0;
    }
    return 0.0;
}

} // namespace

namespace PV {

FluidPreviewResult PreviewFluidCalculator::compute(const PipeGeometry &g,
                                                   const FluidCaseInput &f)
{
    FluidPreviewResult r;
    r.Di = g.D - 2.0 * g.t;
    if (r.Di <= 0.0) {
        r.blockingError = QStringLiteral("[PV-E001] 内径 Di = D - 2t = %1 mm ≤ 0，请检查外径与壁厚")
                              .arg(QString::number(r.Di));
        return r;
    }
    if (f.Q <= 0.0 || g.L <= 0.0 || f.rho <= 0.0 || f.mu <= 0.0) {
        r.blockingError = QStringLiteral("[PV-E001] 流量 Q、管长 L、介质密度 ρ、动力黏度 μ 必须大于 0");
        return r;
    }

    const double diM = r.Di / 1000.0;
    const double LM = g.L / 1000.0;
    const double qM3s = f.Q / 3600.0;
    const double area = kPi * diM * diM / 4.0;
    r.v = qM3s / area;
    if (r.v > 5.0) {
        r.blockingError = QStringLiteral("[PV-E001] 流速 v = %1 m/s 超出建议范围 0~5 m/s，请减小流量或增大管径")
                              .arg(QString::number(r.v, 'f', 3));
        return r;
    }

    r.Re = f.rho * r.v * diM / f.mu;
    r.lambda = frictionFactor(r.Re);
    r.regime = regimeName(r.Re);

    const double dyn = 0.5 * f.rho * r.v * r.v; // 动压 Pa
    const double sumZeta = double(f.elbowCount) * f.elbowZeta + f.otherZeta;
    const double dpFPa = r.lambda * (LM / diM) * dyn;
    const double dpMPa = sumZeta * dyn;
    const double dpTotalPa = dpFPa + dpMPa;
    const double liftPa = f.rho * kG * f.deltaZ;
    const double pExtPa = f.pExtKPa * 1000.0;

    double pgInPa = 0.0;
    double pgOutPa = 0.0;
    if (f.sourceType == PressureSourceType::OutletToAmbient) {
        pgOutPa = 0.0;                              // 出口边界：绝压 = p_ext
        pgInPa = dpTotalPa + liftPa;                // 反推入口表压
    } else {
        pgInPa = inletGaugePa(f);
        pgOutPa = pgInPa - dpTotalPa - liftPa;      // 伯努利 + 损失
    }

    r.dpF_MPa = dpFPa / 1.0e6;
    r.dpM_MPa = dpMPa / 1.0e6;
    r.dpTotal_MPa = dpTotalPa / 1.0e6;
    r.pGaugeIn = pgInPa / 1.0e6;
    r.pGaugeOut = pgOutPa / 1.0e6;
    r.pAbsIn = (pgInPa + pExtPa) / 1.0e6;
    r.pAbsOut = (pgOutPa + pExtPa) / 1.0e6;

    if (r.pGaugeIn > 40.0 || r.pGaugeOut > 40.0) {
        r.blockingError = QStringLiteral("[PV-E001] 管内净压超出允许范围 0~40 MPa（入口 %1 MPa / 出口 %2 MPa），"
                                         "请检查压力来源、流量或外部环境压力")
                              .arg(QString::number(r.pGaugeIn, 'f', 3), QString::number(r.pGaugeOut, 'f', 3));
        return r;
    }

    r.pAbsMin = qMin(r.pAbsIn, r.pAbsOut);
    const double pvMPa = f.pvKPa / 1000.0;
    r.cavitationMargin = r.pAbsMin - (pvMPa + kCavitationMargin);
    r.cavitationRisk = r.cavitationMargin < 0.0;
    // 出口接外部环境时出口表压=0 是正常开口边界，不能据此判外压告警；
    // 仅在入口也出现负净压，或非开口出口工况下出口净压≤0 时告警（与 5 号桥接口径一致）。
    const bool openOutlet = (f.sourceType == PressureSourceType::OutletToAmbient);
    r.externalPressureWarn = openOutlet ? (r.pGaugeIn < 0.0)
                                        : ((r.pGaugeIn <= 0.0) || (r.pGaugeOut <= 0.0));

    if (r.cavitationRisk) {
        r.warnings << QStringLiteral("[PV-E009] 汽蚀风险：最小绝压 %1 MPa 低于 饱和蒸气压+余量（%2 MPa），"
                                     "建议降低流速、抬高下游标高或核查外部环境压力")
                          .arg(QString::number(r.pAbsMin, 'f', 4),
                               QString::number(pvMPa + kCavitationMargin, 'f', 4));
    }
    if (r.externalPressureWarn) {
        r.warnings << QStringLiteral("[PV-E010] 外压/负净压工况：某段净压 Δp ≤ 0 MPa，不按内压校核，请核查外部环境压力或压力来源");
    }
    r.computed = true;
    return r;
}

} // namespace PV