#include "OperatorCalculiXSolve.h"
#include "FITK_Kernel/FITKCore/FITKOperatorRepo.h"

namespace ModelOper {
OperatorCalculiXSolve::OperatorCalculiXSolve() {
    connect(&m_solver,&PV::CalculiXProcess::finished,this,[this](const QJsonObject &result) {
        setArgs(QStringLiteral("result"),result);
        emit operatorAbstractSig2(this,QVariant::fromValue(result));
    });
    connect(&m_solver,&PV::CalculiXProcess::failed,this,[this](const QString &code,const QString &message) {
        setArgs(QStringLiteral("errorCode"),code);
        setArgs(QStringLiteral("errorMessage"),message);
        emit operatorAbstractSig2(this,QVariant::fromValue(QJsonObject{{"errorCode",code},{"errorMessage",message}}));
    });
}
bool OperatorCalculiXSolve::execProfession() {
    PV::SolverOptions o;
    if (!argValue(QStringLiteral("pythonExecutable"),o.pythonExecutable)
        || !argValue(QStringLiteral("adapterScript"),o.adapterScript)
        || !argValue(QStringLiteral("calculixExecutable"),o.calculixExecutable)
        || !argValue(QStringLiteral("configFile"),o.configFile)
        || !argValue(QStringLiteral("workDirectory"),o.workDirectory)) return false;
    argValue(QStringLiteral("jobName"),o.jobName);
    argValue(QStringLiteral("timeoutSeconds"),o.timeoutSeconds);
    return m_solver.start(o);
}
// A separate action name avoids replacing FastCAE's existing CFD actionRun.
Register2FITKOperatorRepo(actionCalculiXSolve,OperatorCalculiXSolve);
}
