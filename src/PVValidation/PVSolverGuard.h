#pragma once

#include "PVValidationTypes.h"

#include <QString>
#include <functional>

namespace PV {

class SolverGuard
{
public:
    using Rollback = std::function<void()>;

    void setRollback(Rollback fn) { m_rollback = std::move(fn); }

    CheckResult beforeLaunch(const QString &solverExe) const;
    CheckResult afterStarter(int exitCode, const QString &logTail) const;
    CheckResult afterEngine(int exitCode, bool timedOut);
    CheckResult validateResult(bool fileExists, bool parseOk) const;

    int rollbackCount() const { return m_rollbacks; }

private:
    void runRollback();

    Rollback m_rollback;
    int m_rollbacks = 0;
};

} // namespace PV
