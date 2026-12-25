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
    CheckResult validateFluid(double temperatureC, double roughnessMm, double deltaZ,
                              double Q, double pExtKPa, double tempMinC,
                              double tempMaxC) const;
    CheckResult validateBend(double angleDeg, double Rb, double D, int count,
                             double spacingMm, double totalLengthMm) const;
    CheckResult validateBranch(double Db, double tb, double Lb, double zb,
                               double D, double L) const;
    static CheckResult warnings(double pAbsMinMPa, double pVMPa,
                                bool hasNegativeNetSegment, double pExtMPa);

    static CheckResult precheck(bool hasMaterial, bool hasMesh, bool hasLoad,
                                bool hasSolverPath);
};

} // namespace PV
