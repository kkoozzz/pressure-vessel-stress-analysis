#pragma once

#include "PVValidationTypes.h"

namespace PV {

class Validator
{
public:
    CheckResult validateNumber(const QString &field, const QString &raw,
                              const QString &unit, double min, double max,
                              bool minInclusive = true, bool maxInclusive = true) const;

    CheckResult validateGeometry(double D, double t) const;
    CheckResult validatePressure(double p) const;
    CheckResult validateMaterial(double E, double nu) const;
    CheckResult validateMesh(double h, double t, int radialLayers) const;
    CheckResult validateElbow(double Rb, double D) const;

    static CheckResult precheck(bool hasMaterial, bool hasMesh, bool hasLoad,
                                bool hasSolverPath);
};

} // namespace PV
