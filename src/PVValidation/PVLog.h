#pragma once

#include "PVValidationTypes.h"

#include <QMap>
#include <QString>

namespace PV {

class Logger
{
public:
    explicit Logger(const QString &logDir = QStringLiteral("logs"));

    QString filePath() const { return m_filePath; }
    bool write(const QString &action, const CheckResult &result,
               const QMap<QString, QString> &snapshot = QMap<QString, QString>());
    bool writeLine(const QString &line);

private:
    QString m_logDir;
    QString m_filePath;
};

} // namespace PV
