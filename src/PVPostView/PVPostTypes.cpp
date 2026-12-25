#include "PVPostTypes.h"

#include <algorithm>
#include <array>
#include <cmath>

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
    case StressComponent::Sigma1:
        return QStringLiteral("sigma_1");
    case StressComponent::Sigma2:
        return QStringLiteral("sigma_2");
    case StressComponent::Sigma3:
        return QStringLiteral("sigma_3");
    case StressComponent::Ux:
        return QStringLiteral("u_x");
    case StressComponent::Uy:
        return QStringLiteral("u_y");
    case StressComponent::Uz:
        return QStringLiteral("u_z");
    case StressComponent::RFx:
        return QStringLiteral("rf_x");
    case StressComponent::RFy:
        return QStringLiteral("rf_y");
    case StressComponent::RFz:
        return QStringLiteral("rf_z");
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
    case StressComponent::Sigma1:
        return QStringLiteral("第一主应力 σ1");
    case StressComponent::Sigma2:
        return QStringLiteral("第二主应力 σ2");
    case StressComponent::Sigma3:
        return QStringLiteral("第三主应力 σ3");
    case StressComponent::Ux:
        return QStringLiteral("X 位移 ux");
    case StressComponent::Uy:
        return QStringLiteral("Y 位移 uy");
    case StressComponent::Uz:
        return QStringLiteral("Z 位移 uz");
    case StressComponent::RFx:
        return QStringLiteral("支座反力 RF_x");
    case StressComponent::RFy:
        return QStringLiteral("支座反力 RF_y");
    case StressComponent::RFz:
        return QStringLiteral("支座反力 RF_z");
    }
    return QString();
}

QString componentUnit(StressComponent c)
{
    switch (c) {
    case StressComponent::Displacement:
    case StressComponent::Ux:
    case StressComponent::Uy:
    case StressComponent::Uz:
        return QStringLiteral("mm");
    case StressComponent::RFx:
    case StressComponent::RFy:
    case StressComponent::RFz:
        return QStringLiteral("N");
    default:
        return QStringLiteral("MPa");
    }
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
    case StressComponent::Sigma1:
        return node.sigma1;
    case StressComponent::Sigma2:
        return node.sigma2;
    case StressComponent::Sigma3:
        return node.sigma3;
    case StressComponent::Ux:
        return node.ux;
    case StressComponent::Uy:
        return node.uy;
    case StressComponent::Uz:
        return node.uz;
    case StressComponent::RFx:
        return node.rfx;
    case StressComponent::RFy:
        return node.rfy;
    case StressComponent::RFz:
        return node.rfz;
    }
    return 0.0;
}

bool principalStressesFromTensor(double sxx, double syy, double szz, double sxy, double syz,
                                 double szx, double &sigma1, double &sigma2, double &sigma3)
{
    if (!std::isfinite(sxx) || !std::isfinite(syy) || !std::isfinite(szz)
        || !std::isfinite(sxy) || !std::isfinite(syz) || !std::isfinite(szx))
        return false;

    // 对称 3×3 矩阵的 Jacobi 特征值（稳定、无需解析分支）
    double a[3][3] = {{sxx, sxy, szx}, {sxy, syy, syz}, {szx, syz, szz}};
    for (int iter = 0; iter < 60; ++iter) {
        int p = 0, q = 1;
        double maxOff = std::fabs(a[0][1]);
        if (std::fabs(a[0][2]) > maxOff) {
            maxOff = std::fabs(a[0][2]);
            p = 0;
            q = 2;
        }
        if (std::fabs(a[1][2]) > maxOff) {
            maxOff = std::fabs(a[1][2]);
            p = 1;
            q = 2;
        }
        const double scale = std::fabs(a[0][0]) + std::fabs(a[1][1]) + std::fabs(a[2][2]) + 1.0;
        if (maxOff <= 1e-14 * scale)
            break;

        const double app = a[p][p];
        const double aqq = a[q][q];
        const double apq = a[p][q];
        const double phi = 0.5 * std::atan2(2.0 * apq, aqq - app);
        const double c = std::cos(phi);
        const double s = std::sin(phi);

        for (int k = 0; k < 3; ++k) {
            const double akp = a[k][p];
            const double akq = a[k][q];
            a[k][p] = c * akp - s * akq;
            a[k][q] = s * akp + c * akq;
        }
        for (int k = 0; k < 3; ++k) {
            const double apk = a[p][k];
            const double aqk = a[q][k];
            a[p][k] = c * apk - s * aqk;
            a[q][k] = s * apk + c * aqk;
        }
        a[p][q] = 0.0;
        a[q][p] = 0.0;
    }

    std::array<double, 3> eig{a[0][0], a[1][1], a[2][2]};
    std::sort(eig.begin(), eig.end(), std::greater<double>());
    sigma1 = eig[0];
    sigma2 = eig[1];
    sigma3 = eig[2];
    return std::isfinite(sigma1) && std::isfinite(sigma2) && std::isfinite(sigma3);
}

} // namespace PV