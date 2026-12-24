#pragma once

#include "PVFluidPreview.h"
#include "PVUiTypes.h"

#include <QJsonObject>
#include <QString>

namespace PV {

// 5 号 PVFluid（Python）计算结果封装。
struct FluidBackendResult {
    bool ok = false;          // 求解是否成功
    bool official = false;    // true=5 号 PVFluid 正式结果；false=2 号界面预览回退
    QString error;            // ok=false 时的错误说明
    FluidPreviewResult preview;
    QJsonObject raw;          // 5 号 PressureResult.to_dict() 原始 JSON（回退时为空）
};

// 2 号界面介质名 → 5 号液体库 liquid_id（含 8 种库内介质及 liquid_id 直接透传）；无对应物性数据时返回空串。
QString fluidLiquidIdForMedium(const QString &mediumName);

// 通过 QProcess 调用 python pvfluid_bridge.py 执行 5 号 PressureSolver::solve。
// 温度、粗糙度、出口高差 Δz 由界面输入透传；介质不在映射表/液体库时回退到界面预览实现，official=false。
FluidBackendResult computeFluidPressure(const PipeGeometry &geometry,
                                        const FluidCaseInput &fluid);

} // namespace PV
