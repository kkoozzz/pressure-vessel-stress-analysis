#include "PVLog.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTextStream>

namespace PV {

Logger::Logger(const QString &logDir)
    : m_logDir(logDir)
{
    QDir().mkpath(m_logDir);
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    m_filePath = QDir(m_logDir).filePath(QStringLiteral("pv_%1.log").arg(stamp));
}

bool Logger::writeLine(const QString &line)
{
    QFile file(m_filePath);
    if (!file.open(QIODevice::Append | QIODevice::Text))
        return false;

    QTextStream stream(&file);
    stream.setCodec("UTF-8");
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    stream << QStringLiteral("[%1] %2\n").arg(stamp, line);
    return true;
}

bool Logger::write(const QString &action, const CheckResult &result,
                   const QMap<QString, QString> &snapshot)
{
    QStringList keys = snapshot.keys();
    QStringList parts;
    for (const QString &key : keys)
        parts << QStringLiteral("%1=%2").arg(key, snapshot.value(key));

    QStringList codes;
    for (const Issue &issue : result.issues)
        codes << codeString(issue.code);

    const QString line = QStringLiteral("action=%1 level=%2 codes=%3 fields=%4 snapshot={%5} msg=%6")
                             .arg(action,
                                  result.hasBlocker() ? QStringLiteral("ERROR") : QStringLiteral("OK"),
                                  codes.join(QLatin1Char(',')),
                                  result.blockedFields().join(QLatin1Char(',')),
                                  parts.join(QLatin1Char(';')),
                                  result.summary());
    return writeLine(line);
}

} // namespace PV
