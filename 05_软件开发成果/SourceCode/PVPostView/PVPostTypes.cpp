#include "PVPostTypes.h"

namespace PV {

QString postErrorCode(PostError error)
{
    switch (error) {
    case PostError::Ok:
        return QString();
    case PostError::ResultCorrupt:
        return QStringLiteral("PV-E007");
    }
    return QString();
}

QString postErrorMessage(PostError error)
{
    switch (error) {
    case PostError::Ok:
        return QString();
    case PostError::ResultCorrupt:
        return QStringLiteral("结果文件不完整，无法显示云图，请重新求解");
    }
    return QString();
}

QString componentKey(StressComponent c)
{
    switch (c) {
    case StressComponent::SigmaEq:
        return QStringLiteral("sigma_eq");
    case StressComponent::SigmaTheta:
        return QStringLiteral("sigma_theta");
    case StressComponent::SigmaZ:
        return QStringLiteral("sigma_z");
    case StressComponent::Displacement:
        return QStringLiteral("displacement");
    }
    return QString();
}

QString componentLabel(StressComponent c)
{
    switch (c) {
    case StressComponent::SigmaEq:
        return QStringLiteral("等效应力 σ_eq");
    case StressComponent::SigmaTheta:
        return QStringLiteral("环向应力 σ_θ");
    case StressComponent::SigmaZ:
        return QStringLiteral("轴向应力 σ_z");
    case StressComponent::Displacement:
        return QStringLiteral("合位移 |u|");
    }
    return QString();
}

QString componentUnit(StressComponent c)
{
    return c == StressComponent::Displacement ? QStringLiteral("mm") : QStringLiteral("MPa");
}

double componentValue(const NodeResult &node, StressComponent component)
{
    switch (component) {
    case StressComponent::SigmaEq:
        return node.sigmaEq;
    case StressComponent::SigmaTheta:
        return node.sigmaTheta;
    case StressComponent::SigmaZ:
        return node.sigmaZ;
    case StressComponent::Displacement:
        return node.displacement();
    }
    return 0.0;
}

} // namespace PV