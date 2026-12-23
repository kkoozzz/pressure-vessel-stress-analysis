#include "PVProjectTypes.h"

namespace PVProj {

QString projectErrorCode(ProjectError error)
{
    switch (error) {
    case ProjectError::Ok:
        return QStringLiteral("PV-OK");
    case ProjectError::ReadWriteFailed:
        return QStringLiteral("PV-E011");
    case ProjectError::Incompatible:
        return QStringLiteral("PV-E012");
    }
    return QStringLiteral("PV-E011");
}

QString projectErrorMessage(ProjectError error)
{
    switch (error) {
    case ProjectError::Ok:
        return QStringLiteral("成功");
    case ProjectError::ReadWriteFailed:
        return QStringLiteral("文件读写失败");
    case ProjectError::Incompatible:
        return QStringLiteral("版本不兼容或结构缺失");
    }
    return QString();
}

} // namespace PVProj
