#pragma once

#include "PVProjectTypes.h"

#include <QString>

namespace PVProj {

// PVReportWriter —— CSV 与校核报告导出（§4.3 / §5.3 / §6）
// 所有导出均为 UTF-8、临时文件 + 原子替换（QSaveFile）；失败保持原文件并给出原因。
class PVReportWriter
{
public:
    // pressure_<job>.csv：UTF-8 带 BOM，表头见接口规范 §4.3；无数据也输出表头
    static bool writePressureCsv(const PressureData &pressure, const QString &csvPath,
                                 QString *error = nullptr);

    // result_<job>.csv：UTF-8 带 BOM，列见接口规范 §5.3；无数据也输出表头
    static bool writeResultCsv(const ProjectData &project, const QString &csvPath,
                               QString *error = nullptr);

    // <job>_report.md：按接口规范 §6 的六章节生成
    static bool writeReport(const ProjectData &project, const QString &jobName,
                            const QString &mdPath, QString *error = nullptr);
};

} // namespace PVProj
