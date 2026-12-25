#pragma once

#include <QString>
#include <QList>

namespace PV {

enum class ErrorCode {
    E001_OutOfRange = 1,
    E002_InvalidChar,
    E003_MissingParam,
    E004_SolverUnavailable,
    E005_PreprocessFail,
    E006_SolveFail,
    E007_ResultBroken,
    E008_ElbowRadius,
    E009_CavitationRisk,
    E010_ExternalPressure
};

enum class Severity { Info, Warning, Error, Fatal };

QString codeString(ErrorCode code);
QString normalizeNumberText(const QString &raw);

struct Issue {
    ErrorCode code = ErrorCode::E001_OutOfRange;
    Severity severity = Severity::Error;
    QString field;
    QString message;
    bool blocking = true;
};

struct CheckResult {
    QList<Issue> issues;

    void add(ErrorCode code, Severity sev, const QString &field,
             const QString &message, bool blocking);
    bool hasBlocker() const;
    bool hasWarning() const;
    bool ok() const { return !hasBlocker(); }
    QString summary() const;
    QStringList blockedFields() const;
};

struct Rules {
    static constexpr double DMin = 60.0;
    static constexpr double DMax = 2000.0;
    static constexpr double TMin = 1.0;
    static constexpr double TMax = 50.0;
    static constexpr double PMax = 40.0;
    static constexpr double EMax = 1.0e6;
    static constexpr double NuMin = 0.0;
    static constexpr double NuMax = 0.5;
    static constexpr double RoughnessMin = 0.0;
    static constexpr double RoughnessMax = 20.0;
    static constexpr double DeltaZMin = -1000.0;
    static constexpr double DeltaZMax = 1000.0;
    static constexpr double QMax = 1.0e6;
    static constexpr double PExtMin = 0.0;
    static constexpr double PExtMax = 10000.0;
    static constexpr double CavitationMargin = 30.0;

    static double thinWallLimit(double D) { return D / 20.0; }
    static double elbowLongRadius(double D) { return 1.5 * D; }
    static double elbowMinRadius(double D) { return 1.0 * D; }
};

} // namespace PV
