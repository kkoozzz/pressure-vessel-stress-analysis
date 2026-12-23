#pragma once

#include "PVPostTypes.h"

// PVFrdReader：读取 CalculiX 结果文件，输出统一的 PostResultSet。
// 支持两种输入：
//   1) CalculiX ASCII 长格式 .frd（2C 坐标 + 100CL DISP/STRESS，取最后一个增量步）
//   2) result_<job>.csv（接口规范 §5.3：node_id,x_mm,...,sigma_eq_MPa）
// 任何缺失/截断/损坏/字段不全均返回 PV-E007（PostError::ResultCorrupt）。

namespace PV {

PostStatus readFrdFile(const QString &path, PostResultSet &out);
PostStatus readResultCsvFile(const QString &path, PostResultSet &out);
PostStatus readResultFile(const QString &path, PostResultSet &out); // 按后缀自动选择

} // namespace PV