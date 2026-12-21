#pragma once

#include "PVUiTypes.h"

#include <QString>
#include <QStringList>

namespace PV {

// 界面预览用流体计算结果（FR-13/FR-14）。
// 说明：本类是 2 号界面骨架联调用的“预览实现”，仅实现需求 §7.2 的
// 单段直管公式，供界面展示与联调；正式计算由 5 号 PVFluid 模块替换。
struct FluidPreviewResult {
    bool computed = false;
    QString blockingError;    // 阻断性错误（PV-E001/PV-E003 文案）

    double Di = 0.0;          // 内径 mm
    double v = 0.0;           // 流速 m/s
    double Re = 0.0;          // 雷诺数
    double lambda = 0.0;      // 沿程阻力系数
    QString regime;           // 层流 / 过渡 / 湍流
    double dpF_MPa = 0.0;     // 沿程损失 MPa
    double dpM_MPa = 0.0;     // 局部损失 MPa
    double dpTotal_MPa = 0.0; // 总损失 MPa
    double pAbsIn = 0.0;      // 入口绝压 MPa
    double pAbsOut = 0.0;     // 出口绝压 MPa
    double pGaugeIn = 0.0;    // 入口表压 = 净压 MPa
    double pGaugeOut = 0.0;   // 出口表压 = 净压 MPa
    double pAbsMin = 0.0;     // 全线最小绝压 MPa
    double cavitationMargin = 0.0; // 汽蚀余量 MPa（≥0 通过）
    bool cavitationRisk = false;   // PV-E009 告警（不阻断）
    bool externalPressureWarn = false; // PV-E010 告警（不阻断）

    QStringList warnings;     // 告警文案（含 PV-E009/E010）
};

class PreviewFluidCalculator {
public:
    // 按需求 §7.2 计算压力分布（单段直管、单点结果）。
    // 若输入不满足 IH-03/IH-13/IH-15，则 computed=false 且填写 blockingError。
    static FluidPreviewResult compute(const PipeGeometry &geometry,
                                      const FluidCaseInput &fluid);
};

} // namespace PV