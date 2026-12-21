#include "PVSolverGuard.h"

#include <QFileInfo>

namespace PV {

CheckResult SolverGuard::beforeLaunch(const QString &solverExe) const
{
    CheckResult result;
    if (solverExe.trimmed().isEmpty() || !QFileInfo::exists(solverExe)) {
        result.add(ErrorCode::E004_SolverUnavailable, Severity::Error,
                   QStringLiteral("求解器"),
                   QStringLiteral("未找到 OpenRadioss 执行文件（%1），请检查设置中的求解器路径")
                       .arg(solverExe),
                   true);
    }
    return result;
}

CheckResult SolverGuard::afterStarter(int exitCode, const QString &logTail) const
{
    CheckResult result;
    if (exitCode == 0)
        return result;

    QString tail = logTail.trimmed();
    if (tail.size() > 200)
        tail = tail.right(200);

    result.add(ErrorCode::E005_PreprocessFail, Severity::Error, QStringLiteral("前处理"),
               QStringLiteral("前处理检查未通过（starter 返回码 %1），详见 starter.out。末尾输出：%2")
                   .arg(exitCode)
                   .arg(tail.isEmpty() ? QStringLiteral("（空）") : tail),
               true);
    return result;
}

CheckResult SolverGuard::afterEngine(int exitCode, bool timedOut)
{
    CheckResult result;
    if (!timedOut && exitCode == 0)
        return result;

    runRollback();

    const QString reason = timedOut
        ? QStringLiteral("求解超时（超过 30 分钟无有效输出）")
        : QStringLiteral("求解异常终止（engine 返回码 %1）").arg(exitCode);

    result.add(ErrorCode::E006_SolveFail, Severity::Fatal, QStringLiteral("求解"),
               QStringLiteral("%1，已清理临时文件并回滚到求解前状态，工程可继续编辑").arg(reason),
               true);
    return result;
}

CheckResult SolverGuard::validateResult(bool fileExists, bool parseOk) const
{
    CheckResult result;
    if (!fileExists) {
        result.add(ErrorCode::E007_ResultBroken, Severity::Error, QStringLiteral("结果"),
                   QStringLiteral("结果文件不存在，无法显示云图，请重新求解"), true);
        return result;
    }
    if (!parseOk) {
        result.add(ErrorCode::E007_ResultBroken, Severity::Error, QStringLiteral("结果"),
                   QStringLiteral("结果文件不完整或格式错误，无法读取，请重新求解"), true);
    }
    return result;
}

void SolverGuard::runRollback()
{
    if (m_rollback)
        m_rollback();
    ++m_rollbacks;
}

} // namespace PV
