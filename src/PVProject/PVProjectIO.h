#pragma once

#include "PVProjectTypes.h"

namespace PVProj {

// PVProjectIO —— 工程文件存取入口（IF-05）
// 写入：<job>_project.h5（六组，临时文件 + 原子替换，失败返回 PV-E011）
// 读取：校验六组齐全与 version 主版本（缺失/不兼容返回 PV-E012），HDF5 打开/读取失败返回 PV-E011
class PVProjectIO
{
public:
    static QStringList requiredGroups();

    static ProjectIoResult save(const ProjectData &data, const QString &h5Path);
    static ProjectIoResult load(const QString &h5Path, ProjectData *data);
};

} // namespace PVProj
