#include "PVValidationTypes.h"

#include <QStringList>

namespace PV {

QString codeString(ErrorCode code)
{
    switch (code) {
    case ErrorCode::E001_OutOfRange: return QStringLiteral("PV-E001");
    case ErrorCode::E002_InvalidChar: return QStringLiteral("PV-E002");
    case ErrorCode::E003_MissingParam: return QStringLiteral("PV-E003");
    case ErrorCode::E004_SolverUnavailable: return QStringLiteral("PV-E004");
    case ErrorCode::E005_PreprocessFail: return QStringLiteral("PV-E005");
    case ErrorCode::E006_SolveFail: return QStringLiteral("PV-E006");
    case ErrorCode::E007_ResultBroken: return QStringLiteral("PV-E007");
    case ErrorCode::E008_ElbowRadius: return QStringLiteral("PV-E008");
    case ErrorCode::E009_CavitationRisk: return QStringLiteral("PV-E009");
    case ErrorCode::E010_ExternalPressure: return QStringLiteral("PV-E010");
    }
    return QStringLiteral("PV-E000");
}

QString normalizeNumberText(const QString &raw)
{
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw) {
        const ushort u = ch.unicode();
        if (u >= 0xFF10 && u <= 0xFF19)
            out.append(QChar(ushort('0' + (u - 0xFF10))));
        else if (u == 0xFF0E || u == 0x3002)
            out.append(QLatin1Char('.'));
        else if (u == 0xFF0D || u == 0x2212)
            out.append(QLatin1Char('-'));
        else if (u == 0xFF0B)
            out.append(QLatin1Char('+'));
        else if (u == 0x3000)
            out.append(QLatin1Char(' '));
        else
            out.append(ch);
    }
    return out;
}

void CheckResult::add(ErrorCode code, Severity sev, const QString &field,
                      const QString &message, bool blocking)
{
    Issue issue;
    issue.code = code;
    issue.severity = sev;
    issue.field = field;
    issue.message = message;
    issue.blocking = blocking;
    issues.append(issue);
}

bool CheckResult::hasBlocker() const
{
    for (const Issue &issue : issues) {
        if (issue.blocking)
            return true;
    }
    return false;
}

bool CheckResult::hasWarning() const
{
    for (const Issue &issue : issues) {
        if (issue.severity == Severity::Warning)
            return true;
    }
    return false;
}

QString CheckResult::summary() const
{
    if (issues.isEmpty())
        return QStringLiteral("OK");

    QStringList parts;
    for (const Issue &issue : issues)
        parts << QStringLiteral("[%1] %2").arg(codeString(issue.code), issue.message);
    return parts.join(QStringLiteral("; "));
}

QStringList CheckResult::blockedFields() const
{
    QStringList fields;
    for (const Issue &issue : issues) {
        if (issue.blocking && !issue.field.isEmpty() && !fields.contains(issue.field))
            fields << issue.field;
    }
    return fields;
}

} // namespace PV
